#!/usr/bin/env bash
# RESON8 for the FM-1 - build-inside-linux.sh
# Runs inside WSL's Ubuntu (as root; the .bat launcher does that). Downloads are kept in a cache once (shared with the
# BENCH and Game of Life kits when they are on the same PC). Each run resets Kitten Rack to the pinned commit (RESON8 uses
# only its drivers and build script), lays the files from "reson8-files" over it, builds, and copies the firmware to "output".
set -euo pipefail
KIT="$(cd "$(dirname "$0")" && pwd)"
C="${FM1_CACHE:-$KIT/cache}"
KR_URL="https://github.com/BlackKittenDevices/kitten-rack.git"
KR_COMMIT="40cc0f68ebf7b28609de290c704ed8277b57c17d"     # Kitten Rack, 2026-11-15: the drivers (as BENCH and Game of Life)
SDK_URL="https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git"
SDK_TAG="AC79NN_SDK_V1.2.1_2023-12-13"
TEST="${AX_TEST_NO_JIELI:-0}"                             # 1 = skip the toolchain and the compile (a quick check of the steps)
VERSION="$(tr -d ' \r\n' < "$KIT/reson8-files/VERSION")"
OUT_NAME="reson8-fm1-v$VERSION.fwsc"

step() { echo; echo "--- $*"; }
mkdir -p "$C" "$KIT/output"
if [ "$(uname -m)" != x86_64 ]; then echo "This needs an x86-64 (Intel/AMD) Linux: $(uname -m) found."; exit 1; fi
if [ "$(id -u)" != 0 ] && [ "$TEST" != 1 ]; then echo "Run this as root (the launcher does)."; exit 1; fi
echo "RESON8 v$VERSION  (drivers: Kitten Rack ${KR_COMMIT:0:7})"

step "1/5 Linux packages"
missing=""
for p in git python3 curl xz-utils ca-certificates; do dpkg -s "$p" >/dev/null 2>&1 || missing="$missing $p"; done
if [ -n "$missing" ]; then apt-get update -y && apt-get install -y $missing; fi
echo "python $(python3 --version | cut -d' ' -f2)"

step "2/5 Kitten Rack source (drivers and build script)"
SRC="$C/kitten-rack"
if [ ! -d "$SRC/.git" ]; then git clone "$KR_URL" "$SRC"; fi
git -C "$SRC" cat-file -e "$KR_COMMIT^{commit}" 2>/dev/null || git -C "$SRC" fetch origin
git -C "$SRC" checkout -q -f "$KR_COMMIT"
git -C "$SRC" clean -q -fdx -e web/node_modules
cp -R "$KIT/reson8-files/." "$SRC/"
echo "reset to ${KR_COMMIT:0:7}, RESON8's files laid over it"

step "3/5 JieLi toolchain"
TC="$C/jieli/toolchain"
if [ "$TEST" = 1 ]; then echo "(test mode: skipped)"
elif [ ! -x "$TC/pi32v2/bin/clang" ]; then
  mkdir -p "$C/jieli"
  found="$(find /root -maxdepth 7 -path '*/pi32v2/bin/clang' -type f 2>/dev/null | grep -v "^$C/" | head -1 || true)"
  if [ -n "$found" ]; then
    ln -sfn "$(dirname "$(dirname "$(dirname "$found")")")" "$TC"
    echo "reusing $(dirname "$(dirname "$(dirname "$found")")")"
  else
    sh "$SRC/tools/get_toolchain.sh" "$C/jieli"
  fi
fi

step "4/5 JieLi AC79 SDK files"
SDK="$C/ac79-sdk"
if [ "$TEST" = 1 ]; then echo "(test mode: skipped)"
elif [ ! -d "$SDK/cpu/wl82/tools" ]; then
  rm -rf "$SDK"
  git clone --filter=blob:none --no-checkout --depth 1 --branch "$SDK_TAG" "$SDK_URL" "$SDK"
  git -C "$SDK" sparse-checkout set cpu/wl82/tools
  git -C "$SDK" checkout -q
fi

step "5/5 Firmware"
cd "$SRC"
if [ "$TEST" = 1 ]; then echo "(test mode: compile skipped)"; exit 0; fi
export JIELI_TOOLCHAIN="$TC" AC79_SDK="$SDK"
mkdir -p build
python3 tools/build.py 2>&1 | tee build/build.log
[ -f build/matryoshka.fwsc ] || { echo "No firmware file was made."; exit 1; }
cp build/matryoshka.fwsc "$KIT/output/$OUT_NAME"
grep -E "RAM .data|pool [0-9]+ B of|soft-double" build/build.log || true
echo
echo "Firmware: output/$OUT_NAME"
