// Receiver application: creates and connects the modules of the DTV
// Middleware and the DTV SDK (design/04-architecture.md, ARCH-03 to ARCH-15)
// on the control thread. The Native Shell (ARCH-02) or the headless runner
// drives it.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ca/ca_control.h"
#include "ca/ca_sdk.h"
#include "common/control_loop.h"
#include "config/config.h"
#include "demux/live_demux.h"
#include "input/ip_input.h"
#include "player/media_player.h"
#include "rtsp/rtsp_client.h"
#include "sem/service_epg.h"
#include "webapi/web_api_server.h"
#include "zapper/zapper.h"

namespace rx::app {

struct AppOptions {
  rx::config::Config config;
  std::string ui_dir;
  bool test_build = false;
  // Video layer of the Shell; not set = headless (fake sinks).
  std::function<void(void* gtk_widget)> video_target;
  bool fake_audio = false;
};

class ReceiverApp {
 public:
  ReceiverApp(ControlContext& control, AppOptions options);
  ~ReceiverApp();

  // Control thread. CA `init` and the HTTP server; false + cause (CFG CONFIG_ERROR).
  bool start(std::string& cause);
  // Control thread. SC-17 steps 2-5; `done` after the CA reset and the server stop.
  void shutdown(std::function<void()> done);

  std::string ui_url() const { return api_->ui_url(); }

 private:
  ControlContext& control_;
  AppOptions opt_;
  rx::ca::CaSdk sdk_;
  std::unique_ptr<rx::demux::LiveDemux> demux_;
  std::unique_ptr<rx::input::IpInput> input_;
  std::unique_ptr<rx::rtsp::RtspClient> rtsp_;
  std::unique_ptr<rx::sem::ServiceEpgManager> sem_;
  std::unique_ptr<rx::ca::CaControl> ca_;
  std::unique_ptr<rx::player::MediaPlayer> player_;
  std::unique_ptr<rx::webapi::WebApiServer> api_;
  std::unique_ptr<rx::zap::Zapper> zapper_;
  rx::zap::Zapper* zap_ = nullptr;  // events may arrive before the Zapper exists
  std::shared_ptr<bool> alive_;
};

}  // namespace rx::app
