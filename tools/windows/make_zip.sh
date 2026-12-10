#!/bin/bash
# Makes the Windows download: a zip with one folder that holds the window program, the command line, SDL2.dll, the
# licence files and a short read-me. No installer and no Authenticode signature yet.
# Usage: tools/windows/make_zip.sh --sdl2-mingw <SDL2-2.x.y mingw development release> [--out <folder>]
#   --out  default build/windows-release
# The check after the build: each program imports only DLLs that Windows 10 and later hold, and SDL2.dll, which is
# in the zip. mingw's own runtime is linked in (-static), so no libgcc, libstdc++ or libwinpthread DLL is needed.
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SDL=""; OUT="$REPO/build/windows-release"
while [ $# -gt 0 ]; do
    case "$1" in
        --sdl2-mingw) SDL="${2:-}"; shift 2 ;;
        --out) OUT="${2:-}"; shift 2 ;;
        *) echo "make_zip.sh: unknown option $1" >&2; exit 2 ;;
    esac
done
[ -f "$SDL/LICENSE.txt" ] || { echo "make_zip.sh: give --sdl2-mingw <SDL2 mingw development release>." >&2; exit 2; }
SDL="$(cd "$SDL" && pwd)"
VERSION="$(sed -n 's/^project([^)]*VERSION \([0-9][0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt" | head -n 1)"
mkdir -p "$OUT"; OUT="$(cd "$OUT" && pwd)"

rm -rf "$OUT/programs"
"$REPO/tools/windows/build.sh" "$SDL" "$OUT/programs" >/dev/null

# The DLLs each program may import: Windows system DLLs, the Universal C Runtime (in Windows 10 and later) and SDL2.
for f in bosman-editor.exe bosman-editor-cli.exe; do
    bad="$(x86_64-w64-mingw32-objdump -p "$OUT/programs/$f" | sed -n 's/.*DLL Name: //p' | tr -d '\r' |
        grep -v -i -E '^(kernel32|user32|gdi32|shell32|ole32|oleaut32|advapi32|imm32|setupapi|version|winmm|cfgmgr32|ucrtbase|msvcrt)\.dll$|^api-ms-win-crt-[a-z]+-l1-1-0\.dll$|^SDL2\.dll$' || true)"
    [ -z "$bad" ] || { echo "make_zip.sh: $f needs DLLs that the zip does not hold: $bad" >&2; exit 1; }
done

NAME="Bosman-Editor-$VERSION-windows-x64"
DIR="$OUT/stage/Bosman Editor $VERSION"
rm -rf "$OUT/stage"; mkdir -p "$DIR"
cp "$OUT/programs/bosman-editor.exe" "$OUT/programs/bosman-editor-cli.exe" "$OUT/programs/SDL2.dll" "$DIR/"
"$REPO/tools/release/licences.sh" "$DIR/licences" "$SDL/LICENSE.txt"
sed -e "s/@VERSION@/$VERSION/g" "$REPO/tools/release/README.txt.in" | sed 's/$/\r/' > "$DIR/README.txt"
rm -f "$OUT/$NAME.zip"
# -X: no extra file attributes, so that the zip holds the same bytes on each build of the same programs.
( cd "$OUT/stage" && zip -q -r -X "$OUT/$NAME.zip" "Bosman Editor $VERSION" )
unzip -l "$OUT/$NAME.zip"
echo "== $OUT/$NAME.zip"
