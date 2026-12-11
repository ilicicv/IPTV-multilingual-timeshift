// Control thread: one GLib main loop with one message queue (ARCH-16 rule 1,
// HANDOFF.md section 7 item 1). Other threads never change state directly;
// they `post` a message that runs on the control thread in order.
#pragma once

#include <functional>

typedef struct _GMainContext GMainContext;
typedef struct _GMainLoop GMainLoop;

namespace rx {

class ControlContext {
 public:
  virtual ~ControlContext() = default;
  // Thread-safe. Runs `fn` on the control thread, in posting order.
  virtual void post(std::function<void()> fn) = 0;
  // Control thread. Calls `fn` after `ms`; again every `ms` while it returns true.
  virtual unsigned add_timer(unsigned ms, std::function<bool()> fn) = 0;
  // Control thread. 0 is ignored.
  virtual void cancel_timer(unsigned id) = 0;
  // GLib context of the control thread (for GIO asynchronous operations).
  virtual GMainContext* context() const = 0;
};

class ControlLoop final : public ControlContext {
 public:
  ControlLoop();
  ~ControlLoop() override;
  ControlLoop(const ControlLoop&) = delete;
  ControlLoop& operator=(const ControlLoop&) = delete;

  void post(std::function<void()> fn) override;
  unsigned add_timer(unsigned ms, std::function<bool()> fn) override;
  void cancel_timer(unsigned id) override;

  void run();   // on the thread that becomes the control thread
  void quit();  // thread-safe
  // Runs pending messages and timers for at most `ms` (tests without run()).
  void iterate_for(unsigned ms);
  GMainContext* context() const override { return ctx_; }

 private:
  GMainContext* ctx_;
  GMainLoop* loop_;
};

}  // namespace rx
