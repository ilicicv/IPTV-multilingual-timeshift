// DTV SDK: IP input, ARCH-12 (ARCH-22 DTV SDK API, design/api/dtv-sdk-api.md;
// RTP rules in design/api/rtsp-rtp-interface.md section 3).
// Requirements: FR-60, TR-14 (RTP transport), TR-15 (reordering and loss).
//
// Receives RTP (version 2, payload type 33, exactly 7 TS packets) on UDP port
// P, reorders by sequence number within 100 ms, removes the RTP header and
// passes packet groups with their arrival time and a discontinuity flag to
// the live input of the DEMUX on the receive thread. Posts first-data,
// stream-activity (at most every 500 ms) and socket-error to the control thread.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "common/control_loop.h"

typedef struct _GSocket GSocket;
typedef struct _GCancellable GCancellable;

namespace rx::input {

using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;

enum class Result { ok, socket_error };

struct InputEvent {
  enum class Type { first_data, stream_activity, socket_error } type;
  Time arrival{};
  std::string detail;
};

// `live_push` of the DEMUX (receive thread).
using GroupSink = std::function<void(const std::uint8_t* data, std::size_t len, Time arrival, bool discont)>;
using InputEventFn = std::function<void(const InputEvent&)>;  // runs on the control thread

constexpr std::size_t kRtpPayload = 7 * 188;  // 1316 bytes
constexpr int kReorderWindowMs = 100;
constexpr int kActivityIntervalMs = 500;

// RTP header check and payload extraction; nullptr when the datagram is discarded.
const std::uint8_t* rtp_payload(const std::uint8_t* d, std::size_t len, std::uint16_t& seq);

// Reordering by sequence number within a time window (testable without sockets).
class Reorderer {
 public:
  explicit Reorderer(GroupSink out) : out_(std::move(out)) {}
  void push(std::uint16_t seq, const std::uint8_t* payload, Time arrival, Time now);
  // Releases packets whose window has expired (missing ones are lost).
  void expire(Time now);
  std::uint32_t take_lost() {
    std::uint32_t n = lost_;
    lost_ = 0;
    return n;
  }

 private:
  struct Held {
    std::vector<std::uint8_t> data;
    Time arrival;
  };
  void release_in_order();
  GroupSink out_;
  bool have_next_ = false;
  std::int64_t next_ = 0;  // extended (unwrapped) sequence number expected next
  bool discont_ = false;
  std::map<std::int64_t, Held> held_;  // early packets by extended sequence number
  std::uint32_t lost_ = 0;
};

class IpInput {
 public:
  IpInput(ControlContext& control, GroupSink sink, InputEventFn on_event);
  ~IpInput();
  IpInput(const IpInput&) = delete;
  IpInput& operator=(const IpInput&) = delete;

  Result input_open(std::uint16_t rtp_port);  // control thread
  Result input_close();                        // control thread

 private:
  void receive_loop();
  void post(InputEvent e);

  ControlContext& control_;
  GroupSink sink_;
  InputEventFn on_event_;
  GSocket* socket_ = nullptr;
  GCancellable* cancel_ = nullptr;
  std::thread thread_;
  std::atomic<bool> stop_{false};
  std::atomic<unsigned> gen_{0};
};

}  // namespace rx::input
