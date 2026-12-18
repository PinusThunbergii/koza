#!/usr/bin/env python3
"""Read or set koza-headset settings over HID.

    tools/koza_ctl.py                 print the equalizer preset and transparency level
    tools/koza_ctl.py eq warm         select flat, warm or clear (or 0, 1, 2)
    tools/koza_ctl.py level 12        transparency off, 6, 12 or 18 dB (or 0, 1, 2, 3)

The settings are one-byte HID feature reports on the headset's hidraw node
(cafe:4b5c): report 2 the equalizer preset, report 3 the transparency level.
Needs read and write access to /dev/hidraw*.
"""
import fcntl
import glob
import os
import sys

SETTINGS = {
    "eq": (2, ("flat", "warm", "clear")),
    "level": (3, ("off", "6", "12", "18")),
}


def ioc_feature(number, length):
    # _IOC(_IOC_READ | _IOC_WRITE, 'H', number, length)
    return (3 << 30) | (length << 16) | (ord("H") << 8) | number


def find():
    for node in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        with open(os.path.join(node, "device/uevent")) as uevent:
            if "HID_ID=0003:0000CAFE:00004B5C" in uevent.read().upper():
                return "/dev/" + os.path.basename(node)
    return None


def get(dev, report):
    buf = bytearray([report, 0xff])
    fcntl.ioctl(dev, ioc_feature(7, 2), buf)
    return buf[1]


def show(name, value):
    names = SETTINGS[name][1]
    return names[value] if value < len(names) else f"unknown ({value})"


def main(argv):
    args = argv[1:]
    if args and (len(args) != 2 or args[0] not in SETTINGS):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    if args:
        report, names = SETTINGS[args[0]]
        value = names.index(args[1]) if args[1] in names else int(args[1]) if args[1].isdigit() else -1
        if not 0 <= value < len(names):
            print(__doc__.strip(), file=sys.stderr)
            return 2
    path = find()
    if not path:
        print("koza-headset HID not found", file=sys.stderr)
        return 1
    with open(path, "r+b", buffering=0) as dev:
        if args:
            fcntl.ioctl(dev, ioc_feature(6, 2), bytes([report, value]))
            got = get(dev, report)
            print(args[0], show(args[0], got))
            # The level is applied on the device's next poll.
            return 0 if got == value or args[0] == "level" else 1
        for name, (report, _) in SETTINGS.items():
            print(name, show(name, get(dev, report)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
