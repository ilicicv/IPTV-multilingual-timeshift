// Component test: Media Player (ARCH-10) with the timeshift buffer, the DEMUX
// playback input and the GStreamer adapter (fake sinks), fed in real time with
// a clear test TS (12 s, 10 Mbit/s mux rate). Argument: path of the TS.
// Covers the unit/component part of FR-26, FR-28, FR-30, FR-38, FR-50, FR-84
// (check result) and the ARCH-25 operation rules.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

#include "check.h"
#include "common/control_loop.h"
#include "common/log.h"
#include "player/media_player.h"

using namespace rx::player;
using Bytes = std::vector<std::uint8_t>;

namespace {

Bytes read_file(const char* path) {
  std::ifstream f(path, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(f), {});
}

struct Recorder {
  std::vector<PlayerEvent> events;
  bool has_done(const std::string& op, Result r = Result::ok) const {
    for (const auto& e : events)
      if (e.type == PlayerEvent::Type::done && e.op == op && e.result == r) return true;
    return false;
  }
  bool has(PlayerEvent::Type t) const {
    for (const auto& e : events)
      if (e.type == t) return true;
    return false;
  }
  int count(PlayerEvent::Type t) const {
    int n = 0;
    for (const auto& e : events) n += e.type == t;
    return n;
  }
  double last_offset() const {
    for (auto it = events.rbegin(); it != events.rend(); ++it)
      if (it->type == PlayerEvent::Type::position) return it->offset_s;
    return -1;
  }
};

// Waits (running the control loop) until `pred` holds or `ms` pass.
template <class P>
bool run_until(rx::ControlLoop& loop, P pred, unsigned ms = 5000) {
  for (unsigned t = 0; t < ms; t += 20) {
    if (pred()) return true;
    loop.iterate_for(20);
  }
  return pred();
}

}  // namespace

static void player_lifecycle(const Bytes& ts) {
  rx::ControlLoop loop;
  Recorder rec;
  PlayerOptions opt;
  opt.pipeline.fake_audio = true;
  opt.descramble = [](std::uint8_t*, std::size_t) { return true; };  // clear test media
  MediaPlayer mp(loop, opt, [&rec](const PlayerEvent& e) { rec.events.push_back(e); });

  CHECK(mp.set_volume(7) == Result::invalid_argument);
  CHECK(mp.set_volume(20) == Result::ok);
  CHECK(mp.open(101, 0x100, {0x101}, 0x102) == Result::invalid_argument);
  CHECK(mp.pause() == Result::invalid_state);
  CHECK(mp.open(101, 0x100, {0x101, 0x102}, 0x101) == Result::ok);
  CHECK(mp.open(101, 0x100, {0x101, 0x102}, 0x101) == Result::invalid_state);

  // Receive thread: real-time feeding (10 Mbit/s mux rate) in 20 ms steps.
  std::atomic<bool> stop{false};
  std::thread rx([&]() {
    const std::size_t per_step = 10000000 / 8 / 50 / 188 * 188;  // 20 ms of data
    std::size_t off = 0;
    auto next = std::chrono::steady_clock::now();
    while (!stop && off + 188 <= ts.size()) {
      const std::size_t n = std::min(per_step, ts.size() / 188 * 188 - off);
      for (std::size_t g = 0; g < n; g += 7 * 188) {
        const std::size_t len = std::min<std::size_t>(7 * 188, n - g);
        mp.append(ts.data() + off + g, len, Clock::now(), false);
      }
      off += n;
      next += std::chrono::milliseconds(20);
      std::this_thread::sleep_until(next);
    }
  });

  CHECK(run_until(loop, [&] { return rec.has_done("open"); }));
  CHECK(rec.has(PlayerEvent::Type::first_frame));
  CHECK(mp.get_state().substate == Substate::LIVE);
  bool check_ok = false;
  for (const auto& e : rec.events)
    if (e.type == PlayerEvent::Type::descrambling_check) check_ok = e.check_ok;
  CHECK(check_ok);

  loop.iterate_for(1500);

  // Pause: PAUSED, position every 1 s.
  CHECK(mp.pause() == Result::ok);
  CHECK(mp.pause() == Result::invalid_state);  // one asynchronous operation at a time
  CHECK(run_until(loop, [&] { return rec.has_done("pause"); }));
  CHECK(mp.get_state().substate == Substate::PAUSED);
  const int pos_before = rec.count(PlayerEvent::Type::position);
  loop.iterate_for(2600);
  CHECK(rec.count(PlayerEvent::Type::position) >= pos_before + 2);
  // The offset is measured at the read position, which is up to the appsrc
  // queue limit (0.5 s) ahead of the shown picture.
  CHECK(rec.last_offset() > 1.2 && rec.last_offset() < 3.6);

  // Resume: TIMESHIFT, behind live.
  CHECK(mp.resume() == Result::ok);
  CHECK(run_until(loop, [&] { return rec.has_done("resume"); }));
  CHECK(mp.get_state().substate == Substate::TIMESHIFT);

  // Jump back 2 s from the current position.
  const double before = mp.get_state().offset_s;
  CHECK(mp.seek(-2) == Result::ok);
  CHECK(run_until(loop, [&] { return rec.has_done("seek"); }));
  CHECK(mp.get_state().substate == Substate::TIMESHIFT);
  const double after = mp.get_state().offset_s;
  CHECK(after > before + 1.0 && after < before + 3.6);

  // Audio change: only the audio branch is flushed.
  CHECK(mp.select_audio(0x999) == Result::invalid_argument);
  CHECK(mp.select_audio(0x102) == Result::ok);
  CHECK(run_until(loop, [&] { return rec.has_done("select_audio"); }));

  // Go live.
  CHECK(mp.go_live() == Result::ok);
  CHECK(run_until(loop, [&] { return rec.has_done("go_live"); }));
  CHECK(mp.get_state().substate == Substate::LIVE);
  CHECK(mp.get_state().offset_s < 1.0);

  // Forward jump at live: nothing changes.
  rec.events.clear();
  CHECK(mp.seek(10) == Result::ok);
  CHECK(run_until(loop, [&] { return rec.has_done("seek"); }));
  CHECK(mp.get_state().substate == Substate::LIVE);

  // Pause, then a jump that reaches live: LIVE and playing.
  CHECK(mp.pause() == Result::ok);
  CHECK(run_until(loop, [&] { return rec.has_done("pause"); }));
  loop.iterate_for(1200);
  rec.events.clear();
  CHECK(mp.seek(30) == Result::ok);
  CHECK(run_until(loop, [&] { return rec.has_done("seek"); }));
  CHECK(mp.get_state().substate == Substate::LIVE);

  for (const auto& e : rec.events) CHECK(e.type != PlayerEvent::Type::error);

  stop = true;
  rx.join();
  CHECK(mp.close() == Result::ok);
  CHECK(!mp.is_open());
  CHECK(mp.get_state().volume == 20);  // session value kept
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s clear.ts\n", argv[0]);
    return 2;
  }
  rx::log::set_sink(nullptr);
  const Bytes ts = read_file(argv[1]);
  CHECK(ts.size() > 188 * 1000);
  RUN([&] { player_lifecycle(ts); });
  return TEST_RESULT();
}
