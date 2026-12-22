#!/usr/bin/env bash
# Host tests and ARM images. Part of tools/check.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
out=${KOZA_BUILD_DIR:-build}
out=$(realpath -m "$out")
mkdir -p "$out/reports"
files=(app/*.[ch] core/*.[ch] tests/*.c tests/usb/*.c sim/*.c tools/*.c boards/kz-t1/*.[ch]
    platform/bes3005/*.[ch] platform/bes3005/usb/*.[ch])
clang-format --dry-run --Werror "${files[@]}"
for target in host arm; do
    opts=(-DCMAKE_C_COMPILER=clang)
    if [[ $target == arm ]]; then
        # The headset images are built by check-usb.sh.
        opts=(-DCMAKE_TOOLCHAIN_FILE="$root/cmake/arm.cmake" -DKOZA_HEADSET=OFF)
    fi
    dir="$out/$target"
    cmake -G Ninja -S . -B "$dir" -DCMAKE_BUILD_TYPE=Debug "${opts[@]}"
    cmake --build "$dir"
    if [[ $target == host ]]; then
        clang-tidy -p "$dir" core/*.c tests/*.c
    else
        clang-tidy sim/*.c boards/kz-t1/*.c platform/bes3005/*.c -- -std=c17 -ffreestanding -Icore -Iplatform/bes3005 -Iboards/kz-t1 --target=arm-none-eabi -mcpu=cortex-m4
        clang-tidy app/*.c -- -std=gnu17 -ffreestanding -DKOZA_STANDALONE -DKOZA_HEADSET_OUTPUT -Icore \
            -Iplatform/bes3005 -Iplatform/bes3005/usb -Iboards/kz-t1 --target=arm-none-eabi -mcpu=cortex-m4
    fi
    if [[ $target == host ]]; then
        ctest --test-dir "$dir" --output-on-failure --no-tests=error \
            --output-junit "$out/reports/$target.xml"
    fi
done
