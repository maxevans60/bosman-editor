#!/bin/bash
# Copies the licence files that each download holds into one folder.
# Usage: tools/release/licences.sh <out folder> <SDL2 LICENSE.txt>
# Bosman Editor is GPL v3 or later (LICENSE). The program holds SDL2 (zlib licence, beside the program as a library),
# Dear ImGui (MIT), the zstd decoder (BSD), the fonts Barlow, Barlow Semi Condensed, Inter and JetBrains Mono (SIL Open
# Font License 1.1) and the Lucide icons (ISC).
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="${1:?give the out folder}"
SDL_LICENCE="${2:?give the LICENSE.txt of the SDL2 release}"
[ -f "$SDL_LICENCE" ] || { echo "licences.sh: no file $SDL_LICENCE." >&2; exit 2; }
mkdir -p "$OUT"
cp "$REPO/LICENSE" "$OUT/LICENSE-Bosman-Editor-GPL-3.0.txt"
cp "$SDL_LICENCE" "$OUT/LICENSE-SDL2-zlib.txt"
cp "$REPO/third_party/imgui/LICENSE.txt" "$OUT/LICENSE-Dear-ImGui-MIT.txt"
cp "$REPO/third_party/barlow/OFL.txt" "$OUT/LICENSE-Barlow-OFL-1.1.txt"
cp "$REPO/third_party/inter/OFL.txt" "$OUT/LICENSE-Inter-OFL-1.1.txt"
cp "$REPO/third_party/jetbrains-mono/OFL.txt" "$OUT/LICENSE-JetBrains-Mono-OFL-1.1.txt"
cp "$REPO/third_party/lucide/LICENSE" "$OUT/LICENSE-Lucide-ISC.txt"
cp "$REPO/third_party/zstd/LICENSE" "$OUT/LICENSE-zstd-BSD.txt"
