# BM-1 for the M-VAVE FM-1

**BM-1** is a generative & hybrid Black Metal machine for the M-VAVE FM-1, forked from Charles Vestal's [AMB-1](https://github.com/charlesvestal/fm1-amb) and built on `fm1-base` / `felucca-bsp`.

Switch it on and it unleashes dual stereo tremolo guitars, dark cathedral synths, fuzz bass, blast beats, howling winter wind, a singer for each preset, dynamic song sections (`INTRO`, `VERSE`, `BRIDGE`, `CHORUS`, `DRIFT`, `BLAST`, `BREAK`, `OUTRO`), and a **KVLT** 4-track lo-fi degrader through tape echo and Dattorro cavern plate reverb.

## Six Subgenre Presets (`PRESETS`)

| # | Preset | Subgenre / Vibe | Tempo & Key | Highlights |
|---|---|---|---|---|
| 1 | **Raw** | 2nd Wave (Darkthrone, Burzum) | 174 BPM · E Aeolian | Double-tracked raw tremolo, blast beat, high KVLT, short wailing cries above the band |
| 2 | **Cosmic** | Cosmic / Astral (Darkspace, Mare Cognitum, Mesarthim) | 164 BPM · C# Phrygian | High-altitude icy tremolo, crystalline star-arp synth, nebula pad, solar wind, long screamed lines above the band |
| 3 | **Cradle** | Symphonic BM (Cradle of Filth, Dimmu Borgir) | 176 BPM · G Harm Min | Choir over twin guitars in thirds, double-bass gallop, a voice of growls and shrieks in turn |
| 4 | **Gaze** | Blackgaze (Deafheaven, Alcest) | 176 BPM · A Lydian | Ethereal maj7/add9 wall, shimmer pad, a clean voice in the light sections and shrieks in the blasts |
| 5 | **Hellenic** | Greek 90s BM (Rotting Christ, Varathron, Necromantia) | 136 BPM · E PhrygDom | Mid-tempo tribal martial march, 8-string fuzz bass, dark cathedral organ, low barked lines above the band |
| 6 | **Lover** | Depressive Suicidal BM (Lifelover, Thy Light, Nocturnal Depression, Austere) | 120 BPM · A Aeolian | One despairing riff repeated over a punk d-beat, half-time funeral drag, clean arpeggios, driving bass, high screams above the band |

## Controls

The full manual is [`app/docs/MANUAL.md`](app/docs/MANUAL.md).

- **Mini-keyboard**: Press a white key to move the **whole band** to its chord at once: from the left, the white keys are the scale's degrees I to VII (F is I, G II, A III, B IV, C V, D VI, E VII, in every octave), and each chord is the scale's own on that degree. The chord stays until you press another white key; `A#3`, the third black key from the left, gives the harmony back to the song. While the chord stays, hold one of the eight black keys from `C#4` to `F#5` to change its type (Turned, Dominant, Seventh, Ninth, Sus 4, Sus 2, Dim, Aug); let go and the scale's chord is back. The lit keys are the ones that do something now. A key does nothing while the song is stopped. Hold **`SEL` + key** to add/remove notes from the active scale.
- **`PLAY`**: Unleash / silence (reverb tails ring out).
- **`REC`**: **FREEZE** (locks harmony & sustains infinite cavern reverb drone).
- **`EDIT`**: Advance to the **next section** of the song on the next bar. Hold **`SEL` + `EDIT`** to compose a **new song** in the active style.
- **`SEL`**: Tap to send the song into a **buildup** on the next bar (4 bars), then a heavy **breakdown** (8 bars), then on to the song's next `VERSE`. Tap again during the buildup to start the breakdown on the next bar.
- **`HOME` · `ENV` · `ARP` · `LFO` · `SEQ` · `FX` · `GLO`**: Pages (`Ritual`, `Guitars`, `Synth`, `Atmos`, `Drums`, `Necro`, `Setup`). Hold **`HOME` + turn `SELECT`** for tempo from any page.
- **`ALGORITHM`**: 8 dark modes (`Aeolian`, `Phrygian`, `Harm min`, `Locrian`, `PhrygDom`, `Dorian`, `Lydian`, `Dim`).
- **`PRESETS`**: The 6 Black Metal subgenre recipes (transposes the active song section live while playing).
- **`OCT−` / `OCT+`**: Synth octave (`−2` .. `+2`).
- **`SAVE`**: Save all 6 slots; hold `1.5 s` to reset the active style to its recipe.
- **Help**: Hold any button except `PLAY` for about a second to see what it does.
- **MIDI in**: Channel 1 notes do what the keys do (a white note by its letter, in any octave), channel 2 notes add/remove scale notes, and MIDI clock drives the tempo.
- **MIDI out** (`Setup` page): Synth on channel 2, bass on channel 3, drums on channel 10.

## Building & Testing

```sh
sh tests/run_tests.sh        # DSP unit tests, also with each arrangement chosen + render cost per preset + manual check + cost tool check + host simulator + WAV/PNG scenarios
python3 tools/bm_cost.py growth  # the render cost's growth (about eight minutes, not in the line above): run it when a change to app/dsp changes the cost of rendering
./build.sh --host            # host simulator: app/build/host/bm_host
./build.sh                   # FM-1 firmware package: app/build/bm.fwsc (requires JieLi toolchain + AC79 SDK)
./build.sh --web             # browser emulator (requires emcc; without it: sh tools/emsdk_build.sh --web)
# the site, in the emulator page's colours (after ./build.sh --release 0.1 and ./build.sh --web):
python3 tools/make_pages.py app/build/bm-0.1.fwsc 0.1 OUT_DIR
```

### The emulator in docker

Without Emscripten on the machine, `tools/emsdk_build.sh` runs `./build.sh` in Emscripten's image, at the
version the releases are built with (docker; about two minutes; the files it makes are yours, not root's):

```sh
sh tools/emsdk_build.sh --web --release 0.1
```

### The FM-1 firmware package

`./build.sh` needs these, once:

- Python 3 with Pillow (`pip3 install Pillow`), for the fonts.
- The JieLi toolchain, 138 MB: `sh base/tools/get_toolchain.sh` puts it in `~/.jieli/toolchain`.
- The JieLi AC79 SDK at its tag `AC79NN_SDK_V1.2.1_2023-12-13`, in `~/fw-AC79_AIoT_SDK` (a 275 MB
  download, 1 GB on disk):

  ```sh
  git clone --depth 1 --branch AC79NN_SDK_V1.2.1_2023-12-13 \
      https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git ~/fw-AC79_AIoT_SDK
  ```

  The package takes three files from it (`uboot.boot`, `cfg_tool.bin` and `cfg/eq_cfg_hw.bin`, in
  `cpu/wl82/tools/`), and a directory that holds only those three, at that path, is enough. BM-1 links
  none of the SDK's code, because `app/fm1.toml` has `ble = false`. The build stops when one of the
  three is missing and warns when one differs from that tag.
- On macOS, a `docker` that runs `linux/amd64` containers (OrbStack or Docker Desktop), started before
  the build. The toolchain is for Linux x86-64 only, so the build runs it in a container, whose image
  `base/tools/toolchain.lock` pins by digest (distroless's `cc-debian13`). On Linux x86-64 it runs
  without one.

`JIELI_TOOLCHAIN` and `AC79_SDK` name other locations. The build prints the image, RAM and pool sizes.
It fails when the image or the RAM is over its limit, when the pool has less than 8192 bytes left, when
code outside felucca-bsp accesses a register, or when double-precision code is linked. Building does not
need an FM-1 and does not write to one: installing is a separate step (`base/tools/fm1_install.py`).

### The screen's typeface

A release draws the screen in [Dosage](https://dosage-font.mektxt.com), a paid typeface by Michael
Alexander. Its licence allows it inside a compiled firmware and keeps the font file, and a bitmap font
made from it, out of a public repository, so neither is here. A build on a machine that has
`Dosage-Humanist.ttf` in `~/Fonts/Dosage-1.201/TTF` (or in the directory `BM_DOSAGE_DIR` names) draws
the screen in Dosage (`app/gen_dosage.py`). A build without the file draws it in Barlow Semi Condensed,
which comes with fm1-base: it is the same firmware with other letters. `BM_FONT=barlow ./build.sh` keeps
Barlow on a machine that has the file. The pictures of the screen in the manual and on the site are
shots in Dosage, and the site's own text is in Dosage too (Dosage Mono for what is typed or pressed), from
web fonts that are served with the site and are not in this repository either.

### The recorded notes

Three sounds are recordings, in `app/dsp/notes_pcm.h` (250 KB of the image):

- The synth's Piano colour plays four notes of a Steinway grand, from the
  [University of Iowa Musical Instrument Samples](https://theremin.music.uiowa.edu/MIS.html) by Lawrence
  Fritts, which "may be downloaded and used for any projects, without restrictions".
- The guitars' clean arpeggio plays four notes of a Fender electric guitar through a clean amplifier, from
  FreePats' [FSBS Electric Guitar Clean #1](https://freepats.zenvoid.org/ElectricGuitar/clean-electric-guitar.html),
  published under CC0 1.0. Every distorted guitar of Raw's and of Cosmic's plays the same four notes into the
  engine's amplifier, in the place of its oscillators, and so does a guitar that plays one line in the other
  four presets (a lead over low fifths, a row in thirds, the right guitar of the Gaze voice).
- The clean voice of Gaze's Shriek plays one sung note of each of two singers, from
  [VocalSet: A Singing Voice Dataset](https://zenodo.org/records/1193957) by Julia Wilkins, Prem
  Seetharaman, Alison Wahl and Bryan Pardo, published under
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Each note was cut from its file, resampled to
  11.025 kHz, brought to full level and stored as 8-bit mu-law.

`tools/gen_notes.py` wrote the file from the recordings, which are not in this repository (27 MB): its
first lines say where they are and what it does to them.

### Publishing a release

A release is built on the maintainer's machine, because it is drawn in Dosage and the font file is not
in this repository; GitHub does not build it, so its packages carry no build attestation.
`tools/release.sh X.Y` runs `./build.sh --release X.Y`, `sh tests/run_tests.sh` and the `.rfm1` build,
refuses a package that is not in Dosage, and leaves `bm-X.Y.fwsc`, `bm-X.Y-app.bin`, `bm-X.Y.rfm1`,
`firmware.json` and their `SHA256SUMS` in `app/build/release-X.Y/`. It then builds the site with the
same package into `site/` (`tools/build_site.sh`: the front page, the manual, the web installer, the
emulator) and commits it. A failing test stops it. `tools/release.sh X.Y --publish` builds nothing: it
pushes the branch, tags the commit the files were built at as `vX.Y` and makes the GitHub release from
them. A version with a suffix (`0.1-beta`) is a prerelease. The site is a Cloudflare Worker of static
files at [bm-1.caffo.cc](https://bm-1.caffo.cc/) (`wrangler.jsonc`): `tools/deploy_site.sh` publishes
`site/`, with Dosage's web fonts copied in beside it from the maintainer's machine. The pages name
Dosage first and Barlow after it, so a copy of the site without the fonts' files is in Barlow. The
Worker's script (`tools/site_worker.js`) runs only for those files: it gives a font to the site's own
pages and answers 403 to a request for the file by its address.

### The render load, without an FM-1

`tools/fm1_emu_load.py` runs the package on [fm1-emu](https://github.com/joakimeriksson/fm1-emu) as an
FM-1 would (`FM1_STRICT=1`, 360 MHz) and prints how much of each audio block's 5.8 ms the render took: the
Setup page's CPU figure. Build fm1-emu with `tools/fm1-emu-peek.patch` applied (`git apply`, then
`cargo build --release`); `FM1_LIVE` names its `fm1-live` when it is not in `~/GitHub/fm1-emu`. It runs at
about a third of real time. For the second preset, three minutes of a new song:

```sh
python3 tools/fm1_emu_load.py app/build/bm.elf app/build/bm.fwsc 180000 --sections --show cur_sub \
    --keys '1500:PLAY,1600:PLAY^,2000:e6:+1,3000:PLAY,3100:PLAY^'
```

It also prints a line for each misaligned RAM access (which faults on an FM-1), one when the firmware
started more than once, and one when it rendered no audio in the run's last second (a firmware in safe
mode renders none).

### The render cost and the sound of a change

`tools/bm_cost.py` has the four measures a change to the engine needs, one command each. `load` and
`stages` need fm1-emu as above and the FM-1 firmware package's toolchain, and run six emulators at once:
run them in the background.

```sh
python3 tools/bm_cost.py load          # the load table of all six presets, 180 s each (about 22 minutes)
python3 tools/bm_cost.py stages        # the stage table, after load (about 35 minutes)
python3 tools/bm_cost.py guard [REF]   # the sound guard: the working tree against the git ref REF (HEAD)
python3 tools/bm_cost.py growth [REF]  # the cost's growth since the pass mark was met (about eight minutes)
```

- **The load table** builds the package and prints each preset's mean, 99th percentile and peak load, its
  blocks over 100 % and its heaviest section, then the presets that miss the pass mark: a mean of 70 % or
  less, a peak of 90 % or less and no block over 100 %. It fails when a run crashed, restarted or made a
  misaligned access.
- **The cost's growth** is the check to run when a change to `app/dsp` changes the cost of rendering, so that
  the render cost does not grow back; `sh tests/run_tests.sh` leaves it out for its time. It counts the
  instructions the host runs for 60 s of every preset, with the working tree's
  engine and with the engine that met the pass mark on fm1-emu (`PASS_REF` in the tool), and exits 1 when
  a preset takes over 1.5 % more. A preset with more than one arrangement of a section is counted again
  with each of them chosen, and there the limit is 2.7 %; with `SEL` tapped in the song's first `VERSE` too, so
  that the buildup and the breakdown of that number are in the 60 s, against the same tap at the pass mark by the
  costliest of the four pairs a preset had there; and once more with the costliest arrangement of
  each kind of section together, which a song can draw, and there it is 4.2 % (6.9 % for Raw, whose DRIFT and
  OUTRO are its cheapest sections by their first arrangement; 4.9 % for Cosmic, whose DRIFT is a sixth of its
  song and has the guitars on the amp in five arrangements). Each of those counts is of a song that opens with
  the INTRO it draws among the six every preset had at the pass mark; the INTROs past a preset's sixth are
  counted apart, over a song's first 8 s, and none may take over 1 % more than the costliest of its first six
  or than 8 s of the preset's VERSE, whichever takes more.
  When it fails, run `load`: if
  every preset still meets the pass mark, set `PASS_REF` to the new commit. It counts on macOS on Apple
  silicon; on another machine it checks nothing and says so. The host's render time is no check: it
  doubles on a busy machine.
- **The stage table** prints what each render stage costs in points of a block (guitars, synth, drums,
  waveshaper, master stage, reverb, and the small stages together). It profiles a second build, in
  `app/build/profile/`, whose stages stay separate functions (`BM_PROFILE` in `app/dsp/bm.c`); the package
  in `app/build/` is not touched. It takes each preset's mean load from the last `load`, and stops when
  the engine changed since or that `load` failed.
- **The sound guard** renders 60 s of every preset on the host from both engines and prints, per preset,
  the largest change of loudness in any one second and the residual: how far the difference of the two
  renders is below the render, in dB. It exits 1 when a second's loudness moved by more than 0.5 dB, and
  names the presets whose residual is less than 40 dB down, which are to be heard as an A/B pair. The
  renders stay in `app/build/guard/` (`PRESET-ref.raw` and `PRESET-tree.raw`). To hear one:

  ```sh
  ffmpeg -f s32le -ar 44100 -ac 2 -i app/build/guard/Raw-tree.raw -af volume=48dB Raw-tree.mp3
  ```

## License

MPL-2.0 — forked from AMB-1 by Charles Vestal, built on `fm1-base` and `felucca-bsp` (from Felucca by Leo Kuroshita, Hügelton Instruments). The typeface, on the screen and on the site, is [Dosage](https://dosage-font.mektxt.com) by Michael Alexander (MEK.txt).
