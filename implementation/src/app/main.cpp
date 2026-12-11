// Receiver main program: configuration, log output, control thread and the
// Native Shell (ARCH-02) or the headless mode (no window; fake sinks; the Web
// UI is still served, used by the integration tests).
//
//   rx_receiver --config FILE [--log FILE] [--ui DIR] [--headless] [--windowed]
//
// The window is full screen (decisions.md D-21.3, "video full screen");
// --windowed is for development. SIGINT and SIGTERM (end of session) are
// handled like the close request of the window (SC-17, trigger window_close).
#include <glib-unix.h>
#include <glib.h>
#include <gst/gst.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "app/receiver_app.h"
#include "common/log.h"
#include "config/config.h"
#ifdef RX_HAVE_SHELL
#include "shell/native_shell.h"
#endif

#ifndef RX_TEST_BUILD
#define RX_TEST_BUILD 0
#endif
#ifndef RX_UI_DIR
#define RX_UI_DIR "webui"
#endif

namespace {

struct Args {
  std::string config = "receiver.json";
  std::string log;
  std::string ui = RX_UI_DIR;
  bool headless = false;
  bool windowed = false;
};

bool parse_args(int argc, char** argv, Args& a) {
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
    auto next = [&](std::string& v) {
      if (i + 1 >= argc) return false;
      v = argv[++i];
      return true;
    };
    if (s == "--config") {
      if (!next(a.config)) return false;
    } else if (s == "--log") {
      if (!next(a.log)) return false;
    } else if (s == "--ui") {
      if (!next(a.ui)) return false;
    } else if (s == "--headless") {
      a.headless = true;
    } else if (s == "--windowed") {
      a.windowed = true;
    } else {
      return false;
    }
  }
  return true;
}

std::mutex g_log_mutex;
std::ofstream g_log_file;

}  // namespace

int main(int argc, char** argv) {
  Args args;
  if (!parse_args(argc, argv, args)) {
    std::fprintf(stderr, "usage: %s --config FILE [--log FILE] [--ui DIR] [--headless] [--windowed]\n", argv[0]);
    return 2;
  }
  // Log: one file (next to the configuration unless given) and stderr (ARCH-28 section 2).
  if (args.log.empty()) {
    const auto slash = args.config.find_last_of('/');
    args.log = (slash == std::string::npos ? std::string() : args.config.substr(0, slash + 1)) + "receiver.log";
  }
  g_log_file.open(args.log, std::ios::out | std::ios::trunc);
  rx::log::set_sink([](const std::string& line) {
    std::lock_guard<std::mutex> l(g_log_mutex);
    std::fputs(line.c_str(), stderr);
    std::fputc('\n', stderr);
    if (g_log_file) {
      g_log_file << line << '\n';
      g_log_file.flush();
    }
  });

  const auto cfg = rx::config::load_config(args.config, RX_TEST_BUILD != 0);
  if (!cfg.ok) {
    rx::log::write("CFG", "CONFIG_ERROR", {{"cause", cfg.cause}});
    return 1;
  }

#ifdef RX_HAVE_SHELL
  if (!args.headless) gtk_init(&argc, &argv);
#endif
  gst_init(&argc, &argv);

  rx::ControlLoop control;
  rx::app::AppOptions opt;
  opt.config = cfg.config;
  opt.ui_dir = args.ui;
  opt.test_build = RX_TEST_BUILD != 0;
#ifdef RX_HAVE_SHELL
  std::unique_ptr<rx::shell::NativeShell> shell;
  if (!args.headless) {
    shell = std::make_unique<rx::shell::NativeShell>(!args.windowed);
    rx::shell::NativeShell* sh = shell.get();
    opt.video_target = [sh](void* widget) { sh->set_video_widget(widget); };
  }
#endif
  if (args.headless) opt.fake_audio = true;

  // Control thread: GLib main loop with the modules of the middleware.
  std::promise<std::string> started;  // "" = ok, else cause
  std::string url;
  std::unique_ptr<rx::app::ReceiverApp> app;
  std::thread control_thread([&]() {
    g_main_context_push_thread_default(control.context());
    app = std::make_unique<rx::app::ReceiverApp>(control, opt);
    std::string cause;
    if (!app->start(cause)) {
      started.set_value(cause.empty() ? "start_failed" : cause);
    } else {
      url = app->ui_url();
      started.set_value("");
      control.run();
    }
    app.reset();
    g_main_context_pop_thread_default(control.context());
  });
  const std::string cause = started.get_future().get();
  if (!cause.empty()) {
    rx::log::write("CFG", "CONFIG_ERROR", {{"cause", cause}});
    control_thread.join();
    return 1;
  }

  // Shutdown (SC-17): on the control thread; then the loop ends.
  auto request_exit = [&control, &app](const char* trigger, std::function<void()> after) {
    rx::log::write("SHELL", "EXIT", {{"trigger", trigger}});
    control.post([&control, &app, after]() {
      app->shutdown([&control, after]() {
        control.quit();
        if (after) after();
      });
    });
  };

  int rc = 0;
  // The UI address with the token on stdout (for a browser or the tests).
  std::printf("UI %s\n", url.c_str());
  std::fflush(stdout);
  if (args.headless) {
    GMainLoop* main_loop = g_main_loop_new(nullptr, FALSE);
    auto on_signal = +[](gpointer p) -> gboolean {
      auto* data = static_cast<std::pair<GMainLoop*, std::function<void()>*>*>(p);
      (*data->second)();
      return G_SOURCE_REMOVE;
    };
    std::function<void()> stop = [&]() {
      request_exit("window_close", [main_loop]() { g_main_loop_quit(main_loop); });
    };
    std::pair<GMainLoop*, std::function<void()>*> data{main_loop, &stop};
    g_unix_signal_add(SIGINT, on_signal, &data);
    g_unix_signal_add(SIGTERM, on_signal, &data);
    g_main_loop_run(main_loop);
    g_main_loop_unref(main_loop);
  } else {
#ifdef RX_HAVE_SHELL
    auto quit_gtk = []() { g_idle_add(+[](gpointer) -> gboolean { gtk_main_quit(); return G_SOURCE_REMOVE; }, nullptr); };
    bool exiting = false;
    std::function<void(const char*)> on_exit = [&](const char* trigger) {
      if (exiting) return;
      exiting = true;
      request_exit(trigger, quit_gtk);
    };
    // SIGINT / SIGTERM end the application like the close request of the window.
    auto on_signal = +[](gpointer p) -> gboolean {
      (*static_cast<std::function<void(const char*)>*>(p))("window_close");
      return G_SOURCE_REMOVE;
    };
    g_unix_signal_add(SIGINT, on_signal, &on_exit);
    g_unix_signal_add(SIGTERM, on_signal, &on_exit);
    shell->run(url, on_exit);
#else
    std::fprintf(stderr, "built without the Native Shell (GTK 3 / WebKit2GTK 4.1); use --headless\n");
    request_exit("window_close", nullptr);
    rc = 1;
#endif
  }
  control_thread.join();
  rx::log::set_sink(nullptr);
  return rc;
}
