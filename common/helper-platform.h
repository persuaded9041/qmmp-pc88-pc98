// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <stddef.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Helpers receive UTF-8 paths, including on Windows. */
FILE *pc98_fopen(const char *path, const char *mode);
/* Caller owns the result and releases it with free(). */
char *pc98_cp932_to_utf8(const char *text, size_t length);
int pc98_helper_main(int argc, char **argv);
#ifdef __cplusplus
}
#endif
