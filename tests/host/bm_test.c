/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* BM-1 DSP host unit test: pure theory, all 6 subgenres, live pull, sections, freeze, extremes. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "bm.h"

/* The fuzz clipper's curve as the engine computed it for every sample before it became a table,
 * with libm's tanh */
static float dirt_was(float u, float bite)
{
    float x = u;
    if (bite > 0.30f) {
        const float dz = 0.042f * (bite - 0.30f);
        if (x > dz) x -= dz;
        else if (x < -dz) x += dz;
        else x *= 0.20f;
    }
    if (x >= 0.0f) {
        const float s = x * (1.55f + 1.65f * bite);
        return s > 1.18f ? 0.89f + 0.11f * tanhf((s - 1.18f) * 3.0f) : s / (1.0f + 0.28f * s);
    } else {
        const float s = -x * (2.05f + 2.05f * bite);
        return -(s > 1.00f ? 0.74f + 0.10f * tanhf((s - 1.00f) * 3.4f) : s / (1.0f + 0.36f * s));
    }
}

static int fails;
#define CHECK(c, ...)                                                                                              \
    do {                                                                                                           \
        if (!(c)) {                                                                                                \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                            \
            printf(__VA_ARGS__);                                                                                   \
            printf("\n");                                                                                          \
            fails++;                                                                                               \
        }                                                                                                          \
    } while (0)

static uint32_t midi_count;
/* the synth on MIDI out, channel 2 */
static uint16_t owed[128]; /* a note's note-ons not yet answered by a note-off: two voices can hold one note */
static uint8_t on_mode[128]; /* the mode the band had at the note's last note-on */
static uint32_t on_key[128]; /* and the key that sounded, as key() gives it */
static uint32_t bass_note, bass_key; /* the bass on channel 3: the note that is on (0: none), and the key at its note-on */
static int note_ons, stray;  /* stray: note-offs that answer no note-on */
static uint8_t on_list[32];  /* the first notes turned on since the reset, in their order */
static uint32_t all_off;     /* bit n: all notes off (CC 123) came on channel n + 1 */
static int any_ons;          /* note-ons on any channel */
static void synth_midi_reset(void)
{
    memset(owed, 0, sizeof owed);
    note_ons = stray = 0;
    bass_note = 0;
}

/* the key that sounds: its root, and its scale above the root */
static uint32_t key(void) { return (uint32_t)en_sounding(P_ROOT) | en_sounding_pool() << 4; }

void en_midi_out(uint32_t st, uint32_t d1, uint32_t d2)
{
    (void)d2;
    midi_count++;
    if ((st & 0xF0u) == 0xB0u && d1 == 123)
        all_off |= 1u << (st & 15u);
    if ((st & 0xF0u) == 0x90u)
        any_ons++;
    if (st == 0x91) {
        on_mode[d1 & 127u] = (uint8_t)en_sounding(P_MODE);
        on_key[d1 & 127u] = key();
        owed[d1 & 127u]++;
        if (note_ons < 32)
            on_list[note_ons] = (uint8_t)d1;
        note_ons++;
    } else if (st == 0x81) {
        if (owed[d1 & 127u])
            owed[d1 & 127u]--;
        else
            stray++;
    } else if (st == 0xB1 && d1 == 123) {
        memset(owed, 0, sizeof owed);
    } else if (st == 0x92) {
        bass_note = d1;
        bass_key = key();
    } else if ((st == 0x82 && d1 == bass_note) || (st == 0xB2 && d1 == 123)) {
        bass_note = 0;
    }
}

static int32_t buf[2 * 256];
static float peak, sum2;
static int bad;

static void run(float secs)
{
    int blocks = (int)(secs * 44100.0f / 256.0f), b, j;
    for (b = 0; b < blocks; b++) {
        en_render(buf, 256, 2048);
        for (j = 0; j < 512; j++) {
            float x = (float)buf[j] / 8388608.0f;
            if (x != x)
                bad++;
            if (fabsf(x) > peak)
                peak = fabsf(x);
            sum2 += x * x;
        }
    }
}

/* one sixteenth by MIDI clock, two frames a pulse: the song moves on without its seconds of audio */
static void step(void)
{
    int i;
    for (i = 0; i < 6; i++) {
        en_clock(EN_CLK_TICK);
        en_render(buf, 2, 2048);
    }
}

static void bar(void)
{
    int i;
    for (i = 0; i < 16; i++)
        step();
}

/* what turning PRESETS sends */
static void preset(int piece)
{
    int16_t par[P_NPARAMS];
    uint16_t pool;
    int p;
    en_subgenre(piece);
    en_piece(piece, par, &pool);
    for (p = 0; p < P_NPARAMS; p++) en_set(p, par[p]);
    en_pool(pool);
    en_regrow();
}

/* frames as they sound: the largest jump from one sample to the next */
static float listen(int frames)
{
    static float was[2];
    float jump = 0.0f;
    int j;
    en_render(buf, (uint32_t)frames, 2048);
    for (j = 0; j < 2 * frames; j++) {
        float x = (float)buf[j] / 8388608.0f, d = fabsf(x - was[j & 1]);
        if (x != x)
            bad++;
        if (fabsf(x) > peak)
            peak = fabsf(x);
        if (d > jump)
            jump = d;
        was[j & 1] = x;
    }
    return jump;
}

/* does the sound have every value of a preset's recipe, and its scale? */
static int sounds(int piece)
{
    int16_t par[P_NPARAMS];
    uint16_t pool;
    int p;
    en_piece(piece, par, &pool);
    for (p = 0; p < P_NPARAMS; p++)
        if (en_sounding(p) != par[p])
            return 0;
    return en_sounding_pool() == pool;
}

/* is it this preset's band that plays? Mode and Intens turn with the band: Raw and DSBM share a mode, and no
 * two recipes share both */
static int band(int piece)
{
    int16_t par[P_NPARAMS];
    uint16_t pool;
    en_piece(piece, par, &pool);
    return en_sounding(P_MODE) == par[P_MODE] && en_sounding(P_INTENS) == par[P_INTENS];
}

/* song number `seed` of a preset, playing, at the end of the first bar of its INTRO */
static void song_start(int piece, int seed)
{
    en_init();
    en_seed((uint32_t)seed);
    preset(piece);
    en_play(1);
    bar();
}

/* EDIT, and the bar line that obeys it */
static void next_section(void)
{
    en_next();
    bar();
}

/* bar `k` after song_start(), in a song where EDIT ends every section at its fourth bar: two bands whose
 * sections have other lengths then stay, bar for bar, in the same section and on the same bar of it */
static void edit4(int k)
{
    if (k >= 8 && k % 4 == 0) /* the INTRO ends by itself at the fourth bar line */
        en_next();
}

static void bar4(int k)
{
    edit4(k);
    bar();
}

/* is every note of the chord inside the scale of a key, as key() gives it? */
static int chord_in(uint32_t k)
{
    int i, in = 1;
    for (i = 0; i < EN_NSYN; i++)
        in &= (int)(k >> (4 + (en_chord[i] + 12 - (int)(k & 15u)) % 12) & 1u);
    return in;
}

/* one bar, as bar(): does the key that sounds stay the one its bar line gave it? */
static int bar_holds_key(void)
{
    uint32_t was;
    int i, held = 1;
    step();
    was = key();
    for (i = 1; i < 16; i++) {
        step();
        held &= key() == was;
    }
    return held;
}

/* a note of a riff in one key, as it is in another: on the same degree of the scale (`chromatic` 0), or
 * as far above the root when it is outside the scale or written by its distance (`chromatic` 1) */
static int transposed(int pc, uint32_t from, uint32_t to, int chromatic)
{
    int a[12], b[12], n = en_scale(from >> 4, a), m = en_scale(to >> 4, b), rel = (pc + 12 - (int)(from & 15u)) % 12, d;
    for (d = 0; d < n && !chromatic; d++)
        if (a[d] == rel)
            return ((int)(to & 15u) + b[d % m]) % 12;
    return ((int)(to & 15u) + rel) % 12;
}

/* is the riff the screen shows the one kept in `riff`? */
static int riff_is(const int8_t *riff)
{
    int i;
    for (i = 0; i < EN_NRIFF; i++)
        if (en_riff_step[i] != riff[i])
            return 0;
    return 1;
}

/* Bar `k` on bar4()'s schedule, beside `old`, the riff the old song has in that bar. At the fourth bar of a
 * section: did all four bars show the old song's riff? Called for each bar of the section, from its first */
static int still_old(int k, const int8_t *old)
{
    static int same = 1;
    const int all = same & riff_is(old);
    same = k % 4 == 3 ? 1 : all;
    return k % 4 == 3 && all;
}

/* The riffs of bars `from` to `from + 7` of song 0 of preset `a`, as preset `b`'s band shows them when it
 * plays that song as it was written: the eight bars after the middle of a passage, with PRESETS turned in
 * bar `from - 9`. On bar4()'s schedule; `from` is 9 or more */
static void old_riffs(int a, int b, int from, int8_t riff[][EN_NRIFF])
{
    int k;
    song_start(a, 0);
    for (k = 1; k < from + 8; k++) {
        if (k == from - 8)
            preset(b);
        bar4(k);
        if (k >= from)
            memcpy(riff[k], (const void *)en_riff_step, EN_NRIFF);
    }
}

/* audio on the engine's own tempo, `bars` bar lines or `secs` seconds of it (the other 0): the guitars'
 * mean level on the way. The synth's is left in syn_heard, the wind's mean gain in wind_heard, the
 * song's root mean square in loud, and how far the right channel is under the left, in dB, in right_under */
static float syn_heard, wind_heard, loud, right_under;
/* a level held against another level is held over this too, or a render of silence passes: -40 dB, where the
 * quietest read so is at -21 dB (0.09: the guitars alone and dry over the first two bars of an INTRO) */
#define HEARD_RMS 0.01f
static float gtr_mean(int bars, float secs)
{
    int k = (int)(secs * 44100.0f / 16.0f), n = 0, j;
    float sum = 0.0f, syn = 0.0f, wind = 0.0f, sq = 0.0f, side[2] = {1e-12f, 1e-12f};
    while (bars > 0 || k-- > 0) {
        uint32_t b0 = en_bars;
        en_render(buf, 16, 2048);
        sum += en_gtr_level;
        syn += en_syn_level;
        wind += en_wind_level;
        for (j = 0; j < 32; j++) {
            sq += (float)buf[j] / 8388608.0f * ((float)buf[j] / 8388608.0f);
            side[j & 1] += (float)buf[j] / 8388608.0f * ((float)buf[j] / 8388608.0f);
        }
        n++;
        if ((en_bars - 1u) / 16u != (b0 - 1u) / 16u)
            bars--;
    }
    syn_heard = syn / (float)n;
    wind_heard = wind / (float)n;
    loud = sqrtf(sq / (float)(32 * n));
    right_under = 10.0f * log10f(side[0] / side[1]);
    return sum / (float)n;
}

/* one sixteenth as it sounds: the wind's level over it */
static float wind_sixteenth(void)
{
    const uint32_t b0 = en_bars;
    float sum = 0.0f;
    int n = 0;
    do {
        en_render(buf, 16, 2048);
        sum += en_wind_level;
        n++;
    } while (en_bars == b0);
    return sum / (float)n;
}

/* Audio on the engine's own tempo, second by second: the root mean square of the quietest second. With
 * `detour` 0, of a song once through, from where it is to the end of its OUTRO. With `detour` 1, of the detour a
 * tap has asked for, from its first bar line to its last, but for the seconds with the last beat of the buildup
 * in them, where it may stop; and in verse_after, of the VERSE the song goes on to, to that VERSE's last bar.
 * The sections after that VERSE are the song's own, and its quiet ones read up to 0.5 dB apart by where a
 * second begins (Raw's BREAK at 0.2473 from the song's start, at 0.2326 from a detour's). 0 when the song never
 * gets there */
static float verse_after;
static float quietest_second(int detour)
{
    const int second = 44100 / 16;
    float least = 1e9f, verse = 1e9f, sq = 0.0f;
    verse_after = 0.0f;
    int n = 0, apart = 0, in_last = 0, left = 400 * second, j; /* in_last: the song got to the last section measured */
    while (detour && en_section < SEC_BUILDUP && --left)
        en_render(buf, 16, 2048);
    while (--left > 0) {
        en_render(buf, 16, 2048);
        in_last |= detour ? en_section == SEC_VERSE : en_form_pos == 11;
        if (in_last && (detour ? en_section != SEC_VERSE : en_form_pos == 1)) {
            verse_after = sqrtf(verse / (float)(32 * second));
            return sqrtf(least / (float)(32 * second));
        }
        for (j = 0; j < 32; j++)
            sq += (float)buf[j] / 8388608.0f * ((float)buf[j] / 8388608.0f);
        apart |= en_section == SEC_BUILDUP && en_sec_prog > 0.7f && en_drum_step >= 12u;
        if (++n == second) {
            if (detour && in_last) { /* a second that ends in the VERSE is the VERSE's */
                if (sq < verse)
                    verse = sq;
            } else if (!apart && sq < least) {
                least = sq;
            }
            sq = 0.0f;
            n = apart = 0;
        }
    }
    return 0.0f;
}

/* a song of a preset, playing, at the first bar line of its second VERSE bar: the INTRO left after a bar */
static void verse_start(int piece)
{
    en_init();
    en_seed(0);
    preset(piece);
    en_play(1);
    gtr_mean(1, 0.0f);
    en_next();
    gtr_mean(1, 0.0f);
    gtr_mean(1, 0.0f);
}

/* PRESETS just after a bar line, then the bar of the knob turn, the passage's sixteen and the bar after it,
 * with EDIT pressed in bar `edit` of those (-1: never). How far in dB the quietest of the first seventeen is
 * under the quieter of `before` (the bar before the knob turn) and the bar after the passage */
static uint8_t mid_section; /* the section the passage's middle fell in */
static float passage_dip(int piece, float before, int edit)
{
    float low = before;
    int k;
    preset(piece);
    for (k = 0; k < 17; k++) {
        if (k == edit)
            en_next();
        gtr_mean(1, 0.0f);
        if (k == 8)
            mid_section = en_section;
        if (loud < low)
            low = loud;
    }
    gtr_mean(1, 0.0f);
    return 20.0f * log10f((loud < before ? loud : before) / low);
}

/* right after song_start(): PRESETS, with EDIT pressed so that the passage's middle, nine bar lines
 * after the knob, comes as the song enters form slot `slot` (1 to 11) */
static void turn_in_slot(int piece, int slot)
{
    int i, edits = slot > 9 ? 9 : slot > 5 ? slot : slot - 1; /* the INTRO ends by itself at the fourth bar line */
    for (i = 9; i < slot; i++)
        next_section();
    preset(piece);
    for (i = 0; i < 9; i++) {
        if (i >= 9 - edits)
            en_next();
        bar();
    }
}

/* The power of a tone at the pitch of a MIDI note in `n` mono samples (Goertzel) */
static float tone_power(const float *x, int n, int note)
{
    const float hz = 440.0f * powf(2.0f, (float)(note - 69) / 12.0f);
    const float c = 2.0f * cosf(6.2831853f * hz / 44100.0f);
    float s1 = 0.0f, s2 = 0.0f;
    int k;
    for (k = 0; k < n; k++) {
        const float s0 = x[k] + c * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return s1 * s1 + s2 * s2 - c * s1 * s2;
}

/* How much of `n` mono samples is on the pitch class `pc`, summed over the octaves from MIDI note 36 to 107 */
static float pc_power(const float *x, int n, int pc)
{
    float sum = 0.0f;
    int oct;
    for (oct = 0; oct < 6; oct++)
        sum += tone_power(x, n, 36 + 12 * oct + pc);
    return sum;
}

/* 0.2 s of the output from now, as one channel */
#define HEARD_N 8820
static float heard[HEARD_N];
static void hear(void)
{
    int k, j;
    for (k = 0; k < HEARD_N; k += j) {
        const int n = HEARD_N - k < 256 ? HEARD_N - k : 256;
        en_render(buf, (uint32_t)n, 2048);
        for (j = 0; j < n; j++)
            heard[k + j] = (float)(buf[2 * j] + buf[2 * j + 1]) / 16777216.0f;
    }
}

/* the root mean square of what hear() left */
static float heard_rms(void)
{
    float sq = 0.0f;
    int k;
    for (k = 0; k < HEARD_N; k++)
        sq += heard[k] * heard[k];
    return sqrtf(sq / (float)HEARD_N);
}

/* a preset as PRESETS leaves it with the song stopped, without reverb and echo, so that what sounds stops with its
 * source, and with Kvlt at 0: the tape's wow moves a note by a quarter of a semitone */
static void stopped_dry(int piece)
{
    en_init();
    en_seed(0);
    preset(piece);
    en_set(P_REVERB, 0);
    en_set(P_ECHO, 0);
    en_set(P_KVLT, 0);
    en_render(buf, 2, 2048);
}

/* The arrangements. A preset has a block of them for each kind of
 * section; a song draws one of each block and keeps it. chosen: the number this run of the tests plays every
 * block by (bm_test N), 0 for the draw */
static int chosen;
#define ARR_N 12 /* the arrangements asked of a block */
/* A number chooses the INTRO of that number too. A check written for song 0 as it was when every preset had six
 * INTROs keeps the INTRO the song drew then, where the number names one of the preset's first six or none: the
 * check reads that INTRO, or what it reads after the INTRO moves with where the song's draws fall, and those six
 * are to stay as they are.
 * An INTRO past the sixth was written after these checks: the song opens with it, and it is held to the check
 * as a row is. Before the song is written; en_test_arr(chosen) gives the run's choice back */
#define INTROS_FIRST 6 /* the INTROs every preset had at first */
#define DET_FIRST 4    /* and the buildups, and the breakdowns */
static void intro_of_six(void)
{
    en_test_arr_kind(SEC_INTRO, chosen > INTROS_FIRST ? chosen : EN_INTRO_OF_SIX);
}
/* Lover's seventh INTRO has no guitar in its first two bars and its eleventh has none: a check that reads the guitars
 * in the first bars of Lover's song 0 reads, with those two numbers, the INTRO the song drew among six. After
 * en_test_arr(chosen) or intro_of_six() */
static void lover_intro_with_a_guitar(void)
{
    if (chosen == 7 || chosen == 11)
        en_test_arr_kind(SEC_INTRO, EN_INTRO_OF_SIX);
}

/* the level of each kind of section a preset has, with the k-th arrangement of every block, on the engine's own
 * tempo: the kind's first three bars the first time a song plays it, EDIT pressed in the third.
 * Song 0, then the next songs for the kinds it does not play (a Lover song may have no BLAST); 0 for a kind
 * none of six plays. The song opens with the INTRO it drew among six: another INTRO moves where the cries fall
 * after it, and a section would read louder or quieter by that and not by its row */
static void section_levels(int piece, int k, float level[SEC_BUILDUP])
{
    int s, n, seed, missing = 1;
    for (s = 0; s < SEC_BUILDUP; s++)
        level[s] = 0.0f;
    en_test_arr(k);
    intro_of_six();
    for (seed = 0; seed < 6 && missing; seed++) {
        en_init();
        en_seed((uint32_t)seed);
        preset(piece);
        en_play(1);
        gtr_mean(1, 0.0f);
        for (n = 0; n < 11; n++) {
            en_next();
            gtr_mean(1, 0.0f);
            s = en_section;
            gtr_mean(3, 0.0f);
            if (s < SEC_BUILDUP && level[s] == 0.0f)
                level[s] = loud;
        }
        for (missing = 0, s = SEC_VERSE; s < SEC_BUILDUP; s++)
            missing |= level[s] == 0.0f;
    }
    en_test_arr(chosen);
}

static void arrangements_test(void)
{
    /* the knobs that are at 0 where a check reads the guitars alone */
    static const int off[8] = {P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_SHRIEK, P_REVERB, P_ECHO, P_KVLT};
    int piece, s, a, b, seed, t;

    /* Every preset has twelve arrangements or more of each kind of section: of each of the seven from VERSE to
     * OUTRO, twelve INTROs, twelve buildups and twelve breakdowns. A song's number is one of twelve, and so is a
     * tap's: the checks below, intros_test() and detours_test() read twelve of each */
    for (piece = 0; piece < EN_NPIECES; piece++)
        for (s = SEC_INTRO; s <= SEC_BREAKDOWN; s++)
            CHECK(en_test_arr_count(piece, s) >= ARR_N, "%s has %d arrangements of its %s, and %d or more are asked",
                  en_piece_name(piece), en_test_arr_count(piece, s), EN_SEC_NAME[s], ARR_N);

    /* An arrangement names its VERSE's beat, and the Style knob moved off the preset's value still sets it, over any
     * of the twelve: with the knob moved in the INTRO, the first bar of song 0's first VERSE has that
     * style's kick and snare, for each of five styles that is not the preset's own. Not Doom: its kick and snare
     * are by the song's writing and by the row */
    for (piece = 0; piece < EN_NPIECES; piece++) {
        static const struct { int style; uint16_t kick, snare; } BEAT[5] = {
            {DS_BLAST, 0x5555u, 0xAAAAu}, {DS_SKANK, 0x5151u, 0x4444u}, {DS_DBEAT, 0x0949u, 0x1010u}, {DS_GALLOP, 0x4D4Du, 0x1010u},
            {DS_RITUAL, 0x1001u, 0x0000u},
        };
        int16_t par[P_NPARAMS];
        uint16_t pool;
        en_piece(piece, par, &pool);
        for (a = 1; a <= ARR_N; a++)
            for (t = 0; t < 5; t++) {
                if (BEAT[t].style == par[P_DSTYLE])
                    continue;
                en_test_arr(a);
                song_start(piece, 0);
                en_set(P_DSTYLE, BEAT[t].style);
                next_section();
                CHECK(en_section == SEC_VERSE && en_drum_pat[0] == BEAT[t].kick && en_drum_pat[1] == BEAT[t].snare,
                      "%s by arrangement %d with Style at %d: a %s with the kick on 0x%04x and the snare on 0x%04x, where that "
                      "style's VERSE has them on 0x%04x and 0x%04x", en_piece_name(piece), a, BEAT[t].style, EN_SEC_NAME[en_section],
                      en_drum_pat[0], en_drum_pat[1], BEAT[t].kick, BEAT[t].snare);
            }
    }
    en_test_arr(chosen);

    /* A new song plays each kind of section from VERSE to OUTRO by one of twelve arrangements, the same one each
     * time the kind comes back; over 96 songs each of the twelve of each kind is drawn */
    for (piece = 0; piece < EN_NPIECES; piece++) {
        int drawn[SEC_BUILDUP][ARR_N + 1] = {{0}};
        const char *const name = en_piece_name(piece);
        en_test_arr(0);
        for (seed = 0; seed < 96; seed++) {
            int first[SEC_BUILDUP] = {0}, n;
            song_start(piece, seed);
            for (n = 0; n < 11; n++) {
                int now;
                next_section();
                s = en_section;
                now = en_test_arr_now();
                if (s < SEC_VERSE || s >= SEC_BUILDUP || now < 1 || now > ARR_N) {
                    CHECK(0, "%s's song %d, %d sections after its INTRO: a %s by arrangement %d", name, seed, n + 1, EN_SEC_NAME[s], now);
                    break;
                }
                if (!first[s])
                    drawn[s][first[s] = now]++;
                CHECK(now == first[s], "%s's song %d: its first %s by arrangement %d, and %d sections after the INTRO one by "
                      "arrangement %d", name, seed, EN_SEC_NAME[s], first[s], n + 1, now);
            }
        }
        for (s = SEC_VERSE; s < SEC_BUILDUP; s++) {
            int all = 1;
            for (a = 1; a <= ARR_N; a++)
                all &= drawn[s][a] > 0;
            CHECK(all, "96 %s songs drew their %s's arrangements %d %d %d %d %d %d %d %d %d %d %d %d times, the first to the twelfth",
                  name, EN_SEC_NAME[s], drawn[s][1], drawn[s][2], drawn[s][3], drawn[s][4], drawn[s][5], drawn[s][6], drawn[s][7],
                  drawn[s][8], drawn[s][9], drawn[s][10], drawn[s][11], drawn[s][12]);
        }
    }

    /* A live preset switch keeps the song's arrangements: from a Cradle VERSE into Lover, to the passage's end,
     * and back into Cradle to the passage's end, the next VERSE is by the arrangement the song drew */
    for (seed = 1; seed < 4; seed++) {
        int first, n;
        en_test_arr(0);
        song_start(SUB_CRADLE, seed);
        next_section();
        first = en_test_arr_now();
        preset(SUB_DSBM);
        for (n = 0; n < 40 && !sounds(SUB_DSBM); n++)
            gtr_mean(1, 0.0f);
        preset(SUB_CRADLE);
        for (n = 0; n < 40 && !sounds(SUB_CRADLE); n++)
            gtr_mean(1, 0.0f);
        for (n = 0; n < 12 && en_section != SEC_VERSE; n++)
            next_section();
        CHECK(sounds(SUB_CRADLE) && en_section == SEC_VERSE && en_test_arr_now() == first,
              "Cradle's song %d, into Lover and back: a %s by arrangement %d, and its VERSE was by %d before the knob turned",
              seed, EN_SEC_NAME[en_section], en_test_arr_now(), first);
    }
    en_test_arr(chosen);

    /* The choice the tests and the renders make: with a number chosen every section of a Cradle song after its
     * INTRO is by that arrangement, and with none by the song's again */
    for (a = 1; a <= ARR_N; a++) {
        int n;
        en_test_arr(a);
        song_start(SUB_CRADLE, 0);
        for (n = 0; n < 11; n++) {
            next_section();
            CHECK(en_test_arr_now() == a, "arrangement %d chosen: Cradle's song 0 plays a %s by arrangement %d",
                  a, EN_SEC_NAME[en_section], en_test_arr_now());
        }
        for (s = SEC_VERSE; s < SEC_BUILDUP; s++)
            CHECK(en_test_arr_same(SUB_CRADLE, s, a, a), "Cradle's %s: arrangement %d is not told the same as itself", EN_SEC_NAME[s], a);
    }
    /* and one kind's alone, as a song draws them: the CHORUS by the fifth, every other section by the first */
    {
        int n;
        en_test_arr(1);
        en_test_arr_kind(SEC_CHORUS, 5);
        song_start(SUB_CRADLE, 0);
        for (n = 0; n < 11; n++) {
            next_section();
            CHECK(en_test_arr_now() == (en_section == SEC_CHORUS ? 5 : 1), "the fifth arrangement chosen for the CHORUS alone: "
                  "Cradle's song 0 plays a %s by arrangement %d", EN_SEC_NAME[en_section], en_test_arr_now());
        }
    }
    en_test_arr(chosen);

    /* An arrangement changes who plays and how, not the song: with each number chosen, every bar of the first time
     * round of songs 0 to 7 is in the section and on the chord it is in and on with the first chosen. A number
     * chooses the INTRO too, and an INTRO has its own chords: its four bars are held to the section alone */
    for (piece = 0; piece < EN_NPIECES; piece++)
        for (seed = 0; seed < 8; seed++) {
            enum { BARS = 160 };
            uint8_t root[BARS], in[BARS];
            int bars = 0;
            for (a = 1; a <= ARR_N; a++) {
                int k, slot = 0, differs = 0, its_root = 0, its_sec = 0;
                en_test_arr(a);
                song_start(piece, seed);
                for (k = 0; k < BARS && en_form_pos >= slot; k++) { /* to the bar that starts the next time round */
                    slot = en_form_pos;
                    if (a == 1) {
                        root[k] = en_chord_root;
                        in[k] = en_section;
                    } else if (!differs && (k >= bars || in[k] != en_section || (in[k] != SEC_INTRO && root[k] != en_chord_root))) {
                        differs = k + 1;
                        its_root = en_chord_root;
                        its_sec = en_section;
                    }
                    bar();
                }
                if (a == 1)
                    bars = k;
                CHECK(bars > 40 && !differs && k == bars, "%s's song %d by arrangement %d: bar %d of %d is in %s on the root %d, and by "
                      "the first the song's first time round has %d bars, that one in %s on the root %u", en_piece_name(piece),
                      seed, a, differs, k, EN_SEC_NAME[its_sec], its_root, bars, EN_SEC_NAME[in[differs ? differs - 1 : 0]],
                      root[differs ? differs - 1 : 0]);
            }
        }
    en_test_arr(chosen);

    /* Cosmic's DRIFT is written for the clean guitar, which every guitar role plays it on, and which a row's level
     * of 4 puts far back (the fourth row). A row that has the arpeggio tremolo picked on the amp has the guitars in
     * front at that level (the fifth): alone, in the DRIFT's second to fifth bars, they are within 3 dB of the first
     * row's clean guitars, and the fourth row's 6 dB or more under them */
    {
        static const int ROW[3] = {1, 5, 4};
        float db[3];
        for (t = 0; t < 3; t++) {
            int n;
            en_test_arr(ROW[t]);
            song_start(SUB_COSMIC, 0);
            for (n = 0; n < 8; n++)
                en_set(off[n], 0);
            for (n = 0; n < 11 && en_section != SEC_DRIFT; n++)
                next_section();
            gtr_mean(1, 0.0f);
            gtr_mean(4, 0.0f);
            db[t] = en_section == SEC_DRIFT ? 20.0f * log10f(loud + 1e-9f) : 0.0f;
        }
        CHECK(fabsf(db[1] - db[0]) <= 3.0f && db[2] <= db[0] - 6.0f, "Cosmic's DRIFT, the guitars alone: %.1f dB by the first "
              "arrangement (clean), %.1f by the fifth (tremolo on the amp), %.1f by the fourth (clean, far back)",
              (double)db[0], (double)db[1], (double)db[2]);
        en_test_arr(chosen);
    }

    /* Gaze's fuzz wall is voiced in one octave (the left guitar's root from MIDI note 44 up), and a row that names the
     * wall an octave up has it there. In the second bar of song 0's DRIFT, the guitars alone: the tone at the pitch of
     * the wall's root has under a tenth of its power by the sixth row (the octave) of what it has by the first (the
     * wall), and by the sixth the tone an octave over it has eight times that tone's power or more (11 times while
     * the right guitar was three oscillators, 9.9 now that it is a recorded string: gtr_line()) */
    {
        float low[2], high = 0.0f;
        int root = 0, drift = 1;
        for (t = 0; t < 2; t++) {
            int n;
            en_test_arr(t ? 6 : 1);
            song_start(SUB_GAZE, 0);
            for (n = 0; n < 8; n++)
                en_set(off[n], 0);
            for (n = 0; n < 11 && en_section != SEC_DRIFT; n++)
                next_section();
            gtr_mean(1, 0.0f);
            hear();
            if (!t)
                root = 44 + (en_gtr_pc_l + 4) % 12; /* the note of the left guitar's pitch class from 44 up (44 is a G sharp, 8) */
            drift &= en_section == SEC_DRIFT;
            low[t] = tone_power(heard, HEARD_N, root);
            high = tone_power(heard, HEARD_N, root + 12);
        }
        CHECK(drift && low[0] > 0.0f && low[1] < 0.1f * low[0] && high >= 8.0f * low[1], "Gaze's DRIFT%s, the guitars alone: "
              "the tone at MIDI note %d has a power of %.3g by the first arrangement (the wall) and %.3g by the sixth (the wall an "
              "octave up), where the tone an octave over it has %.3g", drift ? "" : " (not reached)", root, (double)low[0],
              (double)low[1], (double)high);
        printf("  Gaze's wall an octave up: the tone at note %d, %.3g by the wall and %.3g by the octave, which has %.3g an "
               "octave over it\n", root, (double)low[0], (double)low[1], (double)high);
        en_test_arr(chosen);
    }

    /* Each arrangement of a block differs from the block's others in its beat, the guitars' role, the bass or
     * what the keys do, and with none is a section over 2 dB under what it is with the block's first */
    for (piece = 0; piece < EN_NPIECES; piece++) {
        float first[SEC_BUILDUP], level[SEC_BUILDUP];
        for (s = SEC_VERSE; s < SEC_BUILDUP; s++) {
            const int n = en_test_arr_count(piece, s); /* the block's rows, and none past them */
            for (a = 1; a <= n; a++)
                for (b = a + 1; b <= n; b++)
                    CHECK(!en_test_arr_same(piece, s, a, b), "%s's %s: arrangements %d and %d have the same beat, guitars, "
                          "bass and keys", en_piece_name(piece), EN_SEC_NAME[s], a, b);
        }
        section_levels(piece, 1, first);
        for (a = 2; a <= ARR_N; a++) {
            section_levels(piece, a, level);
            for (s = SEC_VERSE; s < SEC_BUILDUP; s++) {
                const float under = 20.0f * log10f(first[s] / (level[s] > 0.0f ? level[s] : 1e-9f));
                CHECK(first[s] > 0.0f && under <= 2.0f, "%s's %s by arrangement %d is %.1f dB under what it is by the first "
                      "(%.1f dB) in song 0", en_piece_name(piece), EN_SEC_NAME[s], a, (double)under,
                      20.0 * log10((double)first[s] + 1e-12));
            }
        }
    }
}

/* song `seed` of a preset with SEL tapped in the first bar of its first VERSE, at the end of the buildup's first bar */
static void buildup_start(int piece, int seed)
{
    song_start(piece, seed);
    next_section();
    en_detour();
    bar();
}
/* is the song in a detour's section of `kind` (0 the buildup, 1 the breakdown), played by the pattern of that number? */
static int detour_by(int kind, int number) { return en_section == SEC_BUILDUP + kind && en_test_arr_now() == number; }

/* The detours: a tap of SEL draws one buildup and one
 * breakdown among the twelve of each the playing preset has (arrangements_test() holds the twelve). A number chooses
 * the buildup and the breakdown of that number too */
static void detours_test(void)
{
    int piece, kind, a, seed, t;

    for (piece = 0; piece < EN_NPIECES; piece++) {
        int drawn[2][ARR_N + 1] = {{0}};
        const char *const name = en_piece_name(piece);

        /* the choice the tests and the renders make: with a number chosen a tap brings the buildup and the breakdown
         * of that number */
        for (a = 1; a <= ARR_N; a++) {
            en_test_arr(a);
            buildup_start(piece, 0);
            for (kind = 0; kind < 2; kind++) {
                CHECK(detour_by(kind, a), "%s with %d chosen: a %s by pattern %d, not a %s by %d", name, a,
                      EN_SEC_NAME[en_section], en_test_arr_now(), EN_SEC_NAME[SEC_BUILDUP + kind], a);
                for (t = 0; t < 4; t++)
                    bar();
            }
        }
        /* and one kind's alone: the second buildup into the third breakdown */
        en_test_arr(0);
        en_test_arr_kind(SEC_BUILDUP, 2);
        en_test_arr_kind(SEC_BREAKDOWN, 3);
        buildup_start(piece, 0);
        for (kind = 0; kind < 2; kind++) {
            CHECK(detour_by(kind, 2 + kind), "%s, the second buildup and the third breakdown chosen: a %s by pattern %d", name,
                  EN_SEC_NAME[en_section], en_test_arr_now());
            for (t = 0; t < 4; t++)
                bar();
        }

        /* with none chosen a tap draws: over 96 songs each of the preset's buildups and each of its breakdowns comes */
        en_test_arr(0);
        for (seed = 0; seed < 96; seed++) {
            buildup_start(piece, seed);
            for (kind = 0; kind < 2; kind++) {
                const int now = en_test_arr_now();
                if (en_section == SEC_BUILDUP + kind && now >= 1 && now <= ARR_N)
                    drawn[kind][now]++;
                else
                    CHECK(0, "%s's song %d: a %s by pattern %d where its %s should play", name, seed, EN_SEC_NAME[en_section], now,
                          EN_SEC_NAME[SEC_BUILDUP + kind]);
                for (t = 0; t < 4; t++)
                    bar();
            }
        }
        for (kind = 0; kind < 2; kind++) {
            int all = 1;
            for (a = 1; a <= ARR_N; a++)
                all &= drawn[kind][a] > 0;
            CHECK(all, "a tap in 96 %s songs drew its %ss %d %d %d %d %d %d %d %d %d %d %d %d times, the first to the twelfth", name,
                  EN_SEC_NAME[SEC_BUILDUP + kind], drawn[kind][1], drawn[kind][2], drawn[kind][3], drawn[kind][4], drawn[kind][5],
                  drawn[kind][6], drawn[kind][7], drawn[kind][8], drawn[kind][9], drawn[kind][10], drawn[kind][11], drawn[kind][12]);
        }

        /* no hole: none of a preset's twelve is over 2 dB under the quietest of the four of its kind the preset had,
         * on the engine's own tempo, out of song 0's VERSE: a buildup's four bars, a breakdown's eight */
        {
            float level[2][ARR_N + 1], least[2] = {1e9f, 1e9f};
            for (a = 1; a <= ARR_N; a++) {
                verse_start(piece);
                en_test_detour(a);
                en_detour();
                gtr_mean(1, 0.0f);
                for (kind = 0; kind < 2; kind++) {
                    const int there = detour_by(kind, a);
                    gtr_mean(kind ? 8 : 4, 0.0f);
                    level[kind][a] = there ? loud : 0.0f;
                    if (a <= DET_FIRST && level[kind][a] < least[kind])
                        least[kind] = level[kind][a];
                }
            }
            for (kind = 0; kind < 2; kind++) {
                CHECK(least[kind] > HEARD_RMS, "the quietest of %s's first four %ss is at %.1f dB: one of them did not play, or "
                      "nothing sounds", name, EN_SEC_NAME[SEC_BUILDUP + kind], 20.0 * log10((double)least[kind] + 1e-12));
                for (a = 1; a <= ARR_N; a++) {
                    const float under = 20.0f * log10f(least[kind] / (level[kind][a] > 0.0f ? level[kind][a] : 1e-9f));
                    printf("  %s's %s %d: %.1f dB\n", name, EN_SEC_NAME[SEC_BUILDUP + kind], a, 20.0 * log10((double)level[kind][a] + 1e-12));
                    CHECK(under <= 2.0f, "%s's %s %d is %.1f dB under the quietest of its first four (%.1f dB)", name,
                          EN_SEC_NAME[SEC_BUILDUP + kind], a, (double)under, 20.0 * log10((double)least[kind] + 1e-12));
                }
            }
        }
    }
    en_test_arr(chosen);
}

static void line_heard(float *mid, float *top, float *same, float *under, int from);
static float line_loud; /* the root mean square of what line_heard() read */

/* song 0 of a preset from PLAY with its a-th INTRO, the sections after it by the arrangements the song draws; with
 * `alone` the guitars alone, without the reverb, the echo and Kvlt */
static void intro_song(int piece, int a, int alone)
{
    static const int off[8] = {P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_SHRIEK, P_REVERB, P_ECHO, P_KVLT};
    int k;
    en_test_arr(0);
    en_test_arr_kind(SEC_INTRO, a);
    en_init();
    en_seed(0u);
    preset(piece);
    for (k = 0; alone && k < 8; k++)
        en_set(off[k], 0);
    en_play(1);
}

/* the guitars alone over the first two bars of song 0 with a preset's a-th INTRO: their wave repeats by under `most`
 * (line_heard(): one line of the oscillators repeats, chords do not) */
static void intro_guitars_repeat_under(int piece, int a, float most)
{
    float mid, top, same;
    intro_song(piece, a, 1);
    line_heard(&mid, &top, &same, NULL, 0);
    CHECK(en_section == SEC_INTRO && en_test_arr_now() == a && line_loud > HEARD_RMS && same < most,
          "the guitars alone in %s's INTRO %d, in %s, at %.1f dB: their wave repeats by %.2f, and by under %.2f is asked",
          en_piece_name(piece), a, EN_SEC_NAME[en_section], 20.0 * log10((double)line_loud + 1e-12), (double)same, (double)most);
    printf("  %s's INTRO %d, the guitars alone: their wave repeats by %.2f\n", en_piece_name(piece), a, (double)same);
}

/* The INTROs. A preset has twelve (arrangements_test() holds
 * the twelve); a song draws one of them */
static void intros_test(void)
{
    int piece, seed, a, b, t;

    /* A new song opens with one of its preset's INTROs: over 96 songs each of them is drawn */
    en_test_arr(0);
    for (piece = 0; piece < EN_NPIECES; piece++) {
        int drawn[ARR_N + 1] = {0}, all = 1;
        for (seed = 0; seed < 96; seed++) {
            int now;
            song_start(piece, seed);
            now = en_test_arr_now();
            if (en_section != SEC_INTRO || now < 1 || now > ARR_N) {
                CHECK(0, "%s's song %d opens in %s by INTRO %d of %d", en_piece_name(piece), seed, EN_SEC_NAME[en_section], now, ARR_N);
                break;
            }
            drawn[now]++;
        }
        for (a = 1; a <= ARR_N; a++)
            all &= drawn[a] > 0;
        CHECK(all, "96 %s songs drew their INTROs %d %d %d %d %d %d %d %d %d %d %d %d times, the first to the twelfth",
              en_piece_name(piece), drawn[1], drawn[2], drawn[3], drawn[4], drawn[5], drawn[6], drawn[7], drawn[8], drawn[9],
              drawn[10], drawn[11], drawn[12]);
    }

    /* The choice the tests and the renders make chooses the INTRO of that number too */
    for (piece = 0; piece < EN_NPIECES; piece++)
        for (a = 1; a <= ARR_N; a++) {
            en_test_arr(a);
            song_start(piece, 0);
            CHECK(en_section == SEC_INTRO && en_test_arr_now() == a, "arrangement %d chosen: %s's song 0 opens in %s by INTRO %d, "
                  "not %d", a, en_piece_name(piece), EN_SEC_NAME[en_section], en_test_arr_now(), a);
        }
    /* and the INTRO's alone, as a song draws it: the third, and every section after it by the arrangement the song
     * drew for it */
    for (seed = 0; seed < 4; seed++) {
        int drew[11], n;
        for (t = 0; t < 2; t++) {
            en_test_arr(0);
            en_test_arr_kind(SEC_INTRO, t ? 3 : 0);
            song_start(SUB_RAW, seed);
            CHECK(!t || en_test_arr_now() == 3, "the third INTRO chosen: Raw's song %d opens by INTRO %d", seed, en_test_arr_now());
            for (n = 0; n < 11; n++) {
                next_section();
                if (!t)
                    drew[n] = en_test_arr_now();
                else
                    CHECK(en_test_arr_now() == drew[n], "the third INTRO chosen: %d sections after it Raw's song %d plays a %s by "
                          "arrangement %d, and by %d with none chosen", n + 1, seed, EN_SEC_NAME[en_section], en_test_arr_now(), drew[n]);
            }
        }
    }

    /* Each INTRO of a preset differs from its others in the bars the guitars, the keys or the drums play in, in the
     * guitars' role, in what the keys play or in the drums' way in. And none is over 2 dB
     * under the quietest of the six the preset had: its four bars in song 0, as the preset has them */
    for (piece = 0; piece < EN_NPIECES; piece++) {
        const int n = en_test_arr_count(piece, SEC_INTRO);
        float level[ARR_N + 1], least = 1e9f;
        for (a = 1; a <= n; a++) {
            CHECK(en_test_arr_same(piece, SEC_INTRO, a, a), "%s's INTRO %d is not told the same as itself", en_piece_name(piece), a);
            for (b = a + 1; b <= n; b++)
                CHECK(!en_test_arr_same(piece, SEC_INTRO, a, b), "%s's INTROs %d and %d have the same layers in each bar, the same "
                      "role for the guitars, the same keys and the same drums", en_piece_name(piece), a, b);
        }
        for (a = 1; a <= n; a++) {
            int opens_by;
            intro_song(piece, a, 0);
            opens_by = en_test_arr_now();
            gtr_mean(4, 0.0f);
            level[a] = 20.0f * log10f(loud + 1e-9f);
            if (a <= INTROS_FIRST && level[a] < least)
                least = level[a];
            CHECK(opens_by == a && loud > HEARD_RMS && (a <= INTROS_FIRST || level[a] >= least - 2.0f), "%s's INTRO %d, "
                  "with song 0 opening by INTRO %d, is at %.1f dB, and the quietest of its first six at %.1f",
                  en_piece_name(piece), a, opens_by, (double)level[a], (double)least);
        }
    }

    /* A guitar of Raw's that plays its riff with no band under it is heard as a guitar, as the lead that opens
     * song 0 is (lead_test): it is a recorded string, and it distorts as two strings do. The first, the second and
     * the fourth INTRO open with one guitar and no band (on one string of three oscillators the three read as a
     * synthesizer; the string under the note had 0.0084, 0.0029 and 0.0061 of the note's power); the
     * tenth has one on a tremolo line over a toll, the twelfth one on a pedal riff: the guitars alone, over the first
     * two bars. On two strings the oscillators had 0.30 to 0.33 of their power from 300 to 800 Hz and 0.05 over
     * 3150 Hz; their wave did not repeat (0.40 to 0.44), and the recorded strings' is not held to */
    for (t = 0; t < 5; t++) {
        static const int lone[5] = {1, 2, 4, 10, 12};
        float mid, top, same, under;
        a = lone[t];
        intro_song(SUB_RAW, a, 1);
        line_heard(&mid, &top, &same, &under, 44);
        CHECK(en_section == SEC_INTRO && en_test_arr_now() == a && mid < 0.20f && top > 0.12f && under > 0.05f,
              "the guitars alone in Raw's INTRO %d, in %s: %.2f of their power from 300 to 800 Hz, %.2f over 3150 Hz, their wave "
              "repeats by %.2f, and the string a fourth under the note has %.4f of the note's power", a, EN_SEC_NAME[en_section],
              (double)mid, (double)top, (double)same, (double)under);
        printf("  Raw's INTRO %d, the guitars alone: %.2f, %.2f, %.2f and %.4f\n", a, (double)mid, (double)top, (double)same,
               (double)under);
    }
    /* And Cosmic's seventh, whose first two bars are one guitar on a tremolo riff with no band under it: a recorded
     * string too. lead_test reads Cosmic's lead alone, an octave over this riff, and its limits are the lead's: one
     * guitar on the riff alone (the sixth INTRO's first two bars) read 0.42, 0.09 and 0.75 on the oscillators
     * (0909a20) and reads 0.05, 0.28 and 0.47 on the recorded string, and this one is held between the two */
    {
        float mid, top, same;
        intro_song(SUB_COSMIC, 7, 1);
        line_heard(&mid, &top, &same, NULL, 0);
        CHECK(en_section == SEC_INTRO && en_test_arr_now() == 7 && mid < 0.20f && top > 0.18f && same < 0.60f,
              "the one guitar of Cosmic's INTRO 7, in %s: %.2f of its power from 300 to 800 Hz, %.2f over 3150 Hz, its wave "
              "repeats by %.2f", EN_SEC_NAME[en_section], (double)mid, (double)top, (double)same);
        printf("  Cosmic's INTRO 7, the one guitar: %.2f, %.2f and %.2f\n", (double)mid, (double)top, (double)same);
    }
    /* Cradle's distorted guitars are the three oscillators still, so no new INTRO of it has them on one line where
     * no drum plays: one line of them alone is the steady tone that reads as a synth. The ninth is the one where
     * they play two bars with no drum, over the keys' chord and the bass, and what they play there is chords, struck
     * and muted. Read here with the guitars alone, over those two bars: their wave repeats by 0.54, where a slow
     * tremolo line written first for such bars repeated by 0.85 */
    intro_guitars_repeat_under(SUB_CRADLE, 9, 0.70f);
    /* Gaze's distorted guitars are the oscillators too. Its wall is three notes on each guitar, and its tremolo has
     * the right guitar on one line, a note doubled under one a fifth or so over it: that line repeats by 0.74 to 0.80
     * (0.80 in the sixth INTRO's first two bars, where no drum plays), the wall's chords by 0.35 to 0.49. The new
     * INTROs whose guitars have no drum under their first two bars (the seventh and the twelfth), or one stroke of a
     * toll (the eleventh), play the wall's chords there. Read with the guitars alone, the right channel, where the
     * twelfth's one guitar is too */
    for (t = 0; t < 3; t++) {
        static const int bare[3] = {7, 11, 12};
        intro_guitars_repeat_under(SUB_GAZE, bare[t], 0.60f);
    }
    /* Hellenic's distorted guitars are the oscillators too, each on a note, its fifth and its octave. Struck, muted or
     * in tremolo they are chords, and repeat by 0.37 to 0.52; a chord they hold repeats by 0.72 to 0.84, and the lead
     * of the sixth INTRO, alone over the keys, by 0.89. The new INTROs whose guitars play from the first bar with no
     * drum under them (the eighth and the ninth), or one stroke of a toll a bar (the seventh), strike, mute or pick
     * their chords there. The twelfth has the two guitars in thirds, one line each, over half time: they strike the
     * chord on one and on three (0.69), where a run of eighths with no chord in it, written first, repeated by 0.83.
     * It is held under the least a held chord read */
    for (t = 0; t < 4; t++) {
        static const int exposed[4] = {7, 8, 9, 12};
        intro_guitars_repeat_under(SUB_HELLENIC, exposed[t], exposed[t] == 12 ? 0.72f : 0.60f);
    }
    /* Lover's distorted guitars are the oscillators too, on Hellenic's voicing, and nothing in Lover may sound like a
     * synthesizer, as one line of them does: the lead that opens the sixth INTRO alone repeats by 0.93 and 0.94 in
     * songs 0 to 3. The new INTROs whose guitars play from the first bar with no drum under them (the eighth, a muted
     * chug) or over a slow stomp, two strokes of the drums a bar (the tenth, power chords) are held under 0.70 there:
     * they repeat by 0.38 to 0.51 in those four songs, the eighth written as the lead alone by 0.88, and the tenth
     * with the right guitar an octave over the left by 0.83. The measure does not tell every chord of this voicing
     * from a line: one that rings on D, E or F is, to it, one pitch an octave under the chord's root with its second,
     * third and fourth harmonics, which it finds from 70 Hz up (the eighth's last two bars repeat by 0.79 in song 1).
     * So it is read where song 0 is on its key's chord */
    intro_guitars_repeat_under(SUB_DSBM, 8, 0.70f);
    intro_guitars_repeat_under(SUB_DSBM, 10, 0.70f);
    /* An INTRO with no guitar and no line for the keys has the song's chords all the same. Lover's eleventh, the piano
     * alone, is in each bar on the chord the same song has there with its twelfth, over eight songs, and they are not
     * all the key's own chord: it was that for four bars while a bar's chord was read from a riff or a line that plays */
    {
        int moved = 0;
        for (seed = 0; seed < 8; seed++) {
            int root[2][4];
            for (t = 0; t < 2; t++) {
                en_test_arr(0);
                en_test_arr_kind(SEC_INTRO, 11 + t);
                song_start(SUB_DSBM, seed);
                for (b = 0; b < 4; b++) {
                    root[t][b] = en_chord_root;
                    moved += !t && root[t][b] != root[t][0];
                    bar();
                }
            }
            CHECK(!memcmp(root[0], root[1], sizeof root[0]), "Lover's song %d: the bars of its eleventh INTRO are on the chords "
                  "%d %d %d %d, and those of its twelfth on %d %d %d %d", seed, root[0][0], root[0][1], root[0][2], root[0][3],
                  root[1][0], root[1][1], root[1][2], root[1][3]);
        }
        CHECK(moved > 0, "Lover's eleventh INTRO stays on one chord in every bar of eight songs");
    }
    en_test_arr(chosen);
}

/* the band's power on each pitch class over `n` fifths of a second from now */
static void band_pcs(float pw[12], int n)
{
    int pc;
    for (pc = 0; pc < 12; pc++)
        pw[pc] = 0.0f;
    while (n-- > 0) {
        hear();
        for (pc = 0; pc < 12; pc++)
            pw[pc] += pc_power(heard, HEARD_N, pc);
    }
}
/* how many pitch classes are louder than pc */
static int pc_rank(const float pw[12], int pc)
{
    int k, r = 0;
    for (k = 0; k < 12; k++)
        r += pw[k] > pw[pc];
    return r;
}

/* the synth's chord as intervals above its root: bit n is a tone n semitones up */
static uint32_t chord_rel(void)
{
    uint32_t m = 0u;
    int i;
    for (i = 0; i < EN_NSYN; i++)
        m |= 1u << (en_chord[i] + 12 - en_chord_root) % 12;
    return m;
}

/* a white key down and up within a sixteenth, by MIDI clock (0: a sixteenth with no key) */
static void tap_key(int note)
{
    en_key(note, 1);
    step();
    en_key(note, 0);
}

/* The chord keys: a white key moves the whole band to the chord of the scale
 * degree of its place, F I to E VII in any octave, at the press; the player's voice is gone */
static void chord_keys_test(void)
{
    /* Cosmic's C# Phrygian: C# D E F# G# A B */
    static const int WHITE[8] = {53, 55, 57, 59, 60, 62, 64, 65}, ROOT[8] = {1, 2, 4, 6, 8, 9, 11, 1};
    int k;

    song_start(SUB_COSMIC, 0);
    next_section();
    for (k = 0; k < 8; k++) {
        en_key(WHITE[k], 1);
        step();
        CHECK(en_chord_root == ROOT[k] && en_live_pc == ROOT[k], "Cosmic, the white key of note %d down: "
              "the chord's root %u, the badge's %u, not %d", WHITE[k], en_chord_root, en_live_pc, ROOT[k]);
        en_key(WHITE[k], 0);
        step();
    }

    /* A black key moves nothing and is no key down: with F#3 held, A3's chord is still held three bar lines after A3
     * was let go, and F#3 let go gives nothing back; A#3 does (at first, a whole bar with no white key
     * down gave the harmony back) */
    en_key(57, 1);
    step();
    en_key(54, 1);
    step();
    CHECK(en_chord_root == 4 && en_live_pc == 4, "A3, then the black key F#3: the chord's root %u, the badge's %u, not E's 4",
          en_chord_root, en_live_pc);
    en_key(57, 0);
    bar();
    bar();
    bar();
    en_key(54, 0);
    step();
    CHECK(en_live_pc == 4 && en_chord_root == 4, "A3 let go, F#3 down for three bar lines, then let go: the badge's %u, the "
          "chord's root %u, not E's 4", en_live_pc, en_chord_root);
    tap_key(58);
    CHECK(en_live_pc == 0xFFu, "A#3 after it: the badge's %u, the song's harmony is not back", en_live_pc);

    /* Stopped, a key sounds nothing and the band keeps no chord, in every preset */
    for (k = 0; k < EN_NPIECES; k++) {
        stopped_dry(k);
        hear();
        en_key(60, 1);
        hear();
        hear();
        CHECK(heard_rms() < 1e-4f && en_live_pc == 0xFFu, "%s, stopped, C4 down: sounds at %g, the badge's %u", en_piece_name(k),
              (double)heard_rms(), en_live_pc);
        en_key(60, 0);
    }

    /* The chord stays while its key is down and after it is let go, four bars on; A#3 gives the song's own harmony
     * back, which moves within the next four bars (at first, the harmony was back at the bar line after a
     * whole bar with no key down). In C# Phrygian G is II, D */
    song_start(SUB_COSMIC, 0);
    next_section();
    en_key(67, 1);
    for (k = 0; k < 4; k++) {
        bar();
        CHECK(en_live_pc == 2 && en_chord_root == 2, "G4 held, bar %d: the badge's %u, the chord's root %u", k + 1, en_live_pc,
              en_chord_root);
    }
    en_key(67, 0);
    for (k = 0; k < 4; k++) {
        bar();
        CHECK(en_live_pc == 2 && en_chord_root == 2, "G4 let go, bar %d after: the badge's %u, the chord's root %u", k + 1,
              en_live_pc, en_chord_root);
    }
    tap_key(58);
    {
        int moved = 0;
        for (k = 0; k < 4; k++) {
            bar();
            moved += en_chord_root != 2;
            CHECK(en_live_pc == 0xFFu, "A#3 tapped, %d bars on: the badge's %u", k + 1, en_live_pc);
        }
        CHECK(moved > 0, "A#3 tapped: the chord's root is D in each of the four bars after it");
    }

    /* The last key pressed holds the chord; let go over a key that is still down, the chord goes back to that
     * key's: C is V, G#; E is VII, B */
    en_key(60, 1);
    en_key(64, 1);
    step();
    CHECK(en_chord_root == 11, "C4 then E4 down: the chord's root %u, not B's 11", en_chord_root);
    en_key(64, 0);
    step();
    CHECK(en_chord_root == 8, "E4 let go over C4: the chord's root %u, not G#'s 8", en_chord_root);
    en_key(60, 0);
    step();
    CHECK(en_live_pc == 8, "both let go: the badge's %u, not G#'s 8", en_live_pc);

    /* The same key pressed again strikes its chord again and gives nothing back: a key pressed in each bar keeps the
     * band on its chord (G is II, D) */
    en_key(67, 1);
    step();
    en_key(67, 0);
    for (k = 0; k < 3; k++) {
        bar();
        en_key(67, 1);
        step();
        CHECK(en_live_pc == 2 && en_chord_root == 2, "G4 pressed again, bar %d: the badge's %u, the chord's root %u", k + 1,
              en_live_pc, en_chord_root);
        en_key(67, 0);
    }

    /* A key's own note does not go to MIDI out, and the band's synth that moves to its chord leaves no note hanging:
     * in Cosmic's VERSE, where the synth's lead is sent on channel 2, with E7 (VII, B) pressed and let go each other
     * sixteenth no note-on comes for E7, which the band's synth never plays, and no note-off for a note that was not on */
    synth_midi_reset();
    verse_start(SUB_COSMIC);
    for (k = 0; k < 8; k++) {
        en_key(100, 1);
        step();
        CHECK(owed[100] == 0 && en_live_pc == 11, "the key of note 100 down, sixteenth %d: %d of its note-ons went to MIDI out, "
              "the badge's %u, not B's 11", k, owed[100], en_live_pc);
        en_key(100, 0);
        step();
    }
    bar();
    CHECK(note_ons > 0 && stray == 0, "keys played in Cosmic's VERSE: %d note-ons of the band's synth, %d note-offs for no note",
          note_ons, stray);

    /* A stop drops the chord, and MIDI continue goes on in the song's own harmony */
    song_start(SUB_COSMIC, 0);
    next_section();
    en_key(67, 1);
    bar();
    en_key(67, 0);
    step();
    en_clock(EN_CLK_STOP);
    en_render(buf, 2, 2048);
    CHECK(!en_playing && en_live_pc == 0xFFu, "a MIDI stop under a chord the keys held: playing %u, the badge's %u", en_playing,
          en_live_pc);
    en_clock(EN_CLK_CONTINUE);
    bar();
    CHECK(en_playing && en_live_pc == 0xFFu, "MIDI continue after it: playing %u, the badge's %u", en_playing, en_live_pc);
    en_key(67, 1); /* a key held through a stop holds no chord, and the badge shows none */
    step();
    en_clock(EN_CLK_STOP);
    en_render(buf, 2, 2048);
    CHECK(!en_playing && en_live_pc == 0xFFu, "G4 held through a MIDI stop: playing %u, the badge's %u", en_playing, en_live_pc);
    en_key(67, 0);

    /* PLAY twice starts in the song's own harmony; EDIT's new song keeps the chord of a key still down; and the next
     * key takes the chord: D is VI, A */
    for (k = 0; k < 2; k++) {
        song_start(SUB_COSMIC, 0);
        next_section();
        en_key(67, 1);
        bar();
        if (k) {
            en_regrow();
        } else {
            en_play(0);
            en_render(buf, 2, 2048);
            en_play(1);
        }
        bar();
        CHECK(k ? en_live_pc == 2 && en_chord_root == 2 : en_live_pc == 0xFFu, "G4 held through %s: the badge's %u, the chord's root %u",
              k ? "a new song" : "PLAY twice", en_live_pc, en_chord_root);
        en_key(67, 0);
        step();
        en_key(62, 1);
        step();
        CHECK(en_live_pc == 9 && en_chord_root == 9, "D4 after %s: the badge's %u, the chord's root %u", k ? "a new song" : "PLAY twice",
              en_live_pc, en_chord_root);
        en_key(62, 0);
    }

    /* PRESETS: the chord held keeps its degree through the passage. D is VI: C in Raw's E Aeolian, F in Lover's A
     * Aeolian */
    song_start(SUB_RAW, 0);
    next_section();
    en_key(62, 1);
    step();
    CHECK(en_live_pc == 0 && en_chord_root == 0, "D4 in Raw: the badge's %u, the chord's root %u, not C's 0", en_live_pc, en_chord_root);
    preset(SUB_DSBM);
    for (k = 0; k < 18; k++)
        bar();
    CHECK(band(SUB_DSBM) && en_live_pc == 5 && en_chord_root == 5, "D4 held through the passage from Raw to Lover: the badge's %u, "
          "the chord's root %u, not F's 5", en_live_pc, en_chord_root);
    en_key(62, 0);

    /* REC holds the song, and the chord with it, and the chord stays once the song goes on (at first, the
     * whole bar with no key down was counted from there) */
    song_start(SUB_COSMIC, 0);
    next_section();
    en_key(67, 1);
    step();
    en_key(67, 0);
    en_freeze(1);
    for (k = 0; k < 4; k++)
        bar();
    CHECK(en_frozen && en_live_pc == 2 && en_chord_root == 2, "a chord held under REC, four bars on: frozen %u, the badge's %u, the "
          "chord's root %u", en_frozen, en_live_pc, en_chord_root);
    en_key(62, 1); /* and a key played under REC takes the chord, which stays when it is let go */
    step();
    en_key(62, 0);
    for (k = 0; k < 3; k++)
        bar();
    CHECK(en_live_pc == 9 && en_chord_root == 9, "D4 played under REC, three bars on: the badge's %u, the chord's root %u", en_live_pc,
          en_chord_root);
    en_freeze(0);
    bar();
    CHECK(en_live_pc == 9, "the bar after REC lets the song go on: the badge's %u", en_live_pc);
    for (k = 0; k < 3; k++)
        bar();
    CHECK(en_live_pc == 9 && en_chord_root == 9, "and three bars after that one: the badge's %u, the chord's root %u", en_live_pc,
          en_chord_root);

    /* What a white key does is heard over the band, by any arrangement (the earlier checks of the player's note heard over
     * each preset's VERSE and over Raw's DRIFT, read here for the chord): in song 0's VERSE by the arrangement the run
     * chooses, after the INTRO song 0 drew among six, with Kvlt and Shriek at 0 (the tape's wow moves a pitch, and a
     * voice of breath has power at every pitch), a white key pressed at a bar line gives the band half again the power
     * on its chord's root, or more, over the second from 0.2 s after the press, against the same second with no key
     * down. Each preset on a degree whose root its VERSE does not stress there: Raw VII, Cosmic II, Cradle VII, Gaze
     * III, Hellenic II, Lover IV; and Raw's DRIFT, the band's one guitar on the left, on VII. Over the thirteen runs
     * (the draw and each number) the least read is 1.9 times, in Raw's DRIFT; the root is not always among the loudest
     * pitch classes, as the guitars' distortion and a lead's line put power on others (Cradle's is fifth in one) */
    {
        static const int KEY[EN_NPIECES + 1] = {64, 67, 64, 69, 67, 71, 64};
        int p, pass;
        intro_of_six();
        for (p = 0; p <= EN_NPIECES; p++) {
            const int piece = p < EN_NPIECES ? p : SUB_RAW, drift = p == EN_NPIECES;
            float pw[2][12];
            int r = 0, sec_in = 0;
            for (pass = 0; pass < 2; pass++) {
                verse_start(piece);
                en_set(P_KVLT, 0);
                en_set(P_SHRIEK, 0);
                for (k = 0; drift && k < 12 && en_section != SEC_DRIFT; k++) {
                    en_next();
                    gtr_mean(1, 0.0f);
                }
                sec_in = en_section;
                if (pass)
                    en_key(KEY[p], 1);
                hear();
                if (pass)
                    r = en_live_pc;
                band_pcs(pw[pass], 5);
                if (pass)
                    en_key(KEY[p], 0);
            }
            r %= 12;
            printf("  %s's %s with the key of note %d: its chord's root %d is the band's pitch class %d by loudness, at %.1f times "
                   "its power with no key down\n", en_piece_name(piece), EN_SEC_NAME[sec_in], KEY[p], r, pc_rank(pw[1], r) + 1,
                   (double)(pw[1][r] / (pw[0][r] + 1e-12f)));
            CHECK(sec_in == (drift ? SEC_DRIFT : SEC_VERSE) && pw[1][r] >= 1.5f * pw[0][r],
                  "%s's %s with the key of note %d down: its chord's root %d is the band's pitch class %d by loudness, at %.1f times "
                  "its power with no key down", en_piece_name(piece), EN_SEC_NAME[sec_in], KEY[p], r, pc_rank(pw[1], r) + 1,
                  (double)(pw[1][r] / (pw[0][r] + 1e-12f)));
        }
        en_test_arr(chosen);
    }

    /* Once A#3 gives the harmony back, the song sounds as it does with no key touched: a key tapped in a VERSE's first
     * bar holds its chord, A#3 tapped just after the second bar line gives it back, and from the fourth bar after the
     * tap to the seventh each bar is within 1 dB of that bar of the same song left alone, in every preset by any
     * arrangement (the earlier check that the band has its lead back after a tap, read here for the chord; at first,
     * the chord let itself go after a whole bar with no key down, and bars 3 to 6 were read). With Shriek and
     * Fills at 0: the song draws its screams and its fills at random, and a key pressed moves the draws */
    {
        static const int KEY[EN_NPIECES] = {64, 67, 64, 69, 67, 71};
        int p, pass;
        for (p = 0; p < EN_NPIECES; p++) {
            float bars[2][4];
            int took = 0;
            for (pass = 0; pass < 2; pass++) {
                verse_start(p);
                en_set(P_SHRIEK, 0);
                en_set(P_DFILL, 0);
                if (pass) {
                    en_key(KEY[p], 1);
                    gtr_mean(0, 0.2f);
                    took = en_live_pc;
                    en_key(KEY[p], 0);
                }
                gtr_mean(2, 0.0f);
                en_key(pass ? 58 : 0, 1);
                en_key(pass ? 58 : 0, 0);
                gtr_mean(1, 0.0f);
                for (k = 0; k < 4; k++) {
                    gtr_mean(1, 0.0f);
                    bars[pass][k] = loud;
                }
            }
            CHECK(took < 12 && en_live_pc == 0xFFu, "%s: the tapped key's chord on %d, and %u after A#3", en_piece_name(p), took,
                  en_live_pc);
            for (k = 0; k < 4; k++)
                CHECK(bars[0][k] > HEARD_RMS && fabsf(20.0f * log10f(bars[1][k] / bars[0][k])) < 1.0f, "%s, bar %d after a key "
                      "was tapped and A#3 after it: at %.1f dB, %.1f in the song left alone", en_piece_name(p), k + 4,
                      (double)(20.0f * log10f(bars[1][k])), (double)(20.0f * log10f(bars[0][k])));
        }
    }

    /* And through each break in the song's flow that keeps the keys' chord (the earlier check of the player's note held
     * through them, by each arrangement, read here for the chord): a white key held from the VERSE on, its chord's root
     * is one of the band's three loudest pitch classes over the second after a new song begins (EDIT's, in its INTRO),
     * after the passage to Lover, in a buildup and in a breakdown, and from 0.2 s after the key is pressed under REC;
     * and the band sounds there. With Drums at 0, a kit's toms and kick have power at pitches too, and under REC with
     * Reverb and Echo at 0, which REC holds on the chord from before the key. PLAY twice is no break of that kind: it
     * drops the chord (above). Read with the key alone: a key pressed moves the song's draws, so the song after a
     * break is not the one left alone. Raw's second INTRO is one guitar's lament on the chord's sixth and seventh, and
     * its sixth one guitar's lead alone for two bars, neither with a bass: a new Raw song is read with the first INTRO
     * when either is chosen, or none (the draw after the key may bring either) */
    {
        static const struct { const char *what; int piece, key; } AT[8] = {
            {"a new song", SUB_RAW, 64}, {"a new song", SUB_COSMIC, 67}, {"the passage to Lover", SUB_RAW, 64},
            {"a buildup", SUB_RAW, 64}, {"a buildup", SUB_COSMIC, 67}, {"a breakdown", SUB_COSMIC, 67}, {"REC", SUB_RAW, 64},
            {"REC", SUB_HELLENIC, 67}};
        for (k = 0; k < 8; k++) {
            float pw[12];
            int there, r;
            en_test_arr(chosen);
            if (k == 0 && (chosen == 0 || chosen == 2 || chosen == 6))
                en_test_arr_kind(SEC_INTRO, 1);
            verse_start(AT[k].piece);
            en_set(P_KVLT, 0);
            en_set(P_SHRIEK, 0);
            en_set(P_DRUMS, 0);
            if (k >= 6) {
                en_set(P_REVERB, 0);
                en_set(P_ECHO, 0);
                en_freeze(1);
                gtr_mean(1, 0.0f);
            }
            en_key(AT[k].key, 1);
            if (k < 2) {
                en_regrow();
            } else if (k == 2) {
                preset(SUB_DSBM);
                en_set(P_KVLT, 0);
                en_set(P_SHRIEK, 0);
                en_set(P_DRUMS, 0);
                gtr_mean(17, 0.0f);
            } else if (k < 6) {
                en_detour();
                gtr_mean(k == 5 ? 5 : 1, 0.0f);
            }
            if (k < 6)
                gtr_mean(1, 0.0f);
            else
                hear();
            there = k < 2 ? en_playing && en_section == SEC_INTRO : k == 2 ? band(SUB_DSBM) :
                    k < 5 ? en_section == SEC_BUILDUP : k == 5 ? en_section == SEC_BREAKDOWN : en_frozen;
            r = en_live_pc % 12;
            band_pcs(pw, 5);
            printf("  %s, the key of note %d held through %s: its chord's root %d is the band's pitch class %d by loudness, "
                   "at %.1f dB\n", en_piece_name(AT[k].piece), AT[k].key, AT[k].what, r, pc_rank(pw, r) + 1,
                   20.0 * log10((double)heard_rms() + 1e-12));
            CHECK(there && en_live_pc < 12 && pc_rank(pw, r) <= 2 && heard_rms() > HEARD_RMS, "%s, the key of note %d held "
                  "through %s: there %d, the badge's %u, the root's place among the band's pitch classes %d, at %.1f dB",
                  en_piece_name(AT[k].piece), AT[k].key, AT[k].what, there, en_live_pc, pc_rank(pw, r) + 1,
                  20.0 * log10((double)heard_rms() + 1e-12));
            en_key(AT[k].key, 0);
            en_freeze(0);
        }
        en_test_arr(chosen);
    }
}

/* A white key's chord stays: after
 * the press the band holds it through bar lines, sections and detours, until another white key or A#3 (note 58),
 * which gives the harmony back to the song at once; a new song and PLAY's stop end it too */
static void key_held_test(void)
{
    /* A key tapped in the VERSE's first bar still gives the band's chord sixteen bars later, past the VERSE's end:
     * the chord's root is the degree's, it is among the band's three loudest pitch classes, and the tones of the held
     * chord that the song's own chord at that bar (the same song left alone) has not have more power than the song's
     * that the held chord has not. Not that the loudest is a tone of the chord: a riff on the held degree still has
     * its passing notes (Gaze's CHORUS puts D# over C# minor, Cradle's C# over F# minor). Song 0's own chord there is
     * on IV in Raw and Cosmic, VI in Cradle, V in Gaze and Lover, II in Hellenic, and each preset's key is a degree
     * whose chord shares one tone with it or none: VII, V, VII, VI, III and IV. Kvlt and Shriek at 0, as in the check
     * above, and Drums at 0, as in the breaks' check (Gaze's kit has D and D# loudest); read over 0.6 s from the
     * sixteenth bar line */
    static const int KEY[EN_NPIECES] = {64, 60, 64, 62, 69, 71};
    int p, pass, k;
    for (p = 0; p < EN_NPIECES; p++) {
        float pw[12], on_held = 0.0f, on_own = 0.0f;
        int own = 0, held = 0, form = 0, pc;
        uint32_t tones[2] = {0u, 0u};
        for (pass = 0; pass < 2; pass++) {
            verse_start(p);
            en_set(P_KVLT, 0);
            en_set(P_SHRIEK, 0);
            en_set(P_DRUMS, 0);
            form = en_form_pos;
            en_key(pass ? KEY[p] : 0, 1);
            en_render(buf, 16, 2048);
            en_key(pass ? KEY[p] : 0, 0);
            held = en_live_pc;
            gtr_mean(16, 0.0f);
            if (!pass)
                own = en_chord_root;
            for (k = 0; k < EN_NSYN; k++)
                tones[pass] |= 1u << en_chord[k] % 12;
        }
        held %= 12; /* 0xFF: none, and the check below says so */
        band_pcs(pw, 3);
        for (pc = 0; pc < 12; pc++) {
            on_held += (float)((tones[1] & ~tones[0]) >> pc & 1u) * pw[pc];
            on_own += (float)((tones[0] & ~tones[1]) >> pc & 1u) * pw[pc];
        }
        printf("  %s, the key of note %d tapped in the VERSE, sixteen bars on in %s: the chord's root %u, its place among the "
               "band's pitch classes %d; the song's own chord on %d, the held chord's own tones at %.1f times its own's\n",
               en_piece_name(p), KEY[p], EN_SEC_NAME[en_section], en_chord_root, pc_rank(pw, en_chord_root) + 1, own,
               (double)(on_held / (on_own + 1e-12f)));
        CHECK(en_live_pc < 12 && en_live_pc == held && en_chord_root == held && en_form_pos != form && pc_rank(pw, held) <= 2 &&
                  (tones[0] == tones[1] || on_held > on_own),
              "%s, the key of note %d tapped in the VERSE, sixteen bars on in %s (slot %u, the VERSE's %d): the badge's %u, the "
              "chord's root %u, not %d; that root's place among the band's pitch classes %d; the held chord's %03x and the "
              "song's own %03x, the tones of the one alone at %.2f times the power of the other's", en_piece_name(p), KEY[p],
              EN_SEC_NAME[en_section], en_form_pos, form, en_live_pc, en_chord_root, held, pc_rank(pw, held) + 1,
              tones[1], tones[0], (double)(on_held / (on_own + 1e-12f)));
    }

    /* A second white key moves the held chord at once, and A#3 gives the song's own chord back at once, in the middle
     * of a bar: the root the same song left alone has there, and no key's light. G is II, D VI */
    for (p = 0; p < EN_NPIECES; p++) {
        int own = 0, second = 0, still = 0;
        for (pass = 0; pass < 2; pass++) {
            song_start(p, 0);
            next_section();
            tap_key(pass ? 67 : 0);
            for (k = 0; k < 5; k++)
                bar();
            tap_key(pass ? 62 : 0);
            second = en_live_pc;
            bar();
            bar();
            step();
            step();
            still = en_live_pc;
            tap_key(pass ? 58 : 0);
            if (!pass)
                own = en_chord_root;
        }
        CHECK(second < 12 && still == second && en_live_pc == 0xFFu && en_live_key == 0 && en_chord_root == own,
              "%s, G4 tapped, D4 five bars on (the badge's %d), the badge's %d two bars and two sixteenths after, then A#3: "
              "the badge's %u, the light on note %u, the chord's root %u, not the song's own %d", en_piece_name(p), second,
              still, en_live_pc, en_live_key, en_chord_root, own);
    }
    song_start(SUB_COSMIC, 0); /* in Cosmic's C# Phrygian, D and A */
    next_section();
    tap_key(67);
    bar();
    tap_key(62);
    CHECK(en_live_pc == 9 && en_chord_root == 9, "Cosmic, D4 tapped over G4's held chord: the badge's %u, the chord's root %u, "
          "not A's 9", en_live_pc, en_chord_root);
    /* with no chord held A#3 does nothing: the same bytes as with no key */
    {
        static int32_t first[2 * 256 * 64];
        int same = 1, j;
        for (pass = 0; pass < 2; pass++) {
            song_start(SUB_CRADLE, 0);
            next_section();
            for (j = 0; j < 64; j++) {
                if (pass && j == 4)
                    en_key(58, 1);
                if (pass && j == 40)
                    en_key(58, 0);
                en_render(buf, 256, 2048);
                if (!pass)
                    memcpy(first + 512 * j, buf, sizeof buf);
                else
                    same &= !memcmp(first + 512 * j, buf, sizeof buf);
            }
        }
        for (j = 0; j < 2 * 256 * 64 && !first[j]; j++) /* silence twice is the same bytes too */
            ;
        CHECK(same && j < 2 * 256 * 64, "Cradle, A#3 pressed and let go with no chord held: the render is %s",
              same ? "silence" : "not the same as with no key");
    }

    /* A tapped key's chord goes through PRESETS (D is VI: C in Raw's E Aeolian, F in Lover's A Aeolian), a buildup and
     * the breakdown after it, and REC; a new song and PLAY's stop end it, with no key down */
    song_start(SUB_RAW, 0);
    next_section();
    tap_key(62);
    preset(SUB_DSBM);
    for (k = 0; k < 18; k++)
        bar();
    CHECK(band(SUB_DSBM) && en_live_pc == 5 && en_chord_root == 5, "D4 tapped, then the passage from Raw to Lover: the badge's "
          "%u, the chord's root %u, not F's 5", en_live_pc, en_chord_root);
    song_start(SUB_COSMIC, 0);
    next_section();
    tap_key(67);
    en_detour();
    for (k = 0; k < 13; k++) {
        bar();
        CHECK(en_live_pc == 2 && en_chord_root == 2 && (k == 12 || en_section == (k < 4 ? SEC_BUILDUP : SEC_BREAKDOWN)),
              "G4 tapped, then SEL: bar %d after the tap, in %s, the badge's %u, the chord's root %u", k + 1,
              EN_SEC_NAME[en_section], en_live_pc, en_chord_root);
    }
    song_start(SUB_COSMIC, 0);
    next_section();
    tap_key(67);
    en_freeze(1);
    for (k = 0; k < 4; k++)
        bar();
    en_freeze(0);
    for (k = 0; k < 4; k++)
        bar();
    CHECK(en_live_pc == 2 && en_chord_root == 2, "G4 tapped, four bars under REC and four after: the badge's %u, the chord's "
          "root %u", en_live_pc, en_chord_root);
    en_regrow();
    bar();
    CHECK(en_live_pc == 0xFFu && en_live_key == 0, "a new song after G4 was tapped: the badge's %u, the light on %u", en_live_pc,
          en_live_key);
    tap_key(67);
    bar();
    en_play(0);
    en_render(buf, 2, 2048);
    CHECK(!en_playing && en_live_pc == 0xFFu && en_live_key == 0, "PLAY's stop after G4 was tapped: playing %u, the badge's %u, "
          "the light on %u", en_playing, en_live_pc, en_live_key);
    en_play(1);
    bar();
    CHECK(en_playing && en_live_pc == 0xFFu, "PLAY again: the badge's %u", en_live_pc);

    /* The dominant cadence is the song's own harmony (in Raw's Aeolian a phrase that ends on V plays that bar's chord
     * major): a chord the keys hold on V keeps the scale's minor third through such a bar, and A#3 pressed in that bar
     * gives the song's major chord back. The bar is the first such one that song 0 has when left alone */
    {
        uint32_t own = 0u, held, in_bar;
        int at = 0, j;
        song_start(SUB_RAW, 0);
        for (k = 1; k < 16 && !at; k++) {
            step();
            if (en_chord_root == (en_sounding(P_ROOT) + 7) % 12 && (chord_rel() & 0x018u) == 0x010u) {
                at = k;
                own = chord_rel();
            }
            for (j = 0; j < 15; j++)
                step();
        }
        CHECK(at > 1, "Raw's song 0, left alone: no bar from its third to its sixteenth is on a major V (bar %d)", at);
        song_start(SUB_RAW, 0);
        for (k = 1; k < at - 1; k++)
            bar();
        step();
        tap_key(60); /* C4 is V, tapped in the bar before */
        held = chord_rel();
        for (j = 0; j < 15; j++)
            step();
        in_bar = chord_rel();
        CHECK(at > 1 && (held & 0x018u) == 0x008u && in_bar == held, "Raw, C4 tapped in the bar before the song's major V (bar "
              "%d): the held chord %03x, and %03x in that bar, not the same minor chord", at, held, in_bar);
        tap_key(58);
        CHECK(at > 1 && en_live_pc == 0xFFu && chord_rel() == own, "Raw, A#3 in the bar of the song's major V (bar %d): the "
              "badge's %u, the chord %03x, not the song's own %03x", at, en_live_pc, chord_rel(), own);
    }

    /* A scale edit moves a held chord only for as long as the scale is short: E is VII, D in Raw's E Aeolian; with two
     * notes off the scale (SEL + key) it wraps round to II of five, G, and with the two back it is VII again */
    {
        const uint32_t full = EN_MODE_POOL[MODE_AEOLIAN];
        int seventh, of_five;
        song_start(SUB_RAW, 0);
        next_section();
        tap_key(76);
        seventh = en_live_pc;
        en_pool(full & ~(1u << 2 | 1u << 5));
        step();
        of_five = en_live_pc;
        en_pool(full);
        step();
        CHECK(seventh == 2 && of_five == 7 && en_live_pc == 2 && en_chord_root == 2 && en_live_key == 76, "Raw, E5's chord "
              "held, two notes off the scale and back: the badge's %d, then %d, then %u, the chord's root %u, the light on "
              "%u, not D, G, D, D and note 76", seventh, of_five, en_live_pc, en_chord_root, en_live_key);
    }
}

/* The chord keys' black keys:
 * while one of the eight of the two middle octaves is down, the chord a white key holds takes its type */
static void chord_types_test(void)
{
#define IV(a, b, c, d) (1u | 1u << (a) | 1u << (b) | 1u << (c) | 1u << (d))
    /* each black key's chord, on a minor, a major and a diminished chord of the scale. A ninth's four synth
     * voices leave out the fifth, which the guitars' power chords sound */
    static const uint32_t WANT[8][3] = {
        {IV(4, 7, 7, 7), IV(3, 7, 7, 7), IV(3, 7, 7, 7)},       /* C#4 Turned */
        {IV(4, 7, 10, 10), IV(4, 7, 10, 10), IV(4, 7, 10, 10)}, /* D#4 Dominant */
        {IV(3, 7, 10, 10), IV(4, 7, 11, 11), IV(3, 6, 10, 10)}, /* F#4 Seventh */
        {IV(3, 10, 2, 2), IV(4, 11, 2, 2), IV(3, 6, 10, 10)},   /* G#4 Ninth */
        {IV(5, 7, 7, 7), IV(5, 7, 7, 7), IV(5, 7, 7, 7)},       /* A#4 Sus 4 */
        {IV(2, 7, 7, 7), IV(4, 7, 9, 9), IV(2, 7, 7, 7)},       /* C#5 Sus 2 */
        {IV(3, 6, 6, 6), IV(3, 6, 6, 6), IV(3, 7, 7, 7)},       /* D#5 Dim */
        {IV(4, 8, 8, 8), IV(4, 8, 8, 8), IV(4, 8, 8, 8)},       /* F#5 Aug */
    };
#undef IV
    static const int BLACK[8] = {61, 63, 66, 68, 70, 73, 75, 78};
    /* the white keys of a minor, a major and a diminished degree: in Raw's E Aeolian F is I (Em), A III (G), G II
     * (F#dim); in Cosmic's C# Phrygian F is I (C#m), G II (D), C V (G#dim) */
    static const struct {
        int piece, key[3];
    } P[2] = {{SUB_RAW, {65, 69, 67}}, {SUB_COSMIC, {65, 67, 72}}};
    static const char *const Q[3] = {"minor", "major", "diminished"};
    int p, q, b, k;

    for (p = 0; p < 2; p++) {
        song_start(P[p].piece, 0);
        next_section();
        for (q = 0; q < 3; q++)
            for (b = 0; b < 8; b++) {
                const int w = P[p].key[q];
                uint32_t plain, typed, back, other;
                int root;
                en_key(w, 1);
                step();
                plain = chord_rel();
                root = en_chord_root;
                en_key(BLACK[b], 1);
                step();
                typed = chord_rel();
                CHECK(typed == WANT[b][q] && en_chord_root == root, "%s, the %s chord of key %d, black key %d down after it: "
                      "the chord %03x on %d, not %03x on %d", en_piece_name(P[p].piece), Q[q], w, BLACK[b], typed, en_chord_root,
                      WANT[b][q], root);
                en_key(BLACK[b], 0);
                step();
                back = chord_rel();
                CHECK(back == plain && en_chord_root == root, "%s, key %d, black key %d let go: the chord %03x on %d, not the "
                      "scale's %03x on %d", en_piece_name(P[p].piece), w, BLACK[b], back, en_chord_root, plain, root);
                en_key(w, 0);
                step();
                en_key(BLACK[b], 1); /* the other order: the black key first */
                step();
                en_key(w, 1);
                step();
                other = chord_rel();
                CHECK(other == typed && en_chord_root == root, "%s, black key %d down before key %d: the chord %03x on %d, not "
                      "%03x on %d", en_piece_name(P[p].piece), BLACK[b], w, other, en_chord_root, typed, root);
                en_key(w, 0);
                en_key(BLACK[b], 0);
                step();
            }
    }

    /* The last black key pressed wins; let go over one still down, that one's type returns; F#3 does nothing */
    song_start(SUB_RAW, 0);
    next_section();
    en_key(65, 1);
    en_key(70, 1);
    en_key(78, 1);
    step();
    CHECK(chord_rel() == WANT[7][0], "Raw, F4 with A#4 then F#5 down: the chord %03x, not Aug's %03x", chord_rel(), WANT[7][0]);
    en_key(78, 0);
    en_key(54, 1);
    step();
    CHECK(chord_rel() == WANT[4][0], "F#5 let go over A#4, F#3 down: the chord %03x, not Sus 4's %03x", chord_rel(), WANT[4][0]);
    en_key(70, 0);
    en_key(54, 0);
    en_key(65, 0);
    step();

    /* A black key types the chord a white key let go of still holds, with no white key down: F4 tapped,
     * then A#4 down and up, three bars later */
    song_start(SUB_RAW, 0);
    next_section();
    tap_key(65);
    bar();
    bar();
    bar();
    {
        const uint32_t plain = chord_rel();
        en_key(70, 1);
        step();
        CHECK(en_live_pc == 4 && chord_rel() == WANT[4][0], "Raw, F4 tapped three bars before, A#4 down: the badge's %u, the chord "
              "%03x, not Sus 4's %03x on E", en_live_pc, chord_rel(), WANT[4][0]);
        en_key(70, 0);
        step();
        CHECK(en_live_pc == 4 && chord_rel() == plain, "Raw, F4 tapped, A#4 let go: the badge's %u, the chord %03x, not %03x",
              en_live_pc, chord_rel(), plain);
    }

    /* en_init() starts with no key down, the black keys too: C#4 left down before it types no chord after it */
    {
        uint32_t plain, typed;
        song_start(SUB_RAW, 0);
        next_section();
        tap_key(65);
        plain = chord_rel();
        en_key(61, 1);
        step();
        typed = chord_rel();
        song_start(SUB_RAW, 0);
        next_section();
        tap_key(65);
        CHECK(typed == WANT[0][0] && chord_rel() == plain, "Raw, F4 tapped after en_init(), C#4 left down before it (the chord "
              "%03x then): the chord %03x, not the scale's %03x", typed, chord_rel(), plain);
    }

    /* The band plays the type, not the synth alone: in Lover's Am in the song's own arrangement of its VERSE, read
     * from the rendered band over two seconds with no reverb and echo, C (the plain third) is among the three loudest
     * pitch classes, and with Sus 4, Sus 2 or Turned held it is not. (Not the plain fifth against Dim or Aug: E is the
     * third harmonic of the root A, which the guitars' distortion makes whatever the band plays) */
    en_test_arr(0);
    {
        static const int TYPE[4] = {0, 70, 73, 61};
        static const char *const NAME[4] = {"no black key", "Sus 4", "Sus 2", "Turned"};
        for (k = 0; k < 4; k++) {
            float pw[12] = {0.0f}, most[3] = {0.0f, 0.0f, 0.0f};
            int pc, top, h;
            song_start(SUB_DSBM, 0);
            en_set(P_REVERB, 0);
            en_set(P_ECHO, 0);
            next_section();
            if (TYPE[k])
                en_key(TYPE[k], 1);
            en_key(65, 1);
            for (h = 0; h < 10; h++) {
                hear();
                for (pc = 0; pc < 12; pc++)
                    pw[pc] += pc_power(heard, HEARD_N, pc);
            }
            for (pc = 0; pc < 12; pc++) {
                if (pw[pc] > most[0]) {
                    most[2] = most[1];
                    most[1] = most[0];
                    most[0] = pw[pc];
                } else if (pw[pc] > most[1]) {
                    most[2] = most[1];
                    most[1] = pw[pc];
                } else if (pw[pc] > most[2]) {
                    most[2] = pw[pc];
                }
            }
            top = pw[0] >= most[2];
            CHECK(top == !TYPE[k], "Lover's Am with %s: C is %samong the three loudest pitch classes (%.3g, the third loudest "
                  "%.3g)", NAME[k], top ? "" : "not ", (double)pw[0], (double)most[2]);
            printf("  Lover's Am with %s: C at %.2f of the third loudest pitch class\n", NAME[k], (double)(pw[0] / most[2]));
            en_key(65, 0);
            if (TYPE[k])
                en_key(TYPE[k], 0);
        }
    }
    en_test_arr(chosen);

    /* With no chord held from the keys a black key changes nothing: the same bytes as with no key */
    {
        static int32_t first[2 * 256 * 64];
        int same = 1, j;
        for (k = 0; k < 2; k++) {
            song_start(SUB_CRADLE, 0);
            next_section();
            for (j = 0; j < 64; j++) {
                if (k && j == 4)
                    en_key(61, 1);
                if (k && j == 40)
                    en_key(61, 0);
                en_render(buf, 256, 2048);
                if (!k)
                    memcpy(first + 512 * j, buf, sizeof buf);
                else
                    same &= !memcmp(first + 512 * j, buf, sizeof buf);
            }
        }
        for (j = 0; j < 2 * 256 * 64 && !first[j]; j++) /* silence twice is the same bytes too */
            ;
        CHECK(same && j < 2 * 256 * 64, "Cradle, C#4 pressed and let go with no chord held from the keys: the render is %s",
              same ? "silence" : "not the same as with no key");
    }
}

/* a preset's song in its VERSE, Kvlt, Shriek and Drums at 0 (the tape's wow moves a pitch, a voice of breath and a
 * kit have power at every pitch), with the chord of `key` held from a bar before: at a bar line */
static void verse_held(int piece, int key)
{
    verse_start(piece);
    en_set(P_KVLT, 0);
    en_set(P_SHRIEK, 0);
    en_set(P_DRUMS, 0);
    en_key(key, 1);
    gtr_mean(1, 0.0f);
    en_key(key, 0);
}

/* A black key's type is heard: held over a chord the
 * keys hold in a VERSE, the bar after its press has the note that makes the type at twice the power the same bar has
 * with the held chord alone, and Turned's, Sus 4's and Sus 2's plain third at under half. Not every preset and type
 * can, with the draw and with each arrangement: where the note is one of the scale's that the section already sounds,
 * the minor seventh of a chord the scale makes a minor seventh (Seventh changes no note of the synth there), the ninth
 * and the second that every distorted fifth makes as its third harmonic, the fourth and the seventh that Raw's
 * tremolo line plays itself. The ones that meet it in all thirteen runs are held to it (MEETS, a bit for each type),
 * and of the 48 at least 29 meet it in every run (23 to 32 before the guitars played the type's chord). It was 32,
 * and Hellenic's Turned was held, while every guitar off Raw and Cosmic was three oscillators: a guitar on one line
 * is a recorded string now (gtr_line()), which has less of its power at its note's pitch, so the plain third starts
 * lower with the chord alone and the same power of it left under a type is a larger part (Gaze's Turned by the fifth
 * number: 1.9e4 left of 1.7e5 on the oscillators, 2.4e4 of 3.0e4 on the string; Hellenic's by the eighth: 8.7e4 of
 * 3.6e5, then 8.0e4 of 1.6e5, 0.51) */
static void black_heard_test(void)
{
    static const uint8_t MEETS[EN_NPIECES] = {0x40, 0xC2, 0xFF, 0x42, 0xD6, 0xCE};
    int met = 0;
    /* the white key of a minor chord of each preset's scale: Raw's Em, Cosmic's C#m, Cradle's Gm, Gaze's C#m,
     * Hellenic's Am, Lover's Am */
    static const int KEY[EN_NPIECES] = {65, 65, 65, 69, 71, 65};
    static const int BLACK[8] = {61, 63, 66, 68, 70, 73, 75, 78};
    static const char *const NAME[8] = {"Turned", "Dominant", "Seventh", "Ninth", "Sus 4", "Sus 2", "Dim", "Aug"};
    /* over a minor chord, the note that makes each type in semitones over the root: Turned's and Dominant's major
     * third, Seventh's minor seventh, Ninth's ninth, Sus 4's fourth, Sus 2's second, Dim's lowered and Aug's raised
     * fifth; and whether the plain third goes */
    static const int MAKES[8] = {4, 4, 10, 2, 5, 2, 6, 8}, NO3[8] = {1, 0, 0, 0, 1, 1, 0, 0};
    int p, k;

    for (p = 0; p < EN_NPIECES; p++) {
        float plain[12], makes[8], third[8];
        int n, r, t3;
        verse_held(p, KEY[p]);
        n = (int)(240.0f / (float)en_sounding(P_TEMPO) / 0.2f); /* a bar's fifths of a second */
        en_key(KEY[p], 1); /* struck again, as a black key strikes it */
        r = en_chord_root;
        t3 = (r + 3) % 12;
        band_pcs(plain, n);
        en_key(KEY[p], 0);
        CHECK((chord_rel() & 0x098u) == 0x088u, "%s, the chord of key %d is minor: %03x", en_piece_name(p), KEY[p], chord_rel());
        for (k = 0; k < 8; k++) {
            float pw[12];
            const int m = (r + MAKES[k]) % 12;
            int sec_in, mark;
            verse_held(p, KEY[p]);
            sec_in = en_section;
            en_key(BLACK[k], 1);
            band_pcs(pw, n);
            en_key(BLACK[k], 0);
            makes[k] = pw[m] / plain[m];
            third[k] = pw[t3] / plain[t3];
            mark = makes[k] >= 2.0f && (!NO3[k] || third[k] < 0.5f);
            met += mark;
            CHECK(sec_in == SEC_VERSE && (mark || !(MEETS[p] >> k & 1u)),
                  "%s's %s, %s held over the chord on %d: the note that makes it, %d, at %.2f times its power with the chord "
                  "alone (2 is the mark), the plain third %d at %.2f (under 0.5 is the mark where it goes)", en_piece_name(p),
                  EN_SEC_NAME[sec_in], NAME[k], r, m, (double)makes[k], t3, (double)third[k]);
        }
        printf("  %s, a black key held over the chord on %d, the bar after the press against the held chord alone: the note "
               "that makes the type, and the plain third where it goes:", en_piece_name(p), r);
        for (k = 0; k < 8; k++)
            printf(NO3[k] ? " %s %.2f/%.2f" : " %s %.2f", NAME[k], (double)makes[k], (double)third[k]);
        printf("\n");
    }
    CHECK(met >= 29, "a black key held over a chord in a VERSE: %d of the 48 presets and types meet the mark, not 29", met);
    printf("  a black key held over a chord in a VERSE: %d of the 48 presets and types meet the mark\n", met);
}

/* A Butterworth filter of 24 dB an octave, a high pass or a low pass, as two of the cookbook's biquads: one
 * channel's coefficients and state */
typedef struct {
    float c[2][5], z[2][2];
} filt_t;

static void filt_set(filt_t *f, float hz, int high)
{
    static const float Q[2] = {0.54119610f, 1.3065630f};
    const float w = 6.2831853f * hz / 44100.0f, cs = cosf(w);
    int i;
    memset(f, 0, sizeof *f);
    for (i = 0; i < 2; i++) {
        const float alpha = sinf(w) / (2.0f * Q[i]), a0 = 1.0f + alpha;
        f->c[i][0] = f->c[i][2] = (high ? 1.0f + cs : 1.0f - cs) / (2.0f * a0);
        f->c[i][1] = (high ? -(1.0f + cs) : 1.0f - cs) / a0;
        f->c[i][3] = -2.0f * cs / a0;
        f->c[i][4] = (1.0f - alpha) / a0;
    }
}

static float filt_run(filt_t *f, float x)
{
    int i;
    for (i = 0; i < 2; i++) {
        const float y = f->c[i][0] * x + f->z[i][0];
        f->z[i][0] = f->c[i][1] * x - f->c[i][3] * y + f->z[i][1];
        f->z[i][1] = f->c[i][2] * x - f->c[i][4] * y;
        x = y;
    }
    return x;
}

/* The right channel over the next 32 sixteenths of Raw's song (3802 frames each at the recipe's 174 BPM): what
 * sets a guitar on a recorded string apart from the three oscillators it was, which read as a synth
 * wherever they played one line, and from the record, Burzum's guitars alone on "Jesus' Tod",
 * read the same way:
 * - mid: the share of its power from 300 to 800 Hz (the oscillators 0.3 to 0.4, the record 0.07);
 * - top: the share over 3150 Hz (the oscillators 0.03 to 0.14, the record 0.2);
 * - same: how exactly its wave repeats, the autocorrelation's peak between a 1500th and a 70th of a second against
 *   its power, in the mean of blocks of 4096 frames (1: an oscillator).
 * And in `under`, where one is given, the power of the string a fourth under the guitar's note against the note's:
 * `from` is the lowest note the guitar's role has, 56 for the lead, 44 for a guitar on the riff */
static void line_heard(float *mid, float *top, float *same, float *under, int from)
{
    enum { STEP = 3802, STEPS = 32, BLOCK = 4096, NEAR = 44100 / 1500, FAR = 44100 / 70 };
    static float x[STEPS * STEP];
    filt_t lo, hi, over;
    float all = 0.0f, in_mid = 0.0f, in_top = 0.0f, at = 0.0f, low = 0.0f, rep = 0.0f;
    int s, k, j, lag, blocks = 0;
    for (s = 0; s < STEPS; s++) {
        float *const here = x + s * STEP;
        for (k = 0; k < STEP; k += j) {
            const int n = STEP - k < 256 ? STEP - k : 256;
            en_render(buf, (uint32_t)n, 2048);
            for (j = 0; j < n; j++)
                here[k + j] = (float)buf[2 * j + 1] / 8388608.0f;
        }
        if (under) {
            int note = from + (en_gtr_pc_r - from % 12 + 12) % 12; /* in `from` to `from` + 18: in which octave it sounds more */
            float on = tone_power(here, STEP, note), up;
            if (note + 12 <= from + 18 && (up = tone_power(here, STEP, note + 12)) > on) {
                on = up;
                note += 12;
            }
            at += on;
            low += tone_power(here, STEP, note - 5);
        }
    }
    filt_set(&lo, 300.0f, 1);
    filt_set(&hi, 800.0f, 0);
    filt_set(&over, 3150.0f, 1);
    for (k = 0; k < STEPS * STEP; k++) {
        const float m = filt_run(&hi, filt_run(&lo, x[k])), t = filt_run(&over, x[k]);
        all += x[k] * x[k];
        in_mid += m * m;
        in_top += t * t;
    }
    for (k = 0; k + BLOCK <= STEPS * STEP; k += BLOCK, blocks++) {
        float power = 0.0f, best = 0.0f;
        for (j = 0; j < BLOCK; j++)
            power += x[k + j] * x[k + j];
        for (lag = NEAR; lag <= FAR; lag++) {
            float sum = 0.0f;
            for (j = 0; j + lag < BLOCK; j++)
                sum += x[k + j] * x[k + j + lag];
            if (sum > best)
                best = sum;
        }
        rep += best / (power + 1e-12f);
    }
    line_loud = sqrtf(all / (float)(STEPS * STEP));
    *mid = in_mid / (all + 1e-12f);
    *top = in_top / (all + 1e-12f);
    *same = rep / (float)blocks;
    if (under)
        *under = low / (at + 1e-12f);
}

/* A guitar that plays one line is a recorded string into the amplifier, in Raw and in Cosmic: the three
 * oscillators it was read as a synth wherever a guitar played one line, and of four ways tried this is the one
 * built here. So is every guitar of Raw's, its two on the riff too, which read as
 * its lead had. With the rest of the band, the reverb, the echo and Kvlt at 0,
 * line_heard() reads what set the oscillators apart from a record's guitar, over two bars of song 0. The share of
 * the power from 300 to 800 Hz, the share over 3150 Hz and how the wave repeats, the oscillators' and then the
 * recorded string's:
 * - Raw's lead alone, in the INTRO song 0 drew when Raw had six: 0.40, 0.08 and 0.61; 0.03, 0.30 and 0.52. It plays
 *   on two strings, as it has since one string alone read as a synth (the
 *   string a fourth under the note has a twentieth of the note's power or more), and two strings of oscillators
 *   did not repeat either: how the wave repeats is held where one string plays;
 * - Raw's right guitar on the riff, in the VERSE by its first arrangement: 0.41, 0.06 and 0.83; 0.05, 0.21 and 0.65;
 * - Raw's lead in the CHORUS by its first arrangement: 0.40, 0.07 and 0.82; 0.05, 0.24 and 0.70;
 * - the one guitar of Raw's DRIFT by its first arrangement: 0.34, 0.04 and 0.87; 0.06, 0.20 and 0.64;
 * - Cosmic's lead in the CHORUS by its first arrangement: 0.36, 0.15 and 0.86; 0.08, 0.42 and 0.72.
 * The note a key plays in Raw is Raw's lead and is still the oscillators (0.41, 0.07 and 0.94 with the song
 * stopped; 0.02, 0.38 and 0.54 on a recorded string): with a fiftieth of its power from 300 to 800 Hz, where a
 * key's note has its pitch, three of the voice's checks that the note is heard through the band at its pitch
 * read 2 to 4 times the band's power there and not 10 */
#define MID_MOST 0.20f
#define TOP_LEAST 0.12f
static void lead_test(void)
{
    static const int off[8] = {P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_SHRIEK, P_REVERB, P_ECHO, P_KVLT};
    float mid, top, same, under;
    int k, piece;
    en_test_arr_kind(SEC_INTRO, 6);
    en_test_arr_kind(SEC_VERSE, 1);
    en_test_arr_kind(SEC_CHORUS, 1);
    en_test_arr_kind(SEC_DRIFT, 1);
    for (piece = SUB_RAW; piece <= SUB_COSMIC; piece++) {
        en_init();
        en_seed(0u);
        preset(piece);
        for (k = 0; k < 8; k++)
            en_set(off[k], 0);
        en_play(1);
        if (piece == SUB_RAW) {
            line_heard(&mid, &top, &same, &under, 56);
            CHECK(en_section == SEC_INTRO && mid < MID_MOST && top > TOP_LEAST && under > 0.05f,
                  "Raw's lead alone, in %s: %.2f of its power from 300 to 800 Hz, %.2f over 3150 Hz, its wave repeats by %.2f, "
                  "and the string a fourth under the note has %.4f of the note's power",
                  EN_SEC_NAME[en_section], (double)mid, (double)top, (double)same, (double)under);
            printf("  Raw's lead alone: %.2f of its power from 300 to 800 Hz, %.2f over 3150 Hz, its wave repeats by %.2f, the "
                   "string a fourth under the note %.4f of the note's\n", (double)mid, (double)top, (double)same, (double)under);
            for (k = 0; k < 4000 && en_section != SEC_VERSE; k++)
                en_render(buf, 256, 2048);
            line_heard(&mid, &top, &same, NULL, 0);
            CHECK(en_section == SEC_VERSE && mid < MID_MOST && top > TOP_LEAST && same < 0.76f,
                  "Raw's right guitar on the riff, in %s: %.2f of its power from 300 to 800 Hz, %.2f over 3150 Hz, its wave "
                  "repeats by %.2f", EN_SEC_NAME[en_section], (double)mid, (double)top, (double)same);
            printf("  Raw's right guitar on the riff, in the VERSE: %.2f, %.2f and %.2f\n", (double)mid, (double)top, (double)same);
        }
        for (k = 0; k < 8000 && en_section != SEC_CHORUS; k++)
            en_render(buf, 256, 2048);
        line_heard(&mid, &top, &same, NULL, 0);
        CHECK(en_section == SEC_CHORUS && mid < MID_MOST && top > (piece == SUB_RAW ? TOP_LEAST : 0.25f) &&
              same < (piece == SUB_RAW ? 0.76f : 0.80f),
              "%s's lead without its band, in %s: %.2f of its power from 300 to 800 Hz, %.2f over 3150 Hz, its wave repeats by %.2f",
              en_piece_name(piece), EN_SEC_NAME[en_section], (double)mid, (double)top, (double)same);
        printf("  %s's lead in the CHORUS: %.2f, %.2f and %.2f\n", en_piece_name(piece), (double)mid, (double)top, (double)same);
        if (piece != SUB_RAW)
            continue;
        for (k = 0; k < 12 && en_section != SEC_DRIFT; k++)
            next_section();
        line_heard(&mid, &top, &same, NULL, 0);
        CHECK(en_section == SEC_DRIFT && mid < MID_MOST && top > TOP_LEAST && same < 0.76f,
              "the one guitar of Raw's %s: %.2f of its power from 300 to 800 Hz, %.2f over 3150 Hz, its wave repeats by %.2f",
              EN_SEC_NAME[en_section], (double)mid, (double)top, (double)same);
        printf("  the one guitar of Raw's DRIFT: %.2f, %.2f and %.2f\n", (double)mid, (double)top, (double)same);
    }
    /* In the other four presets the guitars that play one line are a recorded string too: the lead over low fifths
     * (Cradle's CHORUS by its third arrangement, Lover's and Hellenic's by their first), the two guitars in thirds
     * (Hellenic's CHORUS by its third) and the right guitar of the Gaze voice (Gaze's CHORUS by its first). On the
     * oscillators these read 0.36 to 0.46, 0.06 to 0.13 and 0.78 to 0.86 */
    {
        static const struct { int piece, arr; const char *what; } LINE[5] = {
            {SUB_CRADLE, 3, "Cradle's lead"}, {SUB_GAZE, 1, "Gaze's right guitar"}, {SUB_HELLENIC, 1, "Hellenic's lead"},
            {SUB_HELLENIC, 3, "Hellenic's right guitar in thirds"}, {SUB_DSBM, 1, "Lover's lead"}};
        int i;
        for (i = 0; i < 5; i++) {
            en_test_arr_kind(SEC_CHORUS, LINE[i].arr);
            en_init();
            en_seed(0u);
            preset(LINE[i].piece);
            for (k = 0; k < 8; k++)
                en_set(off[k], 0);
            en_play(1);
            for (k = 0; k < 8000 && en_section != SEC_CHORUS; k++)
                en_render(buf, 256, 2048);
            line_heard(&mid, &top, &same, NULL, 0);
            CHECK(en_section == SEC_CHORUS && mid < MID_MOST && top > TOP_LEAST && same < 0.82f,
                  "%s without its band, in %s: %.2f of its power from 300 to 800 Hz, %.2f over 3150 Hz, its wave repeats by %.2f",
                  LINE[i].what, EN_SEC_NAME[en_section], (double)mid, (double)top, (double)same);
            printf("  %s in the CHORUS: %.2f, %.2f and %.2f\n", LINE[i].what, (double)mid, (double)top, (double)same);
        }
    }
    en_test_arr(chosen);
}

static int by_size(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* A preset's voice as it is heard, and how far in front of its band. Two minutes
 * of song 0 are rendered twice at the recipe's Shriek with Kvlt at 0 (the tape's level control turns a layer that
 * plays alone up by some 5 dB): the voice alone and dry, then the band without it. The band's render is the same
 * song in the same sections (`apart` counts the blocks in which it is not), with its own fills: the voice's draws
 * move the song's. Over the blocks of 256 frames in which the voice sounds (over a twentieth of its loudest block):
 * - front_db: the voice's power against the band's between 800 and 3150 Hz, where a singer's voice has two
 *   thirds to four fifths of its power (Silencer's, Burzum's). 0 is the level of the
 *   rest of the band. It is the least of the sections the voice sings, a section being sung where it has a
 *   twentieth of those blocks or more (the end of a cry may die away in the next one);
 * - top: the share of the voice's power over 3150 Hz;
 * - cry_s: how long a cry lasts in the middle, a cry being such blocks to the first seventeen in a row under the
 *   line (a tenth of a second: a breath is three times that);
 * - syll_s: the syllables in a second of voice. A syllable starts where the voice's level, over 35 ms, comes up
 *   to twice its lowest since it last fell to half of its highest (3 dB, as a recording
 *   is read): a held cry is one, a line of words is two a second.
 * A singer with two registers (Dani Filth's gutturals and shrieks) is read in
 * windows of 8 blocks (46 ms), as a recording is read: a window's register is
 * low when the voice has more power under 800 Hz than between 800 and 3150 Hz.
 * - low_share: the share of the voice's blocks in the low register;
 * - turn_s: the seconds of voice to a change of register, a change being two windows that sound, one after the
 *   other, in the register the voice was not in;
 * - low_front_db, high_front_db: as front_db, each register in its own blocks and where its power is: the low
 *   between 300 and 800 Hz, the high between 800 and 3150 Hz (99 where a register does not sound);
 * A singer with two voices that have each their sections (Deafheaven's shriek and clean voice)
 * is read section by section, over the blocks in which the voice sounds:
 * - in: the voice's blocks in each section;
 * - deep: the share of the voice's power under 300 Hz in each section (a clean voice at 220 Hz has a third of its
 *   power there, a shriek a fiftieth);
 * - low_db, mid_db: the voice's power against the band's in each section, between 300 and 800 Hz and between 800
 *   and 3150 Hz;
 * - rest_bars: the longest silence of the voice in a section it sings, from that section's start to its end, in
 *   bars at the recipe's Tempo: the least of the song's sung sections of two bars or more.
 * `wet` 1 reads the voice with its reverb and echo at the recipe's, as it is heard and as a recording's voice
 * is: in Cradle, whose reverb is long, they are a third to a half of the voice. Its tails run over the breaths,
 * so the cries, the turns and the rests are read dry. `wet` 2 reads all of it dry but low_db and mid_db, which
 * are the voice with its reverb and echo in the blocks in which it sounds dry: Gaze's reverb is so long that a
 * voice read with it sounds in every block of the song, the band's alone too */
typedef struct {
    float front_db, top, cry_s, syll_s;
    int cries, apart;
    float low_share, turn_s, low_front_db, high_front_db;
    int in[EN_NSECTIONS];
    float deep[EN_NSECTIONS], low_db[EN_NSECTIONS], mid_db[EN_NSECTIONS], rest_bars;
} voice_t;

static voice_t voice_of(int piece, int wet)
{
    static const int band[7] = {P_GUITAR, P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_REVERB, P_ECHO};
    enum { BLOCKS = 120 * 44100 / 256, BREATH = 17, WINDOW = 8 };
    static float all[BLOCKS], mid[BLOCKS], high[BLOCKS], under[BLOCKS], lowreg[BLOCKS], band_mid[BLOCKS], band_lowreg[BLOCKS];
    static float deep[BLOCKS], heard_mid[BLOCKS], heard_lowreg[BLOCKS];
    static int lens[BLOCKS / BREATH + 1];
    static uint8_t in_sec[BLOCKS];
    double v_mid[EN_NSECTIONS] = {0.0}, b_mid[EN_NSECTIONS] = {0.0}, v_all = 0.0, v_high = 0.0;
    double v_reg[2][EN_NSECTIONS] = {{0.0}}, b_reg[2][EN_NSECTIONS] = {{0.0}}; /* [1]: the low register */
    float loudest = 0.0f;
    voice_t got = {0.0f, 0.0f, 0.0f, 0.0f, 0, 0, 0.0f, 0.0f, 99.0f, 99.0f, {0}, {0.0f}, {0.0f}, {0.0f}, 99.0f};
    int pass, k, j, c, len = 0, quiet = 0, sung[EN_NSECTIONS] = {0}, sounds = 0, lows = 0, turns = 0, was_low = -1;
    float over = 0.0f, lowest = 0.0f, highest = 0.0f; /* the level over 6 blocks, and its span since it last turned */
    int up = 0, sylls = 0;
    int other = 0; /* the windows in a row in the other register than was_low */
    for (pass = 0; pass < (wet == 2 ? 3 : 2); pass++) { /* the voice, the band, and for `wet` 2 the voice with its reverb */
        filt_t lo[2], hi[2], top[2], lp800[2], hp300[2], lp300[2];
        for (c = 0; c < 2; c++) {
            filt_set(&lo[c], 800.0f, 1);
            filt_set(&hi[c], 3150.0f, 0);
            filt_set(&top[c], 3150.0f, 1);
            filt_set(&lp800[c], 800.0f, 0);
            filt_set(&hp300[c], 300.0f, 1);
            filt_set(&lp300[c], 300.0f, 0);
        }
        en_init();
        en_seed(0u);
        preset(piece);
        for (k = 0; k < ((wet == 1 || pass) ? 5 : 7) && pass != 1; k++)
            en_set(band[k], 0);
        if (pass == 1)
            en_set(P_SHRIEK, 0);
        en_set(P_KVLT, 0);
        en_play(1);
        for (k = 0; k < BLOCKS; k++) {
            float sq = 0.0f, sq_mid = 0.0f, sq_high = 0.0f, sq_under = 0.0f, sq_lowreg = 0.0f, sq_deep = 0.0f;
            en_render(buf, 256, 2048);
            for (j = 0; j < 512; j++) {
                const float x = (float)buf[j] / 8388608.0f, m = filt_run(&hi[j & 1], filt_run(&lo[j & 1], x));
                const float h = filt_run(&top[j & 1], x), u = filt_run(&lp800[j & 1], x), lr = filt_run(&hp300[j & 1], u);
                const float dp = filt_run(&lp300[j & 1], x);
                sq += x * x;
                sq_mid += m * m;
                sq_high += h * h;
                sq_under += u * u;
                sq_lowreg += lr * lr; /* 300 to 800 Hz: the low register's band */
                sq_deep += dp * dp;
            }
            if (pass == 2) {
                heard_mid[k] = sq_mid;
                heard_lowreg[k] = sq_lowreg;
                continue;
            }
            if (pass) {
                got.apart += en_section != in_sec[k];
                if (all[k] > 0.0025f * loudest)
                    b_mid[in_sec[k]] += (double)sq_mid;
                band_mid[k] = sq_mid;
                band_lowreg[k] = sq_lowreg;
                continue;
            }
            in_sec[k] = en_section;
            all[k] = sq;
            mid[k] = sq_mid;
            high[k] = sq_high;
            under[k] = sq_under;
            lowreg[k] = sq_lowreg;
            deep[k] = sq_deep;
            if (sq > loudest)
                loudest = sq;
        }
    }
    for (k = 0; k < BLOCKS; k++) {
        over += all[k] - (k >= 6 ? all[k - 6] : 0.0f);
        if (up) {
            highest = fmaxf(highest, over);
            if (over < 0.5f * highest) {
                up = 0;
                lowest = over;
            }
        } else {
            lowest = fminf(lowest, over);
            if (over > 2.0f * lowest && over > 6.0f * 0.0025f * loudest) {
                up = 1;
                highest = over;
                sylls++;
            }
        }
        if (all[k] > 0.0025f * loudest) {
            v_all += (double)all[k];
            v_mid[in_sec[k]] += (double)mid[k];
            v_high += (double)high[k];
            sung[in_sec[k]]++;
            sounds++;
            len += quiet + 1;
            quiet = 0;
        } else if (len && ++quiet == BREATH) {
            lens[got.cries++] = len;
            len = quiet = 0;
        }
    }
    if (!got.cries)
        return got;
    qsort(lens, (size_t)got.cries, sizeof lens[0], by_size);
    got.cry_s = (float)lens[got.cries / 2] * 256.0f / 44100.0f;
    got.syll_s = (float)sylls * 44100.0f / ((float)sounds * 256.0f);
    got.front_db = 99.0f;
    for (k = 0; k + WINDOW <= BLOCKS; k += WINDOW) { /* the registers, window by window */
        float w_under = 0.0f, w_mid = 0.0f;
        int low, n = 0;
        for (j = k; j < k + WINDOW; j++) {
            w_under += under[j];
            w_mid += mid[j];
            n += all[j] > 0.0025f * loudest;
        }
        if (!n)
            continue;
        low = w_under > w_mid;
        if (low == was_low)
            other = 0;
        else if (was_low < 0 || ++other == 2) {
            turns += was_low >= 0;
            was_low = low;
            other = 0;
        }
        lows += low ? n : 0;
        for (j = k; j < k + WINDOW; j++)
            if (all[j] > 0.0025f * loudest) {
                v_reg[low][in_sec[j]] += (double)(low ? lowreg[j] : mid[j]);
                b_reg[low][in_sec[j]] += (double)(low ? band_lowreg[j] : band_mid[j]);
            }
    }
    for (k = 0; k < EN_NSECTIONS; k++)
        if (20 * sung[k] >= sounds) {
            got.front_db = fminf(got.front_db, 10.0f * log10f((float)(v_mid[k] / (b_mid[k] + 1e-12))));
            if (v_reg[1][k] > 0.0)
                got.low_front_db = fminf(got.low_front_db, 10.0f * log10f((float)(v_reg[1][k] / (b_reg[1][k] + 1e-12))));
            if (v_reg[0][k] > 0.0)
                got.high_front_db = fminf(got.high_front_db, 10.0f * log10f((float)(v_reg[0][k] / (b_reg[0][k] + 1e-12))));
        }
    { /* section by section, and the rests */
        double s_all[EN_NSECTIONS] = {0.0}, s_deep[EN_NSECTIONS] = {0.0}, v_low[EN_NSECTIONS] = {0.0};
        double b_low[EN_NSECTIONS] = {0.0}, v_md[EN_NSECTIONS] = {0.0}, b_md[EN_NSECTIONS] = {0.0};
        int16_t par[P_NPARAMS];
        uint16_t pool;
        int from = 0, run = 0, longest = 0;
        en_piece(piece, par, &pool);
        got.rest_bars = 99.0f;
        for (k = 0; k <= BLOCKS; k++) {
            if (k == BLOCKS || in_sec[k] != in_sec[from]) { /* a section ends */
                const float bar = 44100.0f * 240.0f / ((float)par[P_TEMPO] * 256.0f);
                if (20 * sung[in_sec[from]] >= sounds && (float)(k - from) >= 2.0f * bar)
                    got.rest_bars = fminf(got.rest_bars, (float)longest / bar);
                from = k;
                run = longest = 0;
            }
            if (k == BLOCKS)
                break;
            run = all[k] > 0.0025f * loudest ? 0 : run + 1;
            if (run > longest)
                longest = run;
            if (run)
                continue;
            got.in[in_sec[k]]++;
            s_all[in_sec[k]] += (double)all[k];
            s_deep[in_sec[k]] += (double)deep[k];
            v_low[in_sec[k]] += (double)(wet == 2 ? heard_lowreg[k] : lowreg[k]);
            b_low[in_sec[k]] += (double)band_lowreg[k];
            v_md[in_sec[k]] += (double)(wet == 2 ? heard_mid[k] : mid[k]);
            b_md[in_sec[k]] += (double)band_mid[k];
        }
        for (k = 0; k < EN_NSECTIONS; k++)
            if (got.in[k]) {
                got.deep[k] = (float)(s_deep[k] / s_all[k]);
                got.low_db[k] = 10.0f * log10f((float)(v_low[k] / (b_low[k] + 1e-12)));
                got.mid_db[k] = 10.0f * log10f((float)(v_md[k] / (b_md[k] + 1e-12)));
            }
    }
    got.top = (float)(v_high / v_all);
    got.low_share = (float)lows / (float)sounds;
    got.turn_s = (float)sounds * 256.0f / 44100.0f / (float)(turns > 0 ? turns : 1);
    return got;
}

/* The pitch of `n` mono samples as a MIDI note, from 147 to 1700 Hz, or 0 where none is found: the shortest lag
 * at which the samples are nine tenths as like themselves as at the best one (twice a period is as good as one) */
static float pitch_of(const float *x, int n)
{
    enum { LO = 26, HI = 300 };
    float r[HI + 2], best = 0.0f, xx = 0.0f;
    int lag, k;
    n -= HI + 1;
    for (k = 0; k < n; k++)
        xx += x[k] * x[k];
    for (lag = LO - 1; lag <= HI + 1; lag++) {
        float xy = 0.0f, yy = 0.0f;
        for (k = 0; k < n; k++) {
            xy += x[k] * x[k + lag];
            yy += x[k + lag] * x[k + lag];
        }
        r[lag] = xy / (sqrtf(xx * yy) + 1e-20f);
        if (lag >= LO && lag <= HI && r[lag] > best)
            best = r[lag];
    }
    if (best < 0.3f)
        return 0.0f;
    for (lag = LO; lag <= HI; lag++)
        if (r[lag] >= 0.9f * best && r[lag] >= r[lag - 1] && r[lag] >= r[lag + 1]) {
            const float bend = r[lag - 1] - 2.0f * r[lag] + r[lag + 1]; /* the peak lies between two lags */
            const float period = (float)lag + (bend < 0.0f ? 0.5f * (r[lag - 1] - r[lag + 1]) / bend : 0.0f);
            return 69.0f + 12.0f * log2f(44100.0f / (440.0f * period));
        }
    return 0.0f;
}

/* Every preset has its own singer, in front of the band */
static void vocals_test(void)
{
    voice_t raw, lover, cosmic, cradle;
    /* Raw sings as Burzum does in "Det som en gang var": a cry lasts 1.2 s in the
     * middle (Silencer's 1.5 to 2 s) and the voice has 1 % of its power over 3150 Hz (Silencer's 9 %). Lover's
     * voice, which is Silencer's, meets neither. And Raw's voice is in front: at the level of the rest of the band
     * or over it, in the VERSE and in the BLAST */
    {
        raw = voice_of(SUB_RAW, 0);
        lover = voice_of(SUB_DSBM, 0);
        CHECK(raw.cries >= 12 && raw.cry_s >= 0.9f && raw.cry_s <= 1.6f && raw.top < 0.05f,
              "Raw's voice alone: %d cries in two minutes, %.2f s long in the middle, %.1f %% of its power over 3150 Hz",
              raw.cries, (double)raw.cry_s, (double)(100.0f * raw.top));
        CHECK(lover.cries >= 12 && lover.cry_s > 1.6f && lover.top > 0.05f,
              "Lover's voice alone: %d cries in two minutes, %.2f s long in the middle, %.1f %% of its power over 3150 Hz",
              lover.cries, (double)lover.cry_s, (double)(100.0f * lover.top));
        /* Raw's voice may be 3.5 dB under its band there: with every guitar of Raw's on a recorded string
         * (lead_test) it reads -2.9 dB by the fifth arrangement, and raised to the band's level it was too loud,
         * and the band went under it */
        CHECK(raw.front_db >= -3.5f && !raw.apart && !lover.apart,
              "Raw's voice against the rest of the band between 800 and 3150 Hz: %+.1f dB; the band's render is in another "
              "section than the voice's in %d blocks, Lover's in %d",
              (double)raw.front_db, raw.apart, lover.apart);
        printf("  Raw's voice: %d cries of %.2f s in the middle, %.1f %% over 3150 Hz, %+.1f dB against the band; Lover's: %d of "
               "%.2f s, %.1f %%, %+.1f dB\n",
               raw.cries, (double)raw.cry_s, (double)(100.0f * raw.top), (double)raw.front_db, lover.cries,
               (double)lover.cry_s, (double)(100.0f * lover.top), (double)lover.front_db);
    }

    /* Cosmic sings as Mare Cognitum's vocalist does: lines of words, one after
     * the other. In three of his songs a line lasts 2.5 to 4 s in the middle and has 1.6 to 2.4 syllables a
     * second; a cry of Burzum's or of Silencer's is one held syllable of 1.2 to 2 s. Two minutes of Cosmic's song
     * 0 are held to both figures, and Raw's voice and Lover's meet neither. He sings over the whole band and
     * never where it plays low: Cosmic's voice sounds in the VERSE, the CHORUS and the BLAST and in no other
     * section, each has a bar of rest in a row or more, and in each the voice is in front, at the level of the
     * rest of the band or over it between 800 and 3150 Hz */
    {
        static const int SUNG[3] = {SEC_VERSE, SEC_CHORUS, SEC_BLAST};
        int k, astray, sounds = 0;
        cosmic = voice_of(SUB_COSMIC, 0);
        for (k = 0; k < EN_NSECTIONS; k++)
            sounds += cosmic.in[k];
        astray = sounds - cosmic.in[SEC_VERSE] - cosmic.in[SEC_CHORUS] - cosmic.in[SEC_BLAST];
        CHECK(!astray && !cosmic.apart && cosmic.rest_bars >= 1.0f && cosmic.rest_bars < 99.0f,
              "Cosmic's voice alone: %d of its %d blocks outside the VERSE, the CHORUS and the BLAST; the sung section with "
              "the least rest has %.2f bars of it in a row; the band's render is in another section than the voice's in %d blocks",
              astray, sounds, (double)cosmic.rest_bars, cosmic.apart);
        /* Cosmic's voice may be 2.5 dB under its band there: with every guitar of Cosmic's on a recorded string
         * (lead_test), which has over half of its power between 800 and 3150 Hz, it reads -1.7 dB at the least, and
         * at that level it sits well in the band (Raw's voice raised to its band's level was too loud, and the
         * band went under it) */
        for (k = 0; k < 3; k++)
            CHECK(20 * cosmic.in[SUNG[k]] >= sounds && cosmic.mid_db[SUNG[k]] >= -2.5f,
                  "Cosmic's voice in the %s: %d of its %d blocks, %+.1f dB against the rest of the band between 800 and 3150 Hz",
                  EN_SEC_NAME[SUNG[k]], cosmic.in[SUNG[k]], sounds, (double)cosmic.mid_db[SUNG[k]]);
        printf("  Cosmic's voice against the band: %+.1f dB in the VERSE, %+.1f dB in the CHORUS, %+.1f dB in the BLAST; %.2f bars "
               "of rest at the least\n",
               (double)cosmic.mid_db[SEC_VERSE], (double)cosmic.mid_db[SEC_CHORUS], (double)cosmic.mid_db[SEC_BLAST],
               (double)cosmic.rest_bars);
        CHECK(cosmic.cries >= 10 && cosmic.cry_s >= 2.5f && cosmic.cry_s <= 4.0f && cosmic.syll_s >= 1.6f &&
                  cosmic.syll_s <= 2.4f,
              "Cosmic's voice alone: %d lines in two minutes, %.2f s long in the middle, %.2f syllables a second of voice",
              cosmic.cries, (double)cosmic.cry_s, (double)cosmic.syll_s);
        CHECK(raw.cry_s < 2.5f && lover.cry_s < 2.5f && raw.syll_s < 1.6f && lover.syll_s < 1.6f,
              "a cry of Raw's lasts %.2f s in the middle and has %.2f syllables a second of voice, of Lover's %.2f s and %.2f: "
              "Cosmic's lines are told from them by both",
              (double)raw.cry_s, (double)raw.syll_s, (double)lover.cry_s, (double)lover.syll_s);
        printf("  Cosmic's voice: %d lines of %.2f s in the middle, %.2f syllables a second (Raw's %.2f, Lover's %.2f)\n",
               cosmic.cries, (double)cosmic.cry_s, (double)cosmic.syll_s, (double)raw.syll_s, (double)lover.syll_s);
    }

    /* Cradle sings as Dani Filth does: gutturals that take turns with shrieks. In
     * three of his songs the low register is 26 to 38 % of his voice and the register changes each 2.4 to 4.7 s
     * of voice, and two minutes of Cradle's song 0 are held to both. Each register is in front where its power
     * is, as it is heard, with its reverb: the guttural between 300 and 800 Hz, the shriek between 800 and
     * 3150 Hz */
    {
        const voice_t heard = voice_of(SUB_CRADLE, 1);
        cradle = voice_of(SUB_CRADLE, 0);
        CHECK(cradle.cries >= 12 && cradle.low_share >= 0.26f && cradle.low_share <= 0.38f && cradle.turn_s >= 2.4f &&
                  cradle.turn_s <= 4.7f,
              "Cradle's voice alone: %d cries in two minutes, %.0f %% of it in the low register, a change of register each "
              "%.1f s of voice",
              cradle.cries, (double)(100.0f * cradle.low_share), (double)cradle.turn_s);
        CHECK(heard.low_front_db >= 0.0f && heard.low_front_db < 99.0f && heard.high_front_db >= 0.0f &&
                  heard.high_front_db < 99.0f && !heard.apart,
              "Cradle's voice with its reverb against the rest of the band: the guttural %+.1f dB between 300 and 800 Hz, the "
              "shriek %+.1f dB between 800 and 3150 Hz; the band's render is in another section than the voice's in %d blocks",
              (double)heard.low_front_db, (double)heard.high_front_db, heard.apart);
        printf("  Cradle's voice: %d cries, %.0f %% low, a change each %.1f s of voice; with its reverb the guttural %+.1f dB "
               "against the band and the shriek %+.1f dB, dry %+.1f and %+.1f\n",
               cradle.cries, (double)(100.0f * cradle.low_share), (double)cradle.turn_s, (double)heard.low_front_db,
               (double)heard.high_front_db, (double)cradle.low_front_db, (double)cradle.high_front_db);
    }

    /* Cradle's syllables keep their note until a breath or a change of register:
     * each falls under two semitones at its end, and the next one, which comes with no breath seven times in ten,
     * starts on the note again. Two minutes of song 0, the voice alone and dry, read in windows of 46 ms. A
     * stretch is windows that sound in one register: it ends at the first window in the other register, or at
     * three in a row that do not sound (0.14 s: a breath is twice that, the dip between two joined syllables a
     * sixteenth). Its note is the middle pitch of the first five windows after its first in which a pitch is
     * found. The throat moves its pitch by a semitone from one window to the next, so a window is under its note
     * when three of the last five pitches read are over three semitones under it: no more than a twentieth of
     * them are. With each syllable starting where the last one's fall ended, a twelfth were */
    {
        static const int off[8] = {P_GUITAR, P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_REVERB, P_ECHO, P_KVLT};
        enum { N = 2048, WINDOWS = 120 * 44100 / N };
        static float x[N], pitch[WINDOWS], pw[WINDOWS];
        static uint8_t low[WINDOWS];
        filt_t lp800, hp800, lp3150;
        float loudest = 0.0f, first[5], note = 0.0f;
        int w, k, j, at = -1, quiet = 0, got = 0, read = 0, under = 0, fell[5] = {0}, pitches = 0;
        filt_set(&lp800, 800.0f, 0);
        filt_set(&hp800, 800.0f, 1);
        filt_set(&lp3150, 3150.0f, 0);
        en_init();
        en_seed(0u);
        preset(SUB_CRADLE);
        for (k = 0; k < 8; k++)
            en_set(off[k], 0);
        en_play(1);
        for (w = 0; w < WINDOWS; w++) {
            float sq_under = 0.0f, sq_mid = 0.0f;
            pw[w] = 0.0f;
            for (k = 0; k < N; k += 256) {
                en_render(buf, 256, 2048);
                for (j = 0; j < 256; j++) {
                    const float s = (float)(buf[2 * j] + buf[2 * j + 1]) / 16777216.0f, u = filt_run(&lp800, s);
                    const float m = filt_run(&lp3150, filt_run(&hp800, s));
                    x[k + j] = s;
                    pw[w] += s * s;
                    sq_under += u * u;
                    sq_mid += m * m;
                }
            }
            pitch[w] = pitch_of(x, N);
            low[w] = sq_under > sq_mid;
            if (pw[w] > loudest)
                loudest = pw[w];
        }
        for (w = 0; w < WINDOWS; w++) {
            float st;
            if (pw[w] <= 0.0025f * loudest) {
                if (++quiet == 3)
                    at = -1;
                continue;
            }
            quiet = 0;
            if (at < 0 || low[w] != low[at]) { /* a stretch starts */
                at = w;
                got = pitches = 0;
                continue;
            }
            if (pitch[w] <= 0.0f)
                continue;
            if (got < 5) {
                for (k = got++; k > 0 && first[k - 1] > pitch[w]; k--) /* kept in order */
                    first[k] = first[k - 1];
                first[k] = pitch[w];
                if (got == 5)
                    note = first[2];
                continue;
            }
            st = pitch[w] - note;
            st += st < -9.0f ? 12.0f : st > 9.0f ? -12.0f : 0.0f; /* an octave off is the reader's, not the voice's */
            fell[pitches++ % 5] = st < -3.0f;
            if (pitches >= 5) {
                read++;
                under += fell[0] + fell[1] + fell[2] + fell[3] + fell[4] >= 3;
            }
        }
        CHECK(read >= 200 && 20 * under <= read,
              "Cradle's voice alone: %d of %d windows of 46 ms are over three semitones under the note their stretch started on",
              under, read);
        printf("  Cradle's voice alone: %d of %d windows of 46 ms are over three semitones under the note their stretch "
               "started on\n", under, read);
    }

    /* Hellenic sings as Sakis Tolis of Rotting Christ does: a low rasp that barks
     * short lines of words, fast. In the three songs his voice was set to a line lasts 1.48 to 1.60 s in the
     * middle and has 3.2 to 3.74 syllables a second, and 74 to 84 % of his voice is in the low register (more
     * power under 800 Hz than between 800 and 3150 Hz); the test asks for 74 % or more.
     * Two minutes of Hellenic's song 0 are held to the three figures. Raw's voice,
     * Lover's and Cosmic's meet none of them, and Cradle's, whose gutturals take turns with shrieks, is not as
     * low. He sings over the whole band: Hellenic's voice sounds in the VERSE, the CHORUS and the BLAST (and in
     * an INTRO's last bars) and in no other section; each has a rest of 0.85 bars in a row or more (his rests
     * are 1.5 to 3.4 s, and a bar at Hellenic's Tempo is 1.76 s); and in each the voice is in front
     * where its power is, at the level of the rest of the band or over it between 300 and 800 Hz */
    {
        static const int SUNG[3] = {SEC_VERSE, SEC_CHORUS, SEC_BLAST};
        const voice_t hellenic = voice_of(SUB_HELLENIC, 0);
        int k, astray, sounds = 0;
        for (k = 0; k < EN_NSECTIONS; k++)
            sounds += hellenic.in[k];
        astray = sounds - hellenic.in[SEC_INTRO] - hellenic.in[SEC_VERSE] - hellenic.in[SEC_CHORUS] - hellenic.in[SEC_BLAST];
        CHECK(hellenic.cries >= 12 && hellenic.cry_s >= 1.48f && hellenic.cry_s <= 1.60f && hellenic.syll_s >= 3.2f &&
                  hellenic.syll_s <= 3.74f && hellenic.low_share >= 0.74f,
              "Hellenic's voice alone: %d lines in two minutes, %.2f s long in the middle, %.2f syllables a second of voice, "
              "%.0f %% of it in the low register",
              hellenic.cries, (double)hellenic.cry_s, (double)hellenic.syll_s, (double)(100.0f * hellenic.low_share));
        CHECK(raw.cry_s < 1.48f && lover.cry_s > 1.60f && cosmic.cry_s > 1.60f && raw.syll_s < 3.2f && lover.syll_s < 3.2f &&
                  cosmic.syll_s < 3.2f && raw.low_share < 0.74f && lover.low_share < 0.74f && cosmic.low_share < 0.74f &&
                  cradle.low_share < 0.74f,
              "Hellenic's lines are told from the other voices: a cry of Raw's lasts %.2f s, of Lover's %.2f s, of Cosmic's "
              "%.2f s; they have %.2f, %.2f and %.2f syllables a second; %.0f, %.0f and %.0f %% of them is in the low "
              "register, and %.0f %% of Cradle's",
              (double)raw.cry_s, (double)lover.cry_s, (double)cosmic.cry_s, (double)raw.syll_s, (double)lover.syll_s,
              (double)cosmic.syll_s, (double)(100.0f * raw.low_share), (double)(100.0f * lover.low_share),
              (double)(100.0f * cosmic.low_share), (double)(100.0f * cradle.low_share));
        CHECK(!astray && !hellenic.apart && hellenic.rest_bars >= 0.85f && hellenic.rest_bars < 99.0f,
              "Hellenic's voice alone: %d of its %d blocks outside the INTRO, the VERSE, the CHORUS and the BLAST; the sung "
              "section with the least rest has %.2f bars of it in a row; the band's render is in another section than the "
              "voice's in %d blocks",
              astray, sounds, (double)hellenic.rest_bars, hellenic.apart);
        for (k = 0; k < 3; k++)
            CHECK(20 * hellenic.in[SUNG[k]] >= sounds && hellenic.low_db[SUNG[k]] >= 0.0f,
                  "Hellenic's voice in the %s: %d of its %d blocks, %+.1f dB against the rest of the band between 300 and 800 Hz",
                  EN_SEC_NAME[SUNG[k]], hellenic.in[SUNG[k]], sounds, (double)hellenic.low_db[SUNG[k]]);
        printf("  Hellenic's voice: %d lines of %.2f s in the middle, %.2f syllables a second, %.0f %% low; against the band "
               "%+.1f dB in the VERSE, %+.1f dB in the CHORUS, %+.1f dB in the BLAST; %.2f bars of rest at the least\n",
               hellenic.cries, (double)hellenic.cry_s, (double)hellenic.syll_s, (double)(100.0f * hellenic.low_share),
               (double)hellenic.low_db[SEC_VERSE], (double)hellenic.low_db[SEC_CHORUS], (double)hellenic.low_db[SEC_BLAST],
               (double)hellenic.rest_bars);
    }

    /* Gaze sings as Deafheaven does: shrieks in its heavy sections, the CHORUS and
     * the BLAST, and a clean voice in its light ones, the VERSE and the BREAK, never both at once and neither all
     * the time. In two minutes of song 0 the voice sounds in those four sections and in no other; it is the clean
     * voice in the light ones (a sung note at about 220 Hz: over a fifth of its power is under 300 Hz) and the
     * shriek in the heavy ones (under a twentieth); each sung section has a bar of rest in a row or more; and each
     * voice is in front where its power is, as it is heard, with its reverb: the clean voice between 300 and
     * 800 Hz, the shriek between 800 and 3150 Hz */
    {
        static const int LIGHT[2] = {SEC_VERSE, SEC_BREAK}, HEAVY[2] = {SEC_CHORUS, SEC_BLAST};
        const voice_t gaze = voice_of(SUB_GAZE, 2);
        int k, astray = 0, sounds = 0;
        for (k = 0; k < EN_NSECTIONS; k++) {
            sounds += gaze.in[k];
            if (k != SEC_VERSE && k != SEC_BREAK && k != SEC_CHORUS && k != SEC_BLAST)
                astray += gaze.in[k];
        }
        CHECK(gaze.cries >= 12 && !astray && !gaze.apart,
              "Gaze's voice alone: %d cries in two minutes, %d of its %d blocks outside the VERSE, the BREAK, the CHORUS and "
              "the BLAST; the band's render is in another section than the voice's in %d blocks",
              gaze.cries, astray, sounds, gaze.apart);
        for (k = 0; k < 2; k++) {
            CHECK(20 * gaze.in[LIGHT[k]] >= sounds && gaze.deep[LIGHT[k]] > 0.2f && gaze.low_db[LIGHT[k]] >= 0.0f,
                  "Gaze's voice in the %s: %d of its %d blocks, %.0f %% of its power under 300 Hz (a clean voice: over 20), "
                  "%+.1f dB against the rest of the band between 300 and 800 Hz with its reverb",
                  EN_SEC_NAME[LIGHT[k]], gaze.in[LIGHT[k]], sounds, (double)(100.0f * gaze.deep[LIGHT[k]]),
                  (double)gaze.low_db[LIGHT[k]]);
            CHECK(20 * gaze.in[HEAVY[k]] >= sounds && gaze.deep[HEAVY[k]] < 0.05f && gaze.mid_db[HEAVY[k]] >= 0.0f,
                  "Gaze's voice in the %s: %d of its %d blocks, %.0f %% of its power under 300 Hz (a shriek: under 5), "
                  "%+.1f dB against the rest of the band between 800 and 3150 Hz with its reverb",
                  EN_SEC_NAME[HEAVY[k]], gaze.in[HEAVY[k]], sounds, (double)(100.0f * gaze.deep[HEAVY[k]]),
                  (double)gaze.mid_db[HEAVY[k]]);
        }
        CHECK(gaze.rest_bars >= 1.0f && gaze.rest_bars < 99.0f,
              "Gaze's voice alone: the sung section with the least rest has %.2f bars of it in a row", (double)gaze.rest_bars);
        printf("  Gaze's voice: clean in the VERSE (%.0f %% under 300 Hz, %+.1f dB against the band with its reverb) and the BREAK "
               "(%.0f %%, %+.1f dB), a shriek in the CHORUS (%.0f %%, %+.1f dB) and the BLAST (%.0f %%, %+.1f dB); %.2f bars of "
               "rest at the least\n",
               (double)(100.0f * gaze.deep[SEC_VERSE]), (double)gaze.low_db[SEC_VERSE], (double)(100.0f * gaze.deep[SEC_BREAK]),
               (double)gaze.low_db[SEC_BREAK], (double)(100.0f * gaze.deep[SEC_CHORUS]), (double)gaze.mid_db[SEC_CHORUS],
               (double)(100.0f * gaze.deep[SEC_BLAST]), (double)gaze.mid_db[SEC_BLAST], (double)gaze.rest_bars);
    }

    /* A stop ends Gaze's clean voice with the song: the voice is heard alone in a VERSE for a quarter of a second,
     * the song stops, and from half a second after that nothing sounds */
    {
        static const int off[8] = {P_GUITAR, P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_REVERB, P_ECHO, P_KVLT};
        float top = 0.0f, after = 0.0f;
        int k, j, sang = 0;
        en_init();
        en_seed(0u);
        preset(SUB_GAZE);
        for (k = 0; k < 8; k++)
            en_set(off[k], 0);
        en_set(P_SHRIEK, 100);
        en_play(1);
        for (k = 0; k < 60 * 172 + 172; k++) { /* a minute at the most, then a second stopped */
            float sq = 0.0f;
            if (sang == 43) {
                en_play(0);
                sang = 44 + 172; /* the blocks still to render, counted down to 44 */
            }
            en_render(buf, 256, 2048);
            for (j = 0; j < 512; j++)
                sq += (float)buf[j] / 8388608.0f * ((float)buf[j] / 8388608.0f);
            if (sang < 43) {
                sang = (en_section == SEC_VERSE && sq > 1e-6f) ? sang + 1 : 0;
                if (sq > top)
                    top = sq;
            } else if (--sang < 44 + 86) {
                if (sq > after)
                    after = sq;
                if (sang == 44)
                    break;
            }
        }
        CHECK(sang == 44 && after < 1e-6f * top,
              "Gaze's clean voice at a stop: heard in a VERSE and stopped (%s); from half a second after the stop its loudest "
              "block has %.1e of the power of its loudest block before",
              sang == 44 ? "yes" : "no", (double)(after / (top + 1e-20f)));
    }

    /* The shriek of a preset that has a singer is the band's voice, and it is in the song where a singer is.
     * Measured on three of Silencer's songs and on Burzum's "Det som en gang var": a phrase starts every 4 bars,
     * lasts about 2 and rests for the others; the intro and whole passages have no voice. Lover sings the VERSE,
     * the CHORUS and a BLAST with phrases of about 2 bars, Raw the VERSE and the BLAST with phrases of about 2.5.
     * With Shriek at 100, where every round of the riff is sung, and the rest of the band at 0, in three minutes
     * of a song at 120 BPM (a bar is 2 s, 344 blocks of 256 frames) and with Tempo at 200 (207 blocks):
     * - the voice sounds in the sections the preset sings, or in the last bars of an INTRO, and nowhere else;
     * - outside the INTRO a phrase starts in the first beat of a round of four bars counted from the section's
     *   start, and lasts as many bars as the preset's phrase; the INTRO's is one cry of no more than a bar and
     *   a quarter;
     * - a cry lasts 0.3 to 5.5 s in Lover and 0.3 to 3.5 s in Raw.
     * Cradle sings the VERSE, the BRIDGE, the CHORUS and the BLAST with phrases of about 3 bars, as Dani Filth
     * does: his voice is in three fifths of a song. Its syllables come with no
     * breath, so a cry here is a row of them: one syllable of 0.15 s at the least, the whole phrase at the most.
     * A cry is the blocks over a twentieth of the loudest block, to the first seventeen in a row under it (a
     * tenth of a second: a breath is three times that); a phrase is the same to the first 1.5 s under it (0.7 s
     * in Cradle, whose breaths are under half a second and whose phrases leave under a bar of rest), which no
     * breath is and every rest between two phrases is over.
     * Gaze sings the VERSE and the BREAK clean and shrieks the CHORUS and the BLAST, as Deafheaven does,
     * with phrases of about 2.5 bars and no voice in an INTRO. A cry of its clean
     * voice is a breath: 1 to 2.1 s, and a phrase's last may be cut by its end; a cry of its shriek is a row of
     * syllables, one of 0.15 s at the least, the whole phrase at the most. Its phrases end at 1.2 s of silence
     * (a breath of its shriek is under 0.95 s, and the rest after a phrase of 2.75 bars at 200 BPM is 1.35 s).
     * Cosmic sings the VERSE, the CHORUS and the BLAST with phrases of about 2.25 bars and has no voice in an
     * INTRO, as Mare Cognitum's vocalist sings. A phrase of it is one line, a
     * row of syllables with no breath, so a cry is the whole phrase: held to 2 s at the least (2 bars at
     * 200 BPM, less the first sixteenth, are 2.3 s) and to 5.5 s at the most (2.5 bars at 120 BPM, and the
     * third of a second its voice takes to die away, are 5.3 s).
     * Hellenic sings the VERSE, the CHORUS and the BLAST, as Sakis Tolis sings over the whole band.
     * A phrase of it is one line of under a bar, a row of syllables with no
     * breath, so a cry is the whole phrase, and it comes round every two bars, not four: in the first beat of
     * the riff's first bar and of its third */
    {
        static const int off[8] = {P_GUITAR, P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_REVERB, P_ECHO, P_KVLT};
        static const struct {
            int piece;
            unsigned sung;
            float least_bars, most_bars;
            int cry_least, cry_most, rest;
            float round_bars; /* a phrase comes round with this many bars of the riff */
        } SINGS[6] = {{SUB_DSBM, 1u << SEC_VERSE | 1u << SEC_CHORUS | 1u << SEC_BLAST | 1u << SEC_INTRO, 1.5f, 2.6f, 51, 947, 258, 4.0f},
                      {SUB_RAW, 1u << SEC_VERSE | 1u << SEC_BLAST | 1u << SEC_INTRO, 2.0f, 3.1f, 51, 603, 258, 4.0f},
                      {SUB_CRADLE, 1u << SEC_VERSE | 1u << SEC_BRIDGE | 1u << SEC_CHORUS | 1u << SEC_BLAST | 1u << SEC_INTRO,
                       2.1f, 3.3f, 26, 1150, 120, 4.0f}, /* a phrase of 2.6 bars may end in a breath of half a second */
                      {SUB_GAZE, 1u << SEC_VERSE | 1u << SEC_BREAK | 1u << SEC_CHORUS | 1u << SEC_BLAST, 1.7f, 3.1f, 26, 990, 200, 4.0f},
                      {SUB_COSMIC, 1u << SEC_VERSE | 1u << SEC_CHORUS | 1u << SEC_BLAST, 1.8f, 2.9f, 345, 947, 200, 4.0f},
                      /* a line of 11 to 14 sixteenths and the fifth of a second it takes to fall under the
                       * line: 0.75 to 1.25 bars, 1 to 2.3 s. A phrase ends at 0.58 s of silence: the rest after
                       * a line is 1 s at the least */
                      {SUB_HELLENIC, 1u << SEC_VERSE | 1u << SEC_CHORUS | 1u << SEC_BLAST | 1u << SEC_INTRO, 0.75f, 1.25f, 172, 400,
                       100, 2.0f}};
        enum { BLOCKS = 180 * 44100 / 256, BREATH = 17 };
        static float level[BLOCKS];
        static uint8_t in_sec[BLOCKS];
        static int sec_at[BLOCKS]; /* the block at which the section that plays began */
        int tempo, s;
        for (s = 0; s < 6; s++)
        for (tempo = 120; tempo <= 200; tempo += 80) {
            const char *const name = en_piece_name(SINGS[s].piece);
            const float bar_blocks = 44100.0f * 240.0f / ((float)tempo * 256.0f);
            /* The silence a phrase ends at is no longer than the rest the preset's longest phrase leaves in its round:
             * at 200 BPM a phrase of Raw's over 2.75 bars leaves under 1.5 s, and was read as one phrase of 6.4 bars with
             * the next. 22 of 32 Raw songs had one before a song drew any arrangement; song 0 had none, by its draws.
             * It is shorter than the preset's own for Raw and for Gaze at 200 BPM (0.9 bars, 1.08 s, where they have
             * 1.5 and 1.16 s) and for no other preset or tempo */
            const int room = (int)((SINGS[s].round_bars - SINGS[s].most_bars) * bar_blocks);
            const int rest = SINGS[s].rest < room ? SINGS[s].rest : room;
            float top = 0.0f, worst_start = 0.0f;
            int phrases = 0, shortest = BLOCKS, longest = 0, len = 0, quiet = 0, k, j, first = 0;
            int screams = 0, s_shortest = BLOCKS, s_longest = 0, s_len = 0, astray = 0, late = 0, intro_long = 0;
            /* song 0 with the INTRO it drew among six: an INTRO with a cry in its last bar (Cradle's sixth, Hellenic's
             * fifth, Lover's fourth) has the VERSE's first phrase before that cry's rest is over, and the two read as one */
            intro_of_six();
            en_init();
            en_seed(0u);
            preset(SINGS[s].piece);
            for (k = 0; k < 8; k++)
                en_set(off[k], 0);
            en_set(P_SHRIEK, 100);
            en_set(P_TEMPO, tempo);
            en_play(1);
            for (k = 0; k < BLOCKS; k++) {
                float sq = 0.0f;
                en_render(buf, 256, 2048);
                for (j = 0; j < 512; j++)
                    sq += (float)buf[j] / 8388608.0f * ((float)buf[j] / 8388608.0f);
                level[k] = sqrtf(sq / 512.0f);
                in_sec[k] = en_section;
                sec_at[k] = (k && in_sec[k] == in_sec[k - 1]) ? sec_at[k - 1] : k;
                if (level[k] > top)
                    top = level[k];
            }
            for (k = 0; k < BLOCKS; k++) {
                if (level[k] > 0.05f * top) {
                    if (!(SINGS[s].sung >> in_sec[k] & 1u))
                        astray++;
                    if (!len) {
                        first = k;
                        if (in_sec[k] != SEC_INTRO) { /* where in the riff's four bars it starts, in sixteenths */
                            const float at = fmodf((float)(k - sec_at[k]), SINGS[s].round_bars * bar_blocks) * 16.0f / bar_blocks;
                            if (at > worst_start) worst_start = at;
                            if (at < 0.5f || at > 3.5f) late++;
                        }
                    }
                    len += quiet + 1;
                    s_len += (quiet < BREATH ? quiet : 0) + 1;
                    quiet = 0;
                    continue;
                }
                if (!len)
                    continue;
                quiet++;
                if (quiet == BREATH) {
                    screams++;
                    if (s_len < s_shortest) s_shortest = s_len;
                    if (s_len > s_longest) s_longest = s_len;
                    s_len = 0;
                } else if (quiet == rest) {
                    if (in_sec[first] == SEC_INTRO) {
                        if ((float)len > 1.25f * bar_blocks) intro_long++;
                    } else {
                        phrases++;
                        if (len < shortest) shortest = len;
                        if (len > longest) longest = len;
                    }
                    len = quiet = 0;
                }
            }
            CHECK(top > 0.0f && phrases >= 6 && (float)shortest >= SINGS[s].least_bars * bar_blocks &&
                      (float)longest <= SINGS[s].most_bars * bar_blocks && !intro_long,
                  "%s's shriek alone at %d BPM: %d phrases in three minutes, the shortest %.2f bars and the longest %.2f; "
                  "%d in an INTRO over a bar and a quarter",
                  name, tempo, phrases, (double)((float)shortest / bar_blocks), (double)((float)longest / bar_blocks), intro_long);
            CHECK(!astray && !late,
                  "%s's shriek alone at %d BPM: %d blocks of it outside the sections it sings and the INTRO; %d phrases not "
                  "in the first beat of a round of %.0f bars of the riff (the latest %.2f sixteenths in)",
                  name, tempo, astray, late, (double)SINGS[s].round_bars, (double)worst_start);
            CHECK(screams >= phrases && s_shortest >= SINGS[s].cry_least && s_longest <= SINGS[s].cry_most,
                  "%s's shriek alone at %d BPM: %d cries in %d phrases, the shortest %.2f s and the longest %.2f", name, tempo,
                  screams, phrases, (double)((float)s_shortest * 256.0f / 44100.0f),
                  (double)((float)s_longest * 256.0f / 44100.0f));
            printf("  %s's shriek alone at %d BPM: %d cries of %.2f to %.2f s in %d phrases of %.2f to %.2f bars, the latest "
                   "%.2f sixteenths into a round of %.0f bars of the riff\n",
                   name, tempo, screams, (double)((float)s_shortest * 256.0f / 44100.0f),
                   (double)((float)s_longest * 256.0f / 44100.0f), phrases, (double)((float)shortest / bar_blocks),
                   (double)((float)longest / bar_blocks), (double)worst_start, (double)SINGS[s].round_bars);
        }
    }

    /* A voice cracks in two ways, a fourth to a fifth over its note for a tenth of a second each time. A cry of
     * Raw's or of Gaze's shriek may start cracked, as Burzum's and Deafheaven's do. And Lover's cracks within a
     * cry, the voice that was kept with it. No other voice cracks within a cry, and Cosmic's, Cradle's and
     * Hellenic's never crack: their singers hold their note. Two minutes of each
     * preset's song 0. A crack is read from the engine (en_test_crack()), not from the audio: in voices this
     * dirty pitch_of() found none of Cosmic's 11 in windows of 23 ms, and read 17 where there was none. One that
     * comes in the block a cry starts in is counted as a start. The engine draws a phrase's first cry and that
     * cry's first sixteenth in one step, so a crack drawn within a cry there is counted as a start too: Lover's
     * starts are not held to a figure, and a voice with no crack within a cry has none of those. Each voice
     * must have sung 10 cries or more, or the count of its cracks says nothing */
    {
        int piece, k;
        for (piece = 0; piece < EN_NPIECES; piece++) {
            const int starts_cracked = piece == SUB_RAW || piece == SUB_GAZE;
            int within = 0, starts = 0, cries = 0, cry = 0, last_cry = 0;
            float last = 0.0f;
            en_init();
            en_seed(0u);
            preset(piece);
            en_play(1);
            for (k = 0; k < 120 * 44100 / 256; k++) {
                float crack;
                en_render(buf, 256, 2048);
                crack = en_test_crack(&cry);
                cries += cry > last_cry;
                if (crack > 0.2f && last < 0.2f) {
                    if (cry > last_cry)
                        starts++;
                    else
                        within++;
                }
                last = crack;
                last_cry = cry;
            }
            CHECK(cries >= 10, "%s's voice sings %d cries in two minutes", en_piece_name(piece), cries);
            if (piece == SUB_DSBM)
                CHECK(within >= 1, "Lover's voice cracks %d times within a cry in two minutes: it is the one that does", within);
            else
                CHECK(!within && (starts_cracked ? starts >= 1 : !starts),
                      "%s's voice in two minutes: %d cracks within a cry, where none is drawn, and %d cries that start "
                      "cracked, where %s", en_piece_name(piece), within, starts,
                      starts_cracked ? "one in four or five does" : "none does");
            printf("  %s's voice: %d cracks within a cry and %d cries that start cracked, of %d cries in two minutes\n",
                   en_piece_name(piece), within, starts, cries);
        }
        en_test_arr(chosen);
    }
}

int main(int argc, char **argv)
{
    int pcs[4], n, i;
    char name[16];
    const int main_only = argc > 1 && !strcmp(argv[1], "main"); /* bm_test main [N]: without the suites below that run alone */

    if (argc > 1 && atoi(argv[argc - 1]) > 0) { /* bm_test [keys | lead | vocals] N: with the N-th arrangement of each block */
        chosen = atoi(argv[argc - 1]);
        en_test_arr(chosen);
    }
    if (argc > 1 && !strcmp(argv[1], "keys")) { /* bm_test keys: the keys' tests alone */
        chord_keys_test();
        key_held_test();
        chord_types_test();
        black_heard_test();
        printf(fails ? "bm keys: %d FAILED\n" : "bm keys: ok\n", fails);
        return fails != 0;
    }
    if (argc > 1 && !strcmp(argv[1], "lead")) { /* bm_test lead: the guitars that play one line alone */
        lead_test();
        printf(fails ? "bm lead: %d FAILED\n" : "bm lead: ok\n", fails);
        return fails != 0;
    }
    if (argc > 1 && !strcmp(argv[1], "intros")) { /* bm_test intros: the INTROs' tests alone */
        intros_test();
        printf(fails ? "bm intros: %d FAILED\n" : "bm intros: ok\n", fails);
        return fails != 0;
    }
    if (argc > 1 && !strcmp(argv[1], "arr")) { /* bm_test arr: the arrangements' tests alone */
        arrangements_test();
        printf(fails ? "bm arr: %d FAILED\n" : "bm arr: ok\n", fails);
        return fails != 0;
    }
    if (argc > 1 && !strcmp(argv[1], "detours")) { /* bm_test detours: the buildups' and the breakdowns' tests alone */
        detours_test();
        printf(fails ? "bm detours: %d FAILED\n" : "bm detours: ok\n", fails);
        return fails != 0;
    }
    if (argc > 1 && !strcmp(argv[1], "vocals")) { /* bm_test vocals: the singers' tests alone */
        vocals_test();
        printf(fails ? "bm vocals: %d FAILED\n" : "bm vocals: ok\n", fails);
        return fails != 0;
    }

    /* Scales & chords */
    {
        int st[12];
        CHECK(en_scale(EN_MODE_POOL[MODE_AEOLIAN], st) == 7 && st[2] == 3 && st[5] == 8, "Aeolian steps");
        CHECK(en_scale(EN_MODE_POOL[MODE_HARM_MIN], st) == 7 && st[6] == 11, "Harmonic minor leading tone");
        CHECK(en_scale(EN_MODE_POOL[MODE_DIM], st) == 8, "Diminished has 8 notes");
        CHECK(en_scale(0, st) == 1, "root always present");
    }
    n = en_chord_tones(EN_MODE_POOL[MODE_AEOLIAN], 4, 0, pcs);
    CHECK(n == 4 && pcs[0] == 4 && pcs[1] == 7 && pcs[2] == 11, "E Aeolian i = Em7");
    CHECK(!strcmp(en_chord_name(pcs, n, name), "Em7"), "name %s", name);

    /* Param text formatting */
    {
        char t[12];
        en_param_text(P_GVOIC, GV_HARM3, t);
        CHECK(!strcmp(t, "3rd"), "gvoic 3rd: %s", t);
        en_param_text(P_DSTYLE, DS_DBEAT, t);
        CHECK(!strcmp(t, "D-Beat"), "dstyle dbeat: %s", t);
        en_param_text(P_SOCT, 1, t);
        CHECK(!strcmp(t, "+1"), "soct +1: %s", t);
        en_param_text(P_FORM, 0, t);
        CHECK(!strcmp(t, "4b"), "form 0: %s", t);
        en_param_text(P_SCOL, 2, t); /* 2 is what a project saved with Dungeon holds: it opens on the piano */
        CHECK(!strcmp(t, "Piano"), "Colour 2: %s", t);
    }

    /* The sixth preset is DSBM: 120 BPM in A Aeolian, with Kvlt at 25 at most (above it the level dips now and then) */
    {
        int16_t par[P_NPARAMS];
        uint16_t pool;
        en_piece(5, par, &pool);
        CHECK(!strcmp(en_piece_name(5), "Lover"), "the sixth preset is %s", en_piece_name(5));
        CHECK(par[P_TEMPO] == 120 && par[P_ROOT] == 9 && par[P_MODE] == MODE_AEOLIAN && pool == EN_MODE_POOL[MODE_AEOLIAN],
              "DSBM's recipe: Tempo %d, Root %d, Mode %d, scale 0x%03x", par[P_TEMPO], par[P_ROOT], par[P_MODE], pool);
        CHECK(par[P_KVLT] <= 25, "DSBM's recipe has Kvlt at %d", par[P_KVLT]);
    }

    /* Silent before play */
    en_init();
    peak = sum2 = 0.0f;
    run(0.5f);
    CHECK(peak == 0.0f, "silent before play (%f)", (double)peak);

    /* Every single one of the 6 Black Metal subgenre presets renders cleanly, bounded, no NaN */
    for (i = 0; i < EN_NPIECES; i++) {
        int16_t par[P_NPARAMS];
        uint16_t pool;
        int p;
        en_init();
        en_subgenre(i);
        en_piece(i, par, &pool);
        for (p = 0; p < P_NPARAMS; p++)
            en_set(p, par[p]);
        en_pool(pool);
        en_regrow();
        en_play(1);
        peak = sum2 = 0.0f;
        run(10.0f);
        CHECK(!bad, "preset %s produced NaN", en_piece_name(i));
        CHECK(peak > 0.04f && peak < 1.0f, "preset %s peak %f out of range", en_piece_name(i), (double)peak);
        printf("  preset %d %-8s: peak %.3f, rms %.4f, bars %u, sec %s\n", i, en_piece_name(i),
               (double)peak, (double)sqrtf(sum2 / (10.0f * 44100.0f * 2.0f)), en_bars / 16u,
               EN_SEC_NAME[en_section]);
    }

    /* A song in DSBM, four songs once through: 120 BPM in A Aeolian in every bar, and every bar on the chord of
     * A, D, E or F (i, iv, v, VI: the relative major, C, and its dominant, G, make the song sound happy). The first
     * bar of a VERSE and of a CHORUS is a d-beat in double time (the kick on 1, the snare on each offbeat, the kick
     * again before and after the second), and of a BRIDGE and of a DRIFT has the snare on 3 alone
     * (the half-time drag). A VERSE is twelve bars and plays one riff three times: each bar from its fifth
     * shows the riff of four bars before, and the left guitar is on the notes it had then, sixteenth by
     * sixteenth, so no turnaround takes a bar's place. A fill may change a bar's second half, never a section's
     * first bar. The BREAK's last bar is on the chord of A */
    {
        int seed, k, n, s;
        for (seed = 0; seed < 4; seed++) {
            int8_t riff[16][EN_NRIFF];
            uint8_t notes[16][16];
            int seen[EN_NSECTIONS] = {0}, bars = 0, pos = 0;
            uint32_t b0;
            en_init();
            en_seed((uint32_t)seed);
            preset(SUB_DSBM);
            en_play(1);
            run(0.5f);
            b0 = en_bars;
            run(4.0f);
            n = (int)(en_bars - b0);
            CHECK(n >= 31 && n <= 33, "DSBM, song %d: %d sixteenths in four seconds, and 120 BPM has 32", seed, n);
            song_start(SUB_DSBM, seed);
            for (k = 0; k < 200 && !(pos == 11 && en_form_pos == 1); k++) {
                const uint8_t was = en_section;
                uint8_t heard[16];
                for (s = 0; s < 16; s++) {
                    step();
                    heard[s] = en_gtr_pc_l;
                }
                if (en_form_pos == pos) {
                    bars++;
                } else { /* a section's first bar: `bars` counted the section before */
                    CHECK(was != SEC_VERSE || bars == 11, "DSBM, song %d: a VERSE of %d bars, not twelve", seed, bars + 1);
                    bars = 0;
                    pos = en_form_pos;
                }
                CHECK(en_sounding(P_TEMPO) == 120 && en_sounding(P_ROOT) == 9 && en_sounding_pool() == EN_MODE_POOL[MODE_AEOLIAN],
                      "DSBM, song %d, bar %d: Tempo %d, Root %d, scale 0x%03x", seed, k, en_sounding(P_TEMPO), en_sounding(P_ROOT),
                      en_sounding_pool());
                CHECK(en_chord_root == 9 || en_chord_root == 2 || en_chord_root == 4 || en_chord_root == 5,
                      "DSBM, song %d, bar %d (%s): the chord's root is %u, not A, D, E or F", seed, k, EN_SEC_NAME[en_section], en_chord_root);
                if (bars == 0) {
                    const uint16_t snare = en_drum_pat[1];
                    seen[en_section]++;
                    if (en_section == SEC_VERSE || en_section == SEC_CHORUS)
                        CHECK(en_drum_pat[0] == 0x2929u && snare == 0x4444u,
                              "DSBM, song %d: the first bar of a %s has the kick on 0x%04x and the snare on 0x%04x, not a d-beat", seed,
                              EN_SEC_NAME[en_section], en_drum_pat[0], snare);
                    if (en_section == SEC_BRIDGE || en_section == SEC_DRIFT)
                        CHECK(snare == 0x0100u, "DSBM, song %d: the first bar of a %s has the snare on 0x%04x, not on 3 alone", seed,
                              EN_SEC_NAME[en_section], snare);
                }
                if (en_section == SEC_BREAK && bars == 3) /* bII and i stabs, whatever chord the progression ends on */
                    CHECK(en_chord_root == 9, "DSBM, song %d: the last bar of the BREAK is on chord root %u, not on A", seed, en_chord_root);
                if (en_section == SEC_VERSE && bars < 16) {
                    memcpy(riff[bars], (const void *)en_riff_step, EN_NRIFF);
                    memcpy(notes[bars], heard, sizeof heard);
                    CHECK(bars < 4 || (!memcmp(riff[bars], riff[bars - 4], EN_NRIFF) && !memcmp(notes[bars], notes[bars - 4], sizeof heard)),
                          "DSBM, song %d: bar %d of a VERSE is not on the riff of bar %d, or the guitar plays other notes in it", seed,
                          bars + 1, bars - 3);
                }
            }
            CHECK(seen[SEC_VERSE] && seen[SEC_CHORUS] && seen[SEC_BRIDGE] && seen[SEC_DRIFT],
                  "DSBM, song %d: %d VERSEs, %d CHORUSes, %d BRIDGEs and %d DRIFTs in %d bars", seed, seen[SEC_VERSE],
                  seen[SEC_CHORUS], seen[SEC_BRIDGE], seen[SEC_DRIFT], k);
        }
    }

    /* DSBM's band keeps both beats in a song another preset wrote: Raw's song 0, PRESETS to DSBM, EDIT at each
     * fourth bar. From the passage's middle on, the first bar of a VERSE or a CHORUS has the d-beat's snare, on
     * each offbeat, and the first bar of a BRIDGE or a DRIFT has it on 3 alone */
    {
        int k, seen[EN_NSECTIONS] = {0};
        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        for (k = 1; k <= 60; k++) {
            bar4(k);
            if (k % 4 || k < 12)
                continue;
            seen[en_section]++;
            if (en_section == SEC_VERSE || en_section == SEC_CHORUS)
                CHECK(en_drum_pat[1] == 0x4444u, "Raw's song by DSBM's band, bar %d: a %s with the snare on 0x%04x, not on each offbeat", k,
                      EN_SEC_NAME[en_section], en_drum_pat[1]);
            if (en_section == SEC_BRIDGE || en_section == SEC_DRIFT)
                CHECK(en_drum_pat[1] == 0x0100u, "Raw's song by DSBM's band, bar %d: a %s with the snare on 0x%04x, not on 3 alone", k,
                      EN_SEC_NAME[en_section], en_drum_pat[1]);
        }
        CHECK(seen[SEC_VERSE] && seen[SEC_CHORUS] && seen[SEC_BRIDGE] && seen[SEC_DRIFT],
              "Raw's song by DSBM's band: %d VERSEs, %d CHORUSes, %d BRIDGEs and %d DRIFTs after the middle", seen[SEC_VERSE],
              seen[SEC_CHORUS], seen[SEC_BRIDGE], seen[SEC_DRIFT]);
    }

    /* Generative uniqueness: different seeds produce distinct riff compositions. Each song opens with the INTRO it
     * drew among six: the riff read is its first bar's, and in an INTRO with no guitar that is the keys' line of that INTRO */
    {
        int8_t riff_a[EN_NRIFF], riff_b[EN_NRIFF];
        int diffs = 0, k;
        intro_of_six();
        en_init();
        en_subgenre(SUB_CRADLE);
        en_seed(1111u);
        en_regrow();
        en_play(1);
        run(0.3f);
        for (k = 0; k < EN_NRIFF; k++)
            riff_a[k] = en_riff_step[k];

        en_init();
        en_subgenre(SUB_CRADLE);
        en_seed(987654u);
        en_regrow();
        en_play(1);
        run(0.3f);
        for (k = 0; k < EN_NRIFF; k++) {
            riff_b[k] = en_riff_step[k];
            if (riff_a[k] != riff_b[k])
                diffs++;
        }
        CHECK(diffs > 0, "different seeds generated identical Cradle riff!");
        en_test_arr(chosen);
    }

    /* Hybrid live pull changes root immediately */
    en_init();
    en_play(1);
    run(0.5f);
    en_key(67, 1); /* G is II: F# in Raw's E Aeolian */
    run(0.2f);
    CHECK(en_live_pc == 6, "live pull pc=%u", en_live_pc);

    /* Section advance */
    {
        uint8_t before = en_section;
        en_next();
        run(3.0f);
        CHECK(en_section != before, "section did not advance (still %u)", en_section);
    }

    /* Preset switch while playing is a passage of sixteen bars. The amounts glide from the knob turn to
     * its end: in between at every bar line inside it, the new preset's after it */
    {
        static const int AMOUNT[3] = {P_TEMPO, P_TREM, P_KVLT};
        int16_t old[P_NPARAMS], new[P_NPARAMS];
        uint16_t pool;
        int k, p, last[3];
        en_piece(SUB_RAW, old, &pool);
        en_piece(SUB_DSBM, new, &pool);
        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        en_render(buf, 2, 2048);
        for (p = 0; p < 3; p++) {
            last[p] = en_sounding(AMOUNT[p]);
            CHECK(last[p] == old[AMOUNT[p]], "%s is %d at the knob turn, Raw has %d", en_param_info(AMOUNT[p])->name,
                  last[p], old[AMOUNT[p]]);
        }
        for (k = 1; k < 16; k++) {
            bar();
            for (p = 0; p < 3; p++) {
                int v = en_sounding(AMOUNT[p]);
                CHECK(v <= last[p] && v < old[AMOUNT[p]] && v > new[AMOUNT[p]],
                      "%s is %d after bar %d of the passage (%d a bar before; Raw has %d, DSBM %d)",
                      en_param_info(AMOUNT[p])->name, v, k, last[p], old[AMOUNT[p]], new[AMOUNT[p]]);
                last[p] = v;
            }
        }
        bar();
        bar();
        CHECK(sounds(SUB_DSBM), "the passage into DSBM did not end on DSBM's values");
    }

    /* A preset switched to while the song plays brings no new riffs before its passage ends. Through the
     * sixteen bars of the passage and the four after it, the song is in the section it has without the
     * switch. It is on the riff it has there to the last bar of the section the passage ends in (bar 19) */
    {
        static const int PAIR[4][2] = {{SUB_RAW, SUB_COSMIC}, {SUB_RAW, SUB_DSBM}, {SUB_DSBM, SUB_RAW}, {SUB_GAZE, SUB_RAW}};
        enum { BARS = 21 };
        static int8_t riff[BARS + 1][EN_NRIFF];
        uint8_t section[BARS + 1];
        int i, k, s;
        for (i = 0; i < 4; i++) {
            int a = PAIR[i][0], b = PAIR[i][1];
            song_start(a, 0);
            for (k = 1; k <= BARS; k++) {
                bar4(k);
                section[k] = en_section;
                for (s = 0; s < EN_NRIFF; s++)
                    riff[k][s] = en_riff_step[s];
            }
            song_start(a, 0);
            preset(b);
            for (k = 1; k <= BARS; k++) {
                bar4(k);
                CHECK(en_section == section[k], "%s->%s, bar %d: %s, and %s in the song without the switch", en_piece_name(a),
                      en_piece_name(b), k, EN_SEC_NAME[en_section], EN_SEC_NAME[section[k]]);
                if (k <= 19)
                    CHECK(riff_is(riff[k]), "%s->%s, bar %d (%s): not the riff of the song without the switch",
                          en_piece_name(a), en_piece_name(b), k, EN_SEC_NAME[en_section]);
            }
            CHECK(sounds(b), "%s->%s: not %s's values four bars after the passage", en_piece_name(a), en_piece_name(b),
                  en_piece_name(b));
        }
    }

    /* After the passage the riffs are the new preset's, section by section. The section that plays at the
     * passage's last bar line (bar line 17, its second bar) keeps the old song's riff to its last bar, and
     * each of the four sections after it shows a riff that is not the old song's. Beside the old song as the
     * new band shows it (old_riffs()) */
    {
        static const int PAIR[4][2] = {{SUB_RAW, SUB_COSMIC}, {SUB_GAZE, SUB_RAW}, {SUB_RAW, SUB_DSBM}, {SUB_DSBM, SUB_RAW}};
        enum { BARS = 35 };
        static int8_t old[BARS + 6][EN_NRIFF];
        int i, k;
        for (i = 0; i < 4; i++) {
            int a = PAIR[i][0], b = PAIR[i][1];
            for (k = 17; k <= BARS; k += 8)
                old_riffs(a, b, k, old);
            song_start(a, 0);
            preset(b);
            for (k = 1; k <= BARS; k++) {
                bar4(k);
                if (k >= 17 && k < 20)
                    CHECK(riff_is(old[k]), "%s->%s, bar %d (%s): the section the passage ended in lost its riff before its end",
                          en_piece_name(a), en_piece_name(b), k, EN_SEC_NAME[en_section]);
                if (k >= 20)
                    CHECK(!still_old(k, old[k]), "%s->%s, bars %d to %d (%s): still the old song's riff", en_piece_name(a),
                          en_piece_name(b), k - 3, k, EN_SEC_NAME[en_section]);
            }
        }
    }

    /* All 30 ordered pairs, a passage and then one whole time round of the song: the 44 bars from bar 20,
     * where the section the passage ended in is over. The song keeps its order of sections, and no section
     * shows the riff it had before the switch, beside the first time round of the same song without it. The
     * riffs written are the new preset's: the same switch gives the same riffs twice, and out of one old
     * preset the five new ones give five different songs. The drums keep the beat the new band took at the
     * middle: the first bar of a VERSE or a CHORUS has the beat after the passage that it had between the
     * middle and the passage's end */
    {
        enum { FROM = 20, ROUND = 44, BARS = FROM + ROUND - 1 };
        static int8_t was[4 + ROUND][EN_NRIFF], now[EN_NPIECES + 1][BARS + 1][EN_NRIFF];
        uint8_t section[4 + ROUND];
        uint16_t beat[2][EN_NDRUM];
        int a, b, c, k, beats = 0;
        for (a = 0; a < EN_NPIECES; a++) {
            song_start(a, 0);
            for (k = 1; k < 4 + ROUND; k++) {
                bar4(k);
                section[k] = en_section;
                memcpy(was[k], (const void *)en_riff_step, EN_NRIFF);
            }
            for (b = 0; b <= EN_NPIECES; b++) { /* the last time is the first pair again */
                int to = b < EN_NPIECES ? b : !a, had[2] = {0, 0};
                if (a == b)
                    continue;
                song_start(a, 0);
                preset(to);
                for (k = 1; k <= BARS; k++) {
                    int first = k < 4 + ROUND ? k : k - ROUND; /* the same bar of the same section, the first time round */
                    bar4(k);
                    if (k % 4 == 0 && k >= 12 && (en_section == SEC_VERSE || en_section == SEC_CHORUS)) {
                        const int c2 = en_section == SEC_CHORUS;
                        if (k < FROM) {
                            memcpy(beat[c2], (const void *)en_drum_pat, sizeof beat[0]);
                            had[c2] = 1;
                        } else if (had[c2]) {
                            beats++;
                            CHECK(!memcmp(beat[c2], (const void *)en_drum_pat, sizeof beat[0]),
                                  "%s->%s, bar %d (%s): kick 0x%04x and snare 0x%04x; 0x%04x and 0x%04x before the passage's end",
                                  en_piece_name(a), en_piece_name(to), k, EN_SEC_NAME[en_section], en_drum_pat[0], en_drum_pat[1],
                                  beat[c2][0], beat[c2][1]);
                        }
                    }
                    memcpy(now[b][k], (const void *)en_riff_step, EN_NRIFF);
                    CHECK(en_section == section[first], "%s->%s, bar %d: %s, and %s in the song without the switch", en_piece_name(a),
                          en_piece_name(to), k, EN_SEC_NAME[en_section], EN_SEC_NAME[section[first]]);
                    if (k >= FROM)
                        CHECK(!still_old(k, was[first]), "%s->%s, bars %d to %d (%s): the riff the section had before the switch",
                              en_piece_name(a), en_piece_name(to), k - 3, k, EN_SEC_NAME[en_section]);
                }
            }
            CHECK(!memcmp(now[EN_NPIECES][FROM], now[!a][FROM], sizeof now[0][0] * ROUND), "%s->%s: the same switch gave other riffs the second time",
                  en_piece_name(a), en_piece_name(!a));
            for (b = 0; b < EN_NPIECES; b++)
                for (c = b + 1; c < EN_NPIECES; c++)
                    CHECK(a == b || a == c || memcmp(now[b][FROM], now[c][FROM], sizeof now[0][0] * ROUND),
                          "%s->%s and %s->%s end on the same riffs", en_piece_name(a), en_piece_name(b), en_piece_name(a), en_piece_name(c));
        }
        CHECK(beats > 60, "the drums' beat was compared in %d sections after a passage", beats);
    }

    /* What ends a passage early writes nothing, beside Raw's song without the switch (Raw's, Cosmic's and
     * Gaze's bands show the same riff of a song in every section) */
    {
        static int8_t riff[40][EN_NRIFF];
        uint8_t section[40];
        int j, k;
        song_start(SUB_RAW, 0);
        for (k = 1; k < 40; k++) {
            bar4(k);
            section[k] = en_section;
            memcpy(riff[k], (const void *)en_riff_step, EN_NRIFF);
        }

        /* A second switch, to Gaze in bar 12 of Raw to Cosmic: the first passage's last bar line (17) writes
         * nothing. The riffs are the old song's to the last bar of the section the second passage ends in
         * (bar line 29, in bars 28 to 31), and the two sections after it show riffs that are not */
        song_start(SUB_RAW, 0);
        preset(SUB_COSMIC);
        for (k = 1; k < 40; k++) {
            if (k == 13)
                preset(SUB_GAZE);
            bar4(k);
            if (k <= 31)
                CHECK(riff_is(riff[k]), "Raw->Cosmic->Gaze, bar %d (%s): not the riff of the song without the switch", k,
                      EN_SEC_NAME[en_section]);
            else
                CHECK(!still_old(k, riff[k]), "Raw->Cosmic->Gaze, bars %d to %d (%s): still the old song's riff", k - 3, k,
                      EN_SEC_NAME[en_section]);
        }
        CHECK(sounds(SUB_GAZE), "Raw->Cosmic->Gaze did not end on Gaze's values");

        /* PRESETS turned back to Raw, in bar 4 while Raw's band still plays and in bar 12 when Cosmic's
         * does: the passage ends on the preset the song was written in (bar line 21 or 29), and the riffs
         * stay */
        for (j = 5; j <= 13; j += 8) {
            song_start(SUB_RAW, 0);
            preset(SUB_COSMIC);
            for (k = 1; k < 40; k++) {
                if (k == j)
                    preset(SUB_RAW);
                bar4(k);
                CHECK(riff_is(riff[k]), "Raw->Cosmic->Raw in bar %d, bar %d (%s): not the riff of the song without the switch", j - 1,
                      k, EN_SEC_NAME[en_section]);
            }
            CHECK(sounds(SUB_RAW), "Raw->Cosmic->Raw in bar %d did not end on Raw's values", j - 1);
        }

        /* REC holds the song for 20 bars from the end of bar 10, seven bar lines before the passage's last:
         * nothing is written meanwhile. Let go, the song enters its next section (bar 12's without the
         * switch) and the passage has its seven bar lines still: the riffs are the old song's for the eight
         * bars of that section and the next, in which it ends, and are not in the section after */
        song_start(SUB_RAW, 0);
        preset(SUB_COSMIC);
        for (k = 1; k <= 10; k++)
            bar4(k);
        en_freeze(1);
        for (k = 0; k < 20; k++)
            bar();
        en_freeze(0);
        for (j = 0; j < 12; j++) {
            if (j && j % 4 == 0)
                en_next();
            bar();
            CHECK(en_section == section[12 + j], "REC in Raw->Cosmic, bar %d after it: %s, and %s without the switch", j + 1,
                  EN_SEC_NAME[en_section], EN_SEC_NAME[section[12 + j]]);
            if (j < 8)
                CHECK(riff_is(riff[12 + j]), "REC in Raw->Cosmic, bar %d after it (%s): not the riff of the song without the switch",
                      j + 1, EN_SEC_NAME[en_section]);
            else
                CHECK(!still_old(12 + j, riff[12 + j]), "REC in Raw->Cosmic: the section after the passage (%s) is still on the old song's riff",
                      EN_SEC_NAME[en_section]);
        }
        CHECK(sounds(SUB_COSMIC), "REC in Raw->Cosmic did not end on Cosmic's values");
    }

    /* The key moves by steps, on bar lines only. The root goes to the new preset's a semitone at a time, by
     * the shorter way round: Raw (E) to Cosmic (C#) by Eb and D, Raw to Cradle (G) by F and F#. The scale
     * takes the new preset's notes one at a time, the lowest that leaves for the lowest that comes: Gaze's
     * Lydian to DSBM's Aeolian by its third, then its fourth, its sixth and its seventh. The steps of each are
     * spread over the sixteen bars, every chord is inside the scale that sounds in its bar, and the passage
     * ends on the new preset's values. All 30 ordered pairs */
    {
        int a, b, k;
        for (a = 0; a < EN_NPIECES; a++)
            for (b = 0; b < EN_NPIECES; b++) {
                int16_t old[P_NPARAMS], new[P_NPARAMS];
                uint16_t from, to;
                uint32_t scale[8] = {0}, x;
                int root[8] = {0}, n = 1, m = 1, at = -99, sat = -99, far, notes = 0, held = 1;
                if (a == b)
                    continue;
                en_piece(a, old, &from);
                en_piece(b, new, &to);
                far = (new[P_ROOT] - old[P_ROOT] + 12) % 12;
                if (far > 6)
                    far = 12 - far;
                for (x = from & ~(uint32_t)to; x; x &= x - 1u)
                    notes++;
                song_start(a, 0);
                preset(b);
                en_render(buf, 2, 2048);
                root[0] = en_sounding(P_ROOT);
                scale[0] = en_sounding_pool();
                CHECK(root[0] == old[P_ROOT] && scale[0] == from, "%s->%s: root %d and scale 0x%03x at the knob turn; %s has %d and 0x%03x",
                      en_piece_name(a), en_piece_name(b), root[0], scale[0], en_piece_name(a), old[P_ROOT], from);
                for (k = 1; k <= 17; k++) {
                    int r, d;
                    uint32_t s, out, in;
                    held &= bar_holds_key();
                    r = en_sounding(P_ROOT);
                    s = en_sounding_pool();
                    /* but for the major chord Raw's band plays on the fifth degree at a cadence */
                    CHECK(chord_in(key()) || (en_sounding(P_MODE) == MODE_AEOLIAN && en_chord_root == (r + 7) % 12),
                          "%s->%s, bar %d: the chord %u %u %u %u is not inside the scale 0x%03x on root %d", en_piece_name(a),
                          en_piece_name(b), k, en_chord[0], en_chord[1], en_chord[2], en_chord[3], s, r);
                    if (r != root[n - 1]) {
                        d = (r - root[n - 1] + 12) % 12;
                        CHECK(d == 1 || d == 11, "%s->%s, bar %d: the root went from %d to %d", en_piece_name(a), en_piece_name(b),
                              k, root[n - 1], r);
                        CHECK(far && k - at >= 16 / far, "%s->%s: the root moved at bar lines %d and %d, and it has %d semitones to go in 16 bars",
                              en_piece_name(a), en_piece_name(b), at, k, far);
                        at = k;
                        if (n < 8)
                            root[n++] = r;
                    }
                    if (s != scale[m - 1]) {
                        out = scale[m - 1] & ~(uint32_t)to;
                        in = to & ~scale[m - 1];
                        CHECK(s == ((scale[m - 1] & ~(out & (0u - out))) | (in & (0u - in))),
                              "%s->%s, bar %d: the scale went from 0x%03x to 0x%03x on its way to 0x%03x", en_piece_name(a),
                              en_piece_name(b), k, scale[m - 1], s, to);
                        CHECK(notes && k - sat >= 16 / notes, "%s->%s: the scale moved at bar lines %d and %d, and it has %d notes to change in 16 bars",
                              en_piece_name(a), en_piece_name(b), sat, k, notes);
                        sat = k;
                        if (m < 8)
                            scale[m++] = s;
                    }
                }
                CHECK(held, "%s->%s: the key moved inside a bar", en_piece_name(a), en_piece_name(b));
                CHECK(n - 1 == far && root[n - 1] == new[P_ROOT], "%s->%s: the root made %d steps and ended on %d; %s's is %d, %d semitones away",
                      en_piece_name(a), en_piece_name(b), n - 1, root[n - 1], en_piece_name(b), new[P_ROOT], far);
                CHECK(m - 1 == notes && scale[m - 1] == to, "%s->%s: the scale made %d steps and ended on 0x%03x; %s's is 0x%03x, %d notes away",
                      en_piece_name(a), en_piece_name(b), m - 1, scale[m - 1], en_piece_name(b), to, notes);
                CHECK(sounds(b), "%s->%s did not end on %s's values", en_piece_name(a), en_piece_name(b), en_piece_name(b));
                if (a == SUB_RAW && (b == SUB_COSMIC || b == SUB_CRADLE)) {
                    static const int WAY[2][4] = {{4, 3, 2, 1}, {4, 5, 6, 7}}; /* E Eb D C#, E F F# G */
                    CHECK(n == 4 && !memcmp(root, WAY[b == SUB_CRADLE], sizeof WAY[0]), "Raw->%s: the root went %d %d %d %d",
                          en_piece_name(b), root[0], root[1], root[2], root[3]);
                }
                if (a == SUB_COSMIC && b == SUB_CRADLE) { /* a tritone apart: down, C# C B Bb A Ab G */
                    static const int WAY[7] = {1, 0, 11, 10, 9, 8, 7};
                    CHECK(n == 7 && !memcmp(root, WAY, sizeof WAY), "Cosmic->Cradle: the root made %d steps, the first to %d", n - 1, root[1]);
                }
                if (a == SUB_GAZE && b == SUB_DSBM) {
                    /* 1 2 3 #4 5 6 7 on A, the root of both; then b3, then 4, then b6, then b7 */
                    static const uint32_t WAY[5] = {0xAD5, 0xACD, 0xAAD, 0x9AD, 0x5AD};
                    CHECK(m == 5 && !memcmp(scale, WAY, sizeof WAY), "Gaze->DSBM: the scale went 0x%03x 0x%03x 0x%03x 0x%03x 0x%03x",
                          scale[0], scale[1], scale[2], scale[3], scale[4]);
                }
            }
    }

    /* Each bar line that moves the key moves the riff's notes with it, a note held over the bar line too.
     * Two bands with guitars, beside the same song without the switch: at every sixteenth of the passage
     * and of the two bars after it, where the section it ends in ends, the left guitar is on the note it
     * has there, transposed into the key that sounds. Compared where a note is sure to sound: in a bar with
     * no rest, after a bar with none. In a BLAST one of the two bands holds the bar's root on the left, and
     * that bar is left out. That is so by each preset's first arrangements, the ones chosen here: by another of
     * Raw's, a VERSE, a BRIDGE or a BREAK has the root on the left too, where the other band has the riff */
    {
        static const int PAIR[2][2] = {{SUB_RAW, SUB_COSMIC}, {SUB_GAZE, SUB_RAW}};
        enum { BARS = 19 };
        static uint8_t pc[BARS + 1][16], rest[BARS + 1];
        int i, k, s, seed, compared = 0, moved = 0, scaled = 0;
        en_test_arr(1);
        for (i = 0; i < 2; i++)
            for (seed = 0; seed < 4; seed++) {
                int a = PAIR[i][0], b = PAIR[i][1];
                uint32_t home, was;
                song_start(a, seed);
                was = home = key();
                for (k = 1; k <= BARS; k++) {
                    edit4(k);
                    for (s = 0; s < 16; s++) {
                        step();
                        pc[k][s] = en_gtr_pc_l;
                    }
                    rest[k] = en_section == SEC_BLAST;
                    for (s = 0; s < EN_NRIFF; s++)
                        rest[k] |= en_riff_step[s] == -128;
                }
                song_start(a, seed);
                preset(b);
                for (k = 1; k <= BARS; k++) {
                    edit4(k);
                    for (s = 0; s < 16; s++) {
                        int degree, distance;
                        step();
                        if (k < 2 || rest[k - 1] || rest[k])
                            continue;
                        degree = transposed(pc[k][s], home, key(), 0);
                        distance = transposed(pc[k][s], home, key(), 1);
                        compared++;
                        moved += s == 0 && key() != was;
                        scaled += en_gtr_pc_l == degree && degree != distance;
                        CHECK(en_gtr_pc_l == degree || en_gtr_pc_l == distance,
                              "%s->%s, song %d, bar %d, sixteenth %d: the left guitar is on %u; on %u without the switch, root %u and scale 0x%03x, and now root %d and scale 0x%03x",
                              en_piece_name(a), en_piece_name(b), seed, k, s, en_gtr_pc_l, pc[k][s], home & 15u, home >> 4,
                              en_sounding(P_ROOT), en_sounding_pool());
                    }
                    was = key();
                }
            }
        en_test_arr(chosen);
        /* a riff that only followed the root would never be on a note the new scale has moved */
        CHECK(compared > 1000 && moved > 12 && scaled > 100,
              "the guitars were compared at %d sixteenths and across %d key steps, and were on a note the scale had moved at %d",
              compared, moved, scaled);
    }

    /* On MIDI out no note is left on across a step of the key: at the end of the first sixteenth of every
     * bar of the passage, each synth note that is on was turned on in the key that sounds, and so was the
     * bass's, unless it is the root of the bar's chord. The five presets with a synth, every ordered pair */
    {
        int a, b, k, n, steps = 0;
        for (a = 1; a < EN_NPIECES; a++)
            for (b = 1; b < EN_NPIECES; b++) {
                uint32_t was;
                if (a == b)
                    continue;
                synth_midi_reset();
                song_start(a, 0);
                preset(b);
                was = key();
                for (k = 1; k <= 17; k++) {
                    int left = 0;
                    step();
                    steps += key() != was;
                    was = key();
                    for (n = 0; n < 128; n++)
                        left += owed[n] && on_key[n] != was;
                    CHECK(left == 0, "%s->%s, bar %d: %d synth notes are on from before the key's step", en_piece_name(a),
                          en_piece_name(b), k, left);
                    CHECK(!bass_note || bass_key == was || bass_note % 12 == en_chord_root,
                          "%s->%s, bar %d: the bass holds note %u from before the key's step, and the chord's root is %u",
                          en_piece_name(a), en_piece_name(b), k, bass_note, en_chord_root);
                    for (n = 1; n < 16; n++)
                        step();
                }
                CHECK(note_ons > 0 && stray == 0, "%s->%s: %d synth note-ons, %d note-offs for a note that was not on",
                      en_piece_name(a), en_piece_name(b), note_ons, stray);
            }
        CHECK(steps > 100, "the key made %d steps in 20 passages", steps);
    }

    /* Raw's band has no synth: it is a layer only one of the two presets plays. It is heard through the whole
     * passage and fades across its sixteen bars, in when the old preset does not play it and out when the new
     * one does not: it sounds in the bar before the middle and in the bar after it, and from one quarter of
     * the passage to the next it rises or it falls. It keeps the knobs of the preset that plays it: DSBM's
     * Synth and Colour. The guitars, which both bands play, sound in every bar. (A layer the new band lacks
     * in a section only: the guitars into Cradle inside a DRIFT, below) */
    {
        static const int PAIR[2][2] = {{SUB_RAW, SUB_DSBM}, {SUB_DSBM, SUB_RAW}};
        int16_t dsbm[P_NPARAMS];
        uint16_t pool;
        int i, k;
        en_piece(SUB_DSBM, dsbm, &pool);
        for (i = 0; i < 2; i++) {
            int a = PAIR[i][0], b = PAIR[i][1];
            float s[4] = {0};
            verse_start(a);
            preset(b);
            gtr_mean(1, 0.0f); /* the rest of the bar of the knob turn */
            for (k = 0; k < 16; k++) {
                float heard = gtr_mean(1, 0.0f);
                s[k / 4] += syn_heard / 4.0f;
                CHECK(heard > 0.01f && (syn_heard > 0.01f || (k != 7 && k != 8)), "%s->%s, bar %d (the middle is after bar 8): guitars %.3f, synth %.3f",
                      en_piece_name(a), en_piece_name(b), k + 1, (double)heard, (double)syn_heard);
                if (k < 15)
                    CHECK(en_sounding(P_SYNTH) == dsbm[P_SYNTH] && en_sounding(P_SCOL) == dsbm[P_SCOL],
                          "%s->%s, bar %d: Synth %d, Colour %d", en_piece_name(a), en_piece_name(b), k + 1,
                          en_sounding(P_SYNTH), en_sounding(P_SCOL));
            }
            for (k = 1; k < 4; k++)
                CHECK(i ? s[k] < s[k - 1] : s[k] > s[k - 1], "%s->%s, quarter %d of the passage: the synth went from %.3f to %.3f",
                      en_piece_name(a), en_piece_name(b), k + 1, (double)s[k - 1], (double)s[k]);
            gtr_mean(2, 0.0f);
            CHECK(sounds(b), "%s->%s did not end on %s's values", en_piece_name(a), en_piece_name(b), en_piece_name(b));
        }
    }

    /* The turn in the middle keeps the section, the bar and the count of sixteenths: all 30 ordered
     * pairs, beside the same song played without the switch */
    {
        int a, b, k;
        for (a = 0; a < EN_NPIECES; a++) {
            uint8_t pos, section;
            uint32_t bars;
            song_start(a, 0);
            for (k = 0; k < 9; k++)
                bar();
            pos = en_form_pos;
            section = en_section;
            bars = en_bars;
            CHECK(en_sec_prog > 0.0f, "%s: the tenth bar of the song begins a section", en_piece_name(a));
            for (b = 0; b < EN_NPIECES; b++) {
                if (a == b)
                    continue;
                song_start(a, 0);
                preset(b);
                for (k = 0; k < 9; k++)
                    bar();
                CHECK(band(b), "%s->%s: the band did not turn at the ninth bar line", en_piece_name(a), en_piece_name(b));
                CHECK(en_form_pos == pos && en_section == section, "%s->%s: slot %u, %s after the turn; slot %u, %s without it",
                      en_piece_name(a), en_piece_name(b), en_form_pos, EN_SEC_NAME[en_section], pos, EN_SEC_NAME[section]);
                CHECK(en_sec_prog > 0.0f, "%s->%s: the turn restarted the section", en_piece_name(a), en_piece_name(b));
                CHECK(en_bars == bars, "%s->%s: %u sixteenths after the turn, %u without it", en_piece_name(a),
                      en_piece_name(b), en_bars, bars);
            }
        }
    }

    /* The passage as it sounds: no NaN, no clipping, the middle's bar line clicks no louder than the bar
     * before it, and the song is at the new tempo after it */
    {
        static const int PAIR[3][2] = {{SUB_RAW, SUB_DSBM}, {SUB_DSBM, SUB_RAW}, {SUB_RAW, SUB_COSMIC}};
        int16_t par[P_NPARAMS];
        uint16_t pool;
        int i, k;
        for (i = 0; i < 3; i++) {
            int a = PAIR[i][0], b = PAIR[i][1], line = 0;
            float before = 0.0f, cur = 0.0f, at = 0.0f, want;
            uint32_t b0;
            en_init();
            preset(a);
            en_play(1);
            run(2.0f);
            preset(b);
            peak = 0.0f;
            b0 = en_bars;
            while (!band(b) && line < 60 * 44100 / 16) { /* a minute at most, should the band never turn */
                float j = listen(16);
                if ((en_bars - 1u) / 16u != (b0 - 1u) / 16u) { /* a bar line in these frames */
                    before = cur;
                    cur = 0.0f;
                    b0 = en_bars;
                    at = j;
                }
                if (j > cur)
                    cur = j;
                line++;
            }
            for (k = 0; k < 3; k++) { /* 64 frames from the bar line */
                float j = listen(16);
                if (j > at)
                    at = j;
            }
            CHECK(line > 16 && at <= before, "%s->%s: a jump of %f at the middle's bar line, %f at most in the bar before",
                  en_piece_name(a), en_piece_name(b), (double)at, (double)before);
            for (k = 0; k < 600 && !sounds(b); k++)
                run(0.1f);
            CHECK(sounds(b), "%s->%s: a minute after the middle the passage has not landed", en_piece_name(a), en_piece_name(b));
            CHECK(!bad && peak < 1.0f, "%s->%s: the passage produced NaN or clip (%f)", en_piece_name(a), en_piece_name(b),
                  (double)peak);
            en_piece(b, par, &pool);
            b0 = en_bars;
            run(1.0f);
            want = (float)par[P_TEMPO] * 4.0f / 60.0f * (float)(int)(44100.0f / 256.0f) * 256.0f / 44100.0f;
            CHECK(fabsf((float)(en_bars - b0) - want) <= 1.0f, "%s->%s: %u sixteenths in 1 s after the passage, %s's tempo wants %.1f",
                  en_piece_name(a), en_piece_name(b), en_bars - b0, en_piece_name(b), (double)want);
        }
    }

    /* A second switch during a passage starts a new passage from the values the sound has then, and the
     * band that plays then is its old band */
    {
        int16_t cosmic[P_NPARAMS];
        uint16_t pool;
        uint8_t root[20], section[20];
        int k, t, last;
        en_piece(SUB_COSMIC, cosmic, &pool);

        /* before the middle: Raw goes on for the eight bars of the new passage */
        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        for (k = 0; k < 4; k++)
            bar();
        last = t = en_sounding(P_TEMPO);
        preset(SUB_COSMIC);
        en_render(buf, 2, 2048);
        CHECK(en_sounding(P_TEMPO) == t && t < 170, "the second switch moved the tempo from %d to %d at once", t,
              en_sounding(P_TEMPO));
        for (k = 1; k <= 17; k++) {
            int v;
            bar();
            v = en_sounding(P_TEMPO);
            CHECK(band(k <= 8 ? SUB_RAW : SUB_COSMIC), "Raw->DSBM->Cosmic: bar %d of the second passage is played by %s", k,
                  band(SUB_RAW) ? "Raw" : band(SUB_DSBM) ? "DSBM" : "Cosmic");
            CHECK(v >= last && v <= cosmic[P_TEMPO], "Raw->DSBM->Cosmic: the tempo went from %d to %d in bar %d", last, v, k);
            last = v;
        }
        CHECK(sounds(SUB_COSMIC), "Raw->DSBM->Cosmic did not end on Cosmic's values");

        /* after the middle: DSBM goes on */
        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        for (k = 0; k < 10; k++)
            bar();
        CHECK(band(SUB_DSBM), "ten bars into Raw->DSBM, DSBM should play");
        preset(SUB_COSMIC);
        for (k = 1; k <= 17; k++) {
            bar();
            CHECK(band(k <= 8 ? SUB_DSBM : SUB_COSMIC), "Raw->DSBM, then Cosmic after its middle: bar %d is played by %s", k,
                  band(SUB_RAW) ? "Raw" : band(SUB_DSBM) ? "DSBM" : "Cosmic");
        }
        CHECK(sounds(SUB_COSMIC), "Raw->DSBM, then Cosmic after its middle, did not end on Cosmic's values");

        /* back to the preset that plays, before the middle: its song goes on as if never left */
        song_start(SUB_RAW, 0);
        for (k = 0; k < 20; k++) {
            bar();
            root[k] = en_chord_root;
            section[k] = en_section;
        }
        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        bar();
        bar();
        CHECK(!sounds(SUB_RAW), "two bars into Raw->DSBM the values should have moved");
        preset(SUB_RAW);
        for (k = 2; k < 20; k++) {
            bar();
            CHECK(en_chord_root == root[k] && en_section == section[k],
                  "Raw->DSBM->Raw, bar %d: root %u in %s, and root %u in %s in the song never left", k, en_chord_root,
                  EN_SEC_NAME[en_section], root[k], EN_SEC_NAME[section[k]]);
        }
        CHECK(sounds(SUB_RAW), "Raw->DSBM->Raw did not end on Raw's values");
    }

    /* PRESETS turned again while a layer only one band plays is on its way: the layer goes on from the level
     * it has, to full when the new preset plays it and to nothing when it does not. Nothing is cut and
     * nothing jumps: from the bar before the second turn to the bar after it, no layer loses half its level
     * or gains half as much again */
    {
        /* the first preset, the second, the bars between the two turns, the third */
        static const int CASE[6][4] = {{SUB_RAW, SUB_DSBM, 11, SUB_RAW},    /* DSBM's synth on its way in, past the middle: out again */
                                       {SUB_RAW, SUB_DSBM, 11, SUB_COSMIC}, /* or on as Cosmic's, from the level it has */
                                       {SUB_DSBM, SUB_RAW, 11, SUB_DSBM},   /* DSBM's synth on its way out: in again */
                                       {SUB_RAW, SUB_DSBM, 5, SUB_RAW},     /* on its way in, before the middle: out again */
                                       {SUB_DSBM, SUB_RAW, 5, SUB_DSBM},    /* and on its way out: in again */
                                       /* Cosmic's wind on its way out stays Cosmic's band's: Cradle's arranges wind too, lower.
                                        * The last case, and the one that must hear the wind before the second turn */
                                       {SUB_COSMIC, SUB_CRADLE, 11, SUB_COSMIC}};
        int i, k;
        for (i = 0; i < 6; i++) {
            float g0 = 0.0f, s0 = 0.0f, w0 = 0.0f, g1, s1;
            verse_start(CASE[i][0]);
            preset(CASE[i][1]);
            for (k = 0; k < CASE[i][2]; k++) {
                g0 = gtr_mean(1, 0.0f);
                s0 = syn_heard;
                w0 = wind_heard;
            }
            preset(CASE[i][3]);
            g1 = gtr_mean(1, 0.0f);
            s1 = syn_heard;
            CHECK(g0 > 0.05f && s0 > 0.01f && g1 > 0.5f * g0 && g1 < 1.5f * g0 && s1 > 0.5f * s0 && s1 < 1.5f * s0 &&
                      (i < 5 || w0 > 0.01f) && fabsf(wind_heard - w0) < 0.5f * w0 + 0.005f,
                  "%s->%s, %d bars, then %s: guitars %.3f in the bar before the second turn and %.3f in the bar after, synth %.3f and %.3f, wind %.3f and %.3f",
                  en_piece_name(CASE[i][0]), en_piece_name(CASE[i][1]), CASE[i][2], en_piece_name(CASE[i][3]), (double)g0,
                  (double)g1, (double)s0, (double)s1, (double)w0, (double)wind_heard);
            for (k = 0; k < 17; k++)
                gtr_mean(1, 0.0f);
            CHECK(sounds(CASE[i][3]), "%s->%s, %d bars, then %s did not end on %s's values", en_piece_name(CASE[i][0]),
                  en_piece_name(CASE[i][1]), CASE[i][2], en_piece_name(CASE[i][3]), en_piece_name(CASE[i][3]));
        }
    }

    /* PRESETS turned one detent and back inside a bar, as when the knob overshoots, brings in no layer the
     * preset that plays has at 0. Cradle has Wind at 0 and its band arranges wind; Cosmic has Wind on */
    {
        verse_start(SUB_CRADLE);
        en_render(buf, 48, 2048);
        preset(SUB_COSMIC);
        en_render(buf, 16, 2048);
        preset(SUB_CRADLE);
        gtr_mean(1, 0.0f);
        gtr_mean(16, 0.0f);
        CHECK(wind_heard < 0.001f, "Cradle->Cosmic->Cradle inside a bar: the wind's gain is %.4f over the sixteen bars (Cradle alone: 0)",
              (double)wind_heard);
    }

    /* The key in those cases. A second switch starts from the root and the scale that sound then: ten bars
     * into Raw to Cosmic the root is D, and Cradle's G is five semitones up from there. PRESETS turned back
     * to the preset that still plays steps the key back: five bars into Raw to Cosmic the root is Eb, and
     * it goes back to E by one step */
    {
        static const int CASE[2][4] = {{10, SUB_CRADLE, 2, 5}, {5, SUB_RAW, 3, 1}}; /* bars, then to; the root then, its steps */
        int i, k;
        for (i = 0; i < 2; i++) {
            int r, n = 0, held = 1;
            song_start(SUB_RAW, 0);
            preset(SUB_COSMIC);
            for (k = 0; k < CASE[i][0]; k++)
                bar();
            preset(CASE[i][1]);
            en_render(buf, 2, 2048);
            r = en_sounding(P_ROOT);
            CHECK(r == CASE[i][2], "Raw->Cosmic, %d bars, then %s: the root is %d at the knob turn, not %d", CASE[i][0],
                  en_piece_name(CASE[i][1]), r, CASE[i][2]);
            for (k = 1; k <= 17; k++) {
                held &= bar_holds_key();
                CHECK(en_sounding(P_ROOT) == r || en_sounding(P_ROOT) == r + 1, "Raw->Cosmic->%s, bar %d: the root went from %d to %d",
                      en_piece_name(CASE[i][1]), k, r, en_sounding(P_ROOT));
                CHECK(i == 0 || band(SUB_RAW), "Raw->Cosmic->Raw, bar %d: Raw's band, which still played, gave way", k);
                n += en_sounding(P_ROOT) != r;
                r = en_sounding(P_ROOT);
            }
            CHECK(held && n == CASE[i][3] && sounds(CASE[i][1]), "Raw->Cosmic->%s: the root made %d steps%s, and ended on %d",
                  en_piece_name(CASE[i][1]), n, held ? "" : ", one inside a bar", r);
        }
    }

    /* The root knob turned during a passage: the root goes there at once and steps no more. The rest of the
     * key goes on: the scale ends on the new preset's */
    {
        int k;
        song_start(SUB_RAW, 0);
        preset(SUB_COSMIC);
        for (k = 0; k < 5; k++)
            bar();
        CHECK(en_sounding(P_ROOT) == 3, "five bars into Raw->Cosmic the root should be Eb (got %d)", en_sounding(P_ROOT));
        en_set(P_ROOT, 9);
        en_render(buf, 2, 2048);
        for (k = 0; k < 14; k++) {
            CHECK(en_sounding(P_ROOT) == 9, "%d bars after the root knob said A, the root is %d", k, en_sounding(P_ROOT));
            bar();
        }
        CHECK(band(SUB_COSMIC) && en_sounding_pool() == EN_MODE_POOL[MODE_PHRYGIAN], "the root knob stopped the rest of the passage: scale 0x%03x",
              en_sounding_pool());
    }

    /* Notes added to the scale or removed from it during a passage (SEL + key) change where the scale is
     * going, and its steps go on toward that, a note at a time. Raw's Aeolian to Cosmic's Phrygian is one
     * step, the second for the flat second. With the sharp fourth and the major seventh added two bars in,
     * those two follow it; with the flat sixth and the flat seventh removed, those two leave after it */
    {
        static const uint32_t WAY[2][4] = {{0x5AD, 0x5AB, 0x5EB, 0xDEB}, {0x5AD, 0x5AB, 0x4AB, 0x0AB}};
        int i, k;
        for (i = 0; i < 2; i++) {
            uint32_t scale[5] = {0};
            int m = 1, held = 1;
            song_start(SUB_RAW, 0);
            preset(SUB_COSMIC);
            bar();
            bar();
            en_pool(WAY[i][3]);
            en_render(buf, 2, 2048);
            scale[0] = en_sounding_pool();
            for (k = 3; k <= 17; k++) {
                held &= bar_holds_key();
                if (en_sounding_pool() != scale[m - 1] && m < 5)
                    scale[m++] = en_sounding_pool();
            }
            CHECK(held && m == 4 && !memcmp(scale, WAY[i], sizeof WAY[i]), "SEL + key in Raw->Cosmic: the scale went 0x%03x 0x%03x 0x%03x 0x%03x 0x%03x%s",
                  scale[0], scale[1], scale[2], scale[3], scale[4], held ? "" : ", and moved inside a bar");
        }
    }

    /* A stop ends the passage in the new preset's key, the chord too: a bar into Raw to Cosmic the chord is
     * inside C# Phrygian at the stop, and after MIDI continue the song plays in it */
    {
        int k;
        song_start(SUB_RAW, 0);
        for (k = 0; k < 4; k++)
            next_section();
        preset(SUB_COSMIC);
        bar();
        en_clock(EN_CLK_STOP);
        en_render(buf, 2, 2048);
        for (k = 0; k < 2; k++) {
            CHECK(sounds(SUB_COSMIC) && chord_in(1u | (uint32_t)EN_MODE_POOL[MODE_PHRYGIAN] << 4), "Raw->Cosmic, %s: the chord %u %u %u %u is not inside C# Phrygian",
                  k ? "a bar after MIDI continue" : "at the stop", en_chord[0], en_chord[1], en_chord[2], en_chord[3]);
            en_clock(EN_CLK_CONTINUE);
            bar();
        }
    }

    /* A stop ends the passage as its last bar line does: Raw to Cosmic, MIDI stop and continue before the
     * middle (after bars 1, 5 and 9; the first is in the INTRO) and after it (after bar 13), each in the
     * second bar of a section. The song keeps
     * its sections, and the section that plays its riff to its last bar, beside the same song without the
     * switch. The section after it shows a riff that is not the old song's. Song 0 opens with the INTRO it drew among
     * six, in which both bands' guitars play every bar: where one band's are silent the screen shows no riff, or the
     * keys'. With any number: Cosmic's INTRO of a number past six is one of its six too */
    {
        static int8_t riff[20][EN_NRIFF];
        uint8_t section[20];
        int i, k, s;
        en_test_arr_kind(SEC_INTRO, EN_INTRO_OF_SIX);
        song_start(SUB_RAW, 0);
        for (k = 1; k < 20; k++) {
            bar4(k);
            section[k] = en_section;
            for (s = 0; s < EN_NRIFF; s++)
                riff[k][s] = en_riff_step[s];
        }
        for (i = 1; i <= 13; i += 4) {
            song_start(SUB_RAW, 0);
            preset(SUB_COSMIC);
            for (k = 1; k <= i + 6; k++) {
                bar4(k);
                if (k == i) {
                    en_clock(EN_CLK_STOP);
                    en_render(buf, 2, 2048);
                    CHECK(sounds(SUB_COSMIC), "Raw->Cosmic, a stop after bar %d: not Cosmic's values and scale", i);
                    en_clock(EN_CLK_CONTINUE);
                }
                CHECK(en_section == section[k], "Raw->Cosmic, a stop after bar %d: bar %d is in %s, and in %s without the switch",
                      i, k, EN_SEC_NAME[en_section], EN_SEC_NAME[section[k]]);
                if (k <= i + 2)
                    CHECK(riff_is(riff[k]), "Raw->Cosmic, a stop after bar %d: bar %d (%s) is not on the riff of the song without the switch",
                          i, k, EN_SEC_NAME[en_section]);
                else
                    CHECK(!still_old(k, riff[k]), "Raw->Cosmic, a stop after bar %d: the section after it (%s) is still on the old song's riff",
                          i, EN_SEC_NAME[en_section]);
            }
        }
        en_test_arr(chosen);
    }

    /* PRESETS turned again inside the section a passage ended in: the section keeps its riff, whichever band
     * plays it. A sixteen-bar VERSE of Raw (Form at 100): Raw to DSBM in its second bar, MIDI stop and
     * continue a bar later, then PRESETS back to Raw. DSBM's band reads the VERSE's first riff alone, so the
     * stop must keep its second too, for the band that reads both: from the new passage's middle Raw shows
     * the riff the VERSE had, beside the same song without a switch */
    {
        static int8_t riff[17][EN_NRIFF];
        int k, s, seen = 0;
        song_start(SUB_RAW, 0);
        en_set(P_FORM, 100);
        en_next();
        for (k = 1; k <= 16; k++) {
            bar();
            CHECK(en_section == SEC_VERSE, "Raw with Form at 100: bar %d of the VERSE is in %s", k, EN_SEC_NAME[en_section]);
            for (s = 0; s < EN_NRIFF; s++)
                riff[k][s] = en_riff_step[s];
        }
        song_start(SUB_RAW, 0);
        en_set(P_FORM, 100);
        en_next();
        bar();
        bar();
        preset(SUB_DSBM);
        en_set(P_FORM, 100);
        bar();
        en_clock(EN_CLK_STOP);
        en_render(buf, 2, 2048);
        en_clock(EN_CLK_CONTINUE);
        preset(SUB_RAW);
        en_set(P_FORM, 100);
        for (k = 4; k <= 16; k++) {
            bar();
            if (!band(SUB_RAW))
                continue;
            seen++;
            CHECK(en_section == SEC_VERSE && riff_is(riff[k]),
                  "Raw->DSBM, a stop, back to Raw: bar %d of the VERSE (%s) is not on the riff the VERSE had", k, EN_SEC_NAME[en_section]);
        }
        CHECK(seen >= 4, "Raw->DSBM, a stop, back to Raw: Raw's band played %d bars of the VERSE", seen);
    }

    /* A layer's Level knob turned up from 0 during a passage is heard at once, as any knob is. Cosmic with
     * its Bass at 0, into Raw inside a DRIFT, which Raw plays without bass: the bass is then Cosmic's band's,
     * on its way out, and sounds in the bar after the knob turn. Also while REC holds the song: the passage
     * waits, the knob does not */
    for (int rec = 0; rec < 2; rec++) {
        float heard = 0.0f;
        uint32_t b0;
        int k;
        en_init();
        en_seed(0);
        preset(SUB_COSMIC);
        en_set(P_BASS, 0);
        en_play(1);
        gtr_mean(1, 0.0f);
        for (k = 0; k < 4; k++) { /* to form slot 4, a DRIFT in both of Cosmic's orders */
            en_next();
            gtr_mean(1, 0.0f);
        }
        preset(SUB_RAW);
        gtr_mean(1, 0.0f);
        en_freeze(rec);
        gtr_mean(rec, 0.0f);
        en_set(P_BASS, 80);
        gtr_mean(1, 0.0f);
        b0 = en_bars;
        do {
            en_render(buf, 16, 2048);
            if (en_bass_level > heard)
                heard = en_bass_level;
        } while ((en_bars - 1u) / 16u == (b0 - 1u) / 16u);
        CHECK(en_section == SEC_DRIFT && band(SUB_COSMIC) && en_sounding(P_BASS) == 80 && heard > 0.05f,
              "Cosmic with Bass 0 -> Raw in a DRIFT, then Bass to 80%s: the bass sounds at %.3f (section %u, Bass %d)",
              rec ? " while REC holds the song" : "", (double)heard, en_section, en_sounding(P_BASS));
        en_freeze(0);
    }

    /* A knob turned during a passage takes that value to where the knob says, at once, and it stays */
    {
        int k;
        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        for (k = 0; k < 4; k++)
            bar();
        en_set(P_TEMPO, 200);
        en_set(P_SCOL, SC_CHOIR);
        en_render(buf, 2, 2048);
        for (k = 0; k < 14; k++) {
            CHECK(en_sounding(P_TEMPO) == 200 && en_sounding(P_SCOL) == SC_CHOIR,
                  "%d bars after the knobs: Tempo %d, Colour %d, and the knobs said 200 and %d", k, en_sounding(P_TEMPO),
                  en_sounding(P_SCOL), SC_CHOIR);
            bar();
        }
        CHECK(band(SUB_DSBM) && en_sounding(P_DRUMS) == 76, "the knobs stopped the rest of the passage: Drums %d",
              en_sounding(P_DRUMS));
    }

    /* The passage waits while frozen. A stop ends it on the new preset. A key pull held at the middle
     * lasts its bars */
    {
        uint32_t was;
        int k, t;
        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        bar();
        bar();
        t = en_sounding(P_TEMPO);
        was = key();
        en_freeze(1);
        for (k = 0; k < 20; k++)
            bar();
        CHECK(en_sounding(P_TEMPO) == t && band(SUB_RAW) && key() == was, "the passage went on while frozen: Tempo %d to %d, root %u to %d",
              t, en_sounding(P_TEMPO), was & 15u, en_sounding(P_ROOT));
        en_freeze(0);
        for (k = 0; k < 6; k++)
            bar();
        CHECK(band(SUB_RAW), "frozen for 20 bars, the passage turned before its eight bars were played");
        bar();
        CHECK(band(SUB_DSBM), "frozen for 20 bars, the passage did not turn after its eight bars");

        /* REC released on another sixteenth of the bar than it was pressed on: the glides go on from where
         * they waited. DSBM to Raw, where Tempo only rises, REC pressed in the fifth bar of the passage: no
         * sixteenth after the release has a lower Tempo than the one before, or one more than 1 higher (a
         * sixteenth's worth is 0.4), and half the sixteenths that are left make half the way to Raw's Tempo.
         * The passage still ends at its sixteenth bar line, on Raw's values */
        {
            static const int REC[2][2] = {{14, 3}, {3, 14}}; /* the step REC is pressed after, and the one it is released before */
            int16_t raw[P_NPARAMS];
            uint16_t pool;
            int i;
            en_piece(SUB_RAW, raw, &pool);
            for (i = 0; i < 2; i++) {
                const int from = REC[i][0], to = REC[i][1], left = 12 * 16 - to; /* sixteenths from the release to the last bar line */
                int held, half = 0, fell = 0, rose = 0;
                song_start(SUB_DSBM, 0);
                preset(SUB_RAW);
                for (k = 0; k < 4 * 16 + from + 1; k++)
                    step();
                held = t = en_sounding(P_TEMPO);
                en_freeze(1);
                for (k = 0; k < 20 * 16 + (to + 15 - from) % 16; k++)
                    step();
                en_freeze(0);
                for (k = 0; k < left; k++) {
                    const int before = t;
                    step();
                    t = en_sounding(P_TEMPO);
                    if (before - t > fell)
                        fell = before - t;
                    if (t - before > rose)
                        rose = t - before;
                    if (k == left / 2)
                        half = t;
                }
                CHECK(abs(2 * half - held - raw[P_TEMPO]) <= 3,
                      "DSBM->Raw, REC from step %d to step %d of the bar: Tempo %d when REC was pressed and %d half the way to the passage's end; Raw has %d",
                      from, to, held, half, raw[P_TEMPO]);
                CHECK(fell == 0 && rose <= 1,
                      "DSBM->Raw, REC from step %d to step %d of the bar: Tempo %d when REC was pressed; after its release a sixteenth took it down by %d, and one up by %d",
                      from, to, held, fell, rose);
                CHECK(!sounds(SUB_RAW), "DSBM->Raw, REC from step %d to step %d: the passage ended before its sixteenth bar line", from, to);
                step();
                CHECK(sounds(SUB_RAW), "DSBM->Raw, REC from step %d to step %d: the passage did not end at its sixteenth bar line", from, to);
            }
        }

        /* The fades go on from where they waited too. Cradle to Cosmic brings in the wind, which Cradle
         * lacks. REC pressed after step 14 of the passage's fifth bar and released before step 3: to the end
         * of that bar, no sixteenth has less wind than the one before, and the bar ends with more */
        {
            float held, wind, fell = 0.0f;
            verse_start(SUB_CRADLE);
            preset(SUB_COSMIC);
            gtr_mean(5, 0.0f);
            for (k = 0; k < 14; k++)
                wind_sixteenth();
            en_freeze(1);
            for (k = 0; k < 20 * 16 + 4; k++)
                wind = wind_sixteenth();
            held = wind;
            en_freeze(0);
            for (k = 0; k < 13; k++) {
                const float before = wind;
                wind = wind_sixteenth();
                if (before - wind > fell)
                    fell = before - wind;
            }
            CHECK(held > 0.01f && fell == 0.0f && wind > held,
                  "Cradle->Cosmic, REC from step 14 to step 3 of the bar: the wind was at %.4f while REC held the song; after its release a sixteenth took it down by %.4f, and the bar ended at %.4f",
                  (double)held, (double)fell, (double)wind);
        }

        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        bar();
        en_play(0);
        en_render(buf, 2, 2048);
        CHECK(sounds(SUB_DSBM), "a stop during Raw->DSBM did not leave DSBM's values");

        /* MIDI stop and continue go on with the song from its place: with no switch (k 0), and in a
         * passage too, before its middle (k 1) and after it (k 2). The stop lands the new preset and sends
         * no note, and the song keeps its slot and its order of sections (Raw's fifth is a VERSE, DSBM's
         * own a DRIFT) */
        for (k = 0; k < 3; k++) {
            uint8_t slot, was;
            song_start(SUB_RAW, 0);
            if (k == 2)
                turn_in_slot(SUB_DSBM, 4);
            else
                for (t = 0; t < 4; t++)
                    next_section();
            if (k == 1)
                preset(SUB_DSBM);
            bar();
            bar();
            slot = en_form_pos;
            was = en_section;
            CHECK(slot == 4 && was == SEC_VERSE, "case %d: the stop should come in Raw's fifth section, a VERSE (slot %u, %s)", k,
                  slot, EN_SEC_NAME[was]);
            any_ons = 0;
            en_clock(EN_CLK_STOP);
            en_render(buf, 2, 2048);
            CHECK(sounds(k ? SUB_DSBM : SUB_RAW), "MIDI stop, case %d: not the values of the preset it should land on", k);
            CHECK(any_ons == 0, "MIDI stop, case %d: %d note-ons went out with the stop", k, any_ons);
            en_clock(EN_CLK_CONTINUE);
            bar();
            CHECK(en_form_pos == slot && en_section == was,
                  "MIDI stop and continue, case %d: slot %u (%s) before the stop, slot %u (%s) a bar after continue", k, slot,
                  EN_SEC_NAME[was], en_form_pos, EN_SEC_NAME[en_section]);
        }

        /* EDIT pressed before a stop in a passage is obeyed at the first bar line after continue, as it is
         * with no switch */
        for (k = 0; k < 2; k++) {
            song_start(SUB_RAW, 0);
            for (t = 0; t < 4; t++)
                next_section();
            if (k)
                preset(SUB_DSBM);
            bar();
            en_next();
            en_clock(EN_CLK_STOP);
            en_render(buf, 2, 2048);
            en_clock(EN_CLK_CONTINUE);
            bar();
            CHECK(en_form_pos == 5, "EDIT, then MIDI stop and continue%s: slot %u a bar later, not 5", k ? " in a passage" : "",
                  en_form_pos);
        }

        song_start(SUB_RAW, 0);
        preset(SUB_DSBM);
        for (k = 0; k < 8; k++)
            bar();
        en_key(62, 1); /* D is VI: the key is F# minor before the middle and G minor after it, on its way from Raw's E to DSBM's A */
        bar();
        CHECK(band(SUB_DSBM) && en_live_pc == 3 && en_chord_root == 3 && en_sounding(P_ROOT) == 7,
              "a D pulled in the bar before the middle: pull %u, root %u in the bar after, in the key of %d", en_live_pc, en_chord_root,
              en_sounding(P_ROOT));
    }

    /* The middle of a passage inside a section the new band plays without guitars (Raw to Cradle, in a
     * DRIFT three bars old): the guitars go on after the middle, the bar line does not cut them. From the
     * bar before the middle to two seconds after it, in no quarter second do they lose more than half the
     * level they had before that bar. Cradle's DRIFT is its keys, and Raw has no synth: the keys sound
     * before the middle, and louder after it */
    {
        float w[80], ref = 0.0f, drop = 0.0f, after = 0.0f, organ, organ_after = 0.0f;
        int k, n = 0, mid;
        en_init();
        en_seed(0);
        preset(SUB_RAW);
        en_play(1);
        gtr_mean(1, 0.0f);
        for (k = 0; k < 8; k++) { /* to form slot 8 */
            en_next();
            gtr_mean(1, 0.0f);
        }
        preset(SUB_CRADLE);
        for (k = 0; k < 8; k++) {
            if (k == 5) /* slot 10, Raw's DRIFT, begins three bars before the middle */
                en_next();
            ref = gtr_mean(1, 0.0f);
        }
        organ = syn_heard;
        CHECK(en_section == SEC_DRIFT && band(SUB_RAW) && ref > 0.05f,
              "Raw->Cradle: the bar before the middle is not Raw's DRIFT with guitars (section %u, guitars %.3f)", en_section,
              (double)ref);
        while (!band(SUB_CRADLE) && n < 60) /* eighths of a second */
            w[n++] = gtr_mean(0, 0.125f);
        CHECK(band(SUB_CRADLE) && en_section == SEC_DRIFT, "Raw->Cradle: the middle did not fall inside a DRIFT (section %u)",
              en_section);
        for (mid = n; n < mid + 8; n++) { /* a second: the DRIFT has a bar left, of four beats at 162 or more */
            after += (w[n] = gtr_mean(0, 0.125f)) / 8.0f;
            organ_after += syn_heard / 8.0f;
        }
        for (k = 2; k < n; k++)
            if (w[k - 2] - w[k] > drop)
                drop = w[k - 2] - w[k];
        CHECK(en_section == SEC_DRIFT && after > 0.5f * ref, "Raw->Cradle, middle inside a DRIFT: the guitars are at %.3f in the second after it (section %u), %.3f the bar before",
              (double)after, en_section, (double)ref);
        CHECK(drop <= 0.5f * ref, "Raw->Cradle, middle inside a DRIFT: the guitars fell by %.3f in a quarter second, from %.3f",
              (double)drop, (double)ref);
        CHECK(organ > 0.01f && organ_after > organ, "Raw->Cradle, middle inside a DRIFT: the synth is at %.3f the bar before the middle and %.3f the second after it",
              (double)organ, (double)organ_after);
    }

    /* The drums are such a layer too. DSBM to Raw with the middle as the song enters its DRIFT (slot 4, by
     * EDIT in the three bars before), which Raw plays without drums by its first arrangement, the one chosen
     * here (seven of its twelve have a drum): in the DRIFT's first three bars DSBM's drums go on, with DSBM's
     * Style and on the beat of the same song without the switch */
    {
        uint16_t beat[3][EN_NDRUM];
        int turned, k;
        en_test_arr(1);
        for (turned = 0; turned < 2; turned++) {
            song_start(SUB_DSBM, 0);
            if (turned)
                preset(SUB_RAW);
            for (k = 0; k < 11; k++) {
                if (k >= 6 && k < 9)
                    en_next();
                bar();
                if (k < 8)
                    continue;
                if (!turned) {
                    memcpy(beat[k - 8], (const void *)en_drum_pat, sizeof beat[0]);
                    continue;
                }
                CHECK(band(SUB_RAW) && en_section == SEC_DRIFT, "DSBM->Raw: bar %d after the middle is not Raw's, in a DRIFT (section %u)",
                      k - 7, en_section);
                CHECK(en_drm_level > 0.0f && en_sounding(P_DSTYLE) == DS_DOOM, "DSBM->Raw, bar %d after the middle, in a DRIFT: drums at %.3f, Style %d",
                      k - 7, (double)en_drm_level, en_sounding(P_DSTYLE));
                CHECK(beat[k - 8][0] && !memcmp(beat[k - 8], (const void *)en_drum_pat, sizeof beat[0]),
                      "DSBM->Raw, bar %d after the middle: kick 0x%04x and snare 0x%04x; 0x%04x and 0x%04x without the switch", k - 7,
                      en_drum_pat[0], en_drum_pat[1], beat[k - 8][0], beat[k - 8][1]);
            }
        }
        en_test_arr(chosen);
    }

    /* A layer neither preset plays in the section stays silent. Cosmic with its Guitars turned to 0, into
     * Cradle inside a DRIFT, which Cradle plays without guitars by its first arrangement, the one chosen here
     * (five of its twelve play them): Cradle's Guitars level does not make Cosmic's band play them */
    {
        float heard;
        int k;
        en_test_arr(1);
        en_init();
        en_seed(0);
        preset(SUB_COSMIC);
        en_set(P_GUITAR, 0);
        en_play(1);
        gtr_mean(1, 0.0f);
        for (k = 0; k < 4; k++) { /* to form slot 4, a DRIFT in both of Cosmic's orders */
            en_next();
            gtr_mean(1, 0.0f);
        }
        preset(SUB_CRADLE);
        heard = gtr_mean(3, 0.0f);
        CHECK(en_section == SEC_DRIFT && band(SUB_COSMIC) && heard < 0.01f,
              "Cosmic with Guitars 0 -> Cradle in a DRIFT: the guitars sound at %.3f (section %u)", (double)heard, en_section);
        en_test_arr(chosen);
    }

    /* The song does not go quiet in a passage: no bar of it is more than 6 dB under the quieter of the bar
     * before the knob turn and the bar after the passage. Two bands with little in common both ways, two
     * guitar bands, and Raw to Cradle with the middle inside a DRIFT, as above */
    {
        static const int PAIR[3][2] = {{SUB_RAW, SUB_DSBM}, {SUB_DSBM, SUB_RAW}, {SUB_RAW, SUB_COSMIC}};
        float dip;
        int i, k;
        for (i = 0; i < 3; i++) {
            verse_start(PAIR[i][0]);
            dip = passage_dip(PAIR[i][1], loud, -1);
            CHECK(dip <= 6.0f, "%s->%s: a bar of the passage is %.1f dB under the quieter of the bars around it",
                  en_piece_name(PAIR[i][0]), en_piece_name(PAIR[i][1]), (double)dip);
        }
        en_init();
        en_seed(0);
        preset(SUB_RAW);
        en_play(1);
        gtr_mean(1, 0.0f);
        for (k = 0; k < 8; k++) {
            en_next();
            gtr_mean(1, 0.0f);
        }
        dip = passage_dip(SUB_CRADLE, loud, 5);
        CHECK(mid_section == SEC_DRIFT && dip <= 6.0f, "Raw->Cradle, middle inside a %s: a bar of the passage is %.1f dB under the quieter of the bars around it",
              EN_SEC_NAME[mid_section], (double)dip);
    }

    /* A passage into DSBM and out of it, from and to each of the other five presets, PRESETS turned in the
     * second bar of a VERSE: it ends on the new preset's root and scale, and no second of it is more than
     * 2 dB under the quieter of the two presets, which are the second before the knob turn and the three
     * seconds after the passage's end. (The second with the passage's middle in it, where the new band takes
     * over, is 2.0 dB under Cradle on the way into DSBM: Cradle's VERSE is sung since it has a singer, and
     * louder for it in the second before the knob turn. It was 1.8 dB under it before, and while DSBM was the
     * quieter of the two, too) */
    {
        int other, into, k;
        for (other = 0; other < SUB_DSBM; other++)
            for (into = 0; into < 2; into++) {
                const int a = into ? other : SUB_DSBM, b = into ? SUB_DSBM : other;
                int16_t par[P_NPARAMS];
                uint16_t pool;
                float before, after = 0.0f, low = 1.0f, dip, most;
                en_piece(b, par, &pool);
                verse_start(a);
                /* 2 dB out of a VERSE by its block's first arrangement, the one this was set on. Out of one by
                 * another, what the engine did before a song drew any: of 32 Cradle songs turned to Lover here, thirty
                 * dipped 0.3 to 2.0 dB and the other two 2.1 and 3.4, by where the old band's last cry fell and by
                 * the beat its VERSE had drawn (a half-time one leaves a second of its BRIDGE 2 dB lower) */
                most = en_test_arr_now() == 1 ? 2.0f : 3.4f;
                gtr_mean(0, 1.0f);
                before = loud;
                preset(b);
                for (k = 0; k < 90 && !sounds(b); k++) {
                    gtr_mean(0, 1.0f);
                    if (loud < low)
                        low = loud;
                }
                CHECK(k < 90 && en_sounding(P_ROOT) == par[P_ROOT] && en_sounding_pool() == pool,
                      "%s->%s: %d seconds after the knob turn, root %d and scale 0x%03x; %s has %d and 0x%03x", en_piece_name(a),
                      en_piece_name(b), k, en_sounding(P_ROOT), en_sounding_pool(), en_piece_name(b), par[P_ROOT], pool);
                for (k = 0; k < 3; k++) {
                    gtr_mean(0, 1.0f);
                    after += loud / 3.0f;
                }
                dip = 20.0f * log10f((before < after ? before : after) / low);
                CHECK(dip <= most, "%s->%s: a second of the passage is %.1f dB under the quieter of the two presets (%.1f dB before the knob turn, %.1f dB after the passage)",
                      en_piece_name(a), en_piece_name(b), (double)dip, 20.0 * log10((double)before), 20.0 * log10((double)after));
            }
    }

    /* The knob turn itself, all 30 ordered pairs, from inside a VERSE: the section kind stays, the
     * section does not restart, en_bars keeps counting, and a second later the tempo is still the old one */
    {
        int16_t par[P_NPARAMS];
        uint16_t pool;
        int a, b, k;
        for (a = 0; a < EN_NPIECES; a++)
            for (b = 0; b < EN_NPIECES; b++) {
                uint32_t b0;
                float want;
                if (a == b)
                    continue;
                en_init();
                en_piece(a, par, &pool);
                preset(a);
                en_play(1);
                en_next();
                for (k = 0; k < 400 && !(en_section == SEC_VERSE && en_sec_prog > 0.0f); k++)
                    run(0.05f);
                CHECK(en_section == SEC_VERSE && en_sec_prog > 0.0f, "%s: never reached VERSE bar 2", en_piece_name(a));
                b0 = en_bars;
                want = (float)par[P_TEMPO] * 4.0f / 60.0f * (float)(int)(44100.0f / 256.0f) * 256.0f / 44100.0f;
                preset(b);
                run(0.01f);
                CHECK(en_section == SEC_VERSE, "%s->%s left VERSE (got %u)", en_piece_name(a), en_piece_name(b), en_section);
                CHECK(en_sec_prog > 0.0f, "%s->%s restarted the section", en_piece_name(a), en_piece_name(b));
                CHECK(en_bars >= b0, "%s->%s reset en_bars", en_piece_name(a), en_piece_name(b));
                b0 = en_bars;
                run(1.0f);
                CHECK(fabsf((float)(en_bars - b0) - want) <= 1.0f, "%s->%s: %u sixteenths in 1 s, %s's tempo wants %.1f",
                      en_piece_name(a), en_piece_name(b), en_bars - b0, en_piece_name(a), (double)want);
            }
        CHECK(!bad && peak < 1.0f, "pair switches produced NaN or clip (%f)", (double)peak);

        /* Preset switch while stopped composes a new song from INTRO */
        en_play(0);
        run(0.1f);
        preset(SUB_RAW);
        en_play(1);
        run(0.1f);
        CHECK(en_section == SEC_INTRO, "stopped preset switch should start on INTRO (got %u)", en_section);
    }

    /* Preset switch while playing keeps the song's order of sections and its place in it: all 30 ordered
     * pairs, the passage's middle in each form slot it can reach (not the INTRO, which is over by then),
     * beside the same song played without the switch */
    {
        enum { SLOTS = 12, SEEDS = 4 };
        int a, b, s, k, seed;
        for (a = 0; a < EN_NPIECES; a++) {
            uint8_t first[SLOTS], ref[SLOTS];
            int orders = 1;
            for (seed = 0; seed < SEEDS; seed++) {
                song_start(a, seed);
                for (k = 0; k < SLOTS; k++) {
                    CHECK(en_form_pos == k, "%s: slot %u after %d sections", en_piece_name(a), en_form_pos, k);
                    ref[k] = en_section;
                    next_section();
                }
                if (seed == 0)
                    memcpy(first, ref, SLOTS);
                else if (memcmp(first, ref, SLOTS))
                    orders = 2;
                for (b = 0; b < EN_NPIECES; b++)
                    for (s = 1; s < SLOTS; s++) {
                        if (a == b)
                            continue;
                        song_start(a, seed);
                        turn_in_slot(b, s);
                        CHECK(band(b), "%s->%s: the band did not turn", en_piece_name(a), en_piece_name(b));
                        for (k = s; k < SLOTS; k++) {
                            CHECK(en_form_pos == k && en_section == ref[k],
                                  "%s->%s at slot %d, song %d: slot %u is %s, and slot %d is %s without the switch",
                                  en_piece_name(a), en_piece_name(b), s, seed, en_form_pos, EN_SEC_NAME[en_section], k,
                                  EN_SEC_NAME[ref[k]]);
                            next_section();
                        }
                    }
            }
            CHECK(orders == 2, "%s: %d songs all had the same order of sections", en_piece_name(a), SEEDS);
        }

        /* The carried order lasts the song's later times round, even where Chaos makes each a whole new
         * song: Chaos 100 from the switch on, and the second time round has the first one's sections */
        for (a = 0; a < EN_NPIECES; a++)
            for (b = 0; b < EN_NPIECES; b++) {
                uint8_t round1[SLOTS];
                if (a == b)
                    continue;
                song_start(a, 0);
                for (k = 0; k < SLOTS; k++) {
                    round1[k] = en_section;
                    next_section();
                }
                song_start(a, 0);
                turn_in_slot(b, 5);
                en_set(P_CHAOS, 100);
                for (k = 5; k < SLOTS; k++)
                    next_section();
                for (k = 1; k < SLOTS; k++) {
                    CHECK(en_form_pos == k && en_section == round1[k],
                          "%s->%s, second time round: slot %u is %s, and slot %d was %s the first time",
                          en_piece_name(a), en_piece_name(b), en_form_pos, EN_SEC_NAME[en_section], k,
                          EN_SEC_NAME[round1[k]]);
                    next_section();
                }
            }

        /* A new song ends a passage, and takes the new preset's own order: both of Raw's orders have a VERSE
         * fifth, both of DSBM's a DRIFT */
        song_start(SUB_RAW, 0);
        for (k = 0; k < 4; k++)
            next_section();
        CHECK(en_section == SEC_VERSE, "Raw's fifth section should be a VERSE (got %s)", EN_SEC_NAME[en_section]);
        preset(SUB_DSBM);
        en_regrow();
        en_render(buf, 2, 2048);
        CHECK(sounds(SUB_DSBM), "a new song during Raw->DSBM did not end the passage on DSBM's values");
        for (k = 0; k < 4; k++)
            next_section();
        CHECK(en_section == SEC_DRIFT, "a new song in DSBM should have its own fifth section, a DRIFT (got %s)",
              EN_SEC_NAME[en_section]);
    }

    /* A live switch that takes the synth off MIDI out turns its notes off. Into DSBM at the middle, where
     * the synth takes the piano, which strikes its notes and holds none. Into Raw at the passage's end: Raw has
     * no synth, so the old band's fades out across the passage, and Raw's Synth 0 comes with its last bar
     * line. From each preset with a synth, the middle in each form slot it can reach (the CHORUS among them) */
    {
        static const int from[4] = {SUB_COSMIC, SUB_CRADLE, SUB_GAZE, SUB_HELLENIC}, to[2] = {SUB_DSBM, SUB_RAW};
        int a, b, s, k, n;
        for (a = 0; a < 4; a++)
            for (b = 0; b < 2; b++)
                for (s = 1; s < 12; s++) {
                    int16_t par[P_NPARAMS];
                    uint16_t pool;
                    int left = 0;
                    en_piece(from[a], par, &pool);
                    synth_midi_reset();
                    song_start(from[a], 0);
                    turn_in_slot(to[b], s);
                    for (k = 0; k < 8 && to[b] == SUB_RAW; k++)
                        bar();
                    for (n = 0; n < 128; n++) /* Raw sends no synth note; DSBM's piano may be on, turned on by DSBM */
                        left += owed[n] && (to[b] == SUB_RAW || on_mode[n] == par[P_MODE]);
                    CHECK(note_ons > 0, "%s->%s at slot %d: the synth sent no note", en_piece_name(from[a]),
                          en_piece_name(to[b]), s);
                    CHECK(left == 0, "%s->%s at slot %d: a bar after %s, %d of %s's notes are still on", en_piece_name(from[a]),
                          en_piece_name(to[b]), s, to[b] == SUB_RAW ? "the passage" : "the middle", left, en_piece_name(from[a]));
                    for (k = 0; k < 4; k++)
                        bar();
                    CHECK(stray == 0, "%s->%s at slot %d: %d note-offs for a note that had no note-on",
                          en_piece_name(from[a]), en_piece_name(to[b]), s, stray);
                }
    }

    /* MIDI out turned off while a song plays sends all notes off on the channels BM-1 plays on: the synth's
     * (2), the bass's (3) and the drums' (10) */
    {
        const uint32_t want = 1u << 1 | 1u << 2 | 1u << 9; /* channels 2, 3 and 10 */
        song_start(SUB_COSMIC, 0);
        all_off = 0;
        en_set(P_MIDI, 0);
        en_render(buf, 2, 2048);
        CHECK((all_off & want) == want, "MIDI out off mid-song: no all notes off on channels 2, 3 and 10 (mask 0x%x)",
              all_off);
        midi_count = 0;
        en_set(P_MIDI, 0); /* what every preset loaded while MIDI out is off sends */
        en_render(buf, 2, 2048);
        CHECK(midi_count == 0, "MIDI out set to Off while it was off sent %u messages", midi_count);
        en_set(P_MIDI, 1);
    }

    /* Freeze locks harmony */
    {
        uint8_t held_root = en_chord_root;
        en_freeze(1);
        run(8.0f);
        CHECK(en_chord_root == held_root, "chord moved while frozen");
        en_freeze(0);
    }

    /* Parameter extremes: all max & all min stay bounded and NaN-free */
    {
        int p;
        for (p = 0; p < P_NPARAMS; p++)
            en_set(p, en_param_info(p)->hi);
        peak = 0.0f;
        run(5.0f);
        CHECK(!bad && peak < 1.0f, "all max peak %f", (double)peak);
        for (p = 0; p < P_NPARAMS; p++)
            en_set(p, en_param_info(p)->lo);
        run(3.0f);
        CHECK(!bad, "all min NaN");
    }

    /* Stop fades reverb tail cleanly */
    en_init();
    en_play(1);
    run(2.0f);
    en_play(0);
    run(35.0f);
    peak = 0.0f;
    run(1.0f);
    CHECK(peak < 0.02f, "quiet after stop (%f)", (double)peak);
    CHECK(midi_count > 30u, "MIDI out count %u", midi_count);

    /* The master stage's cheaper tanh is the tanh it replaced: within 0.0015 of it everywhere (2e-5 where the
     * stage works, up to 2), never turning down, and exactly 0 for 0 */
    {
        float x, was = -1.0f, worst = 0.0f, worst_to_2 = 0.0f;
        int rising = 1;
        for (x = -8.0f; x <= 8.0f; x += 1.0f / 256.0f) {
            const float y = en_test_tanh(x), err = fabsf(y - tanhf(x));
            if (err > worst) worst = err;
            if (fabsf(x) <= 2.0f && err > worst_to_2) worst_to_2 = err;
            if (y < was) rising = 0;
            was = y;
        }
        CHECK(worst < 0.0015f, "tanh off by %f", (double)worst);
        CHECK(worst_to_2 < 0.00003f, "tanh off by %f up to 2", (double)worst_to_2);
        CHECK(rising, "tanh turns down");
        CHECK(en_test_tanh(0.0f) == 0.0f, "tanh of 0 is %f", (double)en_test_tanh(0.0f));
    }

    /* The voices' and the synth's tanh from a table is the tanh it replaced: within 0.00003 of it everywhere, far
     * out too, never turning down, and exactly 0 for 0; a value that is no number gives one between -1 and 1 */
    {
        static const float FAR[] = {-1e9f, -100.0f, 100.0f, 1e9f};
        float x, was = -1.0f, worst = 0.0f;
        int rising = 1, k;
        for (x = -10.0f; x <= 10.0f; x += 1.0f / 1024.0f) {
            const float y = en_test_tanh_tab(x), err = fabsf(y - tanhf(x));
            if (err > worst) worst = err;
            if (y < was) rising = 0;
            was = y;
        }
        for (k = 0; k < 4; k++) {
            const float err = fabsf(en_test_tanh_tab(FAR[k]) - tanhf(FAR[k]));
            if (err > worst) worst = err;
        }
        CHECK(worst < 0.00003f, "the table's tanh off by %f", (double)worst);
        CHECK(rising, "the table's tanh turns down");
        CHECK(en_test_tanh_tab(0.0f) == 0.0f, "the table's tanh of 0 is %f", (double)en_test_tanh_tab(0.0f));
        CHECK(fabsf(en_test_tanh_tab(nanf(""))) <= 1.0f, "the table's tanh of no number is %f", (double)en_test_tanh_tab(nanf("")));
    }

    /* The fuzz clipper's table is the curve it replaced: within 0.01 of it for every input and bite (0.00002 on
     * average: the old curve jumps at its two knees and a table cannot), turning down only where the old one
     * does (the two edges of the crossover's dead zone), and exactly 0 for 0 */
    {
        static const float BITES[] = {0.0f, 0.30f, 0.31f, 0.50f, 0.62f, 0.76f, 0.84f, 0.92f, 1.0f, 1.3f};
        static const float FAR[] = {-1e9f, -100.0f, 100.0f, 1e9f};
        float worst = 0.0f;
        double sum = 0.0;
        int b, k, count = 0, turns_down = 0;
        for (b = 0; b < (int)(sizeof BITES / sizeof BITES[0]); b++) {
            const float bite = BITES[b];
            float x, was = -2.0f, ref_was = -2.0f;
            for (x = -8.0f; x <= 8.0f; x += 1.0f / 1024.0f) {
                const float y = en_test_dirt(x, bite), ref = dirt_was(x, bite), err = fabsf(y - ref);
                if (err > worst) worst = err;
                sum += (double)err;
                count++;
                if (y < was && ref >= ref_was) turns_down = 1;
                was = y;
                ref_was = ref;
            }
            for (k = 0; k < 4; k++) {
                const float err = fabsf(en_test_dirt(FAR[k], bite) - dirt_was(FAR[k], bite));
                if (err > worst) worst = err;
            }
            CHECK(en_test_dirt(0.0f, bite) == 0.0f, "clipper of 0 is %f at bite %.2f", (double)en_test_dirt(0.0f, bite),
                  (double)bite);
        }
        CHECK(worst < 0.01f, "clipper off by %f", (double)worst);
        CHECK(sum / count < 0.00002, "clipper off by %f on average", sum / count);
        CHECK(!turns_down, "clipper turns down where the old curve did not");
    }

    /* A countdown taken a stretch at a time runs out at the sample where one tested for every sample does
     * (`if (c > 0 && --c == 0)`: from c, at sample c - 1), whatever the chunk and wherever a stretch ends */
    {
        int32_t c;
        uint32_t n, most;
        int wrong = 0;
        for (c = 0; c <= 40; c++)
            for (n = 1; n <= 40; n++)
                for (most = 1; most <= 9; most += 4) {
                    int32_t left = c;
                    const int at = en_test_countdown(&left, n, most);
                    const int want = (c >= 1 && (uint32_t)c <= n) ? c - 1 : -1;
                    const int32_t want_left = (uint32_t)c > n ? c - (int32_t)n : 0;
                    if (at != want || left != want_left) wrong++;
                }
        CHECK(wrong == 0, "countdown by stretches differs from the countdown by samples in %d cases", wrong);
    }

    /* A slow phase run over a chunk is the phase stepped sample by sample, to the last bit, wrap included */
    {
        static const float STARTS[] = {0.0f, 0.37f, 0.9985f, 0.99999f}, INCS[] = {0.23f / 44100.0f, 4.6f / 44100.0f, 0.011f};
        int a, b, wrong = 0;
        uint32_t n, i;
        for (a = 0; a < 4; a++)
            for (b = 0; b < 3; b++)
                for (n = 1; n <= 256; n += 51) {
                    float ph = STARTS[a];
                    for (i = 0; i < n; i++) {
                        ph += INCS[b];
                        if (ph >= 1.0f) ph -= 1.0f;
                    }
                    if (en_test_phase_run(STARTS[a], INCS[b], n) != ph) wrong++;
                }
        CHECK(wrong == 0, "phase run differs from the phase stepped by samples in %d cases", wrong);
    }

    /* The sine for a phase that is never negative is the sine it stands in for, to the last bit: over one turn
     * in steps finer than a table cell, at whole turns, and at phases many turns up */
    {
        float FAR[] = {1.0f, 2.0f, 2.48f, 3.0f, 4.006f, 5.7f, 1023.5f, 16383.999f};
        float ph;
        int k, wrong = 0;
        FAR[3] = nextafterf(3.0f, 0.0f); /* the last phase before a whole turn */
        for (ph = 0.0f; ph < 1.0f; ph += 1.0f / 65536.0f) {
            if (en_test_sine(ph, 1) != en_test_sine(ph, 0)) wrong++;
            if (en_test_sine(ph * 4.006f + 2.0f, 1) != en_test_sine(ph * 4.006f + 2.0f, 0)) wrong++;
        }
        for (k = 0; k < 8; k++)
            if (en_test_sine(FAR[k], 1) != en_test_sine(FAR[k], 0)) wrong++;
        CHECK(wrong == 0, "sine for a phase from 0 up differs from the sine in %d cases", wrong);
        CHECK(fabsf(en_test_sine(0.25f, 1) - 1.0f) < 1e-6f && fabsf(en_test_sine(2.75f, 1) + 1.0f) < 1e-6f,
              "sine of a quarter turn is %f, of three quarters %f", (double)en_test_sine(0.25f, 1),
              (double)en_test_sine(2.75f, 1));
    }

    /* The plate reverb is the reverb it replaced, to the
     * last bit: a click and a burst of noise in, a second out, held to what the old reverb gave at ten samples,
     * dry and with the shimmer. And it gives the same second whatever the lengths of the chunks it is asked in:
     * it takes its input a run of samples ahead of its tank */
    {
        static const struct { uint32_t at; float l, r; } WAS[2][10] = {
            {{1101, 0x0p+0f, 0x0p+0f}, {1280, 0x0p+0f, 0x0p+0f}, {1500, 0x1.566d48p-10f, 0x0p+0f},
             {2047, 0x1.044a72p-9f, 0x1.0817d6p-9f}, {2048, 0x1.bd730ap-10f, 0x1.8f79aep-10f},
             {3000, -0x1.c0aec8p-8f, 0x1.3d265ep-7f}, {4999, -0x1.839668p-7f, -0x1.3bc52ep-12f},
             {9000, 0x1.92a30ep-8f, -0x1.1e0f34p-6f}, {20000, -0x1.06efcep-10f, -0x1.522612p-10f},
             {44099, 0x1.4785e6p-10f, -0x1.90dbe6p-10f}},
            {{1101, 0x0p+0f, 0x0p+0f}, {1280, 0x0p+0f, 0x0p+0f}, {1500, 0x1.566d48p-10f, 0x0p+0f},
             {2047, 0x1.044af2p-9f, 0x1.08176ap-9f}, {2048, 0x1.bd73e4p-10f, 0x1.8f78f2p-10f},
             {3000, -0x1.e2fd4cp-8f, 0x1.4bda4ep-7f}, {4999, -0x1.74b1a4p-7f, -0x1.5249ccp-11f},
             {9000, 0x1.9cd3d6p-8f, -0x1.22adacp-6f}, {20000, -0x1.b60fdep-11f, -0x1.71fd9ep-10f},
             {44099, 0x1.50efa6p-10f, -0x1.53764ep-10f}}};
        static const uint32_t RUNS[] = {256, 1, 37, 128, 129};
        static float out[2][2 * 44100];
        int shim, a;
        for (shim = 0; shim < 2; shim++)
            for (a = 0; a < 5; a++) {
                float *l = out[a > 0], *r = l + 44100;
                uint32_t t, j, k;
                for (t = 0; t < 44100; t += RUNS[a]) {
                    const uint32_t n = 44100 - t < RUNS[a] ? 44100 - t : RUNS[a];
                    for (j = t; j < t + n; j++)
                        l[j] = j == 0 ? 1.0f : j < 600 ? 0.25f * (float)((int)(j * 7919u % 201u) - 100) * 0.01f : 0.0f;
                    en_test_plate(l + t, r + t, n, shim, t == 0);
                }
                if (a == 0) {
                    int wrong = 0;
                    for (k = 0; k < 10; k++)
                        if (l[WAS[shim][k].at] != WAS[shim][k].l || r[WAS[shim][k].at] != WAS[shim][k].r) wrong++;
                    CHECK(wrong == 0, "the plate differs from the old reverb at %d of 10 samples (shimmer %d)", wrong, shim);
                } else {
                    CHECK(memcmp(out[0], out[1], sizeof out[0]) == 0,
                          "the plate asked in chunks of %u differs from the plate in chunks of 256 (shimmer %d)",
                          (unsigned)RUNS[a], shim);
                }
            }
    }

    /* A tap of SEL, the detour: at the next bar line the song leaves its
     * section for a buildup of 4 bars, then a breakdown of 8, and goes on to its next VERSE, the first one ahead of
     * the section it left in its order of sections, from that VERSE's first bar. With no VERSE ahead, to the VERSE
     * of its next time round. From there the song goes on in its order. Raw has its VERSEs in slots 1 and 4;
     * DSBM in slots 1 and 5 */
    {
        static const struct { uint8_t piece, from, to; } CASE[] = {
            {SUB_RAW, 1, 4},  /* out of a VERSE: the VERSE after it, not the same one */
            {SUB_DSBM, 1, 5},
            {SUB_RAW, 2, 4},  /* out of the BRIDGE */
            {SUB_RAW, 0, 1},  /* out of the INTRO */
            {SUB_RAW, 4, 1},  /* out of the last VERSE: the next time round */
            {SUB_RAW, 11, 1}, /* out of the OUTRO */
            {SUB_DSBM, 6, 1},
        };
        int a, k;
        size_t c;
        for (c = 0; c < sizeof CASE / sizeof CASE[0]; c++) {
            const uint8_t from = CASE[c].from, to = CASE[c].to;
            uint8_t order[12];
            a = CASE[c].piece;
            song_start(a, 0);
            for (k = 0; k < 12; k++) { /* the song's order, without a tap */
                order[k] = en_section;
                next_section();
            }
            song_start(a, 0);
            for (k = 0; k < from; k++)
                next_section();
            bar();
            CHECK(en_form_pos == from && en_section == order[from] && en_sec_prog > 0.0f,
                  "%s: the tap should come in the second bar of slot %u (slot %u, %s)", en_piece_name(a), from, en_form_pos,
                  EN_SEC_NAME[en_section]);
            CHECK(en_detour() == SEC_BUILDUP, "%s: a tap in slot %u does not say it starts a buildup", en_piece_name(a), from);
            for (k = 0; k < 12; k++) {
                bar();
                CHECK(en_section == (k < 4 ? SEC_BUILDUP : SEC_BREAKDOWN), "%s, a tap in slot %u: bar %d after it is in %s",
                      en_piece_name(a), from, k + 1, EN_SEC_NAME[en_section]);
            }
            bar();
            CHECK(en_section == SEC_VERSE && en_form_pos == to && en_sec_prog == 0.0f,
                  "%s, a tap in slot %u (%s): after the breakdown the song is in %s, slot %u, %.2f of it played, not in the first bar of the VERSE in slot %u",
                  en_piece_name(a), from, EN_SEC_NAME[order[from]], EN_SEC_NAME[en_section], en_form_pos, (double)en_sec_prog, to);
            next_section();
            CHECK(en_form_pos == to + 1 && en_section == order[to + 1],
                  "%s, a tap in slot %u: the section after the VERSE in slot %u is %s in slot %u, not %s", en_piece_name(a), from,
                  to, EN_SEC_NAME[en_section], en_form_pos, EN_SEC_NAME[order[to + 1]]);
        }

        /* a second tap, in the buildup, starts the breakdown at the next bar line; a tap in the breakdown does
         * nothing, and it plays its eight bars */
        song_start(SUB_RAW, 0);
        next_section();
        CHECK(en_detour() == SEC_BUILDUP, "the first tap does not say it starts a buildup");
        bar();
        bar();
        CHECK(en_section == SEC_BUILDUP && en_detour() == SEC_BREAKDOWN, "a tap in the second bar of the buildup (%s) does not say it starts the breakdown",
              EN_SEC_NAME[en_section]);
        for (k = 0; k < 8; k++) {
            bar();
            CHECK(en_section == SEC_BREAKDOWN, "bar %d after the second tap is in %s", k + 1, EN_SEC_NAME[en_section]);
            CHECK(en_detour() == 0, "a tap in bar %d of the breakdown says it starts something", k + 1);
        }
        bar();
        CHECK(en_section == SEC_VERSE && en_form_pos == 4 && en_sec_prog == 0.0f,
              "after the breakdown of a second tap the song is in %s, slot %u, not in the first bar of its next VERSE, in slot 4",
              EN_SEC_NAME[en_section], en_form_pos);

        /* the defaults for what was left open. Stopped, a tap does nothing */
        song_start(SUB_RAW, 0);
        next_section();
        en_play(0);
        en_render(buf, 2, 2048);
        CHECK(en_detour() == 0, "a tap while stopped says it starts something");
        en_play(1);
        bar();
        bar();
        CHECK(en_section == SEC_INTRO, "PLAY after a tap while stopped: %s, not the INTRO of a new song", EN_SEC_NAME[en_section]);

        /* a tap the engine gets after a stop starts nothing either: MIDI continue goes on in the VERSE */
        song_start(SUB_RAW, 0);
        next_section();
        en_clock(EN_CLK_STOP);
        en_detour();
        en_render(buf, 2, 2048);
        en_clock(EN_CLK_CONTINUE);
        bar();
        bar();
        CHECK(en_section == SEC_VERSE, "a stop, then a tap, before the engine saw either: %s after MIDI continue", EN_SEC_NAME[en_section]);

        /* while REC holds the song the tap is kept: the buildup starts at the first bar line after REC is let go */
        song_start(SUB_RAW, 0);
        next_section();
        en_freeze(1);
        CHECK(en_detour() == SEC_BUILDUP, "a tap while REC holds the song does not say it starts a buildup");
        bar();
        bar();
        CHECK(en_section == SEC_VERSE, "REC holds the song, and a tap took it to %s", EN_SEC_NAME[en_section]);
        en_freeze(0);
        bar();
        CHECK(en_section == SEC_BUILDUP, "the bar after REC is let go is in %s, not in the buildup of the tap it kept",
              EN_SEC_NAME[en_section]);

        /* REC held in the buildup: its four bars repeat, and the roll swells no further than its last bar's */
        {
            float drums[2] = {0.0f, 0.0f};
            verse_start(SUB_RAW);
            en_detour();
            gtr_mean(2, 0.0f);
            en_freeze(1);
            for (k = 0; k < 2; k++) { /* bars 5 to 8 of the hold, then bars 13 to 16 */
                uint32_t to;
                gtr_mean(4, 0.0f);
                for (to = en_bars + 64u; en_bars < to;) {
                    en_render(buf, 16, 2048);
                    drums[k] += en_drm_level;
                }
            }
            CHECK(en_section == SEC_BUILDUP && drums[1] < 1.1f * drums[0],
                  "REC held in the buildup (%s): the drums are at %.0f in bars 13 to 16 of the hold, at %.0f in bars 5 to 8",
                  EN_SEC_NAME[en_section], (double)drums[1], (double)drums[0]);
        }

        /* EDIT ends a detour whatever else waits: a second tap in the same bar of the buildup starts nothing */
        song_start(SUB_RAW, 0);
        next_section();
        en_detour();
        bar();
        CHECK(en_section == SEC_BUILDUP, "a tap, before EDIT: the bar after is in %s, not in the buildup", EN_SEC_NAME[en_section]);
        en_detour();
        next_section();
        CHECK(en_section == SEC_BRIDGE, "a tap, then EDIT, in a bar of the buildup: the bar after is in %s, not in the song's next section",
              EN_SEC_NAME[en_section]);
        bar();
        CHECK(en_section == SEC_BRIDGE, "a tap, then EDIT, in a bar of the buildup: two bars after, %s", EN_SEC_NAME[en_section]);

        /* in a preset passage a tap does nothing, a tap from before it too */
        song_start(SUB_RAW, 0);
        next_section();
        en_detour();
        preset(SUB_COSMIC);
        bar();
        CHECK(en_section == SEC_VERSE, "a tap, then PRESETS before the bar line: the passage began in %s", EN_SEC_NAME[en_section]);
        CHECK(en_detour() == 0, "a tap in a preset passage says it starts something");
        bar();
        CHECK(en_section == SEC_VERSE, "a tap in a preset passage took the song to %s", EN_SEC_NAME[en_section]);

        /* EDIT in a detour ends it at the next bar line: the song goes on to its next section. In the buildup
         * (k 0) and in the breakdown (k 1) */
        for (k = 0; k < 2; k++) {
            uint8_t slot;
            int t;
            song_start(SUB_RAW, 0);
            next_section();
            slot = en_form_pos;
            en_detour();
            for (t = 0; t < 2 + 4 * k; t++)
                bar();
            CHECK(en_section == SEC_BUILDUP + k, "case %d: EDIT should come in %s (%s)", k, EN_SEC_NAME[SEC_BUILDUP + k],
                  EN_SEC_NAME[en_section]);
            next_section();
            CHECK(en_form_pos == slot + 1 && en_section == SEC_BRIDGE && en_sec_prog == 0.0f,
                  "EDIT in the %s: slot %u, %s in the bar after, not the song's next section, a BRIDGE in slot %u",
                  EN_SEC_NAME[SEC_BUILDUP + k], en_form_pos, EN_SEC_NAME[en_section], slot + 1);
        }

        /* PRESETS turned in a detour: it ends at the next bar line, the song is back in its section, and the
         * passage runs as it does without a detour, to the new band at its middle */
        song_start(SUB_RAW, 0);
        next_section();
        en_detour();
        bar();
        bar();
        preset(SUB_COSMIC);
        bar();
        CHECK(en_section == SEC_VERSE && en_sec_prog == 0.0f && band(SUB_RAW),
              "PRESETS in the buildup: the bar after is in %s, not in the first bar of Raw's VERSE", EN_SEC_NAME[en_section]);
        for (k = 0; k < 8; k++)
            bar4(4 + k); /* EDIT at each fourth bar, so that no section of the two bands' is left behind */
        CHECK(band(SUB_COSMIC) && en_section < SEC_BUILDUP, "PRESETS in the buildup: no Cosmic in a section of the song after the middle of the passage (%s)",
              EN_SEC_NAME[en_section]);

        /* a stop drops the detour, with a passage begun in it too (k 1): MIDI continue goes on in the section
         * the song left, from its first bar. A new song drops it too */
        for (k = 0; k < 2; k++) {
            song_start(SUB_RAW, 0);
            next_section();
            en_detour();
            bar();
            bar();
            if (k)
                preset(SUB_DSBM);
            en_clock(EN_CLK_STOP);
            en_render(buf, 2, 2048);
            CHECK(en_section == SEC_VERSE, "a stop in the buildup, case %d: the song is in %s", k, EN_SEC_NAME[en_section]);
            en_clock(EN_CLK_CONTINUE);
            bar();
            CHECK(en_section == SEC_VERSE && en_sec_prog == 0.0f, "MIDI continue after a stop in the buildup, case %d: %s, %.2f of it played",
                  k, EN_SEC_NAME[en_section], (double)en_sec_prog);
        }
        /* a stop drops the second tap that waits in the buildup too: MIDI continue starts no new buildup */
        song_start(SUB_RAW, 0);
        next_section();
        en_detour();
        bar();
        bar();
        CHECK(en_section == SEC_BUILDUP, "a tap, before the second tap and the stop: %s, not the buildup", EN_SEC_NAME[en_section]);
        en_detour();
        en_clock(EN_CLK_STOP);
        en_render(buf, 2, 2048);
        en_clock(EN_CLK_CONTINUE);
        bar();
        bar();
        CHECK(en_section == SEC_VERSE, "a second tap, then a stop, in the buildup: %s two bars after MIDI continue", EN_SEC_NAME[en_section]);
        song_start(SUB_RAW, 0);
        next_section();
        en_detour();
        bar();
        CHECK(en_section == SEC_BUILDUP, "a tap, before the new song: %s, not the buildup", EN_SEC_NAME[en_section]);
        en_detour();
        en_regrow();
        bar();
        bar();
        CHECK(en_section == SEC_INTRO && en_form_pos == 0, "a new song in the buildup, with a tap waiting: %s, slot %u two bars later",
              EN_SEC_NAME[en_section], en_form_pos);

        /* a key's held note holds through the detour: the buildup and the breakdown play on that chord */
        song_start(SUB_COSMIC, 0);
        next_section();
        en_key(67, 1); /* G, held down, is II: in C# Phrygian D */
        en_detour();
        for (k = 0; k < 13; k++) {
            bar();
            CHECK(en_live_pc == 2 && en_chord_root == 2, "a held G, bar %d after the tap (%s): pull %u, chord root %u", k + 1,
                  EN_SEC_NAME[en_section], en_live_pc, en_chord_root);
            CHECK(k == 12 || en_section == (k < 4 ? SEC_BUILDUP : SEC_BREAKDOWN), "a held G, bar %d after the tap: in %s, not in the detour",
                  k + 1, EN_SEC_NAME[en_section]);
        }

        /* a tap in the last bar of a section leaves from that section, not from the one after it: out of the
         * INTRO's last bar the next VERSE is the one in slot 1, which a detour out of that VERSE would skip */
        song_start(SUB_RAW, 0);
        bar();
        bar();
        bar();
        CHECK(en_section == SEC_INTRO, "the fourth bar of a song is in %s", EN_SEC_NAME[en_section]);
        en_detour();
        bar();
        CHECK(en_section == SEC_BUILDUP, "a tap in the INTRO's last bar: the bar after is in %s, not in the buildup", EN_SEC_NAME[en_section]);
        for (k = 0; k < 12; k++)
            bar();
        CHECK(en_section == SEC_VERSE && en_form_pos == 1 && en_sec_prog == 0.0f,
              "a tap in the INTRO's last bar: after the breakdown %s, slot %u, not the first bar of the VERSE in slot 1",
              EN_SEC_NAME[en_section], en_form_pos);

        /* with no VERSE ahead the song goes round as it does at its end: at Chaos 100 that is a whole new song,
         * so the VERSE after a detour out of the OUTRO has another riff than the first time round's VERSE.
         * Without the tap (k 0), then with it (k 1). Two songs of Raw start their VERSE with the same bar one time
         * in 25, a new time round and the one before it as often. The check read song 0 alone, which
         * was one of them by three of the twelve arrangements; it counts songs 0 to 23 and holds them to a third, a
         * limit of this check's own (none to four keep the bar, by the arrangement) */
        for (k = 0; k < 2; k++) {
            int8_t first[EN_NRIFF];
            int t, seed, same = 0;
            for (seed = 0; seed < 24; seed++) {
                song_start(SUB_RAW, seed);
                en_set(P_CHAOS, 100);
                en_set(P_SHRIEK, 0);
                next_section();
                memcpy(first, (const void *)en_riff_step, EN_NRIFF);
                for (t = 1; t < 11; t++)
                    next_section();
                CHECK(en_section == SEC_OUTRO && en_form_pos == 11, "case %d: ten sections after the first VERSE the song is in %s, slot %u",
                      k, EN_SEC_NAME[en_section], en_form_pos);
                if (k) {
                    CHECK(en_detour() == SEC_BUILDUP, "a tap in the OUTRO does not say it starts a buildup");
                    bar();
                    CHECK(en_section == SEC_BUILDUP, "a tap in the OUTRO: the bar after is in %s, not in the buildup", EN_SEC_NAME[en_section]);
                    for (t = 0; t < 12; t++)
                        bar();
                } else {
                    next_section();
                }
                CHECK(en_section == SEC_VERSE && en_form_pos == 1 && en_sec_prog == 0.0f,
                      "Chaos 100, song %d, out of the OUTRO %s: %s in slot %u, %.2f of it played, not in the first bar of a new time round's VERSE",
                      seed, k ? "by a detour" : "at its end", EN_SEC_NAME[en_section], en_form_pos, (double)en_sec_prog);
                same += riff_is(first);
            }
            CHECK(same <= 8, "Chaos 100, out of the OUTRO %s: %d of 24 songs start the new time round's VERSE with the first time round's riff",
                  k ? "by a detour" : "at its end", same);
            printf("  Chaos 100, out of the OUTRO %s: %d of 24 songs keep the VERSE's first bar\n", k ? "by a detour" : "at its end", same);
        }

        /* Every preset has twelve buildups and twelve breakdowns, told apart by what is played:
         * any two of a kind differ in their drum
         * bars, and in the shape of their riff, its steps counted from its first note, so that one figure at
         * another pitch is no other figure. Of a breakdown the first three bars: a fill may fall in the fourth */
        for (a = 0; a < EN_NPIECES; a++) {
            static uint16_t drums[ARR_N][8][EN_NDRUM];
            static int8_t riff[ARR_N][8][EN_NRIFF];
            const int pairs = en_test_arr_count(a, SEC_BUILDUP);
            int i, j, b, s, kind;
            for (i = 0; i < pairs; i++) {
                song_start(a, 0);
                next_section();
                en_test_detour(i + 1);
                en_detour();
                for (b = 0; b < 8; b++) {
                    bar();
                    memcpy(drums[i][b], (const void *)en_drum_pat, sizeof drums[i][b]);
                    memcpy(riff[i][b], (const void *)en_riff_step, EN_NRIFF);
                }
                for (kind = 0; kind < 2; kind++) {
                    int first = -128;
                    for (b = 4 * kind; b < 4 * kind + 4; b++)
                        for (s = 0; s < EN_NRIFF; s++)
                            if (riff[i][b][s] != -128) {
                                if (first == -128)
                                    first = riff[i][b][s];
                                riff[i][b][s] = (int8_t)(riff[i][b][s] - first);
                            }
                }
            }
            for (kind = 0; kind < 2; kind++)
                for (i = 0; i < pairs; i++) {
                    const size_t bars = kind ? 3 : 4;
                    for (j = i + 1; j < pairs; j++) {
                        CHECK(memcmp(drums[i][4 * kind], drums[j][4 * kind], bars * sizeof drums[0][0]) != 0,
                              "%s: %ss %d and %d have the same drum bars", en_piece_name(a), EN_SEC_NAME[SEC_BUILDUP + kind], i + 1, j + 1);
                        CHECK(memcmp(riff[i][4 * kind], riff[j][4 * kind], bars * sizeof riff[0][0]) != 0,
                              "%s: %ss %d and %d have one riff, at the same pitch or at another", en_piece_name(a),
                              EN_SEC_NAME[SEC_BUILDUP + kind], i + 1, j + 1);
                    }
                }
        }

        /* the detour is no hole in the song, and leaves none after it: in no preset is a second of it, or of the
         * VERSE the song goes on to, quieter than the quietest second of the same song without it, the buildup's
         * last beat apart. Each of a preset's twelve pairs of patterns. The song is song 0 with the INTRO it drew among
         * six, whose quietest second is in that INTRO in Hellenic and Lover: by a louder INTRO the song has no second as quiet.
         * Quieter by half a decibel or more: Raw's first pair by the seventh arrangement is 0.1 dB over the song's
         * quietest second with the oscillators and 0.1 dB under it with the recorded string (lead_test), and neither is a hole */
        for (a = 0; a < EN_NPIECES; a++) {
            float song, detour;
            intro_of_six();
            en_init();
            en_seed(0);
            preset(a);
            en_play(1);
            song = quietest_second(0);
            for (k = 1; k <= en_test_arr_count(a, SEC_BUILDUP); k++) {
                verse_start(a);
                en_test_detour(k);
                en_detour();
                detour = quietest_second(1);
                printf("  detour %-8s %d: its quietest second %.1f dB, the VERSE after it %.1f dB, the song's %.1f dB\n", en_piece_name(a), k,
                       20.0 * log10((double)detour + 1e-9), 20.0 * log10((double)verse_after + 1e-9), 20.0 * log10((double)song + 1e-9));
                CHECK(song > 0.0f && detour >= 0.944f * song, "%s, pair %d: the quietest second of the detour is at %.4f, of the song without it at %.4f",
                      en_piece_name(a), k, (double)detour, (double)song);
                CHECK(verse_after >= song, "%s, pair %d: the quietest second of the VERSE after the detour is at %.4f, of the song without it at %.4f",
                      en_piece_name(a), k, (double)verse_after, (double)song);
            }
        }
        en_test_arr(chosen);
    }

    /* DSBM's synth is the piano. Its left hand strikes the bar's chord at each bar line of a VERSE: one note
     * under middle C, the chord's root. (Audio on the engine's own tempo: a bar by MIDI clock is too short for
     * the synth to come in, and it sends no note until it has) */
    {
        int k, n;
        song_start(SUB_DSBM, 0);
        CHECK(en_sounding(P_SCOL) == 2, "DSBM's Colour is %d, and the piano is 2", en_sounding(P_SCOL));
        while (en_section != SEC_VERSE)
            gtr_mean(1, 0.0f);
        for (k = 0; k < 8; k++) { /* from after one bar line to after the next */
            int low = 0, root = -1;
            synth_midi_reset();
            gtr_mean(1, 0.0f);
            for (n = 0; n < note_ons && n < 32; n++)
                if (on_list[n] < 60) {
                    low++;
                    root = on_list[n] % 12;
                }
            CHECK(low == 1 && root == en_chord_root, "DSBM, bar %d of the VERSE: %d notes under middle C, the last on %d, "
                  "and the chord's root is %d", k + 2, low, root, en_chord_root);
        }
        /* with Octave at -2 the left hand stays in its octave, the lowest the piano has a recorded note for */
        en_set(P_SOCT, -2);
        gtr_mean(1, 0.0f);
        synth_midi_reset();
        gtr_mean(1, 0.0f);
        for (n = 0; n < note_ons && n < 32; n++)
            CHECK(on_list[n] >= 48, "DSBM with Octave at -2: the piano played note %d, under the C below middle C", on_list[n]);
        CHECK(note_ons > 0, "DSBM with Octave at -2: the piano played no note in a bar");
    }

    /* ALGORITHM turned while the song plays keeps the song and moves its notes into the new mode over 8 bars,
     * from the next bar line, as a
     * preset's passage counts its sixteen. Beside the same song without the turn, for the bar the passage begins
     * in, its 8 bars and the 4 after them: the section, the place in the song and the riff's steps are the song's
     * own; the scale changes on bar lines only, a note at a time (one leaves, one comes), and is the new mode's
     * from the bar line that ends the 8 bars, where the mode is the new one too; every note of the chord is in the
     * scale that sounds in its bar, but in a bar where the song without the turn has a note outside its own (the
     * cadences raise one) */
    {
        static const int TURN[3][2] = {{SUB_RAW, MODE_PHRYGIAN}, {SUB_RAW, MODE_LYDIAN}, {SUB_COSMIC, MODE_DIM}};
        int t, k, n, i;
        for (t = 0; t < 3; t++) {
            const int piece = TURN[t][0], mode = TURN[t][1];
            uint8_t sec_was[13], pos_was[13], out_was[13];
            int8_t riff_was[13][EN_NRIFF];
            int16_t par[P_NPARAMS];
            uint16_t pool0;
            int moved = 0;
            en_piece(piece, par, &pool0);
            song_start(piece, 0);
            bar();
            bar();
            for (k = 0; k < 13; k++) {
                bar();
                sec_was[k] = en_section;
                pos_was[k] = en_form_pos;
                memcpy(riff_was[k], (const void *)en_riff_step, EN_NRIFF);
                out_was[k] = 0;
                for (i = 0; i < EN_NSYN; i++)
                    out_was[k] |= !(pool0 >> ((en_chord[i] + 12 - par[P_ROOT]) % 12) & 1u);
            }
            song_start(piece, 0);
            bar();
            bar();
            en_mode(mode, EN_MODE_POOL[mode]);
            en_render(buf, 2, 2048);
            CHECK(en_sounding_pool() == pool0 && en_sounding(P_MODE) == par[P_MODE],
                  "%s to %s: the scale is 0x%03x and the mode %d before the first bar line", en_piece_name(piece),
                  EN_MODE_NAME[mode], en_sounding_pool(), en_sounding(P_MODE));
            for (k = 0; k < 13; k++) {
                uint32_t was = en_sounding_pool(), now, x;
                int bits = 0, left = 0, came = 0;
                step();
                now = en_sounding_pool();
                for (x = was & ~now; x; x &= x - 1u)
                    left++;
                for (x = now & ~was; x; x &= x - 1u)
                    came++;
                bits = left + came;
                moved += bits > 0;
                CHECK(left <= 1 && came <= 1 && (bits == 0 || (k >= 1 && k <= 8)), "%s to %s, bar %d: the scale went from "
                      "0x%03x to 0x%03x at its bar line", en_piece_name(piece), EN_MODE_NAME[mode], k + 1, was, now);
                for (n = 1; n < 16; n++) {
                    step();
                    CHECK(en_sounding_pool() == now, "%s to %s, bar %d: the scale changed inside the bar",
                          en_piece_name(piece), EN_MODE_NAME[mode], k + 1);
                }
                CHECK(en_section == sec_was[k] && en_form_pos == pos_was[k] &&
                          !memcmp(riff_was[k], (const void *)en_riff_step, EN_NRIFF),
                      "%s to %s, bar %d: in %s at place %d, and the song without the turn in %s at place %d, or another "
                      "riff", en_piece_name(piece), EN_MODE_NAME[mode], k + 1, EN_SEC_NAME[en_section], en_form_pos,
                      EN_SEC_NAME[sec_was[k]], pos_was[k]);
                CHECK(now >> ((en_chord_root + 12 - en_sounding(P_ROOT)) % 12) & 1u, "%s to %s, bar %d: the chord's root %d is "
                      "outside the scale 0x%03x", en_piece_name(piece), EN_MODE_NAME[mode], k + 1, en_chord_root, now);
                for (i = 0; i < EN_NSYN; i++)
                    CHECK(out_was[k] || (now >> ((en_chord[i] + 12 - en_sounding(P_ROOT)) % 12) & 1u), "%s to %s, bar %d: the chord's "
                          "note %d is outside the scale 0x%03x", en_piece_name(piece), EN_MODE_NAME[mode], k + 1,
                          en_chord[i], now);
                CHECK(en_sounding(P_MODE) == (k < 8 ? par[P_MODE] : mode) && (k < 8 || now == EN_MODE_POOL[mode]),
                      "%s to %s, bar %d: the mode is %d and the scale 0x%03x", en_piece_name(piece), EN_MODE_NAME[mode],
                      k + 1, en_sounding(P_MODE), now);
            }
            CHECK(moved >= 1 && (moved >= 2 || mode == MODE_PHRYGIAN), "%s to %s: the scale moved at %d bar lines only", en_piece_name(piece), EN_MODE_NAME[mode], moved);
        }
    }

    /* The edges of ALGORITHM's passage. Turned again inside it: 8 bars more from the next bar line, from the scale
     * that sounds then. REC
     * holds it. A stop ends it on the new mode, and so does a new song. A scale set by hand ends it on that scale.
     * A preset turned to takes the scale from where it is. Stopped, the mode is there at once. Turned during a
     * preset's passage, it is where that passage's scale is going */
    {
        int k;
        uint32_t was;
        song_start(SUB_RAW, 0);
        en_mode(MODE_LYDIAN, EN_MODE_POOL[MODE_LYDIAN]);
        for (k = 0; k < 3; k++)
            bar();
        was = en_sounding_pool();
        CHECK(was != EN_MODE_POOL[MODE_LYDIAN] && was != EN_MODE_POOL[MODE_AEOLIAN], "three bars into Aeolian to Lydian the "
              "scale is 0x%03x", was);
        en_mode(MODE_DIM, EN_MODE_POOL[MODE_DIM]);
        for (k = 0; k < 8; k++)
            bar();
        CHECK(en_sounding(P_MODE) == MODE_AEOLIAN, /* the scale's last note comes before the last bar line, by rounding */
              "ALGORITHM turned again: eight bars on, the scale is 0x%03x and the mode %d", en_sounding_pool(), en_sounding(P_MODE));
        bar();
        CHECK(en_sounding_pool() == EN_MODE_POOL[MODE_DIM] && en_sounding(P_MODE) == MODE_DIM,
              "ALGORITHM turned again: nine bars on, the scale is 0x%03x and the mode %d", en_sounding_pool(), en_sounding(P_MODE));

        song_start(SUB_RAW, 0);
        en_mode(MODE_PHRYGIAN, EN_MODE_POOL[MODE_PHRYGIAN]);
        bar();
        bar();
        was = en_sounding_pool();
        en_freeze(1);
        for (k = 0; k < 10; k++)
            bar();
        CHECK(en_sounding_pool() == was, "REC held the song for ten bars and the scale went from 0x%03x to 0x%03x", was,
              en_sounding_pool());
        en_freeze(0);
        for (k = 0; k < 7; k++)
            bar();
        CHECK(en_sounding_pool() == EN_MODE_POOL[MODE_PHRYGIAN] && en_sounding(P_MODE) == MODE_PHRYGIAN,
              "REC let go: after the passage's bars the scale is 0x%03x", en_sounding_pool());

        for (k = 0; k < 4; k++) { /* 0 a stop, 1 a new song, 2 a scale set by hand, 3 a preset turned to */
            song_start(SUB_RAW, 0);
            en_mode(MODE_PHRYGIAN, EN_MODE_POOL[MODE_PHRYGIAN]);
            bar();
            bar();
            if (k == 0)
                en_play(0);
            else if (k == 1)
                en_regrow();
            else if (k == 2)
                en_pool(0x5ADu ^ 0x004u); /* Aeolian with its second note off */
            else
                preset(SUB_GAZE);
            en_render(buf, 2, 2048);
            if (k < 2)
                CHECK(en_sounding_pool() == EN_MODE_POOL[MODE_PHRYGIAN] && en_sounding(P_MODE) == MODE_PHRYGIAN,
                      "%s in ALGORITHM's passage: the scale is 0x%03x and the mode %d", k ? "a new song" : "a stop",
                      en_sounding_pool(), en_sounding(P_MODE));
            else if (k == 2)
                CHECK(en_sounding_pool() == (0x5ADu ^ 0x004u) && en_sounding(P_MODE) == MODE_PHRYGIAN, "a scale set by "
                      "hand in ALGORITHM's passage: the scale is 0x%03x and the mode %d", en_sounding_pool(), en_sounding(P_MODE));
            if (k >= 2) { /* and nothing moves the scale after it but the preset's own passage */
                int b;
                for (b = 0; b < 17; b++)
                    bar();
                CHECK(k == 2 ? en_sounding_pool() == (0x5ADu ^ 0x004u) : sounds(SUB_GAZE), "%s in ALGORITHM's passage: "
                      "seventeen bars on the scale is 0x%03x", k == 2 ? "a scale set by hand" : "a preset turned to",
                      en_sounding_pool());
            }
        }

        song_start(SUB_RAW, 0); /* Root turned in the passage: the root at once, and the passage goes on to its end */
        en_mode(MODE_LYDIAN, EN_MODE_POOL[MODE_LYDIAN]);
        bar();
        bar();
        en_set(P_ROOT, 7);
        en_render(buf, 2, 2048);
        CHECK(en_sounding(P_ROOT) == 7 && en_sounding_pool() != EN_MODE_POOL[MODE_LYDIAN], "Root turned in ALGORITHM's "
              "passage: the root is %d and the scale 0x%03x", en_sounding(P_ROOT), en_sounding_pool());
        for (k = 0; k < 7; k++)
            bar();
        CHECK(en_sounding(P_ROOT) == 7 && en_sounding_pool() == EN_MODE_POOL[MODE_LYDIAN] && en_sounding(P_MODE) == MODE_LYDIAN,
              "Root turned in ALGORITHM's passage: at its end the root is %d and the scale 0x%03x", en_sounding(P_ROOT),
              en_sounding_pool());

        en_init();
        preset(SUB_RAW);
        en_mode(MODE_DIM, EN_MODE_POOL[MODE_DIM]);
        en_render(buf, 2, 2048);
        CHECK(en_sounding_pool() == EN_MODE_POOL[MODE_DIM] && en_sounding(P_MODE) == MODE_DIM,
              "ALGORITHM turned while stopped: the scale is 0x%03x and the mode %d", en_sounding_pool(), en_sounding(P_MODE));

        song_start(SUB_RAW, 0);
        bar();
        preset(SUB_COSMIC);
        bar();
        bar();
        en_mode(MODE_DIM, EN_MODE_POOL[MODE_DIM]);
        for (k = 0; k < 16; k++)
            bar();
        CHECK(en_sounding_pool() == EN_MODE_POOL[MODE_DIM] && en_sounding(P_MODE) == MODE_DIM && band(SUB_COSMIC) == 0 &&
                  en_sounding(P_TEMPO) == 164,
              "ALGORITHM turned in Raw to Cosmic: at the passage's end the scale is 0x%03x, the mode %d and the tempo %d",
              en_sounding_pool(), en_sounding(P_MODE), en_sounding(P_TEMPO));
    }

    /* ALGORITHM's passage as it sounds, from inside a VERSE, in two presets. No second of it is more than 1.5 dB
     * under the same second of the song without the turn. And over MIDI out no note stays on across a step of the
     * scale: a bar line after one, every synth note that is on was turned on in the key that sounds, and the bass's
     * too, or it is on the chord's root. A note pulled on the keys before the turn is still the pulled note, and the
     * song is held on it where the new mode has it, on the scale's note beside it where it does not */
    {
        static const int TURN[2][2] = {{SUB_RAW, MODE_LYDIAN}, {SUB_COSMIC, MODE_DIM}};
        int t, k, n;
        for (t = 0; t < 2; t++) {
            float was[14];
            uint32_t at;
            int steps = 0, left = 0, bass_left = 0;
            float dip = 0.0f;
            verse_start(TURN[t][0]);
            for (k = 0; k < 14; k++) {
                gtr_mean(0, 1.0f);
                was[k] = loud;
            }
            verse_start(TURN[t][0]);
            en_mode(TURN[t][1], EN_MODE_POOL[TURN[t][1]]);
            for (k = 0; k < 14; k++) {
                gtr_mean(0, 1.0f);
                if (20.0f * log10f(was[k] / loud) > dip)
                    dip = 20.0f * log10f(was[k] / loud);
            }
            CHECK(dip <= 1.5f, "%s to %s: a second of the passage is %.1f dB under the song without the turn",
                  en_piece_name(TURN[t][0]), EN_MODE_NAME[TURN[t][1]], (double)dip);
            CHECK(en_sounding_pool() == EN_MODE_POOL[TURN[t][1]], "%s to %s: fourteen seconds on the scale is 0x%03x",
                  en_piece_name(TURN[t][0]), EN_MODE_NAME[TURN[t][1]], en_sounding_pool());

            synth_midi_reset();
            verse_start(TURN[t][0]);
            en_mode(TURN[t][1], EN_MODE_POOL[TURN[t][1]]);
            for (k = 0; k < 10; k++) {
                at = key();
                gtr_mean(1, 0.0f);
                if (key() == at)
                    continue;
                steps++;
                gtr_mean(1, 0.0f); /* a bar line after the step */
                k++;
                for (n = 0; n < 128; n++)
                    left += owed[n] && on_key[n] != key();
                bass_left += bass_note && bass_key != key() && bass_note % 12 != en_chord_root;
            }
            CHECK(steps > 0 && left == 0 && bass_left == 0 && stray == 0, "%s to %s over MIDI out: %d steps of the scale, %d "
                  "synth notes left on from another key, the bass %d times, %d note-offs for no note", en_piece_name(TURN[t][0]),
                  EN_MODE_NAME[TURN[t][1]], steps, left, bass_left, stray);
        }
        for (t = 0; t < 2; t++) { /* a degree held keeps its degree: B is IV, A in E Aeolian and A# in E Lydian; D is VI, C and C# */
            static const int KEY[2] = {71, 62}, LYD[2] = {10, 1};
            verse_start(SUB_RAW);
            en_key(KEY[t], 1);
            gtr_mean(1, 0.0f);
            en_mode(MODE_LYDIAN, EN_MODE_POOL[MODE_LYDIAN]);
            for (k = 0; k < 10; k++)
                gtr_mean(1, 0.0f);
            CHECK(en_live_pc == LYD[t] && en_chord_root == LYD[t] && en_sounding_pool() == EN_MODE_POOL[MODE_LYDIAN],
                  "the key of note %d held through ALGORITHM's passage to Lydian: after it the badge's %d, the chord's root %d, not %d",
                  KEY[t], en_live_pc, en_chord_root, LYD[t]);
        }
    }

    /* A phrase of the band's voice goes on in its own voice when a passage's middle gives the layer to another
     * band: Raw's voice alone, PRESETS to Cosmic after 1 to 24 bars. The band turns at the ninth bar line after the
     * knob. Where the voice sounds in the 0.19 s before that bar line, it sounds in the fifth of a second after it
     * too, in most: a phrase may end there. Rendered as Cosmic's shriek the phrase is 17 to 19 dB down, a third of that with the fix: 0.3 is the line */
    {
        static const int off[8] = {P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_REVERB, P_ECHO, P_KVLT, P_GUITAR};
        int t, sung = 0, on = 0;
        for (t = 1; t <= 24; t++) {
            static float sq[512];
            float was = 0.0f;
            uint32_t b0;
            int k, j, n = 0;
            en_init();
            en_seed(0u);
            preset(SUB_RAW);
            for (j = 0; j < 2; j++) { /* the levels again after PRESETS: a knob turned in a passage is where it says */
                for (k = 0; k < 8; k++)
                    en_set(off[k], 0);
                en_set(P_SHRIEK, 100);
                if (j)
                    break;
                en_play(1);
                gtr_mean(t, 0.0f);
                preset(SUB_COSMIC);
            }
            gtr_mean(8, 0.0f);
            b0 = en_bars;
            memset(sq, 0, sizeof sq);
            do { /* to the ninth bar line, 16 frames at a time: the last 512 of them are 0.19 s */
                float s = 0.0f;
                en_render(buf, 16, 2048);
                for (k = 0; k < 32; k++)
                    s += (float)buf[k] / 8388608.0f * ((float)buf[k] / 8388608.0f);
                sq[n++ & 511] = s;
            } while ((en_bars - 1u) / 16u == (b0 - 1u) / 16u);
            for (k = 0; k < 512; k++)
                was += sq[k];
            was = sqrtf(was / (512.0f * 32.0f));
            gtr_mean(0, 0.2f);
            if (was > 0.1f) { /* a cry, not the end of one that dies away: Raw's cries are at 0.3 to 0.45 here */
                sung++;
                on += loud > 0.3f * was;
            }
        }
        CHECK(sung >= 3 && 2 * on > sung, "Raw's voice alone into Cosmic: it sounds on after the passage's middle in %d of the %d "
              "passages whose middle falls in a phrase", on, sung);
    }

    /* DSBM's voice changes its note from one scream to the next (when every phrase started on the riff's
     * first note it never changed its pitch). With the voice alone, Shriek at 100 and Tempo at 200, where a phrase
     * is one scream: the pitch class a scream has most of, from 0.2 to 0.4 s after it starts, is not the one the
     * scream before it had, in at least 13 of 15 */
    {
        static const int off[8] = {P_GUITAR, P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_REVERB, P_ECHO, P_KVLT};
        int k, screams = 0, moved = 0, was_quiet = 1, last = -1, q;
        en_init();
        en_seed(0u);
        preset(SUB_DSBM);
        for (k = 0; k < 8; k++)
            en_set(off[k], 0);
        en_set(P_SHRIEK, 100);
        en_set(P_TEMPO, 200);
        en_play(1);
        for (k = 0; k < 1500 && screams < 16; k++) {
            float lvl = 0.0f, most = 0.0f, pw;
            int j, best = 0;
            hear(); /* 0.2 s */
            for (j = 0; j < HEARD_N; j++)
                lvl += heard[j] * heard[j];
            if (sqrtf(lvl / (float)HEARD_N) < 0.02f) {
                was_quiet = 1;
                continue;
            }
            if (!was_quiet)
                continue;
            was_quiet = 0;
            hear(); /* the scream's 0.2 to 0.4 s */
            for (q = 0; q < 12; q++)
                if ((pw = pc_power(heard, HEARD_N, q)) > most) {
                    most = pw;
                    best = q;
                }
            if (screams++)
                moved += best != last;
            last = best;
        }
        CHECK(screams == 16 && moved >= 13, "DSBM's voice alone: its note is another than the scream's before in %d of %d",
              moved, screams - 1);
        printf("  DSBM's voice alone: its note is another than the scream's before in %d of %d\n", moved, screams - 1);
    }

    /* The piano is a recorded note that dies away. With Dens at 15 and the rest of the band at 0, the left hand's
     * one note a bar is all that sounds: in the bar's second second it is under half as loud as in its first tenth
     * of a second, and it is not silent */
    {
        static const int off[8] = {P_GUITAR, P_BASS, P_DRUMS, P_WIND, P_SHRIEK, P_REVERB, P_ECHO, P_KVLT};
        float struck = 0.0f, later = 0.0f;
        uint32_t b0;
        int k, j, t;
        song_start(SUB_DSBM, 0);
        for (k = 0; k < 8; k++)
            en_set(off[k], 0);
        en_set(P_SDENS, 15);
        while (en_section != SEC_VERSE)
            gtr_mean(1, 0.0f);
        gtr_mean(1, 0.0f);
        for (b0 = en_bars, t = 0; (en_bars - 1u) / 16u == (b0 - 1u) / 16u; t += 16) {
            en_render(buf, 16, 2048);
            for (j = 0; j < 32; j++) {
                const float x = (float)buf[j] / 8388608.0f;
                if (t < 4410)
                    struck += x * x * (1.0f / 4410.0f);
                else if (t >= 44100)
                    later += x * x * (1.0f / 44100.0f);
            }
        }
        struck = sqrtf(struck);
        later = sqrtf(later);
        CHECK(struck > 0.001f && later < 0.5f * struck && later > 0.01f * struck, "the piano's note is at %.4f in its "
              "first tenth of a second and at %.4f in its second second", (double)struck, (double)later);
    }

    /* The clean arpeggio is a recorded guitar. DSBM's song 0 opens on it alone: with the rest of the band at 0, each
     * of the INTRO's four bars sounds, bar after bar at about one level (a reader that did not start each note anew
     * would fall silent), and nothing clips. With a number chosen the guitars are those of that number's INTRO, the
     * ninth's clean ones too; two of Lover's twelve have none to read (lover_intro_with_a_guitar()) */
    {
        static const int off[5] = {P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_SHRIEK};
        float bar_rms[4];
        int k;
        lover_intro_with_a_guitar();
        en_init();
        en_seed(0u);
        preset(SUB_DSBM);
        for (k = 0; k < 5; k++)
            en_set(off[k], 0);
        en_play(1);
        peak = 0.0f;
        for (k = 0; k < 4; k++) {
            sum2 = 0.0f;
            run(2.0f); /* a bar at 120 BPM */
            bar_rms[k] = sqrtf(sum2 / (2.0f * 44100.0f * 2.0f));
        }
        for (k = 0; k < 4; k++)
            CHECK(bar_rms[k] > 0.1f && bar_rms[k] > 0.7f * bar_rms[0] && bar_rms[k] < 1.4f * bar_rms[0],
                  "DSBM's clean arpeggio alone, bar %d of the INTRO: at %.3f, and the first bar at %.3f", k + 1,
                  (double)bar_rms[k], (double)bar_rms[0]);
        CHECK(peak < 0.9f, "DSBM's clean arpeggio alone peaks at %.3f", (double)peak);
        en_test_arr(chosen);
    }

    /* The recorded notes are in tune: each is read at the speed of the note that plays. The arpeggio's first note,
     * with the guitars alone, is on the pitch the left guitar shows; the piano's low note at a VERSE's bar line,
     * with the piano's left hand alone, is on the chord's root. Four times the sound, at least, of the pitch a
     * semitone under it and of the one a semitone over it */
    {
        static const int rest[2][8] = {{P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_SHRIEK, P_REVERB, P_ECHO, P_KVLT},
                                       {P_GUITAR, P_BASS, P_DRUMS, P_WIND, P_SHRIEK, P_REVERB, P_ECHO, P_KVLT}};
        int which, k, pc;
        intro_of_six(); /* Lover's song 0 opens with the clean arpeggio alone; four of its first six INTROs have another guitar */
        lover_intro_with_a_guitar();
        for (which = 0; which < 2; which++) {
            float on, under, over;
            en_init();
            en_seed(0u);
            preset(SUB_DSBM);
            for (k = 0; k < 8; k++)
                en_set(rest[which][k], 0);
            en_play(1);
            if (which) { /* the piano: the left hand alone, from the bar line of a VERSE's second bar */
                en_set(P_SDENS, 15);
                while (en_section != SEC_VERSE)
                    gtr_mean(1, 0.0f);
                gtr_mean(1, 0.0f);
            }
            hear();
            pc = which ? en_chord_root : en_gtr_pc_l;
            on = pc_power(heard, HEARD_N, pc);
            under = pc_power(heard, HEARD_N, (pc + 11) % 12);
            over = pc_power(heard, HEARD_N, (pc + 1) % 12);
            CHECK(on > 4.0f * under && on > 4.0f * over, "the %s's recorded note: %.3g on its pitch (%d), %.3g a semitone "
                  "under and %.3g a semitone over", which ? "piano" : "clean guitar", (double)on, pc, (double)under,
                  (double)over);
        }
        en_test_arr(chosen);
    }

    /* The piano's right hand plays from middle C up, and Dens sets how many notes a bar: none up to 15, two from
     * 16 (DSBM's recipe has 30: a sparse piano), four from 40, eight from 70. That is so by the VERSE's first
     * arrangement, the one chosen here: another may double the right hand, or double it twice */
    {
        static const int dens[7] = {15, 16, 30, 39, 40, 69, 70}, want[7] = {0, 2, 2, 2, 4, 4, 8};
        int d, n;
        en_test_arr_kind(SEC_VERSE, 1);
        for (d = 0; d < 7; d++) {
            int high = 0;
            song_start(SUB_DSBM, 0);
            if (dens[d] != 30)
                en_set(P_SDENS, dens[d]);
            while (en_section != SEC_VERSE)
                gtr_mean(1, 0.0f);
            synth_midi_reset();
            gtr_mean(1, 0.0f);
            for (n = 0; n < note_ons && n < 32; n++)
                high += on_list[n] >= 60;
            CHECK(en_sounding(P_SDENS) == dens[d] && high == want[d], "DSBM with Dens at %d: %d notes from middle C up in "
                  "a bar of the VERSE, not %d", en_sounding(P_SDENS), high, want[d]);
        }
        en_test_arr(chosen);
    }

    /* An arrangement of Lover's may have the piano's right hand twice as often as Dens sets, or four times, eight
     * notes a bar at the most. Over the VERSE's twelve, at the recipe's Dens of 30: a bar has two notes from middle
     * C up, four or eight, and each of the three by some arrangement. With Dens at 70 every one of them has eight.
     * And an arrangement may have the right hand an octave down: a bar's notes from middle C up are all in the octave
     * from C5 (MIDI 72 to 83) or all in the octave under it, from middle C, each by some arrangement */
    {
        int a, d, n, seen = 0, low = 0, up = 0;
        for (a = 1; a <= ARR_N; a++)
            for (d = 0; d < 2; d++) {
                int high = 0, c4 = 0, c5 = 0;
                en_test_arr_kind(SEC_VERSE, a);
                song_start(SUB_DSBM, 0);
                if (d)
                    en_set(P_SDENS, 70);
                while (en_section != SEC_VERSE)
                    gtr_mean(1, 0.0f);
                synth_midi_reset();
                gtr_mean(1, 0.0f);
                for (n = 0; n < note_ons && n < 32; n++) {
                    high += on_list[n] >= 60;
                    c4 += on_list[n] >= 60 && on_list[n] < 72;
                    c5 += on_list[n] >= 72 && on_list[n] < 84;
                }
                CHECK(d ? high == 8 : high == 2 || high == 4 || high == 8, "Lover's VERSE by arrangement %d with Dens at %d: %d "
                      "notes from middle C up in a bar", a, d ? 70 : 30, high);
                CHECK(c5 == high || c4 == high, "Lover's VERSE by arrangement %d: of %d notes from middle C up in a bar, %d in "
                      "the octave from C5 and %d in the octave under it", a, high, c5, c4);
                if (!d)
                    seen |= high;
                up += c5 == high;
                low += c4 == high;
            }
        CHECK(seen == (2 | 4 | 8), "Lover's twelve VERSEs have the right hand at two, four and eight notes a bar: found 0x%x", seen);
        CHECK(low && up, "Lover's twelve VERSEs, each twice: the right hand in the octave from C5 in %d and in the octave "
              "under it in %d", up, low);
        en_test_arr(chosen);
    }

    /* A cymbal's six partials are six squares at 389 to 2113 Hz, multiplied two and two: over a second from each
     * of sixteen starts, every sample is what squares at those pitches give, but where a partial is within a
     * hundred-thousandth of a period of an edge (after a second a phase held as a whole number is about half
     * that from the exact one) */
    {
        static const double HZ[6] = {389.0, 577.0, 823.0, 1151.0, 1543.0, 2113.0};
        uint32_t seed = 12345u;
        int start, k, wrong = 0, held = 0;
        for (start = 0; start < 16; start++) {
            uint32_t ph[6], n;
            double from[6];
            for (k = 0; k < 6; k++) {
                seed = seed * 1664525u + 1013904223u;
                ph[k] = start ? seed & 0xFFFFFF00u : 0u;
                from[k] = (double)ph[k] / 4294967296.0;
            }
            for (n = 1; n <= 44100u; n++) {
                const float got = en_test_cym(ph);
                double b[6];
                int near = 0;
                for (k = 0; k < 6; k++) {
                    const double at = from[k] + (double)n * HZ[k] / 44100.0, p = at - floor(at);
                    if (p < 1e-5 || p > 1.0 - 1e-5 || fabs(p - 0.5) < 1e-5) near = 1;
                    b[k] = p < 0.5 ? 1.0 : -1.0;
                }
                if (near) continue;
                held++;
                if (fabs((double)got - 0.48 * 0.33 * (b[0] * b[1] + b[2] * b[3] + b[4] * b[5])) > 1e-6) wrong++;
            }
        }
        CHECK(wrong == 0 && held > 700000, "a cymbal's partials differ from six squares in %d of %d samples", wrong, held);
    }

    /* en_init() starts the same sound each time, the noise too, so a test's figures do not depend on the tests run
     * before it: a preset's VERSE rendered twice gives the same samples (Lover's voice is made of noise). Each
     * render goes on into what the next en_init() has to undo: the passage into the next preset, a freeze, a key
     * held down */
    for (i = 0; i < EN_NPIECES; i++) {
        static int32_t first[8][2 * 256];
        static const int32_t silence[2 * 256];
        int pass, k, differ = 0, sound = 0; /* two silent renders are the same samples too */
        for (pass = 0; pass < 2; pass++) {
            verse_start(i);
            for (k = 0; k < 8; k++) {
                en_render(buf, 256, 2048);
                if (pass)
                    differ += memcmp(first[k], buf, sizeof buf) != 0;
                else
                    memcpy(first[k], buf, sizeof buf);
                sound += memcmp(buf, silence, sizeof buf) != 0;
            }
            preset((i + 1) % EN_NPIECES);
            en_freeze(1);
            gtr_mean(0, 1.0f);
            en_freeze(0);
            en_key(62, 1);
            gtr_mean(0, 0.25f);
        }
        CHECK(!differ && sound == 16, "%s's VERSE rendered twice from en_init(): %d of 8 blocks differ, %d of 16 sound",
              en_piece_name(i), differ, sound);
    }

    if (main_only) {
        printf(fails ? "bm main: %d FAILED\n" : "bm main: ok\n", fails);
        return fails != 0;
    }
    chord_keys_test();
    key_held_test();
    chord_types_test();
    black_heard_test();
    vocals_test();
    lead_test();
    if (!chosen) { /* they choose each number themselves: once is enough */
        arrangements_test();
        intros_test();
        detours_test();
    }

    printf(fails ? "bm: %d FAILED\n" : "bm: ok\n", fails);
    return fails != 0;
}
