#include "zapper/zapper.h"

#include <gio/gio.h>
#include <glib.h>

#include <algorithm>
#include <cmath>

#include "common/log.h"

namespace rx::zap {

using rx::player::PlayerEvent;
using rx::player::Substate;

namespace {
constexpr int kSeekStep = 10;            // seconds per R or F press (FR-30, FR-31)
constexpr unsigned kDebounceMs = 400;    // R/F debounce (HANDOFF.md section 7 item 6)
constexpr double kRestoreWait[] = {1, 2, 4};
constexpr int kRestoreAttempts = 3;
constexpr std::size_t kMaxDigits = 4;    // not given in the documents (DECISIONS.md D-25)

const char* phase_name(int p) {
  static const char* names[] = {"none", "setup", "first_data", "psi", "ecm", "check", "first_frame"};
  return names[p];
}
}  // namespace

const char* to_string(MainState s) {
  switch (s) {
    case MainState::IDLE: return "IDLE";
    case MainState::ZAPPING: return "ZAPPING";
    case MainState::PLAYING: return "PLAYING";
  }
  return "?";
}
const char* to_string(KeyState s) {
  switch (s) {
    case KeyState::none: return "none";
    case KeyState::entered: return "entered";
    case KeyState::verifying: return "verifying";
    case KeyState::valid: return "valid";
    case KeyState::invalid: return "invalid";
  }
  return "?";
}
const char* to_string(Reception r) {
  switch (r) {
    case Reception::RECEIVING: return "RECEIVING";
    case Reception::RECONNECTING: return "RECONNECTING";
    case Reception::STOPPED: return "STOPPED";
  }
  return "?";
}

Zapper::Zapper(Deps deps, ApiSink& api) : d_(deps), api_(api) {
  d_.player.set_volume(volume_);
  d_.player.set_mute(muted_);
  log_state();
}

Zapper::~Zapper() {
  for (unsigned t : {interruption_timer_, restore_timer_, number_timer_, seek_timer_, events_timer_, start_.timer})
    d_.control.cancel_timer(t);
}

// ---------------------------------------------------------------- helpers

std::int64_t Zapper::now_unix() const { return g_get_real_time() / 1000000; }

void Zapper::reject(const std::string& id, const std::string& type, const std::string& code) {
  Json p = Json::object();
  p.set("success", false).set("error_code", code);
  if (code == "invalid_state") p.set("command", type).set("state", to_string(state_));
  api_.completed(id, p);
}

void Zapper::complete_ok(const std::string& id, Json extra) {
  if (id.empty()) return;
  Json p = Json::object();
  p.set("success", true);
  for (const auto& m : extra.members()) p.set(m.first, m.second);
  api_.completed(id, p);
}

void Zapper::complete_fail(const std::string& id, const std::string& code) {
  if (id.empty()) return;
  Json p = Json::object();
  p.set("success", false).set("error_code", code);
  api_.completed(id, p);
}

void Zapper::log_state() {
  const std::string sub = state_ == MainState::PLAYING ? rx::player::to_string(substate_) : "-";
  const std::string rec = state_ == MainState::PLAYING ? to_string(reception_) : "-";
  const std::string all = std::string(to_string(state_)) + sub + rec;
  if (all == logged_state_) return;
  logged_state_ = all;
  rx::log::write("ZAP", "STATE", {{"state", to_string(state_)}, {"substate", sub}, {"reception", rec}});
}

void Zapper::emit_state() {
  Json p = Json::object();
  p.set("state", to_string(state_));
  if (state_ == MainState::PLAYING && substate_ != Substate::NONE)
    p.set("substate", rx::player::to_string(substate_));
  else
    p.set("substate", nullptr);
  api_.event("playback.state-changed", p);
  log_state();
}

void Zapper::set_key(KeyState k) {
  if (k == key_) return;
  key_ = k;
  Json p = Json::object();
  p.set("state", to_string(k));
  api_.event("key.state-changed", p);
}

void Zapper::set_reception(Reception r, bool show) {
  if (r == reception_ && show == show_reconnecting_) return;
  reception_ = r;
  show_reconnecting_ = show;
  Json p = Json::object();
  p.set("state", to_string(r)).set("show_reconnecting", show);
  api_.event("reception.state-changed", p);
  log_state();
}

void Zapper::send_error(const std::string& code) {
  Json p = Json::object();
  p.set("error_code", code);
  api_.event("error", p);
}

Json Zapper::event_json(const std::optional<rx::sem::EpgEvent>& e) {
  if (!e) return Json();
  Json j = Json::object();
  j.set("title", e->title).set("start", rx::sem::local_iso8601(e->start)).set("duration_s", e->duration_s);
  j.set("description", e->description);
  return j;
}

Json Zapper::service_json(const rx::sem::Service& s, bool with_events) {
  Json j = Json::object();
  j.set("service_id", s.service_id).set("number", s.number).set("name", s.name);
  if (with_events) {
    const std::int64_t now = now_unix();
    j.set("current_event", event_json(d_.sem.current_event(s.service_id, now)));
    j.set("next_event", event_json(d_.sem.next_event(s.service_id, now)));
  }
  return j;
}

// ---------------------------------------------------------------- commands

bool Zapper::command_allowed(const std::string& type, const Json& payload) const {
  (void)payload;
  const bool key_ok = key_ == KeyState::entered || key_ == KeyState::valid;
  const bool playing = state_ == MainState::PLAYING;
  if (type == "key.request")
    return state_ == MainState::IDLE &&
           (key_ == KeyState::none || key_ == KeyState::entered || key_ == KeyState::invalid);
  if (type == "key.set") return state_ == MainState::IDLE && key_ != KeyState::verifying;
  if (type == "service.select" || type == "service.next" || type == "service.prev" || type == "service.digit")
    return state_ != MainState::IDLE || key_ok;
  if (type == "service.number-confirm") return !number_entry_.empty() && (state_ != MainState::IDLE || key_ok);
  if (type == "playback.toggle-pause")
    return playing && player_cmd_op_.empty() && seek_ids_.empty() && substate_ != Substate::NONE;
  if (type == "timeshift.rewind" || type == "timeshift.forward")
    return playing && player_cmd_op_.empty() && substate_ != Substate::NONE;
  if (type == "timeshift.live")
    return playing && player_cmd_op_.empty() && seek_ids_.empty() &&
           (substate_ == Substate::PAUSED || substate_ == Substate::TIMESHIFT);
  if (type == "audio.select") return playing && player_cmd_op_.empty() && seek_ids_.empty();
  if (type == "volume.up" || type == "volume.down" || type == "volume.toggle-mute" || type == "epg.get") return true;
  return false;
}

void Zapper::command(const std::string& id, const std::string& type, const Json& payload) {
  static const char* known[] = {"key.request", "key.set", "service.select", "service.next", "service.prev",
                                "service.digit", "service.number-confirm", "playback.toggle-pause",
                                "timeshift.rewind", "timeshift.forward", "timeshift.live", "audio.select",
                                "volume.up", "volume.down", "volume.toggle-mute", "epg.get"};
  if (std::none_of(std::begin(known), std::end(known), [&](const char* k) { return type == k; })) {
    reject(id, type, "invalid_argument");
    return;
  }
  if (!command_allowed(type, payload)) {
    reject(id, type, "invalid_state");
    return;
  }
  // Parameter checks before `accepted`.
  if (type == "service.digit") {
    const Json* dg = payload.get("digit");
    if (!dg || !dg->is_integer() || dg->num() < 0 || dg->num() > 9) {
      reject(id, type, "invalid_argument");
      return;
    }
  }
  if (type == "service.select") {
    const Json* sid = payload.get("service_id");
    if (!sid || !sid->is_integer() || !d_.sem.find(static_cast<int>(sid->num()))) {
      reject(id, type, "invalid_argument");
      return;
    }
  }
  if (type == "audio.select") {
    const Json* pid = payload.get("audio_pid");
    const bool known_pid =
        pid && pid->is_integer() && std::any_of(comps_.audio.begin(), comps_.audio.end(), [&](const auto& a) {
          return a.pid == static_cast<std::uint16_t>(pid->num());
        });
    if (!known_pid) {
      reject(id, type, "invalid_argument");
      return;
    }
  }

  api_.accepted(id);
  if (type != "epg.get" && type != "service.digit" && !type.rfind("volume.", 0) == 0) error_code_.reset();

  if (type == "key.request") {
    complete_ok(id);
  } else if (type == "key.set") {
    const Json* k = payload.get("key");
    std::string key = k && k->is_string() ? k->str() : std::string();
    key_cmd_id_ = id;
    d_.ca.submit_key(std::move(key), [this](const std::string& result) {
      const std::string cmd = key_cmd_id_;
      key_cmd_id_.clear();
      if (result != "ok") {
        complete_fail(cmd, result);  // dialog stays open (invalid_key_format, internal_error)
        return;
      }
      set_key(KeyState::entered);
      complete_ok(cmd);
      if (state_ != MainState::IDLE) return;
      if (d_.sem.list_status() == rx::sem::ListStatus::available && !d_.sem.services().empty()) {
        const int sid = retry_service_ >= 0 && d_.sem.find(retry_service_) ? retry_service_
                                                                           : d_.sem.services().front().service_id;
        retry_service_ = -1;
        start_by_id(sid, "");
      } else {
        want_start_ = true;  // "Loading services...": start when the list arrives
      }
    });
  } else if (type == "service.select") {
    start_by_id(static_cast<int>(payload.get("service_id")->num()), id);
  } else if (type == "service.next") {
    next_prev(id, +1);
  } else if (type == "service.prev") {
    next_prev(id, -1);
  } else if (type == "service.digit") {
    digit(id, static_cast<int>(payload.get("digit")->num()));
  } else if (type == "service.number-confirm") {
    number_confirm(id);
  } else if (type == "playback.toggle-pause") {
    player_cmd_ids_ = {id};
    if (substate_ == Substate::PAUSED) {
      player_cmd_op_ = "resume";
      d_.player.resume();
    } else {
      player_cmd_op_ = "pause";
      d_.player.pause();
    }
  } else if (type == "timeshift.rewind") {
    seek_press(id, -kSeekStep);
  } else if (type == "timeshift.forward") {
    seek_press(id, +kSeekStep);
  } else if (type == "timeshift.live") {
    player_cmd_ids_ = {id};
    player_cmd_op_ = "go_live";
    d_.player.go_live();
  } else if (type == "audio.select") {
    player_cmd_ids_ = {id};
    player_cmd_op_ = "select_audio";
    const auto pid = static_cast<std::uint16_t>(payload.get("audio_pid")->num());
    audio_pid_ = pid;
    d_.player.select_audio(pid);
  } else if (type == "volume.up") {
    volume(id, +5, false);
  } else if (type == "volume.down") {
    volume(id, -5, false);
  } else if (type == "volume.toggle-mute") {
    volume(id, 0, true);
  } else if (type == "epg.get") {
    const std::int64_t now = now_unix();
    Json events = Json::array();
    for (const auto& e : d_.sem.day_events(now)) {
      Json j = event_json(e);
      j.set("service_id", e.service_id);
      events.push(j);
    }
    Json r = Json::object();
    r.set("date", rx::sem::local_date(now)).set("events", events);
    complete_ok(id, r);
  }
}

Json Zapper::snapshot() {
  Json p = Json::object();
  p.set("success", true);
  p.set("state", to_string(state_));
  p.set("substate", state_ == MainState::PLAYING && substate_ != Substate::NONE
                        ? Json(rx::player::to_string(substate_))
                        : Json());
  p.set("reception", state_ == MainState::PLAYING ? Json(to_string(reception_)) : Json());
  p.set("key", to_string(key_));
  p.set("service", svc_ && state_ == MainState::PLAYING ? service_json(*svc_, true) : Json());
  Json list = Json::array();
  for (const auto& s : d_.sem.services()) list.push(service_json(s, false));
  p.set("services", list);
  p.set("service_list", rx::sem::to_string(d_.sem.list_status()));
  Json langs = Json::array();
  if (state_ == MainState::PLAYING)
    for (const auto& a : comps_.audio) {
      Json l = Json::object();
      l.set("audio_pid", a.pid).set("language", a.language);
      langs.push(l);
    }
  p.set("languages", langs);
  p.set("audio_pid", state_ == MainState::PLAYING ? Json(audio_pid_) : Json());
  p.set("offset_s", state_ == MainState::PLAYING ? Json(std::lround(d_.player.get_state().offset_s)) : Json(0));
  Json vol = Json::object();
  vol.set("level", volume_).set("muted", muted_);
  p.set("volume", vol);
  p.set("error_code", error_code_ ? Json(*error_code_) : Json());
  p.set("show_reconnecting", show_reconnecting_);
  p.set("number_entry", number_entry_);
  return p;
}

// ---------------------------------------------------------------- channel change

void Zapper::start_by_id(int service_id, const std::string& cmd_id) {
  const rx::sem::Service* s = d_.sem.find(service_id);
  if (!s) {
    complete_ok(cmd_id);  // unknown: no change
    return;
  }
  start_service(*s, cmd_id);
}

void Zapper::next_prev(const std::string& id, int step) {
  const auto& list = d_.sem.services();
  if (list.empty()) {
    complete_fail(id, "service_unavailable");
    return;
  }
  // Base: the current service; in IDLE the last selected one, or the first if it is gone.
  int base = svc_ ? svc_->service_id : last_selected_;
  auto it = std::find_if(list.begin(), list.end(), [&](const auto& s) { return s.service_id == base; });
  std::size_t idx;
  if (it == list.end()) {
    idx = 0;
    if (state_ != MainState::IDLE || last_selected_ >= 0) idx = step > 0 ? 0 : list.size() - 1;
    if (state_ == MainState::IDLE && last_selected_ < 0) idx = 0;
  } else {
    const auto n = static_cast<long>(list.size());
    idx = static_cast<std::size_t>(((it - list.begin()) + step + n) % n);  // wrap-around (FR-14, FR-15)
  }
  start_service(list[idx], id);
}

void Zapper::digit(const std::string& id, int d) {
  if (number_entry_.size() >= kMaxDigits) number_entry_.clear();
  number_entry_ += static_cast<char>('0' + d);
  Json p = Json::object();
  p.set("digits", number_entry_);
  api_.event("service.number-entry", p);
  d_.control.cancel_timer(number_timer_);
  number_timer_ = d_.control.add_timer(static_cast<unsigned>(d_.config.timeouts.number_entry_s * 1000), [this]() {
    number_timer_ = 0;
    start_number("");
    return false;
  });
  complete_ok(id);
}

void Zapper::number_confirm(const std::string& id) {
  d_.control.cancel_timer(number_timer_);
  number_timer_ = 0;
  start_number(id);
}

void Zapper::start_number(const std::string& cmd_id) {
  const int number = number_entry_.empty() ? -1 : std::atoi(number_entry_.c_str());
  number_entry_.clear();
  Json p = Json::object();
  p.set("digits", "");
  api_.event("service.number-entry", p);
  const rx::sem::Service* s = number >= 0 ? d_.sem.find_number(number) : nullptr;
  if (!s) {
    complete_ok(cmd_id);  // an unknown number completes with success and no change
    return;
  }
  start_service(*s, cmd_id);
}

std::uint16_t Zapper::choose_port() const {
  // A free even port P with P+1 also free (P+1 is reserved for RTCP).
  for (std::uint16_t p = 50000; p < 51000; p += 2) {
    bool ok = true;
    for (std::uint16_t q : {p, static_cast<std::uint16_t>(p + 1)}) {
      GSocket* s = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_UDP, nullptr);
      GInetAddress* any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
      GSocketAddress* a = g_inet_socket_address_new(any, q);
      ok = ok && s && g_socket_bind(s, a, FALSE, nullptr);
      g_object_unref(a);
      g_object_unref(any);
      if (s) g_object_unref(s);
    }
    if (ok) return p;
  }
  return 0;
}

std::uint16_t Zapper::choose_audio(const rx::psi::ServiceComponents& c) const {
  // FR-51, FR-52: the preferred language if the service offers it, else the first audio stream.
  if (preference_)
    for (const auto& a : c.audio)
      if (a.language == *preference_) return a.pid;
  return c.audio.front().pid;
}

void Zapper::start_service(const rx::sem::Service& s, const std::string& cmd_id) {
  // A new channel change aborts the one in progress (SC-04).
  if (state_ == MainState::ZAPPING && !start_.restore) {
    complete_fail(start_.cmd_id, "aborted");
    start_.cmd_id.clear();
  }
  // Pending timeshift commands of the old service end with it.
  for (const auto& sid : seek_ids_) complete_fail(sid, "aborted");
  for (const auto& pid : player_cmd_ids_) complete_fail(pid, "aborted");
  seek_ids_.clear();
  player_cmd_ids_.clear();
  player_cmd_op_.clear();
  d_.control.cancel_timer(seek_timer_);
  seek_timer_ = 0;
  seek_total_ = seek_presses_ = 0;

  close_all(true);
  if (key_ == KeyState::verifying) set_key(KeyState::entered);

  svc_ = s;
  last_selected_ = s.service_id;
  error_code_.reset();
  state_ = MainState::ZAPPING;
  substate_ = Substate::NONE;
  reception_ = Reception::RECEIVING;
  show_reconnecting_ = false;
  comps_ = {};
  emit_state();

  start_ = Start{};
  start_.gen = ++gen_;
  start_.service_id = s.service_id;
  start_.cmd_id = cmd_id;
  start_.phase = Phase::setup;
  if (!s.url_valid) {
    fail_start("service_unavailable", "invalid_rtsp_url");
    return;
  }
  begin_stream(false);
}

// SETUP and PLAY, then the phases of ST-02 (also used by a restore attempt).
void Zapper::begin_stream(bool restore) {
  const unsigned gen = start_.gen;
  start_.restore = restore;
  start_.phase = Phase::setup;
  const std::uint16_t port = choose_port();
  d_.rtsp.setup_and_play(
      svc_->rtsp_url, port,
      [this, gen, port]() {
        if (gen != start_.gen) return false;
        if (d_.input.input_open(port) != rx::input::Result::ok) return false;
        start_.pat_ch = d_.demux.live_section_open(rx::demux::kPatPid, rx::demux::kTableIdPat);
        return true;
      },
      [this, gen](bool ok, const std::string& cause) {
        if (gen != start_.gen) return;
        if (!ok) {
          if (start_.restore) {
            restore_failed("fail");
          } else {
            fail_start("rtsp_setup_failed", cause);
          }
          return;
        }
        phase_ok(Phase::setup);
        start_.phase = Phase::first_data;
        phase_timer(Phase::first_data, d_.config.timeouts.first_rtp_s, "no_stream");
      });
}

void Zapper::phase_timer(Phase p, double seconds, const std::string& code) {
  d_.control.cancel_timer(start_.timer);
  const unsigned gen = start_.gen;
  start_.timer = d_.control.add_timer(static_cast<unsigned>(seconds * 1000), [this, gen, p, code]() {
    start_.timer = 0;
    if (gen != start_.gen || start_.phase != p) return false;
    if (start_.restore) {
      restore_failed("fail");
    } else {
      fail_start(code, p == Phase::check ? "no_video_start" : "timeout");
    }
    return false;
  });
}

void Zapper::phase_ok(Phase p) {
  d_.control.cancel_timer(start_.timer);
  start_.timer = 0;
  if (!start_.restore)
    rx::log::write("ZAP", "PHASE", {{"phase", phase_name(static_cast<int>(p))}, {"result", "ok"}});
}

void Zapper::fail_start(const std::string& code, const std::string& cause) {
  rx::log::write("ZAP", "PHASE", {{"phase", phase_name(static_cast<int>(start_.phase))}, {"result", code}});
  rx::log::write("ZAP", "ERROR", {{"code", code}, {"cause", cause}});
  d_.control.cancel_timer(start_.timer);
  start_.timer = 0;
  const std::string cmd = start_.cmd_id;
  start_ = Start{};
  start_.gen = ++gen_;
  close_all(true);
  if (key_ == KeyState::verifying) set_key(KeyState::entered);  // failed before the ECM result
  state_ = MainState::IDLE;
  substate_ = Substate::NONE;
  error_code_ = code;
  emit_state();
  if (!cmd.empty()) {
    complete_fail(cmd, code);
  } else {
    send_error(code);
  }
}

void Zapper::key_invalid() {
  // ST-02 KeyInvalid: reset, TEARDOWN, key_invalid, dialog open; nothing recorded.
  rx::log::write("ZAP", "PHASE", {{"phase", "ecm"}, {"result", "key_invalid"}});
  rx::log::write("ZAP", "ERROR", {{"code", "key_invalid"}, {"cause", "ecm_authentication"}});
  d_.control.cancel_timer(start_.timer);
  const std::string cmd = start_.cmd_id;
  retry_service_ = start_.service_id;
  start_ = Start{};
  start_.gen = ++gen_;
  close_all(true);
  d_.ca.reset();
  set_key(KeyState::invalid);
  state_ = MainState::IDLE;
  error_code_ = "key_invalid";
  emit_state();
  if (!cmd.empty()) {
    complete_fail(cmd, "key_invalid");
  } else {
    send_error("key_invalid");
  }
}

void Zapper::close_stream(bool teardown) {
  for (auto* ch : {&start_.pat_ch, &start_.pmt_ch, &start_.ecm_ch}) {
    if (*ch) d_.demux.live_channel_close(*ch);
    *ch = 0;
  }
  while (d_.demux.take_section()) {
  }
  d_.input.input_close();
  if (teardown) {
    d_.rtsp.teardown(nullptr);  // best effort
  } else {
    d_.rtsp.abort();
  }
}

void Zapper::close_all(bool teardown) {
  d_.control.cancel_timer(interruption_timer_);
  interruption_timer_ = 0;
  d_.control.cancel_timer(restore_timer_);
  restore_timer_ = 0;
  d_.control.cancel_timer(events_timer_);
  events_timer_ = 0;
  if (record_ch_) d_.demux.live_channel_close(record_ch_);  // no more append
  record_ch_ = 0;
  if (player_open_) d_.player.close();  // returns after the feeding thread has stopped
  player_open_ = false;
  close_stream(teardown);
  if (cw_ready_) d_.ca.clear_cw();  // only after close of the Media Player
  cw_ready_ = false;
  at_end_of_buffer_ = false;
}

void Zapper::end_playback(const std::string& code) {
  rx::log::write("ZAP", "ERROR", {{"code", code}, {"cause", "playback_end"}});
  for (const auto& sid : seek_ids_) complete_fail(sid, code);
  for (const auto& pid : player_cmd_ids_) complete_fail(pid, code);
  seek_ids_.clear();
  player_cmd_ids_.clear();
  player_cmd_op_.clear();
  start_ = Start{};
  start_.gen = ++gen_;
  close_all(true);
  state_ = MainState::IDLE;
  substate_ = Substate::NONE;
  reception_ = Reception::RECEIVING;
  show_reconnecting_ = false;
  error_code_ = code;
  emit_state();
  send_error(code);
}

// ---------------------------------------------------------------- stream events

void Zapper::on_input_event(const rx::input::InputEvent& e) {
  using T = rx::input::InputEvent::Type;
  if (e.type == T::socket_error) {
    rx::log::write("IN", "SOCKET_ERROR", {{"detail", "\"" + e.detail + "\""}});
    return;  // reception monitoring detects the missing data
  }
  if (start_.phase == Phase::first_data && e.type == T::first_data) first_data_seen();
  if (state_ == MainState::PLAYING && reception_ == Reception::RECEIVING) arm_interruption();
}

void Zapper::first_data_seen() {
  phase_ok(Phase::first_data);
  start_.phase = Phase::psi;
  phase_timer(Phase::psi, d_.config.timeouts.pat_pmt_s, "pat_pmt_timeout");
}

void Zapper::on_sections() {
  while (auto s = d_.demux.take_section()) {
    if (s->channel == 0) continue;
    if (s->channel == start_.pat_ch && s->table_id == rx::demux::kTableIdPat) {
      on_pat(*s);
    } else if (s->channel == start_.pmt_ch && s->table_id == rx::demux::kTableIdPmt) {
      on_pmt(*s);
    } else if (s->channel == start_.ecm_ch && s->table_id == rx::demux::kTableIdEcm) {
      on_ecm(*s);
    }
  }
}

void Zapper::on_pat(const rx::demux::Section& s) {
  // A PAT may be taken from the queue before the first-data event of the
  // same packet group: it is accepted in that phase too.
  if ((start_.phase != Phase::psi && start_.phase != Phase::first_data) || start_.pmt_ch) return;
  const auto r = rx::psi::parse_pat(s.bytes, static_cast<std::uint16_t>(start_.service_id));
  if (r.status == rx::psi::Status::discarded) return;
  if (r.status != rx::psi::Status::ok) {
    if (start_.restore) {
      restore_failed("pid_changed");
    } else {
      fail_start(rx::psi::to_string(r.status), "pat");
    }
    return;
  }
  start_.pmt_pid = r.pmt_pid;
  start_.pmt_ch = d_.demux.live_section_open(r.pmt_pid, rx::demux::kTableIdPmt);
}

void Zapper::on_pmt(const rx::demux::Section& s) {
  // Like the PAT, a PMT of the first packet group may be taken from the queue
  // before the first-data event: the section shows that data has arrived
  // (DECISIONS.md D-39).
  if (start_.phase == Phase::first_data && start_.pmt_ch) first_data_seen();
  if (start_.phase != Phase::psi) {
    // Later repetitions while playing: FR-81, only the version is compared
    // (the change is logged by the DEMUX, DMX SECTION).
    if (state_ == MainState::PLAYING) rx::psi::check_pmt_repetition(s.bytes, static_cast<std::uint16_t>(start_.service_id), pmt_version_);
    return;
  }
  const auto r = rx::psi::parse_pmt(s.bytes, static_cast<std::uint16_t>(start_.service_id));
  if (r.status == rx::psi::Status::discarded) return;
  if (r.status != rx::psi::Status::ok) {
    if (start_.restore) {
      restore_failed("pid_changed");
    } else {
      fail_start(rx::psi::to_string(r.status), "pmt");
    }
    return;
  }
  if (start_.restore) {
    // TR-19: the PIDs of the PMT must equal those found at the start.
    auto pids = [](const rx::psi::ServiceComponents& c) {
      std::vector<std::uint16_t> v{c.video_pid, c.ca_pid};
      for (const auto& a : c.audio) v.push_back(a.pid);
      return v;
    };
    if (pids(r.components) != pids(comps_)) {
      restore_failed("pid_changed");
      return;
    }
  } else {
    comps_ = r.components;
    pmt_version_ = r.components.version_number;
    audio_pid_ = choose_audio(comps_);
    Json langs = Json::array();
    for (const auto& a : comps_.audio) {
      Json l = Json::object();
      l.set("audio_pid", a.pid).set("language", a.language);
      langs.push(l);
    }
    Json p = Json::object();
    p.set("languages", langs);
    api_.event("audio.languages-changed", p);
  }
  start_.comps = r.components;
  phase_ok(Phase::psi);
  start_.phase = Phase::ecm;
  start_.ecm_ch = d_.ca.open_ecm_filter(r.components.ca_pid);
  // 2 s from the PMT, not restarted by discarded ECM sections.
  phase_timer(Phase::ecm, d_.config.timeouts.ecm_s, "ecm_timeout");
  if (!start_.restore && key_ == KeyState::entered) set_key(KeyState::verifying);
}

void Zapper::on_ecm(const rx::demux::Section& s) {
  using O = rx::ca::EcmOutcome;
  if (start_.phase != Phase::ecm) {
    // After the control word CA control only checks the repetitions (ARCH-08):
    // a changed ECM is processed again; another control word or crypto period
    // is logged by the CA SDK and otherwise ignored (DECISIONS.md D-29).
    if (cw_ready_ && !start_.restore)
      d_.ca.on_ecm(s.bytes, static_cast<std::uint16_t>(start_.service_id));
    return;
  }
  const auto outcome = d_.ca.on_ecm(s.bytes, static_cast<std::uint16_t>(start_.service_id));
  if (outcome == O::discarded) return;  // wait for the next repetition (timer not restarted)
  if (start_.restore) {
    if (outcome == O::cw_ready) {
      restore_ok();
    } else {
      restore_failed(outcome == O::cw_changed ? "cw_changed" : "fail");
    }
    return;
  }
  if (outcome == O::key_invalid) {
    key_invalid();
    return;
  }
  if (outcome != O::cw_ready) {
    fail_start("internal_error", "process_ecm");
    return;
  }
  cw_ready_ = true;
  set_key(KeyState::valid);
  phase_ok(Phase::ecm);
  open_player();
}

void Zapper::open_player() {
  start_.phase = Phase::check;
  std::vector<std::uint16_t> pids;
  for (const auto& a : comps_.audio) pids.push_back(a.pid);
  const auto r = d_.player.open(static_cast<std::uint16_t>(start_.service_id), comps_.video_pid, pids, audio_pid_);
  if (r != rx::player::Result::ok) {
    fail_start("pipeline_error", "open");
    return;
  }
  player_open_ = true;
  // Recording starts only after the key has been verified (FR-82).
  rx::player::MediaPlayer* mp = &d_.player;
  record_ch_ = d_.demux.live_record_open([mp](const std::uint8_t* data, std::size_t len,
                                              rx::demux::ArrivalTime t, bool discont) {
    mp->append(data, len, t, discont);
  });
  phase_timer(Phase::check, d_.config.timeouts.descrambling_check_s, "descrambling_failed");
}

void Zapper::playing_started() {
  phase_ok(Phase::first_frame);
  start_.phase = Phase::none;
  const std::string cmd = start_.cmd_id;
  start_.cmd_id.clear();
  state_ = MainState::PLAYING;
  substate_ = Substate::LIVE;
  reception_ = Reception::RECEIVING;
  show_reconnecting_ = false;
  emit_state();
  api_.event("service.changed", service_json(*svc_, true));
  Json al = Json::object();
  for (const auto& a : comps_.audio)
    if (a.pid == audio_pid_) al.set("audio_pid", a.pid).set("language", a.language);
  api_.event("audio.language-changed", al);
  complete_ok(cmd);
  arm_interruption();
  schedule_events_timer();
}

void Zapper::on_player_event(const PlayerEvent& e) {
  using T = PlayerEvent::Type;
  switch (e.type) {
    case T::descrambling_check:
      if (start_.phase != Phase::check) break;
      if (!e.check_ok) {
        fail_start("descrambling_failed", "check_failed");
        break;
      }
      phase_ok(Phase::check);
      start_.phase = Phase::first_frame;
      if (start_.picture_seen) playing_started();
      break;
    case T::done:
      if (e.op == "open") {
        if (e.result == rx::player::Result::ok) {
          if (start_.phase == Phase::first_frame) {
            playing_started();
          } else if (start_.phase == Phase::check) {
            // First picture before the check result: PLAYING follows the
            // successful check (the check stays required, DECISIONS.md D-28).
            start_.picture_seen = true;
          }
        } else if (state_ == MainState::ZAPPING) {
          fail_start("pipeline_error", "open");
        }
        break;
      }
      if (e.op == player_cmd_op_ || (e.op == "seek" && player_cmd_op_ == "seek")) {
        const auto ids = player_cmd_ids_;
        const std::string op = player_cmd_op_;
        player_cmd_ids_.clear();
        player_cmd_op_.clear();
        if (op == "select_audio" && e.result == rx::player::Result::ok) {
          std::string lang = "und";
          for (const auto& a : comps_.audio)
            if (a.pid == audio_pid_) lang = a.language;
          if (lang != "und") preference_ = lang;  // FR-52; FR-98: "Unknown" keeps the preference
          Json p = Json::object();
          p.set("audio_pid", audio_pid_).set("language", lang);
          api_.event("audio.language-changed", p);
        }
        for (const auto& id : ids) {
          if (e.result == rx::player::Result::ok) {
            complete_ok(id);
          } else {
            complete_fail(id, rx::player::to_string(e.result));
          }
        }
      }
      break;
    case T::state_changed:
      substate_ = e.substate;
      if (state_ == MainState::PLAYING) emit_state();
      if (e.substate != Substate::LIVE) at_end_of_buffer_ = false;
      break;
    case T::position: {
      last_offset_ = e.offset_s;
      Json p = Json::object();
      p.set("offset_s", std::lround(e.offset_s));
      if (state_ == MainState::PLAYING) api_.event("timeshift.position-changed", p);
      break;
    }
    case T::end_of_buffer:
      at_end_of_buffer_ = true;
      if (reception_ == Reception::STOPPED) {
        end_playback("reconnect_failed");  // SC-13 step 3
      } else if (reception_ == Reception::RECONNECTING) {
        set_reception(Reception::RECONNECTING, true);  // "Reconnecting..."
      }
      break;
    case T::error:
      rx::log::write("ZAP", "ERROR", {{"code", "pipeline_error"}, {"cause", "\"" + e.detail + "\""}});
      if (state_ == MainState::ZAPPING) {
        fail_start("pipeline_error", "pipeline");
      } else if (state_ == MainState::PLAYING) {
        end_playback("pipeline_error");
      }
      break;
    case T::first_frame:
      break;
  }
}

// ---------------------------------------------------------------- reception (ARCH-06)

void Zapper::arm_interruption() {
  d_.control.cancel_timer(interruption_timer_);
  interruption_timer_ =
      d_.control.add_timer(static_cast<unsigned>(d_.config.timeouts.interruption_s * 1000), [this]() {
        interruption_timer_ = 0;
        if (state_ == MainState::PLAYING && reception_ == Reception::RECEIVING) start_restore();
        return false;
      });
}

void Zapper::on_keepalive_failed() {
  if (state_ == MainState::PLAYING && reception_ == Reception::RECEIVING) start_restore();
}

void Zapper::start_restore() {
  d_.control.cancel_timer(interruption_timer_);
  interruption_timer_ = 0;
  // Show "Reconnecting..." at once when playback is at the live edge.
  set_reception(Reception::RECONNECTING, substate_ == Substate::LIVE && at_end_of_buffer_);
  if (record_ch_) d_.demux.live_channel_close(record_ch_);  // nothing of a failed attempt is recorded
  record_ch_ = 0;
  start_.attempt = 0;
  restore_attempt();
}

void Zapper::restore_attempt() {
  ++start_.attempt;
  const int n = start_.attempt;
  start_.gen = ++gen_;
  start_.phase = Phase::setup;
  start_.restore = true;
  start_.pmt_ch = 0;
  // TEARDOWN (best effort), close the old input, wait 1, 2 or 4 s.
  close_stream(true);
  const unsigned gen = start_.gen;
  restore_timer_ = d_.control.add_timer(static_cast<unsigned>(kRestoreWait[n - 1] * 1000), [this, gen]() {
    restore_timer_ = 0;
    if (gen == start_.gen) begin_stream(true);
    return false;
  });
}

void Zapper::restore_failed(const std::string& result) {
  rx::log::write("RTSP", "RESTORE", {{"attempt", std::to_string(start_.attempt)}, {"result", result}});
  d_.control.cancel_timer(start_.timer);
  start_.timer = 0;
  if (start_.attempt < kRestoreAttempts) {
    restore_attempt();
    return;
  }
  // Third attempt failed: STOPPED, notification while the buffer plays (SC-13).
  close_stream(true);
  start_.phase = Phase::none;
  start_.restore = false;
  start_.gen = ++gen_;
  set_reception(Reception::STOPPED, false);
  rx::log::write("ZAP", "ERROR", {{"code", "reconnect_failed"}, {"cause", "restore"}});
  send_error("reconnect_failed");
  if (substate_ == Substate::LIVE || at_end_of_buffer_) end_playback("reconnect_failed");  // at once if live
}

void Zapper::restore_ok() {
  rx::log::write("RTSP", "RESTORE", {{"attempt", std::to_string(start_.attempt)}, {"result", "ok"}});
  d_.control.cancel_timer(start_.timer);
  start_.timer = 0;
  start_.phase = Phase::none;
  start_.restore = false;
  // mark_reconnect before the first packet group of the restored stream.
  d_.player.mark_reconnect();
  rx::player::MediaPlayer* mp = &d_.player;
  record_ch_ = d_.demux.live_record_open([mp](const std::uint8_t* data, std::size_t len,
                                              rx::demux::ArrivalTime t, bool discont) {
    mp->append(data, len, t, discont);
  });
  at_end_of_buffer_ = false;
  set_reception(Reception::RECEIVING, false);
  arm_interruption();
}

// ---------------------------------------------------------------- timeshift and volume

void Zapper::seek_press(const std::string& id, int delta) {
  // Clamp the running total to the reachable range (oldest kept moment .. live).
  const auto st = d_.player.get_state();
  const double offset = st.offset_s;
  const double range = st.oldest_s && st.newest_s ? *st.newest_s - *st.oldest_s : 0;
  const double back_limit = -(range - offset);
  seek_total_ += delta;
  if (seek_total_ > offset) seek_total_ = static_cast<int>(std::floor(offset));
  if (seek_total_ < back_limit) seek_total_ = static_cast<int>(std::ceil(back_limit));
  if (substate_ == Substate::LIVE && seek_total_ > 0) seek_total_ = 0;  // F at live adds nothing
  ++seek_presses_;
  seek_ids_.push_back(id);
  d_.control.cancel_timer(seek_timer_);
  seek_timer_ = d_.control.add_timer(kDebounceMs, [this]() {
    seek_timer_ = 0;
    run_seek();
    return false;
  });
}

void Zapper::run_seek() {
  const auto ids = seek_ids_;
  const int total = seek_total_;
  const int presses = seek_presses_;
  seek_ids_.clear();
  seek_total_ = seek_presses_ = 0;
  if (total == 0 || state_ != MainState::PLAYING) {
    for (const auto& id : ids) complete_ok(id);  // e.g. F at live: no change
    return;
  }
  rx::log::write("ZAP", "SEEK", {{"total_s", std::to_string(total)}, {"presses", std::to_string(presses)}});
  player_cmd_ids_ = ids;
  player_cmd_op_ = "seek";
  if (d_.player.seek(total) != rx::player::Result::ok) {
    player_cmd_ids_.clear();
    player_cmd_op_.clear();
    for (const auto& id : ids) complete_fail(id, "invalid_state");
  }
}

void Zapper::volume(const std::string& id, int delta, bool toggle_mute) {
  if (toggle_mute) {
    muted_ = !muted_;
  } else {
    if (muted_) muted_ = false;  // FR-43: unmute and change from the level before muting
    volume_ = std::clamp(volume_ + delta, 0, 100);
  }
  d_.player.set_volume(volume_);
  d_.player.set_mute(muted_);
  Json p = Json::object();
  p.set("level", volume_).set("muted", muted_);
  api_.event("volume.changed", p);
  complete_ok(id);
}

void Zapper::schedule_events_timer() {
  d_.control.cancel_timer(events_timer_);
  events_timer_ = 0;
  if (state_ != MainState::PLAYING || !svc_) return;
  const std::int64_t now = now_unix();
  std::int64_t at = 0;
  if (auto c = d_.sem.current_event(svc_->service_id, now)) at = c->end();
  else if (auto n = d_.sem.next_event(svc_->service_id, now)) at = n->start;
  if (at <= now) return;
  const std::int64_t ms = std::min<std::int64_t>((at - now) * 1000 + 200, 24LL * 3600 * 1000);
  events_timer_ = d_.control.add_timer(static_cast<unsigned>(ms), [this]() {
    events_timer_ = 0;
    if (state_ == MainState::PLAYING && svc_) {
      Json p = service_json(*svc_, true);
      Json q = Json::object();
      q.set("service_id", svc_->service_id).set("current_event", *p.get("current_event")).set("next_event", *p.get("next_event"));
      api_.event("service.events-changed", q);
      schedule_events_timer();
    }
    return false;
  });
}

// ---------------------------------------------------------------- service list and EPG

void Zapper::on_list_status(rx::sem::ListStatus s) {
  Json p = Json::object();
  p.set("status", rx::sem::to_string(s));
  api_.event("service.list-status", p);
}

void Zapper::on_services_changed() {
  Json list = Json::array();
  for (const auto& s : d_.sem.services()) list.push(service_json(s, false));
  Json p = Json::object();
  p.set("services", list);
  api_.event("service.list-changed", p);

  if (svc_ && state_ != MainState::IDLE) {
    const rx::sem::Service* now = d_.sem.find(svc_->service_id);
    if (!now) {
      // SC-15: the playing (or starting) service was removed.
      if (state_ == MainState::ZAPPING) {
        fail_start("service_unavailable", "removed");
      } else {
        end_playback("service_unavailable");
      }
      return;
    }
    svc_->name = now->name;
    svc_->number = now->number;
  }
  if (want_start_ && state_ == MainState::IDLE && (key_ == KeyState::entered || key_ == KeyState::valid) &&
      !d_.sem.services().empty()) {
    want_start_ = false;
    start_service(d_.sem.services().front(), "");
  }
}

void Zapper::on_epg_changed(const std::string& date) {
  Json p = Json::object();
  p.set("date", date);
  api_.event("epg.changed", p);
  if (state_ == MainState::PLAYING && svc_) {
    Json s = service_json(*svc_, true);
    Json q = Json::object();
    q.set("service_id", svc_->service_id).set("current_event", *s.get("current_event")).set("next_event", *s.get("next_event"));
    api_.event("service.events-changed", q);
    schedule_events_timer();
  }
}

// ---------------------------------------------------------------- shutdown (SC-17)

void Zapper::shutdown(std::function<void()> done) {
  for (unsigned t : {number_timer_, seek_timer_, start_.timer}) d_.control.cancel_timer(t);
  number_timer_ = seek_timer_ = start_.timer = 0;
  start_.gen = ++gen_;
  if (record_ch_) d_.demux.live_channel_close(record_ch_);
  record_ch_ = 0;
  if (player_open_) d_.player.close();
  player_open_ = false;
  for (auto* ch : {&start_.pat_ch, &start_.pmt_ch, &start_.ecm_ch}) {
    if (*ch) d_.demux.live_channel_close(*ch);
    *ch = 0;
  }
  d_.input.input_close();
  d_.control.cancel_timer(interruption_timer_);
  d_.control.cancel_timer(restore_timer_);
  d_.control.cancel_timer(events_timer_);
  interruption_timer_ = restore_timer_ = events_timer_ = 0;
  // TEARDOWN if a session is active (1 s, best effort), then reset the keys.
  d_.rtsp.teardown([this, done]() {
    d_.ca.reset();
    if (done) done();
  });
}

}  // namespace rx::zap
