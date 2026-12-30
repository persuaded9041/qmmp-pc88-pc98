// SPDX-License-Identifier: GPL-2.0-only
#define _POSIX_C_SOURCE 200809L
#include "fmp-engine.h"
#include "fmdriver/fmdriver_fmp.h"
#include "fmdriver/ppz8.h"
#include "libopna/opna.h"
#include "libopna/opnatimer.h"
#include "helper-platform.h"
#ifndef _WIN32
#include <dirent.h>
#include <strings.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { RATE = 55467, RAM_BYTES = 262144, MAX_BANK = 64 * 1024 * 1024 };
struct FmpEngine {
    struct driver_fmp driver;
    struct fmdriver_work work;
    struct ppz8 ppz8;
    struct opna opna;
    struct opna_timer timer;
    uint8_t ram[RAM_BYTES];
    uint8_t *music;
    size_t music_size;
    char *text;
    size_t text_size;
    int16_t *ppz_data;
    unsigned dummy_timerb;
    unsigned dummy_regs[512];
    bool render;
    uint64_t rendered_frames;
    uint64_t loop_frame;
    unsigned target_loop;
    bool loop_reached;
};

static uint8_t *read_file(const char *path, size_t maximum, size_t *size)
{
    FILE *f = pc98_fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *data = NULL;
    if (fseek(f, 0, SEEK_END)) goto end;
    long len = ftell(f);
    if (len <= 0 || (unsigned long)len > maximum || fseek(f, 0, SEEK_SET)) goto end;
    data = malloc((size_t)len);
    if (!data) goto end;
    if (fread(data, 1, (size_t)len, f) != (size_t)len) {
        free(data); data = NULL; goto end;
    }
    *size = (size_t)len;
end:
    fclose(f);
    return data;
}

static char *join(const char *directory, const char *name)
{
    size_t a = strlen(directory), b = strlen(name);
    char *p = malloc(a+b+2);
    if (p) snprintf(p, a+b+2, "%s/%s", directory, name);
    return p;
}

static size_t bounded_length(const char *text, size_t max)
{
    size_t n = 0;
    while (n < max && text[n]) ++n;
    return n;
}
static char *copy_string(const char *text, size_t n)
{
    char *out = malloc(n+1);
    if (out) { memcpy(out, text, n); out[n] = 0; }
    return out;
}

static char *directory_of(const char *path)
{
    const char *slash = strrchr(path, '/');
#ifdef _WIN32
    const char *backslash = strrchr(path, '\\');
    if (backslash && (!slash || backslash > slash)) slash = backslash;
#endif
    if (!slash) return copy_string(".", 1);
    if (slash == path) return copy_string("/", 1);
    return copy_string(path, (size_t)(slash-path));
}

static uint8_t *read_bank(const char *path, const char *bank, const char *extension, size_t *size)
{
    char name[16] = {0};
    size_t n = bounded_length(bank, 8);
    while (n && bank[n-1] == ' ') --n;
    if (!n) return NULL;
    for (size_t i = 0; i < n; ++i)
        if (bank[i] == '/' || bank[i] == '\\' || bank[i] == ':') return NULL;
    snprintf(name, sizeof(name), "%.*s.%s", (int)n, bank, extension);
    char *directory = directory_of(path);
    if (!directory) return NULL;
#ifdef _WIN32
    char *utf8 = pc98_cp932_to_utf8(name, strlen(name));
    char *full = utf8 ? join(directory, utf8) : NULL;
    free(utf8);
#else
    char *full = join(directory, name);
#endif
    uint8_t *data = full ? read_file(full, MAX_BANK, size) : NULL;
    free(full);
#ifndef _WIN32
    if (!data) {
        DIR *d = opendir(directory);
        if (d) {
            struct dirent *entry;
            while ((entry = readdir(d))) {
                if (strcasecmp(entry->d_name, name)) continue;
                full = join(directory, entry->d_name);
                if (full) data = read_file(full, MAX_BANK, size);
                free(full);
                if (data) break;
            }
            closedir(d);
        }
    }
#endif
    free(directory);
    return data;
}

static void dummy_write(struct fmdriver_work *work, unsigned addr, unsigned value)
{
    struct FmpEngine *engine = work->opna;
    if (addr < 512) engine->dummy_regs[addr] = value & 255;
    if (addr == 0x26) engine->dummy_timerb = value & 255;
}
static unsigned dummy_read(struct fmdriver_work *work, unsigned addr)
{
    struct FmpEngine *engine = work->opna;
    return addr < 16 ? engine->dummy_regs[addr] : 0xff;
}
static uint8_t dummy_status(struct fmdriver_work *work, bool a1)
{
    (void)work; (void)a1; return 2;
}

static void render_write(struct fmdriver_work *work, unsigned addr, unsigned value)
{
    opna_timer_writereg(work->opna, addr, value);
}
static unsigned render_read(struct fmdriver_work *work, unsigned addr)
{
    struct opna_timer *timer = work->opna;
    return opna_readreg(timer->opna, addr);
}
static uint8_t render_status(struct fmdriver_work *work, bool a1)
{
    uint8_t status = opna_timer_status(work->opna);
    return a1 ? status : status & 0x83;
}
static void interrupt_callback(void *ptr)
{
    struct FmpEngine *engine = ptr;
    struct fmdriver_work *work = &engine->work;
    unsigned previous = work->loop_cnt;
    work->driver_opna_interrupt(work);
    if (!engine->loop_reached && engine->target_loop &&
        previous < engine->target_loop && work->loop_cnt >= engine->target_loop &&
        work->loop_cnt != 255 && work->playing && !engine->driver.status.stopped) {
        engine->loop_frame = engine->rendered_frames;
        engine->loop_reached = true;
    }
}
static void mix_callback(void *ptr, int16_t *buf, unsigned frames)
{
    struct FmpEngine *engine = ptr;
    ppz8_mix(&engine->ppz8, buf, frames);
    // The timer invokes the interrupt after mixing each segment.
    engine->rendered_frames += frames;
}

static void load_banks(struct FmpEngine *e, const char *path)
{
    size_t size = 0;
    if (e->driver.pvi_name[0] && e->driver.pvi_name[0] != ' ') {
        uint8_t *data = read_bank(path, e->driver.pvi_name, "PVI", &size);
        bool ok = data && size >= 0x210 && !memcmp(data, "PVI", 3) &&
                  fmp_adpcm_load(&e->work, data, size);
        fprintf(stderr, "FMP ADPCM %s: %.8s\n", ok ? "loaded" : "missing/invalid", e->driver.pvi_name);
        free(data);
        e->work.pcmerror[0] = !ok;
    }
    if (e->driver.ppz_name[0] && e->driver.ppz_name[0] != ' ') {
        bool pzi = false;
        uint8_t *data = read_bank(path, e->driver.ppz_name, "PVI", &size);
        if (!data) { data = read_bank(path, e->driver.ppz_name, "PZI", &size); pzi = true; }
        uint32_t samples = data ? (pzi ? ppz8_pzi_decodebuf_samples(size) : ppz8_pvi_decodebuf_samples(size)) : 0;
        if (samples) e->ppz_data = calloc(samples, sizeof(*e->ppz_data));
        bool ok = e->ppz_data && (pzi ? ppz8_pzi_load(&e->ppz8, 0, data, size, e->ppz_data)
                                     : ppz8_pvi_load(&e->ppz8, 0, data, size, e->ppz_data));
        fprintf(stderr, "FMP PPZ8 %s: %.8s\n", ok ? "loaded" : "missing/invalid", e->driver.ppz_name);
        free(data);
        e->work.pcmerror[1] = !ok;
    }
}

struct FmpEngine *fmp_engine_open(const char *path, const char *rom_dir, bool render)
{
    struct FmpEngine *e = calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->render = render;
    e->music = read_file(path, 65535, &e->music_size);
    if (!e->music || e->music_size < 28) goto error;
    unsigned offset = e->music[0] | (e->music[1] << 8);
    if (offset + 4 > e->music_size || offset < 28 || memcmp(e->music+offset, "FMC", 3)) goto error;
    const unsigned ver = e->music[offset+3];
    const unsigned minimum = ver <= 0x29 ? 0x1c : ver <= 0x49 ? 0x32 : 0x60;
    if (ver > 0x69 || offset < minimum || !fmp_load(&e->driver, e->music, e->music_size)) goto error;
    size_t remaining = e->music_size - offset - 4;
    const char *start = (const char *)e->music + offset + 4;
    e->text_size = bounded_length(start, remaining);
    e->text = copy_string(start, e->text_size);
    if (!e->text) goto error;
    ppz8_init(&e->ppz8, RATE, 0xa000);
    ppz8_set_interpolation(&e->ppz8, PPZ8_INTERP_SINC);
    e->work.ppz8 = &e->ppz8;
    e->work.ppz8_functbl = &ppz8_functbl;
    if (render) {
        opna_reset(&e->opna);
        opna_adpcm_set_ram_256k(&e->opna.adpcm, e->ram);
        char *rom = join(rom_dir, "ym2608_adpcm_rom.bin");
        size_t size = 0;
        uint8_t *data = rom ? read_file(rom, OPNA_ROM_SIZE, &size) : NULL;
        if (data && size == OPNA_ROM_SIZE) {
            opna_drum_set_rom(&e->opna.drum, data);
            fprintf(stderr, "FMP OPNA rhythm ROM loaded\n");
        } else {
            fprintf(stderr, "FMP OPNA rhythm ROM absent (hardware drums silent)\n");
        }
        free(data); free(rom);
        opna_timer_reset(&e->timer, &e->opna);
        e->work.opna = &e->timer;
        e->work.opna_writereg = render_write;
        e->work.opna_readreg = render_read;
        e->work.opna_status = render_status;
        opna_timer_set_int_callback(&e->timer, interrupt_callback, e);
        opna_timer_set_mix_callback(&e->timer, mix_callback, e);
    } else {
        e->work.opna = e;
        e->work.opna_writereg = dummy_write;
        e->work.opna_readreg = dummy_read;
        e->work.opna_status = dummy_status;
    }
    fmp_init(&e->work, &e->driver);
    if (render) load_banks(e, path);
    return e;
error:
    fmp_engine_close(e); return NULL;
}

bool fmp_engine_timing(struct FmpEngine *e, unsigned loops, struct FmpTiming *result)
{
    if (!e || e->render || !loops) return false;
    uint64_t frames = 0, first = 0, second = 0, requested = 0;
    unsigned seen = 0;
    const uint64_t max_frames = (uint64_t)RATE * 1800;
    // Timer B advances sixteen output frames per tick. The driver writes
    // the next reload value, including any tempo changes, on every interrupt.
    while (frames < max_frames) {
        frames += (256 - e->dummy_timerb) * 16;
        e->work.driver_opna_interrupt(&e->work);
        if (!e->work.playing || e->driver.status.stopped || e->work.loop_cnt == 255) {
            if (!requested || !second) requested = frames;
            break;
        }
        if (e->work.loop_cnt > seen) {
            seen = e->work.loop_cnt;
            if (seen == 1) first = frames;
            if (seen == 2) second = frames;
            if (seen == loops) requested = frames;
            if (seen >= loops && seen >= 2) break;
        }
    }
    result->limited = !requested;
    if (!requested) requested = frames < max_frames ? frames : max_frames;
    result->frames = requested > max_frames ? max_frames : requested;
    result->loop_frames = second > first && first ? second-first : 0;
    result->target_loop = result->loop_frames && seen >= loops &&
                          requested < max_frames ? loops : 0;
    return result->frames > 0;
}
void fmp_engine_watch_loop(struct FmpEngine *e, unsigned target_loop)
{
    e->target_loop = target_loop;
    e->loop_reached = false;
}
bool fmp_engine_loop_frame(const struct FmpEngine *e, uint64_t *frame)
{
    if (!e->loop_reached) return false;
    *frame = e->loop_frame;
    return true;
}
void fmp_engine_render(struct FmpEngine *e, int16_t *samples, unsigned frames)
{
    memset(samples, 0, (size_t)frames * 2 * sizeof(*samples));
    opna_timer_mix(&e->timer, samples, frames);
}
const char *fmp_engine_text(struct FmpEngine *e, size_t *length)
{
    *length = e->text_size;
    return e->text;
}
void fmp_engine_close(struct FmpEngine *e)
{
    if (!e) return;
    free(e->music); free(e->text); free(e->ppz_data); free(e);
}
