#!/usr/bin/env bash
# Offline compatibility checks and RAM build. No USB access.
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/usb
mkdir -p "$out"
clang-format --dry-run --Werror platform/bes3005/usb/*.h tests/usb/*.c
# Configure the ARM build first: it prepares the patched TinyUSB copy from
# the submodule (cmake/tinyusb.cmake) that the checks below compile too.
cmake -G Ninja -S . -B build/headset -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/arm.cmake" > /dev/null
tinyusb=build/headset/tinyusb
src=$tinyusb/src
dwc=$src/portable/synopsys/dwc2
work=$(mktemp -d "$out/obj.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
# The product configuration: duplex audio with the headset HID (tusb_config.h).
flags=(-std=gnu17 -ffunction-sections -fdata-sections -DKOZA_BES3005 -DKOZA_USB_ENUM -DKOZA_USB_TONE
    -DKOZA_USB_DUPLEX -DKOZA_USB_HEADSET -Iplatform/bes3005/usb -I"$src" -I"$dwc")
objects=()
for file in "$src"/{tusb,device/usbd,common/tusb_fifo,class/hid/hid_device,class/audio/audio_device}.c "$dwc"/{dcd_dwc2,dwc2_common}.c; do
    obj=$work/$(basename "$file" .c).o
    arm-none-eabi-gcc -Os -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -ffreestanding -Werror "${flags[@]}" -c "$file" -o "$obj"
    objects+=("$obj")
done
arm-none-eabi-ld -r "${objects[@]}" -o "$out/tinyusb.o"
arm-none-eabi-nm -u "$out/tinyusb.o" > "$out/unresolved.txt"
arm-none-eabi-nm --defined-only "$out/tinyusb.o" > "$out/defined.txt"
# dcd_init and dcd_edpt_iso_alloc are Koza's (port.c, duplex.c), renamed away here.
for symbol in tud_rhport_init dcd_int_handler dcd_edpt_open dcd_edpt0_status_complete audiod_open hidd_open; do
    grep -Eq " T $symbol$" "$out/defined.txt" || { echo "Missing $symbol" >&2; exit 1; }
done
arm-none-eabi-size "$out/tinyusb.o" | tee "$out/size.txt"
cp "$tinyusb/LICENSE" "$out/TinyUSB-LICENSE"
clang "${flags[@]}" -DKOZA_USB_HOST_TEST -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Wl,--gc-sections tests/usb/dwc2_test.c -o "$out/dwc2_test"
timeout 10 "$out/dwc2_test"

board=platform/bes3005/usb
# Host tests of the capture path (the product's mode, plus 40 ms blocks).
clang-format --dry-run --Werror "$board/capture_pcm.c" "$board/capture_stats.c"
cc=(clang -std=c17 -Wall -Wextra -Werror -I"$board" -Icore -fsanitize=address,undefined -fno-sanitize-recover=all)
"${cc[@]}" tests/usb/capture_stats_test.c "$board/capture_stats.c" -o "$out/capture_stats_test"
"$out/capture_stats_test"
"${cc[@]}" -DKOZA_CAPTURE_MS=40 -DKOZA_USB_CAPTURE_STATS tests/usb/capture_pcm_test.c \
    "$board"/{capture_pcm,capture_stats}.c core/noise_gate.c -o "$out/capture_pcm_test"
"$out/capture_pcm_test"
"${cc[@]}" -DKOZA_USB_CAPTURE_HW_RATE -DKOZA_USB_CAPTURE_STATS tests/usb/capture_hw_test.c \
    "$board"/{capture_pcm,capture_stats}.c core/noise_gate.c -o "$out/capture_hw_test"
"$out/capture_hw_test"
"${cc[@]}" -DKOZA_CAPTURE_MS=40 -DKOZA_USB_CAPTURE_HW_RATE -DKOZA_USB_CAPTURE_STATS tests/usb/capture_hw_test.c \
    "$board"/{capture_pcm,capture_stats}.c core/noise_gate.c -o "$out/capture_hw40_test"
"$out/capture_hw40_test"
clang-format --dry-run --Werror "$board"/{duplex,audio_clock,speaker,headset,port}.c

# koza-headset: USB duplex through the codec engine, output gate closed (M1).
# The bench loads it with a guard at MEM_IMAGE; see platform/bes3005/memory_map.h.
# Built by CMake (target headset_images); the images are copied to
# build/usb for the bench.
cmake --build build/headset --target headset_images
for name in headset headset_out headset_out_dry headset_long_dry headset_soak_dry headset_music \
    headset_memtest_dry headset_peek_dry headset_peek headset_latency \
    headset_latency_dry headset_ab headset_ab_dry headset_standalone headset_standalone_dry \
    headset_hs_dry headset_settings headset_keyrec; do
    cp build/headset/"$name".{elf,bin} "$out/"
    arm-none-eabi-size "$out/$name.elf"
    sha256sum "$out/$name.bin"
done
cp build/headset/flash_switch.{elf,bin} build/headset/koza_flash.bin "$out/"
arm-none-eabi-size "$out/flash_switch.elf"
python3 tools/flash_image.py --check "$out/koza_flash.bin"
# The flash image must wrap the current standalone build, not an older one.
cmp <(tail -c +33 "$out/koza_flash.bin") "$out/headset_standalone.bin"
arm-none-eabi-nm "$out/headset.elf" | grep ' D koza_report$'

clang-format --dry-run --Werror tools/headset_check.c
clang -std=c17 -Wall -Wextra -Werror tools/headset_check.c -lasound -lm -o "$out/headset_check"
"$out/headset_check" --self-test
clang -std=c17 -Wall -Wextra -Werror -DHEADSET_SECONDS=44 tools/headset_check.c -lasound -lm \
    -o "$out/headset_check44"
clang -std=c17 -Wall -Wextra -Werror -DHEADSET_SECONDS=24 tools/headset_check.c -lasound -lm \
    -o "$out/headset_check24"
for seconds in 290 1790; do
    clang -std=c17 -Wall -Wextra -Werror -DHEADSET_SECONDS=$seconds tools/headset_check.c -lasound \
        -lm -o "$out/headset_check$seconds"
done
if python3 -c 'import numpy' 2>/dev/null; then
    python3 -B tools/echo_delay.py --self-test
else
    echo "SKIP echo delay self-test: numpy is not installed"
fi

