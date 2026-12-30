// SPDX-License-Identifier: GPL-2.0-only
#include "opn-renderer.h"
#include <algorithm>
#include <cmath>

namespace vgm {
OpnRenderer::OpnRenderer(uint32_t clock) : m_chip(*this),
    m_dcCoefficient(std::exp(-2.0 * 3.141592653589793 * 20.0 / (clock / 72.0)))
{
    m_chip.set_fidelity(ymfm::OPN_FIDELITY_MIN);
    m_chip.reset();
}

void OpnRenderer::write(unsigned reg, unsigned value)
{
    m_chip.write_address(uint8_t(reg));
    m_chip.write_data(uint8_t(value));
}

void OpnRenderer::ymfm_set_timer(uint32_t timer, int32_t duration)
{
    m_timers[timer] = duration < 0 ? noTimer : m_clock + std::max(duration,1);
}

void OpnRenderer::advanceClock()
{
    const auto end = m_clock + 24;
    while (true) {
        const unsigned timer = m_timers[0] <= m_timers[1] ? 0 : 1;
        if (m_timers[timer] > end) break;
        m_clock = m_timers[timer];
        m_timers[timer] = noTimer;
        m_engine->engine_timer_expired(timer);
    }
    m_clock = end;
}

void OpnRenderer::mix(int16_t *stereo, unsigned frames)
{
    for (unsigned i=0; i<frames; ++i) {
        int64_t sum = 0;
        for (unsigned j=0; j<3; ++j) {
            ymfm::ym2203::output_data sample{};
            m_chip.generate(&sample);
            for (auto channel : sample.data) sum += channel;
            advanceClock();
        }
        // Mix FM and three SSG outputs with headroom; remove SSG DC bias.
        const double input = double(sum) / 9.0;
        const double output = input - m_previousInput + m_dcCoefficient * m_previousOutput;
        m_previousInput = input;
        m_previousOutput = output;
        const auto value = int16_t(std::clamp(output,-32768.0,32767.0));
        stereo[2*i] = stereo[2*i+1] = value;
    }
}
}
