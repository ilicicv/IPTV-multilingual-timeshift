// Service and EPG manager, ARCH-04 (ARCH-20 REST API, design/api/rest-api.md).
// Requirements: FR-68 to FR-72, FR-74 to FR-76, TR-10, TR-11.
//
// Downloads the service list and the EPG of the current and the next day at
// start and at midnight local time, on worker threads; the results are posted
// to the control thread. Retries after 1 minute and then every 5 minutes;
// keeps the previous data until a download succeeds; an empty service list
// is a failed download.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/control_loop.h"

namespace rx::sem {

struct Service {
  int service_id = 0;
  int number = 0;
  std::string name;
  std::string rtsp_url;
  bool url_valid = false;  // missing or invalid rtsp_url: kept, gives service_unavailable
};

struct EpgEvent {
  int service_id = 0;
  std::string title;
  std::int64_t start = 0;  // Unix time (s); shown in the local time zone
  int duration_s = 0;
  std::string description;
  std::int64_t end() const { return start + duration_s; }
};

// Parsing (pure, testable). Invalid entries are ignored and logged.
std::vector<Service> parse_services(const std::string& json, bool& valid_json);
std::vector<EpgEvent> parse_epg(const std::string& json, bool& valid_json);

// Local date "YYYY-MM-DD" of a Unix time, and the local midnight that starts it.
std::string local_date(std::int64_t unix_time);
std::int64_t local_day_start(std::int64_t unix_time);
// ISO 8601 in the local time zone, e.g. "2026-12-01T19:00:00+01:00".
std::string local_iso8601(std::int64_t unix_time);

enum class ListStatus { loading, unavailable, available };
const char* to_string(ListStatus s);

// HTTP GET used by the manager (replaceable in tests). Returns the HTTP
// status (-1 for timeout or connection error) and the body.
using HttpGet = std::function<int(const std::string& url, double timeout_s, std::string& body)>;
HttpGet soup_http_get();  // libsoup 3

class ServiceEpgManager {
 public:
  struct Callbacks {
    std::function<void(ListStatus)> list_status;
    std::function<void()> services_changed;
    std::function<void(const std::string& date)> epg_changed;
  };

  ServiceEpgManager(ControlContext& control, std::string base_url, double request_timeout_s, HttpGet get,
                    Callbacks callbacks);
  ~ServiceEpgManager();

  void start();  // first download and the midnight schedule

  const std::vector<Service>& services() const { return services_; }
  const Service* find(int service_id) const;
  const Service* find_number(int number) const;
  ListStatus list_status() const { return status_; }

  // Current and next event of a service at `now` (next may come from the next day).
  std::optional<EpgEvent> current_event(int service_id, std::int64_t now) const;
  std::optional<EpgEvent> next_event(int service_id, std::int64_t now) const;
  // Events of all services that overlap the local day of `now` (guide, FR-45).
  std::vector<EpgEvent> day_events(std::int64_t now) const;

  // Retry delays (ms); tests shorten them.
  unsigned first_retry_ms = 60 * 1000;
  unsigned next_retry_ms = 5 * 60 * 1000;

 private:
  void fetch_services();
  void fetch_epg();
  void schedule_midnight();
  void retry_services();
  void retry_epg();

  ControlContext& control_;
  std::string base_;
  double timeout_s_;
  HttpGet get_;
  Callbacks cb_;
  std::vector<Service> services_;
  std::vector<EpgEvent> events_;
  ListStatus status_ = ListStatus::loading;
  int services_failures_ = 0;
  int epg_failures_ = 0;
  unsigned services_timer_ = 0, epg_timer_ = 0, midnight_timer_ = 0;
  std::shared_ptr<bool> alive_;
};

}  // namespace rx::sem
