#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo (after AMB-1's tools/publish_pages.sh, by Charles Vestal)
# Build the site for release VERSION (tools/make_pages.py) into site/, replacing what was there: the front page,
# the manual, the web installer with the package, and the emulator. It publishes nothing: site/ is what the host
# of the site serves.
#   tools/build_site.sh 0.1          (after ./build.sh --release 0.1)
set -e
cd "$(dirname "$0")/.."
V="${1:?usage: tools/build_site.sh VERSION}"
PKG="app/build/bm-$V.fwsc"
[ -f "$PKG" ] || { echo "no $PKG: run ./build.sh --release $V first"; exit 1; }
sh tools/emsdk_build.sh --web --release "$V"
rm -rf site
"${PYTHON:-python3}" tools/make_pages.py "$PKG" "$V" site
echo "the site for $V is in site/"
