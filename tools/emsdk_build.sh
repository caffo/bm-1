#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
# ./build.sh with Emscripten, for --web and --rfm1: here when emcc is on the PATH, or else in Emscripten's image at
# the version the builds were made with (docker; about two minutes; the files it makes are yours, not root's). The
# container sees the Dosage directory, when there is one, at /dosage (README, "The screen's typeface").
#   tools/emsdk_build.sh --web --release 0.1
set -eu
cd "$(dirname "$0")/.."
command -v emcc >/dev/null 2>&1 && exec ./build.sh "$@"
FONT="${BM_DOSAGE_DIR:-$HOME/Fonts/Dosage-1.201/TTF}"
DOSAGE=""
[ -d "$FONT" ] && DOSAGE="-e BM_DOSAGE_DIR=/dosage -v $FONT:/dosage:ro"
# shortcut: $DOSAGE is split on spaces, so the font's directory may have none in its path
# shellcheck disable=SC2086
docker run --rm -e U="$(id -u)" -e G="$(id -g)" -e BM_FONT="${BM_FONT:-}" -e ARGS="$*" $DOSAGE -v "$PWD":/src -w /src \
    emscripten/emsdk:6.0.10 sh -c \
    'apt-get update -qq && apt-get install -y -qq libfribidi0 && setpriv --reuid=$U --regid=$G --clear-groups \
     env HOME=/tmp sh -c "pip3 install -q --user --break-system-packages Pillow && PYTHON=python3 ./build.sh $ARGS"'
