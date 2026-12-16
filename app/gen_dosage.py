#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
"""The screen's fonts in Dosage (fm1.toml gen): writes GEN/felucca_font.h over the one fm1-base's
tools/gen_font.py has just written in Barlow.

  gen_dosage.py GEN

Dosage is a paid typeface by Michael Alexander (https://dosage-font.mektxt.com). Its licence allows a bitmap of
it inside a compiled title, and keeps the font file and that bitmap out of a public repository. So the file is not
in this one: it is read from BM_DOSAGE_DIR (~/Fonts/Dosage-1.201/TTF), the header is written to the build
directory only, and a build without the file keeps Barlow. BM_FONT=barlow keeps Barlow with the file there."""
import os
import sys
from pathlib import Path

FILE = "Dosage-Humanist.ttf"
# Dosage is sharp at multiples of 12 px only and has one weight: the role, and how many times 12 px it is drawn
ROLES = [("T", 1), ("XS", 1), ("S", 1), ("B", 1), ("M", 2), ("L", 3)]

app = Path(__file__).resolve().parent
font_dir = Path(os.environ.get("BM_DOSAGE_DIR") or Path.home() / "Fonts" / "Dosage-1.201" / "TTF")
base = next((p / "base" / "tools" for p in app.parents if (p / "base" / "tools" / "gen_font.py").is_file()), None)
if os.environ.get("BM_FONT") == "barlow" or base is None:
    print("font set barlow kept (BM_FONT=barlow, or no fm1-base above the app)")
    sys.exit(0)
if not (font_dir / FILE).is_file():
    print(f"font set barlow kept: no {FILE} in {font_dir} (BM_DOSAGE_DIR)")
    sys.exit(0)

import tomllib  # noqa: E402  (Python 3.11; a build without the font has left by now)

conf = tomllib.loads((app / "fm1.toml").read_text(encoding="utf-8"))
# fm1-base's generator reads its settings from the environment as it is imported, as tools/build.py gives them.
# Each glyph is stored as its lit box (font_trim) whatever fm1.toml says: untrimmed, L at three times 12 px is
# over the 64 KB a face may take
os.environ.update(X0X_FONTSET="barlow", X0X_FONT_DIRS=str(font_dir), FM1_FONT_FULL=" ".join(conf.get("font_full", [])),
                  FM1_FONT_TRIM="1", FM1_FONT_PACK="1" if conf.get("font_pack") else "")
sys.path.insert(0, str(base))
import gen_font  # noqa: E402

full = set(conf.get("font_full", []))
barlow_last = {name: last for name, _, _, _, _, _, last in gen_font.SIZES}   # each role keeps its range of characters
gen_font.FONTSET = "dosage"
gen_font.SIZES = [(name, FILE, 12, times, True, 32, 126 if name in full else barlow_last[name]) for name, times in ROLES]
gen_font.main(str(Path(sys.argv[1]) / "felucca_font.h"))
