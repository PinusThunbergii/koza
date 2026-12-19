"""Run the T1 analog sequences on a synthetic Cortex-M4 with an ISPI model.

The model follows docs/codec-interface.md: device select through CR1, one
response word per frame, analog pages through register 0x60, and the
page 1 register 0x82 whose bit 15 flips on every full cycle. It checks the
exact write order of a full run and that every injected failure still ends
in the loader state. No T1 is involved.
"""
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

from unicorn import (UC_ARCH_ARM, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS,
                     UC_MODE_THUMB, Uc)
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP,
                               UC_CPU_ARM_CORTEX_M4)

ROOT = Path(__file__).resolve().parents[1]
RAM = 0x20000000
STOP = RAM + 0xF000
ISPI = 0x40008000
CR0, CR1, DR, SR, CPSR, IMSC, RIS, MIS = (ISPI + 4*i for i in range(8))
DMACR = ISPI + 0x24
CODEC = 0x40300000
TIMER = 0x40004004
PMU, ANALOG, PHY = 0x20a, 0x28a, 0x30a
OFF = 0x150200
RECORD = 0x3C07D000

# A synthetic 40-byte calibration record; the build names its CRC as the unit.
_BODY = struct.pack("<I", 3) + bytes(range(1, 29))
UNIT_RECORD = struct.pack("<II", 0x20BA80, zlib.crc32(_BODY)) + _BODY
OTHER_RECORD = UNIT_RECORD[:12] + bytes([UNIT_RECORD[12] ^ 1]) + UNIT_RECORD[13:]
OTHER_RECORD = OTHER_RECORD[:4] + struct.pack("<I", zlib.crc32(OTHER_RECORD[8:])) + OTHER_RECORD[8:]
UNIT_CRC = f"-DT1_UNIT_CRC={zlib.crc32(_BODY):#x}u"
# Calibration-derived codec words at loader values, and the fixed ones.
DRE_LOADER = {0xc8: 0xf000, 0xcc: 0xf000, 0x17c: 0x74ddacc, 0x1a4: 0x74ddacc,
              0x160: 0x22e4800, 0x188: 0x22e4800}
DRE_WORDS = (0xc8, 0xcc, 0xd0, 0xd8, 0xd4, 0xdc, 0x17c, 0x1a4, 0x1a8, 0x1c8, 0x1c4, 0x1e4,
             0x160, 0x188, 0x180, 0x184)

PAGE0 = {0x62: 0x10ea, 0x65: 0x0009, 0x66: 0x0094, 0x68: 0x1900, 0x69: 0x0100,
         0x82: 0x0000, 0x86: 0x8c00, 0x88: 0x078f, 0x89: 0x8000}
PAGE1 = {0x62: 0x70fd, 0x65: 0x02a5, 0x68: 0xa600, 0x82: 0x0000, 0x66: 0x304a,
         0x73: 0x0c78, 0x79: 0x00a0, 0x83: 0x1c00}

# Section 5a step 4, 5c, gate, 5d step 7 and 5e step 2, as (device, page, reg, value).
EXPECTED = [
    (PMU, None, 0x29, 0x3154), (PMU, None, 0x2a, 0x0010),
    (ANALOG, 0, 0x68, 0x1d00), (ANALOG, 1, 0x82, 0x0001), (ANALOG, 0, 0x65, 0x00f9),
    (ANALOG, 0, 0x66, 0x0094), (ANALOG, 0, 0x89, 0x8000), (ANALOG, 1, 0x82, 0x00c1),
    (ANALOG, 0, 0x66, 0x0194), (ANALOG, 0, 0x86, 0x8c00), (ANALOG, 0, 0x62, 0x10ea),
    (ANALOG, 0, 0x88, 0x078f),
    (ANALOG, 1, 0x73, 0x0c79), (ANALOG, 1, 0x79, 0x08a0),
    (ANALOG, 0, 0x86, 0x8c10), (ANALOG, 0, 0x86, 0x8c00),
    (ANALOG, 1, 0x79, 0x00a0), (ANALOG, 1, 0x73, 0x0c78),
    (ANALOG, 0, 0x66, 0x0094), (ANALOG, 0, 0x65, 0x0009), (ANALOG, 0, 0x66, 0x0094),
    (ANALOG, 0, 0x86, 0x8c00), (ANALOG, 1, 0x82, 0x0001), (ANALOG, 1, 0x82, 0x0000),
    (ANALOG, 0, 0x68, 0x1900),
    (PMU, None, 0x29, 0x0014), (PMU, None, 0x2a, 0x0000),
]


def build():
    with tempfile.TemporaryDirectory() as tmp:
        elf = Path(tmp) / "analog.elf"
        subprocess.run(["arm-none-eabi-gcc", "-std=c17", "-Os", "-mcpu=cortex-m4", "-mthumb",
                        "-mfloat-abi=soft", "-ffreestanding", "-nostdlib", "-Wall", "-Wextra",
                        "-Werror", "-Iboards/kz-t1", UNIT_CRC, "-Wl,-Ttext=0x20000000,-e,sim_begin",
                        "sim/analog_entry.c", "boards/kz-t1/analog.c", "boards/kz-t1/dre.c",
                        "boards/kz-t1/calibration.c",
                        "platform/bes3005/ispi.c", "-lgcc", "-o", elf], cwd=ROOT, check=True)
        binary = Path(tmp) / "analog.bin"
        subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, binary], check=True)
        symbols = {}
        for line in subprocess.check_output(["arm-none-eabi-nm", elf], text=True).splitlines():
            fields = line.split()
            if len(fields) == 3:
                symbols[fields[2]] = int(fields[0], 16)
        assert symbols["__bss_end__"] < RAM + 0x8000
        return binary.read_bytes(), symbols


class Board:
    def __init__(self, image, *, stuck=None, base82=0, record=UNIT_RECORD):
        code, self.symbols = image
        cpu = self.cpu = Uc(UC_ARCH_ARM, UC_MODE_MCLASS | UC_MODE_THUMB)
        cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M4)
        cpu.mem_map(RAM, 0x10000)
        cpu.mem_write(RAM, code)
        for base in (ISPI, CODEC, TIMER & ~4095, RECORD):
            cpu.mem_map(base, 4096)
        cpu.mem_write(RECORD, record)
        for offset, value in DRE_LOADER.items():
            self.put(CODEC + offset, value)
        for address, value in {CR0: 0x180300, CR1: PHY, SR: 7, CPSR: 2, RIS: 0xa,
                               CODEC + 0x8c: OFF, TIMER: 50}.items():
            self.put(address, value)
        self.pmu = {0x29: 0x016e, 0x2a: 0x0164}
        self.pages = [dict(PAGE0), dict(PAGE1)]
        self.pages[1][0x82] = base82
        self.page = 0
        self.writes = []
        self.stuck = stuck  # index of an analog or PMU write that does not take effect
        self.full = False
        self.noop = False
        self.pending = 0x1234  # stale word left by the loader
        cpu.hook_add(UC_HOOK_MEM_WRITE, self.on_write, begin=ISPI, end=ISPI + 4095)
        cpu.hook_add(UC_HOOK_MEM_READ, self.on_read, begin=ISPI, end=TIMER + 3)

    def get(self, address):
        return int.from_bytes(self.cpu.mem_read(address, 4), "little")

    def put(self, address, value):
        self.cpu.mem_write(address, struct.pack("<I", value & 0xffffffff))

    def on_read(self, cpu, access, address, size, value, data):
        if address == TIMER:
            self.put(TIMER, self.get(TIMER) - 1)
        elif address == DR:
            assert self.get(SR) & 4
            # Read hooks run before the load: supply the response, then empty the FIFO.
            self.put(DR, self.pending)
            self.put(SR, 3)

    def on_write(self, cpu, access, address, size, value, data):
        if address == CR1:
            assert self.get(SR) == 3 and value in (PMU, ANALOG, PHY)
        elif address == DR:
            assert self.get(SR) == 3 and self.get(CR0) == 0x180300
            # Write hooks run before the store, so the response is kept aside.
            self.pending = self.frame(self.get(CR1), value)
            self.put(SR, 7)
        else:
            raise AssertionError(hex(address))

    def frame(self, device, word):
        reg = (word >> 16) & 0xff
        read = word >> 24
        assert read in (0, 1) and (not read or not word & 0xffff)
        if device == PHY:
            assert read
            # The standalone entry probe reads every PHY register; the rest read 0.
            return {0x01: 0x58f9, 0x07: 0x0088}.get(reg, 0)
        if device == PMU:
            files, page = self.pmu, None
        else:
            if reg == 0x60:
                assert not read and word & 0xffff in (0xa000, 0xa010)
                self.page = (word & 0xffff) == 0xa010
                return 0
            files, page = self.pages[self.page], self.page
        if read:
            return files.get(reg, 0)
        value = word & 0xffff
        index = len(self.writes)
        self.writes.append((device, page, reg, value))
        if index == self.stuck:
            self.noop = files.get(reg) == value
            return 0
        if device == ANALOG and page == 1 and reg == 0x82:
            old = files[0x82]
            assert (value & 0x8000) == (old & 0x8000), "bit 15 forced"
            self.full |= (value & 0x7fff) == 0x00c1
            if self.full and (old & 0x7fff) == 1 and not value & 0x7fff:
                value ^= 0x8000
                self.full = False
        files[reg] = value
        return 0

    def call(self, name, arg=0):
        cpu = self.cpu
        cpu.reg_write(UC_ARM_REG_SP, STOP)
        cpu.reg_write(UC_ARM_REG_LR, STOP | 1)
        cpu.reg_write(UC_ARM_REG_R0, arg)
        cpu.emu_start(self.symbols["sim_" + name] | 1, STOP, count=5_000_000)
        assert cpu.reg_read(UC_ARM_REG_PC) == STOP
        return cpu.reg_read(UC_ARM_REG_R0)

    def loader_state(self, base82):
        page0 = dict(PAGE0)
        page1 = dict(PAGE1)
        assert self.pages[0] == page0, self.pages[0]
        assert self.pages[1][0x82] & 0x7fff == 0
        del page1[0x82]
        assert {k: v for k, v in self.pages[1].items() if k != 0x82} == page1
        assert self.get(CR1) == PHY and self.get(SR) == 3
        assert self.pmu in ({0x29: 0x016e, 0x2a: 0x0164}, {0x29: 0x0014, 0x2a: 0x0000})
        assert self.dre() == {o: DRE_LOADER.get(o, 0) for o in DRE_WORDS}, self.dre()

    def dre(self):
        return {o: self.get(CODEC + o) for o in DRE_WORDS}


def main():
    image = build()
    for base82 in (0, 0x8000):
        board = Board(image, base82=base82)
        assert board.call("begin", 1) == 0
        assert board.get(CODEC + 0xd0) == board.get(CODEC + 0xd8) == 0x10000809
        assert board.get(CODEC + 0x1e4) == 0x20d80000
        assert board.call("gate", 1) == 0 and board.pages[0][0x86] == 0x8c10
        assert board.call("gate", 0) == 0 and board.pages[0][0x86] == 0x8c00
        assert board.call("end") == 0
        expected = [(d, p, r, v | base82 if (p, r) == (1, 0x82) else v)
                    for d, p, r, v in EXPECTED]
        assert board.writes == expected, board.writes
        board.loader_state(base82)
        assert board.pages[1][0x82] == base82 ^ 0x8000
    print("PASS analog full cycle, exact order, bit 15 flips, DRE words applied and restored")
    # Another unit's record: the output path starts without DRE and the gate refuses.
    board = Board(image, record=OTHER_RECORD)
    assert board.call("begin", 1) == 36
    assert board.call("gate", 1) == 36 and board.pages[0][0x86] == 0x8c00
    board.call("end")
    board.loader_state(0)
    # Without output the microphone still starts, and the gate refuses.
    board = Board(image)
    assert board.call("begin", 0) == 0
    assert board.call("gate", 1) == 40 and board.pages[0][0x86] == 0x8c00
    assert board.call("end") == 40
    board.loader_state(0)
    print("PASS analog keeps the gate closed for another unit (36) and without output (40)")
    # A teardown fault after the gate opened: the gate is still closed first.
    board = Board(image)
    assert board.call("begin", 1) == 0 and board.call("gate", 1) == 0
    board.pmu[0x29] = 0x1111  # the PMU off check in t1_analog_end will fail
    board.call("end")
    assert board.pages[0][0x86] == 0x8c00
    print("PASS analog closes the gate before a failing teardown step")
    failures = retried = 0
    for stuck in range(len(EXPECTED) - 2):
        board = Board(image, stuck=stuck)
        status = board.call("begin", 1)
        if not status:
            status = board.call("gate", 1) or board.call("gate", 0)
        board.call("end")
        # Either the failure is reported or the same write was retried.
        assert (status or board.noop or
                board.writes.count(board.writes[stuck]) > EXPECTED.count(EXPECTED[stuck])), stuck
        retried += not status
        board.loader_state(0)
        failures += 1
    print(f"PASS analog cleanup after {failures} injected write failures, {retried} absorbed by a retry or an unchanged value")


if __name__ == "__main__":
    main()
