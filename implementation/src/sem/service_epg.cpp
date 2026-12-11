#include "sem/service_epg.h"

#include <glib.h>
#include <json-glib/json-glib.h>
#include <libsoup/soup.h>

#include <algorithm>
#include <mutex>
#include <set>
#include <thread>

#include "common/log.h"

namespace rx::sem {
namespace {

// Worker threads of all managers; joined at exit so that no post outlives the loop.
std::mutex g_threads_mutex;
std::vector<std::thread> g_threads;

void run_worker(std::function<void()> fn) {
  std::lock_guard<std::mutex> l(g_threads_mutex);
  g_threads.emplace_back(std::move(fn));
}

void join_workers() {
  std::vector<std::thread> t;
  {
    std::lock_guard<std::mutex> l(g_threads_mutex);
    t.swap(g_threads);
  }
  for (auto& th : t)
    if (th.joinable()) th.join();
}

bool member_int(JsonObject* o, const char* name, int& out) {
  if (!json_object_has_member(o, name)) return false;
  JsonNode* n = json_object_get_member(o, name);
  if (!JSON_NODE_HOLDS_VALUE(n) || json_node_get_value_type(n) != G_TYPE_INT64) return false;
  out = static_cast<int>(json_node_get_int(n));
  return true;
}

bool member_str(JsonObject* o, const char* name, std::string& out) {
  if (!json_object_has_member(o, name)) return false;
  JsonNode* n = json_object_get_member(o, name);
  if (!JSON_NODE_HOLDS_VALUE(n) || json_node_get_value_type(n) != G_TYPE_STRING) return false;
  out = json_node_get_string(n);
  return true;
}

JsonArray* parse_array(JsonParser* p, const std::string& json, bool& valid) {
  valid = false;
  if (!json_parser_load_from_data(p, json.c_str(), static_cast<gssize>(json.size()), nullptr)) return nullptr;
  JsonNode* root = json_parser_get_root(p);
  if (!root || !JSON_NODE_HOLDS_ARRAY(root)) return nullptr;
  valid = true;
  return json_node_get_array(root);
}

bool valid_rtsp_url(const std::string& u) { return u.rfind("rtsp://", 0) == 0 && u.size() > 7; }

}  // namespace

std::vector<Service> parse_services(const std::string& json, bool& valid_json) {
  std::vector<Service> out;
  JsonParser* p = json_parser_new();
  JsonArray* a = parse_array(p, json, valid_json);
  std::set<int> ids;
  for (guint i = 0; a && i < json_array_get_length(a); ++i) {
    JsonNode* n = json_array_get_element(a, i);
    Service s;
    if (!JSON_NODE_HOLDS_OBJECT(n) || !member_int(json_node_get_object(n), "service_id", s.service_id) ||
        !member_int(json_node_get_object(n), "number", s.number) ||
        !member_str(json_node_get_object(n), "name", s.name)) {
      rx::log::write("SEM", "INVALID_ENTRY", {{"list", "services"}, {"index", std::to_string(i)}});
      continue;
    }
    s.url_valid = member_str(json_node_get_object(n), "rtsp_url", s.rtsp_url) && valid_rtsp_url(s.rtsp_url);
    if (!ids.insert(s.service_id).second) {  // a duplicate service_id keeps the first entry
      rx::log::write("SEM", "INVALID_ENTRY", {{"list", "services"}, {"index", std::to_string(i)}});
      continue;
    }
    out.push_back(std::move(s));
  }
  g_object_unref(p);
  return out;
}

std::vector<EpgEvent> parse_epg(const std::string& json, bool& valid_json) {
  std::vector<EpgEvent> out;
  JsonParser* p = json_parser_new();
  JsonArray* a = parse_array(p, json, valid_json);
  for (guint i = 0; a && i < json_array_get_length(a); ++i) {
    JsonNode* n = json_array_get_element(a, i);
    EpgEvent e;
    std::string start;
    bool ok = JSON_NODE_HOLDS_OBJECT(n);
    if (ok) {
      JsonObject* o = json_node_get_object(n);
      ok = member_int(o, "service_id", e.service_id) && member_str(o, "title", e.title) &&
           member_str(o, "start", start) && member_int(o, "duration_s", e.duration_s) &&
           member_str(o, "description", e.description) && e.duration_s > 0;
    }
    GDateTime* dt = ok ? g_date_time_new_from_iso8601(start.c_str(), nullptr) : nullptr;
    if (!dt) {
      rx::log::write("SEM", "INVALID_ENTRY", {{"list", "epg"}, {"index", std::to_string(i)}});
      continue;
    }
    e.start = g_date_time_to_unix(dt);
    g_date_time_unref(dt);
    out.push_back(std::move(e));
  }
  g_object_unref(p);
  return out;
}

std::string local_date(std::int64_t t) {
  GDateTime* d = g_date_time_new_from_unix_local(t);
  gchar* s = g_date_time_format(d, "%Y-%m-%d");
  std::string r = s;
  g_free(s);
  g_date_time_unref(d);
  return r;
}

std::int64_t local_day_start(std::int64_t t) {
  GDateTime* d = g_date_time_new_from_unix_local(t);
  GDateTime* m = g_date_time_new_local(g_date_time_get_year(d), g_date_time_get_month(d),
                                       g_date_time_get_day_of_month(d), 0, 0, 0);
  const std::int64_t r = g_date_time_to_unix(m);
  g_date_time_unref(m);
  g_date_time_unref(d);
  return r;
}

std::string local_iso8601(std::int64_t t) {
  GDateTime* d = g_date_time_new_from_unix_local(t);
  gchar* s = g_date_time_format(d, "%Y-%m-%dT%H:%M:%S%:z");
  std::string r = s;
  g_free(s);
  g_date_time_unref(d);
  return r;
}

const char* to_string(ListStatus s) {
  switch (s) {
    case ListStatus::loading: return "loading";
    case ListStatus::unavailable: return "unavailable";
    case ListStatus::available: return "available";
  }
  return "?";
}

HttpGet soup_http_get() {
  return [](const std::string& url, double timeout_s, std::string& body) -> int {
    SoupSession* session = soup_session_new_with_options("timeout", static_cast<guint>(timeout_s + 0.5), nullptr);
    SoupMessage* msg = soup_message_new("GET", url.c_str());
    if (msg == nullptr) {
      g_object_unref(session);
      return -1;
    }
    GError* err = nullptr;
    GBytes* bytes = soup_session_send_and_read(session, msg, nullptr, &err);
    int status = -1;
    if (bytes != nullptr) {
      status = static_cast<int>(soup_message_get_status(msg));
      gsize n = 0;
      const char* d = static_cast<const char*>(g_bytes_get_data(bytes, &n));
      body.assign(d ? d : "", n);
      g_bytes_unref(bytes);
    }
    g_clear_error(&err);
    g_object_unref(msg);
    g_object_unref(session);
    return status;
  };
}

// ---------------------------------------------------------------- manager

ServiceEpgManager::ServiceEpgManager(ControlContext& control, std::string base_url, double request_timeout_s,
                                     HttpGet get, Callbacks callbacks)
    : control_(control), base_(std::move(base_url)), timeout_s_(request_timeout_s), get_(std::move(get)),
      cb_(std::move(callbacks)), alive_(std::make_shared<bool>(true)) {}

ServiceEpgManager::~ServiceEpgManager() {
  *alive_ = false;
  control_.cancel_timer(services_timer_);
  control_.cancel_timer(epg_timer_);
  control_.cancel_timer(midnight_timer_);
  join_workers();
}

void ServiceEpgManager::start() {
  status_ = ListStatus::loading;
  if (cb_.list_status) cb_.list_status(status_);
  fetch_services();
  fetch_epg();
  schedule_midnight();
}

void ServiceEpgManager::fetch_services() {
  const std::string url = base_ + "/services";
  rx::log::write("SEM", "REST_REQ", {{"path", "/services"}, {"date", "-"}});
  auto alive = alive_;
  auto get = get_;
  const double timeout = timeout_s_;
  run_worker([this, alive, get, url, timeout]() {
    std::string body;
    const int status = get(url, timeout, body);
    control_.post([this, alive, status, body]() {
      if (!*alive) return;
      rx::log::write("SEM", "REST_RSP", {{"path", "/services"}, {"date", "-"}, {"status", std::to_string(status)}});
      bool valid = false;
      std::vector<Service> list = status == 200 ? parse_services(body, valid) : std::vector<Service>{};
      if (status != 200 || !valid || list.empty()) {
        // Failure (an empty list counts as one): keep the old data, retry.
        if (services_.empty() && status_ != ListStatus::unavailable) {
          status_ = ListStatus::unavailable;
          if (cb_.list_status) cb_.list_status(status_);
        }
        retry_services();
        return;
      }
      services_failures_ = 0;
      services_ = std::move(list);
      const bool was_available = status_ == ListStatus::available;
      status_ = ListStatus::available;
      if (!was_available && cb_.list_status) cb_.list_status(status_);
      if (cb_.services_changed) cb_.services_changed();
    });
  });
}

void ServiceEpgManager::fetch_epg() {
  const std::int64_t now = g_get_real_time() / 1000000;
  const std::string today = local_date(now);
  const std::string tomorrow = local_date(local_day_start(now) + 36 * 3600);
  auto alive = alive_;
  auto get = get_;
  const double timeout = timeout_s_;
  const std::string base = base_;
  for (const auto& d : {today, tomorrow})
    rx::log::write("SEM", "REST_REQ", {{"path", "/epg"}, {"date", d}});
  run_worker([this, alive, get, base, today, tomorrow, timeout]() {
    std::string b1, b2;
    const int s1 = get(base + "/epg?date=" + today, timeout, b1);
    const int s2 = get(base + "/epg?date=" + tomorrow, timeout, b2);
    control_.post([this, alive, s1, s2, b1, b2, today, tomorrow]() {
      if (!*alive) return;
      rx::log::write("SEM", "REST_RSP", {{"path", "/epg"}, {"date", today}, {"status", std::to_string(s1)}});
      rx::log::write("SEM", "REST_RSP", {{"path", "/epg"}, {"date", tomorrow}, {"status", std::to_string(s2)}});
      bool v1 = false, v2 = false;
      std::vector<EpgEvent> e1 = s1 == 200 ? parse_epg(b1, v1) : std::vector<EpgEvent>{};
      std::vector<EpgEvent> e2 = s2 == 200 ? parse_epg(b2, v2) : std::vector<EpgEvent>{};
      if (s1 != 200 || s2 != 200 || !v1 || !v2) {
        retry_epg();  // keep the previous EPG
        return;
      }
      epg_failures_ = 0;
      // Merge both days; an event across midnight comes in both responses.
      std::vector<EpgEvent> all = std::move(e1);
      for (auto& e : e2) {
        const bool dup = std::any_of(all.begin(), all.end(), [&](const EpgEvent& x) {
          return x.service_id == e.service_id && x.start == e.start;
        });
        if (!dup) all.push_back(std::move(e));
      }
      std::sort(all.begin(), all.end(), [](const EpgEvent& a, const EpgEvent& b) {
        return a.service_id != b.service_id ? a.service_id < b.service_id : a.start < b.start;
      });
      events_ = std::move(all);
      if (cb_.epg_changed) cb_.epg_changed(today);
    });
  });
}

void ServiceEpgManager::retry_services() {
  control_.cancel_timer(services_timer_);
  const unsigned delay = services_failures_++ == 0 ? first_retry_ms : next_retry_ms;
  services_timer_ = control_.add_timer(delay, [this]() {
    services_timer_ = 0;
    fetch_services();
    return false;
  });
}

void ServiceEpgManager::retry_epg() {
  control_.cancel_timer(epg_timer_);
  const unsigned delay = epg_failures_++ == 0 ? first_retry_ms : next_retry_ms;
  epg_timer_ = control_.add_timer(delay, [this]() {
    epg_timer_ = 0;
    fetch_epg();
    return false;
  });
}

void ServiceEpgManager::schedule_midnight() {
  const std::int64_t now_us = g_get_real_time();
  const std::int64_t next_midnight = local_day_start(now_us / 1000000) + 26 * 3600;  // into the next day
  const std::int64_t target = local_day_start(next_midnight);
  const std::int64_t ms = std::max<std::int64_t>(1000, (target * 1000000 - now_us) / 1000 + 500);
  midnight_timer_ = control_.add_timer(static_cast<unsigned>(ms), [this]() {
    midnight_timer_ = 0;
    services_failures_ = epg_failures_ = 0;
    fetch_services();
    fetch_epg();
    schedule_midnight();
    return false;
  });
}

const Service* ServiceEpgManager::find(int service_id) const {
  for (const auto& s : services_)
    if (s.service_id == service_id) return &s;
  return nullptr;
}

const Service* ServiceEpgManager::find_number(int number) const {
  for (const auto& s : services_)
    if (s.number == number) return &s;
  return nullptr;
}

std::optional<EpgEvent> ServiceEpgManager::current_event(int service_id, std::int64_t now) const {
  for (const auto& e : events_)
    if (e.service_id == service_id && e.start <= now && now < e.end()) return e;
  return std::nullopt;
}

std::optional<EpgEvent> ServiceEpgManager::next_event(int service_id, std::int64_t now) const {
  for (const auto& e : events_)  // sorted by start
    if (e.service_id == service_id && e.start > now) return e;
  return std::nullopt;
}

std::vector<EpgEvent> ServiceEpgManager::day_events(std::int64_t now) const {
  const std::int64_t day = local_day_start(now);
  const std::int64_t day_end = local_day_start(day + 36 * 3600);
  std::vector<EpgEvent> out;
  for (const auto& e : events_)
    if (e.start < day_end && e.end() > day) out.push_back(e);
  return out;
}

}  // namespace rx::sem
