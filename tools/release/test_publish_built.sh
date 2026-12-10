#!/bin/bash
# Tests make_release.sh --publish-built on a fake build folder. Nothing reaches GitHub: the test runs the script in a
# temporary clone whose origin is a temporary bare repository, with a fake gh first on PATH that writes each call to a
# log. Each refusal must stop before any gh call; the last case passes every check and "uploads" through the fake gh.
# Usage: tools/release/test_publish_built.sh <notarised .dmg>
#   The .dmg is a real one from a dry run (build/release-<version>/Bosman-Editor-<version>-mac.dmg): the Gatekeeper
#   and stapler checks need Apple's signature and ticket. The zip and AppImage of the fake folder are small stand-ins.
set -euo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
DMG_REAL="${1:?give a notarised .dmg from a dry run}"
[ -f "$DMG_REAL" ] || { echo "test_publish_built.sh: no file $DMG_REAL." >&2; exit 2; }
VERSION="$(sed -n 's/^project([^)]*VERSION \([0-9][0-9.]*\).*/\1/p' "$REPO/CMakeLists.txt" | head -n 1)"
W="$(mktemp -d)"
trap 'rm -rf "${W:?}"' EXIT
FAILS=0
ok() { echo "ok    $1"; }
bad() { echo "FAIL  $1"; FAILS=$((FAILS + 1)); }

# The clone: main at this checkout's HEAD, origin a bare copy.
git clone -q --no-local "$REPO" "$W/repo"
git -C "$W/repo" checkout -q -B main "$(git -C "$REPO" rev-parse HEAD)"
git clone -q --bare "$W/repo" "$W/origin.git"
git -C "$W/repo" remote set-url origin "$W/origin.git"
git -C "$W/repo" push -q -f origin main
git -C "$W/repo" fetch -q origin
git -C "$W/repo" branch -q -u origin/main main
git -C "$W/repo" config user.name test && git -C "$W/repo" config user.email test@example.invalid
BUILT_FROM="$(git -C "$W/repo" rev-parse HEAD)"

# The fake gh: the game release is out, the editor release is not, create and edit succeed.
mkdir -p "$W/bin"
cat > "$W/bin/gh" <<EOF
#!/bin/bash
echo "gh \$*" >> "$W/gh.log"
case "\$*" in
    "release view v"*"--json isDraft"*) echo false ;;
    "release view v$VERSION"*) exit 1 ;;
    "release create"*|"release edit"*) exit 0 ;;
    *) exit 1 ;;
esac
EOF
chmod +x "$W/bin/gh"

# The fake build folder.
B="$W/built"
make_folder() {
    rm -rf "$B"; mkdir -p "$B"
    cp "$DMG_REAL" "$B/Bosman-Editor-$VERSION-mac.dmg"
    echo "zip stand-in" > "$B/Bosman-Editor-$VERSION-windows-x64.zip"
    echo "AppImage stand-in" > "$B/Bosman-Editor-$VERSION-x86_64.AppImage"
    ( cd "$B" && shasum -a 256 "Bosman-Editor-$VERSION-mac.dmg" "Bosman-Editor-$VERSION-windows-x64.zip" \
        "Bosman-Editor-$VERSION-x86_64.AppImage" > SHA256SUMS )
    echo "notes" > "$B/notes.md"
    echo "$BUILT_FROM" > "$B/BUILT_FROM"
}
run() { # <name> <text the refusal holds, or "" for success> [tag-there]
    rm -f "$W/gh.log"
    local out code=0
    out="$(cd "$W/repo" && PATH="$W/bin:$PATH" tools/release/make_release.sh --publish-built --built "$B" 2>&1)" || code=$?
    if [ -n "$2" ]; then
        # A refusal makes no tag (the last case has the tag of the upload before it, on purpose).
        if [ "$code" != 0 ] && grep -q -- "$2" <<<"$out" && [ ! -f "$W/gh.log" ] &&
            { [ "${3:-}" = tag-there ] || ! git -C "$W/repo" rev-parse -q --verify "refs/tags/v$VERSION" >/dev/null; }; then
            ok "$1"
        else
            bad "$1: exit $code, gh called: $([ -f "$W/gh.log" ] && echo yes || echo no)"; echo "$out" | tail -n 5
        fi
    else
        if [ "$code" = 0 ] && grep -q "release create v$VERSION" "$W/gh.log" &&
            git -C "$W/origin.git" rev-parse -q --verify "refs/tags/v$VERSION" >/dev/null; then
            ok "$1"
        else
            bad "$1: exit $code"; echo "$out" | tail -n 8
        fi
    fi
}

make_folder
git -C "$W/repo" checkout -q -b side
run "refused: not on main" "not on main"
git -C "$W/repo" checkout -q main

git -C "$W/repo" commit -q --allow-empty -m "not pushed"
run "refused: main is not origin/main" "is not origin/main"
git -C "$W/repo" reset -q --hard origin/main

rm "$B/BUILT_FROM"
run "refused: no BUILT_FROM" "has no BUILT_FROM"
echo 0123456789abcdef0123456789abcdef01234567 > "$B/BUILT_FROM"
run "refused: BUILT_FROM is no commit" "not a commit"
make_folder

echo "// changed after the build" >> "$W/repo/src/core/version.h"
git -C "$W/repo" commit -q -am "a change outside tools/release" && git -C "$W/repo" push -q origin main
run "refused: a file outside tools/release changed" "differ from the build"
git -C "$W/repo" reset -q --hard "$BUILT_FROM" && git -C "$W/repo" push -q -f origin main

echo "tampered" >> "$B/Bosman-Editor-$VERSION-windows-x64.zip"
run "refused: a download does not match SHA256SUMS" "does not match SHA256SUMS"
make_folder
rm "$B/Bosman-Editor-$VERSION-x86_64.AppImage"
run "refused: a download is missing" "has no Bosman-Editor-$VERSION-x86_64.AppImage"
make_folder

# A .dmg with no signature and no ticket, with SHA256SUMS made to match it.
hdiutil create -quiet -fs HFS+ -volname Fake -size 2m "$W/fake.dmg"
cp "$W/fake.dmg" "$B/Bosman-Editor-$VERSION-mac.dmg"
( cd "$B" && shasum -a 256 "Bosman-Editor-$VERSION-mac.dmg" "Bosman-Editor-$VERSION-windows-x64.zip" \
    "Bosman-Editor-$VERSION-x86_64.AppImage" > SHA256SUMS )
run "refused: a .dmg Gatekeeper refuses" "Gatekeeper refuses the .dmg"
make_folder

# A later change only to the release script is allowed; then every check passes and the fake gh "uploads".
echo "# a change after the build" >> "$W/repo/tools/release/make_release.sh"
git -C "$W/repo" commit -q -am "release script only" && git -C "$W/repo" push -q origin main
run "passes: only tools/release changed, all checks pass, uploads" ""
if [ -f "$W/gh.log" ] && grep -q -- "--prerelease" "$W/gh.log" && grep -q "Bosman-Editor-$VERSION-x86_64.AppImage SHA256SUMS" "$W/gh.log" &&
    grep -q "release edit v$VERSION" "$W/gh.log"; then
    ok "uploads the three files and SHA256SUMS as a pre-release"
else
    bad "upload call"; cat "$W/gh.log" 2>/dev/null || true
fi
run "refused: the tag exists" "exists already" tag-there

hdiutil info | grep -q "$W" && bad "a disk image stays mounted" || ok "no disk image stays mounted"
[ "$FAILS" = 0 ] && echo PASS || { echo "FAIL: $FAILS checks"; exit 1; }
