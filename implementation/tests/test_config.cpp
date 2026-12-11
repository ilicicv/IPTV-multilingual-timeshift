// Unit tests: configuration loader (ARCH-09, ARCH-27). FR-93 / TR-44 basis.
#include <string>

#include "check.h"
#include "config/config.h"

using namespace rx::config;

static const std::string kExample = R"({
  "subscriber_id": "12345",
  "kdf": { "salt_hex": "8f1c2a7d9e3b4c5a6f708192a3b4c5d6" },
  "rest_base_url": "http://192.168.1.10:8080",
  "http_port": 8080,
  "timeouts": { "rtsp_response_s": 3, "first_rtp_s": 2, "pat_pmt_s": 2, "ecm_s": 2 }
})";

static std::string with(const std::string& member) {
  return R"({"subscriber_id":"12345","kdf":{"salt_hex":"8f1c2a7d9e3b4c5a6f708192a3b4c5d6"},"rest_base_url":"http://h:1",)" +
         member + "}";
}

static void example_and_defaults() {
  const auto r = parse_config(kExample, false);
  CHECK(r.ok);
  const Config& c = r.config;
  CHECK(c.subscriber_id == "12345");
  CHECK(c.salt[0] == 0x8f && c.salt[15] == 0xd6);
  CHECK(c.kdf.memory_kib == 19456 && c.kdf.iterations == 2 && c.kdf.parallelism == 1);
  CHECK(c.rest_base_url == "http://192.168.1.10:8080");
  CHECK(c.http_port == 8080);
  CHECK(c.timeouts.interruption_s == 5 && c.timeouts.teardown_s == 1 && c.timeouts.keepalive_default_s == 60);
  CHECK(c.timeouts.number_entry_s == 2 && c.timeouts.rest_request_s == 10 && c.timeouts.descrambling_check_s == 2);
  CHECK(c.buffer_duration_s == 1800 && c.buffer_max_bytes == 2400000000ull);
}

static void errors() {
  CHECK(parse_config("{", false).cause == "invalid_json");
  CHECK(parse_config("[]", false).cause == "invalid_json");
  CHECK(parse_config(R"({"kdf":{"salt_hex":"8f1c2a7d9e3b4c5a6f708192a3b4c5d6"},"rest_base_url":"http://h"})", false)
            .cause == "missing_subscriber_id");
  CHECK(parse_config(R"({"subscriber_id":"12345","rest_base_url":"http://h"})", false).cause == "missing_kdf.salt_hex");
  CHECK(parse_config(R"({"subscriber_id":"a b","kdf":{"salt_hex":"8f1c2a7d9e3b4c5a6f708192a3b4c5d6"},"rest_base_url":"http://h"})", false)
            .cause == "invalid_subscriber_id");
  CHECK(parse_config(R"({"subscriber_id":"1","kdf":{"salt_hex":"8f1c"},"rest_base_url":"http://h"})", false).cause ==
        "invalid_kdf.salt_hex");
  CHECK(parse_config(R"({"subscriber_id":"1","kdf":{"salt_hex":"zz1c2a7d9e3b4c5a6f708192a3b4c5d6"},"rest_base_url":"http://h"})", false)
            .cause == "invalid_kdf.salt_hex");
  CHECK(parse_config(R"({"subscriber_id":"1","kdf":{"salt_hex":"8f1c2a7d9e3b4c5a6f708192a3b4c5d6"},"rest_base_url":"https://h"})", false)
            .cause == "invalid_rest_base_url");
  CHECK(parse_config(with(R"("http_port":80)"), false).cause == "out_of_range_http_port");
  CHECK(parse_config(with(R"("http_port":"8080")"), false).cause == "invalid_http_port");
  CHECK(parse_config(with(R"("kdf_extra":1)"), false).cause == "unknown_field_kdf_extra");
  CHECK(parse_config(with(R"("timeouts":{"ecm_s":0.4})"), false).cause == "out_of_range_timeouts.ecm_s");
  CHECK(parse_config(with(R"("timeouts":{"keepalive_default_s":5})"), false).cause ==
        "out_of_range_timeouts.keepalive_default_s");
  CHECK(parse_config(with(R"("timeouts":{"rest_request_s":61})"), false).cause == "out_of_range_timeouts.rest_request_s");
  CHECK(parse_config(with(R"("buffer":{"duration_s":59})"), false).cause == "out_of_range_buffer.duration_s");
  CHECK(parse_config(with(R"("buffer":{"max_bytes":2400000001})"), false).cause == "out_of_range_buffer.max_bytes");
  CHECK(load_config("/nonexistent/config.json", false).cause == "missing_file");
}

static void kdf_values_must_match_headend() {
  const std::string base =
      R"({"subscriber_id":"1","rest_base_url":"http://h","kdf":{"salt_hex":"8f1c2a7d9e3b4c5a6f708192a3b4c5d6",)";
  CHECK(parse_config(base + R"("memory_kib":65536}})", false).cause == "out_of_range_kdf.memory_kib");
  CHECK(parse_config(base + R"("iterations":3}})", false).cause == "out_of_range_kdf.iterations");
  CHECK(parse_config(base + R"("parallelism":1}})", false).ok);
}

static void test_fields_only_in_test_build() {
  const std::string t = with(R"("buffer":{"duration_s":60},"test":{"buffer_dump_path":"/tmp/d.ts","buffer_dump_s":10})");
  CHECK(parse_config(t, false).cause == "unknown_field_test.buffer_dump_path");
  const auto r = parse_config(t, true);
  CHECK(r.ok && r.config.test_buffer_dump_path == "/tmp/d.ts" && r.config.test_buffer_dump_s == 10);
  CHECK(r.config.buffer_duration_s == 60);
  CHECK(parse_config(with(R"("test":{"buffer_dump_s":61})"), true).cause == "out_of_range_test.buffer_dump_s");
}

int main() {
  RUN(example_and_defaults);
  RUN(errors);
  RUN(kdf_values_must_match_headend);
  RUN(test_fields_only_in_test_build);
  return TEST_RESULT();
}
