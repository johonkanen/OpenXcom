#!/usr/bin/env bash
# Cross-compile OXCE for 64-bit Windows using MXE, then stage a runnable folder.
# Usage: ./build-oxce-win64.sh            (incremental)
#        ./build-oxce-win64.sh clean      (fresh configure)
set -euo pipefail
ROOT=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/../../.." && pwd)   # the folder holding OXCE and openxcom-mods
MXE=${MXE_DIR:-$(dirname "$ROOT")/mxe}   # MXE cross-compiler
SRC=$ROOT/OXCE
BUILD=$SRC/build-win64
DIST=$ROOT/dist/oxce-win64
export PATH=$MXE/usr/bin:$PATH

[[ "${1:-}" == clean ]] && rm -rf "$BUILD"
mkdir -p "$BUILD"
if [[ ! -f "$BUILD/CMakeCache.txt" ]]; then
  # DEPS_DIR must not exist, or CMake takes the MSVC branch and skips pkg-config.
  (cd "$BUILD" && x86_64-w64-mingw32.static-cmake .. \
      -DCMAKE_BUILD_TYPE=Release -DDEV_BUILD=OFF -DBUILD_PACKAGE=OFF -DDEPS_DIR=/nonexistent)
fi
make -C "$BUILD" -j"$(nproc)"

rm -rf "$DIST" && mkdir -p "$DIST"
cp "$BUILD/bin/openxcom.exe" "$DIST/"
x86_64-w64-mingw32.static-strip "$DIST/openxcom.exe"
cp -r "$SRC/bin/common" "$SRC/bin/standard" "$DIST/"
echo "Built $(cd "$SRC" && git rev-parse --abbrev-ref HEAD)@$(cd "$SRC" && git rev-parse --short HEAD) -> $DIST"
