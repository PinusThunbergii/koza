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

MAGIC, VERSION, VERSION_1 = 0x415A4F4B, 2, 1
HEADER = 36  # version 2: nine words; version 1: eight, no sequence
RAM_LOW, RAM_HIGH = MEM["MEM_IMAGE"], MEM["MEM_IMAGE_END"]
STACK = MEM["MEM_STACK_TOP"]
SLOTS = (MEM["MEM_FLASH_KOZA"], MEM["MEM_FLASH_KOZA_1"])
SLOT_SIZE = MEM["MEM_FLASH_KOZA_SIZE"]


def symbols(elf):
    out = subprocess.check_output(["arm-none-eabi-nm", elf], text=True)
    return {f[2]: int(f[0], 16) for f in (line.split() for line in out.splitlines()) if len(f) == 3}


def first_load_address(elf):
    out = subprocess.check_output(["arm-none-eabi-objdump", "-h", elf], text=True)
    lines = out.splitlines()
    for i, line in enumerate(lines):
        f = line.split()
        if len(f) >= 7 and f[0].isdigit() and "ALLOC" in lines[i + 1]:
            return int(f[4], 16)  # the LMA: the code runs at its code-bus alias
    raise SystemExit("no loadable section")


def seal(load, payload, entry, stack, sequence=0):
    """A version 2 image: header and payload."""
    words = [MAGIC, VERSION, load, len(payload), entry, stack, zlib.crc32(payload), sequence]
    head = struct.pack("<8I", *words)
    return head + struct.pack("<I", zlib.crc32(head)) + payload


def pack(elf, image, out):
    payload = open(image, "rb").read()
    payload += b"\0" * (-len(payload) % 4)
    load = first_load_address(elf)
    # The switch jumps to the entry where it copied the image: the system-bus
    # address. The code is linked at its code-bus alias and runs either way.
    entry = symbols(elf)["koza_usb_main"] - MEM["MEM_SRAM_CODE"] + MEM["MEM_SRAM"] | 1
    blob = seal(load, payload, entry, STACK)
    info = check(blob)
    open(out, "wb").write(blob)
    print(f"{out}: load {load:#x}, {len(payload)} bytes, entry {entry:#x}, crc {info['crc']:#010x}")


def header(blob):
    """The header fields, or None if the magic or version is unknown or its CRC is wrong."""
    if len(blob) < 32:
        return None
    magic, version = struct.unpack_from("<2I", blob)
    if magic != MAGIC or version not in (VERSION, VERSION_1):
        return None
    if version == VERSION:
        if len(blob) < HEADER:
            return None
        *words, head_crc = struct.unpack_from("<9I", blob)
        size, covered = HEADER, 32
    else:
        *words, head_crc = struct.unpack_from("<8I", blob)
        words.append(0)
        size, covered = 32, 28
    if head_crc != zlib.crc32(blob[:covered]):
        return None
    keys = ("magic", "version", "load", "length", "entry", "stack", "crc", "sequence")
    return dict(zip(keys, words), size=size)


def with_sequence(blob, sequence):
    """The same version 2 image with another sequence."""
    h = check(blob)
    assert h["version"] == VERSION, "only version 2 images carry a sequence"
    payload = blob[h["size"]:h["size"] + h["length"]]
    return seal(h["load"], payload, h["entry"], h["stack"], sequence)


def check(blob):
    h = header(blob)
    assert h, "magic, version or header crc"
    load, length, entry, stack = h["load"], h["length"], h["entry"], h["stack"]
    payload = blob[h["size"]:h["size"] + length]
    assert RAM_LOW <= load and load % 4 == 0 and 0 < length and length % 4 == 0, "load"
    assert load + length <= RAM_HIGH, "image reaches the RX slots"
    assert entry & 1 and load <= entry & ~1 < load + length, "entry"
    assert RAM_LOW < stack <= RAM_HIGH and stack % 8 == 0, "stack"
    assert len(payload) == length and h["crc"] == zlib.crc32(payload), "payload crc"
    assert h["size"] + length <= SLOT_SIZE, "image larger than a flash slot"
    return h


if __name__ == "__main__":
    if sys.argv[1:2] == ["--check"]:
        h = check(open(sys.argv[2], "rb").read())
        print(f"PASS flash image: version {h['version']}, load {h['load']:#x}, {h['length']} bytes, "
              f"entry {h['entry']:#x}, stack {h['stack']:#x}")
    else:
        pack(*sys.argv[1:4])
