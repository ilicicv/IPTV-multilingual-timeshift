// Minimal JSON value for the WebSocket API messages (ARCH-19): building,
// serialising (keys in insertion order) and parsing (json-glib).
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rx {

class Json {
 public:
  enum class Type { null, boolean, number, string, array, object };

  Json() = default;
  Json(std::nullptr_t) {}
  Json(bool b) : type_(Type::boolean), b_(b) {}
  Json(int v) : type_(Type::number), n_(v), integer_(true) {}
  Json(unsigned v) : type_(Type::number), n_(v), integer_(true) {}
  Json(long v) : type_(Type::number), n_(static_cast<double>(v)), integer_(true) {}
  Json(long long v) : type_(Type::number), n_(static_cast<double>(v)), integer_(true) {}
  Json(double v) : type_(Type::number), n_(v) {}
  Json(const char* s) : type_(Type::string), s_(s) {}
  Json(std::string s) : type_(Type::string), s_(std::move(s)) {}

  static Json array() {
    Json j;
    j.type_ = Type::array;
    return j;
  }
  static Json object() {
    Json j;
    j.type_ = Type::object;
    return j;
  }

  Json& set(const std::string& key, Json v);  // object; replaces an existing key
  Json& push(Json v);                         // array

  Type type() const { return type_; }
  bool is_null() const { return type_ == Type::null; }
  bool is_string() const { return type_ == Type::string; }
  bool is_number() const { return type_ == Type::number; }
  bool is_integer() const { return type_ == Type::number && integer_; }
  bool is_object() const { return type_ == Type::object; }
  bool is_array() const { return type_ == Type::array; }

  const Json* get(const std::string& key) const;  // object member or nullptr
  const std::string& str() const { return s_; }
  double num() const { return n_; }
  bool boolean() const { return b_; }
  const std::vector<Json>& items() const { return arr_; }
  const std::vector<std::pair<std::string, Json>>& members() const { return obj_; }

  std::string dump() const;
  static std::optional<Json> parse(const std::string& text);

 private:
  Type type_ = Type::null;
  bool b_ = false;
  double n_ = 0;
  bool integer_ = false;
  std::string s_;
  std::vector<Json> arr_;
  std::vector<std::pair<std::string, Json>> obj_;
  friend struct JsonAccess;
};

}  // namespace rx
