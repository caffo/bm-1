#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
"""BM-1's render cost on an FM-1 and what a change does to the sound, one command each:

  tools/bm_cost.py load          the load table: builds the package, runs all six presets on fm1-emu for
                                 180 s of a new song each and says which miss the pass mark (22 minutes)
  tools/bm_cost.py stages        the stage table: profiles a build whose render stages stay functions and
                                 prints each stage's cost in points of a block (35 minutes; after load)
  tools/bm_cost.py guard [REF]   the sound guard: renders 60 s of every preset on the host from the working
                                 tree and from the git ref REF (HEAD) and compares them; exits 1 when the
                                 loudness of any one second moved by more than 0.5 dB (half a minute)
  tools/bm_cost.py growth [REF]  the cost's growth: counts the instructions the host runs for 60 s of every
                                 preset, with the working tree's engine and with REF's (the engine that met
                                 the pass mark on fm1-emu); exits 1 when a preset takes over 1.5 % more (about
                                 seven minutes; macOS on Apple silicon, elsewhere it counts nothing and says so)

load and stages need fm1-emu as tools/fm1_emu_load.py does, and the device build (./build.sh). They run six
emulators at once, so run them in the background. What they leave is in app/build/: load.tsv, profile/,
guard/ (the renders, stereo, 24-bit samples in 32-bit words), growth/."""
import argparse
import bisect
import collections
import math
import operator
import os
import re
import shutil
import subprocess
import sys
from array import array
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import fm1_emu_load

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "app" / "build"
PRESETS = ["Raw", "Cosmic", "Cradle", "Gaze", "Hellenic", "Lover"]
STAGES = {  # the stage table's columns, and the functions whose cycles each one holds
    "Guitars": ["render_guitars"],
    "Synth": ["render_synth"],
    "Drums": ["render_drums"],
    "Waveshaper": ["dirt_clip", "dirt_clip_ram"],  # the master stage runs from RAM and has a copy of its own there
    # master_stage and its wow and flutter; en_render too, where render_chunk is inlined with the stages out of line
    "Master stage": ["master_stage", "wf_mod", "en_render", "render_chunk"],
    "Reverb": ["reverb", "render_sends"],  # render_sends: the sends, the reverb's input filters and the returns
    "Bass, wind, shriek, echo, shimmer": ["render_bass", "render_wind", "render_shriek", "echoes", "shimmer_oct"],
}
PASS = "a mean of 70 % or less, a peak of 90 % or less, no block over 100 %"
# the engine that met the pass mark on fm1-emu; `growth` holds the working tree's
# engine to its cost on the host. Since 2026-12-03 the engine whose six singers cost the FM-1 no more than the
# engine before them did. The host does not tell RAM code from the flash's: only `load` holds what runs from RAM
PASS_REF = "133206f53547774f9fb43e1fa0cfc26614fe5ac1"
GROWTH_MAX = 1.5  # %, of a preset's instructions on the host
# The same with one arrangement chosen for every block: what a song costs
# by what it draws. Before a song drew any arrangement its draws were a beat for the VERSE and one for the CHORUS,
# and of sixteen Cradle songs at e589de6 the costliest took 2.7 % more instructions than the bench's own song
CHOSEN_MAX = 2.7
# A song draws each kind's arrangement by itself, and none of the numbers above joins the costliest row of each
# kind. Cradle's costliest draw counts 3.8 % (2.5 % before its BRIDGE to OUTRO had twelve rows: the VERSE's hammer
# blast and the CHORUS's alternating blast) and was run on fm1-emu at 252 MHz, where the emulator reads what
# the FM-1 itself does: no half of audio lost in 180 s, a mean of 89.9 % where the draw before had 88.9 %. The limit is
# that count and the 0.4 % by which the lowest of three counts moves on a busy machine; a preset whose costliest
# draw is over it is run there the same way before the limit moves
DRAW_MAX = 4.2
# Raw's limit is its own. By their first rows its DRIFT and its OUTRO are one guitar and the wind, the cheapest
# sections of any preset (36 and 39 % of a block at 252 MHz, where its BLAST takes 66 %); ten rows of the DRIFT and
# eleven of the OUTRO have a second guitar, a bass or a drum, and cost up to what a section the whole band plays costs. No section is dearer than Raw's
# costliest was (99.1 million instructions a second against 98.7, a CHORUS on the hammer blast), but a song that draws
# the costliest of each kind counts 6.5 to 6.6 % over the pass mark, where the costliest a song could draw before counts
# 2.2 %. On fm1-emu at 252 MHz, 180 s of that draw lose no half of audio and have no block over 100 %: a mean of
# 63.8 % and a peak of 81.9 %, where Raw's first rows have 60.7 and 79.8 and Cradle's first rows 86.2 and 110.4.
# The limit is that count and
# the 0.4 % a count moves by
# Cosmic's too. The costliest a song could draw before its rows were written (the VERSE's hammer blast with the
# CHORUS's alternating blast) counts 1.9 %; with them 4.5 to 4.7 %, of which 1.9 % is the DRIFT, a sixth of a Cosmic song,
# in the five rows that have the guitars on the amp where the first row has the recorded clean guitar. No section is
# dearer than Cosmic's costliest was (its BLAST by its first row). On fm1-emu at 252 MHz, 180 s of that draw lose no
# half of audio: a mean of 86.1 % and a peak of 109.1 %, where Cosmic's first rows have 82.9 and 108.7 and the draw
# before 83.8 and 108.3; its DRIFT has a mean of 69.8 % where it had 58.9.
# The limit is the lower
# count and the 0.4 % a count moves by, as Raw's is
DRAW_MAX_OF = {"Raw": 6.9, "Cosmic": 4.9}
# the seconds the bench counts a draw over (tests/host/bm_bench.c has the same): a song's every kind of section.
# Cosmic's song is the longest: its OUTRO is at 147 s, after its second DRIFT. Gaze's OUTRO is eight bars, from 119 s to 130.
# Hellenic's OUTRO is from 128 s to 135. Lover is the slowest (120 BPM, a VERSE of twelve bars): its OUTRO is from 184 s to 192
DRAW_S = 120
DRAW_S_OF = {"Cosmic": 160, "Gaze": 132, "Hellenic": 136, "Lover": 192}
# The INTROs are counted apart. Each count above is of a song that opens with the INTRO it draws among six, as the
# bench's song did at the pass mark (EN_INTRO_OF_SIX in app/dsp/bm.h; -DBM_ARR takes it too): Raw's six INTROs cost
# 57 to 90 million instructions a second, so by its INTRO alone a Raw song counts up to 3.2 % more or less, which is
# more than the limit for a number, and all six were there at the pass mark. What is added since is a preset's INTROs
# past its sixth: each is counted over a song's first INTRO_S seconds (an INTRO is 5.5 to 8 s), and none may count
# over INTRO_MAX % more than the costliest of the first six does. A count of 8 s moves by 0.3 % from one run to the
# next; 1 % of it is 7 million instructions, 1.3 million a second of an INTRO.
# An INTRO may cost what the preset's VERSE does too (decided for Lover's twelfth, the whole band and
# the piano over the d-beat): the FM-1 plays that VERSE in every song. The VERSE is counted as the INTROs
# are, by its first row with no voice and no fill, over the INTRO_S seconds that follow a song's first INTRO_S:
# all of them are VERSE in each preset's song 0 (Raw's ends first, at 16.6 s). Where it counts more than the
# costliest of the first six it is the limit's measure: by 6 % in Cosmic, about 1 % in Cradle and 10 % in Lover.
# shortcut: the first six are the measure and are not held themselves, so one of them made dearer lets the others
# be; hold them to the pass mark's engine when one of them is changed
INTRO_OF_SIX = 13
INTROS_FIRST = 6
PAIRS_FIRST = 4  # the buildups, and the breakdowns, each preset had at the pass mark
INTRO_S = 8
INTRO_MAX = 1.0


def keys(preset):
    """fm1-live's script that plays a new song of a preset: stop the song, turn PRESETS one preset at a time
    (the UI moves one per reading), press PLAY"""
    turns = [f"{2000 + 150 * i}:e6:+1" for i in range(preset)]
    return ",".join(["1500:PLAY,1600:PLAY^", *turns, "3000:PLAY,3100:PLAY^"])


def misses(mean, peak):
    """the pass mark (a peak of 90 % or less has no block over 100 %)"""
    return mean > 70.0 or peak > 90.0


def table(head, rows):
    return "\n".join("| " + " | ".join(r) + " |" for r in [head, ["---"] * len(head), *rows])


def build(app=None):
    """./build.sh, its report on stderr so that stdout is the table alone"""
    env = dict(os.environ, BM_APP=str(app)) if app else None
    subprocess.run(["./build.sh"], cwd=ROOT, env=env, stdout=sys.stderr, check=True)


def load():
    build()

    def run(i):
        us, _, by_section, played, notes = fm1_emu_load.measure(
            BUILD / "bm.elf", BUILD / "bm.fwsc", 180000, keys(i), sections=True, show="cur_sub")
        failed = fm1_emu_load.trouble(notes)
        # a firmware that restarted plays Raw again: then its trouble is what to report, not the preset
        if played != i and not any(n.startswith(("restarted:", "silent:")) for n in failed):
            sys.exit(f"bm_cost: the run for {PRESETS[i]} played preset {played}")
        return (fm1_emu_load.figures(us), len(us), max((fm1_emu_load.figures(s)[0], name) for name, s in by_section.items()),
                failed)

    with ThreadPoolExecutor(len(PRESETS)) as ex:
        runs = list(ex.map(run, range(len(PRESETS))))
    print(table(["Preset", "Mean, %", "99th percentile, %", "Peak, %", "Blocks over 100 %", "Heaviest section (mean, %)"],
                [[name, f"{mean:.1f}", f"{p99:.1f}", f"{peak:.1f}", f"{over} of {blocks}", f"{sec} ({sec_mean:.1f})"]
                 for name, ((mean, p99, peak, over), blocks, (sec_mean, sec), _) in zip(PRESETS, runs)]))
    missed = [name for name, ((mean, _, peak, _), *_) in zip(PRESETS, runs) if misses(mean, peak)]
    print(f"\nThe pass mark is {PASS}.", f"Missed by: {', '.join(missed)}." if missed else "Every preset meets it.")
    failed = [f"{name}: {note}" for name, r in zip(PRESETS, runs) for note in r[3]]
    if failed:  # the stage table takes no mean from a run that failed, nor from the load before it
        (BUILD / "load.tsv").unlink(missing_ok=True)
        sys.exit("\nFAIL: a run crashed, restarted or made a misaligned access:\n" + "\n".join(failed))
    (BUILD / "load.tsv").write_text("".join(f"{name}\t{r[0][0]:.2f}\n" for name, r in zip(PRESETS, runs)))
    print("No run crashed, restarted or made a misaligned access.")


def stage_points(nm, tprof, mean):
    """Each stage's cost in points of a block, in STAGES' order: its share of the engine's cycles in a profile
    (fm1-live's FM1_TPROF: `0 PC COUNT` for the first core) times the preset's mean load. A PC belongs to the
    nearest symbol at or below it in `nm`'s list; a jump-table label (.GJT*) is no function, so the cycles
    after one stay with the function it is in (the master stage's loop sits after one). The main loop is left out."""
    syms = sorted((int(f[0], 16), f[2]) for f in map(str.split, nm.splitlines()) if len(f) == 3 and not f[2].startswith(".GJT"))
    addrs = [a for a, _ in syms]
    cycles = collections.Counter()
    for core, pc, n in map(str.split, tprof.splitlines()):
        at = bisect.bisect_right(addrs, int(pc, 16))
        if core == "0" and at:
            cycles[syms[at - 1][1]] += int(n)
    per = [sum(cycles[f] for f in funcs) for funcs in STAGES.values()]
    return [mean * c / sum(per) for c in per]


def stages():
    means = BUILD / "load.tsv"
    if not means.exists() or means.stat().st_mtime < max(f.stat().st_mtime for f in (ROOT / "app" / "dsp").iterdir()):
        sys.exit("bm_cost: stages needs this engine's load table first (tools/bm_cost.py load)")
    means = [float(line.split("\t")[1]) for line in means.read_text().splitlines()]
    # the profile build: a copy of app/ whose fm1.toml gives the engine BM_PROFILE, built beside the normal one
    work = BUILD / "profile"
    shutil.rmtree(work, ignore_errors=True)
    shutil.copytree(ROOT / "app", work / "app", ignore=shutil.ignore_patterns("build"))
    with open(work / "app" / "fm1.toml", "a") as f:
        f.write('o2_cflags = ["-DBM_PROFILE=1"]\n')
    build(work / "app")
    out = work / "app" / "build"
    nm = subprocess.run(["nm", out / "bm.elf"], capture_output=True, text=True, check=True).stdout
    cur_sub = fm1_emu_load.symbols(out / "bm.elf")["cur_sub"] - 0x01C00000  # its place in fm1-live's dump of the RAM

    def run(i):
        cwd = work / PRESETS[i]
        (cwd / "work").mkdir(parents=True)  # fm1-live --shot writes its panel there
        # seconds 8 to 38 of the song; the shot runs past them, because the profile is written after its last ms
        env = dict(os.environ, FM1_STRICT="1", FM1_TPROF=f"{cwd / 'tprof'},8000,38000", FM1_BENCH_KEYS=keys(i),
                   FM1_DUMPRAM=str(cwd / "ram"))
        shot = subprocess.run([fm1_emu_load.LIVE, "--fwsc", out / "bm.fwsc", "--mhz", "360", "--shot", "39000"],
                              cwd=cwd, env=env, capture_output=True, text=True)
        if shot.returncode or not (cwd / "tprof").exists():
            sys.exit(f"bm_cost: fm1-live wrote no profile for {PRESETS[i]} (exit {shot.returncode}):\n{shot.stderr[-2000:]}")
        if (played := (cwd / "ram").read_bytes()[cur_sub]) != i:
            sys.exit(f"bm_cost: the profile for {PRESETS[i]} played preset {played}")
        return stage_points(nm, (cwd / "tprof").read_text(), means[i])

    with ThreadPoolExecutor(len(PRESETS)) as ex:
        rows = list(ex.map(run, range(len(PRESETS))))
    print(table(["Preset", *STAGES, "All"], [[name, *(f"{p:.1f}" for p in points), f"{sum(points):.1f}"]
                                             for name, points in zip(PRESETS, rows)]))


def compare(a, b):
    """Two renders of the same length: the largest change of loudness in any one second (RMS, dB), and the
    residual, the RMS of their difference in dB below the first one's (-inf: they are the same)."""
    assert len(a) == len(b), "the two renders differ in length"
    power = lambda x: sum(map(operator.mul, x, x))
    # one step of the 24-bit output is the floor, so that a silent second compares as no change
    db = lambda x: 10 * math.log10(max(power(x) / max(len(x), 1), 1.0))
    second = 2 * 44100
    change = max(abs(db(a[i:i + second]) - db(b[i:i + second])) for i in range(0, len(a), second))
    diff = power(array("q", map(operator.sub, a, b)))
    return change, 10 * math.log10(diff / max(power(a), 1)) if diff else -math.inf


def benches(ref, out):
    """the host bench built twice in a new `out`: bm_ref with the engine of the git ref, bm_tree with the working tree's"""
    shutil.rmtree(out, ignore_errors=True)
    (out / "ref").mkdir(parents=True)
    engine = subprocess.run(["git", "archive", ref, "app/dsp"], cwd=ROOT, capture_output=True, check=True).stdout
    subprocess.run(["tar", "-x", "-C", out / "ref"], input=engine, check=True)
    # shortcut: both engines get the working tree's bm_bench.c and base/, upgrade when a ref changes what they call
    for name, dsp in (("ref", out / "ref" / "app" / "dsp"), ("tree", ROOT / "app" / "dsp")):
        subprocess.run([os.environ.get("CC", "cc"), "-O2", "-ffp-contract=off", "-std=c99", "-DEN_HOST", f"-I{dsp}",
                        f"-I{ROOT / 'base' / 'include'}", *(["-DBENCH_ARR"] if name == "tree" else []), "-o", out / f"bm_{name}",
                        ROOT / "tests" / "host" / "bm_bench.c", dsp / "bm.c"], check=True)


def retired(time_l):
    """the instructions a command ran, from what macOS's `/usr/bin/time -l` wrote about it; None where it counts none"""
    count = re.search(r"(\d+) +instructions retired", time_l)
    return (int(count.group(1)) or None) if count else None


def grew_too_much(ref, tree, most=GROWTH_MAX):
    """the host's pass mark: `tree` instructions against `ref` at the pass mark are over `most` % more"""
    return 100.0 * (tree - ref) > most * ref


def over_first_six(alone):
    """how far each INTRO of a preset counts over the costliest of its first six, in %; `alone` is the count of a song
    with each of the preset's INTROs, from the first"""
    first = max(alone[:INTROS_FIRST])
    return [100.0 * (now - first) / first for now in alone]


def intros_too_dear(alone, verse=0, most=INTRO_MAX):
    """the numbers of a preset's INTROs past its sixth that count over `most` % more than the costliest of the six
    and than `verse`, the count of the preset's VERSE over as long"""
    limit = max(*alone[:INTROS_FIRST], verse)
    return [k for k, now in enumerate(alone, 1) if k > INTROS_FIRST and grew_too_much(limit, now, most)]


def growth(ref):
    """The host's time for a render doubles on a busy machine; the lowest of three counts of its instructions is
    the same to 0.4 % there. Both engines are built here and now, so the compiler and the machine cancel out.
    The count grows 0.6 to 1.2 times as fast as the load on fm1-emu (the engines after the waveshaper's, the
    guitars' and the synth's cost was cut, each against the engine after the drums' and the space's was),
    and at 603994e the pass mark left a preset's peak 3 % of room at least (Cradle's, 87.4 % against
    90, with the six singers): hence 1.5 %. At 133206f the peaks have 19 % of room or more and the limit stays:
    at 252 MHz, the clock at which fm1-emu reads Cosmic's BLAST where the FM-1 itself did (93 to 95 %, on a build
    before the singers that was not itself run at that clock), the mean of that BLAST is 92 %."""
    def count(cmd):
        return retired(subprocess.run(["/usr/bin/time", "-l", *cmd], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                                      text=True, check=True).stderr)

    try:
        counts_here = count(["true"])
    except (OSError, subprocess.CalledProcessError):  # no /usr/bin/time, or one without -l
        counts_here = None
    if not counts_here:
        print("The cost's growth is not checked here: this machine counts no instructions (macOS on Apple silicon does).")
        return
    out = BUILD / "growth"
    benches(ref, out)
    # A count holds what the kernel did around the run too, which for a second now and then is 5 % of it: the
    # lowest of three rounds, a few seconds apart
    def lowest_of(runs, rounds=3):
        with ThreadPoolExecutor(min(len(runs), 2 * (os.cpu_count() or 4))) as ex:
            counted = [list(ex.map(count, runs)) for _ in range(rounds)]
        if None in sum(counted, []):
            sys.exit("bm_cost: /usr/bin/time counted no instructions for a run of the bench")
        return [min(of_a_run) for of_a_run in zip(*counted)]

    def draw(i, rows):
        """the bench's run of preset i with one arrangement for each kind of section, INTRO to OUTRO: what -DBM_ARR takes"""
        return [out / "bm_tree", str(i), ",".join(map(str, rows))]

    # a preset's arrangements of each kind of section, INTRO to OUTRO; the presets that have more than one of a kind
    blocks = [[int(n) for n in rows.split(",")]
              for rows in subprocess.run([out / "bm_tree", "counts"], capture_output=True, text=True, check=True).stdout.split()]
    several = [i for i, rows in enumerate(blocks) if max(rows) > 1]
    # each of those is counted again with each of its numbers chosen
    chosen = [(i, k) for i in several for k in range(1, max(blocks[i]) + 1)]
    lowest = lowest_of([[out / f"bm_{name}", str(i)] for i in range(len(PRESETS)) for name in ("ref", "tree")]
                       + [[out / "bm_tree", str(i), str(k)] for i, k in chosen])
    counts = list(zip(lowest[:2 * len(PRESETS):2], lowest[1:2 * len(PRESETS):2]))
    with_chosen = dict(zip(chosen, lowest[2 * len(PRESETS):]))

    def against(i, now):
        return [f"{now / 1e6:.0f}", f"{100.0 * (now - counts[i][0]) / counts[i][0]:+.1f}"]

    print(table(["Preset", "Instructions for 60 s at the pass mark, millions", "Instructions for 60 s now, millions", "Growth, %"],
                [[name, f"{was / 1e6:.0f}", *against(i, now)] for i, (name, (was, now)) in enumerate(zip(PRESETS, counts))]))
    grown = [name for name, (was, now) in zip(PRESETS, counts) if grew_too_much(was, now)]
    if grown:
        sys.exit(f"\nFAIL: the render takes over {GROWTH_MAX:g} % more instructions than at the pass mark: {', '.join(grown)}.\n"
                 "Measure the load on fm1-emu (tools/bm_cost.py load). If every preset still meets the pass mark there, "
                 "set PASS_REF in tools/bm_cost.py to the new commit.")
    print(f"\nNo preset takes over {GROWTH_MAX:g} % more instructions than at the pass mark (commit {ref[:7]}).")
    if not several:
        return
    print("\n" + table(["Preset", "Arrangement chosen", "Instructions for 60 s, millions", "Against the pass mark, %"],
                       [[PRESETS[i], str(k), *against(i, now)] for (i, k), now in with_chosen.items()]))
    grown = [f"{PRESETS[i]} with arrangement {k}" for (i, k), now in with_chosen.items() if grew_too_much(counts[i][0], now, CHOSEN_MAX)]
    if grown:
        sys.exit(f"\nFAIL: over {CHOSEN_MAX:g} % more instructions than the preset at the pass mark: {', '.join(grown)}.\n"
                 "Change the arrangement, or measure the load with it on fm1-emu (tools/bm_cost.py load).")
    print(f"\nWith any arrangement chosen, no preset takes over {CHOSEN_MAX:g} % more than at the pass mark.")
    # A tap of SEL plays a buildup and a breakdown, twelve bars, and the song goes on from its next VERSE: the
    # sections between are not played, so a tapped song's 60 s are other sections than the bench's (at the pass mark
    # Cosmic's count 4.1 to 6.1 % more with a tap than without: the tap takes its DRIFT out of them). A tapped song is
    # held to the tapped song of the pass mark, whose tap drew one of four pairs: the same 60 s of the bench's own
    # song (-1) with SEL tapped as its first VERSE begins, with each number chosen, which chooses its own pair,
    # against the costliest of the four there
    four = range(1, PAIRS_FIRST + 1)
    at_mark = lowest_of([[out / "bm_ref", str(i), "0", "-1", "60", str(p)] for i in several for p in four])
    most_at_mark = {i: max(at_mark[n * len(four):][:len(four)]) for n, i in enumerate(several)}
    tapped = dict(zip(chosen, lowest_of([[out / "bm_tree", str(i), str(k), "-1", "60", "0"] for i, k in chosen])))
    print("\n" + table(["Preset", "Arrangement chosen, and its buildup and breakdown after a tap of SEL",
                        "Instructions for 60 s, millions", "Against the costliest of the four pairs at the pass mark, %"],
                       [[PRESETS[i], str(k), f"{now / 1e6:.0f}", f"{100.0 * (now - most_at_mark[i]) / most_at_mark[i]:+.1f}"]
                        for (i, k), now in tapped.items()]))
    grown = [f"{PRESETS[i]} with {k}" for (i, k), now in tapped.items() if grew_too_much(most_at_mark[i], now, CHOSEN_MAX)]
    if grown:
        sys.exit(f"\nFAIL: with a tap of SEL, over {CHOSEN_MAX:g} % more instructions than the preset's costliest pair "
                 f"at the pass mark: {', '.join(grown)}.\nChange the buildup or the breakdown of that number, or measure "
                 "the load with it on fm1-emu (tools/bm_cost.py load).")
    print(f"\nWith any arrangement chosen and SEL tapped, no preset takes over {CHOSEN_MAX:g} % more than with a tap at "
          "the pass mark.")
    # A song draws each kind's arrangement by itself, so it can join rows that no number joins: each kind's costliest
    # row together. A kind's rows are ranked with the other kinds by their first row; the draw they make is then
    # counted against the first rows, and what it adds to them in a minute is added to the count of number 1. The
    # bench counts all of these over DRAW_S seconds, in which a song plays every kind of section, and with the
    # Shriek and the Fills at 0, so that a count is the rows' (where the cries and the fills fall moves it by half a
    # percent, and would rank two rows by chance)
    def rows(i, s=None, k=None):
        """preset i's first rows after the INTRO its song draws among six; with s and k, its k-th of kind s instead"""
        got = [INTRO_OF_SIX] + [1] * (len(blocks[i]) - 1)
        if s is not None:
            got[s] = k
        return got

    kinds = [(i, s, k) for i in several for s, n in enumerate(blocks[i]) if s for k in range(1, n + 1)]
    alone = lowest_of([draw(i, rows(i, s, k)) for i, s, k in kinds], rounds=2)
    most, costliest = {}, {i: rows(i) for i in several}
    for (i, s, k), now in zip(kinds, alone):
        if now > most.get((i, s), 0):
            most[i, s], costliest[i][s] = now, k
    pairs = lowest_of([cmd for i in several for cmd in (draw(i, rows(i)), draw(i, costliest[i]))])
    draws = [(i, with_chosen[i, 1] + (joined - first) * 60 // DRAW_S_OF.get(PRESETS[i], DRAW_S))
             for i, first, joined in zip(several, pairs[::2], pairs[1::2])]
    limit = {i: DRAW_MAX_OF.get(PRESETS[i], DRAW_MAX) for i in several}
    print("\n" + table(["Preset", f"The costliest arrangement of each kind of section, INTRO to OUTRO ({INTRO_OF_SIX}: the INTRO "
                        "the song draws among six)", "Instructions for 60 s, millions", "Against the pass mark, %", "Limit, %"],
                       [[PRESETS[i], ",".join(map(str, costliest[i])), *against(i, now), f"{limit[i]:g}"] for i, now in draws]))
    grown = [PRESETS[i] for i, now in draws if grew_too_much(counts[i][0], now, limit[i])]
    if grown:
        sys.exit("\nFAIL: a song that draws the costliest arrangement of each kind of section takes more instructions over the "
                 f"preset at the pass mark than its limit: {', '.join(grown)}.\nChange the costliest arrangement, or "
                 "measure the load with that draw on fm1-emu.")
    print("\nWith the costliest arrangement of each kind of section drawn together, no preset is over its limit.")
    twelve = [i for i in several if blocks[i][0] > INTROS_FIRST]
    if not twelve:
        return
    # song 0 with each INTRO of such a preset, its sections by their first rows, with no voice and no fill
    opens = [(i, k) for i in twelve for k in range(1, blocks[i][0] + 1)]
    # and the song the bench counts by, for 0 s, INTRO_S and twice that: its VERSE over INTRO_S seconds is what the
    # last counts over the second, with the first added, the engine's start, which every INTRO's count holds too
    spans = (0, INTRO_S, 2 * INTRO_S)
    counted = lowest_of([[*draw(i, rows(i, 0, k)), "0", str(INTRO_S)] for i, k in opens]
                        + [[*draw(i, rows(i)), "0", str(s)] for i in twelve for s in spans])
    intros = {i: [now for (j, _), now in zip(opens, counted) if j == i] for i in twelve}
    verse, shown = {}, []
    for n, (i, of_each) in enumerate(intros.items()):
        start, first, both = counted[len(opens) + len(spans) * n:][:len(spans)]
        verse[i] = start + both - first
        names = [*map(str, range(1, len(of_each) + 1)), f"none: the VERSE, {INTRO_S} to {2 * INTRO_S} s"]
        shown += [[PRESETS[i], name, f"{now / 1e6:.0f}", f"{over:+.1f}"] for name, now, over
                  in zip(names, of_each + [verse[i]], over_first_six(of_each + [verse[i]]))]
    print("\n" + table(["Preset", "INTRO", f"Instructions for {INTRO_S} s of the song, millions",
                        "Against the costliest of its first six, %"], shown))
    grown = [f"{PRESETS[i]}'s INTRO {k}" for i, of_each in intros.items() for k in intros_too_dear(of_each, verse[i])]
    if grown:
        sys.exit(f"\nFAIL: over {INTRO_MAX:g} % more instructions than the costliest of the preset's first six INTROs "
                 f"and than its VERSE: {', '.join(grown)}.\nChange the INTRO, or measure the load with it on fm1-emu.")
    print(f"\nNo INTRO past a preset's sixth takes over {INTRO_MAX:g} % more than the costliest of its first six "
          "or than the preset's VERSE, whichever takes more.")


def guard(ref):
    out = BUILD / "guard"
    benches(ref, out)

    def render(i):
        pair = []
        for name in ("ref", "tree"):
            raw = out / f"{PRESETS[i]}-{name}.raw"
            with open(raw, "wb") as f:
                subprocess.run([out / f"bm_{name}", str(i)], stdout=f, check=True)
            pair.append(array("i", raw.read_bytes()))
        return compare(*pair)

    with ThreadPoolExecutor(len(PRESETS)) as ex:
        rows = list(ex.map(render, range(len(PRESETS))))
    print(table(["Preset", "Largest change of loudness in one second, dB", "Residual, dB below the render"],
                [[name, f"{change:.2f}", "silence" if residual == -math.inf else f"{-residual:.1f}"]
                 for name, (change, residual) in zip(PRESETS, rows)]))
    listen = [name for name, (_, residual) in zip(PRESETS, rows) if residual > -40.0]
    if listen:
        print(f"\nResidual less than 40 dB below the render: {', '.join(listen)}. Listen to an A/B pair of these.")
    moved = [name for name, (change, _) in zip(PRESETS, rows) if change > 0.5]
    if moved:
        sys.exit(f"\nFAIL: the loudness of a second moved by more than 0.5 dB: {', '.join(moved)}.")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("measure", choices=["load", "stages", "guard", "growth"])
    ap.add_argument("ref", nargs="?", help="the git ref to compare the working tree with (guard: HEAD; growth: the pass mark's commit)")
    a = ap.parse_args()
    {"load": load, "stages": stages, "guard": lambda: guard(a.ref or "HEAD"),
     "growth": lambda: growth(a.ref or PASS_REF)}[a.measure]()


if __name__ == "__main__":
    main()
