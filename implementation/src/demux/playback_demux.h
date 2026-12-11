// Software DEMUX, playback input (ARCH-13, ARCH-29 section 3.2): video and
// audio PID channels, PES assembly, PTS/DTS on one common timestamp base,
// hand-over of the elementary streams to the media pipeline (ARCH-23).
// Requirements: TR-28 (playback part), TR-34, FR-50, FR-60.
//
// Threads: `playback_select`, `select_audio` on the control thread;
// `playback_push` on the feeding thread; `playback_flush` on either. One mutex.
#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

#include "demux/live_demux.h"  // Result
#include "pipeline/es_sink.h"

namespace rx::demux {

enum class FlushScope { all, audio };

class PlaybackDemux {
 public:
  explicit PlaybackDemux(rx::pipeline::EsSink* sink) : sink_(sink) {}

  Result playback_select(std::uint16_t video_pid, std::uint16_t audio_pid);
  Result select_audio(std::uint16_t audio_pid);
  // Descrambled TS packets. `discont` = packets were lost before these.
  Result playback_push(const std::uint8_t* data, std::size_t len, bool discont);
  Result playback_flush(FlushScope which);
  // Clears the selection (channel change, ARCH-29 section 5 rule 4).
  void clear();

 private:
  struct Stream {
    std::uint16_t pid = 0x1FFF;
    bool selected = false;
    std::vector<std::uint8_t> pes;
    bool active = false;
    bool discont_next = false;
    void drop() {
      pes.clear();
      active = false;
    }
  };

  void packet(const std::uint8_t* p);
  void on_payload(Stream& s, bool video, const std::uint8_t* d, std::size_t n, bool pusi);
  void emit(Stream& s, bool video);
  void note_base(const std::vector<std::uint8_t>& pes_start);
  std::int64_t unwrap(std::uint64_t ts33);
  std::int64_t to_ns(std::int64_t ts90k) const;

  std::mutex mutex_;
  rx::pipeline::EsSink* sink_;
  Stream video_;
  Stream audio_;
  // Common timestamp base (90 kHz, unwrapped) and the unwrap reference.
  std::optional<std::int64_t> base_;
  std::optional<std::int64_t> last_ts_;
};

}  // namespace rx::demux
