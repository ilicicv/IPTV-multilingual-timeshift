// Unit and component tests: RTSP client (ARCH-06 protocol part, ARCH-21).
// TR-12, TR-13, TR-16, TR-17 (response limit). A scripted TCP server runs on
// its own thread.
#include <gio/gio.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "common/control_loop.h"
#include "common/log.h"
#include "rtsp/rtsp_client.h"

using namespace rx::rtsp;

namespace {

// Answers each connection with the reply chosen by `mode` for the request method.
struct FakeServer {
  GSocketListener* listener = g_socket_listener_new();
  GCancellable* cancel = g_cancellable_new();
  std::uint16_t port = 0;
  std::thread th;
  std::atomic<bool> stop{false};
  std::mutex m;
  std::vector<std::string> requests;
  std::atomic<int> options_status{200};  // 0 = do not answer
  std::atomic<bool> answer_setup{true};

  FakeServer() {
    port = g_socket_listener_add_any_inet_port(listener, nullptr, nullptr);
    th = std::thread([this] { loop(); });
  }
  ~FakeServer() {
    stop = true;
    g_cancellable_cancel(cancel);
    th.join();
    g_socket_listener_close(listener);
    g_object_unref(listener);
    g_object_unref(cancel);
  }
  void loop() {
    while (!stop) {
      GSocketConnection* c = g_socket_listener_accept(listener, nullptr, cancel, nullptr);
      if (!c) break;
      std::string req;
      char buf[1024];
      GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(c));
      while (req.find("\r\n\r\n") == std::string::npos) {
        const gssize n = g_input_stream_read(in, buf, sizeof buf, nullptr, nullptr);
        if (n <= 0) break;
        req.append(buf, static_cast<std::size_t>(n));
      }
      {
        std::lock_guard<std::mutex> l(m);
        requests.push_back(req);
      }
      const std::string cseq = header(req, "CSeq");
      std::string reply;
      if (req.rfind("SETUP", 0) == 0) {
        if (answer_setup)
          reply = "RTSP/1.0 200 OK\r\nCSeq: " + cseq + "\r\nSession: 7A3F01;timeout=2\r\n\r\n";
      } else if (req.rfind("OPTIONS", 0) == 0) {
        if (options_status != 0)
          reply = "RTSP/1.0 " + std::to_string(options_status.load()) + " X\r\nCSeq: " + cseq + "\r\n\r\n";
      } else {
        reply = "RTSP/1.0 200 OK\r\nCSeq: " + cseq + "\r\nSession: 7A3F01\r\n\r\n";
      }
      if (!reply.empty()) {
        g_output_stream_write_all(g_io_stream_get_output_stream(G_IO_STREAM(c)), reply.data(), reply.size(),
                                  nullptr, nullptr, nullptr);
        g_io_stream_close(G_IO_STREAM(c), nullptr, nullptr);
      } else {
        g_usleep(1500 * 1000);  // no answer
        g_io_stream_close(G_IO_STREAM(c), nullptr, nullptr);
      }
      g_object_unref(c);
    }
  }
  static std::string header(const std::string& req, const std::string& name) {
    const std::size_t p = req.find(name + ": ");
    if (p == std::string::npos) return "";
    const std::size_t s = p + name.size() + 2;
    return req.substr(s, req.find("\r\n", s) - s);
  }
  std::vector<std::string> reqs() {
    std::lock_guard<std::mutex> l(m);
    return requests;
  }
};

template <class P>
bool run_until(rx::ControlLoop& loop, P pred, unsigned ms) {
  for (unsigned t = 0; t < ms; t += 20) {
    if (pred()) return true;
    loop.iterate_for(20);
  }
  return pred();
}

}  // namespace

static void url_and_response_parsing() {
  Url u = parse_url("rtsp://192.168.1.10:8554/svc/101");
  CHECK(u.valid && u.host == "192.168.1.10" && u.port == 8554);
  u = parse_url("rtsp://headend/svc/1");
  CHECK(u.valid && u.host == "headend" && u.port == 554);
  CHECK(!parse_url("http://x/y").valid);
  CHECK(!parse_url("rtsp://:80/y").valid);
  CHECK(!parse_url("rtsp://h:99999/y").valid);
  Response r;
  CHECK(parse_response("RTSP/1.0 454 Session Not Found\r\nCSeq: 3\r\nsession: abc\r\n\r\n", r));
  CHECK(r.status == 454 && r.headers["cseq"] == "3" && r.headers["session"] == "abc");
  CHECK(!parse_response("HTTP/1.1 200 OK\r\n\r\n", r));
}

static void setup_play_keepalive_teardown() {
  rx::log::set_sink(nullptr);
  FakeServer srv;
  rx::ControlLoop loop;
  RtspTimeouts t;
  t.response_s = 1;
  RtspClient c(loop, "12345", t);
  int failed = 0;
  c.on_keepalive_failed = [&failed] { ++failed; };
  const std::string url = "rtsp://127.0.0.1:" + std::to_string(srv.port) + "/svc/101";

  bool done = false, ok = false;
  c.setup_and_play(url, 50000, nullptr, [&](bool o, const std::string&) {
    done = true;
    ok = o;
  });
  CHECK(run_until(loop, [&] { return done; }, 3000));
  CHECK(ok && c.session_id() == "7A3F01");

  auto r = srv.reqs();
  CHECK(r.size() == 2);
  if (r.size() == 2) {
    CHECK(r[0].rfind("SETUP " + url + " RTSP/1.0\r\n", 0) == 0);
    CHECK(r[0].find("CSeq: 1\r\n") != std::string::npos);
    CHECK(r[0].find("Transport: RTP/AVP;unicast;client_port=50000-50001\r\n") != std::string::npos);
    CHECK(r[0].find("X-Subscriber-Id: 12345\r\n") != std::string::npos);
    CHECK(r[0].find("Session:") == std::string::npos);
    CHECK(r[1].rfind("PLAY " + url, 0) == 0 && r[1].find("CSeq: 2\r\n") != std::string::npos);
    CHECK(r[1].find("Session: 7A3F01\r\n") != std::string::npos);
    CHECK(r[1].find("X-Subscriber-Id") == std::string::npos);  // only in SETUP
  }

  // Session timeout 2 s: keepalive every 1 s.
  loop.iterate_for(2300);
  int options = 0;
  for (const auto& q : srv.reqs()) options += q.rfind("OPTIONS", 0) == 0;
  CHECK(options == 2);
  CHECK(failed == 0);

  // Two consecutive failed keepalives.
  srv.options_status = 454;
  CHECK(run_until(loop, [&] { return failed == 1; }, 3500));

  bool torn = false;
  c.teardown([&] { torn = true; });
  CHECK(run_until(loop, [&] { return torn; }, 2000));
  CHECK(srv.reqs().back().rfind("TEARDOWN", 0) == 0);
  CHECK(!c.has_session());
}

static void setup_without_response_times_out() {
  FakeServer srv;
  srv.answer_setup = false;
  rx::ControlLoop loop;
  RtspTimeouts t;
  t.response_s = 0.5;
  RtspClient c(loop, "12345", t);
  bool done = false, ok = true;
  std::string cause;
  const auto start = std::chrono::steady_clock::now();
  c.setup_and_play("rtsp://127.0.0.1:" + std::to_string(srv.port) + "/svc/1", 50000, nullptr,
                   [&](bool o, const std::string& cs) {
                     done = true;
                     ok = o;
                     cause = cs;
                   });
  CHECK(run_until(loop, [&] { return done; }, 2000));
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  CHECK(!ok && cause == "setup_timeout");
  CHECK(s >= 0.45 && s < 0.9);
}

static void connection_refused_and_abort() {
  rx::ControlLoop loop;
  RtspClient c(loop, "12345", RtspTimeouts{});
  bool done = false, ok = true;
  // Port 1 is normally closed.
  c.setup_and_play("rtsp://127.0.0.1:1/svc/1", 50000, nullptr, [&](bool o, const std::string&) {
    done = true;
    ok = o;
  });
  CHECK(run_until(loop, [&] { return done; }, 4000));
  CHECK(!ok);

  bool called = false;
  c.setup_and_play("rtsp://127.0.0.1:1/svc/1", 50000, nullptr, [&](bool, const std::string&) { called = true; });
  c.abort();
  loop.iterate_for(300);
  CHECK(!called);  // aborted: no callback
}

int main() {
  RUN(url_and_response_parsing);
  RUN(setup_play_keepalive_teardown);
  RUN(setup_without_response_times_out);
  RUN(connection_refused_and_abort);
  return TEST_RESULT();
}
