# KZ T1 validation · 2026-12-16

The overnight run covered a returning SysTick call on one physical KZ T1, a foreground sleep race in the simulated application and two host audio models. All code and results below are local. No firmware was installed.

## Hardware

The [hardware report](bring-up.md) describes the call contract. Five physical SysTick runs restored the loader context and returned to USB audio. The first two delivered 64 interrupts each but failed their separate timing bound. The next three delivered 320 each with timestamps. The interval changed across loader sessions. See bes3005-spec v0.9.0, CALL-03 and IRQ-01. Physical GPIO interrupt routing, low-power wake-up, the full RAM map and audio-mode clock selection remain open.

## Simulator

Renode 1.17.1, Linux x86-64. The [foreground race](bring-up.md#idle-race-in-the-simulator) required a dedicated interleaving to reproduce. The original code and the corrected code both passed the first 170 generated workloads. The corrected image continued through seed 1,088.

| Image | Consecutive seeds | Accepted presses | Register checks | Simulated milliseconds |
|---|---:|---:|---:|---:|
| Before the wait fix | 1–170 | 5,440 | 28,560 | 1,728,825 |
| After the wait fix | 1–1,088 | 34,816 | 182,784 | 11,126,844 |

Each scenario starts a new virtual machine. Interrupted host processes resumed at the first unfinished seed. Only complete passes were counted. Each log entry was checked against the generator for its seed, duration and number of assertions. The first 170 summaries matched byte for byte. Reproduce one case with `python3 tools/soak.py --seed 1088`. The tested simulator load image has SHA256 `4f1e789fc330503d24a6709ec76c98a6e82c15c934fe44369f53d716ca850ff7` after ARM objcopy to binary. This image is for Renode only.

### Open timing issue

With a 50 ms startup interval followed by a 300-second continuous press, the counter read 300,062 ms. There was one accepted press and zero missed samples. After 50 ms released and 50 ms pressed there were two accepted presses, green output and zero missed samples. The timing check failed by exceeding the ±2 ms tolerance. Repeat with `python3 tools/clock_drift.py --hold`. The 120-second diagnostic reproduced the offset at +2 ms and +4 ms with a single held press. The diagnostic runs outside the normal CI smoke suite and exits nonzero when the time bound fails.

A second run without input changes sampled once a minute. A disposable simulator build changed just the reload expression from 23,999 to 24,000. Both used the same 24 MHz model.

| Reload | 60 s | 120 s | 180 s | 240 s | 300 s |
|---|---:|---:|---:|---:|---:|
| 23,999, normal build | +2 ms | +4 ms | +7 ms | +9 ms | +12 ms |
| 24,000, control | −1 ms | −1 ms | −1 ms | −1 ms | −1 ms |

This demonstrates sensitivity to a one-cycle change in this model. No correction was applied to the firmware or the default machine. Treat simulated millisecond timestamps as approximate over long intervals. The physical startup timing observation is a separate experiment.

## Audio and build

The [PCM report](pcm.md) covers a simulated day of sample comparisons and four simulated days of queue monitoring at fixed clock offsets. USB enumeration by Koza, transport feedback and physical audio are still untested.

A fresh export of commit 9a2f7b4 passed three host tests, three Renode tests and seed 1 using Clang 23.1.5, ARM GCC 16.2.0, CMake 4.5.1 and Python 3.14.10. Rebuild with `./tools/check.sh`. Compare the three RAM images against `build/reports/images.sha256` from the ARM output directory. The exported build produced identical RAM images and the same simulator load bytes. The GitHub Actions workflow was checked locally. No remote run was requested.
