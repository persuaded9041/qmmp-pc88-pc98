// SPDX-License-Identifier: GPL-2.0-only
#include "fmp-playback.h"
int main(void)
{
    if (fmp_playback_end(55467, false) != 55467) return 1;
    if (fmp_playback_end(55467, true) != 55467 * 6) return 2;
    if (fmp_playback_end(FMP_MAX_FRAMES-1, true) != FMP_MAX_FRAMES) return 3;
    if (fmp_playback_end(FMP_MAX_FRAMES+1, false) != FMP_MAX_FRAMES) return 4;
    if (fmp_tail_sample(-1000, 9, 10, 15) != -1000 ||
        fmp_tail_sample(1000, 10, 10, 15) != 1000 ||
        fmp_tail_sample(1000, 12, 10, 15) != 500 ||
        fmp_tail_sample(-1000, 12, 10, 15) != -500 ||
        fmp_tail_sample(1000, 14, 10, 15) != 0 ||
        fmp_tail_sample(1000, 15, 10, 15) != 0 ||
        fmp_tail_sample(1000, 10, 10, 11) != 0) return 5;
    return 0;
}
