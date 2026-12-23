#!/usr/bin/env bash
# Copy the latest Windows build and the mods repo into the test install C:\Games\OXCE-dev.
# Run build-oxce-win64.sh first. Close the game before deploying.
set -euo pipefail
ROOT=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/../../.." && pwd)   # the folder holding OXCE and openxcom-mods
DIST=$ROOT/dist/oxce-win64
MODS=$ROOT/openxcom-mods
GAME=${OXCE_GAME:-/mnt/c/Games/OXCE-dev}

if tasklist.exe 2>/dev/null | grep -i openxcom.exe >/dev/null; then   # not grep -q: with pipefail its early exit fails the pipe
  echo "OXCE is running - close it first." >&2; exit 1
fi
cp "$DIST/openxcom.exe" "$GAME/"
rm -rf "$GAME/common" "$GAME/standard"
cp -r "$DIST/common" "$DIST/standard" "$GAME/"
mkdir -p "$GAME/user/mods"
for m in "$MODS"/*/; do
  [ -f "$m/metadata.yml" ] || continue   # skip tools/
  name=$(basename "$m")
  rm -rf "$GAME/user/mods/$name"
  cp -r "$m" "$GAME/user/mods/$name"
  echo "mod: $name"
done
echo "Deployed to $GAME"
