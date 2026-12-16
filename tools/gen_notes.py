#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Rodrigo Caffo
"""The recorded notes the engine plays (app/dsp/notes_pcm.h): four of a grand piano for the synth's Piano colour, four
of an electric guitar for the guitars' clean arpeggio, and two sung ones for the clean voice of Gaze's Shriek.

  tools/gen_notes.py PIANO_DIR GUITAR_DIR VOICE_DIR     each holds its files of NOTES, as downloaded

The piano is a Steinway, from the University of Iowa Musical Instrument Samples by Lawrence Fritts
(https://theremin.music.uiowa.edu/MIS.html): "these recordings have been freely available on this website and may
be downloaded and used for any projects, without restrictions" (read 2026-12-01). Each file is at
  https://theremin.music.uiowa.edu/sound%20files/MIS/Piano_Other/piano/<file>

The guitar is a Fender through a clean amplifier, from FreePats' "FSBS Electric Guitar Clean #1", small bank
(https://freepats.zenvoid.org/ElectricGuitar/clean-electric-guitar.html), "published under the terms of the Creative
Commons CC0 1.0 public domain dedication". The files are samples/bridge/small/ of
  https://github.com/freepats/electric-guitar-FSBS-clean/releases/download/2026-08-07/EGuitarFSBS-clean-bridge-small-SFZ%2BFLAC-20260807.7z

The voices are two men who sing one soft note each, an "o" on middle C (262 Hz), from "VocalSet: A Singing Voice
Dataset" by Julia Wilkins, Prem Seetharaman, Alison Wahl and Bryan Pardo
(https://zenodo.org/records/1193957), published under the Creative Commons Attribution 4.0 International license
(https://creativecommons.org/licenses/by/4.0/). The files are FULL/male6/long_tones/pp/m6_long_pp_o.wav and
FULL/male4/long_tones/pp/m4_long_pp_o.wav of VocalSet.zip (2 GB); each holds three notes, and the second is kept.

No set is in this repository (27 MB), and this script refuses a file whose SHA-256 is not the one below.

Each note serves the notes around it. It is mixed to one channel at its set's rate (ffmpeg), cut from its first
sound to its seconds, brought to full level, faded to nothing over its last third (a sung note over its last
tenth: it has its own end), and stored as 8-bit mu-law (G.711's curve). The engine reads a note faster or slower
for the other notes of its range."""
import hashlib
import subprocess
import sys
from array import array
from math import cos, pi
from pathlib import Path

# a set's frames a second, and the share of a note that fades. A soft sung note has 0.2 % of its power over 3150 Hz
RATE = {"PIANO": 16000, "GUITAR": 16000, "VOICE": 11025}
FADE = {"PIANO": 1 / 3, "GUITAR": 1 / 3, "VOICE": 1 / 10}
# file, SHA-256, the note's pitch in Hz (the strongest partial near it, from an FFT of 0.74 s; a sung note's is the
# middle one that pYIN finds), seconds kept, and the seconds of the file before the note (other notes)
NOTES = {
    "PIANO": [  # the octaves from the C under middle C, each from its Gb
        ("Piano.ff.Gb3.aiff", "0b2a6dc86b4b2d0aa221525e209df44dbd98874c6fd57655bb655453b6d11ede", 185.59, 2.0),
        ("Piano.ff.Gb4.aiff", "c60ade09cf1127881b781eee692d64250a9f06ee2118b1a7c539b193644c3c48", 370.75, 1.6),
        ("Piano.ff.Gb5.aiff", "4d06aea98a735c03483ad4a4bc9271fffe96492217810d7e17acf0a3a675429d", 740.61, 1.4),
        ("Piano.ff.Gb6.aiff", "6021d64dca00fa27e315ce4566925b107211985ffc63bf2e61082ffe08d23528", 1489.33, 1.0),
    ],
    "GUITAR": [  # C3, B3, B4 and G#5: the notes to 53, to 64, to 76 and above (app/dsp/bm.c: render_guitars())
        ("C3_s2_02.flac", "4f6a0f6411e6ccf0cbde6bbe6148d916d8e513a16484237245be2095b00c3169", 130.55, 1.6),
        ("B3_s5_01.flac", "3a02f89dcd9a2431ddd2f91391f2b9f1b39a4fa335a4db09bb387f0a5a8b8b24", 246.96, 1.6),
        ("B4_s6_01.flac", "56823645bde6d2d4571d9827800c5e6002bb9729918f63eebbbaa10036a9f78d", 493.24, 1.4),
        ("G#5_s6_03.flac", "4027b0d7f6cab7df8398d161ed3f86a51cb621bf9a9e01f922455285bd91a4f6", 827.01, 1.2),
    ],
    "VOICE": [  # two singers, "o": each serves the notes from five semitones under its own to two over it
        ("m6_long_pp_o.wav", "e5b15756c4db766f3e3cf9e5a6d7cfd4fc31d3fba6e20c4aff46aeda4bc6def1", 265.73, 2.8, 3.6),
        ("m4_long_pp_o.wav", "23337d4bcfc4db0786117def64c0ddcbf56f01959af503a78ff55bf981675cab", 262.68, 2.8, 2.6),
    ],
}
OUT = Path(__file__).resolve().parents[1] / "app" / "dsp" / "notes_pcm.h"


def ulaw(s):
    """a 16-bit sample as a mu-law byte (G.711: bias 132, clip 32635)"""
    sign, s = (0x80, -s) if s < 0 else (0, s)
    s = min(s, 32635) + 132
    exp = s.bit_length() - 8
    return ~(sign | exp << 4 | (s >> (exp + 3) & 15)) & 0xFF


def linear(b):
    """the 16-bit sample a mu-law byte stands for"""
    b = ~b & 0xFF
    s = (((b & 15) << 3) + 132 << (b >> 4 & 7)) - 132
    return -s if b & 0x80 else s


def note(path, seconds, rate, fades, after=0.0):
    """the note's bytes: from 16 samples before its first sound (5 % of its peak) for `seconds`, at `rate` frames a
    second; `after` seconds of the file are passed over first, and the peak is the kept note's"""
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", str(path), "-ac", "1", "-ar", str(rate), "-f", "s16le", "-"],
                         capture_output=True, check=True).stdout
    pcm = array("h", raw)[int(after * rate):]
    n = int(seconds * rate)
    peak = max(map(abs, pcm[:n] if after else pcm))
    start = max(next(i for i, s in enumerate(pcm) if abs(s) > peak // 20) - 16, 0)
    pcm = pcm[start:start + n]
    if len(pcm) < n:
        sys.exit(f"{path.name}: {len(pcm) / rate:.2f} s after its first sound, and {seconds} are kept")
    gain, fade = 32000.0 / max(map(abs, pcm)), int(n * fades)
    out = bytearray()
    for i, s in enumerate(pcm):
        left = n - 1 - i
        w = 0.5 - 0.5 * cos(pi * left / fade) if left < fade else 1.0
        out.append(ulaw(int(s * gain * w)))
    return bytes(out)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    # G.711's own figures: silence, the two ends, and the sample each of them stands for
    assert (ulaw(0), ulaw(32635), ulaw(-32635)) == (0xFF, 0x80, 0x00), "mu-law: not G.711's bytes"
    assert (linear(0xFF), linear(0x80), linear(0x00)) == (0, 32124, -32124), "mu-law: not G.711's samples"
    data, tables = b"", []
    for (name, notes), src in zip(NOTES.items(), map(Path, sys.argv[1:])):
        rows = []
        for file, sha, hz, seconds, *after in notes:
            if hashlib.sha256((src / file).read_bytes()).hexdigest() != sha:
                sys.exit(f"{src / file}: not the file this script was written for (SHA-256)")
            pcm = note(src / file, seconds, RATE[name], FADE[name], *after)
            # step: frames of the note per frame of output (44100 Hz) and per Hz of the pitch that plays
            rows.append(f"    {{{len(data)}u, {len(pcm)}u, {RATE[name] / 44100.0 / hz:.9e}f}}, /* {file}, {hz} Hz, {seconds} s */")
            data += pcm
        tables += [f"static const pcm_note_t {name}_NOTE[{len(notes)}] = {{", *rows, "};", ""]
    lines = [
        "/* SPDX-License-Identifier: MPL-2.0 */",
        "/* Written by tools/gen_notes.py: do not edit. Recorded notes, 8-bit mu-law at 16 kHz (the sung ones at 11.025",
        " * kHz). The piano's are from the University of Iowa Musical Instrument Samples by Lawrence Fritts",
        " * (https://theremin.music.uiowa.edu/MIS.html), which may be used for any projects, without restrictions; the",
        " * guitar's are from FreePats' FSBS Electric Guitar Clean #1",
        " * (https://freepats.zenvoid.org/ElectricGuitar/clean-electric-guitar.html), CC0 1.0; the sung ones are from",
        ' * "VocalSet: A Singing Voice Dataset" by Julia Wilkins, Prem Seetharaman, Alison Wahl and Bryan Pardo',
        " * (https://zenodo.org/records/1193957), CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/): one note of",
        " * each of two singers, cut, resampled, brought to full level and stored as mu-law. */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "/* a note: where it starts in NOTES_PCM, its frames, and the frames to move on per output frame and per Hz played */",
        "typedef struct { uint32_t at, len; float step; } pcm_note_t;",
        *tables,
        "static const int16_t PCM_LINEAR[256] = { /* the sample a mu-law byte stands for */",
        *("    " + ", ".join(str(linear(b)) for b in range(i, i + 16)) + "," for i in range(0, 256, 16)),
        "};",
        "",
        "static const uint8_t NOTES_PCM[%d] = {" % len(data),
        *("    " + ",".join(map(str, data[i:i + 32])) + "," for i in range(0, len(data), 32)),
        "};",
        "",
    ]
    OUT.write_text("\n".join(lines), encoding="utf-8")
    print(f"{OUT}: {sum(map(len, NOTES.values()))} notes, {len(data)} bytes")


if __name__ == "__main__":
    main()
