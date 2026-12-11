#include "config/config.h"

#include <json-glib/json-glib.h>

#include <cctype>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>

namespace rx::config {
namespace {

LoadResult fail(const std::string& cause) {
  LoadResult r;
  r.cause = cause;
  return r;
}

bool is_int(JsonNode* n) {
  return JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_INT64;
}
bool is_number(JsonNode* n) {
  return JSON_NODE_HOLDS_VALUE(n) &&
         (json_node_get_value_type(n) == G_TYPE_INT64 || json_node_get_value_type(n) == G_TYPE_DOUBLE);
}
bool is_string(JsonNode* n) {
  return JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_STRING;
}
double number(JsonNode* n) {
  return json_node_get_value_type(n) == G_TYPE_INT64 ? static_cast<double>(json_node_get_int(n))
                                                      : json_node_get_double(n);
}

int hexval(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

LoadResult parse_config(const std::string& text, bool test_build) {
  JsonParser* parser = json_parser_new();
  GError* err = nullptr;
  if (!json_parser_load_from_data(parser, text.c_str(), static_cast<gssize>(text.size()), &err)) {
    g_clear_error(&err);
    g_object_unref(parser);
    return fail("invalid_json");
  }
  JsonNode* root = json_parser_get_root(parser);
  if (root == nullptr || !JSON_NODE_HOLDS_OBJECT(root)) {
    g_object_unref(parser);
    return fail("invalid_json");
  }

  // Flatten "a.b" names (one level of nesting: kdf, timeouts, buffer, test).
  std::map<std::string, JsonNode*> fields;
  bool nested_ok = true;
  JsonObject* obj = json_node_get_object(root);
  GList* members = json_object_get_members(obj);
  for (GList* m = members; m; m = m->next) {
    const std::string name = static_cast<const char*>(m->data);
    JsonNode* n = json_object_get_member(obj, name.c_str());
    if (JSON_NODE_HOLDS_OBJECT(n)) {
      JsonObject* sub = json_node_get_object(n);
      GList* sm = json_object_get_members(sub);
      for (GList* s = sm; s; s = s->next) {
        const std::string sname = static_cast<const char*>(s->data);
        JsonNode* sn = json_object_get_member(sub, sname.c_str());
        if (JSON_NODE_HOLDS_OBJECT(sn) || JSON_NODE_HOLDS_ARRAY(sn)) nested_ok = false;
        fields[name + "." + sname] = sn;
      }
      g_list_free(sm);
    } else {
      fields[name] = n;
    }
  }
  g_list_free(members);

  LoadResult r;
  Config& c = r.config;
  auto done = [&](LoadResult res) {
    g_object_unref(parser);
    return res;
  };
  if (!nested_ok) return done(fail("invalid_structure"));

  static const std::set<std::string> known = {
      "subscriber_id", "kdf.salt_hex", "kdf.memory_kib", "kdf.iterations", "kdf.parallelism", "rest_base_url",
      "http_port", "timeouts.rtsp_response_s", "timeouts.first_rtp_s", "timeouts.pat_pmt_s", "timeouts.ecm_s",
      "timeouts.descrambling_check_s", "timeouts.interruption_s", "timeouts.teardown_s",
      "timeouts.keepalive_default_s", "timeouts.number_entry_s", "timeouts.rest_request_s", "buffer.duration_s",
      "buffer.max_bytes"};
  static const std::set<std::string> test_only = {"test.buffer_dump_path", "test.buffer_dump_s"};
  for (const auto& [name, node] : fields) {
    (void)node;
    if (!known.count(name) && !(test_build && test_only.count(name))) return done(fail("unknown_field_" + name));
  }

  // Mandatory fields.
  auto it = fields.find("subscriber_id");
  if (it == fields.end()) return done(fail("missing_subscriber_id"));
  if (!is_string(it->second)) return done(fail("invalid_subscriber_id"));
  c.subscriber_id = json_node_get_string(it->second);
  if (c.subscriber_id.empty() || c.subscriber_id.size() > 32) return done(fail("invalid_subscriber_id"));
  for (char ch : c.subscriber_id)
    if (!std::isalnum(static_cast<unsigned char>(ch))) return done(fail("invalid_subscriber_id"));

  it = fields.find("kdf.salt_hex");
  if (it == fields.end()) return done(fail("missing_kdf.salt_hex"));
  if (!is_string(it->second)) return done(fail("invalid_kdf.salt_hex"));
  const std::string salt = json_node_get_string(it->second);
  if (salt.size() != 32) return done(fail("invalid_kdf.salt_hex"));
  for (std::size_t i = 0; i < 16; ++i) {
    const int hi = hexval(salt[2 * i]), lo = hexval(salt[2 * i + 1]);
    if (hi < 0 || lo < 0) return done(fail("invalid_kdf.salt_hex"));
    c.salt[i] = static_cast<std::uint8_t>(hi * 16 + lo);
  }

  it = fields.find("rest_base_url");
  if (it == fields.end()) return done(fail("missing_rest_base_url"));
  if (!is_string(it->second)) return done(fail("invalid_rest_base_url"));
  c.rest_base_url = json_node_get_string(it->second);
  if (c.rest_base_url.rfind("http://", 0) != 0 || c.rest_base_url.size() <= 7)
    return done(fail("invalid_rest_base_url"));
  while (c.rest_base_url.size() > 7 && c.rest_base_url.back() == '/') c.rest_base_url.pop_back();

  // Optional integers with fixed or ranged values.
  struct IntRule {
    const char* name;
    long long min, max;
    std::function<void(long long)> set;
  };
  const IntRule ints[] = {
      {"kdf.memory_kib", 19456, 19456, [&](long long v) { c.kdf.memory_kib = static_cast<std::uint32_t>(v); }},
      {"kdf.iterations", 2, 2, [&](long long v) { c.kdf.iterations = static_cast<std::uint32_t>(v); }},
      {"kdf.parallelism", 1, 1, [&](long long v) { c.kdf.parallelism = static_cast<std::uint32_t>(v); }},
      {"http_port", 1024, 65535, [&](long long v) { c.http_port = static_cast<int>(v); }},
      {"buffer.duration_s", 60, 1800, [&](long long v) { c.buffer_duration_s = static_cast<int>(v); }},
      {"buffer.max_bytes", 100000000, 2400000000LL, [&](long long v) { c.buffer_max_bytes = static_cast<std::uint64_t>(v); }},
      {"test.buffer_dump_s", 1, 60, [&](long long v) { c.test_buffer_dump_s = static_cast<int>(v); }},
  };
  for (const auto& rule : ints) {
    auto f = fields.find(rule.name);
    if (f == fields.end()) continue;
    if (!is_int(f->second)) return done(fail(std::string("invalid_") + rule.name));
    const long long v = json_node_get_int(f->second);
    if (v < rule.min || v > rule.max) return done(fail(std::string("out_of_range_") + rule.name));
    rule.set(v);
  }

  struct NumRule {
    const char* name;
    double min, max;
    double* target;
  };
  Timeouts& t = c.timeouts;
  const NumRule nums[] = {
      {"timeouts.rtsp_response_s", 0.5, 30, &t.rtsp_response_s},
      {"timeouts.first_rtp_s", 0.5, 30, &t.first_rtp_s},
      {"timeouts.pat_pmt_s", 0.5, 30, &t.pat_pmt_s},
      {"timeouts.ecm_s", 0.5, 30, &t.ecm_s},
      {"timeouts.descrambling_check_s", 0.5, 30, &t.descrambling_check_s},
      {"timeouts.interruption_s", 0.5, 30, &t.interruption_s},
      {"timeouts.teardown_s", 0.5, 30, &t.teardown_s},
      {"timeouts.keepalive_default_s", 10, 300, &t.keepalive_default_s},
      {"timeouts.number_entry_s", 0.5, 30, &t.number_entry_s},
      {"timeouts.rest_request_s", 1, 60, &t.rest_request_s},
  };
  for (const auto& rule : nums) {
    auto f = fields.find(rule.name);
    if (f == fields.end()) continue;
    if (!is_number(f->second)) return done(fail(std::string("invalid_") + rule.name));
    const double v = number(f->second);
    if (v < rule.min || v > rule.max) return done(fail(std::string("out_of_range_") + rule.name));
    *rule.target = v;
  }

  it = fields.find("test.buffer_dump_path");
  if (it != fields.end()) {
    if (!is_string(it->second)) return done(fail("invalid_test.buffer_dump_path"));
    c.test_buffer_dump_path = json_node_get_string(it->second);
  }

  r.ok = true;
  return done(r);
}

LoadResult load_config(const std::string& path, bool test_build) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return fail("missing_file");
  std::stringstream ss;
  ss << f.rdbuf();
  return parse_config(ss.str(), test_build);
}

}  // namespace rx::config
