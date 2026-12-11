#include "common/control_loop.h"

#include <glib.h>

#include <chrono>

namespace rx {
namespace {

using Fn = std::function<void()>;
using TimerFn = std::function<bool()>;

gboolean run_once(gpointer data) {
  (*static_cast<Fn*>(data))();
  return G_SOURCE_REMOVE;
}
void delete_fn(gpointer data) { delete static_cast<Fn*>(data); }

gboolean run_timer(gpointer data) { return (*static_cast<TimerFn*>(data))() ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE; }
void delete_timer(gpointer data) { delete static_cast<TimerFn*>(data); }

}  // namespace

ControlLoop::ControlLoop() : ctx_(g_main_context_new()), loop_(g_main_loop_new(ctx_, FALSE)) {}

ControlLoop::~ControlLoop() {
  g_main_loop_unref(loop_);
  g_main_context_unref(ctx_);
}

void ControlLoop::post(std::function<void()> fn) {
  GSource* s = g_idle_source_new();
  g_source_set_priority(s, G_PRIORITY_DEFAULT);
  g_source_set_callback(s, run_once, new Fn(std::move(fn)), delete_fn);
  g_source_attach(s, ctx_);
  g_source_unref(s);
}

unsigned ControlLoop::add_timer(unsigned ms, std::function<bool()> fn) {
  GSource* s = g_timeout_source_new(ms);
  g_source_set_callback(s, run_timer, new TimerFn(std::move(fn)), delete_timer);
  const unsigned id = g_source_attach(s, ctx_);
  g_source_unref(s);
  return id;
}

void ControlLoop::cancel_timer(unsigned id) {
  if (id == 0) return;
  GSource* s = g_main_context_find_source_by_id(ctx_, id);
  if (s) g_source_destroy(s);
}

void ControlLoop::run() {
  g_main_context_push_thread_default(ctx_);
  g_main_loop_run(loop_);
  g_main_context_pop_thread_default(ctx_);
}

void ControlLoop::quit() { g_main_loop_quit(loop_); }

void ControlLoop::iterate_for(unsigned ms) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  g_main_context_push_thread_default(ctx_);
  while (std::chrono::steady_clock::now() < until) {
    if (!g_main_context_iteration(ctx_, FALSE)) g_usleep(2000);
  }
  g_main_context_pop_thread_default(ctx_);
}

}  // namespace rx
