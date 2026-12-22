#!/usr/bin/env bash
# Run after check-usb.sh. No board, audio device or system USB access.
set -euo pipefail
cd "$(dirname "$0")/.."
python=${PYTHON:-python3}
if [[ ! -f build/usb/koza_flash.bin ]]; then
    echo "Run ./tools/check-usb.sh first" >&2
    exit 1
fi
"$python" -B sim/analog.py
"$python" -B sim/engine.py
"$python" -B sim/headset.py
"$python" -B sim/switch.py
