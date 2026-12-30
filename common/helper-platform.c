// SPDX-License-Identifier: GPL-2.0-only
#include "helper-platform.h"
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wchar.h>

static wchar_t *wide(const char *text)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (!n) return NULL;
    wchar_t *out = malloc((size_t)n * sizeof(*out));
    if (out && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, out, n)) {
        free(out); return NULL;
    }
    return out;
}

FILE *pc98_fopen(const char *path, const char *mode)
{
    wchar_t *p = wide(path), *m = wide(mode);
    FILE *f = p && m ? _wfopen(p, m) : NULL;
    free(p); free(m);
    return f;
}
#else
#include <iconv.h>
FILE *pc98_fopen(const char *path, const char *mode) { return fopen(path, mode); }
#endif

char *pc98_cp932_to_utf8(const char *text, size_t length)
{
    if (length > (SIZE_MAX - 8) / 4) return NULL;
    char *out = calloc(length * 4 + 8, 1);
    if (!out) return NULL;
    char *dest = out;
#ifdef _WIN32
    for (size_t i = 0; i < length;) {
        int n = IsDBCSLeadByteEx(932, (unsigned char)text[i]) && i+1 < length ? 2 : 1;
        wchar_t value[2];
        int chars = MultiByteToWideChar(932, MB_ERR_INVALID_CHARS, text+i, n, value, 2);
        int bytes = chars ? WideCharToMultiByte(CP_UTF8, 0, value, chars, dest, 4, NULL, NULL) : 0;
        if (bytes) { dest += bytes; i += (size_t)n; }
        else { *dest++ = '?'; ++i; }
    }
#else
    iconv_t cd = iconv_open("UTF-8", "CP932");
    if (cd == (iconv_t)-1) { free(out); return NULL; }
    char *in = (char *)text;
    size_t left = length, available = length * 4 + 7;
    while (left && available) {
        if (iconv(cd, &in, &left, &dest, &available) != (size_t)-1) break;
        if (errno != EILSEQ && errno != EINVAL) break;
        ++in; --left; *dest++ = '?'; --available;
    }
    iconv_close(cd);
#endif
    *dest = 0;
    return out;
}
