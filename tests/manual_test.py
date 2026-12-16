#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
"""app/docs/MANUAL.md names every button, page, preset, mode, section and switch position in the
code's tables, spelled as the code spells it; its Parameters table has a row for every knob of every
page; every image it shows is in app/docs/; and its presets table says what the emulator page
(app/web/emu/index.html, the canonical wording) says of each preset; each "twelve" it gives of arrangements, INTROs,
buildups and breakdowns is the engine's count; every image it shows is a shot in Dosage, as a release draws the screen, not in Barlow (README, "The screen's typeface"); and
where it or the site's landing page says "the chord", the name is as the screen draws it, in capitals; and the
site's page of it, as tools/make_pages.py writes it, has an item of its own for every item the manual indents
under another, and keeps in its item a paragraph the manual indents after a blank line. Not
checked: PARAMS' own names
(no screen shows them), the values in the Parameters table, and the rest of the emulator page's text."""
import html
import re
import struct
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "app" / "docs"
TABLES = {
    "app/ui.c": ["VIEW_NAME", "KNOB_LABEL", "BTN_LABEL"],
    "app/dsp/bm.c": ["PIECES", "EN_MODE_NAME", "EN_SEC_NAME", "GVOIC_NAME", "SCOL_NAME", "DSTYLE_NAME"],
}

manual = (DOCS / "MANUAL.md").read_text(encoding="utf-8").replace("\N{MINUS SIGN}", "-")  # OCT− is OCT- in the code
names, missing = {}, []
for path, tables in TABLES.items():
    src = (ROOT / path).read_text(encoding="utf-8")
    for table in tables:
        body = re.search(rf"\b{table}\[[^=;]*=\s*\{{(.*?)\}};", src, re.S)
        names[table] = re.findall(r'"([^"]+)"', body.group(1)) if body else []
        if not names[table]:
            sys.exit(f"{path}: no names found in {table}")
        missing += [f"{table} {n!r}" for n in names[table]
                    if not re.search(rf"(?<![A-Za-z0-9]){re.escape(n)}(?![A-Za-z0-9])", manual)]
for i, knob in enumerate(names["KNOB_LABEL"]):          # four knobs a page, in VIEW_NAME's order
    row = f"| {names['VIEW_NAME'][i // 4]} | {knob} |"
    if row not in manual:
        missing.append(f"Parameters row {row!r}")
images = re.findall(r"!\[[^\]]*\]\((\S+?)[\s)]", manual)
missing += [f"image {img}" for img in images if not (DOCS / img).is_file()]


def colours(png):
    """How many colours a shot of the simulator has. shortcut: reads only what the simulator writes (240 px
    wide, 8-bit RGB, no row filter); decode the PNG in full when a picture comes from elsewhere."""
    data, pos, idat = png.read_bytes(), 8, b""
    while pos < len(data):
        size, kind = struct.unpack(">I4s", data[pos:pos + 8])
        if kind == b"IDAT":
            idat += data[pos + 8:pos + 8 + size]
        pos += 12 + size
    raw, row = zlib.decompress(idat), 1 + 240 * 3
    return len({raw[y + x:y + x + 3] for y in range(0, len(raw), row) for x in range(1, row, 3)})


# Barlow's letters have soft edges, 80 to 97 colours a shot; Dosage is a pixel typeface, 38 to 44 (read 2026-12-02)
missing += [f"image {img} in Dosage (it has {colours(DOCS / img)} colours, a shot in Barlow: sh build.sh --host with the font file)"
            for img in images if (DOCS / img).is_file() and colours(DOCS / img) >= 60]
# the manual's twelves are the engine's: bm_test asks ARR_N arrangements of every block and ARR_MAX fit in one,
# INTRO_N has each preset's INTROs, and DET_N is the rows of a kind of detour for all the presets
bm, flat = (ROOT / "app/dsp/bm.c").read_text(encoding="utf-8"), " ".join(manual.split())


def num(pattern, text):
    return [int(n) for n in re.findall(r"\d+", re.search(pattern, text).group(1))]


twelves = {
    "twelve arrangements of each kind of section": num(r"#define ARR_MAX (\d+)", bm)
    + num(r"#define ARR_N (\d+)", (ROOT / "tests/host/bm_test.c").read_text(encoding="utf-8")),
    "twelve INTROs": num(r"INTRO_N\[EN_NSUBGENRES\] = \{([^}]*)\}", bm),
    "twelve buildups and twelve breakdowns": [num(r"#define DET_N (\d+)", bm)[0] // len(names["PIECES"])],
}
missing += [f"{words!r} (the code has {sorted(set(n))})" for words, n in twelves.items()
            if words not in flat or set(n) != {12}]
landing = (ROOT / "app" / "site" / "landing.md").read_text(encoding="utf-8")
missing += [f"the chord {c} in capitals, as the screen draws it ({where})"
            for where, text in (("the manual", manual), ("app/site/landing.md", landing))
            for c in re.findall(r"the chord ([A-G][\w#]*)", text) if c != c.upper()]
emu = html.unescape((ROOT / "app" / "web" / "emu" / "index.html").read_text(encoding="utf-8"))
presets = re.findall(r"<dt>(\d · \w+)</dt><dd>(.+?) — (.+?)</dd>", emu)   # number and name, subgenre, sound
if [p[0].split()[-1] for p in presets] != names["PIECES"]:
    sys.exit("app/web/emu/index.html: its presets are not the code's PIECES")
for name, subgenre, sound in presets:
    row = f"| **{name}** | {subgenre} | {sound[0].upper()}{sound[1:]} |"
    if row not in manual:
        missing.append(f"presets row {row!r}")
if missing:
    sys.exit("app/docs/MANUAL.md does not have: " + ", ".join(missing))
# the site's page of the manual, as tools/make_pages.py writes it: what the manual indents under a list's item
sys.path.insert(0, str(ROOT / "tools"))
import make_pages  # noqa: E402
import manual_html  # noqa: E402  (fm1-base's: inline() is a line of the manual as the page has it)
with tempfile.TemporaryDirectory() as tmp:
    make_pages.write_page(DOCS / "MANUAL.md", Path(tmp) / "manual.html", {"name": make_pages.NAME}, False)
    page = (Path(tmp) / "manual.html").read_text(encoding="utf-8").replace("\N{MINUS SIGN}", "-")
lost = [f"no item of its own for {t!r}" for t in re.findall(r"^ +(?:-|\d+\.) (.+)$", manual, re.M)
        if "<li>" + manual_html.inline(t) not in page]
# shortcut: a paragraph of one line, indented two spaces; widen the pattern when the manual has another kind
lost += [f"the paragraph {t!r} is outside its item" for t in re.findall(r"\n\n  (\S.*)\n\n", manual)
         if f"<p>{manual_html.inline(t)}</p></li>" not in page]
if lost:
    sys.exit("the site's page of the manual (tools/make_pages.py): " + ", ".join(lost))
print("manual: every name in the code's tables, a row for every knob, every image, the emulator page's presets, "
      "the lists inside lists on the site's page")
