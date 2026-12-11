#include "input/ip_input.h"

#include <gio/gio.h>
#include <sys/socket.h>

#include "common/log.h"

namespace rx::input {

const std::uint8_t* rtp_payload(const std::uint8_t* d, std::size_t len, std::uint16_t& seq) {
  if (len < 12) return nullptr;
  if ((d[0] >> 6) != 2) return nullptr;            // version 2
  if ((d[1] & 0x7F) != 33) return nullptr;         // payload type 33 (MP2T)
  std::size_t off = 12 + 4u * (d[0] & 0x0F);       // CSRC list
  if ((d[0] & 0x10) != 0) {                        // header extension
    if (len < off + 4) return nullptr;
    off += 4 + 4u * ((d[off + 2] << 8) | d[off + 3]);
  }
  std::size_t end = len;
  if ((d[0] & 0x20) != 0) {                        // padding
    const std::size_t pad = d[len - 1];
    if (pad == 0 || pad > end) return nullptr;
    end -= pad;
  }
  if (end < off || end - off != kRtpPayload) return nullptr;  // exactly 7 TS packets
  for (std::size_t i = 0; i < kRtpPayload; i += 188)
    if (d[off + i] != 0x47) return nullptr;
  seq = static_cast<std::uint16_t>((d[2] << 8) | d[3]);
  return d + off;
}

// ---------------------------------------------------------------- Reorderer

void Reorderer::push(std::uint16_t seq, const std::uint8_t* payload, Time arrival, Time now) {
  if (!have_next_) {
    have_next_ = true;
    next_ = seq;
  }
  const auto diff = static_cast<std::int16_t>(static_cast<std::uint16_t>(seq - static_cast<std::uint16_t>(next_)));
  const std::int64_t ext = next_ + diff;
  if (ext < next_) return;  // late or duplicate of an already released packet
  if (held_.count(ext)) return;  // duplicate
  held_.emplace(ext, Held{std::vector<std::uint8_t>(payload, payload + kRtpPayload), arrival});
  release_in_order();
  expire(now);
}

void Reorderer::release_in_order() {
  while (!held_.empty() && held_.begin()->first == next_) {
    Held h = std::move(held_.begin()->second);
    held_.erase(held_.begin());
    out_(h.data.data(), h.data.size(), h.arrival, discont_);
    discont_ = false;
    ++next_;
  }
}

void Reorderer::expire(Time now) {
  const auto window = std::chrono::milliseconds(kReorderWindowMs);
  // A gap whose first waiting packet is older than the window is a loss.
  while (!held_.empty() && now - held_.begin()->second.arrival >= window) {
    const std::int64_t first = held_.begin()->first;
    if (first > next_) {
      lost_ += static_cast<std::uint32_t>(first - next_);
      next_ = first;
      discont_ = true;  // the next group carries the discontinuity flag
    }
    release_in_order();
  }
}

// ---------------------------------------------------------------- IpInput

IpInput::IpInput(ControlContext& control, GroupSink sink, InputEventFn on_event)
    : control_(control), sink_(std::move(sink)), on_event_(std::move(on_event)) {}

IpInput::~IpInput() { input_close(); }

void IpInput::post(InputEvent e) {
  const unsigned gen = gen_;
  control_.post([this, gen, e]() {
    if (gen == gen_ && on_event_) on_event_(e);
  });
}

Result IpInput::input_open(std::uint16_t rtp_port) {
  input_close();
  GError* err = nullptr;
  GSocket* s = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_UDP, &err);
  if (s == nullptr) {
    g_clear_error(&err);
    return Result::socket_error;
  }
  GInetAddress* any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
  GSocketAddress* addr = g_inet_socket_address_new(any, rtp_port);
  const gboolean ok = g_socket_bind(s, addr, FALSE, &err);
  g_object_unref(addr);
  g_object_unref(any);
  if (!ok) {
    g_clear_error(&err);
    g_object_unref(s);
    return Result::socket_error;
  }
  // About 1 s at 10 Mbit/s, so that short scheduling gaps do not drop datagrams.
  g_socket_set_option(s, SOL_SOCKET, SO_RCVBUF, 2 * 1024 * 1024, nullptr);
  socket_ = s;
  cancel_ = g_cancellable_new();
  stop_ = false;
  ++gen_;
  thread_ = std::thread(&IpInput::receive_loop, this);
  return Result::ok;
}

Result IpInput::input_close() {
  if (socket_ == nullptr) return Result::ok;
  stop_ = true;
  g_cancellable_cancel(cancel_);
  if (thread_.joinable()) thread_.join();
  g_socket_close(socket_, nullptr);
  g_object_unref(socket_);
  g_object_unref(cancel_);
  socket_ = nullptr;
  cancel_ = nullptr;
  ++gen_;  // events of the closed input are dropped
  return Result::ok;
}

void IpInput::receive_loop() {
  Reorderer reorder([this](const std::uint8_t* d, std::size_t n, Time t, bool discont) { sink_(d, n, t, discont); });
  std::vector<std::uint8_t> buf(2048);
  bool first = true;
  Time last_activity{};
  Time last_loss_log{};
  std::uint32_t lost_total = 0;

  while (!stop_) {
    GError* err = nullptr;
    // Wake up at least every 20 ms to expire the reordering window.
    if (!g_socket_condition_timed_wait(socket_, G_IO_IN, 20000, cancel_, &err)) {
      const bool timeout = g_error_matches(err, G_IO_ERROR, G_IO_ERROR_TIMED_OUT);
      const bool cancelled = g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED);
      if (!timeout && !cancelled) {
        InputEvent e{InputEvent::Type::socket_error, Clock::now(), err ? err->message : "wait"};
        post(e);
      }
      g_clear_error(&err);
      if (cancelled) break;
      reorder.expire(Clock::now());
    } else {
      const gssize n = g_socket_receive(socket_, reinterpret_cast<gchar*>(buf.data()), buf.size(), cancel_, &err);
      const Time now = Clock::now();
      if (n < 0) {
        if (!g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED) &&
            !g_error_matches(err, G_IO_ERROR, G_IO_ERROR_WOULD_BLOCK)) {
          post({InputEvent::Type::socket_error, now, err ? err->message : "receive"});
        }
        g_clear_error(&err);
        continue;
      }
      std::uint16_t seq = 0;
      const std::uint8_t* payload = rtp_payload(buf.data(), static_cast<std::size_t>(n), seq);
      if (payload == nullptr) continue;  // discarded datagram
      reorder.push(seq, payload, now, now);

      if (first) {
        first = false;
        last_activity = now;
        rx::log::write("IN", "FIRST_DATA");
        post({InputEvent::Type::first_data, now, {}});
      } else if (now - last_activity >= std::chrono::milliseconds(kActivityIntervalMs)) {
        last_activity = now;
        post({InputEvent::Type::stream_activity, now, {}});
      }
    }
    lost_total += reorder.take_lost();
    // IN LOSS: at most one record per second, with the count.
    const Time now = Clock::now();
    if (lost_total > 0 && now - last_loss_log >= std::chrono::seconds(1)) {
      rx::log::write("IN", "LOSS", {{"count", std::to_string(lost_total)}});
      lost_total = 0;
      last_loss_log = now;
    }
  }
}

}  // namespace rx::input
