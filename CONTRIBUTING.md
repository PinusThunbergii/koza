# Development

On Linux x86-64 install Git, Python 3 (with venv), curl, tar, CMake 3.22+, Ninja, Clang with ASan/UBSan, clang-format, clang-tidy, ARM GCC, ARM binutils, ARM newlib (headers and libraries) and the ALSA development package (libasound2-dev on Ubuntu). Clone with `git clone --recursive` (or run `git submodule update --init` in an existing checkout): TinyUSB 0.21.0 is the submodule `third_party/tinyusb`. Koza's changes to it are the patches in `third_party/tinyusb-patches/`, which `cmake/tinyusb.cmake` applies to a copy in the build tree; the submodule stays clean. Run `./tools/check.sh` from the checkout. The first run installs the Unicorn emulator for the simulations.

`tools/check.sh` runs three parts, in order:

- `tools/check-core.sh`: formatting, clang-tidy, the host unit tests in `tests/` (ASan/UBSan) and the ARM build;
- `tools/check-usb.sh`: the TinyUSB object, the USB and capture host tests, every koza-headset image for the bench, the flash switch and the flash image, and the Linux bench client `headset_check`;
- `tools/check-stream.sh`: the firmware run instruction by instruction on an emulated Cortex-M4 (`sim/analog.py`, `sim/engine.py`, `sim/headset.py`, `sim/switch.py`).

After editing C use `clang-format -i path/to/file.c`. There is no device access in these checks: the simulations model the registers, they do not prove the hardware. Hardware runs are separate (docs/journal).

CI is GitHub Actions (`.github/workflows/check.yml`): it runs `./tools/check.sh`. Device updates and release publication are outside it.

The lab images, probes and the Renode demo used before 2026-12-22 are in the git tag `lab-2026-12-22`.
