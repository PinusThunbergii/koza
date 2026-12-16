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
flags=(-std=gnu17 -ffunction-sections -fdata-sections -DKOZA_BES3005 -Iplatform/bes3005/usb -I"$src" -I"$dwc")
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
clang "${flags[@]}" -DKOZA_USB_HOST_TEST -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Wl,--gc-sections tests/usb/control_test.c "$src"/{tusb,device/usbd,common/tusb_fifo,class/hid/hid_device,class/audio/audio_device}.c \
    -o "$out/control_test"
timeout 10 "$out/control_test"

# Separate FS image. Use warm init and preserve USB-03 FIFO boundaries on reset.
board=platform/bes3005/usb
flags+=(-Icore -Iboards/kz-t1)
clang-format --dry-run --Werror "$board"/enum*.c "$board"/enum*.h
sed -e 's/^bool dcd_init(/bool unused_cold_init(/' \
    -e 's/^  dfifo_device_init(rhport);$/  (void)rhport;/' "$dwc/dcd_dwc2.c" > "$work/warm.c"
grep -q '^bool unused_cold_init(' "$work/warm.c"
grep -q '^  dfifo_device_init(rhport);$' "$dwc/dcd_dwc2.c"
build_enum() {
    local name=$1
    shift
    arm-none-eabi-gcc "$@" -Os -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -ffreestanding -Werror \
        "${flags[@]}" -DKOZA_USB_ENUM -nostdlib -Wl,--gc-sections -T"$board/enum.ld" \
        "$board"/enum{,_descriptors,_eq}.c core/{button,gesture}.c boards/kz-t1/{pads,io}.c "$work/warm.c" "$dwc/dwc2_common.c" \
        "$src"/{tusb,device/usbd,common/tusb_fifo,class/vendor/vendor_device}.c \
        -lc -lgcc -o "$out/$name.elf"
    arm-none-eabi-size "$out/$name.elf"
    arm-none-eabi-objcopy -O binary "$out/$name.elf" "$out/$name.bin"
    sha256sum "$out/$name.bin"
}
build_enum enum
build_enum enum_self -DKOZA_USB_GESTURE_SELFTEST
clang "${flags[@]}" -DKOZA_USB_HOST_TEST -DKOZA_USB_ENUM -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Wl,--gc-sections tests/usb/control_test.c "$board"/enum{_descriptors,_eq}.c core/{button,gesture}.c boards/kz-t1/{eq_input,pads}.c \
    "$src"/{tusb,device/usbd,common/tusb_fifo,class/vendor/vendor_device}.c -o "$out/enum_test"
timeout 10 "$out/enum_test"
clang-format --dry-run --Werror tools/eq_watch.c
clang -std=c17 -Wall -Wextra -Werror tools/eq_watch.c -o "$out/eq_watch"

# Capture only. Bind EP1 IN to the measured FIFO instead of reallocating it.
clang-format --dry-run --Werror "$board/tone.c"
sed 's/^bool dcd_edpt_iso_alloc(/bool unused_iso_alloc(/' "$work/warm.c" > "$work/tone_dcd.c"
arm-none-eabi-gcc -Os -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -ffreestanding -Werror \
    "${flags[@]}" -DKOZA_USB_ENUM -DKOZA_USB_TONE -nostdlib -Wl,--gc-sections -T"$board/enum.ld" \
    "$board"/{enum,tone,audio_clock}.c "$work/tone_dcd.c" "$dwc/dwc2_common.c" \
    "$src"/{tusb,device/usbd,common/tusb_fifo,class/audio/audio_device}.c \
    -lc -lgcc -o "$out/tone.elf"
arm-none-eabi-size "$out/tone.elf"
arm-none-eabi-objcopy -O binary "$out/tone.elf" "$out/tone.bin"
sha256sum "$out/tone.bin"
clang "${flags[@]}" -DKOZA_USB_HOST_TEST -DKOZA_USB_ENUM -DKOZA_USB_TONE -fsanitize=address,undefined \
    -fno-sanitize-recover=all -Wl,--gc-sections tests/usb/tone_test.c "$board/audio_clock.c" \
    "$src"/{tusb,device/usbd,common/tusb_fifo,class/audio/audio_device}.c -o "$out/tone_test"
timeout 10 "$out/tone_test"
clang-format --dry-run --Werror tools/tone_check.c
clang -std=c17 -Wall -Wextra -Werror tools/tone_check.c -lasound -o "$out/tone_check"

# Full duplex uses a different RX depth and fixed non-overlapping TX regions.
clang-format --dry-run --Werror "$board"/{duplex,audio_clock}.c
sed -e 's/^bool dcd_init(/bool unused_cold_init(/' \
    -e 's/^bool dcd_edpt_iso_alloc(/bool unused_iso_alloc(/' \
    -e 's/^  dfifo_device_init(rhport);.*/  koza_duplex_fifo_init();/' \
    "$dwc/dcd_dwc2.c" > "$work/duplex_dcd.c"
test "$(grep -c '^  koza_duplex_fifo_init();' "$work/duplex_dcd.c")" = 2
duplex_flags=("${flags[@]}" -DKOZA_USB_ENUM -DKOZA_USB_TONE -DKOZA_USB_DUPLEX)
audio_sources=("$board/audio_clock.c" "$src"/{tusb,device/usbd,common/tusb_fifo,class/audio/audio_device}.c)
arm-none-eabi-gcc -Os -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -ffreestanding -Werror \
    "${duplex_flags[@]}" -nostdlib -Wl,--gc-sections -T"$board/enum.ld" \
    "$board"/{enum,duplex}.c "$work/duplex_dcd.c" "$dwc/dwc2_common.c" "${audio_sources[@]}" \
    -lc -lgcc -o "$out/duplex.elf"
arm-none-eabi-size "$out/duplex.elf"
arm-none-eabi-objcopy -O binary "$out/duplex.elf" "$out/duplex.bin"
sha256sum "$out/duplex.bin"
clang "${duplex_flags[@]}" -DKOZA_USB_HOST_TEST -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Wl,--gc-sections tests/usb/tone_test.c "${audio_sources[@]}" -o "$out/duplex_test"
timeout 10 "$out/duplex_test"
clang-format --dry-run --Werror tools/duplex_check.c
clang -std=c17 -Wall -Wextra -Werror tools/duplex_check.c -lasound -o "$out/duplex_check"
"$out/duplex_check" --self-test

# One-shot USB to digital TX, with counters on the existing capture endpoint.
clang-format --dry-run --Werror "$board/bridge.c"
arm-none-eabi-gcc -Os -flto -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -ffreestanding -Werror \
    "${duplex_flags[@]}" -DKOZA_USB_BRIDGE -nostdlib -Wl,--gc-sections -T"$board/enum.ld" \
    "$board"/{enum,duplex,bridge}.c core/pcm.c "$work/duplex_dcd.c" "$dwc/dwc2_common.c" "${audio_sources[@]}" \
    -lc -lgcc -o "$out/bridge.elf"
arm-none-eabi-size "$out/bridge.elf"
arm-none-eabi-objcopy -O binary "$out/bridge.elf" "$out/bridge.bin"
sha256sum "$out/bridge.bin"
clang -std=c17 -Wall -Wextra -Werror -DKOZA_USB_BRIDGE -I"$board" tools/duplex_check.c -lasound -o "$out/bridge_check"
"$out/bridge_check" --self-test
clang -std=c17 -Wall -Wextra -Werror -Icore -I"$board" -DKOZA_USB_HOST_TEST -fsanitize=address,undefined \
    -fno-sanitize-recover=all tests/usb/bridge_test.c "$board/bridge.c" core/pcm.c -o "$out/bridge_test"
for reason in nonzero short cancellation; do
    "$out/bridge_test" "$reason"
done
