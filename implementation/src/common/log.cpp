#include "common/log.h"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <mutex>

namespace rx::log {
namespace {

using Clock = std::chrono::steady_clock;

const Clock::time_point& start_time() {
  static const Clock::time_point t0 = Clock::now();
  return t0;
}

std::mutex& sink_mutex() {
  static std::mutex m;
  return m;
}

Sink& sink_ref() {
  static Sink s = [](const std::string& line) { std::cerr << line << '\n'; };
  return s;
}

}  // namespace

void set_sink(Sink sink) {
  std::lock_guard<std::mutex> lock(sink_mutex());
  sink_ref() = std::move(sink);
}

void write(const char* module, const char* record, const std::vector<Field>& fields) {
  const double t =
      std::chrono::duration<double>(Clock::now() - start_time()).count();
  char ts[32];
  std::snprintf(ts, sizeof ts, "%.3f", t);

  std::string line = ts;
  line += ' ';
  line += module;
  line += ' ';
  line += record;
  for (const auto& f : fields) {
    line += ' ';
    line += f.first;
    line += '=';
    line += f.second;
  }

  std::lock_guard<std::mutex> lock(sink_mutex());
  if (sink_ref()) sink_ref()(line);
}

double seconds(std::chrono::steady_clock::time_point t) {
  return std::chrono::duration<double>(t - start_time()).count();
}

std::string seconds_str(std::chrono::steady_clock::time_point t) {
  char b[32];
  std::snprintf(b, sizeof b, "%.3f", seconds(t));
  return b;
}

std::string hex(unsigned value, int digits) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "0x%0*X", digits, value);
  return buf;
}

}  // namespace rx::log
