#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
"""Make BM-1's site: fm1-base's site (base/tools/make_site.py), with its front page, manual and installer in the
emulator page's colours and fonts (app/web/emu/index.html: its :root, its font links, its body and h1 fonts; the
canonical ones), and with the firmware's name, BM-1, on them, in the page's red wherever it is a title.

  tools/make_pages.py app/build/bm-0.1.fwsc 0.1 OUT_DIR

The front page and the manual are written by fm1-base's converter (base/tools/manual_html.py) with
tools/manual_html.patch on it: a list inside a list is a list, and an indented paragraph after a blank line stays in
its item. The patch is kept here, and the submodule's file is as fm1-base has it.

tools/build_site.sh builds what this makes into site/. base/tools/publish_site.sh makes the site in fm1-base's own
colours and fonts."""
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "base" / "tools"))
import make_site  # noqa: E402  (fm1-base's)

NAME = "BM-1"                     # the firmware's name; fm1.toml's name, "BM", is the stem of the build's files


class PageName(str):
    """NAME for the pages. make_site.py takes one name from fm1.toml: as it is for the pages, in lower case for the
    package's file. So this one's lower() is still fm1.toml's stem."""
    stem = ""

    def lower(self):
        return self.stem


def read_conf(path, base=make_site.read_conf):
    conf = base(path)
    name = PageName(NAME)
    name.stem = conf["name"].lower()
    return dict(conf, name=name)


def write_page(md, dst, conf, home):
    """make_site.page, with tools/manual_html.patch on the converter it runs"""
    with tempfile.TemporaryDirectory() as tmp:
        tool = Path(tmp) / "tools" / "manual_html.py"          # the path the patch names
        tool.parent.mkdir()
        shutil.copy(ROOT / "base" / "tools" / "manual_html.py", tool)
        # git apply, not patch: git is there wherever this repo is, and it takes no hunk whose context changed
        done = subprocess.run(["git", "apply", str(ROOT / "tools" / "manual_html.patch")], cwd=tmp,
                              capture_output=True, text=True)
        if done.returncode:
            raise SystemExit("tools/manual_html.patch does not apply to base/tools/manual_html.py (did fm1-base change "
                             "its list code?). Write the patch again from the new file.\n" + done.stderr)
        args = [sys.executable, str(tool), str(md), str(dst), "--name", conf["name"],
                "--repo", conf.get("repo", ""), "--tagline", conf.get("tagline", "")]
        subprocess.run(args + (["--home"] if home else []), check=True, capture_output=True)


# each page's own colour names (base/tools/manual_html.py's CSS, base/web/installer.html) = the emulator page's
MANUAL = {"paper": "ground", "sheet": "card", "rule": "rule", "ink": "ink", "muted": "muted", "hot": "accent",
          "hot-t": "panel-dim", "cool": "accent", "cool-t": "card",
          "hot-ink": "bad"}        # red as small text: the accent is 3.8:1 on the ground, --bad is 7:1
INSTALLER = {"bg": "ground", "fg": "ink", "dim": "muted", "accent": "panel-lit", "on-accent": "panel-lit-ink",
             "bad": "bad", "focus": "focus"}
# page: its colour names, and its own rules: the name in red where it is a title (the front page's h1, the site
# header's link home, the installer's "Install BM-1"); the installer's "Back up first." is small text in its
# accent, which on the ground is 3.6:1, so it takes --bad
PAGES = {"index.html": (MANUAL, " h1, .site .home { color: var(--hot); }"),
         "manual/index.html": (MANUAL, " .site .home { color: var(--hot); }"),
         "install/index.html": (INSTALLER, " h1 { color: var(--accent); } .backup strong { color: var(--bad); }")}


BASE_FONTS = "Fonts: Barlow Semi Condensed (SIL OFL 1.1)."     # base/web/installer.html's footer


def main(pkg, version, out):
    make_site.read_conf = read_conf
    make_site.page = write_page
    make_site.main(ROOT / "app", pkg, version, out)
    if not (Path(out) / "firmware" / Path(pkg).name).is_file():   # (PageName: the package keeps its file name)
        raise SystemExit(f"{out}/firmware: no {Path(pkg).name}: base/tools/make_site.py names the package another way now")
    shutil.rmtree(Path(out) / "emu" / "o2", ignore_errors=True)   # the emulator build's object files: not the site's
    emu = (ROOT / "app" / "web" / "emu" / "index.html").read_text(encoding="utf-8")
    colours = dict(re.findall(r"--([a-z-]+):\s*(#[0-9a-fA-F]{6})\b", re.search(r":root\s*\{(.*?)\}", emu, re.S).group(1)))
    links = "\n".join(re.findall(r"<link [^>]*fonts\.g[^>]*>", emu))        # the web fonts, as the emulator page loads them
    body, head, mono = (re.search(rf"^{sel} \{{[^}}]*?font:[^;\"]*(\"[^;]*);", emu, re.M | re.S).group(1)
                        for sel in ("body", "h1", "kbd"))
    face = " ".join(re.findall(r"^(?:@font-face|html) \{[^}]*\}", emu, re.M))   # Dosage's files, and no faked bold
    fonts = (f" {face} body {{ font-family: {body}; }} h1, h2, h3 {{ font-family: {head}; }}"
             f" code, pre, kbd, textarea {{ font-family: {mono}; }}"
             " input, input::file-selector-button { font-family: inherit; }")     # the installer's file chooser
    for page, (names, own) in PAGES.items():
        path = Path(out) / page
        html = path.read_text(encoding="utf-8")
        if page == "install/index.html":     # fm1.toml's credits name the typeface: Barlow is the one it falls back to
            if html.count(BASE_FONTS) != 1:
                raise SystemExit(f"{path}: no '{BASE_FONTS}' (did fm1-base change the installer's footer?)")
            html = html.replace(BASE_FONTS, "Other fonts: Barlow Semi Condensed (SIL OFL 1.1).")
        if html.count("</head>") != 1:
            raise SystemExit(f"{path}: no single </head> to put the colours before")
        # :root three times, to win over the installer's :root:not([data-theme="light"])
        css = ":root:root:root { " + " ".join(f"--{k}: {colours[v]};" for k, v in names.items()) + " color-scheme: dark; }"
        css += fonts + own
        path.write_text(html.replace("</head>", f"{links}\n<style>{css}</style>\n</head>"), encoding="utf-8")
    print(f"name, colours and fonts: {', '.join(PAGES)} as {NAME}, in app/web/emu/index.html's")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:4])
