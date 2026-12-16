# Development

On Linux x86-64 install Git, Python 3, curl, tar, CMake 3.22+, Ninja, Clang with ASan/UBSan, clang-format, clang-tidy, ARM GCC, ARM binutils and ARM newlib (headers and libraries). Run `./tools/check.sh` from checkout. The first run downloads the [portable Renode release](https://github.com/renode/renode/releases/tag/v1.17.1) and checks its pinned SHA-256. For offline builds export RENODE with the absolute path to an installed executable.
The separate USB checks also need ALSA development headers and libraries (libasound2-dev on Ubuntu). Run `./tools/check-usb.sh` to build the RAM experiments, run the host models and compile the Linux tools without hardware.

After editing C use `clang-format -i path/to/file.c`. The check runs formatting, static analysis, host tests, ARM linking with memory limits and the [Renode machine](https://renode.readthedocs.io/en/latest/basic/machines.html). See build/reports for JUnit and section sizes. Use `ctest --test-dir build/arm -V` for the monitor transcript. The simulator targets are koza.elf, irq_sim.elf, eq_sim.elf, eq_self_sim.elf and wait_sim.elf. The separate returning calls require a compatible external fixture. There is no device access in these tests.

The proposed CI provider is GitHub Actions. Pushes, pull requests and manual runs archive simulator artifacts and reports. Device updates and public release publication are outside this workflow.

## Extended simulator check

After building, run `python3 tools/soak.py --seed 1` for a reproducible boot or add `--seconds 600` for consecutive seeds. The budget limits when a new case may start. Each case runs in a separate Renode instance with a 90 s timeout. Keep the build unchanged during a series. Supply `--renode /path/to/renode` to override the local installation.

Each boot schedules 32 presses, long holds and random short transitions on both edges. It checks GPIO, accepted counts, missed samples, timing and all eight ring entries after each group of eight. Inputs stay away from the 20 ms debounce boundary. The run tests repeated boots and ring wrap, not uninterrupted hardware uptime.
