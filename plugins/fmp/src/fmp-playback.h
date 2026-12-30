// SPDX-License-Identifier: GPL-2.0-only
#ifndef QMMP_FMP_PLAYBACK_H
#define QMMP_FMP_PLAYBACK_H
#include <stdbool.h>
#include <stdint.h>

enum { FMP_TAIL_FRAMES = 55467 * 5, FMP_MAX_FRAMES = 55467 * 1800 };

static inline uint64_t fmp_playback_end(uint64_t main_frames, bool looping)
{
    if (main_frames >= FMP_MAX_FRAMES) return FMP_MAX_FRAMES;
    if (!looping) return main_frames;
    return FMP_MAX_FRAMES - main_frames < FMP_TAIL_FRAMES
        ? FMP_MAX_FRAMES : main_frames + FMP_TAIL_FRAMES;
}

static inline int16_t fmp_tail_sample(int16_t sample, uint64_t frame,
                                      uint64_t start, uint64_t end)
{
    if (frame < start) return sample;
    if (frame >= end) return 0;
    uint64_t length = end - start;
    if (length <= 1) return 0;
    return (int16_t)((int64_t)sample * (int64_t)(end-frame-1) / (int64_t)(length-1));
}
#endif
