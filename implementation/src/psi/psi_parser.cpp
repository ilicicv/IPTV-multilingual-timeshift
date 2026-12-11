#include "psi/psi_parser.h"

#include <cstddef>

namespace rx::psi {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint8_t kTableIdPat = 0x00;
constexpr std::uint8_t kTableIdPmt = 0x02;
constexpr std::size_t kCrcSize = 4;

std::uint16_t u16(const Bytes& s, std::size_t i) {
  return static_cast<std::uint16_t>((s[i] << 8) | s[i + 1]);
}
std::uint16_t pid13(const Bytes& s, std::size_t i) {
  return static_cast<std::uint16_t>(((s[i] & 0x1F) << 8) | s[i + 1]);
}
std::size_t len12(const Bytes& s, std::size_t i) {
  return static_cast<std::size_t>(((s[i] & 0x0F) << 8) | s[i + 1]);
}

// Common header checks of ARCH-07 step 1: table_id, long form, section_length
// equal to the delivered bytes, single section.
bool header_ok(const Bytes& s, std::uint8_t table_id, std::size_t min_size) {
  if (s.size() < min_size) return false;
  if (s[0] != table_id) return false;
  if ((s[1] & 0x80) == 0) return false;
  if (3 + len12(s, 1) != s.size()) return false;
  return s[6] == 0 && s[7] == 0;
}

}  // namespace

const char* to_string(Status s) {
  switch (s) {
    case Status::ok: return "ok";
    case Status::discarded: return "discarded";
    case Status::unexpected_pat: return "unexpected_pat";
    case Status::service_mismatch: return "service_mismatch";
    case Status::unsupported_stream: return "unsupported_stream";
  }
  return "?";
}

PatResult parse_pat(const Bytes& s, std::uint16_t service_id) {
  PatResult r;
  // 8 header bytes + CRC.
  if (!header_ok(s, kTableIdPat, 8 + kCrcSize)) return r;
  const std::size_t end = s.size() - kCrcSize;
  if ((end - 8) % 4 != 0) return r;  // a program entry would cross the CRC

  std::size_t programs = 0;
  std::uint16_t program_number = 0;
  std::uint16_t pmt_pid = 0;
  for (std::size_t i = 8; i < end; i += 4) {
    const std::uint16_t pn = u16(s, i);
    if (pn == 0) continue;  // network information, not a service
    ++programs;
    program_number = pn;
    pmt_pid = pid13(s, i + 2);
  }

  if (programs != 1) {
    r.status = Status::unexpected_pat;
  } else if (program_number != service_id) {
    r.status = Status::service_mismatch;
  } else {
    r.status = Status::ok;
    r.pmt_pid = pmt_pid;
  }
  return r;
}

PmtResult parse_pmt(const Bytes& s, std::uint16_t program_number) {
  PmtResult r;
  // 12 header bytes (up to program_info_length) + CRC.
  if (!header_ok(s, kTableIdPmt, 12 + kCrcSize)) return r;
  // A PMT whose program_number differs from the PAT is discarded and the
  // next one awaited; pat_pmt_timeout ends the wait (DECISIONS.md D-02).
  if (u16(s, 3) != program_number) return r;

  const std::size_t end = s.size() - kCrcSize;
  ServiceComponents c;
  c.program_number = program_number;
  c.version_number = static_cast<std::uint8_t>((s[5] >> 1) & 0x1F);
  c.pcr_pid = pid13(s, 8);

  // Program descriptors.
  const std::size_t info_end = 12 + len12(s, 10);
  if (info_end > end) return r;
  bool ca_found = false;
  for (std::size_t p = 12; p < info_end;) {
    if (p + 2 > info_end) return r;
    const std::uint8_t tag = s[p];
    const std::size_t len = s[p + 1];
    const std::size_t body = p + 2;
    if (body + len > info_end) return r;
    if (tag == kTagCa && !ca_found && len >= 4 && u16(s, body) == kCaSystemId) {
      c.ca_pid = pid13(s, body + 2);
      ca_found = true;
    }
    p = body + len;
  }

  // Elementary stream loop.
  bool video_found = false;
  for (std::size_t p = info_end; p < end;) {
    if (p + 5 > end) return r;
    const std::uint8_t stream_type = s[p];
    const std::uint16_t pid = pid13(s, p + 1);
    const std::size_t desc_begin = p + 5;
    const std::size_t desc_end = desc_begin + len12(s, p + 3);
    if (desc_end > end) return r;

    std::string language;
    for (std::size_t d = desc_begin; d < desc_end;) {
      if (d + 2 > desc_end) return r;
      const std::uint8_t tag = s[d];
      const std::size_t len = s[d + 1];
      if (d + 2 + len > desc_end) return r;
      if (tag == kTagLanguage && language.empty() && len >= 3) {
        // ISO 639-2 codes are three letters; any other bytes are treated as an
        // untagged stream ("und", DECISIONS.md D-05). Upper case is lowered.
        std::string code;
        for (int k = 0; k < 3; ++k) {
          const unsigned char ch = s[d + 2 + k];
          if (ch >= 'A' && ch <= 'Z') code += static_cast<char>(ch - 'A' + 'a');
          else if (ch >= 'a' && ch <= 'z') code += static_cast<char>(ch);
        }
        language = code.size() == 3 ? code : std::string(kLanguageUnknown);
      }
      d += 2 + len;
    }

    if (stream_type == kStreamTypeH264 && !video_found) {
      c.video_pid = pid;
      video_found = true;
    } else if (stream_type == kStreamTypeAac) {
      c.audio.push_back({pid, language.empty() ? kLanguageUnknown : language});
    }
    // Every other stream type is ignored (TR-05).
    p = desc_end;
  }

  if (!video_found || c.audio.empty() || !ca_found) {
    r.status = Status::unsupported_stream;
    return r;
  }
  r.status = Status::ok;
  r.components = std::move(c);
  return r;
}

PmtRepetition check_pmt_repetition(const Bytes& s, std::uint16_t program_number,
                                   std::uint8_t& last_version) {
  PmtRepetition r;
  if (!header_ok(s, kTableIdPmt, 12 + kCrcSize)) return r;
  if (u16(s, 3) != program_number) return r;
  r.valid = true;
  const auto version = static_cast<std::uint8_t>((s[5] >> 1) & 0x1F);
  if (version != last_version) {
    r.changed = true;
    last_version = version;
  }
  return r;
}

}  // namespace rx::psi
