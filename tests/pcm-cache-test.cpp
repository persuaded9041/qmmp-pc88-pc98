// SPDX-License-Identifier: GPL-2.0-only
#include "pcm-process.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {
constexpr int chunk = 16384;
constexpr int length = 4 * chunk;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

unsigned char sample(int i) { return static_cast<unsigned char>((i * 13 + i / 251) % 256); }

int produce()
{
    std::array<unsigned char, chunk> data{};
    for (int base = 0; base < length; base += chunk) {
        for (int i = 0; i < chunk; ++i) data[i] = sample(base + i);
        if (std::fwrite(data.data(), 1, data.size(), stdout) != data.size() ||
            std::fflush(stdout) != 0) return 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    return 0;
}

void verify(pc98::PcmProcess &pcm, int offset)
{
    std::array<unsigned char, 4096> data{};
    check(pcm.seek(offset), "seek failed");
    check(pcm.read(data.data(), data.size()) == data.size(), "short read");
    for (int i = 0; i < int(data.size()); ++i)
        check(data[i] == sample(offset+i), "PCM mismatch");
}
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    check(_setmode(_fileno(stdout), _O_BINARY) >= 0, "binary stdout failed");
#endif
    if (argc > 1) {
        const std::string mode(argv[1]);
        if (mode == "--producer") return produce();
        if (mode == "--failed") return 7;
        if (mode == "--slow") {
            std::this_thread::sleep_for(std::chrono::seconds(60));
            return 0;
        }
        return 2;
    }

#ifdef _WIN32
    const auto tempRoot = std::filesystem::temp_directory_path();
    wchar_t file[MAX_PATH]{};
    check(GetTempFileNameW(tempRoot.c_str(), L"qmp", 0, file) != 0, "temporary name failed");
    check(DeleteFileW(file) && CreateDirectoryW(file, nullptr), "temporary directory failed");
    const auto encoded = std::filesystem::path(file).u8string();
    const std::string temp(reinterpret_cast<const char *>(encoded.data()), encoded.size());
#else
    char temp[] = "/tmp/qmmp-pc88-pc98-test-XXXXXX";
    check(::mkdtemp(temp) != nullptr, "mkdtemp failed");
#endif
    const auto executable = std::filesystem::absolute(argv[0]).string();
    pc98::PcmProcess pcm;
    check(pcm.start(executable, {"--producer"}, temp, true), "start failed");
#ifndef _WIN32
    check(std::filesystem::is_empty(std::filesystem::u8path(temp)), "cache file is visible");
#endif
    verify(pcm, 0);
    verify(pcm, 3 * chunk);
    verify(pcm, 4096);
    check(pcm.seek(length), "end seek failed");
    unsigned char frame[4]{};
    check(pcm.read(frame, sizeof frame) == 0, "missing EOF");
    verify(pcm, 0);
    verify(pcm, length - 4096);
    check(!pcm.seek(1) && !pcm.seek(-4), "invalid seek accepted");
    pcm.close();
    check(pcm.read(frame, sizeof frame) == -1, "closed read succeeded");
    check(pcm.start(executable, {"--failed"}, temp, true), "failure test launch failed");
    check(pcm.read(frame, sizeof frame) == -1, "child failure ignored");
    check(pcm.start(executable, {"--slow"}, temp, true), "slow launch failed");
    pcm.close();
    check(!pcm.start(std::filesystem::u8path(temp).string() + "/missing-helper.exe", {}, temp, false), "missing helper accepted");
    check(std::filesystem::is_empty(std::filesystem::u8path(temp)), "cache left on disk");
    std::filesystem::remove(std::filesystem::u8path(temp));
    return 0;
}
