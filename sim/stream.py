"""Exercise the UAC2 OUT callback and DMA on the CPU model, without device IO."""
import argparse
import struct
from unicorn import UC_HOOK_MEM_READ
from bridge import Board, ROOT, RAM, CONFIG, CONTROL, ERROR, TIMER, read_image

FRAME = struct.Struct("<hh")
LIMIT = 86400000
TAIL = 22


def packet(index):
    # Distinct signed channels, discontinuities, extremes and a packet sequence.
    values = [(-32768, 32767), (index % 32768, -(index % 32768))]
    for frame in range(2, 48):
        pos = 48 * index + frame
        values.append(((pos * 593) % 65536 - 32768, (pos * 173) % 65536 - 32768))
    return b"".join(FRAME.pack(*pair) for pair in values)


def divide(value, denominator):
    return value // denominator if value >= 0 else -((-value) // denominator)


class Reference:
    def __init__(self):
        self.gain = self.target = self.origin = self.progress = 0

    def block(self, data, target):
        if target != self.target:
            self.origin, self.target, self.progress = self.gain, target, 0
        result = bytearray()
        for left, right in FRAME.iter_unpack(data):
            self.progress = min(960, self.progress + 1)
            self.gain = self.origin + divide((self.target - self.origin) * self.progress, 960)
            result.extend(FRAME.pack(divide(left * self.gain, 32768),
                                     divide(right * self.gain, 32768)))
        return bytes(result)


def stream_image():
    return read_image(ROOT / "build/usb/stream_sim.elf", limit=Stream.samples)


class Stream(Board):
    # The mock DWC2 register structure alone occupies 68 KiB of simulated RAM.
    ram_size = 0x20000
    stop = RAM + 0x1f000
    report_address = RAM + 0x18200
    samples = RAM + 0x18000

    def __init__(self, image, *, playback_only=False):
        super().__init__(image)
        self.call("playback_init" if playback_only else "init")

    def feed(self, data):
        assert len(data) == 192
        self.cpu.mem_write(self.samples, data)
        self.call("feed", self.samples)

    def check_audio(self, number, data):
        assert data == self.expected, (number, data[:8], self.expected[:8])

    def counter(self, name):
        return self.get(self.symbols[name])

    def prime(self, source):
        previous = self.started
        for i in range(3):
            self.feed(source(i))
            self.call("poll")
        assert self.started == previous + 1 and self.report()[:4] == (1, 3, 2, 0)


def exercise(image, length, *, offset=0, automatic=False, playback_only=False):
    # Skip whole ring revolutions to test long-session arithmetic separately.
    assert offset % 8 == 0 and length >= TAIL + 3
    board = Stream(image, playback_only=playback_only)
    model = Reference()
    board.call("gain", 32768)
    board.prime(packet)
    if offset:
        for name in ("done", "received", "rendered"):
            board.put(board.symbols[name], board.counter(name) + offset)
        board.put(board.symbols["updates"], offset // 8)
    schedule = {0: 32768, 33: 12000, 40: 0, 72: 257, 110: 32768}
    stop = length - TAIL
    target = 32768
    for n in range(length):
        # Decisions apply to the next *rendered* block, two ahead of playback.
        upcoming = n + 2
        if upcoming == stop:
            if not automatic:
                board.call("stop")
            board.call("gain", 32768)  # must not undo a pending stop
        elif upcoming < stop and upcoming in schedule:
            board.call("gain", schedule[upcoming])
        if n in schedule and n < stop:
            target = schedule[n]
        board.expected = model.block(packet(n), target if n < stop else 0)
        if n >= length - 2:
            assert board.expected == bytes(192)
        board.complete(n + 1, blocks=length)
        if n + 3 < length:
            board.feed(packet(n + 3))
        board.call("poll")
    board.call("poll")
    result = board.stopped(2)
    assert result[5:9] == (0, 0, 0, 0), result
    assert all(board.counter(k) == length + offset for k in ("done", "received", "rendered"))
    assert board.counter("updates") == (length + offset - 3) // 8
    print("PASS stereo", length, "blocks, offset", offset, "automatic", automatic)
    return board


def reopen(image):
    board = exercise(image, 103)
    for count in (0, 1, 2, 3, 4):
        board.call("close")
        board.call("reopen")
        assert board.report() == (0,) * 10
        board.call("gain", 32768)
        for i in range(count):
            if i == 3:
                board.expected = Reference().block(packet(1000), 32768)
                board.complete(1)
            board.feed(packet(i + 1000))
            board.call("poll")
    board.call("close")
    board.call("reopen")
    board.prime(packet)
    board.expected = bytes(192)  # default mute after restart
    board.complete(1)
    board.call("poll")
    board.put(ERROR, 1)
    board.call("poll")
    board.stopped(11)
    board.call("close")
    board.call("reopen")
    board.feed(packet(0))
    board.stopped(11)
    print("PASS stream reopen, default mute and latched DMA failure")


class ResidualStream(Stream):
    """Model a disabled channel retaining its count until the next enable."""

    def __init__(self, image):
        self.remaining = 0
        super().__init__(image, playback_only=True)
        self.cpu.hook_add(UC_HOOK_MEM_READ, self.read_count, begin=CONTROL, end=CONTROL+3)

    def read_count(self, cpu, access, address, size, value, data):
        if not self.get(CONFIG):
            self.put(CONTROL, (self.get(CONTROL) & ~0xfff) | self.remaining)

    def write(self, cpu, access, address, size, value, data):
        if address == CONFIG and value == 0x841:
            self.put(CONTROL, (self.get(CONTROL) & ~0xfff) | 96)
        super().write(cpu, access, address, size, value, data)


def restart(image):
    for count in (0, 1, 16, 92, 96, 97):
        board = ResidualStream(image)
        board.prime(packet)
        board.remaining = count
        board.call("close")
        if count > 96:
            board.call("reopen")
            assert board.report()[0] == 23
            continue
        assert board.report()[0] == 20
        board.call("reopen")
        board.prime(packet)
        board.call("close")
        board.remaining ^= 1
        board.call("reopen")
        assert board.report()[0] == 20
    print("PASS restart with retained DMA count, reject excessive or changed count")


def mixer(image):
    board = Stream(image, playback_only=True)
    board.call("ranges")
    for db in range(61):
        board.call("mixer", 0x20000 | ((-db * 256) & 0xffff))
    for session in range(2):
        model = Reference()
        target = 0 if not session else 32768
        board.prime(packet)
        targets = [target, target]
        for n in range(190):
            if n in (0, 80, 120):
                board.call("mixer", 0x10000 | int(n == 80))
            if n in (30, 100, 150):
                db = {30: 6, 100: 12, 150: 0}[n]
                board.call("mixer", 0x20000 | ((-db * 256) & 0xffff))
            if n in (0, 30, 80, 120, 150):
                db = {0: 0 if session else 60, 30: 6, 80: 0, 120: 12, 150: 0}[n]
                target = 0 if n == 80 else round(32768 * 10 ** (-db / 20))
            targets.append(target)
            board.expected = model.block(packet(n), targets[n])
            board.complete(n + 1)
            board.feed(packet(n + 3))
            board.call("poll")
        board.call("close")
        board.stopped(20)
        assert struct.unpack("<3H", board.cpu.mem_read(board.report_address + 22, 6)) == (
            32768, 32768, session + 1)
        board.call("reopen")
    print("PASS UAC2 master range, gain, mute, fade, and retained level after reopen")


def equalizer(image):
    from unicorn.arm_const import UC_ARM_REG_R1
    board = Stream(image, playback_only=True)
    board.call("mixer", 0x10000)
    board.prime(packet)
    model = Reference()
    history = [0, 0]
    weight = 0
    for n in range(450):
        board.cpu.reg_write(UC_ARM_REG_R1, n)
        board.call("key", int(10 <= n < 60))
        # Release debounces at 80 ms. Tap resolves at 380, two slots ahead.
        if n == 405:
            board.call("mixer", 0x10001)
        frames = bytearray()
        for pair in FRAME.iter_unpack(packet(n)):
            if n >= 382:
                weight = min(960, weight + 1)
            result = []
            for i, sample in enumerate(pair):
                history[i] += divide(sample * 256 - history[i], 32)
                low = divide(history[i], 256)
                result.append(divide(1920 * sample + weight * (low - sample), 1920))
            frames.extend(FRAME.pack(*result))
        board.expected = model.block(frames, 32768 if n < 407 else 0)
        board.complete(n + 1)
        board.feed(packet(n + 3))
        board.call("poll")
    board.call("close")
    board.stopped(20)
    assert struct.unpack("<2H", board.cpu.mem_read(board.report_address + 34, 4)) == (1, 1)
    print("PASS EQ tap during playback, warm transition and UAC2 mute")


def faults(image):
    for name, state in (("short", 17), ("close", 20), ("dma", 11),
                        ("missing", 14), ("gain", 26), ("stall", 11)):
        board = Stream(image)
        board.prime(packet)
        if name != "gain":
            board.call("stop")
        if name == "short":
            board.call("feed", 0)
        elif name == "close":
            board.call("close")
        elif name == "dma":
            board.put(ERROR, 1)
        elif name == "missing":
            board.expected = bytes(192)
            for i in range(1, 4):
                board.complete(i)
                board.call("poll")
        elif name == "gain":
            board.call("gain", 32769)
        else:
            board.put(TIMER, board.get(TIMER) - 29)
        board.call("poll")
        board.stopped(state)
        if name == "missing":
            board.call("close")
            board.call("reopen")
            board.prime(packet)
            board.call("close")
            board.stopped(20)
        print("PASS", name, state)


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run without -O")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--soak", action="store_true", help="add 120003 consecutive USB packets")
    args = parser.parse_args()
    image = stream_image()
    if args.soak:
        exercise(image, 120003)
    for blocks in (25, 26, 27, 28, 6123):
        exercise(image, blocks)
    for boundary in (2**15, 2**16, 2**31 // 96, 2**32 // 96):
        exercise(image, 160, offset=(boundary // 8 - 8) * 8)
    exercise(image, 160, offset=LIMIT - 160, automatic=True)
    exercise(image, 8600, playback_only=True)
    print("PASS playback without capture")
    restart(image)
    mixer(image)
    equalizer(image)
    faults(image)
    reopen(image)
