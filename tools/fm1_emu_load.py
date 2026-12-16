#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo & Contributors
"""Measure an fm1-base firmware's render load on fm1-emu, as an FM-1 would run it.

  tools/fm1_emu_load.py ELF FWSC MS [--keys SCRIPT] [--from MS] [--mhz 360] [--sections] [--show SYM]

Runs fm1-live (https://github.com/joakimeriksson/fm1-emu) headless with FM1_STRICT=1 for MS
emulated ms and reads fm1-base's own figures (fm1b_dbg, base/device/main_fm1.c) after every audio
block: the time the render took, and the blocks that came late. The load is that time as a share
of the block's 5.8 ms, which is what the Setup page shows as CPU, without its smoothing.

With fm1.toml's audio_ahead = true, fm1-base counts a block late only when the block rendered before it
could not be copied in time, so `late blocks` is no longer the count of dropouts: fm1-live's `starved:`
line is (30 s of BM-1 at --mhz 150: 380 starved halves, 10 late blocks). The load, the late blocks, --show
and the count of starts are as of the last audio block. When no block came in the run's last second, a
`silent:` line says when the audio stopped (a firmware in safe mode renders none).

fm1-live needs tools/fm1-emu-peek.patch (FM1_BENCH_PEEK). FM1_LIVE names the binary; the default
is ~/GitHub/fm1-emu/target/release/fm1-live. SCRIPT is fm1-live's FM1_BENCH_KEYS.
--sections splits the figures by song section (BM-1: en_section). --show prints the byte at SYM or
SYM+OFFSET at the last audio block, to tell which preset played (BM-1: cur_sub)."""
import argparse
import os
import subprocess
import sys

BUDGET_US = 256 * 1000000 / 44100  # APP_BLOCK frames at FS (base/device/main_fm1.c: budget)
SECTIONS = ["INTRO", "VERSE", "BRIDGE", "CHORUS", "DRIFT", "BLAST", "BREAK", "OUTRO", "BUILDUP", "BREAKDOWN"]
LIVE = os.environ.get("FM1_LIVE", os.path.expanduser("~/GitHub/fm1-emu/target/release/fm1-live"))


def symbols(elf):
    out = subprocess.run(["nm", elf], capture_output=True, text=True, check=True).stdout
    return {f[2]: int(f[0], 16) for f in (line.split() for line in out.splitlines()) if len(f) == 3}


def figures(us):
    """the mean, the 99th percentile and the peak of the blocks' render times as % of a block, and the blocks over 100 %"""
    us = sorted(us)
    pct = lambda v: 100 * v / BUDGET_US
    return pct(sum(us) / len(us)), pct(us[len(us) * 99 // 100]), pct(us[-1]), sum(u > BUDGET_US for u in us)


def stats(us):
    mean, p99, peak, over = figures(us)
    return f"mean {mean:5.1f} %  p99 {p99:5.1f} %  peak {peak:5.1f} %  over budget {over} of {len(us)} blocks"


def trouble(notes):
    """the lines of a run's notes that say the firmware failed: a fault, a crash, a halt, a restart, audio
    that stopped, or a misaligned RAM access (which faults on an FM-1; FM1_STRICT_LOG lists each)"""
    words = ("fault", "crash", "halt", "restarted", "silent", "misaligned")
    return [n for n in notes if any(w in n.lower() for w in words)]


def measure(elf, fwsc, ms, keys="", start=4000, mhz="360", sections=False, show=None):
    """One run of `ms` emulated ms. Returns the render time in us of every block from `start` ms, the blocks
    fm1-base counted late, those times by song section ({} without `sections`), the byte at `show`, and
    fm1-live's lines about starved audio, faults, crashes and misaligned accesses, with a line of this
    function's own when the firmware started more than once and one when its audio stopped."""
    sym = symbols(elf)
    # magic, halves, max_us, nested, in_audio, late, timer_irqs, ui_frames, last_us, cpu_q12, boots
    dbg = sym["fm1b_dbg"]
    name, _, off = (show or "fm1b_dbg").partition("+")
    show = sym[name] + int(off or 0)
    peek = [dbg + 4, dbg + 32, dbg + 20, sym["en_section"] & ~3 if sections else dbg, show & ~3, dbg + 40]
    env = dict(os.environ, FM1_STRICT="1", FM1_STRICT_LOG="1", FM1_BENCH_PEEK=",".join(f"{p:x}" for p in peek))
    env.pop("FM1_BENCH_KEYS", None)
    if keys:
        env["FM1_BENCH_KEYS"] = keys
    else:
        env["FM1_BENCH_NOKEYS"] = "1"
    run = subprocess.run([LIVE, "--fwsc", fwsc, "--mhz", mhz, "--bench", str(ms)], env=env, capture_output=True, text=True)
    rows = [[int(v) for v in line.split()[1:]] for line in run.stdout.splitlines() if line.startswith("peek ")]
    rows = [r for r in rows if r[0] >= start]
    if run.returncode or not rows:
        sys.exit(f"fm1-live failed or printed no block (exit {run.returncode}):\n{run.stdout[-2000:]}{run.stderr[-2000:]}")
    notes = [line for line in (run.stdout + run.stderr).splitlines()
             if line.startswith("starved") or "emulated at" in line or trouble([line])]
    if rows[-1][6] != 1:  # fm1-emu's chip reset keeps the RAM, so the count outlives a restart
        notes.append(f"restarted: the firmware started {rows[-1][6]} times")
    if ms - rows[-1][0] > 1000:  # fm1-live prints a row per audio block, so the figures end where the audio did
        notes.append(f"silent: the firmware rendered no audio block after {rows[-1][0]} of {ms} ms")
    shift = 8 * (sym["en_section"] & 3) if sections else 0
    by_section = {name: us for i, name in enumerate(SECTIONS) if sections
                  and (us := [r[2] for r in rows if (r[4] >> shift & 0xff) == i])}
    return [r[2] for r in rows], rows[-1][3] - rows[0][3], by_section, rows[-1][5] >> 8 * (show & 3) & 0xff, notes


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("fwsc")
    ap.add_argument("ms", type=int)
    ap.add_argument("--keys", default="")
    ap.add_argument("--from", dest="start", type=int, default=4000, help="count blocks from this ms (4000)")
    ap.add_argument("--mhz", default="360")
    ap.add_argument("--sections", action="store_true")
    ap.add_argument("--show", metavar="SYM")
    a = ap.parse_args()

    us, late, by_section, shown, notes = measure(a.elf, a.fwsc, a.ms, a.keys, a.start, a.mhz, a.sections, a.show)
    print(*notes, sep="\n", end="\n" if notes else "")
    if a.show:
        print(f"{a.show} {shown}")
    print(f"all      {stats(us)}  late blocks {late}")
    for name, sec_us in by_section.items():
        print(f"{name:8} {stats(sec_us)}")


if __name__ == "__main__":
    main()
