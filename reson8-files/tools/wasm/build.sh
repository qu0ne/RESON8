#!/bin/sh
# Builds RESON8 for the browser: docs/play/reson8.wasm. Needs clang and wasm-ld (Ubuntu: apt install clang lld).
#   sh tools/wasm/build.sh [OUT]      (from reson8-files/; OUT defaults to ../docs/play/reson8.wasm)
set -e
cd "$(dirname "$0")/../.."
OUT="${1:-../docs/play/reson8.wasm}"
V="v$(tr -d ' \r\n' < VERSION)"
mkdir -p "$(dirname "$OUT")"
clang --target=wasm32 -O2 -ffreestanding -nostdlib -fno-builtin-printf -Wno-unused-function -Wno-unused-variable \
  -Itools/wasm/include -Ifirmware/src -DAX_VERSION="\"$V\"" \
  -Wl,--no-entry -Wl,--export-dynamic -Wl,--initial-memory=8388608 -Wl,--max-memory=8388608 -Wl,-z,stack-size=262144 \
  -o "$OUT" tools/wasm/w8_wasm.c
echo "$OUT $(wc -c < "$OUT") B ($V)"
