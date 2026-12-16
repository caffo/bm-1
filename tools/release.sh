#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
# Build release VERSION on this machine, test it, and publish it on GitHub. A release is drawn in Dosage, whose
# file is not in the repository, so it is built where the file is and not on GitHub (README, "Publishing a release").
#   tools/release.sh 0.1-beta             builds and tests; the release's files are left in app/build/release-0.1-beta/
#   tools/release.sh 0.1-beta --publish   the same, then tags v0.1-beta, pushes the tag and makes the GitHub release
# A version with a suffix (0.1-beta) is a prerelease. Needs what ./build.sh needs, Emscripten or docker for the .rfm1
# (tools/emsdk_build.sh) and, to publish, gh.
set -eu
cd "$(dirname "$0")/.."
V="${1:?usage: tools/release.sh VERSION [--publish]}"
FONT="${BM_DOSAGE_DIR:-$HOME/Fonts/Dosage-1.201/TTF}"
PY="${PYTHON:-python3}"
OUT="app/build/release-$V"
[ -f "$FONT/Dosage-Humanist.ttf" ] || { echo "release.sh: no Dosage-Humanist.ttf in $FONT (BM_DOSAGE_DIR)"; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo "release.sh: the tree has changes, commit them first"; exit 1; }
# the fonts' OpenType features need Pillow's raqm (base/tools/gen_font.py)
"$PY" -c "from PIL import features; assert features.check('raqm')" 2>/dev/null ||
    { echo "release.sh: $PY has no Pillow with raqm (PYTHON names another python3)"; exit 1; }
export PYTHON="$PY"
rm -rf "$OUT"
mkdir -p "$OUT"
./build.sh --release "$V" | tee "$OUT/build.log"
grep -q '^font set dosage' "$OUT/build.log" || { echo "release.sh: the package is not drawn in Dosage"; exit 1; }
cp "app/build/bm-$V.fwsc" "$OUT/"
cp app/build/bm.bin "$OUT/bm-$V-app.bin"
cp app/build/firmware.json "$OUT/"
sh tests/run_tests.sh
# the app for host apps (.rfm1), by Emscripten
sh tools/emsdk_build.sh --rfm1 --release "$V" | tee "$OUT/rfm1.log"
grep -q '^font set dosage' "$OUT/rfm1.log" || { echo "release.sh: the .rfm1 is not drawn in Dosage"; exit 1; }
cp "app/build/bm-$V.rfm1" "$OUT/"
(cd "$OUT" && shasum -a 256 "bm-$V.fwsc" "bm-$V-app.bin" "bm-$V.rfm1" firmware.json > SHA256SUMS)
echo "release $V is in $OUT:"
cat "$OUT/SHA256SUMS"
[ "${2:-}" = --publish ] || { echo "not published (--publish tags v$V and makes the GitHub release)"; exit 0; }
case "$V" in *-*) PRE=--prerelease ;; *) PRE= ;; esac
git tag "v$V"
git push origin "v$V"
gh release create "v$V" --verify-tag --title "BM-1 $V" --generate-notes $PRE \
    "$OUT/bm-$V.fwsc" "$OUT/bm-$V-app.bin" "$OUT/bm-$V.rfm1" "$OUT/firmware.json" "$OUT/SHA256SUMS"
