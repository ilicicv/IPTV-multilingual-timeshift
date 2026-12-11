// Component test: DEMUX section filters + PSI parser together, in the order
// of ARCH-29 section 5 rule 1 (PAT filter, then PMT filter on the PMT PID from
// the PAT, then ECM filter on the CA_PID from the PMT). The Zapper's role
// (opening filters, reacting to results) is played by this test.
#include "check.h"
#include "common/log.h"
#include "demux/live_demux.h"
#include "psi/psi_parser.h"
#include "ts_builder.h"

using namespace rx::demux;
using namespace rx::psi;
using tsb::Bytes;

static void push(LiveDemux& d, const Bytes& b) {
  d.live_push(b.data(), b.size(), std::chrono::steady_clock::now(), false);
}

static void start_of_s1() {
  rx::log::set_sink(nullptr);
  LiveDemux d;
  std::uint8_t cc_pat = 0, cc_pmt = 0;

  // A packet group as the headend sends it: PAT and PMT repeated.
  Bytes group = tsb::packetize(kPatPid, tsb::pat({{0, 0x10}, {101, tsb::kS1PmtPid}}), cc_pat);
  const Bytes pmt_ts = tsb::packetize(tsb::kS1PmtPid, tsb::s1_pmt(), cc_pmt);
  group.insert(group.end(), pmt_ts.begin(), pmt_ts.end());

  const ChannelId pat_ch = d.live_section_open(kPatPid, kTableIdPat);
  push(d, group);
  auto s = d.take_section();
  CHECK(s && s->channel == pat_ch);
  CHECK(!d.take_section());  // no PMT filter yet
  const auto pat = parse_pat(s->bytes, 101);
  CHECK(pat.status == Status::ok && pat.pmt_pid == tsb::kS1PmtPid);

  const ChannelId pmt_ch = d.live_section_open(pat.pmt_pid, kTableIdPmt);
  push(d, tsb::packetize(tsb::kS1PmtPid, tsb::s1_pmt(), cc_pmt));
  s = d.take_section();
  CHECK(s && s->channel == pmt_ch);
  const auto pmt = parse_pmt(s->bytes, 101);
  CHECK(pmt.status == Status::ok);
  CHECK(pmt.components.ca_pid == tsb::kS1EcmPid);
  CHECK(pmt.components.audio.size() == 2);

  const ChannelId ecm_ch = d.live_section_open(pmt.components.ca_pid, kTableIdEcm);
  CHECK(ecm_ch != kInvalidChannel);

  // Channel change: all live channels are closed (ARCH-29 section 5 rule 4).
  CHECK(d.live_channel_close(pat_ch) == Result::ok);
  CHECK(d.live_channel_close(pmt_ch) == Result::ok);
  CHECK(d.live_channel_close(ecm_ch) == Result::ok);
  push(d, group);
  CHECK(!d.take_section());
}

int main() {
  RUN(start_of_s1);
  return TEST_RESULT();
}
