#!/bin/bash
# Builds the Mac programs against an SDL2 that runs on macOS 11 and later, as the game's Mac build does.
# Usage: tools/mac/build.sh <SDL2 prefix> [arm64|x86_64] [<out folder>]
# The SDL2 prefix comes from the game's tools/mac/build_sdl2.sh (the SDL2 source release built for one
# architecture). Homebrew's SDL2 is sdl2-compat on SDL3: it needs macOS 26, so it is good for a build on this Mac
# only. The out folder (default build/mac-<arch>/out) gets bosman-editor, bosman-editor-cli and libSDL2-2.0.0.dylib.
# The universal app, signing and notarisation come with the beta release.
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SDL="$(cd "${1:?give the SDL2 prefix}" && pwd)"
ARCH="${2:-arm64}"
B="$REPO/build/mac-$ARCH"
OUT="${3:-$B/out}"
[ -f "$SDL/lib/cmake/SDL2/SDL2Config.cmake" ] || { echo "build.sh: $SDL has no lib/cmake/SDL2." >&2; exit 2; }
cmake -S "$REPO" -B "$B" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="$ARCH" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 -DSDL2_DIR="$SDL/lib/cmake/SDL2" >/dev/null
cmake --build "$B" -j4
mkdir -p "$OUT"
cp "$B/bosman-editor" "$B/bosman-editor-cli" "$OUT/"
cp -L "$SDL/lib/libSDL2-2.0.0.dylib" "$OUT/"
install_name_tool -delete_rpath "$SDL/lib" "$OUT/bosman-editor"   # the copy finds SDL2 beside itself only
echo "== $OUT"
