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
}
