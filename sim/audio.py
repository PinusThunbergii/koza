"""Verify every PCM16 frame at simulated DMA handoff and export the captured bytes."""
import math
import struct
import wave

from bridge import ROOT, Board, compile_image, run


class AudioBoard(Board):
    def __init__(self, image):
        super().__init__(image)
        self.capture = bytearray()

    def check_audio(self, number, data):
        for i, frame in enumerate(struct.iter_unpack("<hh", data)):
            index = (number - 1) * 48 + i
            segment, offset = divmod(index, 48000)
            # Symmetric linear attack/release, 20 ms each, truncating toward zero.
            attack = max(0, min(960, offset + 1 - 9600))
            release = max(0, min(960, offset + 1 - 37440))
            gain = (attack * 256 // 960) - (release * 256 // 960)
            phase = 2 * math.pi * (index % 48) / 48
            expected = (0 if segment == 1 else math.sin(phase) * gain,
                        0 if segment == 0 else math.sin(2 * phase) * gain)
            # The integer reference uses a quantized sine table and integer gain.
            if any(abs(a - b) > 1.02 for a, b in zip(frame, expected)):
                raise ValueError(f"frame {index} got {frame}, expected near {expected}")
            if not gain and frame != (0, 0):
                raise ValueError(f"nonzero silence at {index}")
            if (segment == 1 and frame[0]) or (segment == 0 and frame[1]):
                raise ValueError(f"unexpected channel at {index}")
        self.capture.extend(data)


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run without -O to enable assertions")
    board = run(compile_image(audio=True), AudioBoard)
    assert len(board.capture) == 144000 * 4
    path = ROOT / "build" / "koza-stereo.wav"
    path.parent.mkdir(exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setparams((2, 2, 48000, 0, "NONE", "NONE"))
        wav.writeframes(board.capture)
    print("PASS 144000 frames, left / right / both", path)
