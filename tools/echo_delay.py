#!/usr/bin/env python3
"""Measure a sidetone echo delay from a played noise signal and a capture.

With an earbud near the microphone, the capture holds the direct acoustic
path of the played noise and, when the codec sidetone is on, a copy that went
round the sidetone once more: microphone, sidetone, driver, air. The impulse
response from played to captured signal shows the direct peak and, after it,
that echo; the echo's lag behind the direct peak is the sidetone delay heard
by a listener, plus well under 0.1 ms of air.

The response is estimated per window by cross-correlation with the white
noise, whitened over BAND (GCC-PHAT) so that low-frequency room noise does not
swamp it. The window with the least energy after the direct peak serves as the
reference without sidetone, unless --ref names the capture spans (seconds)
whose windows to average as the reference; each window's excess over it is
the echo.

Usage: echo_delay.py played.raw captured.raw [--window S] [--hop S] [--ref A:B,...]
       echo_delay.py --self-test
Both files are mono int16 at 48 kHz; the played file starts at the same frame
as the capture.
"""

import sys

import numpy as np

RATE = 48000
MAX_LAG = 8192  # 170 ms of USB, codec and air delay
TAIL = (int(0.3e-3 * RATE), int(20e-3 * RATE))  # echo search after the direct peak
BAND = (1500.0, 16000.0)  # Hz; the room noise sits below, the codec roll-off above
SIGNIFICANT_DB = 20  # the largest of ~900 noise lags sits about 14 dB above their median


def response(played, captured, start, length):
    """Impulse response over MAX_LAG lags for captured[start:start+length]."""
    x = played[max(0, start - MAX_LAG):start + length]
    pad = MAX_LAG - (start - max(0, start - MAX_LAG))
    x = np.concatenate([np.zeros(pad), x])
    y = np.concatenate([np.zeros(MAX_LAG), captured[start:start + length]])
    n = 1 << int(np.ceil(np.log2(len(x) + len(y))))
    g = np.fft.rfft(y, n) * np.conj(np.fft.rfft(x, n))
    f = np.fft.rfftfreq(n, 1 / RATE)
    g = np.where((f >= BAND[0]) & (f <= BAND[1]), g / (np.abs(g) + 1e-12), 0)
    return np.fft.irfft(g, n)[:MAX_LAG]


def analyse(played, captured, window=1.0, hop=0.5, ref_spans=None):
    played = played.astype(float) - played.mean()
    captured = captured.astype(float) - captured.mean()
    length, step = int(window * RATE), int(hop * RATE)
    starts = range(MAX_LAG, len(captured) - length + 1, step)
    hs = [response(played, captured, s, length) for s in starts]
    direct = [int(np.argmax(np.abs(h))) for h in hs]
    lag = int(np.median(direct))
    span = slice(lag - 64, lag + TAIL[1])
    aligned = [np.roll(h, lag - d)[span] for h, d in zip(hs, direct)]
    peaks = [abs(h[64]) for h in aligned]
    tails = [np.sum(h[64 + TAIL[0]:] ** 2) / p ** 2 for h, p in zip(aligned, peaks)]
    if ref_spans:
        chosen = [i for i, s in enumerate(starts)
                  if any(a <= s / RATE and s / RATE + window <= b for a, b in ref_spans)]
        if not chosen:
            raise SystemExit("no window lies inside the --ref spans")
        ref = np.mean([aligned[i] / peaks[i] for i in chosen], axis=0)
    else:
        ref = aligned[int(np.argmin(tails))] / peaks[int(np.argmin(tails))]
    rows = []
    for s, h, p, d in zip(starts, aligned, peaks, direct):
        excess = h / p - ref
        tail = np.abs(excess[64 + TAIL[0]:])
        i = int(np.argmax(tail))
        rows.append({
            "t": s / RATE,
            "direct_ms": d / RATE * 1e3,
            "echo_ms": (i + TAIL[0]) / RATE * 1e3,
            "echo_db": 20 * np.log10(max(tail[i], 1e-9)),
            "floor_db": 20 * np.log10(max(np.median(tail), 1e-9)),
            "level": p,
        })
    return rows


def self_test():
    rng = np.random.default_rng(1)
    n = 24 * RATE
    played = rng.integers(-8192, 8192, n + 1920).astype(float)
    room = np.zeros(200)
    room[[0, 7, 30]] = [1.0, -0.5, 0.2]
    direct = np.convolve(played, room)[:n + 1920]
    captured = np.zeros(n)
    base = 900
    captured[:] = 0.01 * direct[:n] if base == 0 else 0.01 * np.roll(direct, base)[:n]
    # Sidetone on from 8 s to 16 s: an echo 2.5 ms behind, 14 dB down.
    echo = np.roll(captured, 120) * 0.2
    captured[8 * RATE:16 * RATE] += echo[8 * RATE:16 * RATE]
    captured += rng.normal(0, 2.0, n)
    rows = analyse(played, captured)
    assert analyse(played, captured, ref_spans=[(0, 7)])[20]["echo_ms"] == rows[20]["echo_ms"]
    on = [r for r in rows if 9 <= r["t"] <= 14]
    off = [r for r in rows if r["t"] <= 6 or r["t"] >= 17]
    assert all(abs(r["direct_ms"] - base / RATE * 1e3) < 0.05 for r in rows), rows[0]
    assert all(abs(r["echo_ms"] - 2.5) < 0.05 and r["echo_db"] > -24 for r in on), on
    assert all(r["echo_db"] < r["floor_db"] + SIGNIFICANT_DB for r in off), off
    assert all(r["echo_db"] > r["floor_db"] + SIGNIFICANT_DB for r in on), on
    print("PASS echo delay finds a 2.5 ms sidetone echo and none without it")


def main(argv):
    if argv[1:] == ["--self-test"]:
        self_test()
        return 0
    args, window, hop, spans = [], 1.0, 0.5, None
    it = iter(argv[1:])
    for a in it:
        if a == "--window":
            window = float(next(it))
        elif a == "--hop":
            hop = float(next(it))
        elif a == "--ref":
            spans = [tuple(float(v) for v in span.split(":")) for span in next(it).split(",")]
        else:
            args.append(a)
    if len(args) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    played = np.fromfile(args[0], dtype="<i2")
    captured = np.fromfile(args[1], dtype="<i2")
    print("    t  direct ms  echo ms  echo dB  floor dB  level")
    for r in analyse(played, captured, window, hop, spans):
        mark = " echo" if r["echo_db"] > r["floor_db"] + SIGNIFICANT_DB else ""
        print(f"{r['t']:5.1f} {r['direct_ms']:10.3f} {r['echo_ms']:8.3f} {r['echo_db']:8.1f}"
              f" {r['floor_db']:9.1f} {r['level']:6.3f}{mark}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
