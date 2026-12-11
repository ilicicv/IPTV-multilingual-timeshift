// Unit tests: software DEMUX live input, section filters (ARCH-13, ARCH-29
// section 3.1, TR-08, TR-28 section-filter part; ARCH-28 DMX SECTION record).
#include <string>
#include <vector>

#include "check.h"
#include "common/log.h"
#include "demux/live_demux.h"
#include "ts_builder.h"

using namespace rx::demux;
using tsb::Bytes;

namespace {

std::vector<std::string> g_log;

void capture_log() {
  g_log.clear();
  rx::log::set_sink([](const std::string& line) { g_log.push_back(line); });
}

int count_log(const std::string& needle) {
  int n = 0;
  for (const auto& l : g_log)
    if (l.find(needle) != std::string::npos) ++n;
  return n;
}

void push(LiveDemux& d, const Bytes& b, bool discont = false) {
  d.live_push(b.data(), b.size(), std::chrono::steady_clock::now(), discont);
}

std::size_t drain(LiveDemux& d) {
  std::size_t n = 0;
  while (d.take_section()) ++n;
  return n;
}

}  // namespace

static void pat_single_packet_is_delivered() {
  capture_log();
  LiveDemux d;
  const ChannelId ch = d.live_section_open(kPatPid, kTableIdPat);
  CHECK(ch != kInvalidChannel);
  const Bytes sec = tsb::pat({{101, 0x100}});
  std::uint8_t cc = 0;
  push(d, tsb::packetize(kPatPid, sec, cc));
  auto s = d.take_section();
  CHECK(s.has_value());
  if (s) {
    CHECK(s->channel == ch);
    CHECK(s->pid == kPatPid);
    CHECK(s->table_id == kTableIdPat);
    CHECK(s->bytes == sec);
  }
  CHECK(!d.take_section().has_value());
  CHECK(count_log("DMX SECTION table=PAT pid=0x0000 version=0") == 1);
}

static void section_over_several_packets() {
  LiveDemux d;
  d.live_section_open(0x0300, kTableIdEcm);
  // A private section longer than one packet.
  Bytes body(400);
  for (std::size_t i = 0; i < body.size(); ++i) body[i] = static_cast<std::uint8_t>(i);
  const Bytes sec = tsb::section(kTableIdEcm, 1, 0, body);
  std::uint8_t cc = 5;
  const Bytes ts = tsb::packetize(0x0300, sec, cc);
  CHECK(ts.size() == 3 * 188);
  // Deliver packet by packet, as separate groups.
  for (std::size_t off = 0; off < ts.size(); off += 188)
    push(d, Bytes(ts.begin() + static_cast<long>(off), ts.begin() + static_cast<long>(off + 188)));
  auto s = d.take_section();
  CHECK(s.has_value() && s->bytes == sec);
}

static void invalid_sections_are_discarded() {
  LiveDemux d;
  d.live_section_open(kPatPid, kTableIdPat);
  std::uint8_t cc = 0;

  Bytes bad_crc = tsb::pat({{101, 0x100}});
  bad_crc.back() ^= 0x01;
  push(d, tsb::packetize(kPatPid, bad_crc, cc));

  push(d, tsb::packetize(kPatPid, tsb::section(0x00, 1, 0, {0, 101, 0xE1, 0}, /*current_next=*/false), cc));
  push(d, tsb::packetize(kPatPid, tsb::section(0x00, 1, 0, {0, 101, 0xE1, 0}, true, 0, 1), cc));
  push(d, tsb::packetize(kPatPid, tsb::section(0x00, 1, 0, {0, 101, 0xE1, 0}, true, 1, 1), cc));
  // Wrong table_id for this filter.
  push(d, tsb::packetize(kPatPid, tsb::section(0x02, 1, 0, {0, 101, 0xE1, 0}), cc));

  CHECK(drain(d) == 0);

  // A valid one afterwards still passes.
  push(d, tsb::packetize(kPatPid, tsb::pat({{101, 0x100}}), cc));
  CHECK(drain(d) == 1);
}

static void other_pids_are_ignored() {
  LiveDemux d;
  d.live_section_open(kPatPid, kTableIdPat);
  std::uint8_t cc = 0;
  push(d, tsb::packetize(0x0100, tsb::pat({{101, 0x100}}), cc));
  CHECK(drain(d) == 0);
}

static void continuity_error_drops_partial_section() {
  LiveDemux d;
  d.live_section_open(0x0300, kTableIdEcm);
  const Bytes sec = tsb::section(kTableIdEcm, 1, 0, Bytes(300, 0xAB));
  std::uint8_t cc = 0;
  Bytes ts = tsb::packetize(0x0300, sec, cc);  // 2 packets, CC 0 and 1
  ts[188 + 3] = static_cast<std::uint8_t>((ts[188 + 3] & 0xF0) | 0x02);  // CC 0 -> 2: one lost
  push(d, ts);
  CHECK(drain(d) == 0);
}

static void duplicate_packet_is_ignored() {
  LiveDemux d;
  d.live_section_open(0x0300, kTableIdEcm);
  const Bytes sec = tsb::section(kTableIdEcm, 1, 0, Bytes(300, 0xAB));
  std::uint8_t cc = 0;
  const Bytes ts = tsb::packetize(0x0300, sec, cc);
  Bytes dup(ts.begin(), ts.begin() + 188);
  dup.insert(dup.end(), ts.begin(), ts.begin() + 188);  // first packet twice
  dup.insert(dup.end(), ts.begin() + 188, ts.end());
  push(d, dup);
  CHECK(drain(d) == 1);
}

static void discont_flag_drops_partial_section() {
  LiveDemux d;
  d.live_section_open(0x0300, kTableIdEcm);
  const Bytes sec = tsb::section(kTableIdEcm, 1, 0, Bytes(300, 0xAB));
  std::uint8_t cc = 0;
  const Bytes ts = tsb::packetize(0x0300, sec, cc);
  push(d, Bytes(ts.begin(), ts.begin() + 188));
  push(d, Bytes(ts.begin() + 188, ts.end()), /*discont=*/true);
  CHECK(drain(d) == 0);
}

static void pointer_field_finishes_previous_section() {
  LiveDemux d;
  d.live_section_open(0x0300, kTableIdEcm);
  const Bytes a = tsb::section(kTableIdEcm, 1, 0, Bytes(200, 0x11));  // 212 bytes
  const Bytes b = tsb::section(kTableIdEcm, 2, 0, Bytes(10, 0x22));   // 22 bytes

  // Packet 1: PUSI, pointer 0, first 183 bytes of A.
  Bytes p1{0x00};
  p1.insert(p1.end(), a.begin(), a.begin() + 183);
  // Packet 2: PUSI, pointer = rest of A (29 bytes), then B, then stuffing.
  Bytes p2{static_cast<std::uint8_t>(a.size() - 183)};
  p2.insert(p2.end(), a.begin() + 183, a.end());
  p2.insert(p2.end(), b.begin(), b.end());

  Bytes ts = tsb::raw_packet(0x0300, true, 0, p1);
  const Bytes t2 = tsb::raw_packet(0x0300, true, 1, p2);
  ts.insert(ts.end(), t2.begin(), t2.end());
  push(d, ts);

  auto s1 = d.take_section();
  auto s2 = d.take_section();
  CHECK(s1.has_value() && s1->bytes == a);
  CHECK(s2.has_value() && s2->bytes == b);
}

static void adaptation_field_is_skipped() {
  LiveDemux d;
  d.live_section_open(kPatPid, kTableIdPat);
  const Bytes sec = tsb::pat({{101, 0x100}});
  Bytes p(188, 0xFF);
  p[0] = 0x47;
  p[1] = 0x40;
  p[2] = 0x00;
  p[3] = 0x30;      // adaptation field + payload, CC 0
  p[4] = 7;         // adaptation_field_length
  p[5] = 0x00;      // flags
  p[12] = 0x00;     // pointer_field
  std::copy(sec.begin(), sec.end(), p.begin() + 13);
  push(d, p);
  auto s = d.take_section();
  CHECK(s.has_value() && s->bytes == sec);
}

static void queue_is_bounded_newest_dropped() {
  LiveDemux d;
  d.live_section_open(kPatPid, kTableIdPat);
  std::uint8_t cc = 0;
  for (int i = 0; i < 20; ++i)
    push(d, tsb::packetize(kPatPid, tsb::pat({{101, 0x100}}, static_cast<std::uint8_t>(i % 32)), cc));
  // The oldest 16 are kept: versions 0..15.
  int expected_version = 0;
  std::size_t n = 0;
  while (auto s = d.take_section()) {
    CHECK(((s->bytes[5] >> 1) & 0x1F) == expected_version);
    ++expected_version;
    ++n;
  }
  CHECK(n == kSectionQueueLimit);
}

static void closed_channel_delivers_nothing() {
  LiveDemux d;
  const ChannelId ch = d.live_section_open(kPatPid, kTableIdPat);
  CHECK(d.live_channel_close(ch) == Result::ok);
  CHECK(d.live_channel_close(ch) == Result::ok);  // unknown ID: still ok
  std::uint8_t cc = 0;
  push(d, tsb::packetize(kPatPid, tsb::pat({{101, 0x100}}), cc));
  CHECK(drain(d) == 0);
}

static void close_drops_queued_sections_of_the_channel() {  // DECISIONS.md D-04
  LiveDemux d;
  const ChannelId pat = d.live_section_open(kPatPid, kTableIdPat);
  const ChannelId pmt = d.live_section_open(0x100, kTableIdPmt);
  std::uint8_t c1 = 0, c2 = 0;
  push(d, tsb::packetize(kPatPid, tsb::pat({{101, 0x100}}), c1));
  push(d, tsb::packetize(0x100, tsb::s1_pmt(), c2));
  d.live_channel_close(pat);
  const auto s = d.take_section();
  CHECK(s && s->channel == pmt);
  CHECK(!d.take_section());
}

// DECISIONS.md D-39: a PMT that arrived with the PAT before its filter was
// opened is delivered to the new filter from the packet history.
static void new_filter_gets_recent_section() {
  LiveDemux d;
  const ChannelId pat = d.live_section_open(kPatPid, kTableIdPat);
  std::uint8_t c1 = 0, c2 = 0;
  Bytes group = tsb::packetize(kPatPid, tsb::pat({{101, 0x100}}), c1);
  const Bytes pmt_ts = tsb::packetize(0x100, tsb::s1_pmt(), c2);
  group.insert(group.end(), pmt_ts.begin(), pmt_ts.end());
  push(d, group);
  auto s = d.take_section();
  CHECK(s && s->channel == pat);
  const ChannelId pmt = d.live_section_open(0x100, kTableIdPmt);
  s = d.take_section();
  CHECK(s && s->channel == pmt && s->table_id == kTableIdPmt);
  CHECK(!d.take_section());
  // Later repetitions continue normally (no duplicate from the replay).
  push(d, tsb::packetize(0x100, tsb::s1_pmt(), c2));
  CHECK(drain(d) == 1);
}

static void history_is_old_or_cleared() {
  std::uint8_t c1 = 0, c2 = 0;
  {  // packets older than the window are not replayed
    LiveDemux d;
    const Bytes ts = tsb::packetize(0x100, tsb::s1_pmt(), c2);
    d.live_push(ts.data(), ts.size(), std::chrono::steady_clock::now() - std::chrono::seconds(1), false);
    d.live_section_open(0x100, kTableIdPmt);
    CHECK(drain(d) == 0);
  }
  {  // closing a channel (end of a stream) empties the history
    LiveDemux d;
    const ChannelId pat = d.live_section_open(kPatPid, kTableIdPat);
    push(d, tsb::packetize(0x100, tsb::s1_pmt(), c2));
    d.live_channel_close(pat);
    d.live_section_open(0x100, kTableIdPmt);
    CHECK(drain(d) == 0);
  }
  {  // a discontinuity empties the history
    LiveDemux d;
    push(d, tsb::packetize(0x100, tsb::s1_pmt(), c2));
    push(d, tsb::packetize(kPatPid, tsb::pat({{101, 0x100}}), c1), true);
    d.live_section_open(0x100, kTableIdPmt);
    CHECK(drain(d) == 0);
  }
  {  // scrambled packets are not kept
    LiveDemux d;
    Bytes ts = tsb::packetize(0x100, tsb::s1_pmt(), c2);
    ts[3] = static_cast<std::uint8_t>(ts[3] | 0x80);
    push(d, ts);
    d.live_section_open(0x100, kTableIdPmt);
    CHECK(drain(d) == 0);
  }
}

static void invalid_pid_is_refused() {
  LiveDemux d;
  CHECK(d.live_section_open(0x2000, kTableIdPat) == kInvalidChannel);
}

static void scrambled_or_corrupt_packet_is_ignored() {
  LiveDemux d;
  d.live_section_open(kPatPid, kTableIdPat);
  std::uint8_t cc = 0;
  Bytes ts = tsb::packetize(kPatPid, tsb::pat({{101, 0x100}}), cc);
  ts[3] |= 0x80;  // transport_scrambling_control = 10
  push(d, ts);
  Bytes ts2 = tsb::packetize(kPatPid, tsb::pat({{101, 0x100}}), cc);
  ts2[1] |= 0x80;  // transport_error_indicator
  push(d, ts2);
  CHECK(drain(d) == 0);
}

static void log_first_section_and_pmt_version_change() {
  capture_log();
  LiveDemux d;
  d.live_section_open(kPatPid, kTableIdPat);
  d.live_section_open(tsb::kS1PmtPid, kTableIdPmt);
  std::uint8_t cc_pat = 0, cc_pmt = 0;
  for (int i = 0; i < 3; ++i) {
    push(d, tsb::packetize(kPatPid, tsb::pat({{101, tsb::kS1PmtPid}}), cc_pat));
    push(d, tsb::packetize(tsb::kS1PmtPid, tsb::s1_pmt(0), cc_pmt));
  }
  push(d, tsb::packetize(tsb::kS1PmtPid, tsb::s1_pmt(1), cc_pmt));
  push(d, tsb::packetize(tsb::kS1PmtPid, tsb::s1_pmt(1), cc_pmt));
  CHECK(count_log("DMX SECTION table=PAT pid=0x0000 version=0") == 1);
  CHECK(count_log("DMX SECTION table=PMT pid=0x0100 version=0") == 1);
  CHECK(count_log("DMX SECTION table=PMT pid=0x0100 version=1") == 1);
  CHECK(count_log("DMX SECTION") == 3);
}

int main() {
  RUN(pat_single_packet_is_delivered);
  RUN(section_over_several_packets);
  RUN(invalid_sections_are_discarded);
  RUN(other_pids_are_ignored);
  RUN(continuity_error_drops_partial_section);
  RUN(duplicate_packet_is_ignored);
  RUN(discont_flag_drops_partial_section);
  RUN(pointer_field_finishes_previous_section);
  RUN(adaptation_field_is_skipped);
  RUN(queue_is_bounded_newest_dropped);
  RUN(closed_channel_delivers_nothing);
  RUN(close_drops_queued_sections_of_the_channel);
  RUN(new_filter_gets_recent_section);
  RUN(history_is_old_or_cleared);
  RUN(invalid_pid_is_refused);
  RUN(scrambled_or_corrupt_packet_is_ignored);
  RUN(log_first_section_and_pmt_version_change);
  return TEST_RESULT();
}
