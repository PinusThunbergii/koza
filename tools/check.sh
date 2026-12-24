#!/usr/bin/env bash
# Everything CI runs, on the computer only: no T1. Simulation and host tests.
#   format, firmware build, host tests, clang-tidy, Unicorn simulations
set -euo pipefail
cd "$(dirname "$0")/.."

clang-format --dry-run --Werror app/*.[ch] core/*.[ch] tests/*.[ch] sim/*.c tools/*.c \
    boards/kz-t1/*.[ch] platform/bes3005/*.[ch] platform/bes3005/usb/*.[ch] \
    platform/bes3005/boot/*.[ch]

# The firmware, as anyone builds it.
cmake -B build > /dev/null
cmake --build build
python3 tools/flash_image.py --check build/koza_flash.bin
arm-none-eabi-size build/koza.elf build/koza_ram.elf build/switch.elf

# Host tests and the bench client.
cmake -B build/host -DKOZA_TESTS=ON -DCMAKE_C_COMPILER=clang > /dev/null
cmake --build build/host
ctest --test-dir build/host --output-on-failure --no-tests=error --output-junit report.xml

# dwc2_test.c compiles the TinyUSB driver into itself: third-party code, not tidied.
clang-tidy -p build/host core/*.c $(ls tests/*.c | grep -v dwc2_test.c)
# newlib's headers (string.h) from the ARM toolchain, wherever the distribution keeps them.
newlib=$(dirname "$(arm-none-eabi-gcc -print-file-name=libc.a)")/../include
arm=(--target=arm-none-eabi -mcpu=cortex-m4 -ffreestanding -isystem "$newlib" -Icore -Iplatform/bes3005 -Iboards/kz-t1)
clang-tidy sim/*.c boards/kz-t1/*.c platform/bes3005/*.c -- -std=c17 "${arm[@]}"
clang-tidy app/*.c -- -std=gnu17 -DKOZA_STANDALONE -Iplatform/bes3005/usb "${arm[@]}"

# The images in the Unicorn emulator (sim/*.py).
venv=build/sim-venv
if [[ ! -x $venv/bin/python ]] || ! "$venv/bin/python" -c 'import unicorn' 2>/dev/null; then
    python3 -m venv "$venv"
    "$venv/bin/python" -m pip install --quiet unicorn==2.1.4
fi
for sim in analog engine headset switch; do
    "$venv/bin/python" -B "sim/$sim.py"
done
echo "PASS all checks (simulation and host only)"
