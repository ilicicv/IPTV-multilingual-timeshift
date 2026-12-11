// Unit tests: CA control (ARCH-08): key form, repetitions not processed again.
#include <openssl/evp.h>

#include <vector>

#include "ca/ca_control.h"
#include "check.h"
#include "common/control_loop.h"
#include "common/log.h"

using namespace rx::ca;

static void key_form() {
  CHECK(CaControl::key_form_valid("Abcdefgh12345678"));
  CHECK(!CaControl::key_form_valid("Abcdefgh1234567"));
  CHECK(!CaControl::key_form_valid("Abcdefgh1234567-"));
  CHECK(!CaControl::key_form_valid("Abcdefgh123456\xc3\xa4"));
}

static void invalid_form_answers_without_argon2() {
  rx::ControlLoop loop;
  CaSdk sdk;
  rx::demux::LiveDemux demux;
  CaControl cac(loop, sdk, demux);
  std::string result;
  cac.submit_key("short", [&](const std::string& r) { result = r; });
  CHECK(result == "invalid_key_format");
}

static void repetition_not_passed_again() {
  std::vector<std::string> log;
  rx::log::set_sink([&](const std::string& l) { log.push_back(l); });
  rx::ControlLoop loop;
  CaSdk sdk;
  rx::demux::LiveDemux demux;
  CaControl cac(loop, sdk, demux);
  // Without a key every ECM gives CA_NO_KEY; an equal repetition is not passed again.
  const std::vector<std::uint8_t> ecm(57, 0x80);
  bool rep = true;
  CHECK(cac.on_ecm(ecm, 101, &rep) == EcmOutcome::no_key && !rep);
  CHECK(cac.on_ecm(ecm, 101, &rep) == EcmOutcome::no_key && rep);
  auto other = ecm;
  other[20] ^= 1;
  CHECK(cac.on_ecm(other, 101, &rep) == EcmOutcome::no_key && !rep);
  cac.clear_cw();
  CHECK(cac.on_ecm(other, 101, &rep) == EcmOutcome::no_key && !rep);
  rx::log::set_sink(nullptr);
  int processed = 0;
  for (const auto& l : log) processed += l.find("op=process_ecm") != std::string::npos;
  CHECK(processed == 3);
}

int main() {
  rx::log::set_sink(nullptr);
  RUN(key_form);
  RUN(invalid_form_answers_without_argon2);
  RUN(repetition_not_passed_again);
  return TEST_RESULT();
}
