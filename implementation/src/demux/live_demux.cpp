#include "demux/live_demux.h"

#include <algorithm>
#include <string>

#include "common/log.h"
#include "demux/crc32.h"

namespace rx::demux {
namespace {

constexpr std::uint8_t kSyncByte = 0x47;
// Long-form section: 3 header bytes + 5 extension bytes + 4 CRC bytes.
constexpr std::size_t kMinLongSection = 12;
// section_length is 12 bits; private sections may use up to 4093 (ISO/IEC 13818-1).
constexpr std::size_t kMaxSectionLength = 4093;

const char* table_name(std::uint8_t table_id) {
  switch (table_id) {
    case kTableIdPat: return "PAT";
    case kTableIdPmt: return "PMT";
    case kTableIdEcm: return "ECM";
    default: return "OTHER";
  }
}

// ARCH-29 section 3.1 "Section filter": CRC32, current_next_indicator = 1,
// section_number = last_section_number = 0 and the table_id of the filter.
bool section_valid(const std::vector<std::uint8_t>& s, std::uint8_t table_id) {
  if (s.size() < kMinLongSection) return false;
  if (s[0] != table_id) return false;
  if ((s[1] & 0x80) == 0) return false;          // section_syntax_indicator: long form with CRC
  if ((s[5] & 0x01) == 0) return false;          // current_next_indicator
  if (s[6] != 0 || s[7] != 0) return false;      // single section
  return crc32_mpeg2(s.data(), s.size()) == 0;   // CRC over the section incl. CRC_32 gives 0
}

}  // namespace

void LiveDemux::live_push(const std::uint8_t* data, std::size_t len, ArrivalTime arrival,
                          bool discont) {
  std::lock_guard<std::mutex> lock(mutex_);
  // Record channel first: the group exactly as received.
  if (record_cb_) record_cb_(data, len, arrival, discont);
  if (discont) {
    for (auto& f : filters_) {
      f.reset_assembly();
      f.last_cc = -1;
    }
    history_.clear();  // a replay must not join packets across a gap
  }
  // A group whose length is not a multiple of 188 is not described by the
  // DTV SDK API; only the whole packets are processed (the IP input delivers
  // 7 x 188 bytes only).
  for (std::size_t off = 0; off + kTsPacketSize <= len; off += kTsPacketSize) {
    const std::uint8_t* p = data + off;
    process_packet(p);
    if (p[0] == 0x47 && (p[3] & 0xC0) == 0) {  // scrambled media is never a section
      HistoryPacket h{arrival, {}};
      std::copy(p, p + kTsPacketSize, h.bytes.begin());
      history_.push_back(h);
      if (history_.size() > kHistoryPackets) history_.pop_front();
    }
  }
}

ChannelId LiveDemux::live_section_open(std::uint16_t pid, std::uint8_t table_id) {
  if (pid > 0x1FFF) return kInvalidChannel;
  std::lock_guard<std::mutex> lock(mutex_);
  Filter f;
  f.id = next_id_++;
  f.pid = pid;
  f.table_id = table_id;
  filters_.push_back(std::move(f));
  Filter& nf = filters_.back();
  const ChannelId id = nf.id;
  // Replay of the recent packets of this PID (DECISIONS.md D-39).
  const ArrivalTime since = std::chrono::steady_clock::now() - kHistoryWindow;
  for (const auto& h : history_) {
    const std::uint16_t hp = static_cast<std::uint16_t>(((h.bytes[1] & 0x1F) << 8) | h.bytes[2]);
    if (hp == pid && h.arrival >= since) process_packet(h.bytes.data(), &nf);
  }
  return id;
}

ChannelId LiveDemux::live_record_open(GroupCallback on_group) {
  std::lock_guard<std::mutex> lock(mutex_);
  record_id_ = next_id_++;
  record_cb_ = std::move(on_group);
  return record_id_;
}

Result LiveDemux::live_channel_close(ChannelId id) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (id != kInvalidChannel && id == record_id_) {
    record_id_ = kInvalidChannel;
    record_cb_ = nullptr;
  }
  filters_.erase(std::remove_if(filters_.begin(), filters_.end(),
                                [id](const Filter& f) { return f.id == id; }),
                 filters_.end());
  history_.clear();
  // Sections of the closed channel still in the queue are dropped (DECISIONS.md D-04).
  queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [id](const Section& s) { return s.channel == id; }),
               queue_.end());
  return Result::ok;
}

void LiveDemux::set_section_notify(std::function<void()> notify) {
  std::lock_guard<std::mutex> lock(mutex_);
  notify_ = std::move(notify);
}

std::optional<Section> LiveDemux::take_section() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (queue_.empty()) return std::nullopt;
  Section s = std::move(queue_.front());
  queue_.pop_front();
  return s;
}

void LiveDemux::process_packet(const std::uint8_t* p, Filter* only) {
  if (p[0] != kSyncByte) return;
  const std::uint16_t pid = static_cast<std::uint16_t>(((p[1] & 0x1F) << 8) | p[2]);
  const bool tei = (p[1] & 0x80) != 0;
  const bool pusi = (p[1] & 0x40) != 0;
  const unsigned scrambling = (p[3] >> 6) & 0x03;
  const unsigned afc = (p[3] >> 4) & 0x03;
  const int cc = p[3] & 0x0F;

  for (auto& f : filters_) {
    if (f.pid != pid || (only && &f != only)) continue;

    if (tei || scrambling != 0) {  // corrupt packet, or a scrambled packet on a PSI PID
      f.reset_assembly();
      f.last_cc = -1;
      continue;
    }
    if (afc == 0x0 || afc == 0x2) continue;  // no payload; CC does not advance

    if (f.last_cc >= 0) {
      if (cc == f.last_cc) continue;               // duplicate packet
      if (cc != ((f.last_cc + 1) & 0x0F)) f.reset_assembly();  // lost packet
    }
    f.last_cc = cc;

    std::size_t offset = 4;
    if (afc == 0x3) offset += 1 + static_cast<std::size_t>(p[4]);
    if (offset >= kTsPacketSize) {
      f.reset_assembly();
      continue;
    }
    feed_payload(f, p + offset, kTsPacketSize - offset, pusi);
  }
}

void LiveDemux::feed_payload(Filter& f, const std::uint8_t* d, std::size_t n, bool pusi) {
  if (!pusi) {
    if (f.assembling) append(f, d, n);
    return;  // a new section can only start in a packet with payload_unit_start_indicator
  }

  const std::size_t pointer = d[0];
  ++d;
  --n;
  if (pointer > n) {
    f.reset_assembly();
    return;
  }
  // Bytes before the pointer finish the previous section.
  if (f.assembling) {
    append(f, d, pointer);
    if (f.assembling) f.reset_assembly();  // still incomplete: discard
  }
  d += pointer;
  n -= pointer;

  // One or more sections start in this packet; 0xFF is stuffing.
  while (n > 0 && d[0] != 0xFF) {
    f.reset_assembly();
    f.assembling = true;
    const std::size_t used = append(f, d, n);
    d += used;
    n -= used;
    if (f.assembling) break;  // continues in the next packet
  }
}

std::size_t LiveDemux::append(Filter& f, const std::uint8_t* d, std::size_t n) {
  std::size_t used = 0;
  if (f.buf.size() < 3) {
    const std::size_t take = std::min(n, 3 - f.buf.size());
    f.buf.insert(f.buf.end(), d, d + take);
    used += take;
    if (f.buf.size() < 3) return used;
  }
  const std::size_t section_length = static_cast<std::size_t>(((f.buf[1] & 0x0F) << 8) | f.buf[2]);
  if (section_length > kMaxSectionLength) {
    f.reset_assembly();
    return n;  // the rest of this payload cannot be interpreted
  }
  const std::size_t total = 3 + section_length;
  const std::size_t take = std::min(n - used, total - f.buf.size());
  f.buf.insert(f.buf.end(), d + used, d + used + take);
  used += take;
  if (f.buf.size() == total) complete(f);
  return used;
}

void LiveDemux::complete(Filter& f) {
  if (section_valid(f.buf, f.table_id)) post(f);
  f.reset_assembly();
}

void LiveDemux::post(Filter& f) {
  const int version = (f.buf[5] >> 1) & 0x1F;

  // ARCH-28: DMX SECTION for the first valid section of a table, and for
  // every PMT with another version_number.
  bool log_it = !f.first_logged;
  if (f.table_id == kTableIdPmt) {
    if (f.last_pmt_version >= 0 && version != f.last_pmt_version) log_it = true;
    f.last_pmt_version = version;
  }
  f.first_logged = true;
  if (log_it) {
    rx::log::write("DMX", "SECTION",
                   {{"table", table_name(f.table_id)},
                    {"pid", rx::log::hex(f.pid)},
                    {"version", std::to_string(version)}});
  }

  if (queue_.size() >= kSectionQueueLimit) return;  // full: the newest is dropped
  queue_.push_back(Section{f.id, f.pid, f.table_id, f.buf});
  if (notify_) notify_();
}

}  // namespace rx::demux
