// Unit tests: JSON value of the WebSocket messages (ARCH-19 message format).
#include "check.h"
#include "common/json.h"

using rx::Json;

static void build_and_dump() {
  Json p = Json::object();
  p.set("success", false).set("error_code", "invalid_state").set("n", 3).set("x", 0.5).set("none", nullptr);
  Json a = Json::array();
  a.push(1).push("t\"q");
  p.set("a", a);
  CHECK(p.dump() == R"({"success":false,"error_code":"invalid_state","n":3,"x":0.500,"none":null,"a":[1,"t\"q"]})");
  p.set("n", 4);  // replaces, keeps the order
  CHECK(p.dump().find(R"("n":4,"x")") != std::string::npos);
}

static void parse() {
  const auto j = Json::parse(R"({"id":"c-1","type":"service.digit","payload":{"digit":7,"f":1.5,"b":true}})");
  CHECK(j && j->is_object());
  const Json* pl = j->get("payload");
  CHECK(pl && pl->get("digit")->is_integer() && pl->get("digit")->num() == 7);
  CHECK(!pl->get("f")->is_integer());
  CHECK(pl->get("b")->boolean());
  CHECK(j->get("id")->str() == "c-1");
  CHECK(!j->get("missing"));
  CHECK(!Json::parse("{bad"));
}

int main() {
  RUN(build_and_dump);
  RUN(parse);
  return TEST_RESULT();
}
