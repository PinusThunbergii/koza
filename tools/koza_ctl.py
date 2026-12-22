#!/usr/bin/env python3
"""Read or set koza-headset settings over HID.

    tools/koza_ctl.py                 print the equalizer preset and transparency level
    tools/koza_ctl.py eq warm         select flat, warm or clear (or 0, 1, 2)
    tools/koza_ctl.py level 12        transparency off, 6, 12 or 18 dB (or 0, 1, 2, 3)
    tools/koza_ctl.py hum off         mains hum filter on the recording, on or off
    tools/koza_ctl.py mic -10         microphone volume in dB, -60 to +20 (0 is the stock level), or mute / unmute
    tools/koza_ctl.py stock           end the session: from flash T1 restarts in the stock firmware,
                                      loaded into RAM Koza returns to the bench loader

The settings are one-byte HID feature reports on the headset's hidraw node
(cafe:4b5c): report 2 the equalizer preset, report 3 the transparency level,
report 5 the hum filter. `stock` writes 0xee to report 3, which Koza takes
as the end of the session.
Needs read and write access to /dev/hidraw*. The microphone volume is the
card's USB capture control. When PipeWire runs it is set through the Koza
source node (wpctl), so WirePlumber stores it and restores it in the next
session; without PipeWire it is set through ALSA (libasound). Either way it is
read back from ALSA.
"""
import ctypes
import ctypes.util
import fcntl
import glob
import json
import os
import subprocess
import sys
import time

SETTINGS = {
    "eq": (2, ("flat", "warm", "clear")),
    "level": (3, ("off", "6", "12", "18")),
    "hum": (5, ("off", "on")),
    "noise": (6, ("off", "on", "spectral")),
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


def card():
    with open("/proc/asound/cards") as cards:
        for line in cards:
            if "Koza" in line and line.split()[0].isdigit():
                return int(line.split()[0])
    return None


MIC_TOP_DB = 20  # the capture control's maximum, PipeWire's 100 %


def pipewire_source():
    """The id of PipeWire's Koza capture node, or None without PipeWire."""
    try:
        nodes = json.loads(subprocess.run(["pw-dump"], capture_output=True, timeout=5,
                                          check=True).stdout)
    except (OSError, subprocess.SubprocessError, ValueError):
        return None
    for node in nodes:
        props = node.get("info", {}).get("props", {}) if node.get("type", "").endswith("Node") else {}
        if props.get("media.class") == "Audio/Source" and "Koza" in props.get("node.name", ""):
            return node["id"]
    return None


def mic_pipewire(node, arg):
    """Set the volume through WirePlumber, which then keeps it for the device."""
    if arg in ("mute", "unmute"):
        commands = [["wpctl", "set-mute", str(node), "0" if arg == "unmute" else "1"]]
    else:
        db = min(max(float(arg), -60.0), MIC_TOP_DB)
        # wpctl takes a cubic volume; the node maps its linear amplitude onto
        # the control's dB range with 100 % at the top.
        cubic = (10 ** ((db - MIC_TOP_DB) / 20)) ** (1 / 3)
        commands = [["wpctl", "set-volume", str(node), f"{cubic:.6f}"],
                    ["wpctl", "set-mute", str(node), "0"]]
    for command in commands:
        if subprocess.run(command, timeout=5).returncode:
            return False
    time.sleep(0.3)  # let the node write the control before it is read back
    return True


def mic(arg):
    """Set (arg not None) and print the capture volume of the Koza card."""
    number = card()
    if number is None:
        print("Koza sound card not found", file=sys.stderr)
        return 1
    if arg is not None:
        node = pipewire_source()
        if node is not None:
            if not mic_pipewire(node, arg):
                print("cannot set the microphone volume through PipeWire", file=sys.stderr)
                return 1
            arg = None
    lib = ctypes.CDLL(ctypes.util.find_library("asound") or "libasound.so.2")
    for name in ("snd_mixer_first_elem", "snd_mixer_elem_next", "snd_mixer_selem_get_name"):
        getattr(lib, name).restype = ctypes.c_void_p
    lib.snd_mixer_elem_next.argtypes = [ctypes.c_void_p]
    for name in ("snd_mixer_selem_has_capture_volume", "snd_mixer_selem_set_capture_dB_all",
                 "snd_mixer_selem_set_capture_switch_all", "snd_mixer_selem_get_capture_dB",
                 "snd_mixer_selem_get_capture_switch", "snd_mixer_selem_get_name"):
        getattr(lib, name).argtypes = None
    mixer = ctypes.c_void_p()
    if lib.snd_mixer_open(ctypes.byref(mixer), 0) < 0:
        return 1
    try:
        if (lib.snd_mixer_attach(mixer, f"hw:{number}".encode()) < 0
                or lib.snd_mixer_selem_register(mixer, None, None) < 0 or lib.snd_mixer_load(mixer) < 0):
            print("cannot open the Koza mixer", file=sys.stderr)
            return 1
        elem = lib.snd_mixer_first_elem(mixer)
        while elem and not lib.snd_mixer_selem_has_capture_volume(ctypes.c_void_p(elem)):
            elem = lib.snd_mixer_elem_next(ctypes.c_void_p(elem))
        if not elem:
            print("no capture volume on the Koza card", file=sys.stderr)
            return 1
        elem = ctypes.c_void_p(elem)
        if arg in ("mute", "unmute"):
            err = lib.snd_mixer_selem_set_capture_switch_all(elem, int(arg == "unmute"))
        elif arg is not None:
            err = lib.snd_mixer_selem_set_capture_dB_all(elem, ctypes.c_long(round(float(arg) * 100)), 0)
            if err >= 0:
                err = lib.snd_mixer_selem_set_capture_switch_all(elem, 1)
        else:
            err = 0
        db, on = ctypes.c_long(), ctypes.c_int()
        if err < 0 or lib.snd_mixer_selem_get_capture_dB(elem, 0, ctypes.byref(db)) < 0:
            print("cannot set the microphone volume", file=sys.stderr)
            return 1
        lib.snd_mixer_selem_get_capture_switch(elem, 0, ctypes.byref(on))
        print(f"mic {db.value / 100:g} dB" + ("" if on.value else " muted"))
        return 0
    finally:
        lib.snd_mixer_close(mixer)


def show(name, value):
    names = SETTINGS[name][1]
    return names[value] if value < len(names) else f"unknown ({value})"


def main(argv):
    args = argv[1:]
    if args and args[0] == "mic" and len(args) <= 2:
        return mic(args[1] if len(args) == 2 else None)
    if args == ["stock"]:
        path = find()
        if not path:
            print("koza-headset HID not found", file=sys.stderr)
            return 1
        with open(path, "r+b", buffering=0) as dev:
            fcntl.ioctl(dev, ioc_feature(6, 2), bytes([3, 0xee]))
        print("stock: requested; the Koza session ends")
        return 0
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
            return 0 if got == value or args[0] in ("level", "hum", "noise") else 1
        for name, (report, _) in SETTINGS.items():
            print(name, show(name, get(dev, report)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
