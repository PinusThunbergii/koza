# Development

On Linux x86-64 install Git, Python 3 (with venv), curl, tar, CMake 3.22+, Ninja, Clang with ASan/UBSan, clang-format, clang-tidy, ARM GCC, ARM binutils, ARM newlib (headers and libraries) and the ALSA development package (libasound2-dev on Ubuntu). Clone with `git clone --recursive` (or run `git submodule update --init` in an existing checkout): TinyUSB 0.21.0 is the submodule `third_party/tinyusb`. Koza's changes to it are the patches in `third_party/tinyusb-patches/`, which `cmake/tinyusb.cmake` applies to a copy in the build tree; the submodule stays clean. ## Build

```
cmake -B build
cmake --build build
```

The ARM toolchain is the default (`cmake/arm.cmake`). Everything lands in `build/`:

| File | What it is |
|---|---|
| `koza_flash.bin`, `switch.bin` | Koza with the switch's header, and the switch for slot B: what `tools/flash.py` writes to flash ([docs/flashing.md](docs/flashing.md)) |
| `koza_ram.bin` | The same firmware loaded into RAM by the bench (`usbval/t1_headset.py`); it never writes flash |
| `koza.elf`, `koza_ram.elf`, `switch.elf` | The same with symbols |

The two Koza images differ only in `KOZA_STANDALONE` (started by the switch: watchdog, attempt bit, cold start) and `KOZA_SETTINGS` (settings kept in flash).

Host tests and the bench client `headset_check`:

```
cmake -B build/host -DKOZA_TESTS=ON
cmake --build build/host
ctest --test-dir build/host
```

A host test is one C program per module in `tests/`, checked with `CHECK`, `CHECK_EQ` and `CHECK_NEAR` from `tests/check.h`: a failure prints the expression and both values, then aborts.

## Check

Run `./tools/check.sh` from the checkout: formatting, both builds, ctest, clang-tidy and the firmware run instruction by instruction on an emulated Cortex-M4 (`sim/analog.py`, `sim/engine.py`, `sim/headset.py`, `sim/switch.py`). The first run installs the Unicorn emulator in `build/sim-venv`.

After editing C use `clang-format -i path/to/file.c`. There is no device access in these checks: the simulations model the registers, they do not prove the hardware. Hardware runs are separate (docs/journal).

CI is GitHub Actions (`.github/workflows/check.yml`): it runs `./tools/check.sh`. Device updates and release publication are outside it.

The lab images, probes and the Renode demo used before 2026-12-22 are in the git tag `lab-2026-12-22`; the later lab images (peek, latency, A/B, memtest, high speed, the dry and session variants) in `lab-images-2026-12-22`.
