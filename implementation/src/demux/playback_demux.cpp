#include "demux/playback_demux.h"

#include <cstdlib>
#include <string>

#include "common/log.h"

namespace rx::demux {
namespace {

constexpr std::size_t kTs = 188;
constexpr std::size_t kMaxPes = 4 * 1024 * 1024;  // guard against unbounded growth
constexpr std::int64_t kWrap = 1ll << 33;

std::uint64_t read_ts(const std::uint8_t* b) {
  return (static_cast<std::uint64_t>((b[0] >> 1) & 0x07) << 30) |
         (static_cast<std::uint64_t>(b[1]) << 22) | (static_cast<std::uint64_t>(b[2] >> 1) << 15) |
         (static_cast<std::uint64_t>(b[3]) << 7) | static_cast<std::uint64_t>(b[4] >> 1);
}

void log_pids(std::uint16_t v, std::uint16_t a) {
  rx::log::write("DMX", "PLAYBACK_PIDS",
                 {{"video_pid", rx::log::hex(v)}, {"audio_pid", rx::log::hex(a)}});
}

}  // namespace

Result PlaybackDemux::playback_select(std::uint16_t video_pid, std::uint16_t audio_pid) {
  if (video_pid > 0x1FFF || audio_pid > 0x1FFF || video_pid == audio_pid) return Result::invalid_argument;
  std::lock_guard<std::mutex> lock(mutex_);
  video_ = Stream{};
  audio_ = Stream{};
  video_.pid = video_pid;
  video_.selected = true;
  audio_.pid = audio_pid;
  audio_.selected = true;
  base_.reset();
  last_ts_.reset();
  log_pids(video_pid, audio_pid);
  return Result::ok;
}

Result PlaybackDemux::select_audio(std::uint16_t audio_pid) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!video_.selected || audio_pid > 0x1FFF || audio_pid == video_.pid) return Result::invalid_argument;
  audio_.drop();  // the incomplete PES of the old PID is dropped
  audio_.pid = audio_pid;
  log_pids(video_.pid, audio_pid);
  return Result::ok;
}

Result PlaybackDemux::playback_flush(FlushScope which) {
  std::lock_guard<std::mutex> lock(mutex_);
  audio_.drop();
  audio_.discont_next = false;
  if (which == FlushScope::all) {
    video_.drop();
    video_.discont_next = false;
    base_.reset();  // a new common base after the flush
    last_ts_.reset();
  }
  rx::log::write("DMX", "PLAYBACK_FLUSH", {{"which", which == FlushScope::all ? "all" : "audio"}});
  return Result::ok;
}

void PlaybackDemux::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  video_ = Stream{};
  audio_ = Stream{};
  base_.reset();
  last_ts_.reset();
}

Result PlaybackDemux::playback_push(const std::uint8_t* data, std::size_t len, bool discont) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (discont) {
    // Drop the incomplete PES and mark the next buffer of each stream; no flush.
    for (Stream* s : {&video_, &audio_}) {
      s->drop();
      s->discont_next = true;
    }
  }
  for (std::size_t off = 0; off + kTs <= len; off += kTs) packet(data + off);
  return Result::ok;
}

void PlaybackDemux::packet(const std::uint8_t* p) {
  if (p[0] != 0x47 || (p[1] & 0x80) != 0) return;
  const std::uint16_t pid = static_cast<std::uint16_t>(((p[1] & 0x1F) << 8) | p[2]);
  Stream* s = nullptr;
  bool video = false;
  if (video_.selected && pid == video_.pid) {
    s = &video_;
    video = true;
  } else if (audio_.selected && pid == audio_.pid) {
    s = &audio_;
  } else {
    return;  // all other PIDs are dropped
  }
  const unsigned afc = (p[3] >> 4) & 0x03;
  if (afc == 0x0 || afc == 0x2) return;
  std::size_t off = 4;
  if (afc == 0x3) off += 1 + static_cast<std::size_t>(p[4]);
  if (off >= kTs) return;
  on_payload(*s, video, p + off, kTs - off, (p[1] & 0x40) != 0);
}

void PlaybackDemux::on_payload(Stream& s, bool video, const std::uint8_t* d, std::size_t n, bool pusi) {
  if (pusi) {
    if (s.active) emit(s, video);  // the previous PES ends at the next start
    s.pes.assign(d, d + n);
    s.active = true;
    note_base(s.pes);
  } else if (s.active) {
    s.pes.insert(s.pes.end(), d, d + n);
  } else {
    return;  // wait for a PES start
  }
  if (s.pes.size() > kMaxPes) {
    s.drop();
    return;
  }
  // A PES with a known length is complete as soon as it has all its bytes.
  if (s.pes.size() >= 6) {
    const std::size_t pes_len = static_cast<std::size_t>((s.pes[4] << 8) | s.pes[5]);
    if (pes_len != 0 && s.pes.size() >= 6 + pes_len) {
      s.pes.resize(6 + pes_len);
      emit(s, video);
    }
  }
}

std::int64_t PlaybackDemux::unwrap(std::uint64_t ts33) {
  std::int64_t v = static_cast<std::int64_t>(ts33);
  if (last_ts_) {
    // PTS wrap-around at 2^33: of the candidates near the previous value, take the closest.
    std::int64_t epoch = *last_ts_ >= 0 ? *last_ts_ / kWrap : (*last_ts_ - kWrap + 1) / kWrap;
    std::int64_t best = epoch * kWrap + v;
    for (std::int64_t c : {best - kWrap, best + kWrap})
      if (std::llabs(c - *last_ts_) < std::llabs(best - *last_ts_)) best = c;
    v = best;
  }
  last_ts_ = v;
  return v;
}

// The common base is the first PTS or DTS of either stream after flush(all),
// in the order in which the PES packets start (the first packet after a jump
// is the video random access point).
void PlaybackDemux::note_base(const std::vector<std::uint8_t>& b) {
  if (base_ || b.size() < 14 || b[0] != 0 || b[1] != 0 || b[2] != 1) return;
  const unsigned flags = b[7] >> 6;
  if (flags == 0x3 && b.size() >= 19) {
    base_ = unwrap(read_ts(&b[14]));
  } else if (flags & 0x2) {
    base_ = unwrap(read_ts(&b[9]));
  }
}

std::int64_t PlaybackDemux::to_ns(std::int64_t ts90k) const {
  return (ts90k - *base_) * 100000 / 9;
}

void PlaybackDemux::emit(Stream& s, bool video) {
  std::vector<std::uint8_t> pes;
  pes.swap(s.pes);
  s.active = false;
  const std::uint8_t* b = pes.data();
  if (pes.size() < 9 || b[0] != 0 || b[1] != 0 || b[2] != 1) return;  // not a PES start
  const unsigned flags = b[7] >> 6;
  const std::size_t hdr = 9 + static_cast<std::size_t>(b[8]);
  if (hdr > pes.size()) return;

  std::int64_t pts = rx::pipeline::kNoTime, dts = rx::pipeline::kNoTime;
  std::optional<std::int64_t> p90, d90;
  if ((flags & 0x2) && pes.size() >= 14) p90 = unwrap(read_ts(b + 9));
  if (flags == 0x3 && pes.size() >= 19) d90 = unwrap(read_ts(b + 14));

  if (!base_ && (p90 || d90)) base_ = d90 ? *d90 : *p90;  // header was not in the first packet
  if (base_) {
    // A timestamp before the common base would be negative; such buffers
    // (audio ahead of the first video picture after a jump, which cannot be
    // played in sync anyway) are dropped (DECISIONS.md D-14).
    if ((p90 && *p90 < *base_) || (d90 && *d90 < *base_)) return;
    if (p90) pts = to_ns(*p90);
    if (d90) dts = to_ns(*d90);
  }

  const std::uint8_t* es = b + hdr;
  const std::size_t es_len = pes.size() - hdr;
  if (es_len == 0) return;
  const bool discont = s.discont_next;
  s.discont_next = false;
  if (video) {
    sink_->push_video(es, es_len, pts, dts, discont);
  } else {
    sink_->push_audio(es, es_len, pts, discont);
  }
}

}  // namespace rx::demux
