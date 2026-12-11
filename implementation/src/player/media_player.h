// Media Player (custom), ARCH-10 (ARCH-25 Media Player API,
// design/api/player-api.md). Requirements: FR-26 to FR-38, FR-50, FR-60,
// FR-83, FR-84, TR-23, TR-29 to TR-34.
//
// Owns the timeshift buffer (ARCH-11), the playback position and the PLAYING
// substates LIVE, PAUSED, TIMESHIFT. Its feeding thread reads packet groups at
// the position while the media pipeline wants data, descrambles them and
// pushes them into the playback input of the software DEMUX.
//
// Threads: operations on the control thread (ControlContext), `append` on
// the receive thread, feeding on the own feeding thread. Events are delivered
// as messages on the control thread.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "common/control_loop.h"
#include "demux/playback_demux.h"
#include "pipeline/media_pipeline.h"
#include "player/timeshift_buffer.h"

namespace rx::player {

enum class Result { ok, invalid_argument, invalid_state, pipeline_error };
enum class Substate { NONE, LIVE, PAUSED, TIMESHIFT };

const char* to_string(Result r);
const char* to_string(Substate s);

struct PlayerEvent {
  enum class Type { done, descrambling_check, first_frame, state_changed, position, end_of_buffer, error };
  PlayerEvent(Type t) : type(t) {}  // NOLINT: implicit on purpose ({Type::x})
  Type type;
  std::string op;          // done
  Result result = Result::ok;  // done
  bool check_ok = false;   // descrambling_check
  Substate substate = Substate::NONE;  // state_changed
  double offset_s = 0;     // position
  std::string detail;      // error
};

struct PlayerState {
  Substate substate = Substate::NONE;
  double offset_s = 0;
  std::optional<double> oldest_s;  // monotonic seconds of the oldest and newest buffer time
  std::optional<double> newest_s;
  int volume = 20;
  bool mute = false;
};

struct PlayerOptions {
  BufferLimits limits;
  rx::pipeline::Options pipeline;
  // `descramble` of the CA SDK (in place); false = the data cannot be used.
  std::function<bool(std::uint8_t* packets, std::size_t len)> descramble;
  // Test build (player-api.md section 8).
  bool test_build = false;
  std::string buffer_dump_path;
  int buffer_dump_s = 10;
  // End of buffer while no data arrives (stream interruption): time without
  // new data at the end of the buffer before `end-of-buffer` is sent.
  // Not given in the documents: 1 s (DECISIONS.md D-16).
  unsigned end_of_buffer_ms = 1000;
};

class MediaPlayer {
 public:
  using EventFn = std::function<void(const PlayerEvent&)>;

  MediaPlayer(ControlContext& control, PlayerOptions options, EventFn on_event);
  ~MediaPlayer();
  MediaPlayer(const MediaPlayer&) = delete;
  MediaPlayer& operator=(const MediaPlayer&) = delete;

  Result open(std::uint16_t service_id, std::uint16_t video_pid, std::vector<std::uint16_t> audio_pids,
              std::uint16_t audio_pid);
  // Receive thread (record channel of the DEMUX).
  void append(const std::uint8_t* data, std::size_t len, Time arrival, bool discont);
  Result mark_reconnect();
  Result pause();
  Result resume();
  Result seek(double offset_s);
  Result go_live();
  Result select_audio(std::uint16_t audio_pid);
  Result set_volume(int level);
  Result set_mute(bool on);
  PlayerState get_state();
  Result close();

  bool is_open() const { return open_; }

 private:
  void feeding_loop();
  bool feed_one(std::unique_lock<std::mutex>& feed_lock);
  void descrambling_check(std::vector<std::uint8_t>& clear);
  void on_pipeline_event(const rx::pipeline::Event& e);  // control thread
  void on_data_signal(rx::pipeline::Branch which, bool need);
  void set_substate(Substate s);
  void finish(const char* op, Result r);
  void emit(PlayerEvent e);
  double offset_now();
  void send_position();
  // Moves the read position under the feed lock and flushes DEMUX + pipeline (all).
  void jump_to(Position pos, const char* reason);
  void clear_full(bool video, bool audio);
  void start_paused_timer();
  void stop_paused_timer();
  void on_test_timer();
  void log_op(const char* op, Result r);

  ControlContext& control_;
  PlayerOptions opt_;
  EventFn on_event_;

  // Session values, kept across open/close.
  int volume_ = 20;
  bool mute_ = false;

  bool open_ = false;
  Substate substate_ = Substate::NONE;
  std::uint16_t video_pid_ = 0;
  std::vector<std::uint16_t> audio_pids_;
  std::string pending_op_;  // asynchronous operation in progress ("" = none)
  bool live_target_ = false;  // pending seek / go_live ends at the live edge
  unsigned gen_ = 0;          // incremented by open and close; stale events are ignored
  bool go_live_needs_play_ = false;
  unsigned paused_timer_ = 0;
  unsigned test_timer_ = 0;
  unsigned qos_timer_ = 0;
  bool dump_done_ = false;

  std::unique_ptr<RamTimeshiftBuffer> buffer_;
  std::unique_ptr<rx::pipeline::MediaPipeline> pipeline_;
  std::unique_ptr<rx::demux::PlaybackDemux> demux_;

  // Feeding thread state, guarded by feed_mutex_.
  std::mutex feed_mutex_;
  std::condition_variable feed_cv_;
  std::thread feeder_;
  bool stop_ = false;
  bool started_ = false;            // position set at the first random access point
  Position position_ = 0;
  bool at_end_ = false;
  unsigned gen_feed_ = 0;           // generation of the open() that started the feeder
  // need-data / enough-data state of the two appsrc queues (GStreamer threads).
  std::mutex signal_mutex_;
  bool full_video_sig_ = false, full_audio_sig_ = false;
  bool check_done_ = false;
  bool at_end_reported_ = false;
  bool reconnect_flush_pending_ = false;
  std::atomic<int> ignore_flush_done_{0};
  std::atomic<bool> first_append_{true};
  std::atomic<std::int64_t> last_append_ms_{0};
};

}  // namespace rx::player
