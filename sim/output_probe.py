"""Run the exact returning benchmark with only RAM and a read-only virtual timer."""
import hashlib
import struct
import wave
import zlib

from unicorn import UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB, UC_PROT_READ, Uc
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_M4)
from bridge import ROOT, TIMER

ENTRY = 0x20006000
REPORT = 0x20007800
END = 0x20007ffc


def reference():
    with wave.open(str(ROOT / "build/koza-stereo.wav"), "rb") as wav:
        assert wav.getparams()[:4] == (2, 2, 48000, 144000)
        crc = 0
        values = []
        for _ in range(3):
            samples = wav.readframes(48000)
            assert len(samples) == 192000
            crc = zlib.crc32(samples, crc)
            values.append(crc)
    return values


def main():
    code = (ROOT / "build/arm/output_probe.bin").read_bytes()
    assert 0 < len(code) <= REPORT - ENTRY - 128
    cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M4)
    cpu.mem_map(ENTRY, 8192)
    cpu.mem_map(TIMER & ~4095, 4096, UC_PROT_READ)
    cpu.mem_write(ENTRY, code)
    cpu.mem_write(REPORT, bytes([0xff])*32)
    cpu.reg_write(UC_ARM_REG_SP, END - 4)
    cpu.reg_write(UC_ARM_REG_LR, END | 1)
    cpu.emu_start(ENTRY | 1, END, count=90000000)
    assert cpu.reg_read(UC_ARM_REG_PC) == END
    assert cpu.reg_read(UC_ARM_REG_R0) == 0x4b4f5554
    assert cpu.reg_read(UC_ARM_REG_SP) == END - 4
    report = struct.unpack("<8I", cpu.mem_read(REPORT, 32))
    assert list(report[:3]) == reference() and not any(report[3:]), report
    print("PASS", hashlib.sha256(code).hexdigest(), *(hex(x) for x in report[:3]))


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run with assertions enabled")
    main()
