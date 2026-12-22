"""Run the flash switch (platform/bes3005/boot/switch.c) on a synthetic Cortex-M4.

Flash is mapped twice, as on BEST3005: the execute alias 0x0c000000 runs the
switch from slot B, the data alias 0x3c000000 holds the two Koza image slots.
The boot mode register stores writes two bits higher, as measured on T1
(docs/codec-interface.md section 10). Reaching slot A's entry counts as
"stock", reaching the image's entry as "Koza". No T1 is involved.
"""
from pathlib import Path
import struct
import sys
import zlib

from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_MSP, UC_ARM_REG_PC, UC_ARM_REG_SP

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build"
sys.path.insert(0, str(ROOT / "tools"))
from memory_map import MEM  # noqa: E402
import flash_image  # noqa: E402

FLASHX, FLASH, SIZE = MEM["MEM_FLASH_EXEC"], MEM["MEM_FLASH_DATA"], 0x80000
SLOT_B, KOZA, KOZA_1 = MEM["MEM_FLASH_SLOT_B"], MEM["MEM_FLASH_KOZA"], MEM["MEM_FLASH_KOZA_1"]
STOCK_ENTRY = FLASHX + MEM["MEM_FLASH_SLOT_A"] + 16
RAM = MEM["MEM_SRAM"]
TRAIL = MEM["MEM_SWITCH_TRAIL_4"]  # the switch trail copy inside the image
LOADER = {0x04: 0xFFFFFF, 0x08: 0x3F, 0x2C: 0xC0}  # pads as the loader leaves them


class Board:
    def __init__(self, image, key=False, bootmode=0x2, image_1=b""):
        self.cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        flash = bytearray(b"\xff" * SIZE)
        switch = (OUT / "switch.bin").read_bytes()
        flash[SLOT_B:SLOT_B + len(switch)] = switch
        flash[KOZA:KOZA + len(image)] = image
        flash[KOZA_1:KOZA_1 + len(image_1)] = image_1
        for base in (FLASHX, FLASH):
            self.cpu.mem_map(base, SIZE)
            self.cpu.mem_write(base, bytes(flash))
        self.cpu.mem_map(RAM, 0x28000)
        self.key, self.bootmode = key, bootmode
        self.cmu, self.pads, self.wdt = {}, dict(LOADER), {}
        self.cpu.mmio_map(0x40000000, 0x1000, self.cmu_read, None, self.cmu_write, None)
        self.cpu.mmio_map(0x40001000, 0x1000, self.gpio_read, None, lambda *a: None, None)
        self.cpu.mmio_map(0x40002000, 0x1000, lambda u, o, s, d: self.wdt.get(o, 0), None,
                          lambda u, o, s, v, d: self.wdt.__setitem__(o, v), None)
        # NVIC and SysTick: written by the switch, never read back.
        self.cpu.mmio_map(0xE000E000, 0x1000, lambda u, o, s, d: 0, None, lambda *a: None, None)
        self.cpu.mmio_map(0x4000D000, 0x1000, lambda u, o, s, d: self.pads.get(o, 0), None,
                          lambda u, o, s, v, d: self.pads.__setitem__(o, v), None)
        self.cpu.hook_add(UC_HOOK_CODE, self.stop, begin=STOCK_ENTRY, end=STOCK_ENTRY)
        # Koza runs from 0x20006000 up; the switch itself copies its code to 0x20005000.
        self.cpu.hook_add(UC_HOOK_CODE, self.stop, begin=RAM + 0x6000, end=RAM + 0x28000)
        self.result = None

    def cmu_read(self, uc, offset, size, data):
        return self.bootmode if offset == 0x50 else self.cmu.get(offset, 0)

    def cmu_write(self, uc, offset, size, value, data):
        if offset == 0x50:
            self.bootmode = ((value << 2) & 0xFFFFFFF0) | (self.bootmode & 0xF)
        else:
            self.cmu[offset] = value

    def gpio_read(self, uc, offset, size, data):
        if offset != 0x50:
            return 0
        pulled = self.pads[0x2C] & 0x10 and not self.pads[0x04] & 0xF0000
        return 0xFFFFFFEF if self.key and pulled else 0xFFFFFFFF if pulled else 0xFFFFFFEF

    def stop(self, uc, address, size, data):
        self.result = "stock" if address == STOCK_ENTRY else "koza"
        self.pc = address
        uc.emu_stop()

    def run(self):
        self.cpu.reg_write(UC_ARM_REG_SP, RAM + 0x27000)
        self.cpu.reg_write(UC_ARM_REG_LR, 0xFFFFFFFF)
        self.cpu.emu_start((FLASHX + SLOT_B + 0x10) | 1, 0, count=20_000_000)
        assert self.result, "switch did not hand over"
        assert self.pads == LOADER, f"pads not restored: {self.pads}"
        return self.result


def version_1(image):
    """The same image with the version 1 header the first switch read."""
    h = flash_image.check(image)
    payload = image[h["size"]:h["size"] + h["length"]]
    head = struct.pack("<7I", flash_image.MAGIC, 1, h["load"], h["length"], h["entry"], h["stack"],
                       h["crc"])
    return head + struct.pack("<I", zlib.crc32(head)) + payload


def corrupt(image):
    bad = bytearray(image)
    bad[len(image) // 2] ^= 1
    return bytes(bad)


def main():
    image = (OUT / "koza_flash.bin").read_bytes()
    h = flash_image.check(image)
    load, length, entry, stack = h["load"], h["length"], h["entry"], h["stack"]
    payload = image[h["size"]:h["size"] + length]

    board = Board(image)
    assert board.run() == "koza" and board.pc == entry & ~1, hex(board.pc)
    assert board.cpu.reg_read(UC_ARM_REG_MSP) == stack
    # The switch leaves its trail at TRAIL after the copy and the CRC check;
    # the image keeps those bytes as an empty gap (headset.lds).
    got = bytes(board.cpu.mem_read(load, length))
    gap = slice(TRAIL - load, TRAIL - load + 32)
    assert payload[gap] == bytes(32), "the image uses the switch's trail"
    assert got[:gap.start] == payload[:gap.start] and got[gap.stop:] == payload[gap.stop:]
    assert struct.unpack_from("<I", got, gap.start)[0] == 0x4B5A4231  # "1BZK"
    assert board.bootmode & 1 << 31 and board.bootmode & 0xF == 0x2
    assert board.wdt == {0xC00: 0x1ACCE551, 0x000: 32000, 0x008: 3}, board.wdt
    print(f"PASS switch: good image copied to {load:#x} ({length} bytes), watchdog armed, "
          f"bit 31 set, entry {entry:#x} with MSP {stack:#x}")

    board = Board(image, key=True)
    assert board.run() == "stock" and not board.bootmode & 1 << 31 and not board.wdt
    print("PASS switch: key held at power-up starts slot A, nothing armed")

    board = Board(image, bootmode=0x2 | 1 << 31)
    assert board.run() == "stock" and board.bootmode == 0x2 and not board.wdt
    print("PASS switch: an unhealthy previous start (bit 31) starts slot A and clears the bit")

    assert Board(corrupt(image)).run() == "stock"
    assert Board(b"").run() == "stock"
    bad = bytearray(image)
    bad[20] ^= 4  # stack word, header CRC no longer matches
    assert Board(bytes(bad)).run() == "stock"
    print("PASS switch: corrupt payload, blank flash and a changed header start slot A")

    def trail(board):
        return struct.unpack_from("<8I", board.cpu.mem_read(TRAIL, 32))

    # Two slots: the image's sequence decides. Mark which slot ran by its entry
    # word: same code, different sequence, so the trail tells them apart.
    newer, older = flash_image.with_sequence(image, 5), flash_image.with_sequence(image, 4)
    for slot0, slot1, want in ((older, newer, 1), (newer, older, 0), (b"", image, 1),
                               (version_1(image), newer, 1), (newer, version_1(image), 0)):
        board = Board(slot0, image_1=slot1)
        assert board.run() == "koza"
        t = trail(board)
        assert t[1] >> 4 & 1 == want and t[1] & 8, (hex(t[1]), want)
    print("PASS switch: of two slots the higher sequence starts; version 1 counts as 0")

    board = Board(older, image_1=corrupt(newer))
    assert board.run() == "koza" and trail(board)[1] >> 4 & 1 == 0 and trail(board)[4] == 4
    board = Board(corrupt(newer), image_1=older)
    assert board.run() == "koza" and trail(board)[1] >> 4 & 1 == 1
    assert Board(corrupt(older), image_1=corrupt(newer)).run() == "stock"
    print("PASS switch: a newer image with a bad payload falls back to the older slot; "
          "two bad ones start slot A")


if __name__ == "__main__":
    main()
