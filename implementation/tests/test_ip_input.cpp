// Unit and component tests: IP input (ARCH-12, ARCH-22). TR-14, TR-15.
#include <gio/gio.h>

#include <chrono>
#include <vector>

#include "check.h"
#include "common/control_loop.h"
#include "common/log.h"
#include "input/ip_input.h"

using namespace rx::input;
using Bytes = std::vector<std::uint8_t>;
using std::chrono::milliseconds;

namespace {

Bytes payload(std::uint8_t tag) {
  Bytes p(kRtpPayload, tag);
  for (std::size_t i = 0; i < p.size(); i += 188) p[i] = 0x47;
  return p;
}

Bytes rtp(std::uint16_t seq, std::uint8_t tag, std::uint8_t pt = 33, std::size_t packets = 7) {
  Bytes d = {0x80, pt, static_cast<std::uint8_t>(seq >> 8), static_cast<std::uint8_t>(seq & 0xFF), 0, 0, 0, 1,
             0x11, 0x22, 0x33, 0x44};
  Bytes p(packets * 188, tag);
  for (std::size_t i = 0; i < p.size(); i += 188) p[i] = 0x47;
  d.insert(d.end(), p.begin(), p.end());
  return d;
}

struct Out {
  std::vector<std::uint8_t> tags;
  std::vector<bool> disc;
};

Reorderer make(Out& o) {
  return Reorderer([&o](const std::uint8_t* d, std::size_t n, Time, bool discont) {
    CHECK(n == kRtpPayload);
    o.tags.push_back(d[1]);
    o.disc.push_back(discont);
  });
}

const Time t0 = Clock::now();

}  // namespace

static void rtp_header_checks() {
  std::uint16_t seq = 0;
  Bytes ok = rtp(7, 1);
  CHECK(rtp_payload(ok.data(), ok.size(), seq) != nullptr && seq == 7);
  Bytes wrong_pt = rtp(1, 1, 96);
  CHECK(rtp_payload(wrong_pt.data(), wrong_pt.size(), seq) == nullptr);
  Bytes six = rtp(1, 1, 33, 6);
  CHECK(rtp_payload(six.data(), six.size(), seq) == nullptr);
  Bytes nosync = rtp(1, 1);
  nosync[12 + 188] = 0x00;
  CHECK(rtp_payload(nosync.data(), nosync.size(), seq) == nullptr);
  Bytes v1 = rtp(1, 1);
  v1[0] = 0x40;
  CHECK(rtp_payload(v1.data(), v1.size(), seq) == nullptr);
  // With one CSRC.
  Bytes csrc = rtp(9, 3);
  csrc[0] = 0x81;
  csrc.insert(csrc.begin() + 12, {0, 0, 0, 5});
  const std::uint8_t* p = rtp_payload(csrc.data(), csrc.size(), seq);
  CHECK(p != nullptr && p[1] == 3 && seq == 9);
}

static void in_order_and_reordered() {
  Out o;
  Reorderer r = make(o);
  const Bytes a = payload(1), b = payload(2), c = payload(3);
  r.push(100, a.data(), t0, t0);
  r.push(102, c.data(), t0 + milliseconds(1), t0 + milliseconds(1));  // early
  r.push(101, b.data(), t0 + milliseconds(2), t0 + milliseconds(2));  // fills the gap
  CHECK((o.tags == std::vector<std::uint8_t>{1, 2, 3}));
  CHECK((o.disc == std::vector<bool>{false, false, false}));
  CHECK(r.take_lost() == 0);
}

static void loss_after_window() {
  Out o;
  Reorderer r = make(o);
  const Bytes a = payload(1), c = payload(3), d = payload(4);
  r.push(10, a.data(), t0, t0);
  r.push(12, c.data(), t0 + milliseconds(5), t0 + milliseconds(5));
  r.expire(t0 + milliseconds(50));
  CHECK(o.tags.size() == 1);  // still waiting for 11
  r.expire(t0 + milliseconds(106));
  CHECK((o.tags == std::vector<std::uint8_t>{1, 3}));
  CHECK((o.disc == std::vector<bool>{false, true}));  // the next group carries the flag
  CHECK(r.take_lost() == 1);
  r.push(13, d.data(), t0 + milliseconds(110), t0 + milliseconds(110));
  CHECK(o.disc.back() == false);
}

static void duplicates_and_late_are_discarded() {
  Out o;
  Reorderer r = make(o);
  const Bytes a = payload(1), b = payload(2);
  r.push(5, a.data(), t0, t0);
  r.push(5, a.data(), t0, t0);  // duplicate (already released)
  r.push(7, b.data(), t0, t0);
  r.push(7, b.data(), t0, t0);  // duplicate (held)
  r.expire(t0 + milliseconds(200));
  r.push(6, a.data(), t0 + milliseconds(201), t0 + milliseconds(201));  // late
  CHECK((o.tags == std::vector<std::uint8_t>{1, 2}));
}

static void sequence_wrap() {
  Out o;
  Reorderer r = make(o);
  const Bytes a = payload(1), b = payload(2), c = payload(3);
  r.push(65534, a.data(), t0, t0);
  r.push(0, c.data(), t0, t0);
  r.push(65535, b.data(), t0, t0);
  CHECK((o.tags == std::vector<std::uint8_t>{1, 2, 3}));
}

static void udp_reception() {
  rx::ControlLoop loop;
  std::vector<Bytes> groups;
  std::vector<InputEvent::Type> events;
  IpInput in(loop, [&groups](const std::uint8_t* d, std::size_t n, Time, bool) { groups.emplace_back(d, d + n); },
             [&events](const InputEvent& e) { events.push_back(e.type); });
  std::uint16_t port = 0;
  for (std::uint16_t p = 51000; p < 51100 && port == 0; p += 2)
    if (in.input_open(p) == Result::ok) port = p;
  CHECK(port != 0);

  GSocket* s = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_UDP, nullptr);
  GInetAddress* lo = g_inet_address_new_loopback(G_SOCKET_FAMILY_IPV4);
  GSocketAddress* to = g_inet_socket_address_new(lo, port);
  for (std::uint16_t i = 0; i < 30; ++i) {
    const Bytes d = rtp(static_cast<std::uint16_t>(1000 + i), static_cast<std::uint8_t>(i));
    g_socket_send_to(s, to, reinterpret_cast<const gchar*>(d.data()), d.size(), nullptr, nullptr);
    if (i % 10 == 9) loop.iterate_for(300);
  }
  const Bytes junk = {1, 2, 3};
  g_socket_send_to(s, to, reinterpret_cast<const gchar*>(junk.data()), junk.size(), nullptr, nullptr);
  loop.iterate_for(300);
  in.input_close();
  g_object_unref(to);
  g_object_unref(lo);
  g_object_unref(s);

  CHECK(groups.size() == 30);
  CHECK(!events.empty() && events.front() == InputEvent::Type::first_data);
  int activity = 0;
  for (auto t : events) activity += t == InputEvent::Type::stream_activity;
  CHECK(activity >= 1);
}

int main() {
  rx::log::set_sink(nullptr);
  RUN(rtp_header_checks);
  RUN(in_order_and_reordered);
  RUN(loss_after_window);
  RUN(duplicates_and_late_are_discarded);
  RUN(sequence_wrap);
  RUN(udp_reception);
  return TEST_RESULT();
}
