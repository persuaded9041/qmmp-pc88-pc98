// SPDX-License-Identifier: GPL-2.0-only
#include "pmd-playback.h"

int main()
{
    using namespace pmd;
    const auto plain = playbackTiming(7000, 0, 0, 0, 3);
    if (plain.totalFrames != 7 * sampleRate || plain.targetLoop != 0) return 1;
    const auto looping = playbackTiming(7000, 6000, 7 * sampleRate, 6 * sampleRate, 1);
    if (looping.loopStartFrame != 7 * sampleRate ||
        looping.totalFrames != 12 * sampleRate || looping.targetLoop != 1) return 2;
    const auto twice = playbackTiming(7000, 6000, 7 * sampleRate, 6 * sampleRate, 2);
    if (twice.loopStartFrame != 13 * sampleRate ||
        twice.totalFrames != 18 * sampleRate || twice.targetLoop != 2) return 3;
    const auto unknown = playbackTiming(7000, 7000, 0, 0, 1);
    if (unknown.totalFrames != 7 * sampleRate || unknown.targetLoop != 0) return 4;
    const auto limited = playbackTiming(maxDurationMs - 1000, 1000, maxFrames - sampleRate, sampleRate, 1);
    if (limited.totalFrames != maxFrames || limited.targetLoop != 1) return 5;
    const auto limitedBeforeLoop = playbackTiming(maxDurationMs, 1000, maxFrames, sampleRate, 2);
    if (limitedBeforeLoop.totalFrames != maxFrames || limitedBeforeLoop.targetLoop != 0) return 6;
    if (tailSample(-1000, 9, 10, 15) != -1000 ||
        tailSample(1000, 10, 10, 15) != 1000 ||
        tailSample(1000, 12, 10, 15) != 500 ||
        tailSample(-1000, 12, 10, 15) != -500 ||
        tailSample(1000, 14, 10, 15) != 0 ||
        tailSample(1000, 15, 10, 15) != 0 ||
        tailSample(1000, 10, 10, 11) != 0) return 7;
    return 0;
}
