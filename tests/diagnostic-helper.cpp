// SPDX-License-Identifier: GPL-2.0-only
// Test-only protocol double: deterministic non-musical PCM.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char **argv)
{
#ifdef _WIN32
    if (_setmode(_fileno(stdout), _O_BINARY) < 0) return 5;
#endif
    if (argc != 6) return 2;
    if (!std::strcmp(argv[1], "info")) {
        return std::printf("2000\n0\nDiagnostic\nTest artist\n\nTest memo\n") < 0 ? 5 : 0;
    }
    if (std::strcmp(argv[1], "play")) return 2;
    const int rate = std::string(argv[2]).ends_with(".m2") ? 44100 : 55467;
    for (int start = 0; start < rate*2; start += 1024) {
        const int count = rate*2-start < 1024 ? rate*2-start : 1024;
        for (int i = 0; i < count; ++i) {
            const int16_t value = int16_t(i%1000-500);
            const int16_t frame[2] = {value, value};
            if (std::fwrite(frame, sizeof frame, 1, stdout) != 1) return 5;
        }
    }
    return std::fflush(stdout) != 0 ? 5 : 0;
}
