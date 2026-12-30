// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <unicorn/unicorn.h>
#include <unicorn/x86.h>

namespace msb {
inline constexpr uint32_t clockRate = 7987200, sampleRate = 44100;
inline constexpr uint16_t segment = 0x2000, songSegment = 0x4000, returnIp = 0xff00;
inline constexpr uint32_t base = segment * 16;
inline constexpr size_t maxFile = 0x3000;
inline constexpr auto driverHash = "4f5be4e5d96cfe6f16ec6b9c7c2e0540193a0f189c8d86d2d21a5e73671f921b";
using Bytes = std::vector<uint8_t>;
struct Event {
    uint32_t sample;
    uint16_t reg;
    uint8_t value;
    bool operator==(const Event &) const = default;
};
struct Loop { uint32_t sample; size_t index; };
uint16_t decodeWord(uint16_t word);
void validateSong(const Bytes &song);

class Driver {
public:
    // The empty diagnostic guest is only used by the self-test, never for input files.
    Driver();
    Driver(const Bytes &driver, const Bytes &song);
    std::optional<Loop> run();
    Bytes vgm(std::optional<Loop> loop) const;
    uint32_t samples() const { return sample; }
    static void selfTest();
private:
    struct Closer { void operator()(uc_engine *cpu) const { if (cpu) uc_close(cpu); } };
    std::unique_ptr<uc_engine, Closer> cpu;
    std::array<uint8_t, 512> registers{};
    std::array<uint8_t, 2> addresses{};
    std::vector<Event> events;
    Bytes song;
    uint32_t sample = 0;
    bool fileOpen = false;
    uint16_t primaryEnd = 0;
    std::map<uint16_t, uint32_t> primaryVisits;
    std::optional<std::pair<uint32_t, uint32_t>> primaryLoop;
    std::chrono::steady_clock::time_point deadline;
    std::string callbackError;
    uint32_t reg(int id) const;
    void setReg(int id, uint32_t value);
    void write(uint32_t address, const Bytes &data);
    Bytes memory(uint16_t offset, size_t count) const;
    void word(uint16_t offset, uint16_t value);
    void call(uint16_t ip, bool iret = false, uint16_t dx = 0);
    void interrupt(uint32_t number);
    void visit();
    void jump();
    uint32_t input(uint32_t port) const;
    void output(uint32_t port, uint32_t value);
    void stop(const char *error) noexcept;
};
}
