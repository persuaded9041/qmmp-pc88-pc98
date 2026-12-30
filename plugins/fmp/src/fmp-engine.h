// SPDX-License-Identifier: GPL-2.0-only
#ifndef QMMP_FMP_ENGINE_H
#define QMMP_FMP_ENGINE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
struct FmpEngine;
struct FmpTiming {
    uint64_t frames;
    uint64_t loop_frames;
    bool limited;
    unsigned target_loop;
};
struct FmpEngine *fmp_engine_open(const char *path, const char *rom_dir, bool render);
bool fmp_engine_timing(struct FmpEngine *engine, unsigned loops, struct FmpTiming *result);
void fmp_engine_watch_loop(struct FmpEngine *engine, unsigned target_loop);
bool fmp_engine_loop_frame(const struct FmpEngine *engine, uint64_t *frame);
void fmp_engine_render(struct FmpEngine *engine, int16_t *samples, unsigned frames);
const char *fmp_engine_text(struct FmpEngine *engine, size_t *length);
void fmp_engine_close(struct FmpEngine *engine);
#endif
