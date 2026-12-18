#!/usr/bin/env bash
# Host tests, ARM images and Renode. Part of tools/check.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
renode=${RENODE:-"$root/build/tools/renode/renode"}
if [[ ! -x "$renode" ]]; then
    bash tools/install-renode.sh
fi
out=${KOZA_BUILD_DIR:-build}
out=$(realpath -m "$out")
mkdir -p "$out/reports"
files=(core/*.[ch] tests/*.c tests/usb/*.c sim/*.c app/*.c tools/*.c boards/kz-t1/*.[ch]
    platform/cortex-m4/*.[ch] platform/bes3005/*.[ch] platform/bes3005/usb/*.[ch])
clang-format --dry-run --Werror "${files[@]}"
for target in host arm; do
    opts=(-DCMAKE_C_COMPILER=clang)
    if [[ $target == arm ]]; then
        opts=(-DCMAKE_TOOLCHAIN_FILE="$root/cmake/arm.cmake" -DRENODE:FILEPATH="$renode")
    fi
    dir="$out/$target"
    cmake -G Ninja -S . -B "$dir" -DCMAKE_BUILD_TYPE=Debug "${opts[@]}"
    cmake --build "$dir"
    if [[ $target == host ]]; then
        clang-tidy -p "$dir" core/*.c tests/*.c
    else
        clang-tidy sim/*.c app/*.c boards/kz-t1/*.c platform/cortex-m4/*.c platform/bes3005/*.c -- -std=c17 -ffreestanding -Icore -Iplatform/bes3005 -Iplatform/cortex-m4 -Iboards/kz-t1 --target=arm-none-eabi -mcpu=cortex-m4
        for variant in LATE SOF TUNE TRACK; do
            defines=("-DKOZA_DMA_${variant}=1")
            if [[ $variant == TRACK ]]; then
                defines+=(-DKOZA_DMA_TUNE=1)
            fi
            clang-tidy platform/bes3005/dma_silence.c -- -std=c17 -ffreestanding -Icore \
                -Iplatform/bes3005 --target=arm-none-eabi -mcpu=cortex-m4 "${defines[@]}"
        done
        arm-none-eabi-objcopy -O binary -j .probe "$dir/koza.elf" "$dir/embedded.bin"
        for call in irq eq eq_self wake wake_self; do
            arm-none-eabi-objcopy -O binary -j .call "$dir/${call}_sim.elf" "$dir/${call}_embedded.bin"
            cmp "$dir/$call.bin" "$dir/${call}_embedded.bin"
        done
        cmp "$dir/probe.bin" "$dir/embedded.bin"
        sha256sum "$dir/probe.bin" > "$out"/reports/probe.sha256
        (cd "$dir" && sha256sum probe.bin dma_silence.bin dma_pcm.bin dma_burst.bin dma_late.bin dma_sof.bin dma_tune.bin dma_track.bin dma_track441.bin irq.bin eq.bin eq_self.bin wake.bin wake_self.bin) > "$out/reports/images.sha256"
        arm-none-eabi-size -A "$dir/koza.elf" | tee "$out"/reports/sections.txt
    fi
    ctest --test-dir "$dir" --output-on-failure --no-tests=error \
        --output-junit "$out/reports/$target.xml"
done
