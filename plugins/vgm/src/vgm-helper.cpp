// SPDX-License-Identifier: GPL-2.0-only
#include "vgm-format.h"
#include "helper-platform.h"
#include "opn-renderer.h"
#include "libopna/opna.h"
#include <zlib.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace vgm;
using Bytes = std::vector<unsigned char>;
using Tags = std::array<std::string, 11>;
[[noreturn]] void fail(const char *message) { throw std::runtime_error(message); }
uint32_t read32(const Bytes &data, size_t p)
{
    if (p > data.size() || data.size()-p < 4) fail("Truncated VGM");
    return le32(data.data()+p);
}
Bytes load(const char *path)
{
    // gzread accepts both gzip and uncompressed files.
#ifdef _WIN32
    gzFile stream = gzopen_w(std::filesystem::u8path(path).c_str(), "rb");
#else
    gzFile stream = gzopen(path, "rb");
#endif
    if (!stream) fail("Cannot open file");
    Bytes data;
    std::array<unsigned char, 65536> buffer;
    int count;
    while ((count = gzread(stream, buffer.data(), buffer.size())) > 0) {
        if (data.size() + size_t(count) > maxFileSize) {
            gzclose(stream); fail("VGM exceeds size limit");
        }
        data.insert(data.end(), buffer.begin(), buffer.begin()+count);
    }
    const int status = gzclose(stream);
    if (count < 0 || status != Z_OK) fail("Invalid gzip stream");
    return data;
}

void appendUtf8(std::string &out, uint32_t ch)
{
    if (ch <= 0x7f) out += char(ch);
    else if (ch <= 0x7ff) { out += char(0xc0 | (ch>>6)); out += char(0x80 | (ch&63)); }
    else if (ch <= 0xffff) {
        out += char(0xe0 | (ch>>12)); out += char(0x80 | ((ch>>6)&63)); out += char(0x80 | (ch&63));
    } else {
        out += char(0xf0 | (ch>>18)); out += char(0x80 | ((ch>>12)&63));
        out += char(0x80 | ((ch>>6)&63)); out += char(0x80 | (ch&63));
    }
}
Tags readTags(const Bytes &data, size_t position, size_t eof)
{
    Tags tags;
    if (!position || position > eof || eof-position < 12 ||
        std::memcmp(data.data()+position, "Gd3 ", 4)) return tags;
    const auto length = read32(data, position+8);
    size_t i = position+12;
    if (length > eof-i || length % 2) return tags;
    const auto end = i+length;
    auto readChar = [&]() {
        uint32_t ch = unsigned(data[i]) | (unsigned(data[i+1])<<8);
        i += 2; return ch;
    };
    for (auto &tag : tags) {
        while (i+1 < end) {
            uint32_t ch = readChar();
            if (!ch) break;
            if (ch >= 0xd800 && ch <= 0xdbff && i+1 < end) {
                const auto next = unsigned(data[i]) | (unsigned(data[i+1])<<8);
                if (next >= 0xdc00 && next <= 0xdfff) {
                    i += 2; ch = 0x10000 + ((ch-0xd800)<<10) + next-0xdc00;
                }
            }
            if (ch >= 0xd800 && ch <= 0xdfff) ch = 0xfffd;
            appendUtf8(tag,ch);
        }
    }
    return tags;
}

enum class Kind { Write, Wait, Ram, End };
struct Event {
    Kind kind;
    uint32_t a = 0, b = 0, c = 0;
};

struct Song {
    Bytes data;
    std::vector<Event> events;
    Tags tags;
    Chip chip = Chip::None;
    uint32_t clock = 0, rate = 0;
    uint64_t ticks = 0, loopTicks = 0;
    size_t loopIndex = 0;
    explicit Song(const char *path) : data(load(path))
    {
        chip = chipFromHeader(data.data(), data.size());
        if (chip == Chip::None) fail("Not a single YM2203 or YM2608 VGM");
        clock = read32(data,chip == Chip::OPN ? 0x44 : 0x48);
        rate = chip == Chip::OPN ? (clock+36)/72 : (clock+72)/144;
        const size_t eof = size_t(read32(data,4))+4;
        const size_t start = size_t(read32(data,0x34))+0x34;
        const auto gd = read32(data,0x14);
        const size_t gd3 = gd ? size_t(gd)+0x14 : 0;
        const auto loop = read32(data,0x1c);
        const size_t loopOffset = loop ? size_t(loop)+0x1c : 0;
        if (eof > data.size() || start >= eof || (gd3 && (gd3 < start || gd3 >= eof)))
            fail("Invalid VGM offsets");
        const size_t stop = gd3 ? gd3 : eof;
        size_t pos = start;
        bool end = false, loopFound = false;
        uint64_t loopStart = 0;
        const auto need = [&](size_t n) {
            if (pos > stop || n > stop-pos) fail("Truncated VGM command");
        };
        while (pos < stop) {
            if (events.size() >= 8000000) fail("Too many VGM commands");
            if (loopOffset && pos == loopOffset) {
                loopFound = true; loopIndex = events.size(); loopStart = ticks;
            }
            const auto cmd = data[pos++];
            if (cmd==0x66) { end = true; break; }
            if ((chip==Chip::OPN && cmd==0x55) ||
                (chip==Chip::OPNA && (cmd==0x56 || cmd==0x57))) {
                need(2);
                const uint32_t reg = (cmd==0x57 ? 256u : 0u) + data[pos];
                events.push_back({Kind::Write,reg,data[pos+1]});
                pos+=2;
                continue;
            }
            if (cmd==0x67 && chip==Chip::OPNA) {
                need(6);
                if (data[pos]!=0x66 || data[pos+1]!=0x81) fail("Unsupported VGM data block");
                const auto length = read32(data,pos+2);
                pos+=6;
                need(length);
                if (length<8) fail("Invalid YM2608 RAM block");
                const auto ramSize = read32(data,pos), offset = read32(data,pos+4);
                if (ramSize>OPNA_ADPCM_RAM_SIZE || offset>ramSize || length-8>ramSize-offset)
                    fail("YM2608 RAM block exceeds memory");
                events.push_back({Kind::Ram,offset,uint32_t(pos+8),length-8});
                pos+=length;
                continue;
            }
            uint32_t wait=0;
            if (cmd==0x61) { need(2); wait=data[pos] | (unsigned(data[pos+1])<<8); pos+=2; }
            else if (cmd==0x62) wait=735;
            else if (cmd==0x63) wait=882;
            else if (cmd>=0x70 && cmd<=0x7f) wait=(cmd&15)+1;
            else fail("Unsupported VGM command or sound chip");
            ticks+=wait;
            if (ticks > uint64_t(vgmRate)*60*60) fail("VGM exceeds one hour");
            events.push_back({Kind::Wait,wait});
        }
        if (!end || !ticks || (loopOffset && (!loopFound || loopStart>=ticks)))
            fail("Invalid VGM end or loop point");
        events.push_back({Kind::End});
        if (loopFound) loopTicks=ticks-loopStart;
        tags=readTags(data,gd3,eof);
    }
    uint64_t mainFrames(int loops) const { return framesForTicks(ticks+loopTicks*(loops-1),rate); }
    uint64_t endFrames(int loops) const
    {
        return std::min(uint64_t(rate)*1800, mainFrames(loops)+(loopTicks ? uint64_t(rate)*5 : 0));
    }
};

bool readRhythm(std::array<unsigned char,OPNA_ROM_SIZE> &rom, const char *directory)
{
    const auto path = std::filesystem::u8path(directory)/"ym2608_adpcm_rom.bin";
    const auto utf8 = path.u8string();
    FILE *file=pc98_fopen(reinterpret_cast<const char *>(utf8.c_str()),"rb");
    if (file) {
        const auto count=std::fread(rom.data(),1,rom.size(),file);
        const auto extra=std::fgetc(file);
        std::fclose(file);
        if (count==rom.size() && extra==EOF) {
            std::fprintf(stderr,"VGM OPNA rhythm ROM loaded\n");
            return true;
        }
    }
    std::fprintf(stderr,"VGM OPNA rhythm ROM absent (hardware drums silent)\n");
    return false;
}

void info(const Song &song, int loops)
{
    const auto ms=(song.endFrames(loops)*1000+song.rate-1)/song.rate;
    std::printf("%llu\n%llu\n%u\n", (unsigned long long)ms,
                (unsigned long long)(song.loopTicks*1000/vgmRate),song.rate);
    for (const auto &tag : song.tags)
        if (std::fwrite(tag.c_str(),1,tag.size()+1,stdout)!=tag.size()+1) fail("Write failed");
}

// Keep normal VGM playback unchanged. The alternate mixer is selected only
// by MSB's explicit playback command.
void play(const Song &song, int loops, const char *romDir, unsigned offset,
          bool useYmfm = false, int fmDb = 0, int ssgDb = 0)
{
    std::unique_ptr<opna> chip;
    std::unique_ptr<OpnRenderer> opn;
    std::unique_ptr<OpnaRenderer> ymfmOpna;
    const auto fmGain = std::pow(10.0, fmDb / 20.0);
    const auto ssgGain = std::pow(10.0, ssgDb / 20.0);
    std::unique_ptr<std::array<unsigned char,OPNA_ADPCM_RAM_SIZE>> ram;
    if (song.chip == Chip::OPN) {
        opn=std::make_unique<OpnRenderer>(song.clock);
    } else if (useYmfm) {
        ymfmOpna=std::make_unique<OpnaRenderer>(song.clock,fmGain,ssgGain);
        std::array<unsigned char,OPNA_ROM_SIZE> rom{};
        if (readRhythm(rom,romDir)) ymfmOpna->loadRom(rom.data());
    } else {
        chip=std::make_unique<opna>();
        ram=std::make_unique<std::array<unsigned char,OPNA_ADPCM_RAM_SIZE>>();
        opna_reset(chip.get());
        opna_adpcm_set_ram_256k(&chip->adpcm,ram->data());
        std::array<unsigned char,OPNA_ROM_SIZE> rom{};
        if (readRhythm(rom,romDir)) opna_drum_set_rom(&chip->drum,rom.data());
    }
    const uint64_t fade=song.mainFrames(loops), end=song.endFrames(loops);
    const uint64_t skip=uint64_t(offset)*song.rate/1000;
    if (skip>=end) return;
    uint64_t ticks=0, pos=0;
    size_t index=0;
    std::array<int16_t,4096*2> pcm, ssg;
    while (pos<end) {
        const auto &event=song.events[index++];
        switch (event.kind) {
        case Kind::Write:
            if (opn) opn->write(event.a,event.b);
            else if (ymfmOpna) ymfmOpna->write(event.a,event.b);
            else opna_writereg(chip.get(),event.a,event.b);
            break;
        case Kind::Ram:
            if (ymfmOpna) ymfmOpna->loadRam(event.a,song.data.data()+event.b,event.c);
            else std::memcpy(ram->data()+event.a,song.data.data()+event.b,event.c);
            break;
        case Kind::End:
            if (!song.loopTicks) return;
            index=song.loopIndex;
            break;
        case Kind::Wait:
            ticks+=event.a;
            const auto target=std::min(end,framesForTicks(ticks,song.rate));
            while (pos<target) {
                const auto n=unsigned(std::min<uint64_t>(target-pos,pcm.size()/2));
                std::fill_n(pcm.data(),n*2,0);
                if (opn) opn->mix(pcm.data(),n);
                else if (ymfmOpna) ymfmOpna->mix(pcm.data(),n);
                else if (!fmDb && !ssgDb) opna_mix(chip.get(),pcm.data(),n);
                else {
                    std::fill_n(ssg.data(),n*2,0);
                    opna_fm_mix(&chip->fm,pcm.data(),n,nullptr,0);
                    opna_ssg_mix_55466(&chip->ssg,&chip->resampler,ssg.data(),n,nullptr,0);
                    // Apply the FM/ADPCM gain to the digital bus, then mix SSG.
                    opna_drum_mix(&chip->drum,pcm.data(),n);
                    opna_adpcm_mix(&chip->adpcm,pcm.data(),n);
                    for (unsigned i=0;i<n*2;++i)
                        pcm[i]=int16_t(std::clamp(pcm[i]*fmGain+ssg[i]*ssgGain,-32768.0,32767.0));
                }
                const auto first=unsigned(std::min<uint64_t>(n,skip>pos ? skip-pos : 0));
                if (song.loopTicks && pos+n>fade)
                    for (unsigned i=first;i<n;++i)
                        for (unsigned c=0;c<2;++c)
                            pcm[2*i+c]=tailSample(pcm[2*i+c],pos+i,fade,end);
                if (first<n && std::fwrite(pcm.data()+first*2,4,n-first,stdout)!=n-first)
                    fail("PCM write failed");
                pos+=n;
            }
            break;
        }
    }
}
long number(const char *str,long low,long high)
{
    char *end=nullptr;
    auto n=std::strtol(str,&end,10);
    if (end==str || *end || n<low || n>high) fail("Invalid numeric argument");
    return n;
}
}

int pc98_helper_main(int argc,char **argv)
{
    try {
        const bool msbMode = argc == 9 && !std::strcmp(argv[1],"play-msb");
        if (argc!=6 && !msbMode)
            fail("Usage: qmmp-vgm-helper info|play FILE LOOPS ROM_DIRECTORY OFFSET_MS; play-msb also takes ENGINE FM_DB SSG_DB");
        const int loops=int(number(argv[3],vgm::minLoops,vgm::maxLoops));
        const auto offset=unsigned(number(argv[5],0,vgm::maxDurationMs));
        const Song song(argv[2]);
        if (msbMode) {
            if (song.chip != Chip::OPNA) fail("MSB playback requires YM2608");
            const bool ymfmEngine = !std::strcmp(argv[6],"ymfm");
            if (!ymfmEngine && std::strcmp(argv[6],"libopna")) fail("Invalid MSB engine");
            play(song,loops,argv[4],offset,ymfmEngine,
                 int(number(argv[7],minGainDb,maxGainDb)),int(number(argv[8],minGainDb,maxGainDb)));
        } else if (!std::strcmp(argv[1],"info")) info(song,loops);
        else if (!std::strcmp(argv[1],"play")) play(song,loops,argv[4],offset);
        else fail("Unknown mode");
        return std::fflush(stdout) ? 1 : 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr,"VGM: %s\n",error.what()); return 1;
    }
}
