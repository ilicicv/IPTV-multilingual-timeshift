// Media pipeline adapter, ARCH-14 (ARCH-23 Media pipeline API,
// design/api/media-pipeline-api.md). GStreamer is used only as A/V SDK:
//   video: appsrc (H.264 ES) ! h264parse ! avdec_h264 ! videoconvert ! gtksink
//   audio: appsrc (AAC ADTS) ! aacparse ! avdec_aac ! audioconvert ! audioresample ! volume ! autoaudiosink
// Both appsrc queues are limited by time with the same limit (1 s).
//
// Threads: control operations on the control thread; push_video / push_audio
// on the feeding thread; need-data / enough-data on GStreamer threads (they
// only call the DataSignal callback); every other notification goes through
// the EventSink callback, which posts into the control thread's queue.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "pipeline/es_sink.h"

typedef struct _GstElement GstElement;

namespace rx::pipeline {

enum class Result { ok, invalid_argument, pipeline_error };
enum class Branch { video, audio };
enum class Scope { all, audio };

struct Event {
  enum class Type { state_changed, first_frame, flush_done, underrun, error } type;
  std::string state;   // state_changed: "PLAYING" or "PAUSED"
  Scope which = Scope::all;  // flush_done
  std::string detail;  // error
};

using EventSink = std::function<void(const Event&)>;
// need-data (need = true) or enough-data (need = false) of one source.
using DataSignal = std::function<void(Branch which, bool need)>;

struct Options {
  // Video target (ARCH-23 `create(video_target)`): receives the GtkWidget of
  // the video sink, to be put in the lower layer of the Shell window. The
  // callee must add it on the GTK main thread. Not set: fake sinks are used
  // (tests without a display).
  std::function<void(void* gtk_widget)> video_target;
  bool fake_audio = false;  // fakesink instead of autoaudiosink (tests)
};

class MediaPipeline final : public EsSink {
 public:
  MediaPipeline(EventSink events, DataSignal data_signal);
  ~MediaPipeline() override;
  MediaPipeline(const MediaPipeline&) = delete;
  MediaPipeline& operator=(const MediaPipeline&) = delete;

  Result create(const Options& options);
  Result play();
  Result pause();
  Result flush(Scope which);
  Result set_volume(double value);
  Result set_mute(bool on);
  Result destroy();
  // Writes MPA QOS with the frames dropped since the last call (the Media
  // Player calls it once per minute, ARCH-28).
  void report_qos();

  PushResult push_video(const std::uint8_t* data, std::size_t len, std::int64_t pts_ns,
                        std::int64_t dts_ns, bool discont) override;
  PushResult push_audio(const std::uint8_t* data, std::size_t len, std::int64_t pts_ns,
                        bool discont) override;

  // Internal: called from GStreamer callbacks.
  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
};

const char* to_string(Result r);

}  // namespace rx::pipeline
