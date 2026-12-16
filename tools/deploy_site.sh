#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
# Publish site/ (tools/release.sh builds it) at bm-1.caffo.cc, as wrangler.jsonc says, with Dosage's web fonts beside
# it. The fonts' files are not in the repository (README, "The screen's typeface"): they are copied from this machine
# into site/fonts/, which git ignores, and the pages fall back to Barlow where they are missing.
set -eu
cd "$(dirname "$0")/.."
FONTS="${BM_DOSAGE_DIR:-$HOME/Fonts/Dosage-1.201/TTF}/../WOFF2"
[ -f site/index.html ] || { echo "deploy_site.sh: no site/: run tools/release.sh VERSION first"; exit 1; }
for f in Dosage-Humanist.woff2 Dosage-Mono.woff2; do
    [ -f "$FONTS/$f" ] || { echo "deploy_site.sh: no $FONTS/$f: the site would be in Barlow"; exit 1; }
    cp "$FONTS/$f" site/fonts/
done
npx -y wrangler@latest deploy
