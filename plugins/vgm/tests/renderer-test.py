#!/usr/bin/env python3
"""Exercise VGM parsing, timing, metadata, gzip and fading with generated test tones."""
import array
import gzip
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

HELPER = Path(sys.argv[1]).resolve()

def fixture(looping, opn=False):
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
    wait = bytes([0x61]) + struct.pack("<H",44100)
    body = init + wait + wait + b"\x66"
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

def run(mode,path,loops=1,offset=0):
    return subprocess.check_output([HELPER,mode,path,str(loops),"",str(offset)],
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
    # Reject truncated input and unsupported register commands.
    broken=bytearray(fixture(False))
    broken[0x100]=0x52
    for invalid in (b"Vgm ",bytes(broken),fixture(True)[:-20]):
        plain.write_bytes(invalid)
        assert subprocess.run([HELPER,"info",plain,"1","","0"],capture_output=True).returncode
print("Renderer tests passed")
