// Unit tests: timeshift buffer and index (ARCH-11). T-36 unit part, TR-29
// (limits, oldest first), loss and reconnect markers, scrambled storage.
#include <chrono>
#include <vector>

#include "check.h"
#include "player/timeshift_buffer.h"

using namespace rx::player;
using Bytes = std::vector<std::uint8_t>;
using std::chrono::milliseconds;

namespace {

constexpr std::uint16_t kVideo = 0x200;
constexpr std::uint16_t kAudio = 0x101;

Bytes packet(std::uint16_t pid, bool rap, std::uint8_t tag, bool scrambled = true) {
  Bytes p(188, tag);
  p[0] = 0x47;
  p[1] = static_cast<std::uint8_t>((pid >> 8) & 0x1F);
  p[2] = static_cast<std::uint8_t>(pid & 0xFF);
  p[3] = static_cast<std::uint8_t>((scrambled ? 0x80 : 0x00) | (rap ? 0x30 : 0x10));
  if (rap) {
    p[4] = 1;
    p[5] = 0x40;
  }
  return p;
}

Bytes group(std::initializer_list<Bytes> packets) {
  Bytes g;
  for (const auto& p : packets) g.insert(g.end(), p.begin(), p.end());
  return g;
}

void add(RamTimeshiftBuffer& b, const Bytes& g, Time t, bool discont = false) {
  b.append(g.data(), g.size(), t, discont);
}

const Time t0 = Clock::now();
Time at(int ms) { return t0 + milliseconds(ms); }

}  // namespace

static void t36_last_rap_at_or_before_target() {
  RamTimeshiftBuffer b({}, kVideo);
  // Groups every 250 ms for 3 s; video RAP at 0.0, 1.0, 2.0 s.
  for (int ms = 0; ms <= 3000; ms += 250) {
    const bool rap = ms % 1000 == 0;
    add(b, group({packet(kVideo, rap, 1), packet(kAudio, false, 2)}), at(ms));
  }
  const auto pos = b.rap_at_or_before(at(1500));
  CHECK(pos.has_value());
  CHECK(pos && b.rap_time(*pos) == at(1000));
  CHECK(b.rap_at_or_before(at(1000)) == pos);            // exactly at the point
  CHECK(b.rap_time(*b.rap_at_or_before(at(2999))) == at(2000));
  CHECK(!b.rap_at_or_before(t0 - milliseconds(1)).has_value());
  CHECK(b.rap_time(*b.oldest_rap()) == at(0));
  CHECK(b.rap_time(*b.newest_rap()) == at(3000));
}

static void rap_only_on_video_pid() {
  RamTimeshiftBuffer b({}, kVideo);
  add(b, group({packet(kAudio, true, 1)}), at(0));
  CHECK(!b.oldest_rap().has_value());
  add(b, group({packet(kAudio, false, 1), packet(kVideo, true, 2)}), at(100));
  CHECK(b.oldest_rap() == Position{2});
}

static void read_returns_group_from_position() {
  RamTimeshiftBuffer b({}, kVideo);
  const Bytes g1 = group({packet(kVideo, true, 1), packet(kAudio, false, 2), packet(kAudio, false, 3)});
  const Bytes g2 = group({packet(kVideo, false, 4)});
  add(b, g1, at(0));
  add(b, g2, at(40));

  auto r = b.read(0);
  CHECK(r.status == ReadResult::Status::ok && r.data == g1 && r.next == 3 && r.arrival == at(0));
  r = b.read(1);  // from the middle of the group
  CHECK(r.status == ReadResult::Status::ok && r.data == Bytes(g1.begin() + 188, g1.end()) && r.next == 3);
  r = b.read(3);
  CHECK(r.status == ReadResult::Status::ok && r.data == g2 && r.next == 4);
  r = b.read(4);
  CHECK(r.status == ReadResult::Status::end);
}

static void stored_as_received() {  // FR-83 basis: scrambled bytes unchanged
  RamTimeshiftBuffer b({}, kVideo);
  const Bytes g = group({packet(kVideo, true, 0xAB), packet(kAudio, false, 0xCD)});
  add(b, g, at(0));
  CHECK(b.copy_range(0, 2) == g);
  CHECK((b.copy_range(0, 2)[3] & 0xC0) == 0x80);
}

static void markers() {
  RamTimeshiftBuffer b({}, kVideo);
  add(b, group({packet(kVideo, true, 1), packet(kVideo, false, 2)}), at(0));
  add(b, group({packet(kVideo, false, 3)}), at(40), /*discont=*/true);
  b.mark_reconnect();
  add(b, group({packet(kVideo, true, 4)}), at(8000));
  add(b, group({packet(kVideo, false, 5)}), at(8040));

  CHECK(!b.read(0).loss && !b.read(0).reconnect);
  CHECK(b.read(2).loss && !b.read(2).reconnect);
  CHECK(!b.read(3).loss && b.read(3).reconnect);
  CHECK(!b.read(4).loss && !b.read(4).reconnect);
}

static void marker_only_at_group_start() {
  RamTimeshiftBuffer b({}, kVideo);
  add(b, group({packet(kVideo, true, 1), packet(kVideo, false, 2)}), at(0), true);
  CHECK(b.read(0).loss);
  CHECK(!b.read(1).loss);  // entering after the marker: no loss to report
}

static void drop_by_duration() {  // TR-29, T-29 / T-35 basis
  BufferLimits lim;
  lim.duration_s = 60;
  RamTimeshiftBuffer b(lim, kVideo);
  // 90 s of groups, one per 100 ms, RAP every 1 s.
  for (int ms = 0; ms <= 90000; ms += 100) add(b, group({packet(kVideo, ms % 1000 == 0, 1)}), at(ms));
  const double span = std::chrono::duration<double>(*b.newest_time() - *b.oldest_time()).count();
  CHECK(span <= 60.0 && span >= 59.8);
  CHECK(b.read(0).status == ReadResult::Status::overwritten);
  CHECK(b.rap_time(*b.oldest_rap()) == at(30000));
  CHECK(b.rap_time(*b.oldest_rap()) >= *b.oldest_time());
  const auto off = b.offset_s(*b.oldest_rap(), b.end());
  CHECK(off && *off == 60.0);
}

static void drop_by_bytes() {  // TR-29 hard limit
  BufferLimits lim;
  lim.max_bytes = 188 * 100;
  RamTimeshiftBuffer b(lim, kVideo);
  for (int i = 0; i < 50; ++i)
    add(b, group({packet(kVideo, i % 10 == 0, 1), packet(kAudio, false, 2), packet(kAudio, false, 3)}), at(i * 10));
  CHECK(b.stored_bytes() <= lim.max_bytes);
  CHECK(b.stored_bytes() >= lim.max_bytes - 3 * 188);
  CHECK(b.end() == 150);
  CHECK(b.oldest() == 51);  // whole groups dropped
}

static void many_chunks() {  // more than one storage chunk, then drop
  BufferLimits lim;
  lim.max_bytes = 188ull * 10000;
  RamTimeshiftBuffer b(lim, kVideo);
  for (int i = 0; i < 4000; ++i) {
    Bytes g;
    for (int k = 0; k < 7; ++k) {
      const Bytes p = packet(kVideo, k == 0 && i % 30 == 0, static_cast<std::uint8_t>((i * 7 + k) & 0xFF));
      g.insert(g.end(), p.begin(), p.end());
    }
    add(b, g, at(i));
  }
  CHECK(b.end() == 28000);
  CHECK(b.stored_bytes() <= lim.max_bytes);
  const Position last = b.end() - 1;
  const auto r = b.read(last);
  CHECK(r.status == ReadResult::Status::ok && r.data.size() == 188 && r.data[10] == static_cast<std::uint8_t>(last & 0xFF));
  const auto r2 = b.read(b.oldest());
  CHECK(r2.status == ReadResult::Status::ok && r2.data[10] == static_cast<std::uint8_t>(b.oldest() & 0xFF));
}

static void empty_buffer() {
  RamTimeshiftBuffer b({}, kVideo);
  CHECK(b.empty());
  CHECK(!b.oldest_time() && !b.newest_time() && !b.oldest_rap());
  CHECK(b.read(0).status == ReadResult::Status::end);
  b.append(nullptr, 0, at(0), false);
  CHECK(b.empty());
}

int main() {
  RUN(t36_last_rap_at_or_before_target);
  RUN(rap_only_on_video_pid);
  RUN(read_returns_group_from_position);
  RUN(stored_as_received);
  RUN(markers);
  RUN(marker_only_at_group_start);
  RUN(drop_by_duration);
  RUN(drop_by_bytes);
  RUN(many_chunks);
  RUN(empty_buffer);
  return TEST_RESULT();
}
