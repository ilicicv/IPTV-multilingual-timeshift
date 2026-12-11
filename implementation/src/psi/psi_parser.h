// PSI parser, ARCH-07 (design/04-architecture.md, "How ARCH-07 parses the PAT
// and the PMT"). Requirements: FR-79, FR-80, FR-81, TR-05, TR-06, TR-08, TR-09.
//
// Input: one complete section as delivered by the software DEMUX (ARCH-13),
// already CRC-checked. The parser does not depend on the DEMUX; it only reads
// the section bytes. All functions run on the control thread and keep no state.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rx::psi {

// Outcome of parsing one section.
//   ok          - the section was understood;
//   discarded   - the section is not a usable PAT/PMT (wrong table_id, not a
//                 single section, other program_number, or a length that
//                 points beyond the section): discard it and wait for the next
//                 repetition (ARCH-07 "Robustness");
//   unexpected_pat, service_mismatch, unsupported_stream - TR-18 error codes.
enum class Status { ok, discarded, unexpected_pat, service_mismatch, unsupported_stream };

const char* to_string(Status s);

constexpr std::uint16_t kCaSystemId = 0xF123;   // TR-06
constexpr std::uint8_t kStreamTypeH264 = 0x1B;  // TR-05
constexpr std::uint8_t kStreamTypeAac = 0x0F;   // TR-05 (ADTS)
constexpr std::uint8_t kTagCa = 0x09;
constexpr std::uint8_t kTagLanguage = 0x0A;
constexpr const char* kLanguageUnknown = "und";

struct PatResult {
  Status status = Status::discarded;
  std::uint16_t pmt_pid = 0;  // valid when status == ok
};

struct AudioStream {
  std::uint16_t pid = 0;
  std::string language;  // first ISO 639 code of tag 0x0A, or "und"
};

// "Service components" provided by ARCH-07.
struct ServiceComponents {
  std::uint16_t program_number = 0;
  std::uint8_t version_number = 0;     // of the PMT, stored at the start (FR-81)
  std::uint16_t pcr_pid = 0;
  std::uint16_t video_pid = 0;         // first stream_type 0x1B
  std::vector<AudioStream> audio;      // every stream_type 0x0F, in PMT order
  std::uint16_t ca_pid = 0;            // from the CA descriptor with CA_system_ID 0xF123
};

struct PmtResult {
  Status status = Status::discarded;
  ServiceComponents components;  // valid when status == ok
};

// PAT (PID 0x0000). `service_id` is that of the requested service (TR-09).
PatResult parse_pat(const std::vector<std::uint8_t>& section, std::uint16_t service_id);

// PMT (PMT PID from the PAT). `program_number` is the one of the PAT.
PmtResult parse_pmt(const std::vector<std::uint8_t>& section, std::uint16_t program_number);

// Later PMT repetitions while the service plays (ARCH-07 "Later repetitions",
// FR-81): only the version_number is compared; the components found at the
// start are kept by the caller and never replaced.
//   valid   - the section is a usable PMT of `program_number`;
//   changed - its version_number differs from `last_version`, which is then
//             updated, so one change is reported once.
// The log record of the change is DMX SECTION (ARCH-28), written by the DEMUX.
struct PmtRepetition {
  bool valid = false;
  bool changed = false;
};
PmtRepetition check_pmt_repetition(const std::vector<std::uint8_t>& section,
                                   std::uint16_t program_number, std::uint8_t& last_version);

}  // namespace rx::psi
