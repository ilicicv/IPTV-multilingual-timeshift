// Receiver log, ARCH-28 (design/api/log-format.md).
// Line format: "<t> <module> <RECORD> key=value key=value ..."
// <t> = monotonic seconds since application start, 3 decimals.
//
// Formats a record and hands the line to a sink. The application sets a sink
// that writes to the log file and to stderr (src/app/main.cpp); the default
// sink writes to stderr only.
#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace rx::log {

using Field = std::pair<std::string, std::string>;
using Sink = std::function<void(const std::string& line)>;

// Replaces the sink (tests capture lines with it). Thread-safe.
void set_sink(Sink sink);

// Writes one record. `module` is one of the ARCH-28 module names (e.g. "DMX").
// Values must not contain spaces (ARCH-28 section 2); the caller is responsible.
void write(const char* module, const char* record, const std::vector<Field>& fields = {});

// Monotonic time as log seconds since application start (same base as <t>).
double seconds(std::chrono::steady_clock::time_point t);
std::string seconds_str(std::chrono::steady_clock::time_point t);  // 3 decimals

// Hexadecimal value as used in the log, e.g. hex(0x100) == "0x0100".
std::string hex(unsigned value, int digits = 4);

}  // namespace rx::log
