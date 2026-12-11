#!/usr/bin/env bash
# Build the Windows x64 release executable.
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/windows/build"
DIST="$ROOT/dist"
CC="${CC_WIN64:-x86_64-w64-mingw32-gcc}"
WINDRES="${WINDRES:-x86_64-w64-mingw32-windres}"

mkdir -p "$BUILD" "$DIST"

python3 "$ROOT/windows/gen_resources.py" "$ROOT" "$BUILD"

"$WINDRES" -I "$ROOT" -O coff "$BUILD/resources.rc" -o "$BUILD/resources.o"

"$CC" -O2 -Wall -Wextra -municode \
  -static -static-libgcc -s \
  -I "$BUILD" \
  -o "$DIST/nova-off-windows-x64.exe" \
  "$ROOT/windows/src/nova_off.c" \
  "$BUILD/resources.o" \
  -lshell32 -lole32 -ladvapi32

echo "Built: $DIST/nova-off-windows-x64.exe"
echo "Size:  $(du -h "$DIST/nova-off-windows-x64.exe" | cut -f1)"
