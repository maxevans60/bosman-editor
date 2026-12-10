#!/bin/bash
# Builds the three downloads of one Bosman Editor release (Mac, Windows, Linux), tests and checks them and, with
# --publish, puts them on a GitHub release of maxevans60/bosman-editor. Without --publish it is a dry run: it does all
# of that but the tag and the upload, and prints what it would upload.
#
# Usage:
#   tools/release/make_release.sh --sdl2-mac <folder> --sdl2-mingw <folder> --save <save.sav>
#       [--data <Data folder>] [--schema <schema.json>] [--publish]
#
#   --sdl2-mac    a folder with mac-arm64 and mac-x86_64, the SDL2 2.32.10 builds of the game's tools/mac/build_sdl2.sh
#   --sdl2-mingw  the SDL2 2.32.10 mingw development release (SDL2-devel-2.32.10-mingw, unpacked)
#   --save        the test save: cp-2008.sav, the 2008 checkpoint save of the game's tests (md5 2d7b84fe...). The
#                 tests compare the app's results on it with the game's own values (tests/expected), and the package
#                 checks open it in each download.
#   --data        the game's Data folder (3.9.68 data) for the test sample_database. Without it that test skips.
#   --schema      the schema.json of the game release the tests read. Default tests/data/schema-v1.json, the
#                 schema of game 0.8.3.
#   --publish     tag v<version>, push the tag and upload the release, as a pre-release below 1.0.0. It needs
#                 Max's yes, a checkout at origin/main, and the game release that first ships schema.json
#                 (BOSMAN_FIRST_GAME_RELEASE in src/core/version.h) published: before it, no player has a game
#                 this app reads.
#
# Signing: MAC_SIGN_ID and MAC_NOTARY_PROFILE, as tools/mac/make_app.sh describes. MAC_NOTARY_PROFILE is required.
# Needs: Xcode command line tools, CMake, mingw-w64 (brew install mingw-w64), Docker with linux/amd64 containers
# (Colima with --vz-rosetta), Python 3, and gh for --publish.
#
# The version is the one in CMakeLists.txt; src/core/version.h must hold the same. CHANGELOG.md must hold a
# "## <version>" section, which becomes the release notes.
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
GH_REPO="maxevans60/bosman-editor"
GAME_REPO="maxevans60/cm0102-bosman-edition"
SDL_MAC=""; SDL_MINGW=""; SAVE=""; DATA=""; SCHEMA="$REPO/tests/data/schema-v1.json"; PUBLISH=0
while [ $# -gt 0 ]; do
    case "$1" in
        --sdl2-mac) SDL_MAC="${2:-}"; shift 2 ;;
        --sdl2-mingw) SDL_MINGW="${2:-}"; shift 2 ;;
        --save) SAVE="${2:-}"; shift 2 ;;
        --data) DATA="${2:-}"; shift 2 ;;
        --schema) SCHEMA="${2:-}"; shift 2 ;;
        --publish) PUBLISH=1; shift ;;
        *) echo "make_release.sh: unknown option $1" >&2; exit 2 ;;
    esac
done
for v in SDL_MAC SDL_MINGW SAVE; do
    [ -n "${!v}" ] || { echo "make_release.sh: give --$(echo $v | tr 'A-Z_' 'a-z-' | sed 's/sdl-/sdl2-/')." >&2; exit 2; }
done
[ -f "$SAVE" ] || { echo "make_release.sh: no save $SAVE." >&2; exit 2; }
[ -f "$SCHEMA" ] || { echo "make_release.sh: no schema file $SCHEMA." >&2; exit 2; }
[ -z "$DATA" ] || [ -f "$DATA/index.dat" ] || { echo "make_release.sh: $DATA has no index.dat." >&2; exit 2; }
[ -n "${MAC_NOTARY_PROFILE:-}" ] || { echo "make_release.sh: set MAC_NOTARY_PROFILE (tools/mac/make_app.sh)." >&2; exit 2; }
abs() { echo "$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; }
SAVE="$(abs "$SAVE")"; SCHEMA="$(abs "$SCHEMA")"
[ -z "$DATA" ] || DATA="$(cd "$DATA" && pwd)"

VERSION="$(sed -n 's/^project([^)]*VERSION \([0-9][0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt" | head -n 1)"
TAG="v$VERSION"
grep -q "#define BOSMAN_VERSION \"$VERSION\"" "$REPO/src/core/version.h" ||
    { echo "make_release.sh: src/core/version.h does not hold version $VERSION of CMakeLists.txt." >&2; exit 2; }
FIRST_GAME="$(sed -n 's/^#define BOSMAN_FIRST_GAME_RELEASE "\(.*\)"/\1/p' "$REPO/src/core/version.h")"
NOTES="$(awk -v v="## $VERSION" 'index($0, v) == 1 { on = 1; next } /^## / && on { exit } on' "$REPO/CHANGELOG.md")"
[ -n "$NOTES" ] || { echo "make_release.sh: CHANGELOG.md has no section for $VERSION." >&2; exit 2; }
if [ -n "$(git -C "$REPO" status --porcelain)" ]; then
    echo "make_release.sh: commit or remove every change and every new file first, so that the tag names the code that was built." >&2
    exit 2
fi
COMMIT="$(git -C "$REPO" rev-parse HEAD)"
if [ "$PUBLISH" = 1 ]; then
    command -v gh >/dev/null || { echo "make_release.sh: gh is not installed." >&2; exit 2; }
    # Before the game release that first ships schema.json is out, no player has a game this app reads.
    [ "$(gh release view "v$FIRST_GAME" --repo "$GAME_REPO" --json isDraft -q .isDraft 2>/dev/null)" = false ] ||
        { echo "make_release.sh: game release $FIRST_GAME is not published on $GAME_REPO yet. Publish it first." >&2; exit 2; }
    # The release names a commit of main that is on GitHub, not a commit of a branch in review.
    git -C "$REPO" fetch -q origin main
    [ "$COMMIT" = "$(git -C "$REPO" rev-parse origin/main)" ] ||
        { echo "make_release.sh: HEAD $COMMIT is not origin/main. Merge and push first, then run from main." >&2; exit 2; }
    if git -C "$REPO" rev-parse -q --verify "refs/tags/$TAG" >/dev/null || gh release view "$TAG" --repo "$GH_REPO" >/dev/null 2>&1; then
        echo "make_release.sh: $TAG exists already." >&2; exit 2
    fi
fi
OUT="$REPO/build/release-$VERSION"
rm -rf "$OUT"; mkdir -p "$OUT"
echo "make_release.sh: Bosman Editor $VERSION from $COMMIT, test save $(md5 -q "$SAVE")"

echo "== Mac"
"$REPO/tools/mac/make_app.sh" --sdl2-mac "$SDL_MAC" --out "$REPO/build/mac-release"
DMG="$REPO/build/mac-release/Bosman-Editor-$VERSION-mac.dmg"
# The tests on the arm64 build of make_app.sh (tools/mac/build.sh builds in build/mac-arm64).
cmake -S "$REPO" -B "$REPO/build/mac-arm64" -DBOSMAN_TEST_SAVE="$SAVE" -DBOSMAN_TEST_DATA="$DATA" >/dev/null
ctest --test-dir "$REPO/build/mac-arm64" --output-on-failure
"$REPO/tools/mac/check_package.sh" --dmg "$DMG" --schema "$SCHEMA" --save "$SAVE" --out "$OUT/check/mac"
cp "$DMG" "$OUT/"

echo "== Windows"
"$REPO/tools/windows/make_zip.sh" --sdl2-mingw "$SDL_MINGW" --out "$REPO/build/windows-release"
ZIP="$REPO/build/windows-release/Bosman-Editor-$VERSION-windows-x64.zip"
cp "$ZIP" "$OUT/"

echo "== Linux"
# The Linux build and tests in the Ubuntu 22.04 container, the Windows command line's tests under Wine there, and
# the AppImage.
"$REPO/tools/linux/build.sh" --out "$REPO/build/linux-release" --save "$SAVE" ${DATA:+--data "$DATA"} \
    --windows "$REPO/build/windows-release/programs" --appimage "$REPO/build/mac-release/icon-256.png"
APPIMAGE="$REPO/build/linux-release/Bosman-Editor-$VERSION-x86_64.AppImage"
[ -f "$APPIMAGE" ] || { echo "make_release.sh: the Linux build made no AppImage." >&2; exit 1; }
cp "$APPIMAGE" "$OUT/"

echo "== Clean machines"
"$REPO/tools/release/check_clean.sh" --schema "$SCHEMA" --save "$SAVE" --out "$OUT/check" \
    --windows "$OUT/$(basename "$ZIP")" --appimage "$OUT/$(basename "$APPIMAGE")"

FILES=("$(basename "$DMG")" "$(basename "$ZIP")" "$(basename "$APPIMAGE")")
( cd "$OUT" && shasum -a 256 "${FILES[@]}" > SHA256SUMS )
printf '%s\n' "$NOTES" > "$OUT/notes.md"
echo "== Built and checked in $OUT"
ls -la "$OUT"
cat "$OUT/SHA256SUMS"
[ "$(git -C "$REPO" rev-parse HEAD)" = "$COMMIT" ] && [ -z "$(git -C "$REPO" status --porcelain)" ] ||
    { echo "make_release.sh: the checkout changed during the build." >&2; exit 1; }

PRE=()
case "$VERSION" in 0.*) PRE=(--prerelease) ;; esac
if [ "$PUBLISH" != 1 ]; then
    echo "Dry run. With --publish the script runs:"
    echo "  git tag -a $TAG -m \"Bosman Editor $VERSION\" $COMMIT"
    echo "  gh release create $TAG --repo $GH_REPO --draft ${PRE[*]-} --title \"Bosman Editor $VERSION\" --notes-file notes.md ${FILES[*]} SHA256SUMS"
    echo "  git push origin $TAG && gh release edit $TAG --repo $GH_REPO --draft=false --verify-tag"
    exit 0
fi

# A draft first: it holds every file before anything is public. The tag goes up only when the upload worked, and
# the draft becomes the release last. If a step fails, delete the draft (gh release delete) and run again.
git -C "$REPO" tag -a "$TAG" -m "Bosman Editor $VERSION" "$COMMIT"
( cd "$OUT" && gh release create "$TAG" --repo "$GH_REPO" --draft ${PRE[@]+"${PRE[@]}"} --title "Bosman Editor $VERSION" \
    --notes-file notes.md "${FILES[@]}" SHA256SUMS )
git -C "$REPO" push origin "$TAG"
gh release edit "$TAG" --repo "$GH_REPO" --draft=false --verify-tag
echo "Published $TAG."
