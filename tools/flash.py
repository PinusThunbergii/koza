#!/usr/bin/env python3
"""Write Koza into T1's flash (docs/flashing.md).

    tools/flash.py status              what runs, the two image slots, the switch, the marker
    tools/flash.py update --yes        build/koza_flash.bin into the older image slot, through the
                                       Koza that runs now; then restart into it
    tools/flash.py install --yes       through the download loader: start build/koza_ram.bin, then
                                       write the switch (build/switch.bin) if it differs, the image
                                       into the older slot and the slot B marker; then restart
    tools/flash.py ram                 start build/koza_ram.bin through the download loader and
                                       leave it running; writes nothing
    tools/flash.py boot-stock --yes    through the download loader: the update loader starts
                                       slot A (stock) again; Koza stays in flash, unused

Koza does every flash write itself (HID feature report 7, platform/bes3005/usb/update.h). The
Koza started from flash may write only the image slots; the switch and the marker need the RAM
build, which this tool starts through the chip's download loader. An image goes into the slot
that does not hold the newest one: its payload first, its header last, so the switch never
sees half an image; the newest is kept until the next update. Nothing outside the image slots,
the first sector of slot B and the marker sector is written; the update loader, slot A (stock),
the codec calibration and the factory data are refused by the firmware itself.

Needs read and write access to /dev/hidraw* (cafe:4b5c) and, for the download loader, to the
USB device nodes of be57:0238 and be57:0101.
"""
import argparse
import ctypes
import errno
import fcntl
import glob
import os
import struct
import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import flash_image  # noqa: E402
import koza_ctl  # noqa: E402
from memory_map import MEM  # noqa: E402

BUILD = ROOT / "build"
SLOTS, SLOT_SIZE = flash_image.SLOTS, flash_image.SLOT_SIZE
SWITCH_AT, MARKER_SECTOR, MARKER_AT = MEM["MEM_FLASH_SLOT_B"], MEM["MEM_FLASH_MARKER"], MEM["MEM_FLASH_MARKER_WORD"]
LOADER_MARKER_A = 0x4004  # the update loader reads this word before 0x5004
SECTOR, PAGE, CHUNK = 0x1000, 0x100, 48
BBBB, AAAA = b"BBBB", b"AAAA"


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


class Stop(Exception):
    pass


class NoUpdate(Stop):
    pass


# ---------------------------------------------------------------- USB devices

def devices(vid_pid):
    out = []
    for p in glob.glob("/sys/bus/usb/devices/*"):
        if ":" in os.path.basename(p):
            continue
        try:
            ids = (Path(p, "idVendor").read_text().strip(), Path(p, "idProduct").read_text().strip())
        except OSError:
            continue
        if ids == vid_pid:
            out.append(p)
    return out


def node(path):
    bus, dev = (int(Path(path, n).read_text()) for n in ("busnum", "devnum"))
    return f"/dev/bus/usb/{bus:03d}/{dev:03d}"


def wait_for(vid_pid, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        found = devices(vid_pid)
        if found:
            return found[0]
        time.sleep(0.05)
    return None


USBDEVFS_CONTROL, USBDEVFS_BULK, USBDEVFS_DISCONNECT_CLAIM = 0xC0185500, 0xC0185502, 0x8108551B


class Ctrl(ctypes.Structure):
    _fields_ = [("type", ctypes.c_uint8), ("req", ctypes.c_uint8), ("value", ctypes.c_uint16),
                ("index", ctypes.c_uint16), ("length", ctypes.c_uint16),
                ("timeout", ctypes.c_uint32), ("data", ctypes.c_void_p)]


class Bulk(ctypes.Structure):
    _fields_ = [("ep", ctypes.c_uint), ("len", ctypes.c_uint), ("timeout", ctypes.c_uint),
                ("data", ctypes.c_void_p)]


class DisconnectClaim(ctypes.Structure):
    _fields_ = [("iface", ctypes.c_uint), ("flags", ctypes.c_uint), ("driver", ctypes.c_char * 256)]


def control(fd, rtype, req, value, data_or_length, timeout_ms=1500):
    if isinstance(data_or_length, int):
        buf = ctypes.create_string_buffer(data_or_length)
        length = data_or_length
    else:
        buf = ctypes.create_string_buffer(bytes(data_or_length), max(1, len(data_or_length)))
        length = len(data_or_length)
    n = fcntl.ioctl(fd, USBDEVFS_CONTROL, Ctrl(rtype, req, value, 0, length, timeout_ms,
                                                 ctypes.addressof(buf)))
    return buf.raw[:n]


# ---------------------------------------------------------------- stock firmware

def stock_to_loader(path):
    """The stock firmware's vendor requests: a text command OUT, its answer IN (T1, bench)."""
    fd = os.open(node(path), os.O_RDWR)
    try:
        def command(text):
            control(fd, 0x40, 0, 0, text.encode())
            return control(fd, 0xC0, 0, 0, 240).decode("ascii", "replace")
        answer = command("FW_UPDATE")
        if answer != "1":
            raise Stop(f"stock firmware answered FW_UPDATE with {answer!r}; replug the headphones")
        try:
            command("SYS_REBOOT")
        except OSError:
            pass  # it resets before answering
    finally:
        os.close(fd)


# ---------------------------------------------------------------- download loader

SYNC, CODE_INFO, CODE, RUN = 0x50, 0x53, 0x54, 0x55
RAM_LOW, RAM_HIGH = 0x200018D0, 0x20027000  # what the loader accepts (T1)


class Loader:
    """The chip's USB download loader (be57:0101): CDC data on bulk OUT 0x02 and IN 0x82.

    Messages: 0xBE, type, sequence, length, payload, checksum 0xFF - (sum of the other bytes)
    (as documented in the public bestool notes; github.com/Ralim/bestool). The rest is T1:
    after SYNC, CODE_INFO {address, length, CRC-32}, then an 8-byte CODE frame followed at
    once by the raw bytes, which land at the address; RUN reads {entry, parameter, stack}
    from there and calls the entry with the stack 0: on the loader's own stack.
    """

    def __init__(self, path):
        self.fd = os.open(node(path), os.O_RDWR)
        self.buf = b""
        for iface in (0, 1):
            try:
                fcntl.ioctl(self.fd, USBDEVFS_DISCONNECT_CLAIM, DisconnectClaim(iface, 0, b""))
            except OSError as e:
                raise Stop(f"cannot claim the loader's interface {iface}: {e}")
        control(self.fd, 0x21, 0x20, 0, struct.pack("<IBBB", 921600, 0, 0, 8))  # line coding
        control(self.fd, 0x21, 0x22, 3, b"")  # DTR and RTS, as opening a serial port does

    def close(self):
        os.close(self.fd)

    def write(self, data):
        b = ctypes.create_string_buffer(data, len(data))
        fcntl.ioctl(self.fd, USBDEVFS_BULK, Bulk(0x02, len(data), 2000, ctypes.addressof(b)))

    def read(self, timeout):
        b = ctypes.create_string_buffer(64)
        try:
            n = fcntl.ioctl(self.fd, USBDEVFS_BULK, Bulk(0x82, 64, max(1, int(timeout * 1000)),
                                                         ctypes.addressof(b)))
            return b.raw[:n]
        except OSError as e:
            if e.errno == errno.ETIMEDOUT:
                return b""
            raise

    @staticmethod
    def frame(typ, payload=b"", seq=0):
        m = bytes([0xBE, typ, seq, len(payload)]) + payload
        return m + bytes([0xFF - (sum(m) & 0xFF)])

    def recv(self, timeout):
        end = time.monotonic() + timeout
        while True:
            i = self.buf.find(b"\xbe")
            self.buf = b"" if i < 0 else self.buf[i:]
            if len(self.buf) >= 4 and len(self.buf) >= 5 + self.buf[3]:
                m, rest = self.buf[:5 + self.buf[3]], self.buf[5 + self.buf[3]:]
                if sum(m) & 0xFF == 0xFF:
                    self.buf = rest
                    return m[1], m[2], m[4:-1]
                self.buf = self.buf[1:]
                continue
            left = end - time.monotonic()
            if left <= 0:
                return None
            self.buf += self.read(left)

    def sync(self):
        self.recv(1.5)  # the greeting, if it is still in the queue
        for _ in range(3):
            self.write(self.frame(SYNC, b"\x01"))
            end = time.monotonic() + 1.0
            while time.monotonic() < end:
                m = self.recv(end - time.monotonic())
                if m and m[0] == SYNC and m[2][:1] == b"\x02":
                    return
        raise Stop("the download loader did not confirm the sync")

    def run(self, address, blob):
        if address % 4 or address < RAM_LOW or address + len(blob) > RAM_HIGH:
            raise Stop("the code does not fit what the loader accepts")
        self.write(self.frame(CODE_INFO, struct.pack("<III", address, len(blob), zlib.crc32(blob))))
        if self.recv(2) != (CODE_INFO, 0, b"\x00"):
            raise Stop("the loader refused CODE_INFO")
        self.write(self.frame(CODE, b"\x00\x00\x00") + blob)
        if self.recv(3) != (CODE, 0, b"\x20"):
            raise Stop("the loader did not take the code (CRC?)")
        self.write(self.frame(RUN))


def ram_blob():
    """{entry, parameter, stack} and koza_ram.bin right after, the image at its link address."""
    elf, image = BUILD / "koza_ram.elf", (BUILD / "koza_ram.bin").read_bytes()
    load = flash_image.first_load_address(str(elf))
    entry = flash_image.symbols(str(elf)).get("koza_loader_entry")
    if load != MEM["MEM_ENTRY"] or not entry:
        raise Stop("build/koza_ram.elf has no loader entry; rebuild")
    return load - 12, struct.pack("<III", entry | 1, 0, 0) + image


# ---------------------------------------------------------------- Koza's update report

READY, BUSY, FAILED = 0, 1, 2
ERASE, PROGRAM, READ, RESTART, LOADER = 1, 2, 3, 4, 5
ERRORS = {1: "bad argument", 2: "area not writable", 3: "flash driver refused", 4: "timeout",
          5: "read back differs"}
REPORT, SIZE = 7, 63


class Koza:
    def __init__(self, hidraw):
        self.fd = os.open(hidraw, os.O_RDWR)
        self.tag = int(time.time()) & 0xFF
        try:
            state = self.get()
        except OSError as e:
            if isinstance(e, PermissionError):
                raise
            state = bytes(SIZE)
        if state[5] != 1:
            os.close(self.fd)
            # 0: a Koza from before the update report answers with zeros or not at all.
            raise NoUpdate(f"Koza's update report has protocol {state[5]}, this tool knows 1")
        self.flags = state[4]

    @property
    def ram_build(self):
        return bool(self.flags & 1)

    def get(self):
        buf = bytearray([REPORT]) + bytes(SIZE)
        fcntl.ioctl(self.fd, koza_ctl.ioc_feature(7, 1 + SIZE), buf)
        return bytes(buf[1:])

    def command(self, cmd, offset=0, data=b"", count=None, timeout=3.0):
        self.tag = (self.tag + 1) & 0xFF
        count = len(data) if count is None else count
        buf = bytearray(1 + SIZE)
        buf[0] = REPORT
        struct.pack_into("<BBIB", buf, 1, cmd, self.tag, offset, count)
        buf[9:9 + len(data)] = data
        fcntl.ioctl(self.fd, koza_ctl.ioc_feature(6, 1 + SIZE), buf)
        if cmd in (RESTART, LOADER):
            return b""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            r = self.get()
            if r[1] == self.tag and r[2] == cmd and r[0] != BUSY:
                if r[0] == FAILED:
                    raise Stop(f"command {cmd} at {offset:#x}: {ERRORS.get(r[3], r[3])}")
                return r[8:8 + count]
            time.sleep(0.001)
        raise Stop(f"command {cmd} at {offset:#x}: no answer")

    def read(self, offset, length):
        out = bytearray()
        while len(out) < length:
            n = min(CHUNK, length - len(out))
            out += self.command(READ, offset + len(out), count=(n + 3) & ~3)[:n]
        return bytes(out)

    def erase(self, offset, length):
        for sector in range(offset - offset % SECTOR, offset + length, SECTOR):
            self.command(ERASE, sector)

    def program(self, offset, data):
        """Program data (erased flash under it); all-0xff chunks are skipped."""
        done = 0
        while done < len(data):
            at = offset + done
            n = min(CHUNK, len(data) - done, PAGE - at % PAGE)
            chunk = data[done:done + n]
            if chunk != b"\xff" * n:
                self.command(PROGRAM, at, chunk)
            done += n

    def verify(self, offset, data, what):
        if self.read(offset, len(data)) != data:
            raise Stop(f"{what}: flash differs after writing")

    def close(self):
        os.close(self.fd)


def find_koza(seconds=0.0):
    """The running Koza with the update report, or None."""
    end = time.monotonic() + seconds
    while True:
        hidraw = koza_ctl.find()
        if hidraw:
            try:
                return Koza(hidraw)
            except PermissionError:
                pass  # the node's access rule may land a moment after it appears
            except NoUpdate:
                return None
        if time.monotonic() >= end:
            return None
        time.sleep(0.1)


# ---------------------------------------------------------------- what is in flash

def slot_headers(k):
    out = []
    for at in SLOTS:
        h = flash_image.header(k.read(at, flash_image.HEADER))
        if h and not (flash_image.RAM_LOW <= h["load"] and h["length"] + h["size"] <= SLOT_SIZE):
            h = None
        out.append(h)
    return out


def newest(headers):
    """The slot the switch tries first (core/flash_image.c, koza_slot_first)."""
    a, b = headers
    if bool(a) != bool(b):
        return 1 if b else 0
    return 1 if b and b["sequence"] > a["sequence"] else 0


def show(k):
    headers = slot_headers(k)
    for i, (at, h) in enumerate(zip(SLOTS, headers)):
        if h:
            payload = k.read(at + h["size"], h["length"])
            good = zlib.crc32(payload) == h["crc"]
            log(f"slot {i} at {at:#x}: version {h['version']}, sequence {h['sequence']}, "
                f"{h['length']} bytes, payload {'good' if good else 'BAD'}"
                f"{', newest' if i == newest(headers) else ''}")
        else:
            log(f"slot {i} at {at:#x}: no image")
    switch = (BUILD / "switch.bin").read_bytes()
    log("switch at", hex(SWITCH_AT) + ":", "as build/switch.bin" if k.read(SWITCH_AT, len(switch)) == switch
        else "differs from build/switch.bin")
    a, b = k.read(LOADER_MARKER_A, 4), k.read(MARKER_AT, 4)
    log(f"markers: {LOADER_MARKER_A:#x} {a!r}, {MARKER_AT:#x} {b!r}:",
        "slot B (the switch) starts" if a != AAAA and b == BBBB else "slot A (stock) starts")
    return headers


# ---------------------------------------------------------------- writing

def write_image(k, blob):
    flash_image.check(blob)
    headers = slot_headers(k)
    first = newest(headers)
    h = headers[first]
    # Keep the image the switch would start; if that one is bad, it is the one to replace.
    good = h and zlib.crc32(k.read(SLOTS[first] + h["size"], h["length"])) == h["crc"]
    target = 1 - first if good else first
    sequence = max([h["sequence"] for h in headers if h] + [0]) + 1
    blob = flash_image.with_sequence(blob, sequence)
    at = SLOTS[target]
    log(f"image: slot {target} at {at:#x}, sequence {sequence}, {len(blob)} bytes")
    k.erase(at, len(blob))
    size = flash_image.HEADER
    k.program(at + size, blob[size:])  # the payload first,
    k.verify(at + size, blob[size:], "image payload")
    k.program(at, blob[:size])  # the header last
    k.verify(at, blob[:size], "image header")
    log("image written and read back")


def write_switch(k):
    switch = (BUILD / "switch.bin").read_bytes()
    if len(switch) > SECTOR:
        raise Stop("the switch is larger than one sector")
    if k.read(SWITCH_AT, len(switch)) == switch:
        log("switch: already as build/switch.bin")
        return
    log("switch: writing", len(switch), "bytes at", hex(SWITCH_AT))
    k.erase(SWITCH_AT, SECTOR)
    k.program(SWITCH_AT + 16, switch[16:])  # the magic last: without it the loader would not start it
    k.program(SWITCH_AT, switch[:16])
    k.verify(SWITCH_AT, switch, "switch")
    log("switch written and read back")


def write_marker(k, word):
    if k.read(LOADER_MARKER_A, 4) == AAAA:
        raise Stop(f"{LOADER_MARKER_A:#x} holds AAAA, which starts slot A first; not handled here")
    old = k.read(MARKER_AT, 4)
    if old == word:
        log(f"marker: {MARKER_AT:#x} already {word!r}")
        return
    if all(o & n == n for o, n in zip(old, word)):
        k.program(MARKER_AT, word)  # bits 1 -> 0 only
    else:
        sector = bytearray(k.read(MARKER_SECTOR, SECTOR))
        sector[MARKER_AT - MARKER_SECTOR:MARKER_AT - MARKER_SECTOR + 4] = word
        log(f"marker: erasing the sector at {MARKER_SECTOR:#x} and writing it back")
        k.erase(MARKER_SECTOR, SECTOR)
        k.program(MARKER_SECTOR, bytes(sector))
        k.verify(MARKER_SECTOR, bytes(sector), "marker sector")
    k.verify(MARKER_AT, word, "marker")
    log(f"marker: {MARKER_AT:#x} now {word!r}")


# ---------------------------------------------------------------- getting Koza (RAM) running

def start_ram():
    """Whatever runs, end in koza_ram started through the download loader."""
    k = find_koza()
    if k:
        k.close()
    if k or koza_ctl.find():
        # Through the stock firmware: after a high-speed Koza session the
        # loader's own start does not enumerate (docs/journal/usb.md), the
        # stock firmware's does. Koza's leave request starts the stock firmware.
        log("Koza runs - leaving it for the stock firmware")
        with open(koza_ctl.find(), "wb", buffering=0) as dev:
            fcntl.ioctl(dev, koza_ctl.ioc_feature(6, 2), bytes([3, 0xEE]))
        stock = wait_for(("be57", "0238"), 20)
        if not stock:
            raise Stop("the stock firmware did not come up")
        time.sleep(1.5)  # let it finish its own start before the vendor requests
        log("stock firmware runs - asking for the download loader")
        stock_to_loader(stock)
    else:
        stock = devices(("be57", "0238"))
        if stock:
            log("stock firmware runs - asking for the download loader")
            stock_to_loader(stock[0])
        elif not devices(("be57", "0101")):
            raise Stop("no T1 found (cafe:4b5c, be57:0238 or be57:0101)")
    path = wait_for(("be57", "0101"), 15)
    if not path:
        raise Stop("the download loader did not appear; replug the headphones")
    time.sleep(0.3)
    address, blob = ram_blob()
    for attempt in range(20):
        try:
            loader = Loader(path)
            break
        except OSError:
            time.sleep(0.1)  # the device node's access rule may come a moment later
    else:
        raise Stop("cannot open the download loader")
    try:
        loader.sync()
        log(f"download loader: loading koza_ram, {len(blob)} bytes at {address:#x}")
        loader.run(address, blob)
    finally:
        loader.close()
    k = find_koza(15)
    if not k or not k.ram_build:
        raise Stop("koza_ram did not come up")
    log("koza_ram runs")
    return k


def main(argv):
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("action", choices=("status", "update", "install", "ram", "boot-stock"))
    p.add_argument("--image", default=str(BUILD / "koza_flash.bin"))
    p.add_argument("--yes", action="store_true", help="really write flash")
    a = p.parse_args(argv)
    writes = a.action in ("update", "install", "boot-stock")
    if writes and not a.yes:
        raise Stop(f"{a.action} writes flash: add --yes")
    blob = Path(a.image).read_bytes()
    if a.action in ("update", "install"):
        h = flash_image.check(blob)
        log(f"image {a.image}: {h['length']} bytes, sha256 prefix "
            f"{__import__('hashlib').sha256(blob).hexdigest()[:12]}")
    if a.action == "status":
        k = find_koza()
        if not k:
            raise Stop("Koza does not run; `tools/flash.py ram` starts it without writing")
        log("Koza runs:", "RAM build" if k.ram_build else "from flash")
        show(k)
        return
    if a.action == "update":
        k = find_koza()
        if not k:
            raise Stop("Koza does not run: use install")
    else:
        k = start_ram()
    show(k)
    if a.action == "ram":
        return
    if a.action == "install":
        write_switch(k)
        write_image(k, blob)
        write_marker(k, BBBB)
    elif a.action == "update":
        write_image(k, blob)
    elif a.action == "boot-stock":
        write_marker(k, b"\0\0\0\0")
    show(k)
    log("restarting T1")
    k.command(RESTART)


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except Stop as e:
        sys.exit(f"STOP: {e}")
