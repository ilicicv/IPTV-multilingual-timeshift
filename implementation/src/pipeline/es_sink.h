// Elementary stream input of the media pipeline (ARCH-23 `push_video`,
// `push_audio`), called by the software DEMUX on the feeding thread.
#pragma once

#include <cstddef>
#include <cstdint>

namespace rx::pipeline {

enum class PushResult { ok, flushing };

constexpr std::int64_t kNoTime = -1;  // timestamp not present

class EsSink {
 public:
  virtual ~EsSink() = default;
  // H.264 access unit (Annex B); PTS and DTS in nanoseconds on the common base.
  virtual PushResult push_video(const std::uint8_t* data, std::size_t len, std::int64_t pts_ns,
                                std::int64_t dts_ns, bool discont) = 0;
  // AAC (ADTS) data of one PES packet; PTS in nanoseconds on the common base.
  virtual PushResult push_audio(const std::uint8_t* data, std::size_t len, std::int64_t pts_ns,
                                bool discont) = 0;
};

}  // namespace rx::pipeline
