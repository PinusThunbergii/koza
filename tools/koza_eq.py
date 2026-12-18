#!/usr/bin/env python3
"""Read or select the koza-headset equalizer preset over HID.

    tools/koza_eq.py            print the current preset
    tools/koza_eq.py warm       select flat, warm or clear (or 0, 1, 2)

The preset is HID feature report 2 on the headset's hidraw node
(cafe:4b5c). Needs read and write access to /dev/hidraw*.
"""
import fcntl
import glob
import os
import sys

PRESETS = ("flat", "warm", "clear")
REPORT = 2


def ioc_feature(number, length):
    # _IOC(_IOC_READ | _IOC_WRITE, 'H', number, length)
    return (3 << 30) | (length << 16) | (ord("H") << 8) | number


def find():
    for node in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        with open(os.path.join(node, "device/uevent")) as uevent:
            if "HID_ID=0003:0000CAFE:00004B5C" in uevent.read().upper():
                return "/dev/" + os.path.basename(node)
    return None


def main(argv):
    if len(argv) > 2 or (len(argv) == 2 and argv[1] not in PRESETS + ("0", "1", "2")):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    path = find()
    if not path:
        print("koza-headset HID not found", file=sys.stderr)
        return 1
    with open(path, "r+b", buffering=0) as dev:
        if len(argv) == 2:
            preset = int(argv[1]) if argv[1].isdigit() else PRESETS.index(argv[1])
            fcntl.ioctl(dev, ioc_feature(6, 2), bytes([REPORT, preset]))
        buf = bytearray([REPORT, 0xff])
        fcntl.ioctl(dev, ioc_feature(7, 2), buf)
    if buf[1] >= len(PRESETS):
        print(f"unexpected preset {buf[1]}", file=sys.stderr)
        return 1
    print(PRESETS[buf[1]])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
