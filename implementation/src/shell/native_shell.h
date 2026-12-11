// Native Shell, ARCH-02. Requirements: FR-85, FR-94, FR-100 (exit), TR-27.
//
// One GTK 3 window with two layers: the GStreamer video widget (gtksink)
// below and a transparent WebKitGTK (4.1) view with the Web UI above. Loads
// the UI from the local HTTP server with the session token in the fragment.
// Ctrl+Q (GTK accelerator, before the page) and the close request of the
// window start the shutdown; a terminated web process reloads the UI
// (SHELL UI_RELOAD). UI log records (console.info) are forwarded to the
// receiver log through a script message handler. GTK main thread only.
#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <string>

namespace rx::shell {

class NativeShell {
 public:
  explicit NativeShell(bool fullscreen = true);
  ~NativeShell();

  // Any thread: the video widget of the pipeline (added on the GTK thread).
  void set_video_widget(void* widget);

  // Runs the GTK main loop until gtk_main_quit. `on_exit(trigger)` with
  // trigger "ctrl_q" or "window_close" (called once).
  void run(const std::string& url, std::function<void(const char* trigger)> on_exit);

 private:
  static gboolean on_key(GtkWidget*, GdkEventKey* ev, gpointer self);
  static gboolean on_delete(GtkWidget*, GdkEvent*, gpointer self);
  void exit_requested(const char* trigger);

  GtkWidget* window_ = nullptr;
  GtkWidget* overlay_ = nullptr;
  GtkWidget* video_slot_ = nullptr;  // black box replaced by the video widget
  GtkWidget* web_ = nullptr;
  std::function<void(const char*)> on_exit_;
  bool exiting_ = false;
  bool fullscreen_ = true;
};

}  // namespace rx::shell
