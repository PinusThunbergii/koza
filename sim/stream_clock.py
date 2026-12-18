"""Synthetic independent USB and TX clocks. No DWC2, analog or wall-time model."""
from bridge import CODEC, CONTROL, SOURCE, TIMER, TX
from stream import Stream, Reference, packet, stream_image

NOMINAL = 1100585370
PHASE = CODEC + 232


def drift(image, ppm, *, feedback=True, packets=2000):
    board = Stream(image)
    board.call("gain", 32768)
    board.prime(packet)
    reference = Reference()
    # Count halfwords consumed. After initial prefill the FIFO is modeled empty.
    board.put(TX, 16)
    completed = 0
    position = 0
    previous = 0
    epoch = board.get(TIMER)
    peak = 0
    for index in range(1, packets + 1):
        # A deterministic host arrival offset within +/- 80 us.
        arrival = 1000 * index + (index * 73 % 161 - 80)
        phase = board.get(PHASE) if feedback else NOMINAL
        position += (arrival - previous) * 96 * (1000000 + ppm) * phase
        previous = arrival
        words = position // (1000 * 1000000 * NOMINAL)
        while words >= (completed + 1) * 96:
            completed += 1
            board.expected = reference.block(packet(completed - 1), 32768)
            board.put(TIMER, epoch - (completed - 1) * 16)
            board.complete(completed, blocks=packets + 100)
            board.call("poll")
        partial = words - completed * 96
        board.put(CONTROL, 0x84240060 - partial)
        board.put(SOURCE, board.symbols["slots"] + 192 * (completed % 2) + 2 * partial)
        # Advance from the last completion to the partial descriptor position.
        board.put(TIMER, epoch - (completed * 16 + partial // 6))
        board.feed(packet(index + 2))
        board.call("poll")
        peak = max(peak, abs(words - index * 96))
        if board.counter("state") != 1:
            assert not feedback, (index, board.report())
            board.stopped(16)
            print("PASS fixed clock reached phase limit", ppm, index)
            return
    assert feedback and peak < 24, (ppm, peak)
    assert board.counter("updates") == packets // 8
    assert board.report()[5:7] == (0, 0)
    board.call("close")
    board.stopped(20)
    print("PASS drift", ppm, "ppm, peak", peak, "halfwords,", completed, "blocks")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run without -O")
    image = stream_image()
    for offset in (-5000, 5000):
        drift(image, offset, feedback=False)
    for offset in (-5000, -100, 0, 100, 5000):
        drift(image, offset)
