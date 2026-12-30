#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Capture the original MBMUSic 1.02a driver's OPNA writes in a bounded guest."""
import argparse
import hashlib
import struct
import sys
import time
from pathlib import Path

from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INSN, UC_HOOK_INTR, UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_INS_IN, UC_X86_INS_OUT, UC_X86_REG_AX, UC_X86_REG_AH,
    UC_X86_REG_BX, UC_X86_REG_CX, UC_X86_REG_DX, UC_X86_REG_SI,
    UC_X86_REG_DI, UC_X86_REG_BP, UC_X86_REG_CS, UC_X86_REG_DS,
    UC_X86_REG_ES, UC_X86_REG_SS, UC_X86_REG_SP, UC_X86_REG_IP,
    UC_X86_REG_EFLAGS, UC_X86_REG_CH,
)

DRIVER_SHA256 = "4f5be4e5d96cfe6f16ec6b9c7c2e0540193a0f189c8d86d2d21a5e73671f921b"
CLOCK = 7_987_200
RATE = 44_100
SEG = 0x2000
BASE = SEG * 16
SONG_SEG = 0x4000
RETURN_IP = 0xff00
MAX_FILE = 0x3000
MAX_SECONDS = 600


def decode_word(w):
    x = ((w & 255) << 8) | (w >> 8)
    x = ~((x << 1) | (x >> 15)) & 65535
    lo, hi = x & 255, x >> 8
    return (((lo >> 4) | (lo << 4)) & 255) | ((((hi >> 2) | (hi << 6)) & 255) << 8)


def validate_song(data):
    if not 40 <= len(data) < MAX_FILE or len(data) % 2:
        raise ValueError("Invalid MSB size")
    offsets = [decode_word(w[0]) for w in struct.iter_unpack("<H", data[:34])]
    if offsets[0] != 38 or offsets != sorted(set(offsets)) or offsets[-1] >= len(data):
        raise ValueError("Unsupported MSB header")


class Driver:
    def __init__(self, driver, song):
        if hashlib.sha256(driver).hexdigest() != DRIVER_SHA256:
            raise ValueError("Unsupported MBMUS.COM revision (expected 1.02a from C'est La Vie)")
        validate_song(song)
        self.cpu = Uc(UC_ARCH_X86, UC_MODE_16)
        self.cpu.mem_map(0, 0x100000)
        self.cpu.mem_write(BASE + 0x100, driver)
        self.song = song
        self.registers = {}
        self.addresses = [0, 0]
        self.events = []
        self.sample = 0
        self.file_open = False
        self.primary_end = decode_word(struct.unpack_from("<H", song, 2)[0])
        self.primary_visits = {}
        self.primary_loop = None
        self.deadline = time.monotonic() + 45
        self.cpu.hook_add(UC_HOOK_INSN, self.input_port, None, 1, 0, UC_X86_INS_IN)
        self.cpu.hook_add(UC_HOOK_INSN, self.output_port, None, 1, 0, UC_X86_INS_OUT)
        self.cpu.hook_add(UC_HOOK_INTR, self.interrupt)
        self.cpu.hook_add(UC_HOOK_CODE, self.visit, None, BASE+0x870, BASE+0x870)
        self.cpu.hook_add(UC_HOOK_CODE, self.jump, None, BASE+0xb72, BASE+0xb72)
        # Driver-private memory segments and configuration for this exact revision.
        self.word(0x119, SONG_SEG)
        self.word(0x121, MAX_FILE)
        self.word(0x11b, SEG)
        self.cpu.mem_write(BASE + 0x10b, b"\x01")
        # Sound-board initialization, then native file load via virtual DOS handle.
        self.call(0x1ac0)
        if self.memory(0x3f2, 1) == b"\xc3":
            raise ValueError("MBMUSic disabled the OPNA upper register bank")
        self.call(0x18d, dx=0x200)
        if self.cpu.reg_read(UC_X86_REG_AX) & 255:
            raise ValueError("MBMUSic rejected song")

    def visit(self, cpu, address, size, _):
        if cpu.reg_read(UC_X86_REG_CH) == 0:
            self.primary_visits.setdefault(cpu.reg_read(UC_X86_REG_BX), self.sample)

    def jump(self, cpu, address, size, _):
        if cpu.reg_read(UC_X86_REG_CH) != 0 or self.primary_loop is not None:
            return
        dx, bx = cpu.reg_read(UC_X86_REG_DX), cpu.reg_read(UC_X86_REG_BX)
        # A backwards branch at the end of FM channel 1 is the musical
        # repeat boundary, rather than a short local accompaniment loop.
        if dx & 0x8000 and 0 <= self.primary_end-bx <= 6:
            target = (bx+dx) & 65535
            start = self.primary_visits.get(target)
            if start is not None and self.sample-start >= RATE:
                self.primary_loop = (start, self.sample)

    def word(self, offset, value):
        self.cpu.mem_write(BASE + offset, struct.pack("<H", value))

    def memory(self, offset, count):
        return bytes(self.cpu.mem_read(BASE + offset, count))

    def input_port(self, cpu, port, size, _):
        # The YM2608 identification register FFh returns 01h on the
        # lower data port. MBMUSic disables its upper-bank write routine
        # if this probe fails, leaving FM channels 4–6 unprogrammed.
        if port == 0x18a:
            reg = self.addresses[0]
            if reg == 0xff:
                return 1
            if reg < 0x10:
                return self.registers.get(reg, 0)
        return 0

    def output_port(self, cpu, port, size, value, _):
        if port in (0x188, 0x18c):
            self.addresses[(port - 0x188)//4] = value & 255
        elif port in (0x18a, 0x18e):
            bank = (port - 0x18a)//4
            reg = self.addresses[bank] + 256 * bank
            self.registers[reg] = value & 255
            self.events.append((self.sample, reg, value & 255))
            if len(self.events) > 2_000_000:
                raise ValueError("Too many register writes")

    def interrupt(self, cpu, number, _):
        # No guest pathname is ever passed to the host filesystem.
        if number != 0x21:
            raise ValueError(f"Unexpected guest interrupt {number:02x}")
        ah = cpu.reg_read(UC_X86_REG_AH)
        cpu.reg_write(UC_X86_REG_EFLAGS, cpu.reg_read(UC_X86_REG_EFLAGS) & ~1)
        if ah == 0x3d:
            self.file_open = True
            cpu.reg_write(UC_X86_REG_AX, 5)
        elif ah == 0x3f:
            if not self.file_open or cpu.reg_read(UC_X86_REG_BX) != 5:
                raise ValueError("Invalid guest handle")
            n = min(len(self.song), cpu.reg_read(UC_X86_REG_CX))
            addr = cpu.reg_read(UC_X86_REG_DS)*16 + cpu.reg_read(UC_X86_REG_DX)
            if addr != SONG_SEG * 16:
                raise ValueError("Unexpected guest read destination")
            cpu.mem_write(addr, self.song[:n])
            cpu.reg_write(UC_X86_REG_AX, n)
        elif ah == 0x3e:
            self.file_open = False
        elif ah != 9:
            raise ValueError(f"Unsupported guest DOS function {ah:02x}")

    def call(self, ip, iret=False, dx=0):
        if time.monotonic() > self.deadline:
            raise TimeoutError("Driver capture time limit")
        cpu = self.cpu
        for r in (UC_X86_REG_CS, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS):
            cpu.reg_write(r, SEG)
        for r in (UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_CX,
                  UC_X86_REG_SI, UC_X86_REG_DI, UC_X86_REG_BP):
            cpu.reg_write(r, 0)
        cpu.reg_write(UC_X86_REG_DX, dx)
        cpu.reg_write(UC_X86_REG_EFLAGS, 0x202)
        stack = struct.pack("<HHH", RETURN_IP, SEG, 0x202) if iret else struct.pack("<H", RETURN_IP)
        sp = 0xf000 - len(stack)
        cpu.mem_write(BASE + sp, stack)
        cpu.reg_write(UC_X86_REG_SP, sp)
        cpu.reg_write(UC_X86_REG_IP, ip)
        cpu.emu_start(BASE + ip, BASE + RETURN_IP, count=200_000)
        if cpu.reg_read(UC_X86_REG_IP) != RETURN_IP:
            raise ValueError("Guest instruction limit exceeded")

    def run(self):
        seen = {}
        clocks = 0
        loop = None
        for step in range(125_000):
            # Sequencer cursors, remaining note ticks, nesting depths and loop stack.
            # Exclude free-running FM envelope/LFO phase, which need not repeat
            # at a musical loop boundary.
            state = (self.memory(0x13de, 34), self.memory(0x1422, 34),
                     self.memory(0x1488, 34), self.memory(0x15dc, 16),
                     self.memory(0x15ee, 0x110), self.memory(0x13da, 4))
            if state in seen:
                old_step, old_sample, old_index = seen[state]
                if self.sample-old_sample >= RATE:
                    loop = (old_sample, old_index)
                    break
            else:
                seen[state] = (step, self.sample, len(self.events))
            if len(seen) > 90_000:
                raise ValueError("No complete loop detected")
            # YM2608 Timer A uses (1024 - value) * 144 master clocks.
            value = (self.registers.get(0x24, 0) << 2) | (self.registers.get(0x25, 0) & 3)
            clocks += (1024 - value) * 144
            self.sample = (clocks * RATE + CLOCK//2)//CLOCK
            if self.sample > MAX_SECONDS*RATE:
                raise ValueError("No ending or loop detected within capture limit")
            self.call(0x4e3, iret=True)
            if self.primary_loop:
                start, end = self.primary_loop
                self.events = [e for e in self.events if e[0] < end]
                loop_index = next(i for i, e in enumerate(self.events) if e[0] >= start)
                loop = (start, loop_index)
                self.sample = end
                break
            if not (self.memory(0x12da, 1)[0] & 2):
                break
        else:
            raise ValueError("Capture step limit reached")
        if not any(r == 0x28 and v & 0xf0 for _, r, v in self.events):
            raise ValueError("No FM playback detected")
        return loop

    def vgm(self, loop):
        data = bytearray(0x100)
        data[:4] = b"Vgm "
        def set32(p, n):
            struct.pack_into("<I", data, p, n)
        set32(8, 0x171)
        set32(0x18, self.sample)
        set32(0x34, 0x100-0x34)
        set32(0x48, CLOCK)
        previous = 0
        def wait(target):
            nonlocal previous
            delta = target - previous
            while delta:
                n = min(delta, 65535)
                data.extend(struct.pack("<BH", 0x61, n))
                delta -= n
            previous = target
        for i, (sample, reg, value) in enumerate(self.events):
            if loop and i == loop[1]:
                wait(loop[0])
                set32(0x1c, len(data)-0x1c)
                set32(0x20, self.sample-loop[0])
            wait(sample)
            data.extend((0x57 if reg >= 256 else 0x56, reg & 255, value))
        wait(self.sample)
        data.append(0x66)
        set32(4, len(data)-4)
        return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("driver", type=Path)
    parser.add_argument("song", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.driver.stat().st_size != 7577 or args.song.stat().st_size >= MAX_FILE:
        raise ValueError("Invalid input size")
    driver = Driver(args.driver.read_bytes(), args.song.read_bytes())
    loop = driver.run()
    args.output.write_bytes(driver.vgm(loop))
    print(f"{driver.sample/RATE:.3f}s; loop: {driver.sample/RATE-loop[0]/RATE:.3f}s" if loop
          else f"{driver.sample/RATE:.3f}s; no loop")


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print(f"MBMUS: {exc}", file=sys.stderr)
        sys.exit(1)
