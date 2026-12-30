#!/usr/bin/env python3
"""Exercise the capture bridge with original diagnostic x86 code, no game data."""
import importlib.util
import struct
import sys

spec = importlib.util.spec_from_file_location("capture", sys.argv[1])
capture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(capture)
d = capture.Driver.__new__(capture.Driver)
d.cpu = capture.Uc(capture.UC_ARCH_X86, capture.UC_MODE_16)
d.cpu.mem_map(0, 0x100000)
d.registers = {}
d.addresses = [0, 0]
d.events = []
d.sample = 0
d.deadline = capture.time.monotonic() + 5
d.cpu.hook_add(capture.UC_HOOK_INSN, d.input_port, None, 1, 0, capture.UC_X86_INS_IN)
d.cpu.hook_add(capture.UC_HOOK_INSN, d.output_port, None, 1, 0, capture.UC_X86_INS_OUT)
# Probe ID register and copy the result into an ordinary diagnostic register.
# Then write an upper-bank register. RET returns to the bridge sentinel.
program = bytes.fromhex("ba8801 b0ff ee ba8a01 ec 88c4 ba8801 b029 ee ba8a01 88e0 ee ba8c01 b0b4 ee ba8e01 b0c0 ee c3")
d.cpu.mem_write(capture.BASE + 0x100, program)
d.call(0x100)
assert d.events == [(0, 0x29, 1), (0, 0x1b4, 0xc0)], d.events
d.sample = 44100
data = d.vgm(None)
assert data[:4] == b"Vgm "
assert struct.unpack_from("<I", data, 0x18)[0] == 44100
assert data[0x100:] == bytes.fromhex("562901 57b4c0 6144ac 66")
print("MSB capture protocol passed")
