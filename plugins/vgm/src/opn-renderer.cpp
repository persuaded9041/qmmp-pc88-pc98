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

OpnaRenderer::OpnaRenderer(uint32_t clock, double fmGain, double ssgGain)
    : m_chip(*this), m_fmGain(fmGain), m_ssgGain(ssgGain),
      m_dcCoefficient(std::exp(-2.0 * 3.141592653589793 * 20.0 / (clock / 144.0)))
{
    m_chip.set_fidelity(ymfm::OPN_FIDELITY_MIN);
    m_chip.reset();
    // The vendored PMD core requires explicit FM volume initialization.
    m_chip.setfmvolume(65536);
    m_chip.setpsgvolume(65536);
}

void OpnaRenderer::write(unsigned reg, unsigned value)
{
    // An absent rhythm ROM must not decode zero-filled memory as drum audio.
    if (reg == 0x10 && !m_hasRom && !(value & 0x80)) return;
    if (reg == 0x28) {
        const unsigned channel = value & 7;
        if (channel == 3 || channel == 7) return;
        // The driver can send key-off and key-on during the same timer tick.
        // ymfm samples the key state only when clocked, so a same-frame
        // key-on would otherwise erase the preceding key-off. Preserve the
        // off state for one native FM frame without extending song time.
        m_keyOffMask[channel] |= uint8_t(~value & 0xf0);
        const unsigned retrigger = value & m_keyOffMask[channel] & 0xf0;
        m_pendingKeyOn[channel] = retrigger ? uint8_t(value) : 0;
        value &= ~retrigger;
    }
    if (reg & 256) {
        m_chip.write_address_hi(uint8_t(reg));
        m_chip.write_data_hi(uint8_t(value));
    } else {
        m_chip.write_address(uint8_t(reg));
        m_chip.write_data(uint8_t(value));
    }
}

void OpnaRenderer::loadRom(const uint8_t *data)
{
    std::copy_n(data, m_rom.size(), m_rom.begin());
    m_hasRom = true;
}

void OpnaRenderer::loadRam(unsigned offset, const uint8_t *data, unsigned length)
{
    std::copy_n(data, length, m_ram.begin() + offset);
}

uint8_t OpnaRenderer::ymfm_external_read(ymfm::access_class type, uint32_t address)
{
    if (type == ymfm::ACCESS_ADPCM_A && address < m_rom.size()) return m_rom[address];
    if (type == ymfm::ACCESS_ADPCM_B && address < m_ram.size()) return m_ram[address];
    return 0;
}

void OpnaRenderer::ymfm_external_write(ymfm::access_class type, uint32_t address, uint8_t value)
{
    if (type == ymfm::ACCESS_ADPCM_B && address < m_ram.size()) m_ram[address] = value;
}

void OpnaRenderer::ymfm_set_timer(uint32_t timer, int32_t duration)
{
    m_timers[timer] = duration < 0 ? noTimer : m_clock + std::max(duration,1);
}

void OpnaRenderer::advanceClock()
{
    const auto end = m_clock + 48;
    while (true) {
        const unsigned timer = m_timers[0] <= m_timers[1] ? 0 : 1;
        if (m_timers[timer] > end) break;
        m_clock = m_timers[timer];
        m_timers[timer] = noTimer;
        m_engine->engine_timer_expired(timer);
    }
    m_clock = end;
}

void OpnaRenderer::mix(int16_t *stereo, unsigned frames)
{
    for (unsigned i = 0; i < frames; ++i) {
        int32_t left = 0, right = 0, ssg = 0;
        // Minimum fidelity generates at clock/48; output is clock/144.
        for (unsigned j = 0; j < 3; ++j) {
            ymfm::ym2608::output_data sample{};
            m_chip.generate(&sample);
            left += sample.data[0];
            right += sample.data[1];
            ssg += sample.data[2];
            advanceClock();
        }
        // A complete FM frame has now observed the key-off state.
        // Submit pending key-ons directly, not through the retrigger filter.
        for (auto &keyOn : m_pendingKeyOn) {
            if (keyOn) {
                m_chip.write_address(0x28);
                m_chip.write_data(keyOn);
                keyOn = 0;
            }
        }
        m_keyOffMask.fill(0);
        // The YM2608's SSG output has a DC bias; remove it before mixing.
        const double input = ssg / 3.0;
        const double output = input - m_previousInput + m_dcCoefficient * m_previousOutput;
        m_previousInput = input;
        m_previousOutput = output;
        const double psg = output * m_ssgGain;
        stereo[2*i] = int16_t(std::clamp(left / 3.0 * m_fmGain + psg, -32768.0, 32767.0));
        stereo[2*i+1] = int16_t(std::clamp(right / 3.0 * m_fmGain + psg, -32768.0, 32767.0));
    }
}
}
