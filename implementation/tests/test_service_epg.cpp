// Unit tests: Service and EPG manager (ARCH-04, ARCH-20). FR-68 to FR-76 basis.
#include <glib.h>

#include <atomic>
#include <map>
#include <mutex>
#include <string>

#include "check.h"
#include "common/control_loop.h"
#include "common/log.h"
#include "sem/service_epg.h"

using namespace rx::sem;

static void parse_service_list() {
  bool valid = false;
  const auto s = parse_services(R"([
    {"service_id":101,"number":1,"name":"Test One","rtsp_url":"rtsp://h:8554/svc/101"},
    {"service_id":102,"number":2,"name":"Test Two"},
    {"service_id":"103","number":3,"name":"Bad type"},
    {"number":4,"name":"No id"},
    {"service_id":101,"number":5,"name":"Duplicate","rtsp_url":"rtsp://h/x"},
    {"service_id":104,"number":4,"name":"Test Four","rtsp_url":""}
  ])", valid);
  CHECK(valid);
  CHECK(s.size() == 3);
  if (s.size() == 3) {
    CHECK(s[0].service_id == 101 && s[0].url_valid && s[0].name == "Test One");
    CHECK(s[1].service_id == 102 && !s[1].url_valid);  // kept, gives service_unavailable
    CHECK(s[2].service_id == 104 && !s[2].url_valid);
  }
  parse_services("{}", valid);
  CHECK(!valid);
  parse_services("not json", valid);
  CHECK(!valid);
}

static void parse_epg_and_times() {
  bool valid = false;
  const auto e = parse_epg(R"([
    {"service_id":101,"title":"Evening News","start":"2026-12-01T19:00:00+01:00","duration_s":1800,"description":"Daily news."},
    {"service_id":101,"title":"Bad","start":"yesterday","duration_s":60,"description":""},
    {"service_id":101,"title":"No duration","start":"2026-12-01T20:00:00+01:00","description":""}
  ])", valid);
  CHECK(valid && e.size() == 1);
  if (!e.empty()) CHECK(e[0].start == 1796148000 && e[0].end() == 1796149800);  // 18:00Z
}

static void local_time_helpers() {
  g_setenv("TZ", "Europe/Belgrade", TRUE);
  tzset();
  CHECK(local_iso8601(1796148000) == "2026-12-01T19:00:00+01:00");
  CHECK(local_date(1796166000) == "2026-12-02");  // 23:00Z = 00:00 local
  CHECK(local_day_start(1796148000) == 1796079600);  // 2026-12-01T00:00+01:00
}

static void manager_download_retry_and_queries() {
  rx::log::set_sink(nullptr);
  std::mutex m;
  std::map<std::string, std::pair<int, std::string>> replies;
  std::atomic<int> service_requests{0};
  auto get = [&](const std::string& url, double, std::string& body) {
    std::lock_guard<std::mutex> l(m);
    if (url.find("/services") != std::string::npos) service_requests++;
    for (const auto& [k, v] : replies)
      if (url.find(k) != std::string::npos) {
        body = v.second;
        return v.first;
      }
    return -1;
  };
  const std::int64_t now = g_get_real_time() / 1000000;
  const std::string start_now = local_iso8601(now - 600);
  const std::string start_next = local_iso8601(now + 1200);
  {
    std::lock_guard<std::mutex> l(m);
    replies["/services"] = {200, "[]"};  // empty list = failure
    replies["/epg"] = {200, R"([{"service_id":101,"title":"Now","start":")" + start_now +
                                R"(","duration_s":1800,"description":"d"},{"service_id":101,"title":"Next","start":")" +
                                start_next + R"(","duration_s":600,"description":"d"}])"};
  }
  rx::ControlLoop loop;
  std::vector<ListStatus> statuses;
  int changed = 0, epg = 0;
  ServiceEpgManager mgr(loop, "http://h", 10, get,
                        {[&](ListStatus s) { statuses.push_back(s); }, [&] { ++changed; },
                         [&](const std::string&) { ++epg; }});
  mgr.first_retry_ms = 300;
  mgr.next_retry_ms = 300;
  mgr.start();
  loop.iterate_for(200);
  CHECK(!statuses.empty() && statuses.front() == ListStatus::loading);
  CHECK(statuses.back() == ListStatus::unavailable);
  CHECK(changed == 0);
  {
    std::lock_guard<std::mutex> l(m);
    replies["/services"] = {200, R"([{"service_id":101,"number":1,"name":"Test One","rtsp_url":"rtsp://h/1"}])"};
  }
  loop.iterate_for(600);
  CHECK(service_requests >= 2);
  CHECK(statuses.back() == ListStatus::available && changed == 1);
  CHECK(mgr.services().size() == 1 && mgr.find(101) && mgr.find_number(1));
  CHECK(epg == 1);
  const auto cur = mgr.current_event(101, now);
  const auto nxt = mgr.next_event(101, now);
  CHECK(cur && cur->title == "Now");
  CHECK(nxt && nxt->title == "Next");
  CHECK(!mgr.current_event(102, now));
  CHECK(mgr.day_events(now).size() >= 1);

  // A later failed download keeps the old list.
  {
    std::lock_guard<std::mutex> l(m);
    replies["/services"] = {500, ""};
  }
  mgr.start();
  loop.iterate_for(200);
  CHECK(mgr.services().size() == 1);
}

int main() {
  RUN(parse_service_list);
  RUN(parse_epg_and_times);
  RUN(local_time_helpers);
  RUN(manager_download_retry_and_queries);
  return TEST_RESULT();
}
