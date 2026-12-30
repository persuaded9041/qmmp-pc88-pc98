// SPDX-License-Identifier: GPL-2.0-only
#include "native-metadata.h"
#include "pmd-protocol.h"
#include "pmd-playback.h"
#include "helper-platform.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
#include <filesystem>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

#include "pmdwincore.h"
#undef min
#undef max

namespace {
using namespace pmd;

constexpr int blockFrames = 4096;
constexpr int seekLeadInMs = 1000;
constexpr int fastSeekThresholdMs = 1500;

enum ExitCode {
    Success = 0,
    InvalidArguments = 2,
    EngineInitFailed = 3,
    DecodeFailed = 4,
    OutputFailed = 5
};

struct FileCloser
{
    void operator()(FILE *file) const { std::fclose(file); }
};

struct Request
{
    std::string mode;
    std::string file;
    std::string romDirectory;
    long loops = 0;
    long offset = 0;
};

bool looksPmd(const std::string &path)
{
    std::ifstream file(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    if (length < minFileSize || length >= maxFileSize)
        return false;
    file.seekg(0);
    unsigned char header[3] {};
    file.read(reinterpret_cast<char *>(header), 3);
    return file && validHeader(header[0], header[1], header[2]);
}

bool parseNumber(const char *text, long lower, long upper, long &result)
{
    char *end = nullptr;
    errno = 0;
    const long value = std::strtol(text, &end, 10);
    if (errno || !end || *end || end == text || value < lower || value > upper)
        return false;
    result = value;
    return true;
}

bool parseRequest(int argc, char **argv, Request &request)
{
    if (argc != 6)
        return false;

    request.mode = argv[1];
    request.file = argv[2];
    request.romDirectory = argv[4];
    return (request.mode == "info" || request.mode == "play") &&
           parseNumber(argv[3], minLoops, maxLoops, request.loops) &&
           parseNumber(argv[5], 0, maxDurationMs, request.offset) &&
           request.file.size() < _MAX_PATH - 4 &&
           request.romDirectory.size() < _MAX_PATH - 4 &&
           looksPmd(request.file);
}

std::vector<TCHAR> mutableCString(const std::string &text)
{
#ifdef _WIN32
    const auto path = std::filesystem::u8path(text).make_preferred().wstring();
    std::vector<TCHAR> result(path.begin(), path.end());
#else
    std::vector<TCHAR> result(text.begin(), text.end());
#endif
    result.push_back(0);
    return result;
}

int writeMetadata(FILE *output, const std::string &path, int64_t total, int32_t loop)
{
    std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
    if (!file)
        return DecodeFailed;

    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
    const auto metadata = readNativeMetadata(bytes);

    // Protocol: duration, loop duration, title, composer, arranger, then memo lines.
    if (std::fprintf(output, "%lld\n%d\n%s\n%s\n%s\n",
                     static_cast<long long>(total), loop, metadata.title.c_str(),
                     metadata.composer.c_str(), metadata.arranger.c_str()) < 0)
        return OutputFailed;

    for (const auto &memo : metadata.memos)
        if (std::fprintf(output, "%s\n", memo.c_str()) < 0)
            return OutputFailed;

    return std::fflush(output) == 0 ? Success : OutputFailed;
}

int renderAudio(FILE *output, PMDWIN &engine, TCHAR *path, const PlaybackTiming &timing,
                int64_t offset)
{
    const int result = engine.music_load(path);
    // FM/SSG playback is possible even if an optional sample bank is unavailable.
    if (result != PMDWIN_OK &&
        !(result >= ERR_OPEN_PPC_FILE && result <= WARNING_PPZ2_ALREADY_LOAD))
        return DecodeFailed;
    if (result != PMDWIN_OK)
        std::cerr << "PMDWin sample-bank status " << result << '\n';

    engine.setrhythmwithssgeffect(true);
    engine.setppsuse(true);
    engine.music_start();

    int64_t endFrame = timing.totalFrames;
    const int64_t skipFrames = std::min(endFrame, offset * sampleRate / 1000);
    const int64_t targetMs = std::min<int64_t>(offset, (endFrame * 1000 + sampleRate - 1) / sampleRate);
    if (skipFrames >= endFrame) {
        engine.music_stop();
        return std::fflush(output) == 0 ? Success : OutputFailed;
    }
    std::array<int16_t, blockFrames * channels> samples {};
    int64_t position = 0;
    int64_t fadeStart = -1;

    // Advance PMD timers, then synthesize a short lead-in to restore chip state.
    // For seeks into the tail, start the lead-in before the final loop boundary
    // so the renderer can observe it instead of estimating the fade position.
    if (targetMs > fastSeekThresholdMs) {
        auto leadIn = targetMs - seekLeadInMs;
        if (timing.targetLoop)
            leadIn = std::min(leadIn, std::max<int64_t>(0,
                timing.loopStartFrame * 1000 / sampleRate - seekLeadInMs));
        if (leadIn > 0) {
            if (timing.targetLoop) {
                int64_t skipped = 0;
                engine.setpos_frames(int32_t(leadIn), &skipped);
                if (engine.getloopcount() >= timing.targetLoop || skipped > skipFrames) {
                    // The loop boundary must be observed even if a timing estimate
                    // was inaccurate; a restart preserves correct fade placement.
                    engine.music_start();
                } else {
                    position = skipped;
                }
            } else {
                engine.setpos(int32_t(leadIn));
                position = std::clamp<int64_t>(
                    int64_t(engine.getpos()) * sampleRate / 1000, 0, skipFrames);
            }
        }
    }

    while (position < endFrame) {
        const int count = int(std::min<int64_t>(blockFrames, endFrame - position));
        int32_t loopOffset = -1;
        engine.getpcmdata_loop(samples.data(), count, timing.targetLoop, &loopOffset);
        if (fadeStart < 0 && loopOffset >= 0) {
            fadeStart = position + loopOffset;
            endFrame = std::min(maxFrames, fadeStart + fadeTailFrames);
        }

        const int valid = int(std::min<int64_t>(count, endFrame - position));
        const int first = int(std::clamp<int64_t>(skipFrames - position, 0, valid));
        if (fadeStart >= 0) {
            for (int i = first; i < valid; ++i) {
                const auto frame = position + i;
                if (frame < fadeStart) continue;
                // The first tail frame is full volume and the final one is silent.
                for (int channel = 0; channel < channels; ++channel) {
                    auto &sample = samples[i * channels + channel];
                    sample = tailSample(sample, frame, fadeStart, endFrame);
                }
            }
        }
        if (valid > first &&
            std::fwrite(samples.data() + first * channels, sizeof(int16_t) * channels,
                        valid - first, output) != size_t(valid - first))
            return OutputFailed;

        position += valid;
    }

    engine.music_stop();
    return std::fflush(output) == 0 ? Success : OutputFailed;
}
}

int pc98_helper_main(int argc, char **argv)
{
    Request request;
    if (!parseRequest(argc, argv, request))
        return InvalidArguments;

    // PMDWin writes diagnostics to stdout. Reserve the original stdout for the protocol.
#ifdef _WIN32
    const int outputFd = _dup(_fileno(stdout));
    if (outputFd < 0) return OutputFailed;
    if (_dup2(_fileno(stderr), _fileno(stdout)) < 0) {
        _close(outputFd);
        return OutputFailed;
    }
    if (_setmode(outputFd, _O_BINARY) < 0) {
        _close(outputFd);
        return OutputFailed;
    }
    FILE *stream = _fdopen(outputFd, "wb");
    if (!stream) { _close(outputFd); return OutputFailed; }
#else
    const int outputFd = dup(STDOUT_FILENO);
    if (outputFd < 0)
        return OutputFailed;
    if (dup2(STDERR_FILENO, STDOUT_FILENO) < 0) {
        close(outputFd);
        return OutputFailed;
    }
    FILE *stream = fdopen(outputFd, "wb");
    if (!stream) {
        close(outputFd);
        return OutputFailed;
    }
#endif
    std::unique_ptr<FILE, FileCloser> output(stream);

    auto path = mutableCString(request.file);
    auto rom = mutableCString(request.romDirectory);
    auto engine = std::make_unique<PMDWIN>();
    if (!engine->init(rom.data()))
        return EngineInitFailed;
    engine->setpcmrate(sampleRate);
    engine->setrhythmwithssgeffect(true);

    int32_t first = 0;
    int32_t loop = 0;
    int64_t firstFrames = 0, loopFrames = 0;
    if (!engine->getlength_frames(path.data(), &first, &loop, &firstFrames, &loopFrames))
        return DecodeFailed;

    // Some PMD files report an unknown duration.
    if (first <= 0)
        first = 150000;
    loop = std::max(0, loop);
    const auto timing = playbackTiming(first, loop, firstFrames, loopFrames, request.loops);
    const auto total = (timing.totalFrames * 1000 + sampleRate - 1) / sampleRate;

    if (request.mode == "info")
        return writeMetadata(output.get(), request.file, total, loop);

    return renderAudio(output.get(), *engine, path.data(), timing, request.offset);
}
