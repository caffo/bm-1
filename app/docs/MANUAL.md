# BM-1

BM-1 is a generative and hybrid Black Metal machine for the M-VAVE FM-1. Switch it on and it
starts playing a song of its own: two tremolo guitars, a dark synth, a fuzz bass, drums, wind and a
singer for each preset, through a lo-fi tape stage, a tape echo and a plate reverb. It writes each
song as it goes, in twelve sections from INTRO to OUTRO. You steer it: switch between six Black
Metal subgenres, pick a dark mode, set the band's chord from the keys, jump to the next song
section, or freeze it.

![The screen on the Ritual page, playing the preset Raw in E Aeolian at 174 BPM: the section INTRO, the chord EM7 (E minor seventh) in the middle of the ring of notes; TEMPO 174, CHAOS 34, FORM 8B, INTENS 74](img/page-ritual.png "BM-1 playing Raw, on the Ritual page")

---

## Contents

1. Install
2. Getting started
3. Controls
4. The screen
5. The band
6. The song
7. Subgenre presets
8. The pages
9. MIDI
10. Saving
11. Troubleshooting
12. Parameters
13. Credits

---

## 1. Install

To try BM-1 first, open the [BM-1 emulator](https://caffo.github.io/bm-1/emu/). It runs the same
code in your browser, with sound, and you can play it with a mouse, a touch screen or the keyboard.

To install it, open the [web installer](https://caffo.github.io/bm-1/install/) in Chrome or Edge.
Connect the FM-1 with a USB data cable and press Install. Don't unplug it while the installer
writes the firmware. When it's done, the FM-1 restarts into BM-1.

To go back to M-VAVE's firmware, use "Back to the stock firmware" at the bottom of the same page.

> Installing other firmware is at your own risk. If the FM-1 ever won't start, see
> [Troubleshooting](#s11).

<details><summary>Install from the command line</summary>

1. Download the firmware file (for example `bm-0.1.fwsc`) from the
   [releases page](https://github.com/caffo/bm-1/releases).
2. Get the BM-1 source: `git clone --recursive https://github.com/caffo/bm-1`.
3. Install Python 3, then its MIDI libraries: `pip3 install mido python-rtmidi`.
4. Run:

```
python3 base/tools/fm1_install.py bm-0.1.fwsc
```

</details>

---

## 2. Getting started

BM-1 starts playing as soon as you switch it on, always in Raw. Try this:

1. **Listen.** The first preset, Raw, plays in E Aeolian at 174 BPM, with the two guitars, the
   bass and the drums. Turn MASTER to set the volume.
2. **Try another subgenre.** Turn PRESETS. Each of the six subgenre presets has its own key, tempo,
   sounds and drum beat. The song carries on in the section it was in, transposed live into the new
   style over a passage of sixteen bars.
3. **Set the chord.** Press a white key, and the whole band moves to its chord at once. The chord
   stays until you press another white key. A#3, the third black key from the left, gives the
   harmony back to the song. For the black keys and the rest, see Keys in [Controls](#s3).
4. **Jump on.** Press EDIT, and the song jumps to its next section on the next bar.
5. **Take a detour.** Tap SEL, and on the next bar the song goes into a buildup of 4 bars, then a
   heavy breakdown of 8 bars, then on to the song's next VERSE.
6. **Freeze.** Press REC to lock the current harmony and the section, while the reverb sustains an
   endless cavern drone. Press REC again to let the song go on.
7. **Shape a layer.** ENV opens Guitars, ARP Synth, LFO Atmos (bass, wind and shriek) and SEQ
   Drums. FX opens Necro (the lo-fi stage, reverb and echo), HOME Ritual (the song as a whole) and
   GLO Setup. Turn KNOB 1–4 to set the four values at the bottom of the screen. Turn SELECT to
   step through the pages.
8. **Change the scale.** Hold SEL and press a key to take its note out of the scale, or to put it
   back. While you hold SEL, the keys light up for the notes in the scale.
9. **Silence it.** Press PLAY, and the band falls silent while the reverb tails ring out. Press
   PLAY again and BM-1 unleashes a new song.

Each preset keeps what you change. BM-1 saves by itself while it's stopped, or you can press SAVE.

To find out what a button does, hold it for about a second for a help card. The button does nothing
else when you let go.

---

## 3. Controls

| Control | What it does |
|---|---|
| Keys | A white key moves the whole band to a chord at once, and the guitars strike it. The chord is the scale's own on the key's degree: from the left, F is I, G II, A III, B IV, C V, D VI and E VII, in every octave. Your chord stays after you let go, through bar lines and sections, until you press another white key. The rest of the song goes on: its sections, its drums, and its riffs on your chord. A#3, the third black key from the left, gives the harmony back to the song at once. While your chord stays, hold one of the eight black keys from C#4 to F#5 to change its type: see [The black keys](#the-black-keys) below. F#3 and G#3 do nothing. PRESETS, ALGORITHM, Root, a scale edit, REC and a tap of SEL keep your chord on its degree. A stop ends it, and so does a new song, unless you hold a white key down through it. A key alone does nothing while BM-1 is stopped. The keys that do something now are lit: see Lights in [The pages](#s8). |
| SEL | On the next bar, a tap sends the song into a BUILDUP of 4 bars, then a heavy BREAKDOWN of 8 bars, then on to the song's next VERSE. The screen says BUILDUP ON THE BAR. Tap again during the buildup to start the breakdown on the next bar: the screen says BREAKDOWN ON THE BAR. A tap does nothing during the breakdown, while stopped, or during the passage after you turn PRESETS. See [The song](#s6). |
| SEL + a key | Adds the key's note to the scale, or removes it. The root always stays, and the scale keeps at least three notes. |
| PLAY | Unleashes a new song from its INTRO, or silences it. When it stops, the reverb tails ring out. BM-1 starts playing by itself when you switch it on. PLAY is lit while it plays. |
| REC | FREEZE: locks the current harmony and sustains an endless cavern reverb drone. The song stays in its section, and the drum fills and the shriek stop. While frozen, a white key still moves the band's chord, and your chord stays when the song goes on. Press REC again to let the song go on. REC is lit while frozen. |
| EDIT | Jumps to the next song section on the next bar, or right away while stopped. |
| SEL + EDIT | Composes a brand-new song in the same preset, from its INTRO. |
| HOME | Opens the Ritual page, for the song as a whole. |
| ENV · ARP · LFO · SEQ | Open the Guitars, Synth, Atmos and Drums pages. |
| FX · GLO | Open the Necro and Setup pages. The lit button shows which page you're on. |
| SELECT | Turns to the previous or next page. To adjust the tempo from any page, hold HOME and turn SELECT. |
| ALGORITHM | Picks one of eight dark modes: Aeolian, Phrygian, Harm min (harmonic minor), Locrian, PhrygDom (Phrygian dominant), Dorian, Lydian or Dim (diminished). While BM-1 plays, the song goes on and its notes move into the mode over eight bars: see [The song](#s6). While it's stopped, turning ALGORITHM starts a new song in the mode. Once you change the scale with SEL and a key, the screen says CUSTOM. |
| PRESETS | Switches between the six Black Metal subgenres. When you turn PRESETS, the preset's name takes the chord's place in the middle of the screen for a moment. While BM-1 plays, the active song section is transposed live into the new style, over a passage of sixteen bars: see [The song](#s6). For the list, see [Subgenre presets](#s7). |
| KNOB 1–4 | Set the four values on the screen. Turned slowly, a knob moves one step per click. Turned quickly, a 0–100 value, the tempo or the tuning moves in bigger steps. A value with only a few positions always moves one step. |
| OCT− / OCT+ | Shift the synth's octave down or up, up to two either way, from any page. |
| MASTER | Sets the volume. |
| SAVE | Saves all six slots, one for each preset. Hold it for 1.5 s to reset the active preset to its factory recipe. |

### The black keys

While your chord stays, hold one of the eight black keys from C#4 to F#5 to change its type. The
whole band plays it, and the bass keeps the root. Let go, and your chord is the scale's own again.
The last black key you press wins. With no chord of yours, a black key does nothing. The screen
names the chord with its type: in Raw, F's EM7 becomes ESUS4 under A#4.

| Black key | Type | What it does to your chord |
|---|---|---|
| C#4 | Turned | A minor chord turns major, and a major or diminished one turns minor. |
| D#4 | Dominant | Major, with a minor seventh. |
| F#4 | Seventh | Adds a seventh: major on a major chord, minor on the others. |
| G#4 | Ninth | Adds the seventh and the ninth. A diminished chord takes the seventh only. |
| A#4 | Sus 4 | The fourth takes the third's place. |
| C#5 | Sus 2 | The second takes the third's place. A major chord keeps its third and adds the sixth. |
| D#5 | Dim | Diminished: a minor third, and the fifth a semitone lower. A diminished chord turns minor. |
| F#5 | Aug | Augmented: a major third, and the fifth a semitone higher. |

To find out what a button does, hold it alone for about a second (any button but PLAY), and a help
card explains it. A key, a knob or another button puts the card away. The button does nothing else
when you let go.

---

## 4. The screen

![The Ritual page while Raw plays its INTRO: RAW, E AEOLIAN, 174 BPM; the chord EM7 (E minor seventh) inside the ring of notes, a cross on each side; TEMPO 174, CHAOS 34, FORM 8B, INTENS 74](img/page-ritual.png "The Ritual page (HOME)")
![The screen after the G key in Raw: KEY F# at the top right, the chord F#M7B5 (F# minor seventh flat five), degree II of E Aeolian](img/live-pull.png "The band's chord on F#, after the G key")

- The top line shows the preset, its root and its mode. On the right are a beat light (a play
  triangle while stopped), the tempo (EXT when it follows MIDI clock), a red dot when there are
  unsaved changes, and the battery. Messages such as "FREEZE ON" and "NEXT SECTION ON THE BAR" show
  here for a moment.
- The battery shows three bars when it's full, and fewer as it runs down. At one bar or none it
  turns red, and it's time to charge. When a computer powers the FM-1, it shows a lightning bolt
  instead.
- Under the top line, the section's name sits in the middle: INTRO, VERSE, BRIDGE, CHORUS, DRIFT,
  BLAST, BREAK or OUTRO, or BUILDUP or BREAKDOWN after a tap of SEL. At the top right, a thin bar
  fills up on the way to the next section. While your chord stays, it says KEY and the chord's
  root instead. While frozen, it says FROZEN.
- The ring shows the twelve notes, with C at the top. The chord's notes are red, the other notes of
  the scale are small grey dots, and the root has a large pale dot. The chord's name is in the
  middle.
- The cross on each side lights on the first beat of every bar, and stays lit through a BLAST
  section. The four dots under the ring count the beats of the bar.
- At the bottom are the page's name and seven dots, one for each page, then its four values, one
  for each knob. Each value has a dial (or, for a switch, its positions). The one you're turning
  lights up.
- While frozen, the middle of the screen turns pale: the drips along its top edge, the crosses and
  the chord's notes.
- The screen writes everything in capitals: RAW, AEOLIAN, ORGAN, and the names of notes and chords
  too. E flat is EB. In a chord's name M is minor and MAJ is major: EM7 is E minor seventh, and
  EMAJ7 is E major seventh. This manual writes a preset, a mode or a value as a word (Raw, Aeolian,
  Organ) and a note as Eb.

![The frozen screen: FREEZE ON in the top line, FROZEN at the top right, the chord GADD9, the crosses and the drips along the top edge pale](img/frozen.png "Frozen with REC")

---

## 5. The band

BM-1 plays one riff and one chord at a time, from one scale, on four layers.

- The **guitars** are two, one on the left and one on the right, with three strings each. They
  pick the riff in tremolo through a fuzz and a speaker cabinet. **Voice** sets what the two play
  against each other.
- The **synth** has four voices. It holds the chord and, in some sections, plays a melody over it.
  **Colour** picks its sound: Organ, Choir, Piano or Shimmer.
- The **bass** follows the riff's root note through a fuzz.
- The **drums** are a kick, a snare, toms, a ride or hi-hat and a crash. With the Ritual beat, the
  kick is a deep frame drum and the crash a gong. They play the beat the song gives each section,
  and fills on the way into the next one.

Two more sounds: the **wind**, a howling blizzard under the band, and the **shriek**, the band's
voice: each preset has its own singer, above the band.

Everything then passes through the Necro stage: **Kvlt**, a tape echo and a plate reverb. Kvlt is
a forest cassette tape: wow and flutter, dropouts, crackle and four-track dirt.

Each preset has twelve arrangements of each kind of section: which layers play, how loud, and what
the guitars, the bass and the drums do. A new song draws one for each kind and keeps it.

---

## 6. The song

A song is twelve sections long. It always opens with an INTRO of 4 bars and closes with an OUTRO.
Each preset has twelve INTROs.
When a new song starts, its preset picks one of its two section orders at random.

| Order | Sections | Presets |
|---|---|---|
| 1 | INTRO, VERSE, BRIDGE, CHORUS, VERSE, CHORUS, DRIFT, BREAK, BLAST, CHORUS, BLAST, OUTRO | Raw, Cradle, Gaze, Hellenic |
| 2 | INTRO, VERSE, BRIDGE, CHORUS, DRIFT, VERSE, CHORUS, BREAK, BLAST, CHORUS, DRIFT, OUTRO | Cosmic, Cradle, Gaze, Lover |
| 3 | INTRO, VERSE, BRIDGE, CHORUS, VERSE, BLAST, BREAK, CHORUS, BRIDGE, BLAST, DRIFT, OUTRO | Raw |
| 4 | INTRO, VERSE, BRIDGE, CHORUS, VERSE, BREAK, CHORUS, DRIFT, BRIDGE, BLAST, CHORUS, OUTRO | Hellenic |
| 5 | INTRO, VERSE, BRIDGE, CHORUS, DRIFT, BLAST, VERSE, BREAK, CHORUS, BLAST, DRIFT, OUTRO | Cosmic |
| 6 | INTRO, VERSE, BRIDGE, CHORUS, DRIFT, VERSE, CHORUS, BREAK, CHORUS, BRIDGE, DRIFT, OUTRO | Lover |

- **Form** sets how many bars a VERSE, a CHORUS and a BLAST last. BRIDGE, DRIFT, BREAK and OUTRO
  are 4 bars long, or 8 for some of them in Gaze and Cosmic.
- With **Chaos** above 40, half the songs swap their seventh and eighth sections.
- After the OUTRO the song goes round again from its second section, without the INTRO. **Chaos**
  sets how much it changes each time round: a few riffs, most of them, or a whole new song.
- EDIT jumps to the next section before its time. REC holds the song in the section it's in.
- A tap of SEL takes the song out of its section on the next bar, into a BUILDUP of 4 bars, then a
  BREAKDOWN of 8 bars, then on to the song's next VERSE: the sections between are skipped. When no
  VERSE is left this time round, the song goes round again to its first VERSE, as it does after
  the OUTRO. A second tap during the buildup starts the breakdown on the next bar. Every preset
  has twelve buildups and twelve breakdowns of its own, and a tap draws one of each.
- During a buildup or a breakdown, EDIT ends it on the next bar, and the song goes on to its next
  section. Turning PRESETS ends it on the next bar too: the song is back in its section, and the
  passage into the new style begins. A stop or a new song drops it. While REC holds the song, a
  tap waits, and the buildup starts on the first bar after you press REC again. Your chord stays
  through both, and a white key moves it as always.
- A new song starts from its INTRO when you press PLAY or SEL + EDIT, or hold SAVE to reset a
  preset to its factory recipe. Turning PRESETS or ALGORITHM starts one too, but only while BM-1
  is stopped.
- Turning PRESETS while BM-1 plays keeps the song: its section order and the section it's in. The
  new preset can then play an order that isn't one of its own two. The order stays each time
  round, at any **Chaos**, until a new song starts from its INTRO. The riffs stay for the sixteen
  bars of the passage below, and are then written again in the new preset's style.

### The passage into a new preset

Turning PRESETS while BM-1 plays doesn't cut to the new preset. The song passes into it over
sixteen bars, counted from the next bar line: 20 to 30 seconds with the factory recipes. The screen
shows the new preset, its root, its scale and its values at once. Only the sound takes its time.

- **All the way through**, the tempo, every layer's volume, Gain, Trem, Dens, Fuzz, Fills, Cym,
  Kvlt, Reverb, Size and Echo glide from where they are to the new preset's values.
- **Step by step**, the song's notes are transposed into the new preset's key. The root moves a
  semitone at a time, up or down, whichever way is shorter: from Raw's E to Cosmic's C# it goes E,
  Eb, D, C#. The scale changes one note at a time: the lowest note the new scale drops is swapped
  for the lowest note it adds. Each step falls on a bar line, and the steps are spread evenly over
  the sixteen bars. The chord, the bass and every note of the riff move together. A note held
  over a bar line where the key steps is struck again.
- **For the first eight bars**, the old preset's band plays the song.
- **At the bar line in the middle**, the new preset's band takes over. It plays the same riffs,
  from the same section and bar, with its own sounds, its own arrangement and its own drum beats.
  Voice, Colour, Style, Octave, Chaos, Form and Intens change here too.
- A layer that only one of the two presets plays in the current section is heard through the whole
  passage and fades across the sixteen bars.
  - If the new preset doesn't play it, it carries on after the middle and fades out: the synth
    going into Raw, or the guitars going into Cradle during a DRIFT.
  - If the old preset doesn't play it, it starts with the passage and fades in: the synth coming
    out of Raw.
  - On both sides of the middle it keeps the Voice, Colour, Octave or Style of the preset that
    plays it. When the other preset has that layer at 0, the layer's other knobs don't glide
    either: going into Raw, the synth keeps the old preset's Level and Dens until the passage ends.
  - The same goes for the bass, the drums, the wind and the shriek. When the song moves to another
    section, what a layer does depends on which of the two presets play it there, so its volume
    can step at that bar line.
- **When the passage ends**, the song's riffs and chord progressions are written again in the new
  preset's style, as they are for a new song. The section that's playing keeps its riff until the
  song leaves it. You hear the first new riff when the next section starts. From then on, only the
  section order is still the old song's.
- A knob you turn during the passage goes to its new value at once and no longer glides, and the
  middle leaves it as you set it. If you turn Root, the root jumps to the note you set and stops
  stepping. A note you add to the scale or remove from it changes the scale the passage ends on,
  and the steps head there.
- EDIT and the keys work as always. While REC holds the song, the passage waits.
- Turning PRESETS again starts a new passage from where the sound is, its key included. The band
  that plays at that moment carries on until the middle of the new passage. If you turn back to
  the preset whose band still plays, the key steps back. The passage you cut short brings no new
  riffs. They come when the new one ends, in the style of the preset it ends on. If the riffs are
  already in that preset's style, they stay.
- A new song ends the passage, and so does stopping: the new preset is there at once, in its own
  key. After a stop the riffs change as they do when a passage runs to its end. If MIDI Continue
  carries the song on, the section it stopped in keeps its riff until the song leaves it.

### The passage into a new mode

Turning ALGORITHM while BM-1 plays keeps the song too: its riffs, its section and its place in
it. The scale passes into the new mode over eight bars, counted from the next bar line. The screen
shows the new mode at once.

- The scale changes one note at a time, as it does in the passage into a new preset: the lowest
  note the new mode drops is swapped for the lowest note it adds. Each step falls on a bar line,
  and the steps are spread evenly over the eight bars: a mode one note away changes once, halfway
  through. The chord, the bass and every note of the riff move together. A note held over a bar
  line where the scale steps is struck again. The root doesn't move.
- Turning ALGORITHM again starts eight new bars from the scale that sounds at that moment.
- EDIT and the keys work as always. While REC holds the song, the passage waits.
- A new song ends the passage, and so does stopping: the new mode is there at once.
- Adding or removing a scale note with SEL and a key ends the passage at once, on your scale.
- Turning PRESETS during it starts the passage into the new preset from the scale that sounds.
  Turning ALGORITHM during the passage into a new preset changes the scale that passage ends on.

---

## 7. Subgenre presets

Turn PRESETS to switch between the six Black Metal subgenres. Each preset is a recipe for the whole
band: the layers, the sounds, the tempo, key and mode, the drum beat and the Necro stage. Each one
has its own slot and remembers how you left it. To reset the active preset to its factory recipe,
hold SAVE for 1.5 s. Tune, MIDI out and Lights are shared by all the presets.

| Preset | Subgenre | Sound | Factory recipe |
|---|---|---|---|
| **1 · Raw** | 2nd Wave (Darkthrone / Burzum) | Frostbitten chainsaw tremolo, skank & blast, deep drums, freezing forest cassette & short wailing cries above the band. | E Aeolian, 174 BPM: double-tracked guitars, a Skank beat, no synth, and the most Kvlt. |
| **2 · Cosmic** | Cosmic / Astral (Darkspace / Mare Cognitum / Mesarthim / Spectral Lore) | Icy Phrygian interstellar tremolo walls, crystalline star-arpeggio synth & nebula pad, mechanical blasts, solar-wind sub-rumble & long screamed lines above the band. | C# Phrygian, 164 BPM: the most tremolo, a Shimmer synth, a Blast beat, wind, and the longest reverb and echo. |
| **3 · Cradle** | Symphonic (Cradle of Filth / Dimmu Borgir) | Gothic choir overture & leads over twin guitars in harmonized thirds, a thrashing gallop and a voice that goes from low growls to high shrieks and back. | G Harm min, 176 BPM: guitars in thirds under a loud Choir, a Gallop beat, a loud shriek, no wind. |
| **4 · Gaze** | Blackgaze (Deafheaven / Alcest) | Long Big Muff shoegaze walls of sound under a clean voice, erupting into 176 BPM Lydian blasts under high shrieks. | A Lydian, 176 BPM: wide Gaze chords, a quiet Shimmer synth, a Blast beat, little Kvlt. |
| **5 · Hellenic** | Greek 90s BM (Rotting Christ / Varathron / Necromantia) | 136 BPM Phrygian Dominant martial march & tribal war-toms, warm Athens heavy-metal crunch, upfront 8-string fuzz bass, dark occult cathedral organ & a low rasp that barks short lines above the band. | E PhrygDom, 136 BPM: guitars in fifths, an Organ, a Gallop beat, the loudest bass with the most fuzz. |
| **6 · Lover** | Depressive Suicidal BM (Lifelover / Thy Light / Nocturnal Depression / Austere) | One despairing riff repeated over a punk d-beat at 120 BPM, a half-time funeral drag, clean arpeggios, a driving bass & high screams above the band. | A Aeolian, 120 BPM: guitars in fifths with the least gain, a sparse Piano, a Doom beat with few fills, a loud Shriek, almost no wind, and the least Kvlt. |

For every value of every preset, see [Parameters](#s12).

---

## 8. The pages

Each page has its own button and four values on KNOB 1–4. Turn SELECT to step through the pages in
this order.

### HOME: Ritual

![The Ritual page: TEMPO 174, CHAOS 34, FORM 8B, INTENS 74](img/page-ritual.png "The Ritual page")

- **Tempo** goes from 55 to 220 BPM. You can also hold HOME and turn SELECT from any page.
- **Chaos** sets the musical variations: how much the song changes. At 25 or lower, only the BREAK
  and the BRIDGE get new riffs each time the song goes round. Above 25, most sections do. Above
  65, BM-1 writes a whole new song each time round. Turned up, it also varies the riffs more when
  a section repeats.
- **Form** sets the section bars: how many bars a VERSE, a CHORUS and a BLAST last, from 4 to 16.
  The screen shows the number, as in 8B. Even with Form below 8, most of them still last at least
  8 bars.
- **Intens** only matters in Raw and Gaze. Above 86, the kick in a BLAST section plays every
  sixteenth note instead of every eighth.

### ENV: Guitars

![The Guitars page: LEVEL 88, GAIN 90, TREM 80, VOICE DOUBLE](img/page-guitars.png "The Guitars page")

- **Level** sets the guitars' volume. At 0 there are no guitars.
- **Gain** sets how hard the fuzz is driven.
- **Trem** sets how hard the tremolo is picked, and brightens the tone. Above 60, at tempos under
  158, the picking doubles in speed, except in DRIFT and OUTRO. In Cosmic it also doubles at tempos
  up to 168, with Trem above 72.
- **Voice** picks what the two guitars play: Double (the same line on both sides), 5th (power
  chords), 3rd (the right guitar harmonizes the left on melodies), Gaze (wide chords with a ninth)
  or Chug (low power chords, palm-muted). The song takes over the voice in some sections.

### ARP: Synth

![The Synth page: LEVEL 0, DENS 20, COLOUR ORGAN, OCTAVE 0](img/page-synth.png "The Synth page")

- **Level** sets the synth's volume. At 0 there is no synth.
- **Dens** sets how full the synth sounds: more reed and high pipes in Organ, a brighter Shimmer.
  With Piano, it sets how many of the chord's higher notes play in a bar: none up to 15, two
  from 16, four from 40 and eight from 70. It doesn't change Choir.
- **Colour** picks the sound: Organ (a pipe organ), Choir (sung voices), Piano (a low note
  struck at each bar line, the chord's notes above it and the melody) or Shimmer (a pad that
  blooms an octave up into the reverb). In Cosmic, Shimmer is a nebula pad with a crystalline
  star arpeggio.
- **Octave** moves the synth up to two octaves down or up. OCT− and OCT+ do the same.

### LFO: Atmos

![The Atmos page: BASS 58, FUZZ 74, WIND 14, SHRIEK 58](img/page-atmos.png "The Atmos page")

- **Bass** sets the bass's volume.
- **Fuzz** sets how hard the bass's fuzz is driven.
- **Wind** sets the volume of the wind, a howling blizzard. In Cosmic it's a solar wind over a low
  rumble.
- **Shriek** is the band's voice, dirty and above the band. The knob sets how loud it is and how
  often it sings. Below 8 there is none.
  - In Raw it sings the VERSE and the BLAST and leaves the other sections to the band: every four
    bars, as the riff comes round, a phrase of about two and a half bars of short wailing cries,
    then a rest. Each cry takes a note of the band's chord, never the last cry's, and holds it;
    one cry in four falls at its end.
  - In Cosmic it sings the VERSE, the CHORUS and the BLAST: every four bars, as the riff comes
    round, one screamed line of a little over two bars, syllable after syllable on one note, then
    a rest of over a bar.
  - In Cradle it sings the VERSE, the BRIDGE, the CHORUS and the BLAST: every four bars, as the
    riff comes round, a phrase of about three bars of fast syllables that goes from low growls to
    high shrieks and back, then a bar of rest.
  - In Gaze it's two voices that never sing together: a clean voice in the VERSE and the BREAK,
    high shrieks in the CHORUS and the BLAST. Every four bars, as the riff comes round, a phrase
    of about two and a half bars, then a bar and a half of rest.
  - In Hellenic it sings the VERSE, the CHORUS and the BLAST: every two bars one low barked line
    of under a bar, syllable after syllable, then a rest about as long.
  - In Lover it sings the VERSE, the CHORUS and a BLAST and leaves the other sections to the
    band: every four bars, as the riff comes round, a phrase of about two bars of high screams,
    then two bars of rest. Each scream takes a note of the band's chord, never the last scream's,
    and falls in pitch at its end.

  Some INTROs of Raw, Cradle, Hellenic and Lover have one cry too, of under a bar.

### SEQ: Drums

![The Drums page: LEVEL 84, STYLE SKANK, FILLS 44, CYM 64](img/page-drums.png "The Drums page")

- **Level** sets the drums' volume. At 0 there are no drums.
- **Style** picks the beat of the VERSE sections: Blast, Skank, D-Beat, Doom, Gallop or Ritual.
  While Style is on the preset's own beat, the song chooses the beat of each VERSE. The other
  sections always keep the song's beats.
- **Fills** sets how many drum fills there are. At 8 or lower there are none. Above 8, a fill
  leads out of each section that has a drum beat, and higher values add fills inside a section.
  The Ritual beat never has fills.
- **Cym** brightens the cymbals and makes the ride and hi-hat louder.

### FX: Necro

![The Necro page: KVLT 76, REVERB 38, SIZE 62, ECHO 8](img/page-necro.png "The Necro page")

- **Kvlt** is a forest cassette tape: wow and flutter, dropouts, crackle and four-track dirt. Up
  to 15 it's clean, with a slight wow and flutter. From 16 to 60 it adds tape saturation, noise
  and crackle, and the highs fall away. Above 25, the level also dips for a moment now and then,
  deeper as Kvlt rises. Above 60 it's a worn four-track: less low and less high, more of the
  middle, more noise, and a narrower stereo picture.
- **Reverb** sets how much goes to the plate.
- **Size** sets how long the plate rings, and how many times the echo comes back.
- **Echo** sets how much goes to the tape echo. The echo's time is a dotted quarter note at the
  song's tempo.

### GLO: Setup

![The Setup page: ROOT E, TUNE 0, MIDI ON, LIGHTS ON, and CPU in the top line](img/page-setup.png "The Setup page")

- **Root** sets the key's root note, and the scale moves with it.
- **Tune** fine-tunes BM-1 by up to 50 cents either way.
- **MIDI** turns MIDI out on or off.
- **Lights** has three settings. With On, the keys that do something now are lit: the white keys
  while the song plays, and A#3 and the eight black keys from C#4 to F#5 while your chord stays.
  The key you hold down and the white key of your chord are bright. While BM-1 is stopped, no key
  is lit. While you hold SEL, the keys light the scale instead. The unlit buttons glow dimly so you can find them on the black FM-1.
  With Keys, the keys light the same way and the buttons don't glow. With Off, the keys stay dark
  too. The page's button, PLAY and REC light in every setting.

The top right of this page shows how much of the FM-1's time the sound takes (CPU).

---

## 9. MIDI

MIDI comes in over USB and the TRS jack, and goes out over USB.

- A note on channel 1 does what a key does: a white note sets your chord by its letter, in any
  octave, and a black note does what the black key of the same note does, from A#3 to F#5. The
  keys send no notes of their own to MIDI out.
- A note on channel 2 adds its note to the scale or takes it out, like SEL and a key.
- When MIDI clock comes in, BM-1 follows its beat, and the screen shows EXT for the tempo. A MIDI
  Start message starts a new song. Continue goes on with the song that stopped, and Stop stops
  it. About half a second after the clock ends, BM-1 goes back to its own tempo.
- MIDI out is on by default. The synth plays on channel 2, the bass on channel 3 and the drums on
  channel 10: the kick on note 36, the snare on 38, the ride or hi-hat on 51 and the crash on 49.
  The guitars send no MIDI. When BM-1 runs on its own tempo, it also sends clock, start and stop.
- When the song stops, BM-1 sends all notes off. Turning MIDI out off sends all notes off too.

Over the USB cable the FM-1 is also a sound card, named "BM-1 FM-1", so a computer can record what
BM-1 plays.

### Screen reader

BM-1 can tell a screen reader what its screen shows. Connect the FM-1 by USB, open
[FM-1 Screen Reader](https://charlesvestal.github.io/fm1-reader/) in Chrome or Edge, and click
Connect. It reads out the page you're on and its knobs, the preset, its key and tempo, the battery,
the section and the chord. Then it reads a knob's value as you turn it, each new section, help
cards and every message. It says them in words, such as "Phrygian dominant" rather than
"PhrygDom".

---

## 10. Saving

BM-1 keeps all six slots in the FM-1's memory, each preset as you left it: the knobs, the scale,
the tempo, the root and the mode, plus Tune, MIDI out and Lights. It always starts in Raw,
whichever preset you were on.

- BM-1 saves by itself a few seconds after a change, but only while it's stopped. A red dot at the
  top of the screen means there are unsaved changes.
- Press SAVE to save now, whether it's playing or not.
- Hold SAVE for 1.5 s to reset the active preset to its factory recipe. That isn't saved until the
  next save, so if you switch off before then, your version comes back.

---

## 11. Troubleshooting

If there's no sound, turn MASTER up, and press PLAY if the top line shows a play triangle.

If the installer doesn't find the FM-1, use Chrome or Edge, allow MIDI when the browser asks, and
close other programs that use the FM-1's MIDI port.

If BM-1 starts but the installer can't reach it, hold REC while you switch the FM-1 on. That puts
the FM-1 in the chip's own update mode, which the rescue script below can reach.

If a button or knob does the wrong thing, calibrate the panel. Hold OCT− and OCT+ while you switch
the FM-1 on, and the screen asks you to teach it each button and knob.

If BM-1 crashes, it shows a red CRASH screen and restarts by itself a few seconds later. The next
start shows RESTARTED AFTER A CRASH and an address (PC ...) for a moment. If you report the
problem, include that address and what you were doing.

If BM-1 crashes twice in a row while starting, it starts in SAFE MODE instead. There's no sound,
but USB works, so the web installer can reach it. Reinstall BM-1, or put the stock firmware back
from the same page. Press PLAY to try starting BM-1 normally again, or REC for update mode.

If the FM-1 doesn't start at all, or waits in update mode, a script can put M-VAVE's firmware back
from a Mac: see `tools/fm1_rescue.sh` in [felucca-bsp](https://github.com/hugelton/felucca-bsp).

---

## 12. Parameters

Each preset has its own factory recipe. Tune, MIDI and Lights are shared by all the presets.

| Page | Value | Range | Raw | Cosmic | Cradle | Gaze | Hellenic | Lover |
|---|---|---|---|---|---|---|---|---|
| Ritual | Tempo | 55–220 BPM | 174 | 164 | 176 | 176 | 136 | 120 |
| Ritual | Chaos | 0–100 | 34 | 38 | 34 | 32 | 34 | 26 |
| Ritual | Form | 4b–16b (bars) | 8b | 12b | 9b | 9b | 8b | 12b |
| Ritual | Intens | 0–100 | 74 | 78 | 76 | 76 | 72 | 40 |
| Guitars | Level | 0–100 | 88 | 88 | 88 | 92 | 88 | 84 |
| Guitars | Gain | 0–100 | 90 | 84 | 88 | 86 | 78 | 72 |
| Guitars | Trem | 0–100 | 80 | 90 | 78 | 86 | 62 | 44 |
| Guitars | Voice | Double, 5th, 3rd, Gaze, Chug | Double | Double | 3rd | Gaze | 5th | 5th |
| Synth | Level | 0–100 | 0 | 72 | 82 | 30 | 56 | 90 |
| Synth | Dens | 0–100 | 20 | 68 | 74 | 26 | 38 | 30 |
| Synth | Colour | Organ, Choir, Piano, Shimmer | Organ | Shimmer | Choir | Shimmer | Organ | Piano |
| Synth | Octave | −2 – +2 | 0 | 0 | 0 | 0 | 0 | 0 |
| Atmos | Bass | 0–100 | 58 | 74 | 62 | 70 | 84 | 64 |
| Atmos | Fuzz | 0–100 | 74 | 44 | 58 | 56 | 78 | 30 |
| Atmos | Wind | 0–100 | 14 | 52 | 0 | 16 | 10 | 8 |
| Atmos | Shriek | 0–100 | 58 | 54 | 55 | 38 | 36 | 58 |
| Drums | Level | 0–100 | 84 | 82 | 80 | 84 | 86 | 76 |
| Drums | Style | Blast, Skank, D-Beat, Doom, Gallop, Ritual | Skank | Blast | Gallop | Blast | Gallop | Doom |
| Drums | Fills | 0–100 | 44 | 46 | 56 | 54 | 56 | 14 |
| Drums | Cym | 0–100 | 64 | 78 | 72 | 82 | 58 | 58 |
| Necro | Kvlt | 0–100 | 76 | 34 | 44 | 28 | 48 | 24 |
| Necro | Reverb | 0–100 | 38 | 92 | 64 | 82 | 54 | 62 |
| Necro | Size | 0–100 | 62 | 96 | 80 | 88 | 72 | 74 |
| Necro | Echo | 0–100 | 8 | 76 | 24 | 48 | 22 | 18 |
| Setup | Root | C – B | E | C# | G | A | E | A |
| Setup | Tune | −50 – +50 cents | 0 | 0 | 0 | 0 | 0 | 0 |
| Setup | MIDI | Off, On | On | On | On | On | On | On |
| Setup | Lights | Off, On, Keys | On | On | On | On | On | On |
| ALGORITHM | Mode | 8 modes, or Custom | Aeolian | Phrygian | Harm min | Lydian | PhrygDom | Aeolian |

---

## 13. Credits

BM-1 is free software under the Mozilla Public License 2.0. If you share a changed version, share
the source of the files you changed too.

- BM-1 is forked from [AMB-1](https://github.com/charlesvestal/fm1-amb) by Charles Vestal.
- The reverb is Jon Dattorro's plate.
- The piano is four recorded notes of a Steinway grand, from the
  [University of Iowa Musical Instrument Samples](https://theremin.music.uiowa.edu/MIS.html) by
  Lawrence Fritts.
- The clean guitar is four recorded notes of a Fender electric guitar, from FreePats'
  [FSBS Electric Guitar Clean #1](https://freepats.zenvoid.org/ElectricGuitar/clean-electric-guitar.html).
- The clean voice in Gaze is two recorded sung notes, one from each of two singers, from
  [VocalSet: A Singing Voice Dataset](https://zenodo.org/records/1193957) by Julia Wilkins, Prem
  Seetharaman, Alison Wahl and Bryan Pardo, under the
  [Creative Commons Attribution 4.0 license](https://creativecommons.org/licenses/by/4.0/). The
  notes were shortened and stored at a lower quality.
- The platform (hardware layer, USB, update loader, installer and storage) is
  [fm1-base](https://github.com/charlesvestal/fm1-base) and
  [felucca-bsp](https://github.com/hugelton/felucca-bsp), from **Felucca** by Leo Kuroshita,
  Hügelton Instruments.
- The screen's typeface is [Dosage](https://dosage-font.mektxt.com) by Michael Alexander (MEK.txt), used
  under its licence. A build from the source without the font file draws the screen in Barlow Semi
  Condensed (SIL Open Font License).

M-VAVE and FM-1 are trademarks of their owners. BM-1 is not affiliated with M-VAVE or Hügelton
Instruments.
