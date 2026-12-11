#include "app/receiver_app.h"

#include <chrono>
#include <memory>

#include "common/log.h"

namespace rx::app {

ReceiverApp::ReceiverApp(ControlContext& control, AppOptions options)
    : control_(control), opt_(std::move(options)), alive_(std::make_shared<bool>(true)) {
  const auto& c = opt_.config;
  auto alive = alive_;

  demux_ = std::make_unique<rx::demux::LiveDemux>();
  demux_->set_section_notify([this, alive]() {
    control_.post([this, alive]() {
      if (*alive && zap_) zap_->on_sections();
    });
  });

  rx::demux::LiveDemux* dmx = demux_.get();
  input_ = std::make_unique<rx::input::IpInput>(
      control_,
      [dmx](const std::uint8_t* d, std::size_t n, rx::input::Time t, bool discont) { dmx->live_push(d, n, t, discont); },
      [this, alive](const rx::input::InputEvent& e) {
        if (*alive && zap_) zap_->on_input_event(e);
      });

  rx::rtsp::RtspTimeouts rt;
  rt.response_s = c.timeouts.rtsp_response_s;
  rt.keepalive_default_s = c.timeouts.keepalive_default_s;
  rt.teardown_s = c.timeouts.teardown_s;
  rtsp_ = std::make_unique<rx::rtsp::RtspClient>(control_, c.subscriber_id, rt);
  rtsp_->on_keepalive_failed = [this]() {
    if (zap_) zap_->on_keepalive_failed();
  };

  sem_ = std::make_unique<rx::sem::ServiceEpgManager>(
      control_, c.rest_base_url, c.timeouts.rest_request_s, rx::sem::soup_http_get(),
      rx::sem::ServiceEpgManager::Callbacks{
          [this](rx::sem::ListStatus s) {
            if (zap_) zap_->on_list_status(s);
          },
          [this]() {
            if (zap_) zap_->on_services_changed();
          },
          [this](const std::string& d) {
            if (zap_) zap_->on_epg_changed(d);
          }});

  ca_ = std::make_unique<rx::ca::CaControl>(control_, sdk_, *demux_);

  rx::player::PlayerOptions po;
  po.limits.duration_s = c.buffer_duration_s;
  po.limits.max_bytes = c.buffer_max_bytes;
  po.pipeline.video_target = opt_.video_target;
  po.pipeline.fake_audio = opt_.fake_audio;
  // Descrambling on the feeding thread, with CA CA_RATE once per second while
  // descrambling (ARCH-28). `descramble` is called synchronously by the
  // feeding thread that reads the buffer, so no queue builds up in front of
  // the CA SDK: queue=0 (DECISIONS.md D-21).
  rx::ca::CaSdk* sdk = &sdk_;
  struct Rate {
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    std::uint64_t packets = 0;
  };
  auto rate = std::make_shared<Rate>();
  po.descramble = [sdk, rate](std::uint8_t* p, std::size_t n) {
    const bool ok = sdk->descramble(p, n) == rx::ca::CaResult::CA_OK;
    if (ok) rate->packets += n / 188;
    const auto now = std::chrono::steady_clock::now();
    const double s = std::chrono::duration<double>(now - rate->since).count();
    if (s >= 1.0) {
      if (rate->packets > 0)
        rx::log::write("CA", "CA_RATE",
                       {{"packets_per_s", std::to_string(static_cast<long long>(rate->packets / s + 0.5))},
                        {"queue", "0"}});
      rate->packets = 0;
      rate->since = now;
    }
    return ok;
  };
  po.test_build = opt_.test_build;
  po.buffer_dump_path = c.test_buffer_dump_path;
  po.buffer_dump_s = c.test_buffer_dump_s;
  player_ = std::make_unique<rx::player::MediaPlayer>(control_, po, [this, alive](const rx::player::PlayerEvent& e) {
    if (*alive && zap_) zap_->on_player_event(e);
  });

  api_ = std::make_unique<rx::webapi::WebApiServer>(rx::webapi::make_token(), opt_.ui_dir);
}

ReceiverApp::~ReceiverApp() {
  *alive_ = false;
  zap_ = nullptr;
  zapper_.reset();
  if (api_) api_->set_zapper(nullptr);
  api_.reset();
  player_.reset();
  ca_.reset();
  sem_.reset();
  rtsp_.reset();
  input_.reset();
  demux_.reset();
}

bool ReceiverApp::start(std::string& cause) {
  const auto& c = opt_.config;
  if (sdk_.init(c.subscriber_id, c.salt.data(), c.salt.size(), c.kdf) != rx::ca::CaResult::CA_OK) {
    cause = "ca_init_failed";
    return false;
  }
  if (!api_->start(static_cast<std::uint16_t>(c.http_port), cause)) return false;
  zapper_ = std::make_unique<rx::zap::Zapper>(
      rx::zap::Deps{control_, opt_.config, *sem_, *demux_, *input_, *rtsp_, *ca_, *player_}, *api_);
  zap_ = zapper_.get();
  api_->set_zapper(zap_);
  sem_->start();
  return true;
}

void ReceiverApp::shutdown(std::function<void()> done) {
  if (!zap_) {
    sdk_.reset();
    api_->stop();
    if (done) done();
    return;
  }
  zap_->shutdown([this, done]() {
    api_->stop();
    if (done) done();
  });
}

}  // namespace rx::app
