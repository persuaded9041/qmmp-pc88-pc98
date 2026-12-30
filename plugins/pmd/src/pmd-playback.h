// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "pmd-protocol.h"
#include <algorithm>
#include <cstdint>

namespace pmd {
inline constexpr int64_t fadeTailFrames = int64_t(sampleRate) * 5;
inline constexpr int64_t maxFrames = int64_t(maxDurationMs) * sampleRate / 1000;

struct PlaybackTiming
{
    int64_t totalFrames = 0;
    int64_t loopStartFrame = 0;
    int targetLoop = 0;
};

inline PlaybackTiming playbackTiming(int32_t first, int32_t loop, int64_t firstFrames,
                              int64_t loopFrames, long loops)
{
    PlaybackTiming timing;
    const auto originalMs = std::clamp<int64_t>(
        int64_t(first) + int64_t(loop) * (loops - 1), 1, maxDurationMs);
    timing.totalFrames = originalMs * sampleRate / 1000;

    // A positive millisecond loop alone is not sufficient: the driver may
    // report a synthetic duration when its timing scan reaches a safety limit.
    if (loop > 0 && firstFrames >= 0 && loopFrames > 0) {
        timing.loopStartFrame = firstFrames + loopFrames * (loops - 1);
        if (timing.loopStartFrame < maxFrames) {
            timing.targetLoop = int(loops);
            timing.totalFrames = std::min(maxFrames, timing.loopStartFrame + fadeTailFrames);
        }
    }
    return timing;
}

inline int16_t tailSample(int16_t sample, int64_t frame, int64_t start, int64_t end)
{
    if (frame < start) return sample;
    if (frame >= end) return 0;
    const auto remaining = end - frame - 1;
    const auto divisor = std::max<int64_t>(1, end - start - 1);
    return int16_t(int64_t(sample) * remaining / divisor);
}
}
