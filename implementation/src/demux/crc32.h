// MPEG-2 CRC32 (ISO/IEC 13818-1 Annex A): polynomial 0x04C11DB7,
// initial value 0xFFFFFFFF, no reflection, no final XOR.
#pragma once

#include <cstddef>
#include <cstdint>

namespace rx::demux {

std::uint32_t crc32_mpeg2(const std::uint8_t* data, std::size_t len);

}  // namespace rx::demux
