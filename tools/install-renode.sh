#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $(uname -sm) == 'Linux x86_64' ]] || { echo 'Set RENODE to your native executable'; exit 1; }
mkdir -p build/tools
cd build/tools
url=https://github.com/renode/renode/releases/download/v1.17.1/renode-1.17.1.linux-portable.tar.gz
curl -fsSL --retry 3 "$url" -o renode.tar.gz
echo 'ac94177678f0ad8f76f0a95bb1b8ad666b448d9a71545b1a06c80b3a847f8d9c  renode.tar.gz' | sha256sum -c -
mkdir -p renode
tar -xzf renode.tar.gz --strip-components=1 -C renode
renode/renode --version
