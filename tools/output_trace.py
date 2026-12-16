"""Summarize a continuous differential scope capture. No hardware access."""
import argparse
import csv
import json
import math

WINDOWS = ("before", "startup", "steady", "shutdown", "after")


class Channel:
    def __init__(self):
        self.count = 0
        self.mean = 0.0
        self.low = math.inf
        self.high = -math.inf
        self.peak = 0.0
        self.at = None

    def add(self, time, volts):
        self.count += 1
        self.mean += (volts - self.mean) / self.count
        self.low = min(self.low, volts)
        self.high = max(self.high, volts)
        if self.at is None or abs(volts) > abs(self.peak):
            self.peak = volts
            self.at = time

    def summary(self):
        return dict(samples=self.count, mean_v=self.mean, min_v=self.low, max_v=self.high,
                    peak_to_peak_v=self.high - self.low, signed_peak_v=self.peak,
                    peak_time_s=self.at)


def analyze(source, cuts):
    if len(cuts) != 4 or not all(map(math.isfinite, cuts)) or any(
            a >= b for a, b in zip(cuts, cuts[1:])):
        raise ValueError("expected four strictly increasing finite times")
    rows = csv.reader(source, strict=True)
    if next(rows, None) != ["time_s", "left_v", "right_v"]:
        raise ValueError("expected time_s,left_v,right_v")
    windows = {name: [Channel(), Channel()] for name in WINDOWS}
    previous = None
    min_step, max_step = math.inf, 0
    index = 0
    for line, row in enumerate(rows, 2):
        if len(row) != 3:
            raise ValueError(f"expected three fields on line {line}")
        time, left, right = map(float, row)
        if not all(map(math.isfinite, (time, left, right))):
            raise ValueError(f"nonfinite value on line {line}")
        if previous is not None:
            step = time - previous
            if step <= 0 or not math.isfinite(step):
                raise ValueError(f"invalid time step on line {line}")
            min_step = min(min_step, step)
            max_step = max(max_step, step)
        previous = time
        while index < len(cuts) and time >= cuts[index]:
            index += 1
        a, b = windows[WINDOWS[index]]
        a.add(time, left)
        b.add(time, right)
    for name, (a, _) in windows.items():
        if a.count < 2:
            raise ValueError(f"too few samples in {name}")
    return dict(cuts_s=cuts, min_step_s=min_step, max_step_s=max_step,
                windows={name: dict(left=a.summary(), right=b.summary())
                         for name, (a, b) in windows.items()})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv_file")
    parser.add_argument("--cuts", type=float, nargs=4, required=True,
                        metavar=("START", "STABLE", "STOP", "OFF"))
    args = parser.parse_args()
    try:
        with open(args.csv_file, newline="", encoding="utf-8-sig") as source:
            print(json.dumps(analyze(source, args.cuts), indent=2, allow_nan=False))
    except (OSError, ValueError, csv.Error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
