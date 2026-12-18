#!/usr/bin/env bash
# Prepare the pinned TinyUSB release for the CMake koza-headset build, once.
# Prints the prepared directory. The edits touch only this extracted copy:
#   - dwc2_common.h includes dwc2_bes3005.h for KOZA_BES3005;
#   - duplex_dcd.c is dcd_dwc2.c with warm init and Koza's fixed FIFO layout.
set -euo pipefail
cd "$(dirname "$0")/.."
version=0.21.0
archive=build/tinyusb-$version.tar.gz
digest=b7cdf35c5ccefb0f61640aff94a732ab4ebcb21498201e4a161545891b23ba01
dir=build/tinyusb-$version-koza
if [[ -f $dir/.ready && $dir/.ready -nt tools/tinyusb.sh ]]; then
    realpath "$dir"
    exit 0
fi
mkdir -p build
if [[ ! -f $archive ]]; then
    part=$(mktemp build/archive.XXXXXXXX)
    trap 'rm -f -- "$part"' EXIT
    curl --fail --location --retry 2 \
        "https://codeload.github.com/hathach/tinyusb/tar.gz/refs/tags/$version" -o "$part" >&2
    mv "$part" "$archive"
    trap - EXIT
fi
echo "$digest  $archive" | sha256sum -c - >&2
rm -rf -- "$dir"
mkdir -p "$dir"
tar -xzf "$archive" -C "$dir" --strip-components=1 "tinyusb-$version/src" "tinyusb-$version/LICENSE"
dwc=$dir/src/portable/synopsys/dwc2
sed -i '/^#if defined(TUP_USBIP_DWC2_STM32)$/c\#if defined(KOZA_BES3005)\n  #include "dwc2_bes3005.h"\n#elif defined(TUP_USBIP_DWC2_STM32)' "$dwc/dwc2_common.h"
grep -q 'dwc2_bes3005.h' "$dwc/dwc2_common.h"
sed -e 's/^bool dcd_init(/bool unused_cold_init(/' \
    -e 's/^bool dcd_edpt_iso_alloc(/bool unused_iso_alloc(/' \
    -e 's/^bool dcd_edpt_open(/bool unused_edpt_open(/' \
    -e 's/^  dfifo_device_init(rhport);.*/  koza_duplex_fifo_init();/' \
    "$dwc/dcd_dwc2.c" > "$dir/duplex_dcd.c"
test "$(grep -c '^  koza_duplex_fifo_init();' "$dir/duplex_dcd.c")" = 2
grep -q '^bool unused_edpt_open(' "$dir/duplex_dcd.c"
printf '\n#include "ep0_status.inc"\n' >> "$dir/duplex_dcd.c"
touch "$dir/.ready"
realpath "$dir"
