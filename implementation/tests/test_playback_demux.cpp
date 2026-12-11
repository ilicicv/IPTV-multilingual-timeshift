// Unit tests: software DEMUX playback input (ARCH-29 section 3.2) and the
// live record channel (section 3.1). TR-28, TR-34, FR-60 basis.
#include <string>
#include <vector>

#include "check.h"
#include "common/log.h"
#include "demux/live_demux.h"
#include "demux/playback_demux.h"
#include "ts_builder.h"

using namespace rx::demux;
using rx::pipeline::PushResult;
using Bytes = std::vector<std::uint8_t>;

namespace {

constexpr std::uint16_t kV = 0x200, kEng = 257, kSrp = 258;

struct Buf {
  bool video;
  Bytes data;
  std::int64_t pts, dts;
  bool discont;
};

struct FakeSink : rx::pipeline::EsSink {
  std::vector<Buf> out;
  PushResult push_video(const std::uint8_t* d, std::size_t n, std::int64_t pts, std::int64_t dts,
                        bool discont) override {
    out.push_back({true, Bytes(d, d + n), pts, dts, discont});
    return PushResult::ok;
  }
  PushResult push_audio(const std::uint8_t* d, std::size_t n, std::int64_t pts, bool discont) override {
    out.push_back({false, Bytes(d, d + n), pts, rx::pipeline::kNoTime, discont});
    return PushResult::ok;
  }
};

void put_ts(Bytes& b, unsigned prefix, std::uint64_t ts) {
  b.push_back(static_cast<std::uint8_t>((prefix << 4) | (((ts >> 30) & 0x07) << 1) | 1));
  b.push_back(static_cast<std::uint8_t>(ts >> 22));
  b.push_back(static_cast<std::uint8_t>(((ts >> 15) & 0x7F) << 1 | 1));
  b.push_back(static_cast<std::uint8_t>(ts >> 7));
  b.push_back(static_cast<std::uint8_t>((ts & 0x7F) << 1 | 1));
}

// PES with PTS (and DTS); `bounded` sets PES_packet_length (audio style).
Bytes pes(std::uint8_t stream_id, const Bytes& es, std::int64_t pts, std::int64_t dts, bool bounded) {
  Bytes h;
  if (dts >= 0) {
    put_ts(h, 0x3, static_cast<std::uint64_t>(pts));
    put_ts(h, 0x1, static_cast<std::uint64_t>(dts));
  } else if (pts >= 0) {
    put_ts(h, 0x2, static_cast<std::uint64_t>(pts));
  }
  const unsigned flags = dts >= 0 ? 0xC0 : (pts >= 0 ? 0x80 : 0x00);
  Bytes p = {0, 0, 1, stream_id, 0, 0, 0x80, static_cast<std::uint8_t>(flags), static_cast<std::uint8_t>(h.size())};
  p.insert(p.end(), h.begin(), h.end());
  p.insert(p.end(), es.begin(), es.end());
  if (bounded) {
    const std::size_t len = p.size() - 6;
    p[4] = static_cast<std::uint8_t>(len >> 8);
    p[5] = static_cast<std::uint8_t>(len & 0xFF);
  }
  return p;
}

// TS packets of one PES; the last packet is padded with an adaptation field.
Bytes packets(std::uint16_t pid, const Bytes& data, std::uint8_t& cc) {
  Bytes out;
  std::size_t pos = 0;
  bool first = true;
  while (pos < data.size()) {
    const std::size_t left = data.size() - pos;
    Bytes p(188, 0xFF);
    p[0] = 0x47;
    p[1] = static_cast<std::uint8_t>((first ? 0x40 : 0) | (pid >> 8));
    p[2] = static_cast<std::uint8_t>(pid & 0xFF);
    std::size_t off = 4;
    if (left < 184) {
      p[3] = static_cast<std::uint8_t>(0x30 | (cc & 0x0F));
      const std::size_t af = 183 - left;
      p[4] = static_cast<std::uint8_t>(af);
      if (af > 0) p[5] = 0x00;
      off = 5 + af;
    } else {
      p[3] = static_cast<std::uint8_t>(0x10 | (cc & 0x0F));
    }
    cc = static_cast<std::uint8_t>((cc + 1) & 0x0F);
    const std::size_t take = std::min(left, 188 - off);
    std::copy(data.begin() + static_cast<long>(pos), data.begin() + static_cast<long>(pos + take),
              p.begin() + static_cast<long>(off));
    pos += take;
    first = false;
    out.insert(out.end(), p.begin(), p.end());
  }
  return out;
}

Bytes es(std::size_t n, std::uint8_t v) { return Bytes(n, v); }

void push(PlaybackDemux& d, const Bytes& b, bool discont = false) { d.playback_push(b.data(), b.size(), discont); }

constexpr std::int64_t kMs = 90;  // 90 kHz ticks per millisecond

}  // namespace

static void video_and_audio_on_common_base() {
  rx::log::set_sink(nullptr);
  FakeSink sink;
  PlaybackDemux d(&sink);
  CHECK(d.playback_select(kV, kEng) == Result::ok);
  std::uint8_t cv = 0, ca = 0, cs = 0;
  const std::int64_t t0 = 900000;  // 10 s
  Bytes ts;
  auto add = [&ts](const Bytes& b) { ts.insert(ts.end(), b.begin(), b.end()); };
  add(packets(kV, pes(0xE0, es(400, 0x11), t0 + 80 * kMs, t0, false), cv));   // base = DTS t0
  add(packets(kEng, pes(0xC0, es(300, 0x22), t0 + 10 * kMs, -1, true), ca));
  add(packets(kSrp, pes(0xC0, es(300, 0x33), t0 + 10 * kMs, -1, true), cs));  // not selected
  add(packets(kV, pes(0xE0, es(50, 0x44), t0 + 113 * kMs, t0 + 33 * kMs, false), cv));
  add(packets(kV, pes(0xE0, es(10, 0x55), t0 + 146 * kMs, t0 + 66 * kMs, false), cv));  // ends the previous
  push(d, ts);

  CHECK(sink.out.size() == 3);
  if (sink.out.size() == 3) {
    CHECK(!sink.out[0].video && sink.out[0].data == es(300, 0x22) && sink.out[0].pts == 10000000);
    CHECK(sink.out[1].video && sink.out[1].data == es(400, 0x11));
    CHECK(sink.out[1].dts == 0 && sink.out[1].pts == 80000000);
    CHECK(sink.out[2].video && sink.out[2].dts == 33000000 && sink.out[2].pts == 113000000);
    for (const auto& b : sink.out) CHECK(!b.discont);
  }
}

static void audio_before_base_is_dropped() {
  FakeSink sink;
  PlaybackDemux d(&sink);
  d.playback_select(kV, kEng);
  std::uint8_t cv = 0, ca = 0;
  Bytes ts = packets(kV, pes(0xE0, es(100, 1), 1000 * kMs, 960 * kMs, false), cv);
  const Bytes a = packets(kEng, pes(0xC0, es(100, 2), 950 * kMs, -1, true), ca);  // before base
  ts.insert(ts.end(), a.begin(), a.end());
  push(d, ts);
  CHECK(sink.out.empty());
}

static void pts_wrap_around() {
  FakeSink sink;
  PlaybackDemux d(&sink);
  d.playback_select(kV, kEng);
  std::uint8_t ca = 0;
  const std::int64_t near_end = (1ll << 33) - 45 * kMs;
  push(d, packets(kEng, pes(0xC0, es(10, 1), near_end, -1, true), ca));
  push(d, packets(kEng, pes(0xC0, es(10, 2), 45 * kMs, -1, true), ca));  // after the wrap
  CHECK(sink.out.size() == 2);
  if (sink.out.size() == 2) CHECK(sink.out[0].pts == 0 && sink.out[1].pts == 90000000);
}

static void discont_drops_incomplete_pes_and_marks_next() {
  FakeSink sink;
  PlaybackDemux d(&sink);
  d.playback_select(kV, kEng);
  std::uint8_t cv = 0, ca = 0;
  Bytes v1 = packets(kV, pes(0xE0, es(400, 1), 100 * kMs, 100 * kMs, false), cv);  // 3 packets
  push(d, Bytes(v1.begin(), v1.begin() + 188));  // only the first packet
  // Loss: the rest never arrives; the next data is pushed with discont.
  Bytes next = packets(kV, pes(0xE0, es(20, 2), 133 * kMs, 133 * kMs, false), cv);
  const Bytes a = packets(kEng, pes(0xC0, es(20, 3), 140 * kMs, -1, true), ca);
  next.insert(next.end(), a.begin(), a.end());
  const Bytes v3 = packets(kV, pes(0xE0, es(20, 4), 166 * kMs, 166 * kMs, false), cv);
  next.insert(next.end(), v3.begin(), v3.end());
  push(d, next, /*discont=*/true);

  CHECK(sink.out.size() == 2);
  if (sink.out.size() == 2) {
    CHECK(!sink.out[0].video && sink.out[0].discont);                       // audio: first after the gap
    CHECK(sink.out[1].video && sink.out[1].discont && sink.out[1].data == es(20, 2));  // incomplete PES dropped
  }
}

static void select_audio_switches_channel_only() {  // TR-34
  std::vector<std::string> log;
  rx::log::set_sink([&log](const std::string& l) { log.push_back(l); });
  FakeSink sink;
  PlaybackDemux d(&sink);
  d.playback_select(kV, kEng);
  std::uint8_t cv = 0, ca = 0, cs = 0;
  push(d, packets(kV, pes(0xE0, es(10, 1), 100 * kMs, 100 * kMs, false), cv));
  Bytes eng = packets(kEng, pes(0xC0, es(300, 2), 110 * kMs, -1, true), ca);
  push(d, Bytes(eng.begin(), eng.begin() + 188));  // incomplete eng PES
  CHECK(d.select_audio(kSrp) == Result::ok);
  CHECK(d.playback_flush(FlushScope::audio) == Result::ok);
  push(d, Bytes(eng.begin() + 188, eng.end()));  // rest of eng: ignored now
  push(d, packets(kSrp, pes(0xC0, es(20, 3), 120 * kMs, -1, true), cs));
  push(d, packets(kV, pes(0xE0, es(10, 4), 133 * kMs, 133 * kMs, false), cv));
  rx::log::set_sink(nullptr);

  // video 1 (ended by video 4), srp 3; no eng data.
  CHECK(sink.out.size() == 2);
  for (const auto& b : sink.out) CHECK(b.data != es(300, 2));
  if (sink.out.size() == 2) {
    CHECK(!sink.out[0].video && sink.out[0].data == es(20, 3) && sink.out[0].pts == 20000000);  // base kept
    CHECK(sink.out[1].video && sink.out[1].data == es(10, 1));
  }
  bool pids = false, flush = false;
  for (const auto& l : log) {
    pids |= l.find("DMX PLAYBACK_PIDS video_pid=0x0200 audio_pid=0x0102") != std::string::npos;
    flush |= l.find("DMX PLAYBACK_FLUSH which=audio") != std::string::npos;
  }
  CHECK(pids && flush);
  CHECK(d.select_audio(kV) == Result::invalid_argument);
  CHECK(d.select_audio(0x2000) == Result::invalid_argument);
}

static void flush_all_restarts_base() {
  FakeSink sink;
  PlaybackDemux d(&sink);
  d.playback_select(kV, kEng);
  std::uint8_t ca = 0;
  push(d, packets(kEng, pes(0xC0, es(10, 1), 1000 * kMs, -1, true), ca));
  d.playback_flush(FlushScope::all);
  push(d, packets(kEng, pes(0xC0, es(10, 2), 5000 * kMs, -1, true), ca));
  CHECK(sink.out.size() == 2);
  if (sink.out.size() == 2) CHECK(sink.out[0].pts == 0 && sink.out[1].pts == 0);
}

static void select_rejects_bad_pids() {
  FakeSink sink;
  PlaybackDemux d(&sink);
  CHECK(d.select_audio(kEng) == Result::invalid_argument);  // nothing selected
  CHECK(d.playback_select(kV, kV) == Result::invalid_argument);
  CHECK(d.playback_select(0x2000, kEng) == Result::invalid_argument);
}

static void record_channel_passes_groups_unchanged() {  // TR-28 record channel
  LiveDemux d;
  std::vector<Bytes> groups;
  std::vector<bool> disconts;
  const ChannelId ch = d.live_record_open([&](const std::uint8_t* p, std::size_t n, ArrivalTime, bool disc) {
    groups.emplace_back(p, p + n);
    disconts.push_back(disc);
  });
  CHECK(ch != kInvalidChannel);
  Bytes g(7 * 188, 0xAA);
  for (int i = 0; i < 7; ++i) g[i * 188] = 0x47;
  d.live_push(g.data(), g.size(), std::chrono::steady_clock::now(), false);
  d.live_push(g.data(), 188, std::chrono::steady_clock::now(), true);
  CHECK(groups.size() == 2 && groups[0] == g && disconts[1]);
  d.live_channel_close(ch);
  d.live_push(g.data(), g.size(), std::chrono::steady_clock::now(), false);
  CHECK(groups.size() == 2);
}

int main() {
  RUN(video_and_audio_on_common_base);
  RUN(audio_before_base_is_dropped);
  RUN(pts_wrap_around);
  RUN(discont_drops_incomplete_pes_and_marks_next);
  RUN(select_audio_switches_channel_only);
  RUN(flush_all_restarts_base);
  RUN(select_rejects_bad_pids);
  RUN(record_channel_passes_groups_unchanged);
  return TEST_RESULT();
}
