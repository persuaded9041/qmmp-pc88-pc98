// SPDX-License-Identifier: GPL-2.0-only
#include "msb-driver.h"
#include <algorithm>
#include <stdexcept>
#include <unordered_map>

namespace msb {
namespace {
void require(bool condition, const char *message)
{
    if (!condition) throw std::runtime_error(message);
}
void check(uc_err error)
{
    if (error != UC_ERR_OK) throw std::runtime_error(uc_strerror(error));
}
void appendWord(Bytes &data, uint16_t value)
{
    data.push_back(uint8_t(value));
    data.push_back(uint8_t(value >> 8));
}
uint16_t readWord(const Bytes &data, size_t offset)
{
    return uint16_t(data[offset] | (uint16_t(data[offset+1]) << 8));
}
}
uint16_t decodeWord(uint16_t w)
{
    uint16_t x = uint16_t((w << 8) | (w >> 8));
    x = uint16_t(~uint16_t((x << 1) | (x >> 15)));
    uint8_t lo = uint8_t(x), hi = uint8_t(x >> 8);
    return uint8_t((lo >> 4) | (lo << 4)) | (uint16_t(uint8_t((hi >> 2) | (hi << 6))) << 8);
}
void validateSong(const Bytes &data)
{
    require(data.size() >= 40 && data.size() < maxFile && !(data.size() & 1), "Invalid MSB size");
    uint16_t previous = 0;
    for (size_t i = 0; i < 17; ++i) {
        const auto offset = decodeWord(readWord(data, 2*i));
        require((i != 0 || offset == 38) && offset > previous && offset < data.size(),
                "Unsupported MSB header");
        previous = offset;
    }
}

Driver::Driver() : deadline(std::chrono::steady_clock::now() + std::chrono::seconds(45))
{
    uc_engine *engine = nullptr;
    check(uc_open(UC_ARCH_X86, UC_MODE_16, &engine));
    cpu.reset(engine);
    check(uc_mem_map(cpu.get(), 0, 0x100000, UC_PROT_ALL));
    uc_hook hook;
    // Never propagate C++ exceptions through Unicorn's C callbacks.
    const auto in = +[](uc_engine *, uint32_t port, int, void *ctx) -> uint32_t {
        return static_cast<Driver *>(ctx)->input(port);
    };
    const auto out = +[](uc_engine *, uint32_t port, int, uint32_t value, void *ctx) {
        auto &d = *static_cast<Driver *>(ctx);
        try { d.output(port, value); } catch (const std::exception &e) { d.stop(e.what()); }
    };
    const auto intr = +[](uc_engine *, uint32_t number, void *ctx) {
        auto &d = *static_cast<Driver *>(ctx);
        try { d.interrupt(number); } catch (const std::exception &e) { d.stop(e.what()); }
    };
    const auto visit = +[](uc_engine *, uint64_t, uint32_t, void *ctx) {
        auto &d = *static_cast<Driver *>(ctx);
        try { d.visit(); } catch (const std::exception &e) { d.stop(e.what()); }
    };
    const auto jump = +[](uc_engine *, uint64_t, uint32_t, void *ctx) {
        auto &d = *static_cast<Driver *>(ctx);
        try { d.jump(); } catch (const std::exception &e) { d.stop(e.what()); }
    };
    check(uc_hook_add(cpu.get(), &hook, UC_HOOK_INSN, reinterpret_cast<void *>(in), this, 1, 0, UC_X86_INS_IN));
    check(uc_hook_add(cpu.get(), &hook, UC_HOOK_INSN, reinterpret_cast<void *>(out), this, 1, 0, UC_X86_INS_OUT));
    check(uc_hook_add(cpu.get(), &hook, UC_HOOK_INTR, reinterpret_cast<void *>(intr), this, 1, 0));
    check(uc_hook_add(cpu.get(), &hook, UC_HOOK_CODE, reinterpret_cast<void *>(visit), this, base+0x870, base+0x870));
    check(uc_hook_add(cpu.get(), &hook, UC_HOOK_CODE, reinterpret_cast<void *>(jump), this, base+0xb72, base+0xb72));
}
Driver::Driver(const Bytes &driver, const Bytes &inputSong) : Driver()
{
    require(driver.size() == 7577, "Invalid driver size");
    validateSong(inputSong);
    song = inputSong;
    primaryEnd = decodeWord(readWord(song, 2));
    write(base+0x100, driver);
    // Private memory layout of the supported 1.02a revision.
    word(0x119, songSegment);
    word(0x121, maxFile);
    word(0x11b, segment);
    write(base+0x10b, {1});
    call(0x1ac0);
    require(memory(0x3f2, 1)[0] != 0xc3, "MBMUSic disabled the OPNA upper register bank");
    call(0x18d, false, 0x200);
    require(!(reg(UC_X86_REG_AX) & 255), "MBMUSic rejected song");
}
uint32_t Driver::reg(int id) const
{
    uint32_t value = 0;
    check(uc_reg_read(cpu.get(), id, &value));
    return value;
}
void Driver::setReg(int id, uint32_t value) { check(uc_reg_write(cpu.get(), id, &value)); }
void Driver::write(uint32_t address, const Bytes &data)
{
    check(uc_mem_write(cpu.get(), address, data.data(), data.size()));
}
Bytes Driver::memory(uint16_t offset, size_t count) const
{
    Bytes result(count);
    check(uc_mem_read(cpu.get(), base+offset, result.data(), count));
    return result;
}
void Driver::word(uint16_t offset, uint16_t value)
{
    Bytes bytes;
    appendWord(bytes, value);
    write(base+offset, bytes);
}
void Driver::stop(const char *error) noexcept
{
    try { callbackError = error; } catch (...) {}
    uc_emu_stop(cpu.get());
}
void Driver::visit()
{
    if (!reg(UC_X86_REG_CH)) primaryVisits.try_emplace(uint16_t(reg(UC_X86_REG_BX)), sample);
}
void Driver::jump()
{
    if (reg(UC_X86_REG_CH) || primaryLoop) return;
    const auto dx = reg(UC_X86_REG_DX), bx = reg(UC_X86_REG_BX);
    if ((dx & 0x8000) && bx <= primaryEnd && primaryEnd-bx <= 6) {
        const auto it = primaryVisits.find(uint16_t(bx+dx));
        if (it != primaryVisits.end() && sample-it->second >= sampleRate)
            primaryLoop = {it->second, sample};
    }
}
uint32_t Driver::input(uint32_t port) const
{
    if (port == 0x18a) {
        const auto address = addresses[0];
        // OPNA identification must enable the upper FM register bank.
        if (address == 0xff) return 1;
        if (address < 0x10) return registers[address];
    }
    return 0;
}
void Driver::output(uint32_t port, uint32_t value)
{
    if (port == 0x188 || port == 0x18c)
        addresses[(port-0x188)/4] = uint8_t(value);
    else if (port == 0x18a || port == 0x18e) {
        const auto bank = (port-0x18a)/4;
        const auto index = uint16_t(addresses[bank]+256*bank);
        registers[index] = uint8_t(value);
        events.push_back({sample, index, uint8_t(value)});
        require(events.size() <= 2000000, "Too many register writes");
    }
}
void Driver::interrupt(uint32_t number)
{
    // Guest DOS requests access only the supplied in-memory song.
    require(number == 0x21, "Unexpected guest interrupt");
    const auto ah = reg(UC_X86_REG_AH);
    setReg(UC_X86_REG_EFLAGS, reg(UC_X86_REG_EFLAGS) & ~1u);
    switch (ah) {
    case 0x3d:
        fileOpen = true;
        setReg(UC_X86_REG_AX, 5);
        break;
    case 0x3f: {
        require(fileOpen && reg(UC_X86_REG_BX) == 5, "Invalid guest handle");
        const auto n = std::min(song.size(), size_t(reg(UC_X86_REG_CX)));
        const auto address = reg(UC_X86_REG_DS)*16+reg(UC_X86_REG_DX);
        require(address == songSegment*16, "Unexpected guest read destination");
        if (n) check(uc_mem_write(cpu.get(), address, song.data(), n));
        setReg(UC_X86_REG_AX, uint32_t(n));
        break;
    }
    case 0x3e: fileOpen = false; break;
    case 9: break;
    default: throw std::runtime_error("Unsupported guest DOS function");
    }
}
void Driver::call(uint16_t ip, bool iret, uint16_t dx)
{
    require(std::chrono::steady_clock::now() < deadline, "Driver capture time limit");
    for (int id : {UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS}) setReg(id, segment);
    for (int id : {UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_SI, UC_X86_REG_DI, UC_X86_REG_BP})
        setReg(id, 0);
    setReg(UC_X86_REG_DX, dx);
    setReg(UC_X86_REG_EFLAGS, 0x202);
    Bytes stack;
    appendWord(stack, returnIp);
    if (iret) { appendWord(stack, segment); appendWord(stack, 0x202); }
    const auto sp = uint16_t(0xf000-stack.size());
    write(base+sp, stack);
    setReg(UC_X86_REG_SP, sp);
    setReg(UC_X86_REG_IP, ip);
    callbackError.clear();
    const auto error = uc_emu_start(cpu.get(), base+ip, base+returnIp, 0, 200000);
    if (!callbackError.empty()) throw std::runtime_error(callbackError);
    check(error);
    require(reg(UC_X86_REG_IP) == returnIp, "Guest instruction limit exceeded");
}
std::optional<Loop> Driver::run()
{
    struct Seen { uint32_t sample; size_t index; };
    std::unordered_map<std::string, Seen> seen;
    uint64_t clocks = 0;
    std::optional<Loop> loop;
    bool finished = false;
    for (int step = 0; step < 125000; ++step) {
        // Sequencer state only; free-running FM envelope/LFO phase is excluded.
        std::string state;
        for (const auto &[offset, count] : std::array<std::pair<uint16_t, size_t>, 6>{{
                {0x13de,34}, {0x1422,34}, {0x1488,34}, {0x15dc,16}, {0x15ee,0x110}, {0x13da,4}}}) {
            const auto part = memory(offset, count);
            state.append(reinterpret_cast<const char *>(part.data()), part.size());
        }
        const auto [it, inserted] = seen.try_emplace(std::move(state), Seen{sample, events.size()});
        if (!inserted && sample-it->second.sample >= sampleRate) {
            loop = Loop{it->second.sample, it->second.index};
            finished = true;
            break;
        }
        require(seen.size() <= 90000, "No complete loop detected");
        const auto value = (registers[0x24] << 2) | (registers[0x25] & 3);
        clocks += (1024-value)*144;
        sample = uint32_t((clocks*sampleRate+clockRate/2)/clockRate);
        require(sample <= 600*sampleRate, "No ending or loop detected within capture limit");
        call(0x4e3, true);
        if (primaryLoop) {
            const auto [start, end] = *primaryLoop;
            std::erase_if(events, [end](const Event &e) { return e.sample >= end; });
            const auto it = std::find_if(events.begin(), events.end(), [start](const Event &e) { return e.sample >= start; });
            require(it != events.end(), "Empty loop");
            loop = Loop{start, size_t(it-events.begin())};
            sample = end;
            finished = true;
            break;
        }
        if (!(memory(0x12da,1)[0] & 2)) { finished = true; break; }
    }
    require(finished, "Capture step limit reached");
    require(std::any_of(events.begin(), events.end(), [](const Event &e) { return e.reg == 0x28 && (e.value & 0xf0); }),
            "No FM playback detected");
    return loop;
}
Bytes Driver::vgm(std::optional<Loop> loop) const
{
    Bytes data(0x100);
    std::copy_n("Vgm ", 4, data.begin());
    const auto set32 = [&](size_t offset, uint32_t value) {
        for (int i = 0; i < 4; ++i) data[offset+i] = uint8_t(value >> (8*i));
    };
    set32(8, 0x171);
    set32(0x18, sample);
    set32(0x34, 0x100-0x34);
    set32(0x48, clockRate);
    uint32_t previous = 0;
    const auto wait = [&](uint32_t target) {
        require(target >= previous, "Non-monotonic capture");
        auto delta = target-previous;
        while (delta) {
            const auto n = uint16_t(std::min(delta, 65535u));
            data.push_back(0x61);
            appendWord(data, n);
            delta -= n;
        }
        previous = target;
    };
    for (size_t i = 0; i < events.size(); ++i) {
        if (loop && i == loop->index) {
            wait(loop->sample);
            set32(0x1c, uint32_t(data.size()-0x1c));
            set32(0x20, sample-loop->sample);
        }
        const auto &e = events[i];
        wait(e.sample);
        data.insert(data.end(), {uint8_t(e.reg >= 256 ? 0x57 : 0x56), uint8_t(e.reg), e.value});
    }
    wait(sample);
    data.push_back(0x66);
    set32(4, uint32_t(data.size()-4));
    return data;
}
void Driver::selfTest()
{
    Driver d;
    // Original diagnostic instructions: read OPNA ID, echo it and write an upper-bank register.
    const Bytes program{0xba,0x88,0x01,0xb0,0xff,0xee,0xba,0x8a,0x01,0xec,0x88,0xc4,
        0xba,0x88,0x01,0xb0,0x29,0xee,0xba,0x8a,0x01,0x88,0xe0,0xee,
        0xba,0x8c,0x01,0xb0,0xb4,0xee,0xba,0x8e,0x01,0xb0,0xc0,0xee,0xc3};
    d.write(base+0x100, program);
    d.call(0x100);
    require(d.events == std::vector<Event>{{0,0x29,1},{0,0x1b4,0xc0}}, "OPNA bridge diagnostic failed");
    d.sample = sampleRate;
    const auto data = d.vgm(std::nullopt);
    const Bytes expected{0x56,0x29,0x01,0x57,0xb4,0xc0,0x61,0x44,0xac,0x66};
    require(Bytes(data.begin()+0x100, data.end()) == expected, "VGM serialization diagnostic failed");
    require(readWord(data, 0x18) == sampleRate, "VGM sample count diagnostic failed");
    // Unsupported DOS calls must stop the guest without unwinding through C.
    d.write(base+0x200, {0xb4,0xff,0xcd,0x21,0xc3});
    bool rejected = false;
    try { d.call(0x200); } catch (const std::runtime_error &) { rejected = true; }
    require(rejected, "Unsupported interrupt was not rejected");
}
}
