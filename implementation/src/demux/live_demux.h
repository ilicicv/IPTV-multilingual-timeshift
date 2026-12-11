// Software DEMUX, live input: section filters (ARCH-13, ARCH-29 DEMUX API,
// design/api/demux-api.md sections 3.1, 4, 5 and 6).
//
// Scope of this step (build_v1): only the section filters of the live input
// (PAT on PID 0x0000, PMT, ECM on the CA_PID) and the bounded section queue to
// the control thread.
//
// The playback input is PlaybackDemux in playback_demux.h.
//
// Threads (ARCH-29 section 2):
//   - live_push: receive thread;
//   - live_section_open, live_channel_close, take_section: control thread.
// The channel table and the section queue are guarded by one mutex with short
// critical sections. The section queue is the hand-over of sections to the
// control thread (like its message queue); no receiver state is changed under
// this mutex (HANDOFF.md rule 5, DECISIONS.md D-06).
#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

namespace rx::demux {

using ChannelId = std::uint32_t;
// Returned by live_section_open for a PID outside 0x0000-0x1FFF.
// ARCH-29 gives no error result for live_section_open; a PID from a PAT or a
// PMT is 13 bits and cannot be out of range (DECISIONS.md D-03).
constexpr ChannelId kInvalidChannel = 0;

// ARCH-29 section 6.
enum class Result { ok, invalid_argument };

// Monotonic arrival time of a packet group (DTV SDK API, design/api/dtv-sdk-api.md).
using ArrivalTime = std::chrono::steady_clock::time_point;

// ARCH-29 section 4, event `section`: channel ID, pid, table_id, section bytes.
struct Section {
  ChannelId channel = kInvalidChannel;
  std::uint16_t pid = 0;
  std::uint8_t table_id = 0;
  std::vector<std::uint8_t> bytes;  // the whole section, header to CRC_32 inclusive
};

constexpr std::size_t kTsPacketSize = 188;      // TR-01
constexpr std::size_t kSectionQueueLimit = 16;  // ARCH-13; the newest is dropped when full

// Standard table IDs of the live section filters (ARCH-29 section 3.1, TR-08).
constexpr std::uint8_t kTableIdPat = 0x00;
constexpr std::uint8_t kTableIdPmt = 0x02;
constexpr std::uint8_t kTableIdEcm = 0x80;
constexpr std::uint16_t kPatPid = 0x0000;

// Packet history replayed to a newly opened section filter (DECISIONS.md D-39).
constexpr std::size_t kHistoryPackets = 256;
constexpr std::chrono::milliseconds kHistoryWindow{150};

// Record channel callback: the `append` operation of the Media Player. Called
// on the receive thread; must not block.
using GroupCallback = std::function<void(const std::uint8_t* data, std::size_t len,
                                         ArrivalTime arrival, bool discont)>;

class LiveDemux {
 public:
  LiveDemux() = default;
  LiveDemux(const LiveDemux&) = delete;
  LiveDemux& operator=(const LiveDemux&) = delete;

  // Receive thread. `data` is a packet group of whole 188-byte TS packets.
  // `discont` = packets were lost before this group: every partly assembled
  // section is dropped. `arrival` is passed to the record channel and is
  // ignored by the section filters.
  void live_push(const std::uint8_t* data, std::size_t len, ArrivalTime arrival, bool discont);

  // Control thread. Opens a section filter on `pid` that delivers only
  // sections with `table_id`. The new filter first gets the packets of its
  // PID received in the last kHistoryWindow (at most kHistoryPackets), so that
  // a PMT or an ECM that arrived together with the PAT or the PMT that named
  // its PID is not lost until the next repetition (DECISIONS.md D-39).
  ChannelId live_section_open(std::uint16_t pid, std::uint8_t table_id);

  // Control thread. Record channel: every packet group, still scrambled, with
  // arrival time and discontinuity flag (FR-82, TR-28). After
  // live_channel_close has returned, `on_group` is no longer called.
  ChannelId live_record_open(GroupCallback on_group);

  // Control thread. Always `ok` (ARCH-29); closing an unknown ID changes nothing.
  // Also empties the packet history of live_section_open, so that packets of
  // an earlier stream never reach a filter of a later start.
  // Sections of the channel that are already queued stay in the queue; the
  // consumer matches them by channel ID.
  Result live_channel_close(ChannelId id);

  // Control thread. Takes the oldest queued section, if any.
  std::optional<Section> take_section();

  // Called on the receive thread when a section has been queued, so that the
  // control thread can be woken (it then drains the queue with take_section).
  void set_section_notify(std::function<void()> notify);

 private:
  struct Filter {
    ChannelId id = kInvalidChannel;
    std::uint16_t pid = 0;
    std::uint8_t table_id = 0;
    std::vector<std::uint8_t> buf;  // section being assembled
    bool assembling = false;
    int last_cc = -1;
    bool first_logged = false;
    int last_pmt_version = -1;
    void reset_assembly() {
      buf.clear();
      assembling = false;
    }
  };

  // `only`: feed only this filter (replay of the history), otherwise all filters.
  void process_packet(const std::uint8_t* p, Filter* only = nullptr);
  void feed_payload(Filter& f, const std::uint8_t* d, std::size_t n, bool pusi);
  // Appends bytes of the current section; returns the bytes consumed.
  std::size_t append(Filter& f, const std::uint8_t* d, std::size_t n);
  void complete(Filter& f);
  void post(Filter& f);

  std::mutex mutex_;
  std::vector<Filter> filters_;
  std::deque<Section> queue_;
  struct HistoryPacket {
    ArrivalTime arrival;
    std::array<std::uint8_t, kTsPacketSize> bytes;
  };
  std::deque<HistoryPacket> history_;  // clear packets only (PSI and ECM are never scrambled)
  ChannelId record_id_ = kInvalidChannel;
  GroupCallback record_cb_;
  std::function<void()> notify_;
  ChannelId next_id_ = 1;
};

}  // namespace rx::demux
