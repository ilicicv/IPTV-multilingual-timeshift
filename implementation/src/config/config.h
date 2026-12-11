// Configuration loader, ARCH-09 (ARCH-27 configuration file format,
// design/api/config-file.md). Requirements: FR-93, TR-44.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "ca/argon2id_kdf.h"

namespace rx::config {

constexpr const char* kDefaultPath = "/etc/iptv-receiver/config.json";

struct Timeouts {
  double rtsp_response_s = 3;
  double first_rtp_s = 2;
  double pat_pmt_s = 2;
  double ecm_s = 2;
  double descrambling_check_s = 2;
  double interruption_s = 5;
  double teardown_s = 1;
  double keepalive_default_s = 60;
  double number_entry_s = 2;
  double rest_request_s = 10;
};

struct Config {
  std::string subscriber_id;
  std::array<std::uint8_t, 16> salt{};
  rx::ca::KdfParams kdf;
  std::string rest_base_url;
  int http_port = 8080;
  Timeouts timeouts;
  int buffer_duration_s = 1800;
  std::uint64_t buffer_max_bytes = 2400000000ull;
  // Test build only.
  std::string test_buffer_dump_path;
  int test_buffer_dump_s = 10;
};

struct LoadResult {
  bool ok = false;
  std::string cause;  // for CFG CONFIG_ERROR (no spaces)
  Config config;
};

// `test_build`: accept the `test.*` fields (rejected as unknown otherwise).
LoadResult parse_config(const std::string& json, bool test_build);
LoadResult load_config(const std::string& path, bool test_build);

}  // namespace rx::config
