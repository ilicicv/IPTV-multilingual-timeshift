// RTSP client, protocol part of ARCH-06 (ARCH-21 RTSP / RTP interface,
// design/api/rtsp-rtp-interface.md). Requirements: TR-12, TR-13, TR-16,
// TR-17 (RTSP limits).
//
// RTSP 1.0 over TCP: SETUP and PLAY to start, OPTIONS as keepalive at half of
// the session timeout (or of `keepalive_default_s` when the server gives
// none), TEARDOWN best effort. Each request has its own response limit.
// Runs on the control thread with GIO asynchronous operations (non-blocking).
// Each request uses its own TCP connection; the session is identified by the
// `Session` header (RTSP 1.0 sessions do not depend on the TCP connection).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "common/control_loop.h"

namespace rx::rtsp {

struct RtspTimeouts {
  double response_s = 3;
  double keepalive_default_s = 60;  // session timeout assumed when the server gives none
  double teardown_s = 1;
};

struct Url {
  std::string host;
  std::uint16_t port = 554;
  bool valid = false;
};
Url parse_url(const std::string& rtsp_url);

struct Response {
  int status = -1;  // -1: no response (time-out, connection error)
  std::map<std::string, std::string> headers;  // names in lower case
};
// Parses one RTSP response head ("RTSP/1.0 200 OK\r\n...\r\n\r\n").
bool parse_response(const std::string& head, Response& out);

class RtspClient {
 public:
  using Done = std::function<void(bool ok, const std::string& cause)>;

  RtspClient(ControlContext& control, std::string subscriber_id, RtspTimeouts timeouts);
  ~RtspClient();
  RtspClient(const RtspClient&) = delete;
  RtspClient& operator=(const RtspClient&) = delete;

  // SETUP (Transport client_port=P-P+1, X-Subscriber-Id) then PLAY.
  // `after_setup` runs between the SETUP response and PLAY (the IP input is
  // opened there, ARCH-22 ordering rule 1); false fails the start.
  // `done(true)` after the 2xx PLAY response; keepalive starts then.
  void setup_and_play(const std::string& url, std::uint16_t client_port, std::function<bool()> after_setup,
                      Done done);
  // TEARDOWN, best effort with the teardown limit; `done` is always called.
  void teardown(std::function<void()> done);
  // Drops the session without a request (all pending callbacks are cancelled).
  void abort();

  // Two consecutive failed keepalives (TR-16).
  std::function<void()> on_keepalive_failed;

  bool has_session() const { return !session_.empty(); }
  const std::string& session_id() const { return session_; }

 private:
  struct Op;
  void request(const std::string& method, const std::string& extra_headers, double limit_s,
               std::function<void(const Response&)> cb);
  void start_keepalive(double session_timeout_s);
  void stop_keepalive();

  ControlContext& control_;
  std::string subscriber_;
  RtspTimeouts timeouts_;
  std::string url_;
  Url target_;
  std::string session_;
  int cseq_ = 0;
  unsigned keepalive_timer_ = 0;
  int keepalive_failures_ = 0;
  std::shared_ptr<bool> alive_;  // false after abort/destruction: callbacks do nothing
};

}  // namespace rx::rtsp
