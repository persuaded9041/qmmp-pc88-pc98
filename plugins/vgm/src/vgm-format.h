// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <cstddef>
#include <cstdint>

namespace vgm {
inline constexpr uint32_t vgmRate = 44100;
inline constexpr int channels = 2, bitsPerSample = 16, bytesPerFrame = 4;
inline constexpr int defaultLoops = 1, minLoops = 1, maxLoops = 10;
inline constexpr int minGainDb = -24, maxGainDb = 24;
inline constexpr int maxDurationMs = 30 * 60 * 1000;
inline constexpr size_t maxFileSize = 128u * 1024 * 1024;

inline uint32_t le32(const unsigned char *p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

enum class Chip { None, OPN, OPNA };

// Recognize a single YM2203 or YM2608, not dual-chip flags.
inline Chip chipFromHeader(const unsigned char *p, size_t size)
{
    if (size < 0x48 || p[0]!='V' || p[1]!='g' || p[2]!='m' || p[3]!=' ') return Chip::None;
    const auto version = le32(p+8);
    const auto dataOffset = le32(p+0x34);
    if (version < 0x151 || version > 0x171 || dataOffset < 0x14) return Chip::None;
    const auto opn = le32(p+0x44);
    const auto opna = size >= 0x4c && dataOffset >= 0x18 ? le32(p+0x48) : 0;
    if (opn >= 2000000 && opn <= 5000000 && !opna) return Chip::OPN;
    if (opna >= 4000000 && opna <= 10000000 && !opn) return Chip::OPNA;
    return Chip::None;
}

inline uint64_t framesForTicks(uint64_t ticks, uint32_t rate)
{
    return ticks * rate / vgmRate;
}
inline int16_t tailSample(int16_t sample, uint64_t frame, uint64_t start, uint64_t end)
{
    if (frame < start) return sample;
    if (frame >= end || end-start <= 1) return 0;
    return int16_t(int64_t(sample) * int64_t(end-frame-1) / int64_t(end-start-1));
}
}
