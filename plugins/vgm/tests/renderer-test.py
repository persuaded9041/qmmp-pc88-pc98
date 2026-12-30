#!/usr/bin/env python3
"""Exercise VGM parsing, timing, metadata, gzip and fading with generated test tones."""
import array
import gzip
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HELPER = Path(sys.argv[1]).resolve()

def fixture(looping, opn=False, fm_only=False, retrigger=False):
    header = bytearray(0x100)
    header[:4] = b"Vgm "
    def put(offset, value):
        struct.pack_into("<I", header, offset, value)
    put(8, 0x170)
    put(0x34, len(header) - 0x34)
    put(0x44 if opn else 0x48, 4000000 if opn else 7987200)
    command = 0x55 if opn else 0x56
    # A single constant SSG test tone, not a musical sequence.
    init = bytes([command,0,0xF0, command,1,1, command,7,0x3e, command,8,12])
    if fm_only:
        assert not opn
        # A sustained FM sine using one carrier of algorithm 7.
        registers = [(0x29, 0x80), (0x07, 0x3f), (0xb0, 7), (0xb4, 0xc0)]
        for slot in (0, 4, 8, 12):
            registers += [(0x30+slot, 1), (0x40+slot, 24 if slot == 0 else 127),
                          (0x50+slot, 31), (0x60+slot, 0), (0x70+slot, 0),
                          (0x80+slot, 15)]
        if retrigger:
            # Rapidly decaying diagnostic pulse, to detect missing attacks.
            registers += [(0x60, 31), (0x70, 31), (0x80, 0xff)]
        registers += [(0xa4, 0x22), (0xa0, 0x69), (0x28, 0xf0)]
        init = bytes(x for reg,value in registers for x in (command,reg,value))
    wait = bytes([0x61]) + struct.pack("<H",44100)
    repeat = bytes([command,0x28,0x00, command,0x28,0xf0]) if retrigger else b""
    body = init + wait + repeat + wait + b"\x66"
    if looping:
        put(0x1c, len(header)+len(init)-0x1c)
        put(0x20,88200)
    put(0x18,88200)
    fields = ["Test tone","テスト","Test album","","PC-98","","Test author","","2026","Tester","Notes\nLine 2"]
    gd3 = ("\0".join(fields)+"\0").encode("utf-16le")
    tags = b"Gd3 " + struct.pack("<II",0x100,len(gd3)) + gd3
    put(0x14,len(header)+len(body)-0x14)
    put(4,len(header)+len(body)+len(tags)-4)
    return bytes(header)+body+tags

def run(mode,path,loops=1,offset=0,rom_dir=""):
    return subprocess.check_output([HELPER,mode,path,str(loops),rom_dir,str(offset)],
                                   stderr=subprocess.DEVNULL,timeout=20)

with tempfile.TemporaryDirectory() as tmp:
    folder=Path(tmp)
    plain=folder/"01 tone.vgm"
    compressed=folder/"01 tone.vgz"
    for opn in (False,True):
        RATE=55556 if opn else 55467
        for looping in (False,True):
            data=fixture(looping,opn)
            plain.write_bytes(data)
            compressed.write_bytes(gzip.compress(data))
            info=run("info",plain)
            assert info==run("info",compressed)
            duration,loop,rate,tags=info.split(b"\n",3)
            assert int(duration)==(7000 if looping else 2000)
            assert int(loop)==(2000 if looping else 0)
            assert int(rate)==RATE
            assert tags.split(b"\0")[1].decode()=="テスト"
            assert tags.split(b"\0")[10]==b"Notes\nLine 2"
            pcm=run("play",plain)
            assert pcm==run("play",compressed)
            if opn:
                samples=array.array("h",pcm)
                assert samples[::2]==samples[1::2]
            assert len(pcm)==int(duration)*RATE*4//1000 and any(pcm)
            assert run("play",plain,offset=1000)==pcm[RATE*4:]
            assert not run("play",plain,offset=int(duration))
            if looping:
                # At 4 loops, the first seven seconds are all unfaded.
                reference=run("play",plain,4)
                start=2*RATE
                end=7*RATE
                assert pcm[:start*4]==reference[:start*4]
                actual=array.array("h",pcm[start*4:])
                source=array.array("h",reference[start*4:end*4])
                assert all(a==int(b*(end-start-i//2-1)/(end-start-1))
                           for i,(a,b) in enumerate(zip(actual,source)))
                assert pcm[-4:]==bytes(4)
            else:
                assert pcm==run("play",plain,4)
    # MBMUSic renders YM2608 through ymfm.
    def rms(pcm):
        samples = array.array("h", pcm)
        return math.sqrt(sum(x*x for x in samples)/len(samples))
    for fm_only in (False, True):
        plain.write_bytes(fixture(False, fm_only=fm_only))
        pcm = run("play-msb", plain)
        assert len(pcm) == 2*55467*4 and rms(pcm) > 5
        assert run("play-msb", plain, offset=1000) == pcm[55467*4:]
    # Same-timestamp OFF/ON must restart a decayed FM envelope.
    plain.write_bytes(fixture(False, fm_only=True, retrigger=True))
    pcm = run("play-msb", plain)
    start, window = 55467*4, 55467*4//20
    window -= window % 4
    first = rms(pcm[:window])
    second = rms(pcm[start:start+window])
    assert first > 10 and second > first*0.8, (first, second)
    plain.write_bytes(fixture(True))
    faded = run("play-msb", plain)
    assert len(faded) == 7*55467*4 and faded[-4:] == bytes(4)
    reference = run("play-msb", plain, loops=4)
    assert faded[:2*55467*4] == reference[:2*55467*4]

    # Diagnostic rhythm-only VGM and synthetic ADPCM bytes, not a hardware ROM.
    header = bytearray(0x100)
    header[:4] = b"Vgm "
    struct.pack_into("<I", header, 8, 0x171)
    struct.pack_into("<I", header, 0x34, 0x100-0x34)
    struct.pack_into("<I", header, 0x48, 7987200)
    struct.pack_into("<I", header, 0x18, 44100)
    body = bytes.fromhex("56 11 3f 56 18 df 56 10 01 61 44 ac 66")
    struct.pack_into("<I", header, 4, len(header)+len(body)-4)
    plain.write_bytes(header+body)
    rom_dir = folder/"rhythm"
    rom_dir.mkdir()
    silent = run("play-msb", plain, rom_dir=rom_dir)
    assert len(silent) == 55467*4 and not any(silent)
    rom = rom_dir/"ym2608_adpcm_rom.bin"
    rom.write_bytes(bytes([0x17, 0x98, 0x73, 0x20])*2048)
    rhythm = run("play-msb", plain, rom_dir=rom_dir)
    assert len(rhythm) == len(silent) and rms(rhythm) > 5
    rom.write_bytes(b"invalid")
    assert run("play-msb", plain, rom_dir=rom_dir) == silent
    # Reject truncated input and unsupported register commands.
    broken=bytearray(fixture(False))
    broken[0x100]=0x52
    for invalid in (b"Vgm ",bytes(broken),fixture(True)[:-20]):
        plain.write_bytes(invalid)
        assert subprocess.run([HELPER,"info",plain,"1","","0"],capture_output=True).returncode
print("Renderer tests passed")
