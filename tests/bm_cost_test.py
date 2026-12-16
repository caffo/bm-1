#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
"""tools/bm_cost.py reads its measures right: the key script that picks a preset, the pass mark, the
profile's samples summed per stage, and the sound guard's two figures. The expected values were
measured or worked by hand. Not checked: the runs on fm1-emu and the
renders themselves, which take minutes."""
import contextlib
import io
import math
import sys
import tempfile
from array import array
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import bm_cost

# the script for Cosmic, the second preset; Raw takes the same script without the turn
assert bm_cost.keys(1) == "1500:PLAY,1600:PLAY^,2000:e6:+1,3000:PLAY,3100:PLAY^", bm_cost.keys(1)
assert bm_cost.keys(0) == "1500:PLAY,1600:PLAY^,3000:PLAY,3100:PLAY^", bm_cost.keys(0)
assert bm_cost.keys(5).count("e6:+1") == 5 and "2600:e6:+1" in bm_cost.keys(5), bm_cost.keys(5)

# the figures of 2026-11-29 (mean, peak): only the lightest preset had room
assert bm_cost.misses(76.4, 100.4) and bm_cost.misses(105.6, 129.9)
assert not bm_cost.misses(56.2, 69.9)
assert bm_cost.misses(60.0, 90.1) and not bm_cost.misses(70.0, 90.0)

# a profile: the samples that land on a jump-table label inside render_chunk are the master stage's,
# the main loop and the second core are left out, and the points add up to the preset's mean load
NM = """02000100 t input
02001000 t dirt_clip
02002000 t render_guitars
02003000 t render_chunk
02003800 t .GJTIE61_0_0_
02004000 t plat_buttons
02005000 t render_wind
02006000 t echoes
"""
TPROF = """0 0x02000110 400
0 0x02001010 100
0 0x02002010 300
0 0x02003010 100
0 0x02003810 100
0 0x02004010 50
0 0x02005010 60
0 0x02006010 40
1 0x02002010 999
m0 0x02002000 5
"""
points = bm_cost.stage_points(NM, TPROF, 70.0)
assert [round(p, 6) for p in points] == [30.0, 0.0, 0.0, 10.0, 20.0, 0.0, 10.0], points
assert len(points) == len(bm_cost.STAGES)

# the master stage runs from RAM: its function, the wow and flutter it calls, its own copy of the
# waveshaper and the echo and reverb sends are there, each in the column of what it does
NM_RAM = NM + """01c01000 t master_stage
01c02000 t wf_mod
01c03000 t dirt_clip_ram
01c04000 t render_sends
01c05000 B mixl
"""
TPROF_RAM = """0 0x02002010 300
0 0x02003010 50
0 0x01c01010 150
0 0x01c02010 50
0 0x02001010 100
0 0x01c03010 300
0 0x01c04010 50
"""
points = bm_cost.stage_points(NM_RAM, TPROF_RAM, 100.0)
assert [round(p, 6) for p in points] == [30.0, 0.0, 0.0, 40.0, 25.0, 5.0, 0.0], points

# the sound guard: the same render twice is silence apart and no louder; a render 1 dB quieter is 1 dB
# quieter in every second, and the difference is 19.3 dB below the render (20 log10 of 1 - 10^(-1/20))
SECOND = 2 * 44100
loud = array("i", (int(1e6 * math.sin(i * 0.05)) for i in range(2 * SECOND)))
change, residual = bm_cost.compare(loud, loud)
assert change == 0.0 and residual == -math.inf, (change, residual)
change, residual = bm_cost.compare(loud, array("i", (int(x * 10 ** (-1 / 20)) for x in loud)))
assert abs(change - 1.0) < 0.01 and abs(residual + 19.3) < 0.1, (change, residual)
# one second 1 dB quieter and the other the same: the largest change of any one second counts
half = array("i", loud[:SECOND]) + array("i", (int(x * 10 ** (-1 / 20)) for x in loud[SECOND:]))
assert abs(bm_cost.compare(loud, half)[0] - 1.0) < 0.01
# silence in both renders is no change
assert bm_cost.compare(array("i", [0] * SECOND), array("i", [0] * SECOND)) == (0.0, -math.inf)

# a run's notes: a misaligned access and a restart are trouble, the emulator's speed and its starved audio are not
NOTES = ["starved: 0 audio halves the firmware did not refill in time", "misaligned 4-byte access at 0x01c00001",
         "6000 ms emulated at 360 MHz in 13.17 s wall: 0.46x real time", "restarted: the firmware started 2 times"]
assert bm_cost.fm1_emu_load.trouble(NOTES) == [NOTES[1], NOTES[3]]
# a run whose audio stops before its end is trouble too (a firmware in safe mode renders no block): fm1-live is
# a stand-in here that prints one block at 5000 ms and one at 5006 ms, whatever the run's length
emu = bm_cost.fm1_emu_load
real = emu.LIVE, emu.symbols
with tempfile.TemporaryDirectory() as tmp:
    emu.LIVE, emu.symbols = str(Path(tmp, "fm1-live")), lambda elf: {"fm1b_dbg": 0}
    Path(emu.LIVE).write_text("#!/bin/sh\necho peek 5000 1 3000 0 0 0 1\necho peek 5006 2 3000 0 0 0 1\n")
    Path(emu.LIVE).chmod(0o755)
    try:
        *_, notes = emu.measure("elf", "fwsc", 9000)
        assert emu.trouble(notes) == ["silent: the firmware rendered no audio block after 5006 of 9000 ms"], notes
        *_, notes = emu.measure("elf", "fwsc", 5500)
        assert notes == [], notes
    finally:
        emu.LIVE, emu.symbols = real
# a firmware that restarted plays Raw again, whatever the preset the run asked for: load reports what the
# firmware did for every preset, not that the key script picked the wrong one
SILENT = "silent: the firmware rendered no audio block after 27855 of 180000 ms"
real = bm_cost.build, emu.measure, bm_cost.BUILD
with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()):
    bm_cost.build, bm_cost.BUILD = lambda: None, Path(tmp)
    for note in SILENT, NOTES[3]:  # either line alone says why Raw played
        Path(tmp, "load.tsv").write_text("Raw\t40.00\n")  # the means of an earlier load, which passed
        emu.measure = lambda *a, **k: ([3000] * 4, 0, {"INTRO": [3000]}, 0, [note])
        try:
            bm_cost.load()
            raise AssertionError(f"load passed six runs with {note}")
        except SystemExit as failed:
            assert all(f"{name}: {note}" in str(failed) for name in bm_cost.PRESETS), failed
            assert not Path(tmp, "load.tsv").exists(), "a failed load left means for the stage table"
    # trouble that restarts nothing does not explain a wrong preset: the key script's miss is still said
    emu.measure = lambda *a, **k: ([3000] * 4, 0, {"INTRO": [3000]}, 3, [NOTES[1]])
    try:
        bm_cost.load()
        raise AssertionError("load passed six runs of the wrong preset")
    except SystemExit as failed:
        assert "played preset 3" in str(failed), failed
    finally:
        bm_cost.build, emu.measure, bm_cost.BUILD = real

# the cost's growth: the count is read from what macOS's /usr/bin/time -l wrote (a preset's 60 s on 2026-11-30);
# a machine that counts no instructions gives none
TIME_L = """        2.30 real         0.83 user         0.03 sys
             1900544  maximum resident set size
                5325  involuntary context switches
          4460206464  instructions retired
          2217285288  cycles elapsed
             1261880  peak memory footprint
"""
assert bm_cost.retired(TIME_L) == 4460206464
assert bm_cost.retired("        0.00 real         0.00 user         0.00 sys\n") is None
assert bm_cost.retired("                   0  instructions retired\n") is None
# a render 20 % slower fails, and so does an engine that cost its lightest preset 18.0 % more (5220 against
# 4424 million); a preset may grow by 1.5 %, and a render that got cheaper passes
assert bm_cost.grew_too_much(1000, 1200) and bm_cost.grew_too_much(4424, 5220)
assert not bm_cost.grew_too_much(1000, 1015) and bm_cost.grew_too_much(1000, 1016)
assert not bm_cost.grew_too_much(1000, 800)
assert not bm_cost.grew_too_much(1000, 1027, bm_cost.CHOSEN_MAX) and bm_cost.grew_too_much(1000, 1028, bm_cost.CHOSEN_MAX)
# an INTRO past a preset's sixth may not count over 1 % more than the costliest of its first six, here the third:
# the eighth of these counts 2 % more than it, and the seventh 1 %; a preset with six INTROs has none to hold
assert bm_cost.over_first_six([900, 950, 1000, 940, 990, 960, 1010, 1020, 800])[6:] == [1.0, 2.0, -20.0]
assert bm_cost.intros_too_dear([900, 950, 1000, 940, 990, 960, 1010, 1020, 800]) == [8]
assert bm_cost.intros_too_dear([900, 950, 1000, 940, 990, 960]) == []
# an INTRO may count what the preset's VERSE does, where that is more than the costliest of the six
assert bm_cost.intros_too_dear([900, 950, 1000, 940, 990, 960, 1010, 1020, 800], verse=1015) == []
assert bm_cost.intros_too_dear([900, 950, 1000, 940, 990, 960, 1010, 1020, 800], verse=1005) == [8]
assert bm_cost.intros_too_dear([900, 950, 1000, 940, 990, 960, 1010, 1020, 800], verse=500) == [8]
# the number that asks the engine for the INTRO a song draws among six is the engine's own
assert f"#define EN_INTRO_OF_SIX {bm_cost.INTRO_OF_SIX}\n" in (bm_cost.ROOT / "app" / "dsp" / "bm.h").read_text()
print("bm_cost: ok")
