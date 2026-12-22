#!/usr/bin/env python3
"""Wrap a koza-headset RAM image for the flash switch (core/flash_image.h).

    tools/flash_image.py IMAGE.elf IMAGE.bin OUT.bin    pack
    tools/flash_image.py --check OUT.bin                 print and verify a packed image

The payload is the RAM image the bench loads, starting at its first section;
the switch copies it there and calls koza_usb_main with the stack at
MEM_STACK_TOP, where the bench's caller stack ends (memory_map.h).
"""
import struct
import subprocess
import sys
import zlib

from memory_map import MEM

MAGIC, VERSION = 0x415A4F4B, 1
RAM_LOW, RAM_HIGH = MEM["MEM_IMAGE"], MEM["MEM_IMAGE_END"]
STACK = MEM["MEM_STACK_TOP"]


def symbols(elf):
    out = subprocess.check_output(["arm-none-eabi-nm", elf], text=True)
    return {f[2]: int(f[0], 16) for f in (line.split() for line in out.splitlines()) if len(f) == 3}


def first_load_address(elf):
    out = subprocess.check_output(["arm-none-eabi-objdump", "-h", elf], text=True)
    lines = out.splitlines()
    for i, line in enumerate(lines):
        f = line.split()
        if len(f) >= 7 and f[0].isdigit() and "ALLOC" in lines[i + 1]:
            return int(f[3], 16)
    raise SystemExit("no loadable section")


def pack(elf, image, out):
    payload = open(image, "rb").read()
    payload += b"\0" * (-len(payload) % 4)
    load = first_load_address(elf)
    entry = symbols(elf)["koza_usb_main"] | 1
    words = [MAGIC, VERSION, load, len(payload), entry, STACK, zlib.crc32(payload)]
    head = struct.pack("<7I", *words)
    blob = head + struct.pack("<I", zlib.crc32(head)) + payload
    check(blob)
    open(out, "wb").write(blob)
    print(f"{out}: load {load:#x}, {len(payload)} bytes, entry {entry:#x}, crc {words[6]:#010x}")


def check(blob):
    magic, version, load, length, entry, stack, crc, head_crc = struct.unpack_from("<8I", blob)
    payload = blob[32:32 + length]
    assert magic == MAGIC and version == VERSION, "magic"
    assert head_crc == zlib.crc32(blob[:28]), "header crc"
    assert RAM_LOW <= load and load % 4 == 0 and 0 < length and length % 4 == 0, "load"
    assert load + length <= RAM_HIGH, "image reaches the RX slots"
    assert entry & 1 and load <= entry & ~1 < load + length, "entry"
    assert RAM_LOW < stack <= RAM_HIGH and stack % 8 == 0, "stack"
    assert len(payload) == length and crc == zlib.crc32(payload), "payload crc"
    return load, length, entry, stack


if __name__ == "__main__":
    if sys.argv[1:2] == ["--check"]:
        load, length, entry, stack = check(open(sys.argv[2], "rb").read())
        print(f"PASS flash image: load {load:#x}, {length} bytes, entry {entry:#x}, stack {stack:#x}")
    else:
        pack(*sys.argv[1:4])
