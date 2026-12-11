#include "shell/native_shell.h"

#include <webkit2/webkit2.h>

#include "common/log.h"

namespace rx::shell {

namespace {

// Forwards console.info of the page to the receiver log (UI records, ARCH-28).
const char* kLogBridge = R"JS(
(function () {
  const info = console.info.bind(console);
  console.info = function (...a) {
    try { window.webkit.messageHandlers.rxlog.postMessage(a.join(' ')); } catch (e) {}
    info(...a);
  };
})();
)JS";

void on_ui_log(WebKitUserContentManager*, WebKitJavascriptResult* r, gpointer) {
  JSCValue* v = webkit_javascript_result_get_js_value(r);
  gchar* s = jsc_value_to_string(v);
  std::string line = s ? s : "";
  g_free(s);
  // The UI writes "<RECORD> [word] k=v ..." (e.g. "BANNER shown service_id=101");
  // leading words without '=' stay part of the record, the shell adds time and module.
  std::string record;
  std::vector<std::pair<std::string, std::string>> fields;
  std::size_t pos = 0;
  while (pos <= line.size()) {
    const auto e = line.find(' ', pos);
    const std::string tok = line.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
    const auto eq = tok.find('=');
    if (!tok.empty()) {
      if (eq == std::string::npos && fields.empty()) {
        record += (record.empty() ? "" : " ") + tok;
      } else if (eq != std::string::npos) {
        fields.emplace_back(tok.substr(0, eq), tok.substr(eq + 1));
      }
    }
    if (e == std::string::npos) break;
    pos = e + 1;
  }
  if (!record.empty()) rx::log::write("UI", record.c_str(), fields);
}

void on_web_terminated(WebKitWebView* view, WebKitWebProcessTerminationReason, gpointer) {
  rx::log::write("SHELL", "UI_RELOAD", {});
  webkit_web_view_reload(view);
}

gboolean on_load_failed(WebKitWebView*, WebKitLoadEvent, gchar* uri, GError* err, gpointer) {
  std::string u = uri ? uri : "";
  const auto h = u.find('#');
  if (h != std::string::npos) u.resize(h);  // the token is not logged
  rx::log::write("SHELL", "UI_LOAD_FAILED", {{"uri", u}, {"detail", "\"" + std::string(err ? err->message : "?") + "\""}});
  return FALSE;
}

}  // namespace

NativeShell::NativeShell(bool fullscreen) : fullscreen_(fullscreen) {
  window_ = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(window_), "IPTV receiver");
  gtk_window_set_default_size(GTK_WINDOW(window_), 1280, 720);

  overlay_ = gtk_overlay_new();
  gtk_container_add(GTK_CONTAINER(window_), overlay_);

  video_slot_ = gtk_event_box_new();
  GtkCssProvider* css = gtk_css_provider_new();
  gtk_css_provider_load_from_data(css, "* { background-color: #000; }", -1, nullptr);
  gtk_style_context_add_provider(gtk_widget_get_style_context(video_slot_), GTK_STYLE_PROVIDER(css),
                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(css);
  gtk_container_add(GTK_CONTAINER(overlay_), video_slot_);

  WebKitUserContentManager* ucm = webkit_user_content_manager_new();
  webkit_user_content_manager_add_script(
      ucm, webkit_user_script_new(kLogBridge, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                  WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr));
  g_signal_connect(ucm, "script-message-received::rxlog", G_CALLBACK(on_ui_log), nullptr);
  webkit_user_content_manager_register_script_message_handler(ucm, "rxlog");
  web_ = webkit_web_view_new_with_user_content_manager(ucm);
  GdkRGBA transparent = {0, 0, 0, 0};
  webkit_web_view_set_background_color(WEBKIT_WEB_VIEW(web_), &transparent);
  g_signal_connect(web_, "web-process-terminated", G_CALLBACK(on_web_terminated), nullptr);
  g_signal_connect(web_, "load-failed", G_CALLBACK(on_load_failed), nullptr);
  gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), web_);

  // Ctrl+Q before the page: key-press on the window runs before the child.
  g_signal_connect(window_, "key-press-event", G_CALLBACK(&NativeShell::on_key), this);
  g_signal_connect(window_, "delete-event", G_CALLBACK(&NativeShell::on_delete), this);
}

NativeShell::~NativeShell() {
  if (window_) gtk_widget_destroy(window_);
}

void NativeShell::set_video_widget(void* widget) {
  struct Data {
    NativeShell* self;
    GtkWidget* w;
  };
  auto* d = new Data{this, GTK_WIDGET(g_object_ref(widget))};
  g_idle_add(
      +[](gpointer p) -> gboolean {
        auto* data = static_cast<Data*>(p);
        GtkWidget* slot = data->self->video_slot_;
        GList* children = gtk_container_get_children(GTK_CONTAINER(slot));
        for (GList* c = children; c; c = c->next) gtk_container_remove(GTK_CONTAINER(slot), GTK_WIDGET(c->data));
        g_list_free(children);
        gtk_container_add(GTK_CONTAINER(slot), data->w);
        gtk_widget_show(data->w);
        g_object_unref(data->w);
        delete data;
        return G_SOURCE_REMOVE;
      },
      d);
}

gboolean NativeShell::on_key(GtkWidget*, GdkEventKey* ev, gpointer self) {
  if ((ev->state & GDK_CONTROL_MASK) && (ev->keyval == GDK_KEY_q || ev->keyval == GDK_KEY_Q)) {
    static_cast<NativeShell*>(self)->exit_requested("ctrl_q");
    return TRUE;  // not passed to the page
  }
  return FALSE;
}

gboolean NativeShell::on_delete(GtkWidget*, GdkEvent*, gpointer self) {
  static_cast<NativeShell*>(self)->exit_requested("window_close");
  return TRUE;  // the window is destroyed after the shutdown
}

void NativeShell::exit_requested(const char* trigger) {
  if (exiting_) return;
  exiting_ = true;
  if (on_exit_) on_exit_(trigger);
}

void NativeShell::run(const std::string& url, std::function<void(const char*)> on_exit) {
  on_exit_ = std::move(on_exit);
  webkit_web_view_load_uri(WEBKIT_WEB_VIEW(web_), url.c_str());
  gtk_widget_show_all(window_);
  if (fullscreen_) gtk_window_fullscreen(GTK_WINDOW(window_));
  gtk_main();
}

}  // namespace rx::shell
