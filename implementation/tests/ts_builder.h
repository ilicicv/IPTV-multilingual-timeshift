// Test data builders: PSI sections and TS packets, as the simulated headend
// sends them (design/api/headend-interface.md: one section per table, valid
// CRC32, CA descriptor 0xF123 at program level).
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "demux/crc32.h"

namespace tsb {

using Bytes = std::vector<std::uint8_t>;

// Long-form section with CRC_32. `ext_id` = transport_stream_id / program_number.
inline Bytes section(std::uint8_t table_id, std::uint16_t ext_id, std::uint8_t version,
                     const Bytes& body, bool current_next = true, std::uint8_t section_number = 0,
                     std::uint8_t last_section_number = 0) {
  const std::size_t section_length = 5 + body.size() + 4;
  Bytes s;
  s.push_back(table_id);
  s.push_back(static_cast<std::uint8_t>(0xB0 | ((section_length >> 8) & 0x0F)));
  s.push_back(static_cast<std::uint8_t>(section_length & 0xFF));
  s.push_back(static_cast<std::uint8_t>(ext_id >> 8));
  s.push_back(static_cast<std::uint8_t>(ext_id & 0xFF));
  s.push_back(static_cast<std::uint8_t>(0xC0 | ((version & 0x1F) << 1) | (current_next ? 1 : 0)));
  s.push_back(section_number);
  s.push_back(last_section_number);
  s.insert(s.end(), body.begin(), body.end());
  const std::uint32_t crc = rx::demux::crc32_mpeg2(s.data(), s.size());
  for (int sh = 24; sh >= 0; sh -= 8) s.push_back(static_cast<std::uint8_t>(crc >> sh));
  return s;
}

inline Bytes pat(const std::vector<std::pair<std::uint16_t, std::uint16_t>>& programs,
                 std::uint8_t version = 0, std::uint16_t tsid = 1) {
  Bytes body;
  for (const auto& [pn, pid] : programs) {
    body.push_back(static_cast<std::uint8_t>(pn >> 8));
    body.push_back(static_cast<std::uint8_t>(pn & 0xFF));
    body.push_back(static_cast<std::uint8_t>(0xE0 | (pid >> 8)));
    body.push_back(static_cast<std::uint8_t>(pid & 0xFF));
  }
  return section(0x00, tsid, version, body);
}

inline Bytes descriptor(std::uint8_t tag, const Bytes& payload) {
  Bytes d{tag, static_cast<std::uint8_t>(payload.size())};
  d.insert(d.end(), payload.begin(), payload.end());
  return d;
}

inline Bytes ca_descriptor(std::uint16_t ca_system_id, std::uint16_t ca_pid) {
  return descriptor(0x09, {static_cast<std::uint8_t>(ca_system_id >> 8),
                           static_cast<std::uint8_t>(ca_system_id & 0xFF),
                           static_cast<std::uint8_t>(0xE0 | (ca_pid >> 8)),
                           static_cast<std::uint8_t>(ca_pid & 0xFF)});
}

inline Bytes language_descriptor(const std::string& code) {
  return descriptor(0x0A, {static_cast<std::uint8_t>(code[0]), static_cast<std::uint8_t>(code[1]),
                           static_cast<std::uint8_t>(code[2]), 0x00});
}

struct Es {
  std::uint8_t stream_type;
  std::uint16_t pid;
  Bytes descriptors;
};

inline Bytes pmt(std::uint16_t program_number, std::uint8_t version, std::uint16_t pcr_pid,
                 const Bytes& program_descriptors, const std::vector<Es>& streams) {
  Bytes body;
  body.push_back(static_cast<std::uint8_t>(0xE0 | (pcr_pid >> 8)));
  body.push_back(static_cast<std::uint8_t>(pcr_pid & 0xFF));
  body.push_back(static_cast<std::uint8_t>(0xF0 | (program_descriptors.size() >> 8)));
  body.push_back(static_cast<std::uint8_t>(program_descriptors.size() & 0xFF));
  body.insert(body.end(), program_descriptors.begin(), program_descriptors.end());
  for (const auto& es : streams) {
    body.push_back(es.stream_type);
    body.push_back(static_cast<std::uint8_t>(0xE0 | (es.pid >> 8)));
    body.push_back(static_cast<std::uint8_t>(es.pid & 0xFF));
    body.push_back(static_cast<std::uint8_t>(0xF0 | (es.descriptors.size() >> 8)));
    body.push_back(static_cast<std::uint8_t>(es.descriptors.size() & 0xFF));
    body.insert(body.end(), es.descriptors.begin(), es.descriptors.end());
  }
  return section(0x02, program_number, version, body);
}

// Service S1 of the test environment (07-test-spec.md section 1): service_id
// 101, audio eng PID 257 and srp PID 258. Video, PMT, PCR and ECM PIDs are
// test values (the documents do not fix them).
constexpr std::uint16_t kS1ServiceId = 101;
constexpr std::uint16_t kS1PmtPid = 0x0100;
constexpr std::uint16_t kS1VideoPid = 0x0200;
constexpr std::uint16_t kS1EngPid = 257;
constexpr std::uint16_t kS1SrpPid = 258;
constexpr std::uint16_t kS1EcmPid = 0x0300;

inline Bytes s1_pmt(std::uint8_t version = 0) {
  return pmt(kS1ServiceId, version, kS1VideoPid, ca_descriptor(0xF123, kS1EcmPid),
             {{0x1B, kS1VideoPid, {}},
              {0x0F, kS1EngPid, language_descriptor("eng")},
              {0x0F, kS1SrpPid, language_descriptor("srp")}});
}

// Splits one section into TS packets on `pid` (pointer_field 0, 0xFF stuffing).
// `cc` is the continuity counter of the first packet and is advanced.
inline Bytes packetize(std::uint16_t pid, const Bytes& sec, std::uint8_t& cc) {
  Bytes out;
  std::size_t pos = 0;
  bool first = true;
  while (pos < sec.size() || first) {
    Bytes p(188, 0xFF);
    p[0] = 0x47;
    p[1] = static_cast<std::uint8_t>((first ? 0x40 : 0x00) | ((pid >> 8) & 0x1F));
    p[2] = static_cast<std::uint8_t>(pid & 0xFF);
    p[3] = static_cast<std::uint8_t>(0x10 | (cc & 0x0F));
    cc = static_cast<std::uint8_t>((cc + 1) & 0x0F);
    std::size_t i = 4;
    if (first) p[i++] = 0x00;  // pointer_field
    const std::size_t take = std::min(sec.size() - pos, p.size() - i);
    std::copy(sec.begin() + static_cast<long>(pos), sec.begin() + static_cast<long>(pos + take),
              p.begin() + static_cast<long>(i));
    pos += take;
    first = false;
    out.insert(out.end(), p.begin(), p.end());
  }
  return out;
}

// One TS packet with only payload bytes `payload` (no PUSI); padded with 0xFF.
inline Bytes raw_packet(std::uint16_t pid, bool pusi, std::uint8_t cc, const Bytes& payload) {
  Bytes p(188, 0xFF);
  p[0] = 0x47;
  p[1] = static_cast<std::uint8_t>((pusi ? 0x40 : 0x00) | ((pid >> 8) & 0x1F));
  p[2] = static_cast<std::uint8_t>(pid & 0xFF);
  p[3] = static_cast<std::uint8_t>(0x10 | (cc & 0x0F));
  std::copy(payload.begin(), payload.end(), p.begin() + 4);
  return p;
}

}  // namespace tsb
