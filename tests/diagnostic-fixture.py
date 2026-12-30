#!/usr/bin/env python3
"""Generate original, non-musical fixtures for the Qmmp adapter smoke tests."""
import pathlib
import struct
import sys

kind, directory = sys.argv[1:]
root = pathlib.Path(directory)
if kind == "vgmopna":
    header = bytearray(256)
    header[:4] = b"Vgm "
    struct.pack_into("<I", header, 8, 0x170)
    struct.pack_into("<I", header, 0x34, len(header) - 0x34)
    struct.pack_into("<I", header, 0x44, 4000000)
    struct.pack_into("<I", header, 0x18, 88200)
    body = bytes([0x55,0,0xf0,0x55,1,1,0x55,7,0x3e,0x55,8,12])
    body += (b"\x61" + struct.pack("<H", 44100)) * 2 + b"\x66"
    gd3 = ("\0".join(["Diagnostic", "", "", "", "", "", "", "", "", "", ""]) + "\0").encode("utf-16le")
    tags = b"Gd3 " + struct.pack("<II", 0x100, len(gd3)) + gd3
    struct.pack_into("<I", header, 0x14, len(header)+len(body)-0x14)
    struct.pack_into("<I", header, 4, len(header)+len(body)+len(tags)-4)
    (root/"diagnostic.vgm").write_bytes(header + body + tags)
else:
    # Header-only adapter fixtures. A small protocol double replaces the engine,
    # whose native format tests run separately; no game music is shipped.
    if kind == "pmd":
        (root/"diagnostic.m2").write_bytes(bytes([0,0x18,0])+bytes(29))
        rate = 44100
    elif kind == "fmp":
        header = bytearray(120)
        header[0] = 100
        header[100:104] = b"FMC\x69"
        (root/"diagnostic.ovi").write_bytes(header)
        rate = 55467
    else:
        raise SystemExit("Unknown decoder")
    helper = root/"diagnostic-helper"
    helper.write_text(f"""#!/usr/bin/env python3
import struct, sys
if sys.argv[1] == "info":
    print("2000\\n0\\nDiagnostic\\nTest artist\\n\\nTest memo")
elif sys.argv[1] == "play":
    for start in range(0, {rate}*2, 1024):
        count = min(1024, {rate}*2-start)
        sys.stdout.buffer.write(b"".join(struct.pack("<hh", (i%1000)-500, (i%1000)-500) for i in range(start,start+count)))
else:
    raise SystemExit(2)
""")
    helper.chmod(0o755)
