#!/usr/bin/env bash
# Builds the engine to WebAssembly and copies nega.js + nega.wasm into
# src/wasm/, where the engine worker imports them from.
# Needs an activated Emscripten SDK (source <emsdk>/emsdk_env.sh), or set
# EMSDK to its directory.
set -euo pipefail

cd "$(dirname "$0")/.."
root="$(cd .. && pwd)"

if ! command -v emcmake >/dev/null 2>&1; then
  emsdk_dir="${EMSDK:-$HOME/emsdk}"
  # shellcheck disable=SC1091
  source "$emsdk_dir/emsdk_env.sh" >/dev/null 2>&1 || {
    echo "Emscripten not found: install emsdk or set EMSDK" >&2
    exit 1
  }
fi

emcmake cmake -S "$root/engine" -B "$root/build-wasm" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$root/build-wasm" -j 4
mkdir -p src/wasm
cp "$root/build-wasm/nega.js" "$root/build-wasm/nega.wasm" src/wasm/
echo "copied nega.js and nega.wasm to web/src/wasm/"
