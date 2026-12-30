// SPDX-License-Identifier: GPL-2.0-only
#include "pcm-process.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <unistd.h>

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

    char temp[] = "/tmp/qmmp-pc88-pc98-test-XXXXXX";
    check(::mkdtemp(temp) != nullptr, "mkdtemp failed");
    const auto executable = std::filesystem::absolute(argv[0]).string();
    pc98::PcmProcess pcm;
    check(pcm.start(executable, {"--producer"}, temp, true), "start failed");
    check(std::filesystem::is_empty(temp), "cache file is visible");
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
    check(!pcm.start("/no/such/qmmp-pc88-pc98-helper", {}, temp, false), "missing helper accepted");
    check(std::filesystem::is_empty(temp), "cache left on disk");
    std::filesystem::remove(temp);
    return 0;
}
