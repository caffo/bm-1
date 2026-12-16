#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
# Publish site/ (tools/release.sh builds it) at bm-1.caffo.cc, as wrangler.jsonc says, with Dosage's web font beside
# it. The font's file is not in the repository (README, "The screen's typeface"): it is copied from this machine
# into site/fonts/, which git ignores, and the pages fall back to Barlow where it is missing.
set -eu
cd "$(dirname "$0")/.."
FONT="${BM_DOSAGE_DIR:-$HOME/Fonts/Dosage-1.201/TTF}/../WOFF2/Dosage-Humanist.woff2"
[ -f site/index.html ] || { echo "deploy_site.sh: no site/: run tools/release.sh VERSION first"; exit 1; }
[ -f "$FONT" ] || { echo "deploy_site.sh: no $FONT: the site would be in Barlow"; exit 1; }
cp "$FONT" site/fonts/
npx -y wrangler@latest deploy
