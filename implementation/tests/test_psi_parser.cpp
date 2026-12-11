// Unit tests: PSI parser (ARCH-07). Unit-level counterparts of T-79, T-80 and
// T-81 (design/07-test-spec.md) and of TR-05, TR-06, TR-09.
#include "check.h"
#include "psi/psi_parser.h"
#include "ts_builder.h"

using namespace rx::psi;
using tsb::Bytes;
using tsb::Es;

// --- PAT (FR-79, TR-09) ---

static void pat_ok() {
  const auto r = parse_pat(tsb::pat({{101, 0x100}}), 101);
  CHECK(r.status == Status::ok);
  CHECK(r.pmt_pid == 0x100);
}

static void pat_network_entry_is_skipped() {
  const auto r = parse_pat(tsb::pat({{0, 0x10}, {101, 0x100}}), 101);
  CHECK(r.status == Status::ok);
  CHECK(r.pmt_pid == 0x100);
}

static void pat_two_programs_is_unexpected_pat() {  // T-79 run 1
  CHECK(parse_pat(tsb::pat({{101, 0x100}, {102, 0x101}}), 101).status == Status::unexpected_pat);
}

static void pat_no_program_is_unexpected_pat() {
  CHECK(parse_pat(tsb::pat({}), 101).status == Status::unexpected_pat);
  CHECK(parse_pat(tsb::pat({{0, 0x10}}), 101).status == Status::unexpected_pat);
}

static void pat_wrong_program_number_is_service_mismatch() {  // T-79 run 2
  CHECK(parse_pat(tsb::pat({{999, 0x100}}), 101).status == Status::service_mismatch);
}

static void pat_malformed_is_discarded() {
  CHECK(parse_pat(tsb::section(0x02, 1, 0, {0, 101, 0xE1, 0}), 101).status == Status::discarded);
  // Program loop not a multiple of 4 bytes.
  CHECK(parse_pat(tsb::section(0x00, 1, 0, {0, 101, 0xE1}), 101).status == Status::discarded);
  // Not a single section.
  CHECK(parse_pat(tsb::section(0x00, 1, 0, {0, 101, 0xE1, 0}, true, 0, 1), 101).status ==
        Status::discarded);
  // Truncated: section_length points beyond the bytes.
  Bytes s = tsb::pat({{101, 0x100}});
  s.pop_back();
  CHECK(parse_pat(s, 101).status == Status::discarded);
  CHECK(parse_pat({}, 101).status == Status::discarded);
}

// --- PMT (FR-80, TR-05, TR-06) ---

static void pmt_s1_components() {
  const auto r = parse_pmt(tsb::s1_pmt(3), tsb::kS1ServiceId);
  CHECK(r.status == Status::ok);
  const auto& c = r.components;
  CHECK(c.program_number == 101);
  CHECK(c.version_number == 3);
  CHECK(c.pcr_pid == tsb::kS1VideoPid);
  CHECK(c.video_pid == tsb::kS1VideoPid);
  CHECK(c.ca_pid == tsb::kS1EcmPid);
  CHECK(c.audio.size() == 2);
  if (c.audio.size() == 2) {
    CHECK(c.audio[0].pid == 257 && c.audio[0].language == "eng");
    CHECK(c.audio[1].pid == 258 && c.audio[1].language == "srp");
  }
}

static void pmt_language_code_normalised() {  // DECISIONS.md D-05
  const auto r = parse_pmt(tsb::pmt(103, 0, 0x200, tsb::ca_descriptor(0xF123, 0x300),
                                    {{0x1B, 0x200, {}},
                                     {0x0F, 0x201, tsb::language_descriptor("ENG")},
                                     {0x0F, 0x202, tsb::language_descriptor("e1\x01")}}),
                           103);
  CHECK(r.status == Status::ok && r.components.audio.size() == 2);
  if (r.components.audio.size() == 2) {
    CHECK(r.components.audio[0].language == "eng");
    CHECK(r.components.audio[1].language == "und");
  }
}

static void pmt_audio_without_language_is_und() {  // S3, FR-49 "Unknown"
  const auto r = parse_pmt(tsb::pmt(103, 0, 0x200, tsb::ca_descriptor(0xF123, 0x300),
                                    {{0x1B, 0x200, {}}, {0x0F, 0x201, {}}}),
                           103);
  CHECK(r.status == Status::ok);
  CHECK(r.components.audio.size() == 1 && r.components.audio[0].language == "und");
}

static void pmt_first_video_other_streams_ignored() {  // TR-05
  const Bytes other_desc = tsb::descriptor(0x52, {0x01});
  const auto r = parse_pmt(
      tsb::pmt(101, 0, 0x200, tsb::ca_descriptor(0xF123, 0x300),
               {{0x06, 0x400, other_desc},                     // private data: ignored
                {0x1B, 0x200, other_desc},                     // first video
                {0x1B, 0x210, {}},                             // second video: ignored
                {0x03, 0x401, tsb::language_descriptor("deu")},  // MPEG audio: ignored
                {0x0F, 0x201, Bytes(other_desc.begin(), other_desc.end())}}),
      101);
  CHECK(r.status == Status::ok);
  CHECK(r.components.video_pid == 0x200);
  CHECK(r.components.audio.size() == 1);
  CHECK(r.components.audio.size() == 1 && r.components.audio[0].pid == 0x201);
}

static void pmt_language_descriptor_among_others() {
  Bytes descs = tsb::descriptor(0x52, {0x01});
  const Bytes lang = tsb::language_descriptor("srp");
  descs.insert(descs.end(), lang.begin(), lang.end());
  const auto r = parse_pmt(tsb::pmt(101, 0, 0x200, tsb::ca_descriptor(0xF123, 0x300),
                                    {{0x1B, 0x200, {}}, {0x0F, 0x201, descs}}),
                           101);
  CHECK(r.status == Status::ok);
  CHECK(r.components.audio.size() == 1 && r.components.audio[0].language == "srp");
}

static void pmt_ca_descriptor_among_others() {
  Bytes prog = tsb::descriptor(0x05, {'H', 'D', 'M', 'V'});
  const Bytes ca = tsb::ca_descriptor(0xF123, 0x321);
  prog.insert(prog.end(), ca.begin(), ca.end());
  const auto r = parse_pmt(tsb::pmt(101, 0, 0x200, prog, {{0x1B, 0x200, {}}, {0x0F, 0x201, {}}}), 101);
  CHECK(r.status == Status::ok);
  CHECK(r.components.ca_pid == 0x321);
}

static void pmt_without_video_is_unsupported() {  // T-80 run 1
  const auto r = parse_pmt(tsb::pmt(101, 0, 0x201, tsb::ca_descriptor(0xF123, 0x300),
                                    {{0x0F, 0x201, tsb::language_descriptor("eng")}}),
                           101);
  CHECK(r.status == Status::unsupported_stream);
}

static void pmt_without_audio_is_unsupported() {  // T-80 run 2
  const auto r = parse_pmt(
      tsb::pmt(101, 0, 0x200, tsb::ca_descriptor(0xF123, 0x300), {{0x1B, 0x200, {}}}), 101);
  CHECK(r.status == Status::unsupported_stream);
}

static void pmt_without_ca_descriptor_is_unsupported() {  // T-80 run 3
  const auto r = parse_pmt(tsb::pmt(101, 0, 0x200, {}, {{0x1B, 0x200, {}}, {0x0F, 0x201, {}}}), 101);
  CHECK(r.status == Status::unsupported_stream);
}

static void pmt_other_ca_system_is_unsupported() {  // T-80 run 4
  const auto r = parse_pmt(tsb::pmt(101, 0, 0x200, tsb::ca_descriptor(0x1234, 0x300),
                                    {{0x1B, 0x200, {}}, {0x0F, 0x201, {}}}),
                           101);
  CHECK(r.status == Status::unsupported_stream);
}

static void pmt_ca_descriptor_on_stream_level_is_not_enough() {  // TR-06: program level
  const auto r = parse_pmt(tsb::pmt(101, 0, 0x200, {},
                                    {{0x1B, 0x200, tsb::ca_descriptor(0xF123, 0x300)},
                                     {0x0F, 0x201, {}}}),
                           101);
  CHECK(r.status == Status::unsupported_stream);
}

static void pmt_malformed_is_discarded() {
  // Other program_number than the PAT.
  CHECK(parse_pmt(tsb::s1_pmt(), 102).status == Status::discarded);
  // Not a PMT.
  CHECK(parse_pmt(tsb::pat({{101, 0x100}}), 101).status == Status::discarded);

  // program_info_length beyond the section.
  Bytes s = tsb::s1_pmt();
  s[10] = 0xF3;
  s[11] = 0xFF;
  CHECK(parse_pmt(s, 101).status == Status::discarded);

  // ES_info_length beyond the section (first ES entry starts after the CA descriptor).
  Bytes e = tsb::s1_pmt();
  const std::size_t es0 = 12 + 6;  // program descriptors: one CA descriptor of 6 bytes
  e[es0 + 3] = 0xF3;
  e[es0 + 4] = 0xFF;
  CHECK(parse_pmt(e, 101).status == Status::discarded);

  // Descriptor length beyond its loop.
  Bytes dl = tsb::s1_pmt();
  dl[12 + 1] = 0x40;  // CA descriptor length 64 > program_info_length 6
  CHECK(parse_pmt(dl, 101).status == Status::discarded);
}

// --- Later repetitions (FR-81) ---

static void pmt_repetition_reports_version_change_once() {  // T-81, unit part
  const auto start = parse_pmt(tsb::s1_pmt(0), 101);
  CHECK(start.status == Status::ok);
  std::uint8_t last = start.components.version_number;

  auto r = check_pmt_repetition(tsb::s1_pmt(0), 101, last);
  CHECK(r.valid && !r.changed);

  // New version with an added audio stream.
  const Bytes v1 = tsb::pmt(101, 1, tsb::kS1VideoPid, tsb::ca_descriptor(0xF123, tsb::kS1EcmPid),
                            {{0x1B, tsb::kS1VideoPid, {}},
                             {0x0F, 257, tsb::language_descriptor("eng")},
                             {0x0F, 258, tsb::language_descriptor("srp")},
                             {0x0F, 259, tsb::language_descriptor("deu")}});
  r = check_pmt_repetition(v1, 101, last);
  CHECK(r.valid && r.changed);
  CHECK(last == 1);
  r = check_pmt_repetition(v1, 101, last);
  CHECK(r.valid && !r.changed);

  r = check_pmt_repetition(tsb::pat({{101, 0x100}}), 101, last);
  CHECK(!r.valid);
}

static void status_names_match_tr18() {
  CHECK(std::string(to_string(Status::unexpected_pat)) == "unexpected_pat");
  CHECK(std::string(to_string(Status::service_mismatch)) == "service_mismatch");
  CHECK(std::string(to_string(Status::unsupported_stream)) == "unsupported_stream");
}

int main() {
  RUN(pat_ok);
  RUN(pat_network_entry_is_skipped);
  RUN(pat_two_programs_is_unexpected_pat);
  RUN(pat_no_program_is_unexpected_pat);
  RUN(pat_wrong_program_number_is_service_mismatch);
  RUN(pat_malformed_is_discarded);
  RUN(pmt_s1_components);
  RUN(pmt_audio_without_language_is_und);
  RUN(pmt_language_code_normalised);
  RUN(pmt_first_video_other_streams_ignored);
  RUN(pmt_language_descriptor_among_others);
  RUN(pmt_ca_descriptor_among_others);
  RUN(pmt_without_video_is_unsupported);
  RUN(pmt_without_audio_is_unsupported);
  RUN(pmt_without_ca_descriptor_is_unsupported);
  RUN(pmt_other_ca_system_is_unsupported);
  RUN(pmt_ca_descriptor_on_stream_level_is_not_enough);
  RUN(pmt_malformed_is_discarded);
  RUN(pmt_repetition_reports_version_change_once);
  RUN(status_names_match_tr18);
  return TEST_RESULT();
}
