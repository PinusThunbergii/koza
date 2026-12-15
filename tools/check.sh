#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
renode=${RENODE:-"$root/build/tools/renode/renode"}
if [[ ! -x "$renode" ]]; then
    bash tools/install-renode.sh
fi
mkdir -p build/reports
files=(core/*.[ch] tests/*.c app/*.c)
clang-format --dry-run --Werror "${files[@]}"
for target in host arm; do
    opts=(-DCMAKE_C_COMPILER=clang)
    if [[ $target == arm ]]; then
        opts=(-DCMAKE_TOOLCHAIN_FILE="$root/cmake/arm.cmake" -DRENODE:FILEPATH="$renode")
    fi
    dir="build/$target"
    cmake -G Ninja -S . -B "$dir" -DCMAKE_BUILD_TYPE=Debug "${opts[@]}"
    cmake --build "$dir"
    if [[ $target == host ]]; then
        clang-tidy -p "$dir" core/*.c tests/*.c
    else
        clang-tidy app/*.c -- -std=c17 -ffreestanding -Icore --target=arm-none-eabi -mcpu=cortex-m4
        arm-none-eabi-size -A "$dir/koza.elf" | tee build/reports/sections.txt
    fi
    ctest --test-dir "$dir" --output-on-failure --no-tests=error \
        --output-junit "$root/build/reports/$target.xml"
done
