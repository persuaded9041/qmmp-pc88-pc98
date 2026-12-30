// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include "fmp-engine.h"
#include "fmp-playback.h"
#include <errno.h>
#include <iconv.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { RATE = 55467, BLOCK = 4096, MAX_MS = 1800000 };
static bool number(const char *text, long min, long max, long *result)
{
    char *end = NULL; errno = 0;
    long v = strtol(text, &end, 10);
    if (errno || end == text || *end || v < min || v > max) return false;
    *result = v; return true;
}

/* Strip display-only ANSI sequences and normalize CR/LF before converting
 * the original CP932 memo to UTF-8. Never guess missing author fields. */
static char *utf8_comment(const char *src, size_t length)
{
    char *clean = calloc(length+1, 1);
    char *out = calloc(length*4+8, 1);
    if (!clean || !out) { free(clean); free(out); return NULL; }
    size_t n = 0;
    for (size_t i = 0; i < length; ++i) {
        const unsigned char c = src[i];
        if (c == 27 && i+1 < length && src[i+1] == '[') {
            i += 2;
            while (i < length && !((unsigned char)src[i] >= 0x40 && (unsigned char)src[i] <= 0x7e)) ++i;
            continue;
        }
        if (c == '\r') {
            if (i+1 < length && src[i+1] == '\n') continue;
            clean[n++] = '\n';
        } else if (c == '\n' || c == '\t' || c >= 32) clean[n++] = (char)c;
    }
    iconv_t cd = iconv_open("UTF-8", "CP932");
    if (cd == (iconv_t)-1) { free(clean); free(out); return NULL; }
    char *in = clean, *dest = out;
    size_t left = n, available = length*4+7;
    while (left && available) {
        if (iconv(cd, &in, &left, &dest, &available) != (size_t)-1) break;
        if (errno != EILSEQ && errno != EINVAL) break;
        ++in; --left; *dest++ = '?'; --available;
    }
    *dest = '\0';
    iconv_close(cd); free(clean); return out;
}

static int print_info(struct FmpEngine *engine, const struct FmpTiming *timing)
{
    size_t length = 0;
    const char *raw = fmp_engine_text(engine, &length);
    char *memo = utf8_comment(raw, length);
    if (!memo) return 4;
    // First non-empty native memo line is the displayed title fallback.
    const char *start = memo;
    while (*start == ' ' || *start == '\t' || *start == '\n') ++start;
    const char *end = strchr(start, '\n');
    if (!end) end = start+strlen(start);
    while (end > start && (end[-1]==' ' || end[-1]=='\t')) --end;
    uint64_t ms = (fmp_playback_end(timing->frames, timing->target_loop) * 1000 + RATE - 1) / RATE;
    uint64_t loop_ms = timing->loop_frames * 1000 / RATE;
    int ok = printf("%llu\n%llu\n%.*s\n\n\n%s\n",
                    (unsigned long long)ms, (unsigned long long)loop_ms,
                    (int)(end-start), start, memo);
    free(memo);
    return ok < 0 || fflush(stdout) ? 5 : 0;
}

int main(int argc, char **argv)
{
    long loops, offset;
    if (argc != 6 || (strcmp(argv[1],"info") && strcmp(argv[1],"play")) ||
        !number(argv[3], 1, 10, &loops) || !number(argv[5], 0, MAX_MS, &offset)) return 2;
    bool info = !strcmp(argv[1],"info");
    struct FmpEngine *probe = fmp_engine_open(argv[2], argv[4], false);
    if (!probe) return 3;
    struct FmpTiming timing = {0};
    if (!fmp_engine_timing(probe, (unsigned)loops, &timing)) { fmp_engine_close(probe); return 4; }
    if (timing.limited) fprintf(stderr, "FMP duration reached safety limit\n");
    if (info) {
        int status = print_info(probe, &timing);
        fmp_engine_close(probe); return status;
    }
    fmp_engine_close(probe);
    struct FmpEngine *engine = fmp_engine_open(argv[2], argv[4], true);
    if (!engine) return 3;
    uint64_t end = fmp_playback_end(timing.frames, timing.target_loop);
    uint64_t skip = (uint64_t)offset * RATE / 1000;
    if (skip > end) skip = end;
    uint64_t pos = 0, fade_start = 0;
    bool fading = false;
    int16_t pcm[BLOCK*2];
    fmp_engine_watch_loop(engine, timing.target_loop);

    int status = 0;
    if (skip < end) while (pos < end) {
        unsigned n = end-pos < BLOCK ? (unsigned)(end-pos) : BLOCK;
        fmp_engine_render(engine, pcm, n);
        if (!fading && fmp_engine_loop_frame(engine, &fade_start)) {
            fading = true;
            end = fmp_playback_end(fade_start, true);
        }
        unsigned valid = end-pos < n ? (unsigned)(end-pos) : n;
        unsigned first = skip > pos ? (skip-pos < valid ? (unsigned)(skip-pos) : valid) : 0;
        if (fading) {
            for (unsigned i=first; i<valid; ++i)
                for (unsigned c=0; c<2; ++c)
                    pcm[i*2+c] = fmp_tail_sample(pcm[i*2+c], pos+i, fade_start, end);
        }
        if (valid > first &&
            fwrite(pcm+first*2, sizeof(int16_t)*2, valid-first, stdout) != valid-first) {
            status=5; break;
        }
        pos += valid;
    }
    if (fflush(stdout)) status=5;
    fmp_engine_close(engine);
    return status;
}
