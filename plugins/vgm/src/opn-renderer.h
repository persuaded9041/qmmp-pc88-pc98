// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "ymfm_opn.h"
#include <array>
#include <cstdint>

namespace vgm {

// The YM2203 is mono. Render at clock/24, then average three samples
// for an output rate of clock/72 (the default FM sample rate).
class OpnRenderer final : private ymfm::ymfm_interface
{
public:
    explicit OpnRenderer(uint32_t clock);
    void write(unsigned reg, unsigned value);
    void mix(int16_t *stereo, unsigned frames);

private:
    void ymfm_set_timer(uint32_t timer, int32_t duration) override;
    void advanceClock();
    static constexpr uint64_t noTimer = UINT64_MAX;
    uint64_t m_clock = 0;
    std::array<uint64_t,2> m_timers{noTimer,noTimer};
    ymfm::ym2203 m_chip;
    double m_dcCoefficient;
    double m_previousInput = 0;
    double m_previousOutput = 0;
};

// Alternative YM2608 engine. FM/ADPCM and SSG are exposed as separate buses
// so that the board's analogue balance can be adjusted independently.
class OpnaRenderer final : private ymfm::ymfm_interface
{
public:
    OpnaRenderer(uint32_t clock, double fmGain, double ssgGain);
    void write(unsigned reg, unsigned value);
    void mix(int16_t *stereo, unsigned frames);
    void loadRom(const uint8_t *data);
    void loadRam(unsigned offset, const uint8_t *data, unsigned length);

private:
    void ymfm_set_timer(uint32_t timer, int32_t duration) override;
    uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override;
    void ymfm_external_write(ymfm::access_class type, uint32_t address, uint8_t value) override;
    void advanceClock();
    static constexpr uint64_t noTimer = UINT64_MAX;
    uint64_t m_clock = 0;
    std::array<uint64_t,2> m_timers{noTimer,noTimer};
    std::array<uint8_t,0x2000> m_rom{};
    std::array<uint8_t,0x40000> m_ram{};
    bool m_hasRom = false;
    std::array<uint8_t,8> m_keyOffMask{};
    std::array<uint8_t,8> m_pendingKeyOn{};
    ymfm::ym2608 m_chip;
    double m_fmGain, m_ssgGain, m_dcCoefficient;
    double m_previousInput = 0, m_previousOutput = 0;
};
}
