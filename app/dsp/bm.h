/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* BM-1 DSP engine: a generative and hybrid Black Metal machine for the M-VAVE FM-1.
 *
 * Six subgenre presets: Raw (2nd Wave), Cosmic (Space/Astral), Cradle (Symphonic),
 * Gaze (Blackgaze), Hellenic (Greek 90s Occult), and Lover (Depressive Suicidal).
 *
 * Four band layers + atmosphere + production chain:
 *   GUITARS  Dual stereo L/R tremolo/power-chord/harmonized-3rd/blackgaze/chug guitar synths
 *            with pick transient, asymmetric high-gain fuzz distortion and resonant cab filter. Their clean
 *            arpeggio is a recorded electric guitar.
 *   SYNTH    4-voice dark keys & melodies: Organ, Choir (dual formant), Piano (recorded notes of a grand),
 *            and Shimmer (octave-bloom Blackgaze pad).
 *   ATMOS    Fuzz/Sub Bass locking to the riff + procedural howling Winter Wind + optional
 *            distant spectral Shriek buried in the cavern reverb.
 *   DRUMS    Kick (metal trigger click + punch), Snare (crack + wire), Ride/Hat, Crash wash,
 *            in 6 authentic BM grooves: Blast, Skank, D-Beat, Doom, Gallop, Ritual + auto fills.
 *   FORM     Dynamic song arranger: 12-section forms over INTRO, VERSE, BRIDGE, CHORUS, DRIFT, BLAST, BREAK, OUTRO.
 *   NECRO    KVLT lo-fi cassette/4-track degrader + Stereo Tape Echo + Dattorro Plate Reverb
 *            with infinite FREEZE drone mode.
 *
 * Float-only, no libm (fastmath.h). Thread-safe SPSC command queue from UI to audio ISR. */
#pragma once
#include <stdint.h>

#define EN_SR 44100.0f
#define EN_NRIFF 16                    /* riff pattern length in 8th/16th slots */
#define EN_NDRUM 4                     /* kick, snare, ride/hat, crash */
#define EN_NSYN 4                      /* polyphonic synth voices */
#define EN_NSCOPE 32                   /* oscilloscope samples published to UI */

/* dark modes: pitch-class pools relative to root (bit i: root + i semitones) */
enum {
    MODE_AEOLIAN,
    MODE_PHRYGIAN,
    MODE_HARM_MIN,
    MODE_LOCRIAN,
    MODE_PHRYG_DOM,
    MODE_DORIAN,
    MODE_LYDIAN,
    MODE_DIM,
    EN_NMODES
};
extern const char *const EN_MODE_NAME[EN_NMODES];
extern const uint16_t EN_MODE_POOL[EN_NMODES];
extern const char *const EN_NOTE_NAME[12];

/* guitar voicings */
enum { GV_DOUBLE, GV_FIFTHS, GV_HARM3, GV_GAZE, GV_CHUG, EN_NGVOIC };
/* synth colours */
enum { SC_ORGAN, SC_CHOIR, SC_PIANO, SC_SHIMMER, EN_NSCOL };
/* drum styles */
enum { DS_BLAST, DS_SKANK, DS_DBEAT, DS_DOOM, DS_GALLOP, DS_RITUAL, EN_NDSTYLE };
/* dynamic song sections (0..7: INTRO, VERSE, BRIDGE, CHORUS, DRIFT, BLAST, BREAK, OUTRO), then the two of a
 * detour, which no song has in its order: BUILDUP and BREAKDOWN */
enum {
    SEC_INTRO,
    SEC_VERSE,
    SEC_BRIDGE,
    SEC_CHORUS,
    SEC_DRIFT,
    SEC_BLAST,
    SEC_BREAK,
    SEC_OUTRO,
    SEC_BUILDUP,
    SEC_BREAKDOWN,
    EN_NSECTIONS
};
extern const char *const EN_SEC_NAME[EN_NSECTIONS];

/* subgenre profiles (matching the 6 PRESETS). SUB_DSBM is the preset the screen names Lover: the code and its
 * tests call it by its subgenre */
enum {
    SUB_RAW, SUB_COSMIC, SUB_CRADLE,
    SUB_GAZE, SUB_HELLENIC, SUB_DSBM,
    EN_NSUBGENRES
};

/* parameters: 28 total, mapped across 7 pages x 4 knobs (+ Mode on ALGORITHM) */
enum {
    P_TEMPO, P_CHAOS, P_FORM, P_INTENS,         /* HOME: Ritual */
    P_GUITAR, P_GAIN, P_TREM, P_GVOIC,          /* ENV:  Guitars */
    P_SYNTH, P_SDENS, P_SCOL, P_SOCT,           /* ARP:  Synth */
    P_BASS, P_BFUZZ, P_WIND, P_SHRIEK,          /* LFO:  Atmos */
    P_DRUMS, P_DSTYLE, P_DFILL, P_CYM,          /* SEQ:  Drums */
    P_KVLT, P_REVERB, P_SIZE, P_ECHO,           /* FX:   Necro */
    P_ROOT, P_TUNE, P_MIDI, P_MODE,             /* GLO:  Setup + ALGORITHM */
    P_NPARAMS
};

typedef struct {
    const char *name;
    int16_t lo, hi, def;
} en_param_t;
const en_param_t *en_param_info(int i);
void en_param_text(int i, int v, char *buf);    /* formatted value string (<= 10 bytes) */

/* commands (main loop -> audio ISR) */
void en_init(void);
void en_set(int param, int value);
void en_pool(uint32_t pool);                    /* scale relative to root (bit 0 always set) */
void en_mode(int mode, uint32_t pool);          /* ALGORITHM: the mode and its scale. While the song plays the song goes
                                                   on and its scale takes the mode's notes one at a time, on bar lines
                                                   spread over 8 bars; the mode is the new one at the last of them */
void en_play(int on);                           /* start / stop (tails ring out) */
void en_next(void);                             /* trigger next section / riff on next bar */
int en_detour(void);                            /* a tap of SEL: at the next bar line a buildup, then a breakdown, then on
                                                   to the song's next VERSE; in the buildup, the breakdown at the next
                                                   bar line. What the tap starts: SEC_BUILDUP, SEC_BREAKDOWN, or 0 for
                                                   nothing (stopped, in a preset passage, in the breakdown) */
void en_freeze(int on);                         /* freeze chord + infinite cavern reverb drone */
void en_key(int note, int down);                /* a key, or a note on MIDI channel 1, goes down or up, by its MIDI note
                                                   number. A white key is a scale degree by its
                                                   letter (F I to E VII, any octave): while playing the band's chord goes to the
                                                   degree of the last white key pressed, and the song's own harmony is back at
                                                   the bar line after a whole bar with no key down. A black key from C#4 (61) to
                                                   F#5 (78) is a chord type (Turned, Dominant, Seventh, Ninth, Sus 4, Sus 2,
                                                   Dim, Aug) the chord the keys hold takes while it is down; the others nothing.
                                                   Stopped, nothing sounds.
                                                   Note 0 let go is every key let go (MIDI's all notes off) */
void en_subgenre(int idx);                      /* select active subgenre composition & amp profile (0..5); while playing, what
                                                   follows (en_set, en_pool) is that preset and waits for en_regrow() */
void en_seed(uint32_t s);                       /* stir entropy */
void en_panic(void);                            /* instant silence */
void en_regrow(void);                           /* fresh SEC_INTRO song; after en_subgenre() while playing, the passage into that preset */
int en_sounding(int param);                     /* the value the sound has now: in a passage, on its way to the last en_set */
uint32_t en_sounding_pool(void);                /* and the scale it has now: in a passage, on its way to the last en_pool */

/* MIDI clock in */
enum { EN_CLK_TICK, EN_CLK_START, EN_CLK_CONTINUE, EN_CLK_STOP };
void en_clock(int msg);

/* audio render (ISR): n stereo frames, 24-bit in int32; gain Q12 */
void en_render(int32_t *out_lr, uint32_t n, uint32_t gain_q12);
#ifdef EN_HOST
float en_test_tanh(float x);                    /* the cheap tanh (tanh_r), for the host unit test */
float en_test_tanh_tab(float x);                /* the tanh read from a table (tanh_tab), for the host unit test */
float en_test_dirt(float u, float bite);        /* the fuzz clipper at one bite, for the host unit test */
/* a countdown from *c over n samples in stretches of `most` at most: the sample it runs out at, or -1 */
int en_test_countdown(int32_t *c, uint32_t n, uint32_t most);
float en_test_phase_run(float ph, float inc, uint32_t n); /* a slow phase after n samples */
float en_test_sine(float ph, int from_0); /* the sine of a phase in turns: sine, or with from_0 sine_nonneg */
/* the plate reverb alone: n samples (256 at most) of its input in l, its returns out in l and r; with shim the
 * shimmer too; restart empties it first */
void en_test_plate(float *l, float *r, uint32_t n, int shim, int restart);
/* a cymbal's six partials a sample on, in place (phases with 2^32 to a period): their share of its source */
float en_test_cym(uint32_t *ph);
/* every kind of section plays the k-th arrangement of its block in the playing preset, or the block's last past
 * those, for the host unit test and the renders; 0: the one the song drew, as on the FM-1. A song written after the
 * call opens with the k-th INTRO too, which a preset with six counts round its six, as it does the one a song draws.
 * A tap of SEL brings the preset's k-th buildup and k-th breakdown, or its last ones past those; 0: the two it draws */
void en_test_arr(int k);
void en_test_arr_kind(int s, int k);   /* the same for sections of kind s alone: a song draws each kind's by itself */
void en_test_detour(int k);            /* the same for the buildup and the breakdown alone (tests/host/bm_detour.c) */
/* as k for SEC_INTRO: a song opens with the INTRO it draws, counted round six, the one it drew when every preset had
 * six INTROs. A check written for that song keeps it, whatever its preset has since */
#define EN_INTRO_OF_SIX 13
/* the arrangements preset sub has for sections of kind s; its INTROs for SEC_INTRO, its buildups and its breakdowns */
int en_test_arr_count(int sub, int s);
int en_test_arr_now(void);             /* the number of the arrangement the section that plays is played by; of a detour's pattern */
/* 1: arrangements a and b of preset sub's sections of kind s have the same beat, the same role for the guitars,
 * the same for the bass and the same for the keys (chord or line, from the first bar or the fifth, or silent).
 * Of two INTROs: the same layers in each bar, the same role for the guitars, the same keys and the same drums */
int en_test_arr_same(int sub, int s, int a, int b);
/* how far over its note the band's voice has just cracked, a share of its pitch, and in *cry the sixteenths left
 * of the cry that sounds, for the host unit test: no reader of the audio finds a crack of a tenth of a second */
float en_test_crack(int *cry);
#endif

/* MIDI out callback (implemented by app) */
void en_midi_out(uint32_t st, uint32_t d1, uint32_t d2);

/* state published to UI (written by render, read by UI) */
extern volatile uint8_t en_playing, en_frozen, en_ext;
extern volatile uint8_t en_chord[EN_NSYN];      /* current harmony MIDI notes */
extern volatile uint8_t en_chord_root;          /* current chord root pitch class 0..11 */
extern volatile uint8_t en_chord_n;             /* distinct tones 3 or 4 */
extern volatile uint8_t en_section;             /* 0..7: INTRO, VERSE, BRIDGE, CHORUS, DRIFT, BLAST, BREAK, OUTRO; 8, 9: BUILDUP, BREAKDOWN */
extern volatile uint8_t en_form_pos;            /* 0..11: which of the song's twelve sections is playing */
extern volatile uint8_t en_live_pc;             /* 0..11: the root of the chord the keys hold; 0xFF none */
extern volatile uint8_t en_live_key;            /* the MIDI note of the key whose chord the band is on, down or let go; 0 none */
extern volatile float en_sec_prog;              /* 0..1 progress through current section */
extern volatile float en_gtr_level, en_syn_level, en_bass_level, en_drm_level;
extern volatile float en_wind_level;            /* the wind's gain: its knob, its arrangement and its fade in a passage */
extern volatile uint8_t en_riff_pos;            /* 0..15 current riff step */
extern volatile int8_t en_riff_step[EN_NRIFF];  /* scale degree offset per step (-128 = rest) */
extern volatile uint8_t en_gtr_pc_l, en_gtr_pc_r; /* current guitar pitch classes L/R */
extern volatile uint8_t en_drum_step;           /* 0..15 sixteenth within bar */
extern volatile uint16_t en_drum_pat[EN_NDRUM]; /* 16-step active bar preview per drum */
extern volatile float en_drum_glow[EN_NDRUM];   /* 0..1 hit flash */
extern volatile uint32_t en_bars;               /* sixteenths played since start */
extern volatile int8_t en_scope[EN_NSCOPE];     /* -127..127 live oscilloscope snapshot */

/* pure music theory helpers (for UI & unit tests) */
int en_scale(uint32_t pool, int *steps);
int en_chord_tones(uint32_t pool, int root, int deg, int *pcs);
void en_voice_lead(const int *from, const int *pcs, int ntones, int *to, int lo, int hi);
const char *en_chord_name(const int *pcs, int n, char *buf);

/* presets (the 6 Black Metal subgenres) */
#define EN_NPIECES 6
const char *en_piece_name(int i);
void en_piece(int i, int16_t *par, uint16_t *pool);
