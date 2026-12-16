#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
# Build release VERSION on this machine and test it, then publish it on GitHub. A release is drawn in Dosage, whose
# file is not in the repository, so it is built where the file is and not on GitHub (README, "Publishing a release").
#   tools/release.sh 0.1-beta             builds and tests; leaves the release's files in app/build/release-0.1-beta/
#                                         and commits the site built with the same package (site/)
#   tools/release.sh 0.1-beta --publish   publishes what that left: pushes the branch, tags v0.1-beta and makes the
#                                         GitHub release. It builds nothing
# A version with a suffix (0.1-beta) is a prerelease. Needs what ./build.sh needs, Emscripten or docker for the .rfm1
# and the emulator (tools/emsdk_build.sh) and, to publish, gh.
set -eu
cd "$(dirname "$0")/.."
V="${1:?usage: tools/release.sh VERSION [--publish]}"
OUT="app/build/release-$V"
[ -z "$(git status --porcelain)" ] || { echo "release.sh: the tree has changes, commit them first"; exit 1; }
if [ "${2:-}" = --publish ]; then
    # the tag names the commit the files were built at: later commits may be on top of it
    BUILT="$(cat "$OUT/commit" 2>/dev/null || true)"
    { [ -n "$BUILT" ] && git merge-base --is-ancestor "$BUILT" HEAD; } ||
        { echo "release.sh: $OUT was not built at a commit of this branch: run tools/release.sh $V first"; exit 1; }
    (cd "$OUT" && shasum -a 256 -c SHA256SUMS)
    case "$V" in *-*) PRE=--prerelease ;; *) PRE= ;; esac
    git push origin HEAD
    git tag "v$V" "$BUILT"
    git push origin "v$V"
    # shellcheck disable=SC2086  # PRE is one option or none
    gh release create "v$V" --verify-tag --title "BM-1 $V" --generate-notes $PRE \
        "$OUT/bm-$V.fwsc" "$OUT/bm-$V-app.bin" "$OUT/bm-$V.rfm1" "$OUT/firmware.json" "$OUT/SHA256SUMS"
    exit 0
fi
FONT="${BM_DOSAGE_DIR:-$HOME/Fonts/Dosage-1.201/TTF}"
PY="${PYTHON:-python3}"
[ -f "$FONT/Dosage-Humanist.ttf" ] || { echo "release.sh: no Dosage-Humanist.ttf in $FONT (BM_DOSAGE_DIR)"; exit 1; }
# the fonts' OpenType features need Pillow's raqm (base/tools/gen_font.py)
"$PY" -c "from PIL import features; assert features.check('raqm')" 2>/dev/null ||
    { echo "release.sh: $PY has no Pillow with raqm (PYTHON names another python3)"; exit 1; }
export PYTHON="$PY"
rm -rf "$OUT"
mkdir -p "$OUT"
./build.sh --release "$V" > "$OUT/build.log" 2>&1 || { tail -20 "$OUT/build.log"; exit 1; }
grep -q '^font set dosage' "$OUT/build.log" || { echo "release.sh: the package is not drawn in Dosage"; exit 1; }
cp "app/build/bm-$V.fwsc" "$OUT/"
cp app/build/bm.bin "$OUT/bm-$V-app.bin"
cp app/build/firmware.json "$OUT/"
sh tests/run_tests.sh
# the app for host apps (.rfm1), by Emscripten
sh tools/emsdk_build.sh --rfm1 --release "$V" > "$OUT/rfm1.log" 2>&1 || { tail -20 "$OUT/rfm1.log"; exit 1; }
grep -q '^font set dosage' "$OUT/rfm1.log" || { echo "release.sh: the .rfm1 is not drawn in Dosage"; exit 1; }
cp "app/build/bm-$V.rfm1" "$OUT/"
(cd "$OUT" && shasum -a 256 "bm-$V.fwsc" "bm-$V-app.bin" "bm-$V.rfm1" firmware.json > SHA256SUMS)
# the tests' builds must have left the release's package as it was: the site's installer serves it
cmp "app/build/bm-$V.fwsc" "$OUT/bm-$V.fwsc"
sh tools/build_site.sh "$V" > "$OUT/site.log" 2>&1 || { tail -20 "$OUT/site.log"; exit 1; }
grep -q '^font set dosage' "$OUT/site.log" || { echo "release.sh: the site's emulator is not drawn in Dosage"; exit 1; }
git add site
git diff --cached --quiet || git commit -q -m "Site for BM-1 $V"
git rev-parse HEAD > "$OUT/commit"
echo "release $V is in $OUT, its site in site/ (committed):"
cat "$OUT/SHA256SUMS"
echo "not published: tools/release.sh $V --publish pushes the branch, tags v$V and makes the GitHub release"
