#!/usr/bin/env bash
# Run after check-usb.sh. No board, audio device or system USB access.
set -euo pipefail
cd "$(dirname "$0")/.."
python=${PYTHON:-python3}
if [[ ! -f build/usb/stream_sim.elf ]]; then
    echo "Run ./tools/check-usb.sh first" >&2
    exit 1
fi
work=$(mktemp -d build/stream.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
"$python" -B sim/bridge.py
"$python" -B sim/analog.py
"$python" -B sim/engine.py
"$python" -B sim/headset.py
"$python" -B sim/switch.py
"$python" -B sim/tone_dma.py
"$python" -B sim/stream.py "$@"
"$python" -B sim/continuity.py
"$python" -B sim/stream_clock.py
"$python" -B sim/audio.py
"$python" -B sim/stream_wav.py build/koza-stereo.wav "$work/out.wav"
cmp build/koza-stereo.wav "$work/out.wav"
