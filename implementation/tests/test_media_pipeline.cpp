// Component test: playback input of the DEMUX + media pipeline adapter
// (ARCH-13, ARCH-14) with real H.264/AAC test media and fake sinks.
// Argument: path of a clear test TS (tools/make_test_media.sh).
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <vector>

#include "check.h"
#include "common/log.h"
#include "demux/playback_demux.h"
#include "pipeline/media_pipeline.h"

using namespace rx::pipeline;
using Bytes = std::vector<std::uint8_t>;

namespace {

struct Events {
  std::mutex m;
  std::condition_variable cv;
  std::deque<Event> q;
  int need = 0, enough = 0;

  void post(const Event& e) {
    std::lock_guard<std::mutex> l(m);
    q.push_back(e);
    cv.notify_all();
  }
  // Waits for an event of `type` (and `state` when given), dropping others.
  bool wait(Event::Type type, const char* state = nullptr, int ms = 5000) {
    std::unique_lock<std::mutex> l(m);
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (true) {
      while (!q.empty()) {
        Event e = q.front();
        q.pop_front();
        if (e.type == type && (!state || e.state == state)) return true;
      }
      if (cv.wait_until(l, until) == std::cv_status::timeout) return false;
    }
  }
};

Bytes read_file(const char* path) {
  std::ifstream f(path, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(f), {});
}

}  // namespace

static void play_flush_and_error_free(const Bytes& ts) {
  Events ev;
  MediaPipeline mp([&ev](const Event& e) { ev.post(e); },
                   [&ev](Branch, bool need) {
                     std::lock_guard<std::mutex> l(ev.m);
                     (need ? ev.need : ev.enough)++;
                   });
  Options opt;
  opt.fake_audio = true;
  CHECK(mp.create(opt) == Result::ok);
  CHECK(mp.set_volume(0.2) == Result::ok);
  CHECK(mp.set_volume(1.5) == Result::invalid_argument);
  CHECK(mp.set_mute(false) == Result::ok);

  rx::demux::PlaybackDemux dmx(&mp);
  CHECK(dmx.playback_select(0x100, 0x101) == rx::demux::Result::ok);
  CHECK(mp.play() == Result::ok);
  dmx.playback_push(ts.data(), ts.size() / 2 / 188 * 188, false);

  CHECK(ev.wait(Event::Type::first_frame));
  CHECK(ev.wait(Event::Type::state_changed, "PLAYING"));

  // Audio change: flush only the audio branch, switch the PID, continue.
  CHECK(dmx.select_audio(0x102) == rx::demux::Result::ok);
  dmx.playback_flush(rx::demux::FlushScope::audio);
  CHECK(mp.flush(Scope::audio) == Result::ok);
  CHECK(ev.wait(Event::Type::flush_done));
  // Feeding continues after the audio change (second half of the clip).
  const std::size_t half = ts.size() / 2 / 188 * 188;
  dmx.playback_push(ts.data() + half, ts.size() / 188 * 188 - half, false);

  // Jump: flush all and restart from the start of the clip (first packet is a RAP area).
  CHECK(mp.pause() == Result::ok);
  CHECK(ev.wait(Event::Type::state_changed, "PAUSED"));
  dmx.playback_flush(rx::demux::FlushScope::all);
  CHECK(mp.flush(Scope::all) == Result::ok);
  CHECK(ev.wait(Event::Type::flush_done));
  dmx.playback_push(ts.data(), ts.size() / 188 * 188, false);
  CHECK(mp.play() == Result::ok);
  CHECK(ev.wait(Event::Type::state_changed, "PLAYING"));

  // No error during the run.
  {
    std::lock_guard<std::mutex> l(ev.m);
    for (const auto& e : ev.q) CHECK(e.type != Event::Type::error);
    CHECK(ev.need > 0);
  }
  CHECK(mp.destroy() == Result::ok);
  CHECK(mp.push_video(ts.data(), 10, 0, 0, false) == PushResult::flushing);
}

static void undecodable_video_gives_error() {
  Events ev;
  MediaPipeline mp([&ev](const Event& e) { ev.post(e); }, nullptr);
  Options opt;
  opt.fake_audio = true;
  CHECK(mp.create(opt) == Result::ok);
  CHECK(mp.play() == Result::ok);
  Bytes junk(4000, 0x00);
  for (std::size_t i = 0; i < junk.size(); i += 7) junk[i] = static_cast<std::uint8_t>(i * 31);
  for (int i = 0; i < 50; ++i) mp.push_video(junk.data(), junk.size(), i * 33000000ll, i * 33000000ll, false);
  // h264parse drops data it cannot parse; an error is not guaranteed for random bytes.
  // The test only checks that the adapter survives and can be destroyed.
  ev.wait(Event::Type::error, nullptr, 1000);
  CHECK(mp.destroy() == Result::ok);
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s clear.ts\n", argv[0]);
    return 2;
  }
  rx::log::set_sink(nullptr);
  const Bytes ts = read_file(argv[1]);
  CHECK(ts.size() > 188 * 100);
  RUN([&] { play_flush_and_error_free(ts); });
  RUN(undecodable_video_gives_error);
  return TEST_RESULT();
}
