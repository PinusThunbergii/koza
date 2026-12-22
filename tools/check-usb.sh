#!/usr/bin/env bash
# Offline compatibility checks and RAM build. No USB access.
set -euo pipefail
cd "$(dirname "$0")/.."
version=0.21.0
archive=build/tinyusb-$version.tar.gz
digest=b7cdf35c5ccefb0f61640aff94a732ab4ebcb21498201e4a161545891b23ba01
out=build/usb
mkdir -p "$out"
clang-format --dry-run --Werror platform/bes3005/usb/*.h tests/usb/*.c
if [[ ! -f "$archive" ]]; then
    part=$(mktemp "$out/archive.XXXXXXXX")
    trap 'rm -f -- "$part"' EXIT
    curl --fail --location --retry 2 "https://codeload.github.com/hathach/tinyusb/tar.gz/refs/tags/$version" -o "$part"
    echo "$digest  $part" | sha256sum -c -
    mv "$part" "$archive"
    trap - EXIT
fi
echo "$digest  $archive" | sha256sum -c -
work=$(mktemp -d "$out/src.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
tar -xzf "$archive" -C "$work" --strip-components=1 "tinyusb-$version/src" "tinyusb-$version/LICENSE"
src=$work/src
dwc=$src/portable/synopsys/dwc2
# Insert the board include only into this temporary copy of the pinned release.
sed -i '/^#if defined(TUP_USBIP_DWC2_STM32)$/c\#if defined(KOZA_BES3005)\n  #include "dwc2_bes3005.h"\n#elif defined(TUP_USBIP_DWC2_STM32)' "$dwc/dwc2_common.h"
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
for symbol in tud_rhport_init dcd_init dcd_int_handler dcd_edpt_iso_alloc audiod_open hidd_open; do
    grep -Eq " T $symbol$" "$out/defined.txt" || { echo "Missing $symbol" >&2; exit 1; }
done
arm-none-eabi-size "$out/tinyusb.o" | tee "$out/size.txt"
cp "$work/LICENSE" "$out/TinyUSB-LICENSE"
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
# The bench loads it with a guard at 0x20006000; see headset.ld.
# Built by CMake (target headset_images) from the TinyUSB copy that
# tools/tinyusb.sh prepares; the images are copied to build/usb for the bench.
tinyusb=$(bash tools/tinyusb.sh)
cmake -G Ninja -S . -B build/headset -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/arm.cmake" \
    -DKOZA_TINYUSB_DIR="$tinyusb" > /dev/null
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
# headset.ld's RAM region ends at 0x20018000, where the RX slots start.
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

