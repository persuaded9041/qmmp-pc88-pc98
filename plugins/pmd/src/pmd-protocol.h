// SPDX-License-Identifier: GPL-2.0-only
#pragma once

namespace pmd {
inline constexpr int sampleRate = 44100;
inline constexpr int channels = 2;
inline constexpr int bitsPerSample = 16;
inline constexpr int bytesPerFrame = channels * bitsPerSample / 8;
inline constexpr int maxDurationMs = 30 * 60 * 1000;
inline constexpr int minLoops = 1;
inline constexpr int maxLoops = 10;
inline constexpr int defaultLoops = 1;
inline constexpr int minFileSize = 27;
inline constexpr int maxFileSize = 65536; // Exclusive.

inline bool validHeader(unsigned char a, unsigned char b, unsigned char c)
{
    return a <= 0x0f && (b == 0x18 || b == 0x1a) && (c == 0 || c == 0xe6);
}
}
