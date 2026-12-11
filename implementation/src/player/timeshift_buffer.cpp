#include "player/timeshift_buffer.h"

#include <algorithm>
#include <cstring>

namespace rx::player {
namespace {

std::uint16_t pid_of(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(((p[1] & 0x1F) << 8) | p[2]);
}

// random_access_indicator: adaptation field present with length >= 1 and flag 0x40.
bool is_rap(const std::uint8_t* p) {
  const unsigned afc = (p[3] >> 4) & 0x03;
  return (afc == 0x2 || afc == 0x3) && p[4] >= 1 && (p[5] & 0x40) != 0;
}

}  // namespace

RamTimeshiftBuffer::RamTimeshiftBuffer(BufferLimits limits, std::uint16_t video_pid)
    : limits_(limits), video_pid_(video_pid) {}

std::uint8_t* RamTimeshiftBuffer::packet_ptr_locked(Position pos) {
  const Position rel = pos - chunk_base_;
  return chunks_[rel / kChunkPackets].get() + (rel % kChunkPackets) * kTsPacketSize;
}

void RamTimeshiftBuffer::append(const std::uint8_t* data, std::size_t len, Time arrival,
                                bool discont) {
  const std::size_t count = len / kTsPacketSize;  // whole packets only
  if (count == 0) return;

  std::lock_guard<std::mutex> lock(mutex_);
  Group g;
  g.first = end_;
  g.count = static_cast<std::uint32_t>(count);
  g.arrival = arrival;
  g.loss = discont;
  g.reconnect = pending_reconnect_;
  pending_reconnect_ = false;

  for (std::size_t i = 0; i < count; ++i) {
    const Position pos = end_ + i;
    if (pos - chunk_base_ >= chunks_.size() * kChunkPackets) {
      chunks_.push_back(Chunk(new std::uint8_t[kChunkPackets * kTsPacketSize]));
    }
    const std::uint8_t* src = data + i * kTsPacketSize;
    std::memcpy(packet_ptr_locked(pos), src, kTsPacketSize);
    // ARCH-11 says "every packet with random_access_indicator = 1"; only the
    // video PID is indexed, since a jump must start on a picture (FR-36) and
    // muxers also set the flag on audio (DECISIONS.md D-13).
    if (src[0] == 0x47 && pid_of(src) == video_pid_ && is_rap(src)) raps_.push_back({pos, arrival});
  }
  end_ += count;
  groups_.push_back(g);
  drop_oldest_locked();
}

void RamTimeshiftBuffer::drop_oldest_locked() {
  const auto max_age = std::chrono::seconds(limits_.duration_s);
  while (groups_.size() > 1) {
    const Group& front = groups_.front();
    const bool too_old = groups_.back().arrival - front.arrival > max_age;
    const bool too_big = (end_ - oldest_) * kTsPacketSize > limits_.max_bytes;
    if (!too_old && !too_big) break;
    oldest_ = front.first + front.count;
    groups_.pop_front();
  }
  while (!raps_.empty() && raps_.front().pos < oldest_) raps_.pop_front();
  while (!chunks_.empty() && oldest_ - chunk_base_ >= kChunkPackets) {
    chunks_.pop_front();
    chunk_base_ += kChunkPackets;
  }
}

void RamTimeshiftBuffer::mark_reconnect() {
  std::lock_guard<std::mutex> lock(mutex_);
  pending_reconnect_ = true;
}

std::size_t RamTimeshiftBuffer::group_index_locked(Position pos) const {
  if (groups_.empty() || pos < oldest_ || pos >= end_) return groups_.size();
  auto it = std::upper_bound(groups_.begin(), groups_.end(), pos,
                             [](Position p, const Group& g) { return p < g.first; });
  return static_cast<std::size_t>(std::distance(groups_.begin(), it)) - 1;
}

ReadResult RamTimeshiftBuffer::read(Position pos) {
  ReadResult r;
  std::lock_guard<std::mutex> lock(mutex_);
  if (pos < oldest_) {
    r.status = ReadResult::Status::overwritten;
    r.next = pos;
    return r;
  }
  if (pos >= end_) {
    r.status = ReadResult::Status::end;
    r.next = pos;
    return r;
  }
  const Group& g = groups_[group_index_locked(pos)];
  const Position stop = g.first + g.count;
  r.status = ReadResult::Status::ok;
  r.arrival = g.arrival;
  // Markers stand before the first packet of their group.
  r.loss = g.loss && pos == g.first;
  r.reconnect = g.reconnect && pos == g.first;
  r.data.resize(static_cast<std::size_t>(stop - pos) * kTsPacketSize);
  for (Position p = pos; p < stop; ++p)
    std::memcpy(r.data.data() + (p - pos) * kTsPacketSize, packet_ptr_locked(p), kTsPacketSize);
  r.next = stop;
  return r;
}

bool RamTimeshiftBuffer::empty() {
  std::lock_guard<std::mutex> lock(mutex_);
  return groups_.empty();
}

Position RamTimeshiftBuffer::oldest() {
  std::lock_guard<std::mutex> lock(mutex_);
  return oldest_;
}

Position RamTimeshiftBuffer::end() {
  std::lock_guard<std::mutex> lock(mutex_);
  return end_;
}

std::optional<Time> RamTimeshiftBuffer::oldest_time() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (groups_.empty()) return std::nullopt;
  return groups_.front().arrival;
}

std::optional<Time> RamTimeshiftBuffer::newest_time() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (groups_.empty()) return std::nullopt;
  return groups_.back().arrival;
}

std::optional<Time> RamTimeshiftBuffer::time_of(Position pos) {
  std::lock_guard<std::mutex> lock(mutex_);
  const std::size_t i = group_index_locked(pos);
  if (i >= groups_.size()) return std::nullopt;
  return groups_[i].arrival;
}

std::optional<Position> RamTimeshiftBuffer::rap_at_or_before(Time t) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = std::upper_bound(raps_.begin(), raps_.end(), t,
                             [](Time v, const Rap& r) { return v < r.arrival; });
  if (it == raps_.begin()) return std::nullopt;
  return std::prev(it)->pos;
}

std::optional<Position> RamTimeshiftBuffer::oldest_rap() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (raps_.empty()) return std::nullopt;
  return raps_.front().pos;
}

std::optional<Position> RamTimeshiftBuffer::newest_rap() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (raps_.empty()) return std::nullopt;
  return raps_.back().pos;
}

std::optional<Time> RamTimeshiftBuffer::rap_time(Position rap) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = std::lower_bound(raps_.begin(), raps_.end(), rap,
                             [](const Rap& r, Position p) { return r.pos < p; });
  if (it == raps_.end() || it->pos != rap) return std::nullopt;
  return it->arrival;
}

std::optional<double> RamTimeshiftBuffer::offset_s(Position earlier, Position later) {
  std::lock_guard<std::mutex> lock(mutex_);
  const std::size_t a = group_index_locked(earlier);
  // `later` may be end(): use the newest group.
  std::size_t b = later >= end_ && !groups_.empty() ? groups_.size() - 1 : group_index_locked(later);
  if (a >= groups_.size() || b >= groups_.size()) return std::nullopt;
  return std::chrono::duration<double>(groups_[b].arrival - groups_[a].arrival).count();
}

std::uint64_t RamTimeshiftBuffer::stored_bytes() {
  std::lock_guard<std::mutex> lock(mutex_);
  return (end_ - oldest_) * kTsPacketSize;
}

std::vector<std::uint8_t> RamTimeshiftBuffer::copy_range(Position from, Position to) {
  std::lock_guard<std::mutex> lock(mutex_);
  from = std::max(from, oldest_);
  to = std::min(to, end_);
  std::vector<std::uint8_t> out;
  if (from >= to) return out;
  out.resize(static_cast<std::size_t>(to - from) * kTsPacketSize);
  for (Position p = from; p < to; ++p)
    std::memcpy(out.data() + (p - from) * kTsPacketSize, packet_ptr_locked(p), kTsPacketSize);
  return out;
}

}  // namespace rx::player
