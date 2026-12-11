// Unit test: MPEG-2 CRC32 used by the section filters (TR-08).
#include <cstring>

#include "check.h"
#include "demux/crc32.h"
#include "ts_builder.h"

using rx::demux::crc32_mpeg2;

static void check_value() {
  // CRC-32/MPEG-2 check value of "123456789".
  const char* s = "123456789";
  CHECK(crc32_mpeg2(reinterpret_cast<const std::uint8_t*>(s), std::strlen(s)) == 0x0376E6E7u);
}

static void section_with_crc_gives_zero() {
  const auto sec = tsb::pat({{101, 0x100}});
  CHECK(crc32_mpeg2(sec.data(), sec.size()) == 0);
}

int main() {
  RUN(check_value);
  RUN(section_with_crc_gives_zero);
  return TEST_RESULT();
}
