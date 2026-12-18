#!/usr/bin/env bash
# The one check to run after source changes. Simulation and host only, no T1.
#   tools/check.sh          everything CI runs
#   tools/check.sh --core   host tests, ARM images and Renode only
set -euo pipefail
cd "$(dirname "$0")/.."
bash tools/check-core.sh
if [[ ${1:-} == --core ]]; then
    exit 0
fi
bash tools/check-usb.sh
venv=build/bridge-venv
if [[ ! -x $venv/bin/python ]] || ! "$venv/bin/python" -c 'import unicorn' 2>/dev/null; then
    python3 -m venv "$venv"
    "$venv/bin/python" -m pip install --quiet unicorn==2.1.4
fi
PYTHON=$venv/bin/python bash tools/check-stream.sh
python3 tools/soak.py --seed 1
echo "PASS all checks (simulation and host only)"
