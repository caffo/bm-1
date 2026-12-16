#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo & Contributors (forked from AMB-1 by Charles Vestal)
# Build BM-1 with fm1-base (base/, a git submodule).
#   ./build.sh [--release X.Y] [--host | --web | --rfm1]
# BM_APP names another app directory than app/ (tools/bm_cost.py stages: its profile build's copy).
set -e
cd "$(dirname "$0")"
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
if [ -n "${PYTHON:-}" ]; then
    PY="$PYTHON"
elif [ -x /opt/homebrew/bin/python3 ] && /opt/homebrew/bin/python3 -c 'from PIL import features; assert features.check("raqm")' 2>/dev/null; then
    PY="/opt/homebrew/bin/python3"
else
    PY="python3"
fi
[ -f base/tools/build.py ] || { echo "build.sh: no fm1-base in base/ (git submodule update --init --recursive)"; exit 1; }
"$PY" -c 'import PIL' 2>/dev/null || { echo "build.sh: $PY has no Pillow (pip3 install Pillow)"; exit 1; }
exec "$PY" base/tools/build.py "${BM_APP:-app}" "$@"
