#include "common/json.h"

#include <json-glib/json-glib.h>

#include <cmath>
#include <cstdio>

namespace rx {

Json& Json::set(const std::string& key, Json v) {
  type_ = Type::object;
  for (auto& m : obj_)
    if (m.first == key) {
      m.second = std::move(v);
      return *this;
    }
  obj_.emplace_back(key, std::move(v));
  return *this;
}

Json& Json::push(Json v) {
  type_ = Type::array;
  arr_.push_back(std::move(v));
  return *this;
}

const Json* Json::get(const std::string& key) const {
  if (type_ != Type::object) return nullptr;
  for (const auto& m : obj_)
    if (m.first == key) return &m.second;
  return nullptr;
}

namespace {

void escape(const std::string& s, std::string& out) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char b[8];
          std::snprintf(b, sizeof b, "\\u%04x", c);
          out += b;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  out += '"';
}

void dump_to(const Json& j, std::string& out) {
  switch (j.type()) {
    case Json::Type::null: out += "null"; break;
    case Json::Type::boolean: out += j.boolean() ? "true" : "false"; break;
    case Json::Type::number: {
      char b[32];
      const double v = j.num();
      if (j.is_integer() || (std::floor(v) == v && std::fabs(v) < 1e15))
        std::snprintf(b, sizeof b, "%lld", static_cast<long long>(v));
      else
        std::snprintf(b, sizeof b, "%.3f", v);
      out += b;
      break;
    }
    case Json::Type::string: escape(j.str(), out); break;
    case Json::Type::array: {
      out += '[';
      bool first = true;
      for (const auto& i : j.items()) {
        if (!first) out += ',';
        first = false;
        dump_to(i, out);
      }
      out += ']';
      break;
    }
    case Json::Type::object: {
      out += '{';
      bool first = true;
      for (const auto& m : j.members()) {
        if (!first) out += ',';
        first = false;
        escape(m.first, out);
        out += ':';
        dump_to(m.second, out);
      }
      out += '}';
      break;
    }
  }
}

Json from_node(JsonNode* n) {
  if (n == nullptr || JSON_NODE_HOLDS_NULL(n)) return Json();
  if (JSON_NODE_HOLDS_OBJECT(n)) {
    Json o = Json::object();
    JsonObject* obj = json_node_get_object(n);
    GList* members = json_object_get_members(obj);
    for (GList* m = members; m; m = m->next) {
      const char* k = static_cast<const char*>(m->data);
      o.set(k, from_node(json_object_get_member(obj, k)));
    }
    g_list_free(members);
    return o;
  }
  if (JSON_NODE_HOLDS_ARRAY(n)) {
    Json a = Json::array();
    JsonArray* arr = json_node_get_array(n);
    for (guint i = 0; i < json_array_get_length(arr); ++i) a.push(from_node(json_array_get_element(arr, i)));
    return a;
  }
  switch (json_node_get_value_type(n)) {
    case G_TYPE_BOOLEAN: return Json(json_node_get_boolean(n) != FALSE);
    case G_TYPE_INT64: return Json(static_cast<long long>(json_node_get_int(n)));
    case G_TYPE_DOUBLE: return Json(json_node_get_double(n));
    case G_TYPE_STRING: return Json(std::string(json_node_get_string(n)));
    default: return Json();
  }
}

}  // namespace

std::string Json::dump() const {
  std::string out;
  dump_to(*this, out);
  return out;
}

std::optional<Json> Json::parse(const std::string& text) {
  JsonParser* p = json_parser_new();
  std::optional<Json> r;
  if (json_parser_load_from_data(p, text.c_str(), static_cast<gssize>(text.size()), nullptr))
    r = from_node(json_parser_get_root(p));
  g_object_unref(p);
  return r;
}

}  // namespace rx
