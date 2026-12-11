// Timeshift buffer and index, ARCH-11 (design/04-architecture.md; behaviour of
// `append` and `mark_reconnect` in design/api/player-api.md section 3.1).
// Requirements: FR-27, FR-29, FR-35, FR-36, TR-29, TR-31.
//
// RAM ring of whole TS packets exactly as received (scrambled, including PAT,
// PMT, ECM and all audio streams). Index: arrival time of every packet group
// (monotonic clock), positions of random access points, loss markers and
// reconnect markers. Oldest data is dropped first when the content is longer
// than `duration_s` or larger than `max_bytes`.
//
// Positions are absolute packet numbers (0 = first packet ever appended); a
// position stays valid until its packet is dropped.
//
// Threads (ARCH-16 rule 2): written on the receive thread, read on the feeding
// thread, queried on the control thread. One mutex; under the lock only one
// packet group is appended or copied, or the index is read.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace rx::player {

using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Position = std::uint64_t;

constexpr std::size_t kTsPacketSize = 188;

struct BufferLimits {
  int duration_s = 1800;                      // buffer.duration_s
  std::uint64_t max_bytes = 2400000000ull;    // buffer.max_bytes
};

// One read: the packets from the position to the end of its packet group.
struct ReadResult {
  enum class Status { ok, overwritten, end } status = Status::end;
  std::vector<std::uint8_t> data;  // whole TS packets, scrambled as stored
  Time arrival{};
  bool loss = false;       // a loss marker is in front of these packets
  bool reconnect = false;  // a reconnect marker is in front of these packets
  Position next = 0;       // position after the returned packets
};

// Storage interface (ARCH-11 "accessed through a storage interface, so that a
// disk-based buffer can replace it").
class TimeshiftStorage {
 public:
  virtual ~TimeshiftStorage() = default;

  // Receive thread. `discont` = loss marker before the first packet.
  virtual void append(const std::uint8_t* data, std::size_t len, Time arrival, bool discont) = 0;
  // Control thread. Reconnect marker at the current end of the buffer.
  virtual void mark_reconnect() = 0;
  // Feeding thread.
  virtual ReadResult read(Position pos) = 0;

  virtual bool empty() = 0;
  virtual Position oldest() = 0;       // first kept packet
  virtual Position end() = 0;          // one past the newest packet
  virtual std::optional<Time> oldest_time() = 0;
  virtual std::optional<Time> newest_time() = 0;
  // Arrival time of the group that holds `pos`; nullopt when dropped or not yet written.
  virtual std::optional<Time> time_of(Position pos) = 0;

  // Last random access point at or before `t`; nullopt when none is that old.
  virtual std::optional<Position> rap_at_or_before(Time t) = 0;
  virtual std::optional<Position> oldest_rap() = 0;
  virtual std::optional<Position> newest_rap() = 0;
  virtual std::optional<Time> rap_time(Position rap) = 0;

  // Offset between two positions in seconds (arrival time of `later` minus `earlier`).
  virtual std::optional<double> offset_s(Position earlier, Position later) = 0;
};

class RamTimeshiftBuffer final : public TimeshiftStorage {
 public:
  // `video_pid`: random access points are taken from this PID only
  // (DECISIONS.md D-13).
  RamTimeshiftBuffer(BufferLimits limits, std::uint16_t video_pid);

  void append(const std::uint8_t* data, std::size_t len, Time arrival, bool discont) override;
  void mark_reconnect() override;
  ReadResult read(Position pos) override;

  bool empty() override;
  Position oldest() override;
  Position end() override;
  std::optional<Time> oldest_time() override;
  std::optional<Time> newest_time() override;
  std::optional<Time> time_of(Position pos) override;
  std::optional<Position> rap_at_or_before(Time t) override;
  std::optional<Position> oldest_rap() override;
  std::optional<Position> newest_rap() override;
  std::optional<Time> rap_time(Position rap) override;
  std::optional<double> offset_s(Position earlier, Position later) override;

  std::uint64_t stored_bytes();  // for tests and the BUFFER record

  // Copies the stored bytes of [from, to) (test build, T-83 dump).
  std::vector<std::uint8_t> copy_range(Position from, Position to);

 private:
  static constexpr std::size_t kChunkPackets = 4096;
  using Chunk = std::unique_ptr<std::uint8_t[]>;

  struct Group {
    Position first = 0;
    std::uint32_t count = 0;
    Time arrival{};
    bool loss = false;
    bool reconnect = false;
  };
  struct Rap {
    Position pos = 0;
    Time arrival{};
  };

  void drop_oldest_locked();
  std::size_t group_index_locked(Position pos) const;  // groups_.size() if none
  std::uint8_t* packet_ptr_locked(Position pos);

  std::mutex mutex_;
  BufferLimits limits_;
  std::uint16_t video_pid_;
  std::deque<Chunk> chunks_;     // chunk k holds packets [chunk_base_ + k*kChunkPackets, ...)
  Position chunk_base_ = 0;
  std::deque<Group> groups_;
  std::deque<Rap> raps_;
  Position oldest_ = 0;
  Position end_ = 0;
  bool pending_reconnect_ = false;
};

}  // namespace rx::player
