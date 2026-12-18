"""Run the digital sequence checker on the Cortex-M4 model with injected faults."""
import struct

from bridge import ROOT, read_image
from stream import FRAME, Stream


def encode(n):
    return FRAME.pack((n & 16383) - 8192, 2 * ((n >> 14) ^ (n & 8191)) - 8191)


def run(image, fault):
    board = Stream(image)
    board.call("gain", 32768)

    def packet(index):
        if index < 24 or index >= 64:
            return bytes(192)
        start = 48 * (index - 24)
        if fault == "input" and index >= 32:
            start += 1024
        return b"".join(encode(start + i) for i in range(48))

    board.prime(packet)
    for n in range(66):
        board.expected = packet(n)
        if fault == "slot" and n == 32:
            # Simulate one silent stereo frame after the USB side has accepted it.
            board.cpu.mem_write(board.symbols["slots"] + (n % 2) * 192, bytes(4))
            board.expected = bytes(4) + board.expected[4:]
        board.complete(n + 1)
        board.feed(packet(n + 3))
        board.call("poll")
    assert board.report()[:4] == (1, 69, 68, 66)
    raw = board.cpu.mem_read(board.report_address + 38, 58)
    fields = struct.unpack("<14IH", raw)
    assert fields[14] == 0x4354
    for side, tail in ((0, 240), (7, 96)):
        if fault == "input":
            expected = (1920, 2944, 1, 384, 1408, 0, tail)
        elif fault == "slot" and side:
            expected = (1919, 1920, 1, 384, 385, 1, tail)
        else:
            expected = (1920, 1920, 0, 0, 0, 0, tail)
        assert fields[side:side+7] == expected, fields
    print("PASS continuity", fault)


if __name__ == "__main__":
    model = read_image(ROOT / "build/usb/continuity_sim.elf", limit=Stream.samples)
    for scenario in ("clean", "input", "slot"):
        run(model, scenario)
