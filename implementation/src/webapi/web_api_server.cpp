#include "webapi/web_api_server.h"

#include <glib.h>
#include <libsoup/soup.h>

#include <sys/random.h>

#include <cstdio>
#include <fstream>
#include <sstream>

#include "common/log.h"

namespace rx::webapi {

std::string make_token() {
  unsigned char r[16];
  std::size_t got = 0;
  while (got < sizeof r) {  // kernel CSPRNG
    const ssize_t n = getrandom(r + got, sizeof r - got, 0);
    if (n > 0) got += static_cast<std::size_t>(n);
  }
  std::string t;
  for (unsigned char c : r) {
    char b[3];
    std::snprintf(b, sizeof b, "%02x", c);
    t += b;
  }
  return t;
}

namespace {

std::string value_text(const Json& v) {
  if (v.is_string()) {
    const std::string& s = v.str();
    return s.find_first_of(" \t\"") == std::string::npos && !s.empty() ? s : Json(s).dump();
  }
  return v.dump();
}

const char* content_type(const std::string& path) {
  auto ends = [&](const char* e) {
    const std::string x(e);
    return path.size() >= x.size() && path.compare(path.size() - x.size(), x.size(), x) == 0;
  };
  if (ends(".html")) return "text/html; charset=utf-8";
  if (ends(".js")) return "text/javascript; charset=utf-8";
  if (ends(".css")) return "text/css; charset=utf-8";
  if (ends(".json")) return "application/json";
  if (ends(".svg")) return "image/svg+xml";
  if (ends(".png")) return "image/png";
  return "application/octet-stream";
}

}  // namespace

WebApiServer::WebApiServer(std::string token, std::string ui_dir) : token_(std::move(token)), ui_dir_(std::move(ui_dir)) {}

WebApiServer::~WebApiServer() { stop(); }

bool WebApiServer::start(std::uint16_t port, std::string& cause) {
  port_ = port;
  server_ = soup_server_new("server-header", "rx-receiver", nullptr);
  soup_server_add_handler(server_, "/", reinterpret_cast<SoupServerCallback>(&WebApiServer::on_http), this, nullptr);
  const std::string origin = "http://127.0.0.1:" + std::to_string(port);
  soup_server_add_websocket_handler(server_, "/ws", origin.c_str(), nullptr,
                                    reinterpret_cast<SoupServerWebsocketCallback>(&WebApiServer::on_ws), this,
                                    nullptr);
  GError* err = nullptr;
  GInetAddress* lo = g_inet_address_new_loopback(G_SOCKET_FAMILY_IPV4);
  GSocketAddress* addr = g_inet_socket_address_new(lo, port);
  const gboolean ok = soup_server_listen(server_, addr, static_cast<SoupServerListenOptions>(0), &err);
  g_object_unref(addr);
  g_object_unref(lo);
  if (!ok) {
    cause = std::string("http_port_unavailable");
    rx::log::write("API", "LISTEN_ERROR", {{"port", std::to_string(port)}, {"detail", Json(err ? err->message : "?").dump()}});
    g_clear_error(&err);
    g_object_unref(server_);
    server_ = nullptr;
    return false;
  }
  return true;
}

void WebApiServer::stop() {
  if (active_) {
    SoupWebsocketConnection* c = active_;
    active_ = nullptr;
    g_signal_handlers_disconnect_by_data(c, this);
    if (soup_websocket_connection_get_state(c) == SOUP_WEBSOCKET_STATE_OPEN)
      soup_websocket_connection_close(c, SOUP_WEBSOCKET_CLOSE_GOING_AWAY, nullptr);
    g_object_unref(c);
  }
  if (server_) {
    soup_server_disconnect(server_);
    g_object_unref(server_);
    server_ = nullptr;
  }
}

std::string WebApiServer::ui_url() const { return "http://127.0.0.1:" + std::to_string(port_) + "/#token=" + token_; }

// ---------------------------------------------------------------- HTTP (UI files)

void WebApiServer::on_http(SoupServer*, void* m, const char* path, void*, void* self_ptr) {
  auto* self = static_cast<WebApiServer*>(self_ptr);
  auto* msg = static_cast<SoupServerMessage*>(m);
  if (soup_server_message_get_method(msg) != std::string("GET")) {
    soup_server_message_set_status(msg, SOUP_STATUS_METHOD_NOT_ALLOWED, nullptr);
    return;
  }
  std::string p = path ? path : "/";
  if (p == "/") p = "/index.html";
  if (p.find("..") != std::string::npos) {
    soup_server_message_set_status(msg, SOUP_STATUS_FORBIDDEN, nullptr);
    return;
  }
  std::ifstream f(self->ui_dir_ + p, std::ios::binary);
  if (!f) {
    soup_server_message_set_status(msg, SOUP_STATUS_NOT_FOUND, nullptr);
    return;
  }
  std::stringstream ss;
  ss << f.rdbuf();
  const std::string body = ss.str();
  soup_message_headers_append(soup_server_message_get_response_headers(msg), "Cache-Control", "no-store");
  soup_server_message_set_status(msg, SOUP_STATUS_OK, nullptr);
  soup_server_message_set_response(msg, content_type(p), SOUP_MEMORY_COPY, body.data(), body.size());
}

// ---------------------------------------------------------------- WebSocket

void WebApiServer::on_ws(SoupServer*, void*, const char*, SoupWebsocketConnection* conn, void* self_ptr) {
  // Origin has been checked by libsoup (handshake refused otherwise).
  g_object_ref(conn);
  g_signal_connect(conn, "message", G_CALLBACK(&WebApiServer::on_message), self_ptr);
  g_signal_connect(conn, "closed", G_CALLBACK(&WebApiServer::on_closed), self_ptr);
  g_object_set_data(G_OBJECT(conn), "rx-auth", nullptr);
}

void WebApiServer::on_message(SoupWebsocketConnection* conn, int type, void* bytes, void* self_ptr) {
  auto* self = static_cast<WebApiServer*>(self_ptr);
  if (type != SOUP_WEBSOCKET_DATA_TEXT) return;
  gsize n = 0;
  const char* d = static_cast<const char*>(g_bytes_get_data(static_cast<GBytes*>(bytes), &n));
  self->handle(conn, std::string(d ? d : "", n));
}

void WebApiServer::on_closed(SoupWebsocketConnection* conn, void* self_ptr) {
  auto* self = static_cast<WebApiServer*>(self_ptr);
  const bool authorised = g_object_get_data(G_OBJECT(conn), "rx-auth") != nullptr;
  if (authorised) rx::log::write("API", "WS_CLOSE", {{"result", "ok"}});
  g_signal_handlers_disconnect_by_data(conn, self);
  if (self->active_ == conn) self->active_ = nullptr;
  g_object_unref(conn);
}

void WebApiServer::drop(SoupWebsocketConnection* conn, const char* result) {
  rx::log::write("API", "WS_CLOSE", {{"result", result}});
  g_object_set_data(G_OBJECT(conn), "rx-auth", nullptr);
  if (soup_websocket_connection_get_state(conn) == SOUP_WEBSOCKET_STATE_OPEN)
    soup_websocket_connection_close(conn, SOUP_WEBSOCKET_CLOSE_POLICY_VIOLATION, "unauthorized");
}

void WebApiServer::handle(SoupWebsocketConnection* conn, const std::string& text) {
  const auto parsed = Json::parse(text);
  const Json* id = parsed ? parsed->get("id") : nullptr;
  const Json* type = parsed ? parsed->get("type") : nullptr;
  const Json* payload = parsed ? parsed->get("payload") : nullptr;
  const bool authorised = g_object_get_data(G_OBJECT(conn), "rx-auth") != nullptr;

  if (!authorised) {
    // The first message must be session.auth with the token.
    const Json* tok = payload ? payload->get("token") : nullptr;
    if (!type || !type->is_string() || type->str() != "session.auth" || !tok || !tok->is_string() ||
        tok->str() != token_) {
      rx::log::write("API", "WS_CONNECT", {{"result", "unauthorized"}});
      if (id && id->is_string()) {
        Json p = Json::object();
        p.set("success", false).set("error_code", "unauthorized");
        Json m = Json::object();
        m.set("id", *id).set("type", "completed").set("payload", p);
        soup_websocket_connection_send_text(conn, m.dump().c_str());
      }
      drop(conn, "unauthorized");
      return;
    }
    if (active_ && active_ != conn) {  // a new authorised connection replaces the old one
      SoupWebsocketConnection* old = active_;
      active_ = nullptr;
      g_object_set_data(G_OBJECT(old), "rx-auth", nullptr);
      rx::log::write("API", "WS_CLOSE", {{"result", "replaced"}});
      soup_websocket_connection_close(old, SOUP_WEBSOCKET_CLOSE_NORMAL, "replaced");
    }
    g_object_set_data(G_OBJECT(conn), "rx-auth", GINT_TO_POINTER(1));
    active_ = conn;
    rx::log::write("API", "WS_CONNECT", {{"result", "ok"}});
    Json p = Json::object();
    p.set("success", true);
    completed(id && id->is_string() ? id->str() : std::string("auth"), p);
    return;
  }
  if (conn != active_) return;

  if (!id || !id->is_string() || !type || !type->is_string()) {
    rx::log::write("API", "BAD_MESSAGE", {});
    return;  // no answer is defined for a message without id or type: logged, ignored (D-26)
  }
  // Log record: id, type and payload keys (key.set: key=***).
  std::vector<std::pair<std::string, std::string>> f{{"id", id->str()}, {"type", type->str()}};
  if (payload && payload->is_object())
    for (const auto& m : payload->members())
      f.emplace_back(m.first, type->str() == "key.set" && m.first == "key" ? "***" : value_text(m.second));
  rx::log::write("API", "CMD", f);

  const Json empty = Json::object();
  const Json& pl = payload && payload->is_object() ? *payload : empty;
  if (type->str() == "session.auth") {
    Json p = Json::object();
    p.set("success", true);
    completed(id->str(), p);
  } else if (type->str() == "state.get") {
    Json snap = zapper_ ? zapper_->snapshot() : Json::object();
    snap.set("last_event_seq", static_cast<long long>(seq_));
    completed(id->str(), snap);
  } else if (zapper_) {
    zapper_->command(id->str(), type->str(), pl);
  }
}

void WebApiServer::send(const Json& msg) {
  if (!active_ || soup_websocket_connection_get_state(active_) != SOUP_WEBSOCKET_STATE_OPEN) return;
  soup_websocket_connection_send_text(active_, msg.dump().c_str());
}

void WebApiServer::accepted(const std::string& id) {
  rx::log::write("API", "ACCEPTED", {{"id", id}});
  Json m = Json::object();
  m.set("id", id).set("type", "accepted").set("payload", Json::object());
  send(m);
}

void WebApiServer::completed(const std::string& id, Json payload) {
  const Json* ok = payload.get("success");
  const Json* code = payload.get("error_code");
  const Json* state = payload.get("state");
  std::vector<std::pair<std::string, std::string>> f{{"id", id}, {"success", ok && ok->boolean() ? "true" : "false"}};
  if (code && code->is_string()) f.emplace_back("code", code->str());
  if (state && state->is_string() && code) f.emplace_back("state", state->str());
  rx::log::write("API", "COMPLETED", f);
  Json m = Json::object();
  m.set("id", id).set("type", "completed").set("payload", std::move(payload));
  send(m);
}

void WebApiServer::event(const std::string& type, Json payload) {
  // Numbered over the whole process, also when no UI is connected; after a
  // reconnect the UI catches up with state.get.
  ++seq_;
  rx::log::write("API", "EVENT", {{"seq", std::to_string(seq_)}, {"type", type}});
  Json m = Json::object();
  m.set("id", "e-" + std::to_string(seq_)).set("type", type).set("payload", std::move(payload));
  send(m);
}

}  // namespace rx::webapi
