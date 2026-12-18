import unittest

from continuity_trace import audit


def trace():
    # One wrap, one block of lead and two of tail.
    for ms in [*range(0, 65600, 100), 65600, 65601]:
        n = min(65600, ms)
        count = min(65597, max(0, n-1))*48
        row = dict(state=20 if ms == 65601 else int(ms > 0), starts=int(ms > 0),
                   rx=n % 65536, dma=n % 65536, silent=0, drop=0, peak=8, preset=0,
                   events=0, target=32768, gain=32768)
        for side in ("in", "out"):
            for key, value in dict(Frames=count, Next=count, Errors=0, Silence=0, Expected=0,
                                   Seen=0, Tail=max(n-65598, 0)*48).items():
                row[side+key] = value
        yield f"STAT {ms} " + " ".join(f"{key}={value}" for key, value in row.items())


class TestTrace(unittest.TestCase):
    def test_wrap(self):
        self.assertEqual(audit(trace(), 65597*48)["blocks"]["out"], 65600)

    def test_failures(self):
        lines = list(trace())
        for old, new in (("outErrors=0", "outErrors=1"), ("starts=1", "starts=2"),
                         ("rx=100 ", "rx=101 "), ("gain=32768", "gain=0")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                audit([lines[0], lines[1].replace(old,new), *lines[2:]], 65597*48)
        for incomplete in (lines[:-1], lines[:1]+lines[6:], []):
            with self.assertRaises(ValueError):
                audit(incomplete, 65597*48)


if __name__ == "__main__":
    unittest.main()
