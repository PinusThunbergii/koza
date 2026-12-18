#!/usr/bin/env python3
"""Diagnostic codec register access on a headset_peek_dry session (HID report 4).

    tools/koza_peek.py read ADDR [COUNT]     read COUNT words (default 1)
    tools/koza_peek.py write ADDR VALUE      write a word, print the read-back

Addresses are absolute (0x40300000 is the codec). The image only reaches the
codec block 0x40300000-0x4030ffff and CMU 0x40000000-0x400000ff.
"""
import fcntl
import struct
import sys

from koza_ctl import find, ioc_feature

REPORT = 4


def access(dev, at, value=0, write=False):
    fcntl.ioctl(dev, ioc_feature(6, 9), struct.pack("<BII", REPORT, at | (1 if write else 0), value))
    buf = bytearray(struct.pack("<BII", REPORT, 0, 0))
    fcntl.ioctl(dev, ioc_feature(7, 9), buf)
    got_at, word = struct.unpack_from("<II", buf, 1)
    if got_at != at:
        raise OSError(f"address {at:#x} refused (device holds {got_at:#x})")
    return word


def main(argv):
    if len(argv) < 3 or argv[1] not in ("read", "write"):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    path = find()
    if not path:
        print("koza-headset HID not found", file=sys.stderr)
        return 1
    at = int(argv[2], 0)
    with open(path, "r+b", buffering=0) as dev:
        if argv[1] == "write":
            print(f"{at:08x} {access(dev, at, int(argv[3], 0), True):08x}")
            return 0
        count = int(argv[3], 0) if len(argv) > 3 else 1
        for i in range(count):
            a = at + 4 * i
            print(f"{a:08x} {access(dev, a):08x}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
