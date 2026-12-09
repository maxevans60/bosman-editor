#!/bin/bash
# Builds the 64-bit Windows programs on a Mac (or Linux) with mingw-w64, as the game's Windows build does.
# Usage: tools/windows/build.sh <SDL2 mingw development release folder (SDL2-2.x.y)> [<out folder>]
# The SDL2 folder is the unpacked SDL2-devel-2.x.y-mingw release from https://github.com/libsdl-org/SDL/releases
# (the game uses 2.32.10). The out folder (default build/windows/out) gets bosman-editor.exe, bosman-editor-cli.exe
# and SDL2.dll.
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SDL="${1:?give the SDL2 mingw development release folder}"
OUT="${2:-$REPO/build/windows/out}"
SDL="$(cd "$SDL" && pwd)"
[ -f "$SDL/x86_64-w64-mingw32/lib/cmake/SDL2/sdl2-config.cmake" ] || { echo "build.sh: $SDL is not an SDL2 mingw release." >&2; exit 2; }
command -v x86_64-w64-mingw32-gcc >/dev/null || { echo "build.sh: mingw-w64 is not installed (brew install mingw-w64)." >&2; exit 2; }
cmake -S "$REPO" -B "$REPO/build/windows" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$REPO/cmake/mingw-w64-x86_64.cmake" \
    -DSDL2_DIR="$SDL/x86_64-w64-mingw32/lib/cmake/SDL2" >/dev/null
cmake --build "$REPO/build/windows" -j4
mkdir -p "$OUT"
cp "$REPO/build/windows/bosman-editor.exe" "$REPO/build/windows/bosman-editor-cli.exe" \
    "$REPO/build/windows/labels_test.exe" "$OUT/"
cp "$SDL/x86_64-w64-mingw32/bin/SDL2.dll" "$OUT/"
x86_64-w64-mingw32-strip "$OUT/bosman-editor.exe" "$OUT/bosman-editor-cli.exe" "$OUT/labels_test.exe"
echo "== $OUT"
