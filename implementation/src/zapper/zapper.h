// Zapper and receiver state machine, ARCH-05, with the reception state and
// restore attempts of ARCH-06 (design/06-sequences.md ST-01, ST-01b, ST-02,
// ST-03 and the transition table; design/05-scenarios.md SC-01 to SC-17;
// commands and events of design/api/ws-api.md).
//
// Owns the main state (IDLE, ZAPPING, PLAYING), the key state and the
// reception state, decides whether a command is allowed, runs the phases of a
// service start with their time limits, the channel change, the number entry,
// the R/F aggregation, the audio preference, volume and mute. Runs only on
// the control thread.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "ca/ca_control.h"
#include "common/control_loop.h"
#include "common/json.h"
#include "config/config.h"
#include "demux/live_demux.h"
#include "input/ip_input.h"
#include "player/media_player.h"
#include "psi/psi_parser.h"
#include "rtsp/rtsp_client.h"
#include "sem/service_epg.h"

namespace rx::zap {

enum class MainState { IDLE, ZAPPING, PLAYING };
enum class KeyState { none, entered, verifying, valid, invalid };
enum class Reception { RECEIVING, RECONNECTING, STOPPED };

const char* to_string(MainState s);
const char* to_string(KeyState s);
const char* to_string(Reception r);

// Output towards the Web API server (ARCH-03).
class ApiSink {
 public:
  virtual ~ApiSink() = default;
  virtual void accepted(const std::string& id) = 0;
  virtual void completed(const std::string& id, Json payload) = 0;
  virtual void event(const std::string& type, Json payload) = 0;
};

struct Deps {
  ControlContext& control;
  const rx::config::Config& config;
  rx::sem::ServiceEpgManager& sem;
  rx::demux::LiveDemux& demux;
  rx::input::IpInput& input;
  rx::rtsp::RtspClient& rtsp;
  rx::ca::CaControl& ca;
  rx::player::MediaPlayer& player;
};

class Zapper {
 public:
  Zapper(Deps deps, ApiSink& api);
  ~Zapper();

  // One command of the WebSocket API (except session.auth and state.get).
  void command(const std::string& id, const std::string& type, const Json& payload);
  // `state.get` snapshot (without last_event_seq, added by the Web API server).
  Json snapshot();

  // Events of other modules (control thread).
  void on_list_status(rx::sem::ListStatus s);
  void on_services_changed();
  void on_epg_changed(const std::string& date);
  void on_input_event(const rx::input::InputEvent& e);
  void on_sections();  // the DEMUX has queued sections
  void on_player_event(const rx::player::PlayerEvent& e);
  void on_keepalive_failed();

  // SC-17: close everything, TEARDOWN (best effort), reset the keys.
  void shutdown(std::function<void()> done);

  MainState state() const { return state_; }
  KeyState key_state() const { return key_; }

 private:
  enum class Phase { none, setup, first_data, psi, ecm, check, first_frame };

  struct Start {
    unsigned gen = 0;
    int service_id = 0;
    std::string cmd_id;  // "" when not started by a command
    Phase phase = Phase::none;
    bool restore = false;
    int attempt = 0;
    unsigned timer = 0;
    bool picture_seen = false;  // first picture before the descrambling check result
    rx::demux::ChannelId pat_ch = 0, pmt_ch = 0, ecm_ch = 0;
    std::uint16_t pmt_pid = 0;
    rx::psi::ServiceComponents comps;
  };

  // helpers
  bool command_allowed(const std::string& type, const Json& payload) const;
  void reject(const std::string& id, const std::string& type, const std::string& code);
  void complete_ok(const std::string& id, Json extra = Json::object());
  void complete_fail(const std::string& id, const std::string& code);
  void emit_state();
  void log_state();
  void set_key(KeyState k);
  void set_reception(Reception r, bool show);
  void send_error(const std::string& code);
  Json service_json(const rx::sem::Service& s, bool with_events);
  Json event_json(const std::optional<rx::sem::EpgEvent>& e);
  std::int64_t now_unix() const;

  // service start (ST-02)
  void start_service(const rx::sem::Service& s, const std::string& cmd_id);
  void start_by_id(int service_id, const std::string& cmd_id);
  void begin_stream(bool restore);
  void phase_timer(Phase p, double seconds, const std::string& code);
  void phase_ok(Phase p);
  void fail_start(const std::string& code, const std::string& cause);
  void key_invalid();
  void on_pat(const rx::demux::Section& s);
  void first_data_seen();
  void on_pmt(const rx::demux::Section& s);
  void on_ecm(const rx::demux::Section& s);
  void open_player();
  void playing_started();
  void close_stream(bool teardown);  // live channels, input, RTSP
  void close_all(bool teardown);     // player, record channel and the stream
  void end_playback(const std::string& code);
  std::uint16_t choose_port() const;
  std::uint16_t choose_audio(const rx::psi::ServiceComponents& c) const;

  // reception (ARCH-06)
  void arm_interruption();
  void start_restore();
  void restore_attempt();
  void restore_failed(const std::string& result);
  void restore_ok();

  // commands
  void next_prev(const std::string& id, int step);
  void digit(const std::string& id, int d);
  void number_confirm(const std::string& id);
  void start_number(const std::string& cmd_id);
  void seek_press(const std::string& id, int delta);
  void run_seek();
  void volume(const std::string& id, int delta, bool toggle_mute);
  void schedule_events_timer();

  Deps d_;
  ApiSink& api_;

  MainState state_ = MainState::IDLE;
  KeyState key_ = KeyState::none;
  Reception reception_ = Reception::RECEIVING;
  bool show_reconnecting_ = false;
  std::optional<std::string> error_code_;
  rx::player::Substate substate_ = rx::player::Substate::NONE;
  std::string logged_state_;

  std::optional<rx::sem::Service> svc_;  // service starting or playing
  int last_selected_ = -1;
  int retry_service_ = -1;   // service to start again after key_invalid (FR-10)
  bool want_start_ = false;  // key entered while the service list is missing
  std::string key_cmd_id_;

  Start start_;
  unsigned gen_ = 0;
  rx::demux::ChannelId record_ch_ = 0;
  rx::psi::ServiceComponents comps_;  // of the playing service (kept, FR-81)
  std::uint8_t pmt_version_ = 0;
  std::uint16_t audio_pid_ = 0;
  std::optional<std::string> preference_;
  bool player_open_ = false;
  bool cw_ready_ = false;

  unsigned interruption_timer_ = 0;
  unsigned restore_timer_ = 0;
  bool at_end_of_buffer_ = false;

  int volume_ = 20;  // FR-40
  bool muted_ = false;

  std::string number_entry_;
  unsigned number_timer_ = 0;

  std::vector<std::string> seek_ids_;
  int seek_total_ = 0;
  int seek_presses_ = 0;
  unsigned seek_timer_ = 0;
  std::vector<std::string> player_cmd_ids_;  // completed on the next `done`
  std::string player_cmd_op_;
  unsigned events_timer_ = 0;
  double last_offset_ = 0;
};

}  // namespace rx::zap
