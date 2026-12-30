// SPDX-License-Identifier: GPL-2.0-only
#include "helper-platform.h"
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <wchar.h>

int wmain(int argc, wchar_t **argv)
{
    if (_setmode(_fileno(stdout), _O_BINARY) < 0) return 5;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    char **args = calloc((size_t)argc + 1, sizeof(*args));
    if (!args) return 6;
    int result = 6;
    for (int i = 0; i < argc; ++i) {
        int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[i], -1, NULL, 0, NULL, NULL);
        if (!n || !(args[i] = malloc((size_t)n)) ||
            !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argv[i], -1, args[i], n, NULL, NULL))
            goto done;
    }
    result = pc98_helper_main(argc, args);
done:
    for (int i = 0; i < argc; ++i) free(args[i]);
    free(args);
    return result;
}
#else
int main(int argc, char **argv) { return pc98_helper_main(argc, argv); }
#endif
