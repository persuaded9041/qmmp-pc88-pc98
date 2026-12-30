// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <cstddef>
#include <cstdint>

namespace fmp {
inline constexpr int sampleRate = 55467;
inline constexpr int channels = 2;
inline constexpr int bitsPerSample = 16;
inline constexpr int bytesPerFrame = channels * bitsPerSample / 8;
inline constexpr int maxDurationMs = 30 * 60 * 1000;
inline constexpr int minLoops = 1;
inline constexpr int maxLoops = 10;
inline constexpr int defaultLoops = 1;
inline constexpr int minFileSize = 28;
inline constexpr int maxFileSize = 65536; // Exclusive.
inline bool validHeader(const unsigned char *data, std::size_t size)
{
    if (size < minFileSize || size >= maxFileSize) return false;
    const auto offset = std::size_t(data[0]) | (std::size_t(data[1]) << 8);
    if (offset < 2 || offset + 4 > size) return false;
    const auto version = data[offset + 3];
    const unsigned minimum = version <= 0x29 ? 0x1c : version <= 0x49 ? 0x32 : 0x60;
    return offset >= minimum && version <= 0x69 && data[offset] == 'F' &&
           data[offset+1] == 'M' && data[offset+2] == 'C';
}
}
