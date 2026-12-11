#include "pipeline/media_pipeline.h"

#include <gst/app/gstappsrc.h>
#include <gst/gst.h>

#include <atomic>
#include <cstdio>
#include <map>
#include <mutex>

#include "common/log.h"

namespace rx::pipeline {

namespace {
// Same time limit for both appsrc queues (ARCH-23 gives 1 s as an example);
// 500 ms keeps the read position close to the shown picture for the offset.
constexpr guint64 kQueueTimeNs = GST_SECOND / 2;
constexpr GstClockTime kPlayoutDelayNs = 300 * GST_MSECOND;

std::string fmt_volume(double v) {
  char b[16];
  std::snprintf(b, sizeof b, "%.2f", v);
  return b;
}
}  // namespace

struct MediaPipeline::Impl {
  EventSink events;
  DataSignal data_signal;
  std::mutex mutex;  // guards the element pointers against destroy during a push
  GstElement* pipeline = nullptr;
  GstElement* vsrc = nullptr;
  GstElement* asrc = nullptr;
  GstElement* volume = nullptr;
  GstElement* vsink = nullptr;
  std::atomic<bool> first_frame_sent{false};
  std::atomic<bool> underrun_sent{false};
  // QoS: dropped buffers per element (cumulative, from QOS messages).
  std::mutex qos_mutex;
  std::map<const void*, guint64> dropped_by_element;
  guint64 dropped_reported = 0;
  // Requested state (play/pause) and whether it has been reported.
  std::atomic<int> requested{GST_STATE_VOID_PENDING};
  std::atomic<bool> reported{true};
  double volume_value = 1.0;
  bool mute = false;

  void post(const Event& e) {
    if (events) events(e);
  }
  void log_pipeline(const char* state) {
    rx::log::write("MPA", "PIPELINE",
                   {{"state", state}, {"volume", fmt_volume(volume_value)}, {"mute", mute ? "true" : "false"}});
  }

  static void on_need(GstAppSrc* src, guint, gpointer self) {
    auto* i = static_cast<Impl*>(self);
    // The video queue ran empty while playing: `underrun` (media-pipeline-api.md),
    // once until data is pushed again.
    if (GST_ELEMENT(src) == i->vsrc && i->requested.load() == GST_STATE_PLAYING && i->reported.load() &&
        gst_app_src_get_current_level_bytes(src) == 0 && !i->underrun_sent.exchange(true))
      i->post({Event::Type::underrun, {}, Scope::all, {}});
    if (i->data_signal) i->data_signal(GST_ELEMENT(src) == i->vsrc ? Branch::video : Branch::audio, true);
  }
  static void on_enough(GstAppSrc* src, gpointer self) {
    auto* i = static_cast<Impl*>(self);
    if (i->data_signal) i->data_signal(GST_ELEMENT(src) == i->vsrc ? Branch::video : Branch::audio, false);
  }

  static GstPadProbeReturn on_video_buffer(GstPad*, GstPadProbeInfo*, gpointer self) {
    auto* i = static_cast<Impl*>(self);
    if (!i->first_frame_sent.exchange(true)) {
      rx::log::write("MPA", "FIRST_FRAME");
      i->post({Event::Type::first_frame, {}, Scope::all, {}});
    }
    return GST_PAD_PROBE_REMOVE;
  }

  // Bus messages, handled on the posting thread and turned into events.
  static GstBusSyncReply on_bus(GstBus*, GstMessage* msg, gpointer self) {
    auto* i = static_cast<Impl*>(self);
    switch (GST_MESSAGE_TYPE(msg)) {
      case GST_MESSAGE_STATE_CHANGED:
        if (GST_MESSAGE_SRC(msg) == GST_OBJECT(i->pipeline)) {
          GstState old_s, new_s, pending;
          gst_message_parse_state_changed(msg, &old_s, &new_s, &pending);
          i->report_if_reached(new_s);
        }
        break;
      case GST_MESSAGE_ERROR: {
        GError* err = nullptr;
        gchar* dbg = nullptr;
        gst_message_parse_error(msg, &err, &dbg);
        std::string detail = err ? err->message : "unknown";
        for (auto& c : detail)
          if (c == ' ') c = '_';  // ARCH-28: no spaces inside a value
        rx::log::write("MPA", "PIPELINE_ERROR", {{"detail", "\"" + detail + "\""}});
        i->post({Event::Type::error, {}, Scope::all, detail});
        if (err) g_error_free(err);
        g_free(dbg);
        break;
      }
      case GST_MESSAGE_QOS: {
        GstFormat fmt = GST_FORMAT_UNDEFINED;
        guint64 processed = 0, dropped = 0;
        gst_message_parse_qos_stats(msg, &fmt, &processed, &dropped);
        if (fmt == GST_FORMAT_BUFFERS || fmt == GST_FORMAT_DEFAULT) {
          std::lock_guard<std::mutex> l(i->qos_mutex);
          auto& d = i->dropped_by_element[GST_MESSAGE_SRC(msg)];
          if (dropped > d) d = dropped;
        }
        break;
      }
      default:
        break;
    }
    return GST_BUS_DROP;
  }

  // Sends state-changed once per play/pause request, when the requested state
  // is reached (a flush can make the pipeline lose and regain its state).
  void report_if_reached(GstState s) {
    if (s != requested.load() || (s != GST_STATE_PLAYING && s != GST_STATE_PAUSED)) return;
    if (reported.exchange(true)) return;
    const char* name = s == GST_STATE_PLAYING ? "PLAYING" : "PAUSED";
    log_pipeline(name);
    post({Event::Type::state_changed, name, Scope::all, {}});
  }

  Result request(GstState s) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!pipeline) return Result::pipeline_error;
    requested = s;
    reported = false;
    const GstStateChangeReturn r = gst_element_set_state(pipeline, s);
    if (r == GST_STATE_CHANGE_FAILURE) return Result::pipeline_error;
    // Already in the state: no STATE_CHANGED message follows.
    GstState cur = GST_STATE_VOID_PENDING, pend = GST_STATE_VOID_PENDING;
    gst_element_get_state(pipeline, &cur, &pend, 0);
    if (cur == s && pend == GST_STATE_VOID_PENDING) report_if_reached(s);
    return Result::ok;
  }

  GstElement* make(const char* factory) {
    GstElement* e = gst_element_factory_make(factory, nullptr);
    if (e == nullptr) rx::log::write("MPA", "PIPELINE_ERROR", {{"detail", std::string("missing_element_") + factory}});
    return e;
  }

  void setup_src(GstElement* src, const char* caps_str) {
    GstCaps* caps = gst_caps_from_string(caps_str);
    g_object_set(src, "caps", caps, "format", GST_FORMAT_TIME, "stream-type", GST_APP_STREAM_TYPE_STREAM,
                 "is-live", FALSE, "max-bytes", static_cast<guint64>(0), "max-time", kQueueTimeNs,
                 "block", FALSE, "emit-signals", FALSE, nullptr);
    gst_caps_unref(caps);
    GstAppSrcCallbacks cb{};
    cb.need_data = &Impl::on_need;
    cb.enough_data = &Impl::on_enough;
    gst_app_src_set_callbacks(GST_APP_SRC(src), &cb, this, nullptr);
  }

  void release() {
    std::lock_guard<std::mutex> lock(mutex);
    if (pipeline != nullptr) {
      gst_element_set_state(pipeline, GST_STATE_NULL);
      GstBus* bus = gst_element_get_bus(pipeline);
      gst_bus_set_sync_handler(bus, nullptr, nullptr, nullptr);
      gst_object_unref(bus);
      gst_object_unref(pipeline);
    }
    pipeline = vsrc = asrc = volume = vsink = nullptr;
  }
};

const char* to_string(Result r) {
  switch (r) {
    case Result::ok: return "ok";
    case Result::invalid_argument: return "invalid_argument";
    case Result::pipeline_error: return "pipeline_error";
  }
  return "?";
}

MediaPipeline::MediaPipeline(EventSink events, DataSignal data_signal) : impl_(new Impl) {
  impl_->events = std::move(events);
  impl_->data_signal = std::move(data_signal);
  if (!gst_is_initialized()) gst_init(nullptr, nullptr);
}

MediaPipeline::~MediaPipeline() { impl_->release(); }

Result MediaPipeline::create(const Options& options) {
  Impl& i = *impl_;
  i.release();
  i.first_frame_sent = false;

  GstElement* p = gst_pipeline_new("rx-pipeline");
  GstElement* vsrc = i.make("appsrc");
  GstElement* vparse = i.make("h264parse");
  GstElement* vdec = i.make("avdec_h264");
  GstElement* vconv = i.make("videoconvert");
  // Window: gtkglsink inside glsinkbin draws and scales the picture on the GPU;
  // gtksink (cairo, GTK main thread) dropped about 15 % of the pictures under
  // the WebKit layer (DECISIONS.md D-40). gtksink stays the fallback without GL.
  GstElement* vsink = nullptr;
  GstElement* widget_owner = nullptr;  // the element with the "widget" property
  if (options.video_target) {
    GstElement* gl = gst_element_factory_make("gtkglsink", nullptr);
    if (gl != nullptr) {
      vsink = gst_element_factory_make("glsinkbin", nullptr);
      if (vsink != nullptr) {
        g_object_set(vsink, "sink", gl, nullptr);  // glsinkbin takes the floating reference
        widget_owner = gl;
      } else {
        gst_object_unref(gl);
      }
    }
    if (vsink == nullptr) {
      vsink = i.make("gtksink");
      widget_owner = vsink;
    }
    if (widget_owner != nullptr)
      rx::log::write("MPA", "VIDEO_SINK", {{"element", widget_owner == vsink ? "gtksink" : "gtkglsink"}});
  } else {
    vsink = i.make("fakesink");
  }
  GstElement* asrc = i.make("appsrc");
  GstElement* aparse = i.make("aacparse");
  GstElement* adec = i.make("avdec_aac");
  GstElement* aconv = i.make("audioconvert");
  GstElement* ares = i.make("audioresample");
  GstElement* vol = i.make("volume");
  GstElement* asink = i.make(options.fake_audio ? "fakesink" : "autoaudiosink");
  GstElement* all[] = {vsrc, vparse, vdec, vconv, vsink, asrc, aparse, adec, aconv, ares, vol, asink};
  bool ok = p != nullptr;
  for (GstElement* e : all) ok = ok && e != nullptr;
  if (!ok) {
    for (GstElement* e : all)
      if (e) gst_object_unref(e);
    if (p) gst_object_unref(p);
    return Result::pipeline_error;
  }
  if (!options.video_target) g_object_set(vsink, "sync", TRUE, nullptr);
  // Video fills the whole window, whatever the aspect ratio of the stream (DECISIONS.md D-37).
  else g_object_set(widget_owner, "force-aspect-ratio", FALSE, nullptr);
  // Slice threading: frame threading holds back one picture per worker thread
  // before the first output, about 0.5 s on a 12-core machine (DECISIONS.md D-39).
  gst_util_set_object_arg(G_OBJECT(vdec), "thread-type", "slice");
  if (options.fake_audio) g_object_set(asink, "sync", TRUE, nullptr);

  gst_bin_add_many(GST_BIN(p), vsrc, vparse, vdec, vconv, vsink, asrc, aparse, adec, aconv, ares, vol, asink,
                   nullptr);
  ok = gst_element_link_many(vsrc, vparse, vdec, vconv, vsink, nullptr) &&
       gst_element_link_many(asrc, aparse, adec, aconv, ares, vol, asink, nullptr);
  if (!ok) {
    gst_object_unref(p);
    return Result::pipeline_error;
  }

  {
    std::lock_guard<std::mutex> lock(i.mutex);
    i.pipeline = p;
    i.vsrc = vsrc;
    i.asrc = asrc;
    i.volume = vol;
    i.vsink = vsink;
  }
  i.setup_src(vsrc, "video/x-h264,stream-format=byte-stream");
  i.setup_src(asrc, "audio/mpeg,mpegversion=4,stream-format=adts");

  // Playout delay: the stream arrives at a constant bit rate, so a large picture
  // reaches the sink up to about 150 ms after its time at the live edge and was
  // dropped as late. Both sinks render this much later (A/V sync unchanged)
  // (DECISIONS.md D-40).
  gst_pipeline_set_latency(GST_PIPELINE(p), kPlayoutDelayNs);

  GstBus* bus = gst_element_get_bus(p);
  gst_bus_set_sync_handler(bus, &Impl::on_bus, &i, nullptr);
  gst_object_unref(bus);

  GstPad* pad = gst_element_get_static_pad(vsink, "sink");
  gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, &Impl::on_video_buffer, &i, nullptr);
  gst_object_unref(pad);

  if (options.video_target) {
    gpointer widget = nullptr;
    g_object_get(widget_owner, "widget", &widget, nullptr);  // created by the sink on the GTK main thread
    if (widget == nullptr) {
      i.release();
      return Result::pipeline_error;
    }
    options.video_target(widget);
    g_object_unref(widget);
  }

  if (gst_element_set_state(p, GST_STATE_READY) == GST_STATE_CHANGE_FAILURE) {
    i.release();
    return Result::pipeline_error;
  }
  i.log_pipeline("READY");
  return Result::ok;
}

Result MediaPipeline::play() { return impl_->request(GST_STATE_PLAYING); }

Result MediaPipeline::pause() { return impl_->request(GST_STATE_PAUSED); }

Result MediaPipeline::flush(Scope which) {
  Impl& i = *impl_;
  {
    std::lock_guard<std::mutex> lock(i.mutex);
    if (!i.pipeline) return Result::pipeline_error;
    // Flush from the source(s): appsrc drops its queue on flush-stop, the
    // events travel downstream through the branch. `all` resets the running
    // time (new common timestamp base); `audio` keeps it.
    const bool reset_time = which == Scope::all;
    GstElement* srcs[2] = {i.asrc, which == Scope::all ? i.vsrc : nullptr};
    for (GstElement* src : srcs) {
      if (!src) continue;
      gst_element_send_event(src, gst_event_new_flush_start());
      gst_element_send_event(src, gst_event_new_flush_stop(reset_time));
    }
  }
  i.post({Event::Type::flush_done, {}, which, {}});
  return Result::ok;
}

Result MediaPipeline::set_volume(double value) {
  if (value < 0.0 || value > 1.0) return Result::invalid_argument;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->volume_value = value;
  if (impl_->volume) g_object_set(impl_->volume, "volume", value, nullptr);
  impl_->log_pipeline("-");
  return Result::ok;
}

Result MediaPipeline::set_mute(bool on) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->mute = on;
  if (impl_->volume) g_object_set(impl_->volume, "mute", on ? TRUE : FALSE, nullptr);
  impl_->log_pipeline("-");
  return Result::ok;
}

Result MediaPipeline::destroy() {
  impl_->release();
  return Result::ok;
}

static PushResult push(GstElement* src, const std::uint8_t* data, std::size_t len, std::int64_t pts,
                       std::int64_t dts, bool discont) {
  GstBuffer* buf = gst_buffer_new_memdup(data, len);
  GST_BUFFER_PTS(buf) = pts >= 0 ? static_cast<GstClockTime>(pts) : GST_CLOCK_TIME_NONE;
  GST_BUFFER_DTS(buf) = dts >= 0 ? static_cast<GstClockTime>(dts) : GST_CLOCK_TIME_NONE;
  if (discont) GST_BUFFER_FLAG_SET(buf, GST_BUFFER_FLAG_DISCONT);
  // Takes ownership; never blocks ("block" is FALSE).
  return gst_app_src_push_buffer(GST_APP_SRC(src), buf) == GST_FLOW_OK ? PushResult::ok : PushResult::flushing;
}

void MediaPipeline::report_qos() {
  guint64 total = 0;
  {
    std::lock_guard<std::mutex> l(impl_->qos_mutex);
    for (const auto& e : impl_->dropped_by_element) total += e.second;
    if (total < impl_->dropped_reported) impl_->dropped_reported = 0;  // new pipeline
  }
  const guint64 delta = total - impl_->dropped_reported;
  impl_->dropped_reported = total;
  rx::log::write("MPA", "QOS", {{"dropped", std::to_string(delta)}});
}

PushResult MediaPipeline::push_video(const std::uint8_t* data, std::size_t len, std::int64_t pts_ns,
                                     std::int64_t dts_ns, bool discont) {
  impl_->underrun_sent = false;
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->vsrc) return PushResult::flushing;
  return push(impl_->vsrc, data, len, pts_ns, dts_ns, discont);
}

PushResult MediaPipeline::push_audio(const std::uint8_t* data, std::size_t len, std::int64_t pts_ns,
                                     bool discont) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->asrc) return PushResult::flushing;
  return push(impl_->asrc, data, len, pts_ns, rx::pipeline::kNoTime, discont);
}

}  // namespace rx::pipeline
