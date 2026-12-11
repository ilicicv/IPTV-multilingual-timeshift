#include "player/media_player.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>

#include "common/log.h"

namespace rx::player {
namespace {

using std::chrono::duration;

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

std::string fmt1(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%.1f", v);
  return b;
}

}  // namespace

const char* to_string(Result r) {
  switch (r) {
    case Result::ok: return "ok";
    case Result::invalid_argument: return "invalid_argument";
    case Result::invalid_state: return "invalid_state";
    case Result::pipeline_error: return "pipeline_error";
  }
  return "?";
}

const char* to_string(Substate s) {
  switch (s) {
    case Substate::NONE: return "NONE";
    case Substate::LIVE: return "LIVE";
    case Substate::PAUSED: return "PAUSED";
    case Substate::TIMESHIFT: return "TIMESHIFT";
  }
  return "?";
}

MediaPlayer::MediaPlayer(ControlContext& control, PlayerOptions options, EventFn on_event)
    : control_(control), opt_(std::move(options)), on_event_(std::move(on_event)) {}

MediaPlayer::~MediaPlayer() {
  if (open_) close();
}

// ---------------------------------------------------------------- helpers

void MediaPlayer::emit(PlayerEvent e) {
  if (on_event_) on_event_(e);
}

void MediaPlayer::log_op(const char* op, Result r) {
  rx::log::write("MP", "MP_OP", {{"op", op}, {"result", to_string(r)}, {"offset_s", fmt1(open_ ? offset_now() : 0)}});
}

void MediaPlayer::set_substate(Substate s) {
  if (s == substate_) return;
  substate_ = s;
  PlayerEvent e{PlayerEvent::Type::state_changed};
  e.substate = s;
  emit(e);
}

void MediaPlayer::finish(const char* op, Result r) {
  pending_op_.clear();
  PlayerEvent e{PlayerEvent::Type::done};
  e.op = op;
  e.result = r;
  emit(e);
}

double MediaPlayer::offset_now() {
  if (!buffer_) return 0;
  Position pos;
  {
    std::lock_guard<std::mutex> lock(feed_mutex_);
    if (!started_) return 0;
    pos = position_;
  }
  if (pos >= buffer_->end()) return 0;
  const auto off = buffer_->offset_s(pos, buffer_->end());
  return off ? std::max(0.0, *off) : 0.0;
}

void MediaPlayer::send_position() {
  PlayerEvent e{PlayerEvent::Type::position};
  e.offset_s = offset_now();
  emit(e);
}

void MediaPlayer::jump_to(Position pos, const char* reason) {
  {
    std::lock_guard<std::mutex> lock(feed_mutex_);
    demux_->playback_flush(rx::demux::FlushScope::all);
    position_ = pos;
    started_ = true;
    at_end_ = false;
    pipeline_->flush(rx::pipeline::Scope::all);
  }
  clear_full(true, true);
  feed_cv_.notify_all();
  rx::log::write("MP", "FLUSH", {{"reason", reason}});
}

void MediaPlayer::clear_full(bool video, bool audio) {
  std::lock_guard<std::mutex> lock(signal_mutex_);
  if (video) full_video_sig_ = false;
  if (audio) full_audio_sig_ = false;
}

void MediaPlayer::start_paused_timer() {
  stop_paused_timer();
  // `position` every 1 s while PAUSED; also moves an overwritten position.
  paused_timer_ = control_.add_timer(1000, [this]() {
    if (!open_ || substate_ != Substate::PAUSED) {
      paused_timer_ = 0;
      return false;
    }
    Position pos;
    {
      std::lock_guard<std::mutex> lock(feed_mutex_);
      pos = position_;
    }
    if (started_ && pos < buffer_->oldest() && pending_op_.empty()) {
      // FR-29: move to the oldest kept moment, stay PAUSED, no message.
      if (auto rap = buffer_->oldest_rap()) {
        ignore_flush_done_++;
        jump_to(*rap, "seek");
      }
    }
    send_position();
    return true;
  });
}

void MediaPlayer::stop_paused_timer() {
  control_.cancel_timer(paused_timer_);
  paused_timer_ = 0;
}

// ---------------------------------------------------------------- operations

Result MediaPlayer::open(std::uint16_t service_id, std::uint16_t video_pid, std::vector<std::uint16_t> audio_pids,
                         std::uint16_t audio_pid) {
  (void)service_id;  // part of the ARCH-25 interface; not needed by the player (D-17)
  if (open_) {
    log_op("open", Result::invalid_state);
    return Result::invalid_state;
  }
  if (audio_pids.empty() || std::find(audio_pids.begin(), audio_pids.end(), audio_pid) == audio_pids.end() ||
      video_pid > 0x1FFF) {
    log_op("open", Result::invalid_argument);
    return Result::invalid_argument;
  }
  ++gen_;
  const unsigned gen = gen_;
  buffer_ = std::make_unique<RamTimeshiftBuffer>(opt_.limits, video_pid);
  pipeline_ = std::make_unique<rx::pipeline::MediaPipeline>(
      [this, gen](const rx::pipeline::Event& e) {
        control_.post([this, gen, e]() {
          if (gen == gen_ && open_) on_pipeline_event(e);
        });
      },
      [this](rx::pipeline::Branch which, bool need) { on_data_signal(which, need); });

  if (pipeline_->create(opt_.pipeline) != rx::pipeline::Result::ok) {
    pipeline_.reset();
    buffer_.reset();
    log_op("open", Result::pipeline_error);
    return Result::pipeline_error;
  }
  pipeline_->set_volume(volume_ / 100.0);
  pipeline_->set_mute(mute_);
  demux_ = std::make_unique<rx::demux::PlaybackDemux>(pipeline_.get());
  demux_->playback_select(video_pid, audio_pid);

  video_pid_ = video_pid;
  audio_pids_ = std::move(audio_pids);
  {
    std::lock_guard<std::mutex> lock(feed_mutex_);
    stop_ = false;
    started_ = false;
    position_ = 0;
    check_done_ = false;
    at_end_ = false;
    at_end_reported_ = false;
  }
  clear_full(true, true);
  gen_feed_ = gen_;
  first_append_ = true;
  last_append_ms_ = now_ms();
  ignore_flush_done_ = 0;
  dump_done_ = false;
  open_ = true;
  substate_ = Substate::NONE;
  pending_op_ = "open";

  if (pipeline_->play() != rx::pipeline::Result::ok) {
    open_ = false;
    pipeline_->destroy();
    demux_.reset();
    pipeline_.reset();
    buffer_.reset();
    pending_op_.clear();
    log_op("open", Result::pipeline_error);
    return Result::pipeline_error;
  }
  feeder_ = std::thread(&MediaPlayer::feeding_loop, this);
  // MPA QOS once per minute while a service is open (ARCH-28).
  qos_timer_ = control_.add_timer(60 * 1000, [this]() {
    if (pipeline_) pipeline_->report_qos();
    return open_;
  });
  if (opt_.test_build) test_timer_ = control_.add_timer(1000, [this]() {
    on_test_timer();
    return open_;
  });
  log_op("open", Result::ok);
  return Result::ok;
}

void MediaPlayer::append(const std::uint8_t* data, std::size_t len, Time arrival, bool discont) {
  RamTimeshiftBuffer* b = buffer_.get();
  if (b == nullptr) return;
  b->append(data, len, arrival, discont);
  last_append_ms_ = now_ms();
  if (first_append_.exchange(false)) rx::log::write("MP", "RECORD", {{"first", "1"}});
  feed_cv_.notify_all();
}

Result MediaPlayer::mark_reconnect() {
  if (!open_) return Result::invalid_state;
  buffer_->mark_reconnect();
  log_op("mark_reconnect", Result::ok);
  return Result::ok;
}

Result MediaPlayer::pause() {
  if (!open_ || !pending_op_.empty() || (substate_ != Substate::LIVE && substate_ != Substate::TIMESHIFT)) {
    log_op("pause", Result::invalid_state);
    return Result::invalid_state;
  }
  pending_op_ = "pause";
  pipeline_->pause();
  log_op("pause", Result::ok);
  return Result::ok;
}

Result MediaPlayer::resume() {
  if (!open_ || !pending_op_.empty() || substate_ != Substate::PAUSED) {
    log_op("resume", Result::invalid_state);
    return Result::invalid_state;
  }
  pending_op_ = "resume";
  pipeline_->play();
  log_op("resume", Result::ok);
  return Result::ok;
}

Result MediaPlayer::seek(double offset_s) {
  if (!open_ || !pending_op_.empty() || substate_ == Substate::NONE) {
    log_op("seek", Result::invalid_state);
    return Result::invalid_state;
  }
  const auto newest = buffer_->newest_time();
  const auto oldest = buffer_->oldest_time();
  Position pos;
  {
    std::lock_guard<std::mutex> lock(feed_mutex_);
    pos = position_;
  }
  if (!newest || !oldest) {
    log_op("seek", Result::ok);
    finish("seek", Result::ok);
    return Result::ok;
  }
  const Time current = pos >= buffer_->end() ? *newest : buffer_->time_of(pos).value_or(*oldest);
  const Time target = current + std::chrono::duration_cast<Clock::duration>(duration<double>(offset_s));

  pending_op_ = "seek";
  if (target >= *newest) {
    // Reaches the newest data: same result as go_live, also when paused.
    if (substate_ == Substate::LIVE) {
      log_op("seek", Result::ok);
      send_position();
      finish("seek", Result::ok);  // already live: nothing changes, no flush (FR-32)
      return Result::ok;
    }
    live_target_ = true;
    go_live_needs_play_ = substate_ == Substate::PAUSED;
    const auto rap = buffer_->newest_rap();
    jump_to(rap.value_or(buffer_->oldest()), "seek");
    log_op("seek", Result::ok);
    return Result::ok;
  }
  live_target_ = false;
  std::optional<Position> rap = target < *oldest ? buffer_->oldest_rap() : buffer_->rap_at_or_before(target);
  if (!rap) rap = buffer_->oldest_rap();  // FR-35: limit at the oldest random access point
  if (!rap) {
    log_op("seek", Result::ok);
    finish("seek", Result::ok);
    return Result::ok;
  }
  jump_to(*rap, "seek");
  log_op("seek", Result::ok);
  return Result::ok;
}

Result MediaPlayer::go_live() {
  if (!open_ || !pending_op_.empty() || (substate_ != Substate::PAUSED && substate_ != Substate::TIMESHIFT)) {
    log_op("go_live", Result::invalid_state);
    return Result::invalid_state;
  }
  pending_op_ = "go_live";
  live_target_ = true;
  go_live_needs_play_ = substate_ == Substate::PAUSED;
  const auto rap = buffer_->newest_rap();
  jump_to(rap.value_or(buffer_->oldest()), "go_live");
  log_op("go_live", Result::ok);
  return Result::ok;
}

Result MediaPlayer::select_audio(std::uint16_t audio_pid) {
  if (std::find(audio_pids_.begin(), audio_pids_.end(), audio_pid) == audio_pids_.end()) {
    log_op("select_audio", Result::invalid_argument);
    return Result::invalid_argument;
  }
  if (!open_ || !pending_op_.empty() || substate_ == Substate::NONE) {
    log_op("select_audio", Result::invalid_state);
    return Result::invalid_state;
  }
  pending_op_ = "select_audio";
  {
    std::lock_guard<std::mutex> lock(feed_mutex_);
    demux_->select_audio(audio_pid);
    demux_->playback_flush(rx::demux::FlushScope::audio);
    pipeline_->flush(rx::pipeline::Scope::audio);
  }
  clear_full(false, true);
  feed_cv_.notify_all();
  rx::log::write("MP", "FLUSH", {{"reason", "audio"}});
  log_op("select_audio", Result::ok);
  return Result::ok;
}

Result MediaPlayer::set_volume(int level) {
  if (level < 0 || level > 100 || level % 5 != 0) return Result::invalid_argument;
  volume_ = level;
  if (pipeline_) pipeline_->set_volume(level / 100.0);
  return Result::ok;
}

Result MediaPlayer::set_mute(bool on) {
  mute_ = on;
  if (pipeline_) pipeline_->set_mute(on);
  return Result::ok;
}

PlayerState MediaPlayer::get_state() {
  PlayerState s;
  s.substate = substate_;
  s.volume = volume_;
  s.mute = mute_;
  if (open_ && buffer_) {
    s.offset_s = offset_now();
    if (auto t = buffer_->oldest_time()) s.oldest_s = rx::log::seconds(*t);
    if (auto t = buffer_->newest_time()) s.newest_s = rx::log::seconds(*t);
  }
  return s;
}

Result MediaPlayer::close() {
  if (!open_) return Result::ok;
  stop_paused_timer();
  control_.cancel_timer(test_timer_);
  test_timer_ = 0;
  control_.cancel_timer(qos_timer_);
  qos_timer_ = 0;
  {
    std::lock_guard<std::mutex> lock(feed_mutex_);
    stop_ = true;
  }
  feed_cv_.notify_all();
  if (feeder_.joinable()) feeder_.join();  // close returns only after the feeding thread has stopped
  pipeline_->destroy();
  demux_.reset();
  pipeline_.reset();
  buffer_.reset();  // the buffer is deleted on a service change and at exit
  open_ = false;
  ++gen_;
  substate_ = Substate::NONE;
  pending_op_.clear();
  log_op("close", Result::ok);
  return Result::ok;
}

// ---------------------------------------------------------------- events (control thread)

void MediaPlayer::on_pipeline_event(const rx::pipeline::Event& e) {
  using T = rx::pipeline::Event::Type;
  switch (e.type) {
    case T::first_frame:
      emit({PlayerEvent::Type::first_frame});
      if (pending_op_ == "open") {
        set_substate(Substate::LIVE);
        finish("open", Result::ok);
      }
      break;
    case T::state_changed:
      if (e.state == "PAUSED" && pending_op_ == "pause") {
        set_substate(Substate::PAUSED);
        send_position();
        start_paused_timer();
        finish("pause", Result::ok);
      } else if (e.state == "PLAYING" && pending_op_ == "resume") {
        stop_paused_timer();
        set_substate(Substate::TIMESHIFT);
        send_position();
        finish("resume", Result::ok);
      } else if (e.state == "PLAYING" && live_target_ && go_live_needs_play_ &&
                 (pending_op_ == "go_live" || pending_op_ == "seek")) {
        go_live_needs_play_ = false;
        live_target_ = false;
        stop_paused_timer();
        set_substate(Substate::LIVE);
        send_position();
        finish(pending_op_ == "seek" ? "seek" : "go_live", Result::ok);
      }
      break;
    case T::flush_done:
      if (ignore_flush_done_ > 0 && e.which == rx::pipeline::Scope::all) {
        ignore_flush_done_--;
        break;
      }
      if (e.which == rx::pipeline::Scope::audio && pending_op_ == "select_audio") {
        finish("select_audio", Result::ok);
      } else if (e.which == rx::pipeline::Scope::all && (pending_op_ == "seek" || pending_op_ == "go_live")) {
        if (live_target_) {
          if (go_live_needs_play_) {
            pipeline_->play();  // completes on state-changed(PLAYING)
          } else {
            live_target_ = false;
            set_substate(Substate::LIVE);
            send_position();
            finish(pending_op_ == "seek" ? "seek" : "go_live", Result::ok);
          }
        } else {
          // PAUSED stays PAUSED (the pipeline prerolls the new picture).
          if (substate_ == Substate::LIVE) set_substate(Substate::TIMESHIFT);
          send_position();
          finish("seek", Result::ok);
        }
      }
      break;
    case T::error: {
      PlayerEvent ev{PlayerEvent::Type::error};
      ev.detail = e.detail;
      if (!pending_op_.empty()) finish(pending_op_.c_str(), Result::pipeline_error);
      emit(ev);
      break;
    }
    case T::underrun:
      // The end of the buffer during an interruption is detected by the feeding
      // side (end-of-buffer); the pipeline event needs no further action.
      break;
  }
}

void MediaPlayer::on_data_signal(rx::pipeline::Branch which, bool need) {
  // GStreamer thread: only signal the feeding thread; never block for long.
  {
    std::lock_guard<std::mutex> lock(signal_mutex_);
    (which == rx::pipeline::Branch::video ? full_video_sig_ : full_audio_sig_) = !need;
  }
  feed_cv_.notify_all();
}

void MediaPlayer::on_test_timer() {
  if (!open_ || !buffer_) return;
  const auto oldest = buffer_->oldest_time();
  const auto newest = buffer_->newest_time();
  if (oldest && newest) {
    rx::log::write("MP", "BUFFER",
                   {{"oldest", rx::log::seconds_str(*oldest)},
                    {"newest", rx::log::seconds_str(*newest)},
                    {"substate", to_string(substate_)}});
    // T-83: the start of the buffer exactly as stored, once enough is recorded.
    if (!opt_.buffer_dump_path.empty() && !dump_done_ &&
        *newest - *oldest >= std::chrono::seconds(opt_.buffer_dump_s)) {
      dump_done_ = true;
      std::ofstream f(opt_.buffer_dump_path, std::ios::binary | std::ios::trunc);
      const Time limit = *oldest + std::chrono::seconds(opt_.buffer_dump_s);
      for (Position p = buffer_->oldest(); p < buffer_->end();) {
        ReadResult r = buffer_->read(p);
        if (r.status != ReadResult::Status::ok || r.arrival > limit) break;
        f.write(reinterpret_cast<const char*>(r.data.data()), static_cast<std::streamsize>(r.data.size()));
        p = r.next;
      }
    }
  }
}

// ---------------------------------------------------------------- feeding thread

void MediaPlayer::descrambling_check(std::vector<std::uint8_t>& clear) {
  for (std::size_t off = 0; off + kTsPacketSize <= clear.size(); off += kTsPacketSize) {
    const std::uint8_t* p = clear.data() + off;
    const std::uint16_t pid = static_cast<std::uint16_t>(((p[1] & 0x1F) << 8) | p[2]);
    if (pid != video_pid_ || (p[1] & 0x40) == 0) continue;
    const unsigned afc = (p[3] >> 4) & 0x03;
    std::size_t po = 4;
    if (afc == 0x3) po += 1 + p[4];
    if (afc == 0x0 || afc == 0x2 || po + 3 > kTsPacketSize) continue;
    // TR-23: the descrambled payload of the first video start packet begins with 00 00 01.
    const bool ok = p[po] == 0x00 && p[po + 1] == 0x00 && p[po + 2] == 0x01;
    check_done_ = true;
    rx::log::write("MP", "CHECK", {{"result", ok ? "ok" : "failed"}, {"cause", ok ? "-" : "check_failed"}});
    const unsigned gen = gen_feed_;
    control_.post([this, gen, ok]() {
      if (gen != gen_ || !open_) return;
      PlayerEvent e{PlayerEvent::Type::descrambling_check};
      e.check_ok = ok;
      emit(e);
    });
    return;
  }
}

bool MediaPlayer::feed_one(std::unique_lock<std::mutex>&) {
  if (!started_) {
    // Feeding starts at the first random access point that arrives (the live edge).
    const auto rap = buffer_->oldest_rap();
    if (!rap) return false;
    position_ = *rap;
    started_ = true;
  }
  ReadResult r = buffer_->read(position_);
  bool discont = r.loss;
  if (r.status == ReadResult::Status::overwritten) {
    // FR-29: the position was overwritten: move to the oldest random access point.
    const auto rap = buffer_->oldest_rap();
    position_ = rap.value_or(buffer_->oldest());
    const unsigned gen = gen_feed_;
    control_.post([this, gen]() {
      if (gen == gen_ && open_) send_position();
    });
    r = buffer_->read(position_);
    discont = true;
  }
  if (r.status != ReadResult::Status::ok) {
    // End of the received content.
    const unsigned gen = gen_feed_;
    if (!at_end_) {
      at_end_ = true;
      control_.post([this, gen]() {
        if (gen == gen_ && open_ && substate_ == Substate::TIMESHIFT && pending_op_.empty()) {
          set_substate(Substate::LIVE);
          send_position();
        }
      });
    }
    if (!at_end_reported_ && now_ms() - last_append_ms_ > static_cast<std::int64_t>(opt_.end_of_buffer_ms)) {
      at_end_reported_ = true;  // stream interruption: no data arrives
      control_.post([this, gen]() {
        if (gen != gen_ || !open_) return;
        if (pending_op_.empty()) set_substate(Substate::LIVE);
        emit({PlayerEvent::Type::end_of_buffer});
      });
    }
    return false;
  }
  at_end_ = false;
  at_end_reported_ = false;

  if (opt_.descramble && !opt_.descramble(r.data.data(), r.data.size())) {
    // No control word (e.g. between clear_cw and close): the data is skipped,
    // never passed on scrambled (DECISIONS.md D-36).
    position_ = r.next;
    return true;
  }
  if (!check_done_) descrambling_check(r.data);
  if (r.reconnect) {
    // Reconnect marker: flush the DEMUX playback input and the pipeline once.
    demux_->playback_flush(rx::demux::FlushScope::all);
    ignore_flush_done_++;
    pipeline_->flush(rx::pipeline::Scope::all);
    clear_full(true, true);
    rx::log::write("MP", "FLUSH", {{"reason", "reconnect"}});
  }
  demux_->playback_push(r.data.data(), r.data.size(), discont);
  position_ = r.next;
  return true;
}

void MediaPlayer::feeding_loop() {
  std::unique_lock<std::mutex> lock(feed_mutex_);
  while (!stop_) {
    bool full;
    {
      // Read only while neither source has signalled enough-data (one TS feeds both).
      std::lock_guard<std::mutex> s(signal_mutex_);
      full = full_video_sig_ || full_audio_sig_;
    }
    if (full || !feed_one(lock)) feed_cv_.wait_for(lock, std::chrono::milliseconds(20));
  }
}

}  // namespace rx::player
