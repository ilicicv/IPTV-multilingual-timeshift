#include "rtsp/rtsp_client.h"

#include <gio/gio.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "common/log.h"

namespace rx::rtsp {

Url parse_url(const std::string& u) {
  Url r;
  const std::string scheme = "rtsp://";
  if (u.compare(0, scheme.size(), scheme) != 0) return r;
  const std::size_t host_start = scheme.size();
  const std::size_t path = u.find('/', host_start);
  std::string hostport = u.substr(host_start, path == std::string::npos ? std::string::npos : path - host_start);
  const std::size_t colon = hostport.rfind(':');
  if (colon != std::string::npos) {
    const std::string port = hostport.substr(colon + 1);
    if (port.empty() || !std::all_of(port.begin(), port.end(), ::isdigit)) return r;
    const long p = std::strtol(port.c_str(), nullptr, 10);
    if (p <= 0 || p > 65535) return r;
    r.port = static_cast<std::uint16_t>(p);
    hostport = hostport.substr(0, colon);
  }
  if (hostport.empty()) return r;
  r.host = hostport;
  r.valid = true;
  return r;
}

bool parse_response(const std::string& head, Response& out) {
  const std::size_t eol = head.find("\r\n");
  if (eol == std::string::npos) return false;
  const std::string status_line = head.substr(0, eol);
  if (status_line.compare(0, 9, "RTSP/1.0 ") != 0 || status_line.size() < 12) return false;
  out.status = std::atoi(status_line.substr(9, 3).c_str());
  std::size_t pos = eol + 2;
  while (pos < head.size()) {
    const std::size_t e = head.find("\r\n", pos);
    if (e == std::string::npos || e == pos) break;
    const std::string line = head.substr(pos, e - pos);
    const std::size_t c = line.find(':');
    if (c != std::string::npos) {
      std::string name = line.substr(0, c);
      std::transform(name.begin(), name.end(), name.begin(), ::tolower);
      std::string value = line.substr(c + 1);
      value.erase(0, value.find_first_not_of(" \t"));
      out.headers[name] = value;
    }
    pos = e + 2;
  }
  return true;
}

// ---------------------------------------------------------------- one request

struct RtspClient::Op {
  std::shared_ptr<bool> alive;
  ControlContext* control = nullptr;
  std::string text;      // request
  std::string received;  // response bytes
  std::function<void(const Response&)> cb;
  GSocketClient* client = nullptr;
  GSocketConnection* conn = nullptr;
  GCancellable* cancel = nullptr;
  unsigned timer = 0;
  bool finished = false;
  char buf[2048];

  ~Op() {
    if (conn) {
      g_io_stream_close(G_IO_STREAM(conn), nullptr, nullptr);
      g_object_unref(conn);
    }
    if (client) g_object_unref(client);
    if (cancel) g_object_unref(cancel);
  }

  // Delivers the result once; the Op is owned by the GIO callback chain.
  void finish(const Response& r) {
    if (finished) return;
    finished = true;
    control->cancel_timer(timer);
    timer = 0;
    g_cancellable_cancel(cancel);
    if (*alive && cb) cb(r);
  }

  static void on_connected(GObject* src, GAsyncResult* res, gpointer data) {
    auto* op = static_cast<Op*>(data);
    GError* err = nullptr;
    op->conn = g_socket_client_connect_to_host_finish(G_SOCKET_CLIENT(src), res, &err);
    g_clear_error(&err);
    if (op->finished || op->conn == nullptr) {
      op->finish(Response{});
      delete op;
      return;
    }
    GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(op->conn));
    g_output_stream_write_all_async(out, op->text.data(), op->text.size(), G_PRIORITY_DEFAULT, op->cancel,
                                    &Op::on_written, op);
  }

  static void on_written(GObject* src, GAsyncResult* res, gpointer data) {
    auto* op = static_cast<Op*>(data);
    GError* err = nullptr;
    const gboolean ok = g_output_stream_write_all_finish(G_OUTPUT_STREAM(src), res, nullptr, &err);
    g_clear_error(&err);
    if (op->finished || !ok) {
      op->finish(Response{});
      delete op;
      return;
    }
    op->read_more();
  }

  void read_more() {
    GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(conn));
    g_input_stream_read_async(in, buf, sizeof buf, G_PRIORITY_DEFAULT, cancel, &Op::on_read, this);
  }

  static void on_read(GObject* src, GAsyncResult* res, gpointer data) {
    auto* op = static_cast<Op*>(data);
    GError* err = nullptr;
    const gssize n = g_input_stream_read_finish(G_INPUT_STREAM(src), res, &err);
    g_clear_error(&err);
    if (op->finished || n <= 0) {
      op->finish(Response{});
      delete op;
      return;
    }
    op->received.append(op->buf, static_cast<std::size_t>(n));
    const std::size_t end = op->received.find("\r\n\r\n");
    if (end == std::string::npos) {
      if (op->received.size() > 65536) {
        op->finish(Response{});
        delete op;
        return;
      }
      op->read_more();
      return;
    }
    Response r;
    if (!parse_response(op->received.substr(0, end + 4), r)) r.status = -1;
    // A body (Content-Length) is not needed and is not read.
    op->finish(r);
    delete op;
  }
};

// ---------------------------------------------------------------- client

RtspClient::RtspClient(ControlContext& control, std::string subscriber_id, RtspTimeouts timeouts)
    : control_(control), subscriber_(std::move(subscriber_id)), timeouts_(timeouts),
      alive_(std::make_shared<bool>(true)) {}

RtspClient::~RtspClient() { abort(); }

void RtspClient::abort() {
  stop_keepalive();
  *alive_ = false;  // pending operations finish without calling back
  alive_ = std::make_shared<bool>(true);
  session_.clear();
}

void RtspClient::request(const std::string& method, const std::string& extra, double limit_s,
                         std::function<void(const Response&)> cb) {
  const int cseq = ++cseq_;
  std::string text = method + " " + url_ + " RTSP/1.0\r\nCSeq: " + std::to_string(cseq) + "\r\n";
  if (!session_.empty() && method != "SETUP") text += "Session: " + session_ + "\r\n";
  text += extra + "\r\n";

  rx::log::write("RTSP", "RTSP_REQ", {{"method", method}, {"cseq", std::to_string(cseq)}, {"url", url_}});

  auto* op = new Op;
  op->alive = alive_;
  op->control = &control_;
  op->text = std::move(text);
  const std::string url = url_;
  op->cb = [cb = std::move(cb), method, cseq, url](const Response& r) {
    rx::log::write("RTSP", "RTSP_RSP",
                   {{"method", method}, {"cseq", std::to_string(cseq)}, {"url", url},
                    {"status", r.status < 0 ? std::string("timeout") : std::to_string(r.status)}});
    cb(r);
  };
  op->cancel = g_cancellable_new();
  op->client = g_socket_client_new();
  // The response limit covers connecting, sending and the response.
  op->timer = control_.add_timer(static_cast<unsigned>(limit_s * 1000), [op]() {
    op->timer = 0;
    op->finish(Response{});  // the GIO chain ends with G_IO_ERROR_CANCELLED and deletes op
    return false;
  });
  g_main_context_push_thread_default(control_.context());
  g_socket_client_connect_to_host_async(op->client, target_.host.c_str(), target_.port, op->cancel,
                                        &Op::on_connected, op);
  g_main_context_pop_thread_default(control_.context());
}

void RtspClient::setup_and_play(const std::string& url, std::uint16_t client_port,
                                std::function<bool()> after_setup, Done done) {
  stop_keepalive();
  session_.clear();
  url_ = url;
  target_ = parse_url(url);
  if (!target_.valid) {
    done(false, "invalid_url");
    return;
  }
  const std::string transport = "Transport: RTP/AVP;unicast;client_port=" + std::to_string(client_port) + "-" +
                                std::to_string(client_port + 1) + "\r\nX-Subscriber-Id: " + subscriber_ + "\r\n";
  request("SETUP", transport, timeouts_.response_s, [this, done, after_setup](const Response& r) {
    if (r.status < 200 || r.status > 299) {
      done(false, r.status < 0 ? "setup_timeout" : "setup_status_" + std::to_string(r.status));
      return;
    }
    auto it = r.headers.find("session");
    if (it == r.headers.end() || it->second.empty()) {
      done(false, "setup_no_session");
      return;
    }
    const std::string& v = it->second;
    session_ = v.substr(0, v.find(';'));
    double timeout = timeouts_.keepalive_default_s;
    const std::size_t t = v.find("timeout=");
    if (t != std::string::npos) {
      const double s = std::atof(v.c_str() + t + 8);
      if (s > 0) timeout = s;
    }
    if (after_setup && !after_setup()) {
      done(false, "input_open_failed");
      return;
    }
    request("PLAY", "", timeouts_.response_s, [this, done, timeout](const Response& p) {
      if (p.status < 200 || p.status > 299) {
        done(false, p.status < 0 ? "play_timeout" : "play_status_" + std::to_string(p.status));
        return;
      }
      start_keepalive(timeout);
      done(true, "");
    });
  });
}

void RtspClient::teardown(std::function<void()> done) {
  stop_keepalive();
  if (session_.empty() || !target_.valid) {
    if (done) done();
    return;
  }
  request("TEARDOWN", "", timeouts_.teardown_s, [this, done](const Response&) {
    session_.clear();
    if (done) done();
  });
}

void RtspClient::start_keepalive(double session_timeout_s) {
  stop_keepalive();
  keepalive_failures_ = 0;
  const unsigned interval_ms = static_cast<unsigned>(session_timeout_s * 1000 / 2);
  keepalive_timer_ = control_.add_timer(interval_ms, [this]() {
    request("OPTIONS", "", timeouts_.response_s, [this](const Response& r) {
      const bool ok = r.status >= 200 && r.status <= 299;
      rx::log::write("RTSP", "KEEPALIVE", {{"result", ok ? "ok" : "fail"}});
      keepalive_failures_ = ok ? 0 : keepalive_failures_ + 1;
      if (keepalive_failures_ >= 2 && on_keepalive_failed) {
        keepalive_failures_ = 0;
        on_keepalive_failed();
      }
    });
    return true;
  });
}

void RtspClient::stop_keepalive() {
  control_.cancel_timer(keepalive_timer_);
  keepalive_timer_ = 0;
}

}  // namespace rx::rtsp
