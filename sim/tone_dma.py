"""Run a local 440 Hz source through the ARM DMA ring. No USB or analog device."""
import hashlib
import math
import struct
from collections import deque

from bridge import (Board, CODEC, CONFIG, CONTROL, ENGINE, ERROR, LINK, OFF,
                    SOURCE, TIMER, TX, compile_image)

PLAY, DRAIN, FINISHED, EMERGENCY = 4, 6, 9, 10
BLOCKS = 500
# Independent native renders of core/tone.c, PCM16 stereo little-endian.
REFERENCE = {
    1: "4f48b4645a049b778e249329d47f62e52c1a9f159576eab9ec5dbd592461deaa",
    2: "c89ad980877a030d7f6ee75c851ff001a37466b01b8167bf1ff4aeda5e7457d7",
}


class ToneBoard(Board):
    def __init__(self, image, channel):
        super().__init__(image)
        self.channel = channel
        self.queue = deque()
        self.output = bytearray()
        self.active = None
        self.call("tone", channel)
        self.call("poll")

    def write(self, cpu, access, address, size, value, data):
        super().write(cpu, access, address, size, value, data)
        if address == CODEC and value == 0x21:
            self.active = bytes(cpu.mem_read(self.get(SOURCE), 192))

    def check_audio(self, number, data):
        assert data == self.active, "buffer changed while DMA owned it"

        assert self.get(CODEC) == 0x29 and self.get(ENGINE) == OFF + 1
        assert self.get(CONFIG) == 0x841 and self.get(TX) == 20
        assert self.get(CONTROL) == 0x84240060 - (4 if number == 1 else 0)
        for halfword, in struct.iter_unpack("<H", data):
            if len(self.queue) == 4:
                self.consume()
            self.queue.append(halfword)
        assert len(self.queue) == 4
        assert len(self.output) == number * 192 - 8

    def consume(self):
        self.output.extend(struct.pack("<H", self.queue.popleft()))

    def transfer(self, number):
        self.complete(number, blocks=BLOCKS, pending=4)
        if number < BLOCKS:
            self.active = bytes(self.cpu.mem_read(self.get(SOURCE), 192))
        self.call("poll")

    def tail(self):
        assert self.report()[:4] == (1, DRAIN, BLOCKS, BLOCKS)
        assert self.get(CONFIG) == 0x840
        for remaining in (3, 2, 1, 0):
            self.consume()
            self.put(TX, 16 + remaining)
            self.call("poll")
            if remaining:
                assert self.report()[:2] == (1, DRAIN)
                assert self.get(ENGINE) == OFF + 1
        assert self.stopped(2)[:5] == (2, FINISHED, BLOCKS, BLOCKS, 8000)
        assert len(self.output) == 96000 and not self.queue
        assert hashlib.sha256(self.output).hexdigest() == REFERENCE[self.channel]
        for n, frame in enumerate(struct.iter_unpack("<hh", self.output)):
            ramp = min(960, n + 1, 23999 - n) / 960
            expected = 128 * ramp * math.sin(2 * math.pi * 440 * n / 48000)
            assert frame[2 - self.channel] == 0
            assert abs(frame[self.channel - 1] - expected) < 2.01, (n, frame)
            assert abs(frame[self.channel - 1]) <= 127


def verify(image):
    for channel in (1, 2):
        board = ToneBoard(image, channel)
        assert board.report()[:4] == (1, PLAY, 2, 0)
        for n in range(1, BLOCKS + 1):
            board.transfer(n)
        board.tail()
        print("PASS channel", channel, "24000 frames, FIFO drained")
    for fault, code in (("invalid", 5), ("cancel", 20), ("dma", 11), ("timeout", 11),
                        ("link", 12), ("source", 15), ("empty", 25), ("overflow", 25),
                        ("stalled_tail", 11), ("final_source", 13)):
        board = ToneBoard(image, 0 if fault == "invalid" else 1)
        if fault == "invalid":
            assert board.started == 0
        elif fault == "cancel":
            board.call("cancel")
        elif fault == "dma":
            board.put(ERROR, 1)
        elif fault == "timeout":
            board.put(TIMER, board.get(TIMER) - 29)
        elif fault in ("link", "source"):
            board.complete(1, blocks=BLOCKS, pending=4)
            board.put(LINK if fault == "link" else SOURCE, 0)
        elif fault in ("empty", "overflow"):
            board.put(TX, 16 if fault == "empty" else 21)
        else:
            for n in range(1, BLOCKS):
                board.transfer(n)
            board.complete(BLOCKS, blocks=BLOCKS, pending=4)
            if fault == "final_source":
                board.put(SOURCE, 0)
            else:
                board.call("poll")
                board.put(TIMER, board.get(TIMER) - 29)
        board.call("poll")
        assert board.stopped(code)[1] == EMERGENCY
        print("PASS", fault, code)


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run without -O")
    verify(compile_image(tone=True))
