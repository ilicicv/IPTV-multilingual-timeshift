// Web API server, ARCH-03 (ARCH-19 WebSocket API, design/api/ws-api.md).
// Requirements: FR-87 to FR-93 basis, TR-25, TR-26 (local binding, token).
//
// Local HTTP server on 127.0.0.1:<port> (libsoup 3): serves the Web UI files
// and the WebSocket endpoint /ws. The handshake must carry the Origin of the
// local server and the first message must be `session.auth` with the token;
// otherwise the connection is closed. One connection at a time: a new
// authorised connection replaces the old one. Commands are parsed and passed
// to the Zapper; `accepted`, `completed` and events (numbered e-<n> over the
// whole process) are sent back. Runs on the control thread.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "common/json.h"
#include "zapper/zapper.h"

typedef struct _SoupServer SoupServer;
typedef struct _SoupWebsocketConnection SoupWebsocketConnection;

namespace rx::webapi {

// 128-bit random token as 32 hexadecimal characters.
std::string make_token();

class WebApiServer : public rx::zap::ApiSink {
 public:
  WebApiServer(std::string token, std::string ui_dir);
  ~WebApiServer() override;

  void set_zapper(rx::zap::Zapper* z) { zapper_ = z; }

  // Listens on 127.0.0.1:port. False (and the cause) when the port cannot be used.
  bool start(std::uint16_t port, std::string& cause);
  void stop();

  // ApiSink
  void accepted(const std::string& id) override;
  void completed(const std::string& id, Json payload) override;
  void event(const std::string& type, Json payload) override;

  // For the Native Shell: http://127.0.0.1:<port>/#token=<token>
  std::string ui_url() const;
  const std::string& token() const { return token_; }

 private:
  static void on_ws(SoupServer*, void* msg, const char* path, SoupWebsocketConnection* conn, void* self);
  static void on_http(SoupServer*, void* msg, const char* path, void* query, void* self);
  static void on_message(SoupWebsocketConnection* conn, int type, void* bytes, void* self);
  static void on_closed(SoupWebsocketConnection* conn, void* self);
  void handle(SoupWebsocketConnection* conn, const std::string& text);
  void send(const Json& msg);
  void drop(SoupWebsocketConnection* conn, const char* result);

  std::string token_;
  std::string ui_dir_;
  std::uint16_t port_ = 0;
  SoupServer* server_ = nullptr;
  SoupWebsocketConnection* active_ = nullptr;   // authorised connection
  rx::zap::Zapper* zapper_ = nullptr;
  std::uint64_t seq_ = 0;
};

}  // namespace rx::webapi
