"""Copy a 48 kHz PCM16 stereo WAV through simulated UAC2 and capture DMA bytes."""
import argparse
from collections import deque
from pathlib import Path
import wave

from stream import LIMIT, TAIL, Reference, Stream, stream_image


class Capture(Stream):
    def check_audio(self, number, data):
        super().check_audio(number, data)
        self.sink.writeframesraw(data)


def transfer(image, source, sink, gain):
    frames = source.getnframes()
    blocks = (frames + 47) // 48
    if not TAIL + 3 <= blocks <= min(LIMIT, (2**32 - 37) // 192):
        raise ValueError("Need at least 25 blocks and a padded output fitting RIFF/WAV")
    board = Capture(image)
    board.sink = sink
    model = Reference()
    pending = deque()

    def read(index):
        count = min(48, frames - index * 48)
        data = source.readframes(count)
        if len(data) != count * 4:
            raise ValueError(f"Truncated WAV at block {index}")
        data = data.ljust(192, b"\0")
        pending.append(data)
        return data

    board.call("gain", gain)
    board.prime(read)
    for n in range(blocks):
        if n + 2 == blocks - TAIL:
            board.call("stop")
        board.expected = model.block(pending.popleft(), gain if n < blocks - TAIL else 0)
        board.complete(n + 1, blocks=blocks)
        if n + 3 < blocks:
            board.feed(read(n + 3))
        board.call("poll")
    board.call("poll")
    report = board.stopped(2)
    assert report[5:9] == (0, 0, 0, 0) and not pending
    assert board.counter("done") == blocks
    print(f"PASS {frames} input frames, {blocks * 48} output frames, {blocks} DMA blocks")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--gain-q15", type=int, default=32768)
    args = parser.parse_args()
    if not 0 <= args.gain_q15 <= 32768:
        parser.error("gain must be between 0 and 32768")
    image = stream_image()
    with wave.open(str(args.source), "rb") as source:
        if source.getparams()[:3] != (2, 2, 48000) or source.getcomptype() != "NONE":
            parser.error("expected PCM16 stereo at 48000 Hz")
        with args.destination.open("xb") as out:
            try:
                with wave.open(out, "wb") as sink:
                    sink.setparams((2, 2, 48000, 0, "NONE", "NONE"))
                    transfer(image, source, sink, args.gain_q15)
            except BaseException:
                args.destination.unlink(missing_ok=True)
                raise


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run without -O")
    main()
