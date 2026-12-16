/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* BM-1 DSP engine (bm.h). Single -O2 compilation unit, float-only, no libm (fastmath.h).
 *
 * True Generative Album-Grade Black Metal Composition & Filthy Organic Band DSP Engine:
 *   0 Raw     (2nd Wave: Darkthrone / Burzum / Mayhem)   3 Gaze    (Blackgaze: Alcest / Deafheaven)
 *   1 Cosmic  (Space/Astral: Darkspace / Mare Cognitum)  4 Hellenic (Greek 90s: Rotting Christ / Varathron / Necromantia)
 *   2 Cradle  (Symphonic: Cradle of Filth / Emperor)        5 Lover   (Depressive Suicidal: Lifelover / Thy Light / Austere) */
#include "bm.h"
#include "fastmath.h"
#include "notes_pcm.h"

/* A recorded note (notes_pcm.h) at `pos`, in 65536ths of a frame: between the two frames it lies in, -1 to 1. The
 * recordings are at 16 kHz, and reading them at 44.1 kHz adds sound above them, which each reader takes off */
static inline __attribute__((always_inline)) float pcm_at(const uint8_t *note, uint32_t pos)
{
    const uint8_t *at = note + (pos >> 16);
    const float a = (float)PCM_LINEAR[at[0]], b = (float)PCM_LINEAR[at[1]];
    return (a + (b - a) * (float)(pos & 0xFFFFu) * (1.0f / 65536.0f)) * (1.0f / 32768.0f);
}

/* EN_RAM_CODE: a function that runs from RAM, where the flash cache's misses do not reach it. It calls only RAM
 * code, and code in the flash calls it through EN_FAR (fm1-base's plat.h: PLAT_RAM_CODE, PLAT_FAR; the build
 * checks). plat.h asks that each helper of RAM code be always_inline; here `flatten` inlines all that such a
 * function calls, but what is itself EN_RAM_CODE or noinline, and the build's check names any call left to the flash */
#if defined EN_HOST || defined PLAT_HOST
#define EN_POOL
#define EN_RAM_CODE
#define EN_FAR(fn) (&(fn))
#else
#define EN_POOL __attribute__((section(".pool")))
#define EN_RAM_CODE __attribute__((section(".app_ram"), flatten))
static inline __attribute__((always_inline)) void *en_far_ptr(void *fn)
{
    void *volatile held = fn; /* read back from memory: the compiler no longer knows the target */
    return held;
}
#define EN_FAR(fn) ((__typeof__(&(fn)))en_far_ptr((void *)&(fn)))
#endif
#define BARRIER() __asm__ volatile("" ::: "memory")
#ifdef BM_PROFILE /* tools/bm_cost.py stages: each render stage stays a function, so a profile tells them apart */
#define BM_STAGE __attribute__((noinline))
#else
#define BM_STAGE
#endif

const char *const EN_NOTE_NAME[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
const char *const EN_MODE_NAME[EN_NMODES] = {"Aeolian", "Phrygian", "Harm min", "Locrian",
                                             "PhrygDom", "Dorian", "Lydian", "Dim"};
#define B7(a, b, c, d, e, f, g) (1u << (a) | 1u << (b) | 1u << (c) | 1u << (d) | 1u << (e) | 1u << (f) | 1u << (g))
#define B8(a, b, c, d, e, f, g, h) (B7(a, b, c, d, e, f, g) | 1u << (h))
const uint16_t EN_MODE_POOL[EN_NMODES] = {
    B7(0, 2, 3, 5, 7, 8, 10),    /* Aeolian */
    B7(0, 1, 3, 5, 7, 8, 10),    /* Phrygian */
    B7(0, 2, 3, 5, 7, 8, 11),    /* Harmonic Minor */
    B7(0, 1, 3, 5, 6, 8, 10),    /* Locrian */
    B7(0, 1, 4, 5, 7, 8, 10),    /* Phrygian Dominant */
    B7(0, 2, 3, 5, 7, 9, 10),    /* Dorian */
    B7(0, 2, 4, 6, 7, 9, 11),    /* Lydian (Blackgaze) */
    B8(0, 1, 3, 4, 6, 7, 9, 10), /* Half-Whole Diminished */
};
#undef B7
#undef B8

const char *const EN_SEC_NAME[EN_NSECTIONS] = {
    "INTRO", "VERSE", "BRIDGE", "CHORUS", "DRIFT", "BLAST", "BREAK", "OUTRO", "BUILDUP", "BREAKDOWN"
};
static const char *const GVOIC_NAME[EN_NGVOIC] = {"Double", "5th", "3rd", "Gaze", "Chug"};
static const char *const SCOL_NAME[EN_NSCOL] = {"Organ", "Choir", "Piano", "Shimmer"};
static const char *const DSTYLE_NAME[EN_NDSTYLE] = {"Blast", "Skank", "D-Beat", "Doom", "Gallop", "Ritual"};

static const en_param_t PARAMS[P_NPARAMS] = {
    {"Tempo", 55, 220, 174},    {"Chaos", 0, 100, 34},     {"Form", 0, 100, 35},      {"Intens", 0, 100, 74},
    {"Guitars", 0, 100, 86},    {"Gain", 0, 100, 86},      {"Tremolo", 0, 100, 78},   {"Voicing", 0, EN_NGVOIC - 1, 0},
    {"Synth", 0, 100, 0},       {"Density", 0, 100, 20},   {"Colour", 0, EN_NSCOL - 1, 0}, {"Octave", -2, 2, 0},
    {"Bass", 0, 100, 56},       {"Fuzz", 0, 100, 62},      {"Wind", 0, 100, 14},      {"Shriek", 0, 100, 22},
    {"Drums", 0, 100, 84},      {"Style", 0, EN_NDSTYLE - 1, 1}, {"Fills", 0, 100, 44}, {"Cymbals", 0, 100, 64},
    {"Kvlt", 0, 100, 76},       {"Reverb", 0, 100, 38},    {"Size", 0, 100, 62},      {"Echo", 0, 100, 8},
    {"Root", 0, 11, 4},         {"Tune", -50, 50, 0},      {"MIDI out", 0, 1, 1},     {"Mode", 0, EN_NMODES - 1, 0},
};
const en_param_t *en_param_info(int i) { return (i >= 0 && i < P_NPARAMS) ? &PARAMS[i] : &PARAMS[0]; }

/* Six sharply differentiated Black Metal subgenre recipes:
 *  Tem Cha For Int | Gtr Gai Trm Voi         | Syn Den Col         Oct | Bas Fuz Wnd Shr | Drm Sty        Fil Cym | Kvl Rev Siz Ech | Rt Tun MI Mod */
static const struct {
    const char *name;
    int16_t v[P_NPARAMS];
} PIECES[EN_NPIECES] = {
    {"Raw",     {174, 34, 35, 74,  88, 90, 80, GV_DOUBLE,    0, 20, SC_ORGAN,    0,  58, 74, 14, 58,  84, DS_SKANK,  44, 64,  76, 38, 62,  8,   4, 0, 1, MODE_AEOLIAN}},
    {"Cosmic",  {164, 38, 64, 78,  88, 84, 90, GV_DOUBLE,   72, 68, SC_SHIMMER,  0,  74, 44, 52, 54,  82, DS_BLAST,  46, 78,  34, 92, 96, 76,   1, 0, 1, MODE_PHRYGIAN}},
    {"Cradle",  {176, 34, 45, 76,  88, 88, 78, GV_HARM3,    82, 74, SC_CHOIR,    0,  62, 58,  0, 55,  80, DS_GALLOP, 56, 72,  44, 64, 80, 24,   7, 0, 1, MODE_HARM_MIN}},
    {"Gaze",    {176, 32, 45, 76,  92, 86, 86, GV_GAZE,     30, 26, SC_SHIMMER,  0,  70, 56, 16, 38,  84, DS_BLAST,  54, 82,  28, 82, 88, 48,   9, 0, 1, MODE_LYDIAN}},
    {"Hellenic",{136, 34, 35, 72,  88, 78, 62, GV_FIFTHS,   56, 38, SC_ORGAN,    0,  84, 78, 10, 36,  86, DS_GALLOP, 56, 58,  48, 54, 72, 22,   4, 0, 1, MODE_PHRYG_DOM}},
    {"Lover",   {120, 26, 67, 40,  84, 72, 44, GV_FIFTHS,   90, 30, SC_PIANO,    0,  64, 30,  8, 58,  76, DS_DOOM,   14, 58,  24, 62, 74, 18,   9, 0, 1, MODE_AEOLIAN}},
};

const char *en_piece_name(int i) { return PIECES[(unsigned)i < EN_NPIECES ? i : 0].name; }
void en_piece(int i, int16_t *par, uint16_t *pool)
{
    int p;
    i = (unsigned)i < EN_NPIECES ? i : 0;
    for (p = 0; p < P_NPARAMS; p++)
        par[p] = PIECES[i].v[p];
    *pool = EN_MODE_POOL[PIECES[i].v[P_MODE]];
}

static char *itoa_s(int v, char *b)
{
    char t[8];
    int n = 0, neg = v < 0;
    if (neg)
        v = -v;
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && n < 6);
    if (neg)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
    return b;
}

static int form_bars(int v) { return 4 + (v * 12 + 50) / 100; } /* 4..16 bars per section */

void en_param_text(int i, int v, char *b)
{
    static const char *const ONOFF[2] = {"Off", "On"};
    const char *s = 0;
    if (i == P_GVOIC)
        s = GVOIC_NAME[(unsigned)v < EN_NGVOIC ? v : 0];
    else if (i == P_SCOL)
        s = SCOL_NAME[(unsigned)v < EN_NSCOL ? v : 0];
    else if (i == P_DSTYLE)
        s = DSTYLE_NAME[(unsigned)v < EN_NDSTYLE ? v : 0];
    else if (i == P_MIDI)
        s = ONOFF[v ? 1 : 0];
    else if (i == P_MODE)
        s = EN_MODE_NAME[(unsigned)v < EN_NMODES ? v : 0];
    else if (i == P_ROOT)
        s = EN_NOTE_NAME[(unsigned)v < 12u ? v : 0];
    if (s) {
        int k = 0;
        while (s[k] && k < 9) {
            b[k] = s[k];
            k++;
        }
        b[k] = 0;
        return;
    }
    if (i == P_FORM) {
        b = itoa_s(form_bars(v), b);
        *b++ = 'b';
        *b = 0;
        return;
    }
    if ((i == P_TUNE || i == P_SOCT) && v > 0)
        *b++ = '+';
    itoa_s(v, b);
}

/* ------------------------------------------------------- pure theory --- */
int en_scale(uint32_t pool, int *steps)
{
    int i, m = 0;
    pool |= 1u;
    for (i = 0; i < 12; i++)
        if (pool >> i & 1u)
            steps[m++] = i;
    return m;
}

int en_chord_tones(uint32_t pool, int root, int deg, int *pcs)
{
    static const uint8_t OFF[7] = {0, 2, 4, 6, 1, 3, 5};
    int st[12], m = en_scale(pool, st), want, n = 0, i, j;
    want = m >= 6 ? 4 : 3;
    deg = ((deg % m) + m) % m;
    for (i = 0; i < 7 && n < want; i++) {
        int pc = (root + st[(deg + OFF[i]) % m]) % 12, dup = 0;
        for (j = 0; j < n; j++)
            dup |= pcs[j] == pc;
        if (!dup)
            pcs[n++] = pc;
    }
    return n;
}

static int nearest(int from, int pc, int lo, int hi)
{
    int n = from + ((pc - from) % 12 + 12) % 12;
    if (n - from > 6)
        n -= 12;
    while (n < lo)
        n += 12;
    while (n > hi)
        n -= 12;
    return n;
}

void en_voice_lead(const int *from, const int *pcs, int nt, int *to, int lo, int hi)
{
    static const uint8_t PERM[24][4] = {
        {0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 2, 3, 1}, {0, 3, 1, 2}, {0, 3, 2, 1},
        {1, 0, 2, 3}, {1, 0, 3, 2}, {1, 2, 0, 3}, {1, 2, 3, 0}, {1, 3, 0, 2}, {1, 3, 2, 0},
        {2, 0, 1, 3}, {2, 0, 3, 1}, {2, 1, 0, 3}, {2, 1, 3, 0}, {2, 3, 0, 1}, {2, 3, 1, 0},
        {3, 0, 1, 2}, {3, 0, 2, 1}, {3, 1, 0, 2}, {3, 1, 2, 0}, {3, 2, 0, 1}, {3, 2, 1, 0}};
    int t[4], p, v, best = 1 << 30;
    for (v = 0; v < 4; v++)
        t[v] = pcs[v < nt ? v : 0];
    for (p = 0; p < 24; p++) {
        int c = 0, n[4], a, b;
        for (v = 0; v < 4; v++) {
            n[v] = nearest(from[v], t[PERM[p][v]], lo, hi);
            c += n[v] > from[v] ? n[v] - from[v] : from[v] - n[v];
        }
        for (a = 0; a < 4; a++)
            for (b = a + 1; b < 4; b++)
                if (n[a] == n[b])
                    c += 40;
        if (c < best) {
            best = c;
            for (v = 0; v < 4; v++)
                to[v] = n[v];
        }
    }
}

const char *en_chord_name(const int *pcs, int n, char *buf)
{
    uint32_t iv = 0;
    int i, k = 0, third, fifth;
    const char *q = "", *r = EN_NOTE_NAME[pcs[0] % 12];
    for (i = 1; i < n; i++)
        iv |= 1u << ((pcs[i] - pcs[0] + 12) % 12);
    third = iv >> 4 & 1u ? 4 : iv >> 3 & 1u ? 3 : 0;
    fifth = iv >> 7 & 1u ? 7 : iv >> 6 & 1u ? 6 : iv >> 8 & 1u ? 8 : 0;
    if (third == 4) {
        q = fifth == 8 ? "aug" : iv >> 11 & 1u ? (iv >> 2 & 1u ? "M9" : "M7") : iv >> 10 & 1u ? "7" : iv >> 9 & 1u ? "6"
            : iv >> 2 & 1u ? "add9" : "";
    } else if (third == 3) {
        if (fifth == 6)
            q = iv >> 10 & 1u ? "m7b5" : iv >> 9 & 1u ? "dim7" : "dim";
        else
            q = iv >> 10 & 1u ? (iv >> 2 & 1u ? "m9" : "m7") : iv >> 11 & 1u ? "mM7" : iv >> 9 & 1u ? "m6"
                : iv >> 2 & 1u ? "madd9" : "m";
    } else {
        q = iv >> 5 & 1u ? (iv >> 10 & 1u ? "7sus4" : "sus4") : iv >> 2 & 1u ? "sus2" : "5";
    }
    while (*r)
        buf[k++] = *r++;
    while (*q)
        buf[k++] = *q++;
    buf[k] = 0;
    return buf;
}

/* ----------------------------------------------------------- commands --- */
enum { C_SET, C_POOL, C_PLAY, C_NEXT, C_FREEZE, C_KEY, C_SUBGENRE, C_SEED, C_PANIC, C_CLOCK, C_REGROW, C_DETOUR, C_MODE };
#define QN 256u
static uint32_t q[QN];
static volatile uint32_t q_w, q_r;
static void post(uint32_t c, int a, int b)
{
    uint32_t w = q_w;
    if (w - q_r >= QN)
        return;
    q[w % QN] = c << 24 | ((uint32_t)a & 0xFFu) << 16 | ((uint32_t)b & 0xFFFFu);
    BARRIER();
    q_w = w + 1;
}
void en_set(int p, int v) { post(C_SET, p, v); }
void en_pool(uint32_t pool) { post(C_POOL, 0, (int)(pool & 0xFFFu)); }
void en_mode(int mode, uint32_t pool) { post(C_MODE, mode & 15, (int)(pool & 0xFFFu)); }
void en_play(int on) { post(C_PLAY, on, 0); }
void en_next(void) { post(C_NEXT, 0, 0); }
void en_freeze(int on) { post(C_FREEZE, on, 0); }
void en_key(int note, int down) { post(C_KEY, note & 127, down != 0); }
void en_subgenre(int idx) { post(C_SUBGENRE, idx & 7, 0); }
void en_seed(uint32_t s) { post(C_SEED, (int)((s >> 16) & 0xFFu), (int)(s & 0xFFFFu)); }
void en_panic(void) { post(C_PANIC, 0, 0); }
void en_regrow(void) { post(C_REGROW, 0, 0); }
void en_clock(int msg) { post(C_CLOCK, msg, 0); }

/* ----------------------------------------------------- published state --- */
volatile uint8_t en_playing, en_frozen, en_ext;
volatile uint8_t en_chord[EN_NSYN], en_chord_root, en_chord_n;
volatile uint8_t en_section, en_form_pos, en_live_pc = 0xFFu, en_live_key;
volatile float en_sec_prog;
volatile float en_gtr_level, en_syn_level, en_bass_level, en_drm_level, en_wind_level;
volatile uint8_t en_riff_pos;
volatile int8_t en_riff_step[EN_NRIFF];
volatile uint8_t en_gtr_pc_l, en_gtr_pc_r;
volatile uint8_t en_drum_step;
volatile uint16_t en_drum_pat[EN_NDRUM];
volatile float en_drum_glow[EN_NDRUM];
volatile uint32_t en_bars;
volatile int8_t en_scope[EN_NSCOPE];

/* ------------------------------------------- 1-byte musical event model --- */
enum {
    ART_TIE   = 0, /* sustain / continue tremolo */
    ART_REST  = 1, /* hard silent rest (or natural ring release in clean/arp) */
    ART_TREM  = 2, /* tremolo picked note */
    ART_SUST  = 3, /* sustained ringing chord/note */
    ART_PM    = 4, /* palm-muted tight chug */
    ART_ARP   = 5, /* clean plucked arpeggio / lead note */
    ART_ACC   = 6, /* heavy accented power-chord / tutti hit */
    ART_CHROM = 7  /* literal chromatic semitone stab relative to root */
};
typedef uint8_t bm_ev_t;
#define EV_BIAS 12
#define EV(a, d) ((bm_ev_t)(((a) & 7u) | (((uint8_t)((d) + EV_BIAS) & 31u) << 3)))
#define EV_ART(e) ((e) & 7u)
#define EV_DEG(e) ((int)((e) >> 3) - EV_BIAS)
#define __ EV(ART_TIE, 0)
#define XX EV(ART_REST, 0)

#define PH_DOM_V_B4 (1u << 0) /* raise 3rd of v on bar 3 -> Major V dominant cadence in Aeolian */
#define PH_CH_ALT8  (1u << 1) /* use alt bar-8 turnaround on pass 2 */

typedef struct {
    uint8_t bar_deg[4];
    uint8_t pflags;
    bm_ev_t st[4][16];
} bm_phrase_t;

/* Generative Song Slots in RAM (~1020 bytes total, zero malloc) */
enum { PH_INT, PH_V1, PH_V2, PH_BR, PH_CH, PH_BL, PH_BK, PH_DR, PH_OUT, PH_NGTR };
enum { SPH_INT, SPH_MAIN, SPH_CH, SPH_BR, PH_NSYN };
#define SONG_FORM_LEN 12
#define FORM_ROUND 1u /* the slot a later time round begins in: the song plays its INTRO once */
#define EN_NINTROS 12 /* the INTROs a preset has room for; INTRO_N has how many each has */
#define EN_NINTROS_FIRST 6 /* the INTROs every preset had at first: INTRO_N has no fewer for any */

typedef struct {
    uint8_t form[SONG_FORM_LEN];
    uint8_t arch_v1, arch_v2, arch_ch;
    uint8_t harm_mode;    /* 0 = +3rd default, 1 = +6th/-3rd lift */
    uint8_t arp_pat_id;   /* 0..5: the pattern of the piano's right hand */
    uint8_t intro_style;  /* 0..11: the INTRO it drew; a preset plays its own INTRO of that number (intro_of) */
    uint8_t arr[SEC_BUILDUP]; /* the row of its block each kind of section plays by, 0 to ARR_MAX - 1 (arr_row) */
    bm_phrase_t gtr[PH_NGTR];
    bm_phrase_t syn[PH_NSYN];
    bm_ev_t alt4[2][16];  /* [0]=Verse pass-2 bar-8, [1]=Chorus pass-2 bar-8 */
} bm_song_t;
static bm_song_t song;
static uint8_t song_sub; /* the preset whose style the song is written in */

/* What the end of a preset passage keeps aside. The song is written again there in the new preset's style,
 * all but what the section that plays sounds by: its riffs, its synth lines, its turnarounds. The new
 * writing of those waits here until the song leaves that section, so that no riff changes inside one */
static struct {
    uint8_t on;          /* the new writing waits */
    uint8_t arch_v1, harm_mode, arp_pat_id;
    bm_phrase_t *at[6];  /* the riffs and lines of the song it is for; 0: none */
    bm_phrase_t ph[6];
    bm_ev_t alt4[2][16];
} kept;

/* ------------------------------------------- arrangement & groove enums --- */
enum { RSEL_NONE, RSEL_INT, RSEL_V1, RSEL_V12, RSEL_BR, RSEL_CH, RSEL_BL, RSEL_BK, RSEL_DR, RSEL_OUT };
enum { SSEL_NONE, SSEL_PAD, SSEL_INT, SSEL_MAIN, SSEL_CH, SSEL_BR, SSEL_MAIN_CH };
enum {
    DG_NONE,
    DG_TRAD_BLAST,
    DG_HAMMER_BLAST,
    DG_BOMB_BLAST,
    DG_SKANK_RAW,
    DG_GALLOP_MEL,
    DG_HALF_ANTHEM,
    DG_DBEAT_WAR,
    DG_THRASH_1ST,
    DG_DOOM_DSBM,
    DG_POSTROCK_GAZE,
    DG_BREAK_SYNC,
    DG_RITUAL,
    DG_HELLENIC_MARCH,  /* Mid-tempo NWOBHM/Rotting Christ martial double-kick + tribal tom bounce */
    DG_HELLENIC_TRIBAL, /* Varathron/Kawir half-time Aegean war-tom stomp + cavern snare on beat 3 */
    DG_WRITTEN          /* a detour pattern's own drum bars, on its own kit, with no fill laid over them */
};
enum {
    GM_DEF,
    GM_SOLO_RAW,
    GM_CLEAN_ARP,
    GM_POWER_CHUG,
    GM_OCT_UP,
    GM_RHY_LEAD, /* L = low power-5th rhythm bed on bar_deg, R = high singing melody */
    GM_TWIN3     /* Articulation-aware Dissection twin 3rds (H/P/C -> low unison 5th!) */
};
enum { BM_PEDAL_8TH, BM_RIFF_LOCK, BM_LYRICAL, BM_DRONE_LAMENT };

#define ARR_SYN_BAR5   (1u << 0)
#define ARR_CRASH_IN   (1u << 1)
#define ARR_GTR_MONO_L (1u << 2)
#define ARR_PICKUP     (1u << 3)
#define ARR_GTR_TREM   (1u << 4) /* a riff written for the clean guitar is tremolo picked on the amp, in the row's guitar role */
#define ARR_SYN_X2     (1u << 5) /* the piano's right hand strikes twice as often as Density sets: in quarters in DSBM */
#define ARR_SYN_X4     (1u << 6) /* or four times as often: in eighths in DSBM */
#define KEYS_SOFT_X2 0.75f /* how hard the notes such a row adds are struck, against the notes Density sets */
#define KEYS_SOFT_X4 0.55f
#define ARR_SYN_LOW    (1u << 7) /* the piano's right hand plays an octave down, from middle C */

typedef struct {
    uint8_t gtr, syn, bass, drm, wind, shk;
    uint8_t rsel, ssel;
    uint8_t dgroove, gmode, bmode;
    uint8_t bars_mult;
    uint8_t flags;
} bm_arr_t;

/* 12-Section Album Arcs (always starts INTRO -> builds -> CHORUS -> contrast -> BLAST/BREAK -> OUTRO) */
static const uint8_t FORM_BANK[6][SONG_FORM_LEN] = {
    /* 0: Classic Epic (Cradle / Raw) */
    {SEC_INTRO, SEC_VERSE, SEC_BRIDGE, SEC_CHORUS, SEC_VERSE, SEC_CHORUS, SEC_DRIFT, SEC_BREAK, SEC_BLAST, SEC_CHORUS, SEC_BLAST, SEC_OUTRO},
    /* 1: Blackgaze Journey (Gaze) */
    {SEC_INTRO, SEC_VERSE, SEC_BRIDGE, SEC_CHORUS, SEC_DRIFT, SEC_VERSE, SEC_CHORUS, SEC_BREAK, SEC_BLAST, SEC_CHORUS, SEC_DRIFT, SEC_OUTRO},
    /* 2: Relentless 2nd Wave Assault (Raw) */
    {SEC_INTRO, SEC_VERSE, SEC_BRIDGE, SEC_CHORUS, SEC_VERSE, SEC_BLAST, SEC_BREAK, SEC_CHORUS, SEC_BRIDGE, SEC_BLAST, SEC_DRIFT, SEC_OUTRO},
    /* 3: Hellenic Occult Epic (Hellenic — march -> bridge -> chorus -> swamp break -> Aegean drift -> martial blast!) */
    {SEC_INTRO, SEC_VERSE, SEC_BRIDGE, SEC_CHORUS, SEC_VERSE, SEC_BREAK, SEC_CHORUS, SEC_DRIFT, SEC_BRIDGE, SEC_BLAST, SEC_CHORUS, SEC_OUTRO},
    /* 4: Deep-Space Cosmic Odyssey (Cosmic) */
    {SEC_INTRO, SEC_VERSE, SEC_BRIDGE, SEC_CHORUS, SEC_DRIFT, SEC_BLAST, SEC_VERSE, SEC_BREAK, SEC_CHORUS, SEC_BLAST, SEC_DRIFT, SEC_OUTRO},
    /* 5: Resigned Dirge, no blast in it (DSBM) */
    {SEC_INTRO, SEC_VERSE, SEC_BRIDGE, SEC_CHORUS, SEC_DRIFT, SEC_VERSE, SEC_CHORUS, SEC_BREAK, SEC_CHORUS, SEC_BRIDGE, SEC_DRIFT, SEC_OUTRO},
};

/* The bank of arrangements: for each preset a block of rows for each
 * kind of section, INTRO to OUTRO. A song draws one row of each block (song.arr) and plays every section of that
 * kind by it; a block with fewer rows than the number drawn plays its last (the INTRO's has one row: an INTRO is
 * arranged by its style, INTRO_BANK). The first row of a block is the one the preset has always played. A row
 * names its own beat: a song draws none.
 * To add an arrangement: a row at the end of its block, ARR_MAX at most. `sh tests/run_tests.sh` then runs the
 * engine tests with each number chosen (en_test_arr), and holds each row to its block's first */
#define ARR_MAX 12
typedef char arr_max_is_the_intros[ARR_MAX == EN_NINTROS ? 1 : -1]; /* one number chooses a row of each block and an INTRO */
/* 0. RAW (Darkthrone / Burzum / Mayhem — ZERO synth; 4-bar haunted intro -> skank -> blast chorus!) */
static const bm_arr_t BANK_RAW_INTRO[] = {
    { 95,  0,  0,  0, 56,  0, RSEL_INT,  SSEL_NONE,    DG_NONE,          GM_SOLO_RAW,   BM_PEDAL_8TH,    1, ARR_GTR_MONO_L | ARR_PICKUP},
};
/* Raw has no keys: a row is told from the others by its beat, by what the guitars do and by the bass. With Raw's
 * Voice the guitars have five roles in a section the whole band plays: both on the riff, both an octave up, power
 * chords, low fifths on the left under the riff as a lead on the right, and the two in thirds (GM_TWIN3, which
 * another preset's Voice already plays).
 * The VERSE is sung. The four beats a song could draw for it before are rows 1 (skank), 2 (d-beat), 3 (alternating
 * blast) and 4 (thrash) */
static const bm_arr_t BANK_RAW_VERSE[] = {
    /*  1 skank: both guitars on the riff, the bass in eighths on the root */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_SKANK_RAW,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 d-beat: both guitars on the riff, the bass locked to it */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_DBEAT_WAR,     GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  3 blast: tremolo over an alternating blast, both guitars on the riff, the bass held */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_TRAD_BLAST,    GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  4 thrash: a thrash beat, low fifths on the left and the riff as a lead on the right */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_THRASH_1ST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  5 half time: both guitars an octave up, the bass walks the chord */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  6 drag: a slow drag with the snare on three, both guitars on the riff, the bass held */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_DOOM_DSBM,     GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  7 thirds: a skank, the two guitars in thirds, the bass walks the chord */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_SKANK_RAW,     GM_TWIN3,      BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  8 thrash again: both guitars an octave up, the bass locked to the riff */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_THRASH_1ST,    GM_OCT_UP,     BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  9 war toms: a tom stomp with the snare on three, low fifths on the left and the lead on the right */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_HELLENIC_TRIBAL, GM_RHY_LEAD, BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /* 10 backbeat: the kick ahead of a snare on two and four, both guitars an octave up, the bass in eighths */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_POSTROCK_GAZE, GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /* 11 double kick: sixteenth kicks under a snare on two and four, the two guitars in thirds, the bass held */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_BOMB_BLAST,    GM_TWIN3,      BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 12 march: a double-kick march with toms, both guitars on the riff, the bass walks the chord */
    {100,  0, 95,100, 14, 80, RSEL_V12,  SSEL_NONE,    DG_HELLENIC_MARCH, GM_DEF,       BM_LYRICAL,      2, ARR_CRASH_IN},
};
/* The BRIDGE has no singer: eleven beats under its riff of accents and palm mutes */
static const bm_arr_t BANK_RAW_BRIDGE[] = {
    /*  1 d-beat: both guitars on the riff, the bass locked to it */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_DBEAT_WAR,     GM_DEF,        BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  2 half time: power chords, the bass held */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_HALF_ANTHEM,   GM_POWER_CHUG, BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /*  3 skank: low fifths on the left and the riff as a lead on the right, the bass locked to the riff */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_SKANK_RAW,     GM_RHY_LEAD,   BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  4 stabs: the drums hit with the riff's accents and stop in its rests, power chords, the bass in eighths through them */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_BREAK_SYNC,    GM_POWER_CHUG, BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  5 thrash: a thrash beat, both guitars an octave up, the bass in eighths */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_THRASH_1ST,    GM_OCT_UP,     BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  6 drag: a slow drag with the snare on three, both guitars on the riff, the bass held */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_DOOM_DSBM,     GM_DEF,        BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /*  7 war toms: a tom stomp with the snare on three, power chords, the bass walks the chord */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_HELLENIC_TRIBAL, GM_POWER_CHUG, BM_LYRICAL,    1, ARR_CRASH_IN},
    /*  8 gallop: a gallop, both guitars on the riff, the bass in eighths */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_GALLOP_MEL,    GM_DEF,        BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  9 backbeat: the kick ahead of a snare on two and four, the two guitars in thirds, the bass walks the chord */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_POSTROCK_GAZE, GM_TWIN3,      BM_LYRICAL,      1, ARR_CRASH_IN},
    /* 10 march: a double-kick march with toms, low fifths on the left and the lead on the right, the bass locked to the riff */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_HELLENIC_MARCH, GM_RHY_LEAD,  BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /* 11 double kick: sixteenth kicks under a snare on two and four, both guitars on the riff, the bass held */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_BOMB_BLAST,    GM_DEF,        BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /* 12 d-beat again: both guitars an octave up, the bass walks the chord */
    {100,  0,100,100, 14, 40, RSEL_BR,   SSEL_NONE,    DG_DBEAT_WAR,     GM_OCT_UP,     BM_LYRICAL,      1, ARR_CRASH_IN},
};
/* The CHORUS has no singer; its riff is written as a lead. The three beats a song could draw for it before are rows
 * 1 (alternating blast), 2 (double kick) and 3 (hammer blast) */
static const bm_arr_t BANK_RAW_CHORUS[] = {
    /*  1 blast: an alternating blast, low fifths on the left and the riff as a lead on the right, the bass in eighths */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 double kick: sixteenth kicks under a snare on two and four, low fifths and the lead, the bass held */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  3 hammer: sixteenth kicks and a snare on every eighth, low fifths and the lead, the bass in eighths */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_HAMMER_BLAST,  GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 skank: the two guitars in thirds, the bass in eighths */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_SKANK_RAW,     GM_TWIN3,      BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  5 half time: both guitars an octave up, the bass walks the chord */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  6 d-beat: power chords, the bass in eighths */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_DBEAT_WAR,     GM_POWER_CHUG, BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  7 thrash: a thrash beat, low fifths and the lead, the bass locked to the riff */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_THRASH_1ST,    GM_RHY_LEAD,   BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  8 gallop: a gallop, the two guitars in thirds, the bass walks the chord */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_GALLOP_MEL,    GM_TWIN3,      BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  9 wall: the alternating blast again, both guitars on the riff, the bass held */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_TRAD_BLAST,    GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 10 drag: a slow drag with the snare on three, low fifths and the lead, the bass walks the chord */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 11 march: a double-kick march with toms, both guitars on the riff, the bass locked to it */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_HELLENIC_MARCH, GM_DEF,       BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /* 12 backbeat: the kick ahead of a snare on two and four, both guitars an octave up, the bass held */
    {100,  0,100,100, 22, 72, RSEL_CH,   SSEL_NONE,    DG_POSTROCK_GAZE, GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
};
/* The DRIFT has no singer and, by its first row, no band: one guitar on the left with the wind. The guitars are its
 * loudest layer by far, so a row is told apart first by what they do with the DRIFT's riff, and no way of playing it
 * is in more than three rows (eight rows of Cradle's DRIFT on one line read as one row repeated): the one
 * guitar as it has always been (row 1 alone), the riff on two strings, power chords, the recorded clean guitar, low
 * fifths under a lead. Then by a drum low under them, and by a bass that is heard (at 40 it is 17 dB under the
 * guitar). A guitar that plays one note with no band under it reads as a synth: gtr_alone() */
static const bm_arr_t BANK_RAW_DRIFT[] = {
    /*  1 alone: one guitar on the left on the riff, no bass, no drum */
    { 58,  0,  0,  0,100, 18, RSEL_DR,   SSEL_NONE,    DG_NONE,          GM_SOLO_RAW,   BM_DRONE_LAMENT, 1, ARR_GTR_MONO_L},
    /*  2 two guitars: both on the riff, on two strings each, the bass walks the chord, no drum */
    { 58,  0, 90,  0,100, 18, RSEL_DR,   SSEL_NONE,    DG_NONE,          GM_DEF,        BM_LYRICAL,      1, 0},
    /*  3 power chords: the left guitar alone, the riff in power chords, no bass, no drum */
    { 58,  0,  0,  0,100, 18, RSEL_DR,   SSEL_NONE,    DG_NONE,          GM_POWER_CHUG, BM_DRONE_LAMENT, 1, ARR_GTR_MONO_L},
    /*  4 lead: low fifths on the left and the riff as a lead on the right, the bass held, no drum */
    { 58,  0, 90,  0,100, 18, RSEL_DR,   SSEL_NONE,    DG_NONE,          GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, 0},
    /*  5 drag: the left guitar alone on the riff, on two strings, over a slow drag, the bass in eighths */
    { 58,  0, 90, 40,100, 18, RSEL_DR,   SSEL_NONE,    DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    1, ARR_GTR_MONO_L},
    /*  6 dirge: power chords from both guitars over the slow drag, the bass held */
    { 58,  0, 90, 40,100, 18, RSEL_DR,   SSEL_NONE,    DG_DOOM_DSBM,     GM_POWER_CHUG, BM_DRONE_LAMENT, 1, 0},
    /*  7 war toms: both guitars pick the riff's chords clean over a tom stomp, no bass */
    { 58,  0,  0, 40,100, 18, RSEL_DR,   SSEL_NONE,    DG_HELLENIC_TRIBAL, GM_CLEAN_ARP, BM_DRONE_LAMENT, 1, 0},
    /*  8 backbeat: low fifths and the lead over a kick ahead of a snare on two and four, the bass walks the chord */
    { 58,  0, 90, 40,100, 18, RSEL_DR,   SSEL_NONE,    DG_POSTROCK_GAZE, GM_RHY_LEAD,   BM_LYRICAL,      1, 0},
    /*  9 clean: both guitars pick the riff's chords clean over a held bass, no drum */
    { 58,  0, 90,  0,100, 18, RSEL_DR,   SSEL_NONE,    DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /* 10 clean drag: both guitars pick the riff's chords clean over the slow drag, the bass walks the chord */
    { 58,  0, 90, 40,100, 18, RSEL_DR,   SSEL_NONE,    DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /* 11 stomp: the left guitar alone in power chords over the tom stomp, the bass locked to the riff */
    { 58,  0, 90, 40,100, 18, RSEL_DR,   SSEL_NONE,    DG_HELLENIC_TRIBAL, GM_POWER_CHUG, BM_RIFF_LOCK,  1, ARR_GTR_MONO_L},
    /* 12 half time: low fifths and the lead over half time, the bass in eighths */
    { 58,  0, 90, 40,100, 18, RSEL_DR,   SSEL_NONE,    DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
};
/* The BLAST is sung, and stays the song's fastest section: seven fast beats, the alternating blast, the hammer
 * blast, the double kick and the skank more than once with other guitars and bass */
static const bm_arr_t BANK_RAW_BLAST[] = {
    /*  1 blast: an alternating blast, both guitars on the riff, the bass in eighths */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 hammer: sixteenth kicks and a snare on every eighth, both guitars on the riff, the bass locked to it */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_HAMMER_BLAST,  GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  3 double kick: sixteenth kicks under a snare on two and four, low fifths and the lead, the bass in eighths */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 skank: both guitars an octave up, the bass in eighths */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_SKANK_RAW,     GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  5 thirds: the alternating blast, the two guitars in thirds, the bass held */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_TRAD_BLAST,    GM_TWIN3,      BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  6 thrash: a thrash beat, both guitars on the riff, the bass locked to it */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_THRASH_1ST,    GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  7 d-beat: power chords, the bass in eighths */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_DBEAT_WAR,     GM_POWER_CHUG, BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  8 double kick again: the two guitars in thirds, the bass walks the chord */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_BOMB_BLAST,    GM_TWIN3,      BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  9 lead: the alternating blast, low fifths and the lead, the bass walks the chord */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 10 skank again: low fifths and the lead, the bass held */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_SKANK_RAW,     GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 11 hammer again: both guitars an octave up, the bass held */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_HAMMER_BLAST,  GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 12 gallop: a gallop, both guitars on the riff, the bass in eighths */
    {100,  0,100,100, 25, 80, RSEL_BL,   SSEL_NONE,    DG_GALLOP_MEL,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
};
/* The BREAK has no singer: ten beats under its riff of stabs and rests, the stabs three times (with power chords,
 * an octave up, and as a lead over low fifths) */
static const bm_arr_t BANK_RAW_BREAK[] = {
    /*  1 stabs: the drums hit with the riff's accents and stop in its rests, power chords, the bass locked to the riff */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_BREAK_SYNC,    GM_POWER_CHUG, BM_RIFF_LOCK,    1, 0},
    /*  2 half time: both guitars on the riff, the bass held */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_HALF_ANTHEM,   GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  3 collapse: one kick a bar and a snare on three, power chords, the bass held */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_DOOM_DSBM,     GM_POWER_CHUG, BM_DRONE_LAMENT, 1, 0},
    /*  4 war toms: a tom stomp with the snare on three, both guitars on the riff, the bass locked to it */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_HELLENIC_TRIBAL, GM_DEF,      BM_RIFF_LOCK,    1, 0},
    /*  5 stabs an octave up: the drums with the riff's accents, both guitars an octave up, the bass walks the chord */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_BREAK_SYNC,    GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /*  6 d-beat: power chords, the bass walks the chord */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_DBEAT_WAR,     GM_POWER_CHUG, BM_LYRICAL,      1, 0},
    /*  7 march: a double-kick march with toms, low fifths on the left and the lead on the right, the bass in eighths */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_HELLENIC_MARCH, GM_RHY_LEAD,  BM_PEDAL_8TH,    1, 0},
    /*  8 stabs with a lead: the drums with the riff's accents, low fifths and the lead, the bass locked to the riff */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_BREAK_SYNC,    GM_RHY_LEAD,   BM_RIFF_LOCK,    1, 0},
    /*  9 gallop: a gallop, power chords, the bass in eighths */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_GALLOP_MEL,    GM_POWER_CHUG, BM_PEDAL_8TH,    1, 0},
    /* 10 backbeat: the kick ahead of a snare on two and four, the two guitars in thirds, the bass held */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_POSTROCK_GAZE, GM_TWIN3,      BM_DRONE_LAMENT, 1, 0},
    /* 11 thrash: a thrash beat, power chords, the bass in eighths */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_THRASH_1ST,    GM_POWER_CHUG, BM_PEDAL_8TH,    1, 0},
    /* 12 skank: both guitars on the riff, the bass walks the chord */
    { 98,  0,100, 92, 18, 35, RSEL_BK,   SSEL_NONE,    DG_SKANK_RAW,     GM_DEF,        BM_LYRICAL,      1, 0},
};
/* The OUTRO has no singer and, by its first row, one guitar on the left over a held bass and the wind. As in the
 * DRIFT the guitars are its loudest layer: no way of playing its riff is in more than three rows, the one guitar as
 * it has always been in the first alone, and a bass or a drum a row is told apart by is heard */
static const bm_arr_t BANK_RAW_OUTRO[] = {
    /*  1 alone: one guitar on the left on the riff, the bass held low, no drum */
    { 70,  0, 40,  0, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_NONE,          GM_SOLO_RAW,   BM_DRONE_LAMENT, 1, ARR_GTR_MONO_L},
    /*  2 dirge: power chords from both guitars over a slow drag, the bass held */
    { 70,  0, 90, 40, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_DOOM_DSBM,     GM_POWER_CHUG, BM_DRONE_LAMENT, 1, 0},
    /*  3 clean: both guitars pick the riff's chords clean, the bass held, no drum */
    { 70,  0, 90,  0, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  4 lead: low fifths on the left and the riff as a lead on the right, the bass walks the chord, no drum */
    { 70,  0, 90,  0, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_NONE,          GM_RHY_LEAD,   BM_LYRICAL,      1, 0},
    /*  5 war toms: the left guitar alone on the riff, on two strings, over a tom stomp, the bass locked to the riff */
    { 70,  0, 90, 40, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_HELLENIC_TRIBAL, GM_DEF,      BM_RIFF_LOCK,    1, ARR_GTR_MONO_L},
    /*  6 half time: low fifths and the lead over half time, the bass in eighths */
    { 70,  0, 90, 40, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /*  7 power chords: the left guitar alone, the riff in power chords, the bass held, no drum */
    { 70,  0, 90,  0, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_NONE,          GM_POWER_CHUG, BM_DRONE_LAMENT, 1, ARR_GTR_MONO_L},
    /*  8 two guitars: both on the riff, on two strings each, over a backbeat, the bass walks the chord */
    { 70,  0, 90, 40, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_POSTROCK_GAZE, GM_DEF,        BM_LYRICAL,      1, 0},
    /*  9 clean drag: both guitars pick the riff's chords clean over the slow drag, the bass walks the chord */
    { 70,  0, 90, 40, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /* 10 lead drag: low fifths and the lead over the slow drag, the bass held */
    { 70,  0, 90, 40, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, 0},
    /* 11 clean half time: both guitars pick the riff's chords clean over half time, the bass in eighths */
    { 70,  0, 90, 40, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, 0},
    /* 12 last stomp: the left guitar alone in power chords over the tom stomp, the bass in eighths */
    { 70,  0, 90, 40, 88, 12, RSEL_OUT,  SSEL_NONE,    DG_HELLENIC_TRIBAL, GM_POWER_CHUG, BM_PEDAL_8TH,  1, ARR_GTR_MONO_L},
};
/* 1. COSMIC (Space/Astral: Darkspace / Mare Cognitum / Mesarthim / Spectral Lore / Midnight Odyssey)
 * Its shriek is the band's voice, at one level here in the three sections it sings (SUNG) */
static const bm_arr_t BANK_COSMIC_INTRO[] = {
    { 76, 86, 60,  0, 92,  0, RSEL_INT,  SSEL_INT,     DG_NONE,          GM_DEF,        BM_DRONE_LAMENT, 1, ARR_PICKUP},
};
/* Cosmic's singer sings over the whole band and never where it plays low: the VERSE, the CHORUS and the BLAST have
 * the guitars, the bass and the drums at their first row's levels in every row, and the keys in every row (their
 * level moves where they hold the chord). Its kit is one drum machine under every beat, so a row is told
 * by the beat's pattern, by what the guitars do (both on the riff, an octave up, low fifths under the riff as a
 * lead, thirds; power chords in the BRIDGE and the BREAK), by what the keys play (a section's melody, another's,
 * two in turn, the chord, or in the DRIFT nothing until bar 5) and by the bass. No row has a tom pattern, nor the
 * frame drum's, which strikes a gong.
 * The VERSE: eight beats; the four a song could draw for it before are rows 1 (alternating blast), 2 (double kick),
 * 3 (hammer blast) and 4 (half time). No power chords and no thirds: both put the band's power at the pitch of a key
 * held outside the scale, and so do the keys on the chord over a level of 60 */
static const bm_arr_t BANK_COSMIC_VERSE[] = {
    /*  1 blast: an alternating blast, both guitars on the riff, the keys on the VERSE's melody, the bass held */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_MAIN,    DG_TRAD_BLAST,    GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  2 double kick: sixteenth kicks under one snare a bar, both guitars on the riff, the keys' melody, the bass in eighths */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_MAIN,    DG_BOMB_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  3 hammer: sixteenth kicks and a snare on every eighth, both guitars on the riff, the keys hold the chord, the bass held */
    {100, 60, 96, 98, 42, 80, RSEL_V12,  SSEL_PAD,     DG_HAMMER_BLAST,  GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  4 half time: both guitars an octave up, the keys' melody, the bass walks the chord */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_MAIN,    DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  5 lead: a thrash beat, low fifths on the left and the riff as a lead on the right, the keys' melody, the bass in eighths */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_MAIN,    DG_THRASH_1ST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  6 skank: both guitars on the riff, the keys on the VERSE's melody then the CHORUS's, the bass in eighths */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_MAIN_CH, DG_SKANK_RAW,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  7 thrash again: both guitars an octave up, the keys hold the chord, the bass locked to the riff */
    {100, 60, 96, 98, 42, 80, RSEL_V12,  SSEL_PAD,     DG_THRASH_1ST,    GM_OCT_UP,     BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  8 backbeat: the kick ahead of a snare on two and four, both guitars an octave up, the keys' melody, the bass held */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_MAIN,    DG_POSTROCK_GAZE, GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  9 drag: a slow drag with the snare on three, both guitars on the riff, the keys' melody, the bass held */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_MAIN,    DG_DOOM_DSBM,     GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 10 backbeat again: low fifths and the lead, the keys' melody, the bass walks the chord */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_MAIN,    DG_POSTROCK_GAZE, GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 11 double kick again: low fifths and the lead, the keys on the BRIDGE's line, the bass walks the chord */
    {100, 74, 96, 98, 42, 80, RSEL_V12,  SSEL_BR,      DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 12 skank again: both guitars an octave up, the keys hold the chord, the bass locked to the riff */
    {100, 60, 96, 98, 42, 80, RSEL_V12,  SSEL_PAD,     DG_SKANK_RAW,     GM_OCT_UP,     BM_RIFF_LOCK,    2, ARR_CRASH_IN},
};
/* The BRIDGE has no singer: four bars, nine beats. No clean guitars: a preset passage whose middle falls in a BRIDGE
 * that has them dips 3 dB */
static const bm_arr_t BANK_COSMIC_BRIDGE[] = {
    /*  1 half time: both guitars an octave up, the keys on the BRIDGE's line, the bass walks the chord */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_BR,      DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /*  2 drag: a slow drag with the snare on three, both guitars on the riff, the keys' line, the bass held */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_BR,      DG_DOOM_DSBM,     GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  3 gallop: low fifths on the left and the riff as a lead on the right, the keys hold the chord, the bass in eighths */
    { 88,100, 92, 82, 64, 52, RSEL_BR,   SSEL_PAD,     DG_GALLOP_MEL,    GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /*  4 stabs: the drums hit with the riff's accents, power chords, the keys' line, the bass locked to the riff */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_BR,      DG_BREAK_SYNC,    GM_POWER_CHUG, BM_RIFF_LOCK,    1, 0},
    /*  5 backbeat: the kick ahead of a snare on two and four, power chords, the keys on the VERSE's melody, the bass walks the chord */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_MAIN,    DG_POSTROCK_GAZE, GM_POWER_CHUG, BM_LYRICAL,      1, 0},
    /*  6 skank: the two guitars in thirds, the keys hold the chord, the bass in eighths */
    { 88,100, 92, 82, 64, 52, RSEL_BR,   SSEL_PAD,     DG_SKANK_RAW,     GM_TWIN3,      BM_PEDAL_8TH,    1, 0},
    /*  7 drag an octave up: the slow drag again, both guitars an octave up, the keys hold the chord, the bass held */
    { 88,100, 92, 82, 64, 52, RSEL_BR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /*  8 d-beat: both guitars an octave up, the keys on the CHORUS's melody, the bass locked to the riff */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_CH,      DG_DBEAT_WAR,     GM_OCT_UP,     BM_RIFF_LOCK,    1, 0},
    /*  9 thrash: a thrash beat, low fifths and the lead, the keys' line, the bass held */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_BR,      DG_THRASH_1ST,    GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, 0},
    /* 10 double kick: sixteenth kicks, one snare a bar, both guitars on the riff, the keys on the VERSE's melody, the bass in eighths */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_MAIN,    DG_BOMB_BLAST,    GM_DEF,        BM_PEDAL_8TH,    1, 0},
    /* 11 half time again: low fifths and the lead, the keys on the CHORUS's melody, the bass held */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_CH,      DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, 0},
    /* 12 backbeat again: the two guitars in thirds, the keys on the VERSE's melody, the bass in eighths */
    { 88, 92, 92, 82, 64, 52, RSEL_BR,   SSEL_MAIN,    DG_POSTROCK_GAZE, GM_TWIN3,      BM_PEDAL_8TH,    1, 0},
};
/* The CHORUS is sung; its riff is written as a lead. Nine beats; the three a song could draw for it before are rows
 * 1 (double kick), 2 (alternating blast) and 3 (half time), each under the lead as before. No hammer blast: the
 * BLAST has it */
static const bm_arr_t BANK_COSMIC_CHORUS[] = {
    /*  1 double kick: sixteenth kicks, one snare a bar, low fifths under the riff as a lead, the keys' melody, the bass in eighths */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_CH,      DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 blast: an alternating blast, low fifths and the lead, the keys' melody, the bass held */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_CH,      DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  3 half time: low fifths and the lead, the keys' melody, the bass walks the chord */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_CH,      DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  4 gallop: the two guitars in thirds, the keys' melody, the bass in eighths */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_CH,      DG_GALLOP_MEL,    GM_TWIN3,      BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  5 skank: both guitars on the riff, the keys on the VERSE's melody then the CHORUS's, the bass in eighths */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_MAIN_CH, DG_SKANK_RAW,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  6 octave: the double kick again, both guitars an octave up, the keys hold the chord, the bass held */
    {100,100,100,100, 48, 80, RSEL_CH,   SSEL_PAD,     DG_BOMB_BLAST,    GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  7 thrash: a thrash beat, low fifths and the lead, the keys hold the chord, the bass locked to the riff */
    {100,100,100,100, 48, 80, RSEL_CH,   SSEL_PAD,     DG_THRASH_1ST,    GM_RHY_LEAD,   BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  8 half time again: both guitars on the riff, the keys' melody, the bass held */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_CH,      DG_HALF_ANTHEM,   GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  9 d-beat: the two guitars in thirds, the keys' melody, the bass walks the chord */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_CH,      DG_DBEAT_WAR,     GM_TWIN3,      BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 10 backbeat: the kick ahead of a snare on two and four, both guitars an octave up, the keys' melody, the bass walks the chord */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_CH,      DG_POSTROCK_GAZE, GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 11 drag: a slow drag with the snare on three, low fifths and the lead, the keys on the VERSE's melody, the bass held */
    {100, 96,100,100, 48, 80, RSEL_CH,   SSEL_MAIN,    DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 12 wall: the alternating blast again, both guitars on the riff, the keys hold the chord, the bass in eighths */
    {100,100,100,100, 48, 80, RSEL_CH,   SSEL_PAD,     DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
};
/* The DRIFT has no singer and no drum by its first row: eight bars of the clean guitars' arpeggio over the keys, a
 * held bass and the wind. The guitars are its loudest layer by 6 dB, and its riff is written for the clean guitar,
 * which plays it the same in every guitar role but for its low notes. So a row is told first by who is in front and
 * on what line, and no line is in front in more than three rows (eight rows of Cradle's DRIFT on one
 * line read as one row repeated):
 * the clean arpeggio (1, an octave up in 3, over the left guitar on each bar's root in 7); the keys, each time on
 * another melody, with the clean guitars far back or silent (4, 6, 8, 10); the arpeggio tremolo picked on the amp
 * (ARR_GTR_TREM), at the clean guitars' loudness, by both guitars (5), an octave up (9), in thirds (12) or as a lead
 * over low fifths (2, 11). Then by the keys' line, the bass, and a drum low under the clean guitars and the keys: a
 * slow drag (4, 10) or half time (6). The amp costs 14 million instructions a second more than the clean guitar, a
 * drum 12 to 14, and the DRIFT is a sixth of a song: no row has both */
static const bm_arr_t BANK_COSMIC_DRIFT[] = {
    /*  1 clean: both guitars on the arpeggio, the keys on the BRIDGE's line under them, the bass held, no drum */
    { 74, 88, 56,  0,100, 58, RSEL_DR,   SSEL_BR,      DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 2, 0},
    /*  2 lead: low fifths under the arpeggio as a tremolo lead, the keys hold the chord, the bass walks the chord, no drum */
    {  4,100, 56,  0,100, 58, RSEL_DR,   SSEL_PAD,     DG_NONE,          GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_GTR_TREM},
    /*  3 octave: the clean arpeggio an octave up, the keys on the VERSE's melody under it, the bass held, no drum */
    { 74, 88, 56,  0,100, 58, RSEL_DR,   SSEL_MAIN,    DG_NONE,          GM_OCT_UP,     BM_DRONE_LAMENT, 2, 0},
    /*  4 keys: the keys lead on the VERSE's melody over a slow drag, the clean guitars far back, the bass held */
    {  4,100, 56, 40,100, 58, RSEL_DR,   SSEL_MAIN,    DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_DRONE_LAMENT, 2, 0},
    /*  5 tremolo: both guitars pick the arpeggio tremolo on the amp, the keys on the BRIDGE's line, the bass held, no drum */
    {  4, 88, 56,  0,100, 58, RSEL_DR,   SSEL_BR,      DG_NONE,          GM_DEF,        BM_DRONE_LAMENT, 2, ARR_GTR_TREM},
    /*  6 keys over half time: no guitars, the keys lead on the VERSE's melody then the CHORUS's, the bass in eighths */
    {  0,100, 56, 40,100, 58, RSEL_DR,   SSEL_MAIN_CH, DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_PEDAL_8TH,    2, 0},
    /*  7 roots: the left guitar on each bar's root under the clean arpeggio, the keys' CHORUS melody from bar 5, the bass walks, no drum */
    { 74, 88, 56,  0,100, 58, RSEL_DR,   SSEL_CH,      DG_NONE,          GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_SYN_BAR5},
    /*  8 keys and no drum: the keys lead on the CHORUS's melody, the clean guitars far back, the bass walks the chord */
    {  8,100, 56,  0,100, 58, RSEL_DR,   SSEL_CH,      DG_NONE,          GM_CLEAN_ARP,  BM_LYRICAL,      2, 0},
    /*  9 tremolo an octave up: both guitars, the keys on the VERSE's melody, the bass in eighths, no drum */
    {  4, 88, 56,  0,100, 58, RSEL_DR,   SSEL_MAIN,    DG_NONE,          GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_GTR_TREM},
    /* 10 keys on their own line: the keys lead on the BRIDGE's line over the slow drag, the clean guitars far back, the bass held */
    {  8,100, 56, 40,100, 58, RSEL_DR,   SSEL_BR,      DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_DRONE_LAMENT, 2, 0},
    /* 11 lead again: low fifths and the tremolo lead, the keys on the VERSE's melody then the CHORUS's, the bass held, no drum */
    {  4, 88, 56,  0,100, 58, RSEL_DR,   SSEL_MAIN_CH, DG_NONE,          GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_GTR_TREM},
    /* 12 thirds: the two guitars pick the arpeggio tremolo in thirds, the keys' CHORUS melody from bar 5, the bass in eighths, no drum */
    {  4, 88, 56,  0,100, 58, RSEL_DR,   SSEL_CH,      DG_NONE,          GM_TWIN3,      BM_PEDAL_8TH,    2, ARR_GTR_TREM | ARR_SYN_BAR5},
};
/* The BLAST is sung, and stays the song's fastest section: seven fast beats, the hammer blast and the alternating
 * blast three times each and the double kick twice, with other guitars, keys and bass */
static const bm_arr_t BANK_COSMIC_BLAST[] = {
    /*  1 hammer: sixteenth kicks, a snare on every eighth, low fifths under the riff as a lead, the keys' two melodies, the bass in eighths */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_MAIN_CH, DG_HAMMER_BLAST,  GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 blast: an alternating blast, both guitars on the riff, the keys' two melodies (the VERSE's then the CHORUS's), the bass held */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_MAIN_CH, DG_TRAD_BLAST,    GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  3 double kick: sixteenth kicks, one snare a bar, low fifths and the lead, the keys on the CHORUS's melody, the bass in eighths */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_CH,      DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 hammer again: both guitars on the riff, the keys hold the chord, the bass locked to the riff */
    {100,100,100,100, 58, 80, RSEL_BL,   SSEL_PAD,     DG_HAMMER_BLAST,  GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  5 skank: both guitars an octave up, the keys on the VERSE's melody, the bass in eighths */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_MAIN,    DG_SKANK_RAW,     GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  6 thirds: the alternating blast, the two guitars in thirds, the keys hold the chord, the bass walks the chord */
    {100,100,100,100, 58, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_TWIN3,      BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  7 thrash: a thrash beat, both guitars on the riff, the keys' two melodies, the bass locked to the riff */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_MAIN_CH, DG_THRASH_1ST,    GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  8 double kick again: both guitars an octave up, the keys on the VERSE's melody, the bass held */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_MAIN,    DG_BOMB_BLAST,    GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  9 lead: the alternating blast, low fifths and the lead, the keys on the VERSE's melody, the bass walks the chord */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_MAIN,    DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 10 gallop: a gallop, low fifths and the lead, the keys hold the chord, the bass in eighths */
    {100,100,100,100, 58, 80, RSEL_BL,   SSEL_PAD,     DG_GALLOP_MEL,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /* 11 hammer a third time: both guitars an octave up, the keys on the CHORUS's melody, the bass held */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_CH,      DG_HAMMER_BLAST,  GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 12 d-beat: the two guitars in thirds, the keys' two melodies, the bass in eighths */
    {100, 82,100,100, 58, 80, RSEL_BL,   SSEL_MAIN_CH, DG_DBEAT_WAR,     GM_TWIN3,      BM_PEDAL_8TH,    2, ARR_CRASH_IN},
};
/* The BREAK has no singer: four bars of chord slabs, nine beats, the riff's stabs twice */
static const bm_arr_t BANK_COSMIC_BREAK[] = {
    /*  1 half time: both guitars on the riff, the keys hold the chord, the bass held */
    { 98, 76,100, 90, 56, 44, RSEL_BK,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  2 stabs: the drums hit with the riff's accents, power chords, the keys hold the chord, the bass locked to the riff */
    { 98, 76,100, 90, 56, 44, RSEL_BK,   SSEL_PAD,     DG_BREAK_SYNC,    GM_POWER_CHUG, BM_RIFF_LOCK,    1, 0},
    /*  3 collapse: one kick a bar and a snare on three, both guitars on the riff, the keys on the VERSE's melody, the bass held */
    { 98, 90,100, 90, 56, 44, RSEL_BK,   SSEL_MAIN,    DG_DOOM_DSBM,     GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  4 backbeat: the kick ahead of a snare on two and four, power chords, the keys hold the chord, the bass walks the chord */
    { 98, 76,100, 90, 56, 44, RSEL_BK,   SSEL_PAD,     DG_POSTROCK_GAZE, GM_POWER_CHUG, BM_LYRICAL,      1, 0},
    /*  5 stabs an octave up: the drums with the riff's accents, both guitars an octave up, the keys on the BRIDGE's line, the bass walks */
    { 98, 90,100, 90, 56, 44, RSEL_BK,   SSEL_BR,      DG_BREAK_SYNC,    GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /*  6 d-beat: low fifths on the left and the riff as a lead on the right, the keys hold the chord, the bass in eighths */
    { 98, 76,100, 90, 56, 44, RSEL_BK,   SSEL_PAD,     DG_DBEAT_WAR,     GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /*  7 gallop: both guitars on the riff, the keys on the CHORUS's melody, the bass in eighths */
    { 98, 90,100, 90, 56, 44, RSEL_BK,   SSEL_CH,      DG_GALLOP_MEL,    GM_DEF,        BM_PEDAL_8TH,    1, 0},
    /*  8 octave: half time again, both guitars an octave up, the keys on the VERSE's melody, the bass walks the chord */
    { 98, 90,100, 90, 56, 44, RSEL_BK,   SSEL_MAIN,    DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /*  9 collapse in thirds: one kick a bar and a snare on three, the two guitars in thirds, the keys on the BRIDGE's line, the bass held */
    { 98, 90,100, 90, 56, 44, RSEL_BK,   SSEL_BR,      DG_DOOM_DSBM,     GM_TWIN3,      BM_DRONE_LAMENT, 1, 0},
    /* 10 thrash: a thrash beat, power chords, the keys on the VERSE's melody, the bass in eighths */
    { 98, 90,100, 90, 56, 44, RSEL_BK,   SSEL_MAIN,    DG_THRASH_1ST,    GM_POWER_CHUG, BM_PEDAL_8TH,    1, 0},
    /* 11 double kick: sixteenth kicks, one snare a bar, low fifths and the lead, the keys on the CHORUS's melody, the bass locked to the riff */
    { 98, 90,100, 90, 56, 44, RSEL_BK,   SSEL_CH,      DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_RIFF_LOCK,    1, 0},
    /* 12 skank: the two guitars in thirds, the keys hold the chord, the bass walks the chord */
    { 98, 76,100, 90, 56, 44, RSEL_BK,   SSEL_PAD,     DG_SKANK_RAW,     GM_TWIN3,      BM_LYRICAL,      1, 0},
};
/* The OUTRO has no singer and no drum by its first row: four bars of the clean guitars' arpeggio and the keys, which
 * are within 2 dB of each other. As in the DRIFT no way is in more than three rows: the clean arpeggio in front (1, an
 * octave up in 4, over the left guitar on each bar's root in 7), the keys in front of it (3, 6, and 10, where a slow
 * drag is as loud as both), the arpeggio
 * tremolo picked on the amp by both guitars (2, 11), an octave up (8), in thirds (12) or as a lead over low fifths
 * (5, 9); and no line of the keys is in more than three. As there, a drum plays under the clean guitars and the keys
 * alone (3, 6, 10) */
static const bm_arr_t BANK_COSMIC_OUTRO[] = {
    /*  1 clean: both guitars on the arpeggio, the keys on the CHORUS's melody, the bass held, no drum */
    { 72, 94, 48,  0, 96, 32, RSEL_OUT,  SSEL_CH,      DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  2 tremolo: both guitars pick the arpeggio tremolo on the amp, the keys on the VERSE's melody, the bass walks the chord, no drum */
    {  4, 94, 48,  0, 96, 32, RSEL_OUT,  SSEL_MAIN,    DG_NONE,          GM_DEF,        BM_LYRICAL,      1, ARR_GTR_TREM},
    /*  3 keys: the keys in front on the CHORUS's melody over a slow drag, the clean guitars back, the bass walks the chord */
    { 16,100, 48, 40, 96, 32, RSEL_OUT,  SSEL_CH,      DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /*  4 octave: the clean arpeggio an octave up, the keys on the BRIDGE's line, the bass held, no drum */
    { 72, 94, 48,  0, 96, 32, RSEL_OUT,  SSEL_BR,      DG_NONE,          GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /*  5 lead: low fifths on the left and the arpeggio as a tremolo lead on the right, the keys hold the chord, the bass held, no drum */
    {  4,100, 48,  0, 96, 32, RSEL_OUT,  SSEL_PAD,     DG_NONE,          GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, ARR_GTR_TREM},
    /*  6 keys over the drag: the keys in front on the VERSE's melody, the clean guitars back, the bass in eighths */
    { 16,100, 48, 40, 96, 32, RSEL_OUT,  SSEL_MAIN,    DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, 0},
    /*  7 roots: the left guitar on each bar's root under the clean arpeggio, the keys on the VERSE's melody, the bass walks, no drum */
    { 72, 94, 48,  0, 96, 32, RSEL_OUT,  SSEL_MAIN,    DG_NONE,          GM_RHY_LEAD,   BM_LYRICAL,      1, 0},
    /*  8 tremolo an octave up: both guitars, the keys on the CHORUS's melody, the bass walks the chord, no drum */
    {  4, 94, 48,  0, 96, 32, RSEL_OUT,  SSEL_CH,      DG_NONE,          GM_OCT_UP,     BM_LYRICAL,      1, ARR_GTR_TREM},
    /*  9 lead again: low fifths and the tremolo lead, the keys on the BRIDGE's line, the bass in eighths, no drum */
    {  4, 94, 48,  0, 96, 32, RSEL_OUT,  SSEL_BR,      DG_NONE,          GM_RHY_LEAD,   BM_PEDAL_8TH,    1, ARR_GTR_TREM},
    /* 10 the drag in front: the slow drag as loud as the clean guitars and the keys on the BRIDGE's line, the bass in eighths */
    { 16,100, 48, 60, 96, 32, RSEL_OUT,  SSEL_BR,      DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, 0},
    /* 11 tremolo again: both guitars pick the arpeggio tremolo, the keys hold the chord, the bass in eighths, no drum */
    {  4,100, 48,  0, 96, 32, RSEL_OUT,  SSEL_PAD,     DG_NONE,          GM_DEF,        BM_PEDAL_8TH,    1, ARR_GTR_TREM},
    /* 12 thirds: the two guitars pick the arpeggio tremolo in thirds, the keys hold the chord, the bass held, no drum */
    {  4,100, 48,  0, 96, 32, RSEL_OUT,  SSEL_PAD,     DG_NONE,          GM_TWIN3,      BM_DRONE_LAMENT, 1, ARR_GTR_TREM},
};
/* 2. CRADLE (Symphonic: Cradle of Filth / Emperor — solo keys overture -> gallop -> imperial bomb-blast chorus!)
 * Its shriek is the band's voice, at one level here in the four sections it sings (SUNG) */
static const bm_arr_t BANK_CRADLE_INTRO[] = {
    {  0,100, 66,  0, 22,  0, RSEL_NONE, SSEL_INT,     DG_NONE,          GM_DEF,        BM_DRONE_LAMENT, 1, ARR_PICKUP},
};
static const bm_arr_t BANK_CRADLE_VERSE[] = {
    /*  1 gallop: both guitars on the riff, the keys hold the chord low */
    {100, 44,100, 98,  8, 80, RSEL_V12,  SSEL_PAD,     DG_GALLOP_MEL,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 blast wall: tremolo over an alternating blast, the keys' chord louder */
    {100, 58,100,100,  8, 80, RSEL_V12,  SSEL_PAD,     DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  3 imperial: a double kick with the snare on two and four, the keys play the melody at their loudest */
    {100,100,100,100,  8, 80, RSEL_V12,  SSEL_MAIN,    DG_BOMB_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 anthem: half time, both guitars an octave up, the bass walks the chord */
    {100, 54,100, 98,  8, 80, RSEL_V12,  SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  5 lead: a thrash beat, the left guitar holds low fifths and the right one plays the riff as a lead */
    {100, 38,100, 98,  8, 80, RSEL_V12,  SSEL_PAD,     DG_THRASH_1ST,    GM_RHY_LEAD,   BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  6 d-beat: a d-beat, low fifths on the left and the riff as a lead on the right, the bass locked to the riff */
    {100, 46,100,100,  8, 80, RSEL_V12,  SSEL_PAD,     DG_DBEAT_WAR,     GM_RHY_LEAD,   BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  7 skank: four bars of guitars, bass and drums alone, then the keys come in loud */
    {100, 72,100, 98,  8, 80, RSEL_V12,  SSEL_PAD,     DG_SKANK_RAW,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_BAR5},
    /*  8 hammer: sixteenth kicks and snare under both guitars on the riff, the drums a little back */
    {100, 60,100, 90,  8, 80, RSEL_V12,  SSEL_PAD,     DG_HAMMER_BLAST,  GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  9 march: a double-kick march with toms, both guitars an octave up, the keys' chord and a walking bass */
    {100, 70,100, 98,  8, 80, RSEL_V12,  SSEL_PAD,     DG_HELLENIC_MARCH, GM_OCT_UP,    BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 10 keys: the keys play the melody under both guitars an octave up, a syncopated beat and a held bass */
    {100, 90,100, 96,  8, 80, RSEL_V12,  SSEL_MAIN,    DG_POSTROCK_GAZE, GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 11 drag: a slow drag with the snare on three, both guitars on the riff, the keys' chord loud, the bass held */
    {100, 64,100, 96, 12, 80, RSEL_V12,  SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 12 war toms: a tom stomp with the snare on three, the bass locked to the riff, the keys' melody from bar 5 */
    {100, 50,100,100,  8, 80, RSEL_V12,  SSEL_MAIN,    DG_HELLENIC_TRIBAL, GM_DEF,      BM_RIFF_LOCK,    2, ARR_CRASH_IN | ARR_SYN_BAR5},
};
/* The BRIDGE is sung: eleven beats under its riff of accents, and the keys on their own line, on the chord, or on the
 * VERSE's melody or the CHORUS's. No row has the snare on every eighth (the alternating blast, the hammer blast):
 * the VERSE's two rows that have it and the CHORUS's one are what a song's costliest draw is made of */
static const bm_arr_t BANK_CRADLE_BRIDGE[] = {
    /*  1 stabs: the drums hit with the riff's accents and stop in its rests, power chords, the keys' own line */
    {100, 82,100, 96, 10, 80, RSEL_BR,   SSEL_BR,      DG_BREAK_SYNC,    GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  2 anthem: half time, both guitars an octave up, the keys hold the chord, the bass walks it */
    {100, 90,100, 98, 10, 80, RSEL_BR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      1, ARR_CRASH_IN},
    /*  3 gallop: a gallop under both guitars on the riff, the keys' own line, the bass in eighths */
    {100, 82,100, 98, 10, 80, RSEL_BR,   SSEL_BR,      DG_GALLOP_MEL,    GM_DEF,        BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  4 d-beat: a d-beat under power chords, the keys' chord low, the bass locked to the riff */
    {100, 70,100,100, 10, 80, RSEL_BR,   SSEL_PAD,     DG_DBEAT_WAR,     GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  5 double kick: sixteenth kicks with the snare on two and four, low fifths left and the riff as a lead right */
    {100, 82,100,100, 10, 80, RSEL_BR,   SSEL_BR,      DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  6 thrash: a thrash beat, both guitars on the riff, the keys play the VERSE's melody */
    {100, 96,100, 98, 10, 80, RSEL_BR,   SSEL_MAIN,    DG_THRASH_1ST,    GM_DEF,        BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  7 march: a double-kick march with toms under power chords, the keys' own line, a walking bass */
    {100, 90,100, 98, 10, 80, RSEL_BR,   SSEL_BR,      DG_HELLENIC_MARCH, GM_POWER_CHUG, BM_LYRICAL,     1, ARR_CRASH_IN},
    /*  8 drag: a slow drag with the snare on three under power chords, the keys play the VERSE's melody, the bass held */
    {100, 90,100, 96, 10, 80, RSEL_BR,   SSEL_MAIN,    DG_DOOM_DSBM,     GM_POWER_CHUG, BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /*  9 skank: a skank beat, low fifths left and the riff as a lead right, the keys' chord low */
    {100, 60,100, 98, 10, 80, RSEL_BR,   SSEL_PAD,     DG_SKANK_RAW,     GM_RHY_LEAD,   BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /* 10 stabs, high: the drums on the riff's accents, both guitars an octave up, the keys hold the chord, a walking bass */
    {100, 80,100, 96, 10, 80, RSEL_BR,   SSEL_PAD,     DG_BREAK_SYNC,    GM_OCT_UP,     BM_LYRICAL,      1, ARR_CRASH_IN},
    /* 11 war toms: a tom stomp with the snare on three, the keys play the CHORUS's melody ahead of it, the bass held */
    {100, 96,100,100, 10, 80, RSEL_BR,   SSEL_CH,      DG_HELLENIC_TRIBAL, GM_DEF,      BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /* 12 syncopated: a syncopated beat, both guitars an octave up, the keys' own line at their loudest, the bass held */
    {100,100,100, 96, 10, 80, RSEL_BR,   SSEL_BR,      DG_POSTROCK_GAZE, GM_OCT_UP,     BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
};
/* The CHORUS is sung. A song drew its beat among three before it drew an arrangement: the double kick (1), half time
 * (2) and the alternating blast (5), which stays the costliest: no row has the hammer blast or the tom stomp, each
 * dearer than it (so the double kick and the gallop come twice, with other guitars, keys and bass) */
static const bm_arr_t BANK_CRADLE_CHORUS[] = {
    /*  1 imperial: sixteenth kicks with the snare on two and four, both guitars on the riff, the keys play the melody */
    { 94, 96,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_BOMB_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 half time: half time, both guitars an octave up, the keys' melody, the bass walks the chord */
    { 94, 96,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  3 gallop: a gallop, low fifths left and the riff as a lead right, the keys' melody a little back */
    { 94, 90,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_GALLOP_MEL,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 march: a double-kick march with toms, both guitars on the riff, the keys' melody, a walking bass */
    { 94, 96,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_HELLENIC_MARCH, GM_DEF,       BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  5 blast wall: an alternating blast under both guitars on the riff, the keys' melody */
    { 94, 96,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  6 skank: a skank beat, both guitars an octave up carry the tune, the keys hold the chord */
    { 94, 80,100,100, 14, 80, RSEL_CH,   SSEL_PAD,     DG_SKANK_RAW,     GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  7 thrash: a thrash beat, the keys play the VERSE's melody for four bars and the CHORUS's for four */
    { 94, 96,100,100, 14, 80, RSEL_CH,   SSEL_MAIN_CH, DG_THRASH_1ST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  8 d-beat: a d-beat under power chords, the keys' melody, the bass locked to the riff */
    { 94, 96,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_DBEAT_WAR,     GM_POWER_CHUG, BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  9 imperial lead: sixteenth kicks with the snare on two and four, low fifths left and a lead right, the bass held */
    { 94, 96,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 10 syncopated: a syncopated beat, both guitars an octave up, the keys' melody at their loudest, the bass held */
    { 94,100,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_POSTROCK_GAZE, GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 11 drag: a slow drag with the snare on three, both guitars on the riff, the keys' melody from bar 5 */
    { 94,100,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_DOOM_DSBM,     GM_DEF,        BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_BAR5},
    /* 12 gallop and chords: a gallop under power chords, the keys hold the chord */
    { 94, 84,100,100, 14, 80, RSEL_CH,   SSEL_PAD,     DG_GALLOP_MEL,    GM_POWER_CHUG, BM_PEDAL_8TH,    2, ARR_CRASH_IN},
};
/* The DRIFT has no singer and, by its first row, no guitars: the keys' own line over a frame drum and a held bass.
 * What sets a row apart is first what the keys play, the loudest layer here by 5 dB or more: their own line in three
 * rows and no more (eight rows on it read as one row repeated), another section's melody or the chord in
 * the others. Then whether the guitars play the DRIFT's riff (clean, or an octave up), the drum under them and the
 * bass. A bar's chord is the guitars' riff's, or the keys' line's in a row that names no riff: a row whose keys
 * play another section's melody, or the chord, names the DRIFT's riff with the guitars at 0, and the DRIFT keeps
 * its chords. The guitars are at 4 or 8 where they play: at the level of the keys' line or
 * 2 dB over it (a row's level sets the amp's drive; at 80 they were 6 dB over the keys, as loud as in a VERSE), and
 * under 10 the keys keep the octave below that they hold where no guitar plays. The keys' chord alone is 3 dB
 * louder than their line at the same level, hence 60 */
static const bm_arr_t BANK_CRADLE_DRIFT[] = {
    /*  1 ritual: the keys' own line over a frame drum and a held bass */
    {  0,100, 62, 34, 42,  0, RSEL_NONE, SSEL_BR,      DG_RITUAL,        GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  2 overture: the keys play the INTRO's melody over the held bass, no drum */
    {  0,100, 62,  0, 42,  0, RSEL_DR,   SSEL_INT,     DG_NONE,          GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  3 clean guitars: both guitars pick the DRIFT's riff clean, the keys hold the chord, the frame drum */
    {  8, 60, 62, 34, 42,  0, RSEL_DR,   SSEL_PAD,     DG_RITUAL,        GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  4 war toms: the keys' line over a tom stomp, the bass walks the chord */
    {  0,100, 70, 40, 42,  0, RSEL_NONE, SSEL_BR,      DG_HELLENIC_TRIBAL, GM_DEF,      BM_LYRICAL,      1, 0},
    /*  5 lead: both guitars play the DRIFT's riff an octave up over the keys' chord, no drum */
    {  4, 60, 62,  0, 42,  0, RSEL_DR,   SSEL_PAD,     DG_NONE,          GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /*  6 drag: the keys play the CHORUS's melody over a slow drag, the bass in eighths */
    {  0,100, 70, 40, 42,  0, RSEL_DR,   SSEL_CH,      DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    1, 0},
    /*  7 duet: the keys' line and the clean guitars on the riff, no drum, the bass walks the chord */
    {  8,100, 62,  0, 42,  0, RSEL_DR,   SSEL_BR,      DG_NONE,          GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /*  8 walking bass: the keys hold the chord over the frame drum, the bass walks the chord */
    {  0, 60, 70, 34, 42,  0, RSEL_DR,   SSEL_PAD,     DG_RITUAL,        GM_DEF,        BM_LYRICAL,      1, 0},
    /*  9 half time: the keys play the INTRO's melody over a half-time beat, the bass held */
    {  0,100, 62, 40, 42,  0, RSEL_DR,   SSEL_INT,     DG_HALF_ANTHEM,   GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /* 10 chorus: the keys play the CHORUS's melody over the clean guitars and the frame drum, the bass in eighths */
    {  8,100, 62, 34, 42,  0, RSEL_DR,   SSEL_CH,      DG_RITUAL,        GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, 0},
    /* 11 keys alone: the keys play the VERSE's melody with no bass and no drum */
    {  0,100,  0,  0, 42,  0, RSEL_DR,   SSEL_MAIN,    DG_NONE,          GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /* 12 verse: the keys play the VERSE's melody over the clean guitars and a slow drag, the bass held */
    {  8,100, 62, 40, 42,  0, RSEL_DR,   SSEL_MAIN,    DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
};
/* The BLAST is sung, and stays the song's fastest section: eight fast beats, the hammer blast, the alternating blast
 * and the double kick more than once with other guitars, keys and bass */
static const bm_arr_t BANK_CRADLE_BLAST[] = {
    /*  1 hammer: sixteenth kicks and snare, both guitars on the riff, the keys play the VERSE's melody, then the CHORUS's */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_MAIN_CH, DG_HAMMER_BLAST,  GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 thrash: a thrash beat, both guitars on the riff, the keys play the CHORUS's melody, the bass locked to the riff */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_CH,      DG_THRASH_1ST,    GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  3 blast wall: an alternating blast, both guitars an octave up, the keys hold the chord */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 imperial: sixteenth kicks with the snare on two and four, low fifths left and a lead right, the keys' two melodies */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_MAIN_CH, DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  5 skank: a skank beat, both guitars an octave up, the keys play the VERSE's melody, a walking bass */
    {100, 96,100,100, 15, 80, RSEL_BL,   SSEL_MAIN,    DG_SKANK_RAW,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  6 hammer and lead: sixteenth kicks and snare, low fifths left and a lead right, the keys' chord, the bass on the riff */
    {100, 80,100,100, 15, 80, RSEL_BL,   SSEL_PAD,     DG_HAMMER_BLAST,  GM_RHY_LEAD,   BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  7 d-beat: a d-beat under power chords, the keys play the CHORUS's melody, the bass locked to the riff */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_CH,      DG_DBEAT_WAR,     GM_POWER_CHUG, BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  8 gallop: a gallop, both guitars on the riff, the keys' two melodies, a walking bass */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_MAIN_CH, DG_GALLOP_MEL,    GM_DEF,        BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  9 blast and melody: an alternating blast, both guitars on the riff, the keys play the VERSE's melody at their loudest, the bass held */
    {100,100,100,100, 15, 80, RSEL_BL,   SSEL_MAIN,    DG_TRAD_BLAST,    GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 10 march: a double-kick march with toms, low fifths left and a lead right, the keys play the CHORUS's melody */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_CH,      DG_HELLENIC_MARCH, GM_RHY_LEAD,  BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /* 11 imperial, high: sixteenth kicks with the snare on two and four, both guitars an octave up, the keys' chord, the bass held */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_PAD,     DG_BOMB_BLAST,    GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 12 hammer alone: sixteenth kicks and snare, both guitars on the riff for four bars, then the keys play the CHORUS's melody */
    {100, 90,100,100, 15, 80, RSEL_BL,   SSEL_CH,      DG_HAMMER_BLAST,  GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_BAR5},
};
/* The BREAK has no singer: the riff's stabs, and ten beats under them */
static const bm_arr_t BANK_CRADLE_BREAK[] = {
    /*  1 stabs: the drums hit with the riff's accents and stop in its rests, power chords, the keys' own line */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_BR,      DG_BREAK_SYNC,    GM_POWER_CHUG, BM_RIFF_LOCK,    1, 0},
    /*  2 half time: half time under power chords, the keys hold the chord, the bass held */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_POWER_CHUG, BM_DRONE_LAMENT, 1, 0},
    /*  3 double kick: sixteenth kicks with the snare on two and four under power chords, the keys' chord, a walking bass */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_PAD,     DG_BOMB_BLAST,    GM_POWER_CHUG, BM_LYRICAL,      1, 0},
    /*  4 war toms: a tom stomp under power chords, the keys' own line, the bass locked to the riff */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_BR,      DG_HELLENIC_TRIBAL, GM_POWER_CHUG, BM_RIFF_LOCK,  1, 0},
    /*  5 stabs, high: the drums on the riff's accents, both guitars an octave up, the keys' chord, a walking bass */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_PAD,     DG_BREAK_SYNC,    GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /*  6 d-beat: a d-beat, both guitars on the riff, the keys' own line, the bass locked to the riff */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_BR,      DG_DBEAT_WAR,     GM_DEF,        BM_RIFF_LOCK,    1, 0},
    /*  7 march: a double-kick march with toms, low fifths left and the riff as a lead right, the keys' own line */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_BR,      DG_HELLENIC_MARCH, GM_RHY_LEAD,  BM_PEDAL_8TH,    1, 0},
    /*  8 stabs and lead: the drums on the riff's accents, low fifths left and a lead right, the keys play the VERSE's melody */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_MAIN,    DG_BREAK_SYNC,    GM_RHY_LEAD,   BM_RIFF_LOCK,    1, 0},
    /*  9 gallop: a gallop under power chords, the keys hold the chord, the bass in eighths */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_PAD,     DG_GALLOP_MEL,    GM_POWER_CHUG, BM_PEDAL_8TH,    1, 0},
    /* 10 syncopated: a syncopated beat, both guitars on the riff, the keys play the CHORUS's melody, the bass held */
    { 98, 90,100, 94, 14, 38, RSEL_BK,   SSEL_CH,      DG_POSTROCK_GAZE, GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /* 11 thrash: a thrash beat under power chords, the keys' own line, the bass in eighths */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_BR,      DG_THRASH_1ST,    GM_POWER_CHUG, BM_PEDAL_8TH,    1, 0},
    /* 12 collapse: the doom beat as a BREAK has it, one kick a bar and the snare on three, both guitars on the riff, the keys' own line */
    { 98, 84,100, 94, 14, 38, RSEL_BK,   SSEL_BR,      DG_DOOM_DSBM,     GM_DEF,        BM_DRONE_LAMENT, 1, 0},
};
/* The OUTRO has no singer and the drums low: what sets a row apart is the beat under it or none, the guitars'
 * role (clean in two rows) and which line the keys play */
static const bm_arr_t BANK_CRADLE_OUTRO[] = {
    /*  1 half time: half time low, both guitars on the riff, the keys play the CHORUS's melody, the bass held */
    { 68, 96, 76, 36, 34,  0, RSEL_OUT,  SSEL_CH,      DG_HALF_ANTHEM,   GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  2 drag: a slow drag low, both guitars on the riff, the CHORUS's melody, the bass walks the chord */
    { 68, 96, 76, 36, 34,  0, RSEL_OUT,  SSEL_CH,      DG_DOOM_DSBM,     GM_DEF,        BM_LYRICAL,      1, 0},
    /*  3 clean guitars: both guitars pick the riff clean over a frame drum, the CHORUS's melody */
    { 80, 96, 76, 36, 34,  0, RSEL_OUT,  SSEL_CH,      DG_RITUAL,        GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  4 octave: half time, both guitars an octave up, the keys hold the chord, a walking bass */
    { 68, 96, 76, 36, 34,  0, RSEL_OUT,  SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /*  5 no drums: both guitars on the riff and the CHORUS's melody at its loudest over the held bass */
    { 68,100, 76,  0, 34,  0, RSEL_OUT,  SSEL_CH,      DG_NONE,          GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  6 war toms: a tom stomp low, low fifths left and the riff as a lead right, the CHORUS's melody */
    { 68, 96, 76, 44, 34,  0, RSEL_OUT,  SSEL_CH,      DG_HELLENIC_TRIBAL, GM_RHY_LEAD, BM_DRONE_LAMENT, 1, 0},
    /*  7 clean, no drums: the clean guitars on the riff, the keys play the VERSE's melody, the bass walks the chord */
    { 80,100, 76,  0, 34,  0, RSEL_OUT,  SSEL_MAIN,    DG_NONE,          GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /*  8 overture: the keys play the INTRO's line again over half time, the bass in eighths */
    { 68, 96, 76, 36, 34,  0, RSEL_OUT,  SSEL_INT,     DG_HALF_ANTHEM,   GM_DEF,        BM_PEDAL_8TH,    1, 0},
    /*  9 march: a double-kick march low under power chords, the CHORUS's melody, the bass in eighths */
    { 68, 96, 76, 40, 34,  0, RSEL_OUT,  SSEL_CH,      DG_HELLENIC_MARCH, GM_POWER_CHUG, BM_PEDAL_8TH,   1, 0},
    /* 10 ritual: a frame drum, both guitars an octave up, the keys play their own line (the BRIDGE's and the DRIFT's), the bass held */
    { 68, 96, 76, 36, 34,  0, RSEL_OUT,  SSEL_BR,      DG_RITUAL,        GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /* 11 syncopated: a syncopated beat low, both guitars on the riff, the keys play the VERSE's melody, a walking bass */
    { 68, 96, 76, 36, 34,  0, RSEL_OUT,  SSEL_MAIN,    DG_POSTROCK_GAZE, GM_DEF,        BM_LYRICAL,      1, 0},
    /* 12 gallop: a gallop low, low fifths left and the riff as a lead right, the keys hold the chord, the bass in eighths */
    { 68, 96, 76, 36, 34,  0, RSEL_OUT,  SSEL_PAD,     DG_GALLOP_MEL,    GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
};
/* 3. GAZE (Blackgaze: MBV / Slowdive / Deafheaven — 4-bar shoegaze intro -> fuzz walls <-> blistering BM eruptions!)
 * Its shriek is the band's two voices, at one level here in the four sections they sing (SUNG).
 * A row of Gaze's is told by its drums and its guitars. The keys are 28 dB or more under the guitars in every section
 * and the bass 11: a row's keys are heard when the player turns the Synth up. The guitars have five sounds: the fuzz
 * wall, the wall an octave up, low fifths on the left under the riff as a lead on the right, the recorded clean
 * guitars, and the two guitars in thirds. A block has four of them in three rows each (the CHORUS and the BLAST the
 * thirds and no clean guitars, the others the clean guitars and no thirds); the DRIFT has three in four rows each. No
 * block has a beat under the same sound twice.
 * No row has power chords (their voicing is another band's), a tom pattern or the frame drum (Gaze's kit has no tom and
 * no gong) */
static const bm_arr_t BANK_GAZE_INTRO[] = {
    { 94, 34, 48,  0, 32,  0, RSEL_INT,  SSEL_PAD,     DG_NONE,          GM_DEF,        BM_DRONE_LAMENT, 1, ARR_PICKUP},
};
/* The VERSE is sung clean, where the band plays lightest: four beats with no blast and no run of kicks, three times
 * each. Of the beats a song could draw before, the double kick (sixteenth kicks) is in no row. Every row has a drum:
 * after a preset passage the VERSE keeps the beat the passage took */
static const bm_arr_t BANK_GAZE_VERSE[] = {
    /*  1 backbeat: the kick ahead of a snare on two and four, the fuzz wall, the keys hold the chord, the bass walks the chord */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_PAD,     DG_POSTROCK_GAZE, GM_DEF,        BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  2 half time: a snare on three, the wall an octave up, the keys on the VERSE's melody, the bass held */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_MAIN,    DG_HALF_ANTHEM,   GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  3 drag: a slow drag (a snare on three, a ride on the quarters), low fifths left and the riff as a lead right, the bass in eighths */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 clean: the backbeat under the clean guitars, the keys on the CHORUS's melody, the bass held */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_CH,      DG_POSTROCK_GAZE, GM_CLEAN_ARP,  BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  5 d-beat: the fuzz wall, the keys hold the chord, the bass in eighths */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_PAD,     DG_DBEAT_WAR,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  6 clean over half time: the clean guitars, the keys on the VERSE's melody, the bass walks the chord */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_MAIN,    DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  7 lead: half time, low fifths and the lead, the keys on the BRIDGE's line, the bass walks the chord */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_BR,      DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  8 wall over the drag: the fuzz wall, the keys' two melodies (the VERSE's then the CHORUS's), the bass locked to the riff */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_MAIN_CH, DG_DOOM_DSBM,     GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  9 octave: the backbeat, the wall an octave up, the keys hold the chord, the bass in eighths */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_PAD,     DG_POSTROCK_GAZE, GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /* 10 lead over the d-beat: low fifths and the lead, the keys on the VERSE's melody, the bass held */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_MAIN,    DG_DBEAT_WAR,     GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 11 clean over the drag: the clean guitars, the keys hold the chord, the bass in eighths */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_PAD,     DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /* 12 octave over the d-beat: the wall an octave up, the keys on the CHORUS's melody, the bass held */
    {100, 32, 98, 96, 14, 80, RSEL_V12,  SSEL_CH,      DG_DBEAT_WAR,     GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
};
/* The BRIDGE has no singer: four bars, eight beats, and no drum in row 7 */
static const bm_arr_t BANK_GAZE_BRIDGE[] = {
    /*  1 half time: the fuzz wall, the keys hold the chord, the bass walks the chord */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_DEF,        BM_LYRICAL,      1, 0},
    /*  2 octave: the backbeat, the wall an octave up, the keys on the BRIDGE's line, the bass held */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_BR,      DG_POSTROCK_GAZE, GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /*  3 gallop: low fifths left and the riff as a lead right, the keys hold the chord, the bass in eighths */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_PAD,     DG_GALLOP_MEL,    GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /*  4 clean: a slow drag under the clean guitars, the keys on the VERSE's melody, the bass walks the chord */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_MAIN,    DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /*  5 d-beat: the fuzz wall, the keys hold the chord, the bass locked to the riff */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_PAD,     DG_DBEAT_WAR,     GM_DEF,        BM_RIFF_LOCK,    1, 0},
    /*  6 thrash: a thrash beat, the wall an octave up, the keys on the CHORUS's melody, the bass in eighths */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_CH,      DG_THRASH_1ST,    GM_OCT_UP,     BM_PEDAL_8TH,    1, 0},
    /*  7 clean alone: no drum, the clean guitars, the keys on the BRIDGE's line, the bass held */
    { 98, 46, 98,  0, 18, 48, RSEL_BR,   SSEL_BR,      DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  8 skank: low fifths and the lead, the keys hold the chord, the bass walks the chord */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_PAD,     DG_SKANK_RAW,     GM_RHY_LEAD,   BM_LYRICAL,      1, 0},
    /*  9 double kick: sixteenth kicks, one snare a bar, the fuzz wall, the keys on the VERSE's melody, the bass held */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_MAIN,    DG_BOMB_BLAST,    GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /* 10 lead over half time: low fifths and the lead, the keys on the CHORUS's melody, the bass in eighths */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_CH,      DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /* 11 clean over the backbeat: the clean guitars, the keys hold the chord, the bass locked to the riff */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_PAD,     DG_POSTROCK_GAZE, GM_CLEAN_ARP,  BM_RIFF_LOCK,    1, 0},
    /* 12 octave over the gallop: the wall an octave up, the keys on the BRIDGE's line, the bass walks the chord */
    { 98, 46, 98, 92, 18, 48, RSEL_BR,   SSEL_BR,      DG_GALLOP_MEL,    GM_OCT_UP,     BM_LYRICAL,      1, 0},
};
/* The CHORUS is shrieked, where the band plays hardest: five beats with a kick or a snare on every eighth, a blast in
 * eight rows (the double kick and the alternating blast three times each, the hammer blast twice), the skank and the
 * gallop twice each. The three a song could draw before are rows 1 (double kick), 2 (alternating blast) and 3 (hammer
 * blast), each under the lead as before */
static const bm_arr_t BANK_GAZE_CHORUS[] = {
    /*  1 double kick: sixteenth kicks, one snare a bar, low fifths left and the riff as a lead right, the keys hold the chord, the bass in eighths */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_PAD,     DG_BOMB_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 blast: an alternating blast, low fifths and the lead, the keys hold the chord, the bass held */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_PAD,     DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  3 hammer: sixteenth kicks, a snare on every eighth, low fifths and the lead, the keys hold the chord, the bass walks the chord */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_PAD,     DG_HAMMER_BLAST,  GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  4 skank: the fuzz wall, the keys on the CHORUS's melody, the bass walks the chord */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_SKANK_RAW,     GM_DEF,        BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  5 octave over the double kick: the wall an octave up, the keys hold the chord, the bass locked to the riff */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_PAD,     DG_BOMB_BLAST,    GM_OCT_UP,     BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  6 gallop: the two guitars in thirds, the keys' two melodies (the VERSE's then the CHORUS's), the bass in eighths */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_MAIN_CH, DG_GALLOP_MEL,    GM_TWIN3,      BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  7 octave over the blast: the alternating blast, the wall an octave up, the keys on the CHORUS's melody, the bass in eighths */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_TRAD_BLAST,    GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  8 wall over the double kick: the fuzz wall, the keys on the VERSE's melody, the bass held */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_MAIN,    DG_BOMB_BLAST,    GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  9 thirds over the hammer: the two guitars in thirds, the keys hold the chord, the bass held */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_PAD,     DG_HAMMER_BLAST,  GM_TWIN3,      BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 10 wall over the blast: the alternating blast, the fuzz wall, the keys hold the chord, the bass in eighths */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_PAD,     DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /* 11 octave over the gallop: the wall an octave up, the keys on the VERSE's melody, the bass walks the chord */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_MAIN,    DG_GALLOP_MEL,    GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 12 thirds over the skank: the two guitars in thirds, the keys on the CHORUS's melody, the bass locked to the riff */
    {100, 48,100,100, 14, 80, RSEL_CH,   SSEL_CH,      DG_SKANK_RAW,     GM_TWIN3,      BM_RIFF_LOCK,    2, ARR_CRASH_IN},
};
/* The DRIFT has no singer and no drum by its first row: eight bars of the fuzz wall, a chord every two bars. The lead
 * holds one note for those two bars and reads as one steady tone with no band over it (a pitch in 0.99 of the frames,
 * -28 dB between the harmonics: what reads in Raw as a synth), and no row has the whole band under it: no row
 * has the lead. Three sounds of the guitars, each with no drum and over a slow drag, half time and the backbeat, all
 * three low */
static const bm_arr_t BANK_GAZE_DRIFT[] = {
    /*  1 wall: the fuzz wall with no drum, the keys hold the chord, the bass held */
    { 92, 50, 56,  0, 42,  0, RSEL_DR,   SSEL_PAD,     DG_NONE,          GM_DEF,        BM_DRONE_LAMENT, 2, 0},
    /*  2 clean: the clean guitars with no drum, the keys on the VERSE's melody, the bass walks the chord */
    { 92, 50, 56,  0, 42,  0, RSEL_DR,   SSEL_MAIN,    DG_NONE,          GM_CLEAN_ARP,  BM_LYRICAL,      2, 0},
    /*  3 octave over a drag: a slow drag low, the wall an octave up, the keys hold the chord, the bass held */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_DRONE_LAMENT, 2, 0},
    /*  4 wall over half time: half time low, the fuzz wall, the keys on the BRIDGE's line, the bass in eighths */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_BR,      DG_HALF_ANTHEM,   GM_DEF,        BM_PEDAL_8TH,    2, 0},
    /*  5 clean over a backbeat: the backbeat low, the clean guitars, the keys hold the chord, the bass held */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_PAD,     DG_POSTROCK_GAZE, GM_CLEAN_ARP,  BM_DRONE_LAMENT, 2, 0},
    /*  6 octave: the wall an octave up with no drum, the keys on the CHORUS's melody, the bass in eighths */
    { 92, 50, 56,  0, 42,  0, RSEL_DR,   SSEL_CH,      DG_NONE,          GM_OCT_UP,     BM_PEDAL_8TH,    2, 0},
    /*  7 wall over the drag: the slow drag low, the fuzz wall, the keys' two melodies, the bass walks the chord */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_MAIN_CH, DG_DOOM_DSBM,     GM_DEF,        BM_LYRICAL,      2, 0},
    /*  8 clean over half time: half time low, the clean guitars, the keys on the BRIDGE's line, the bass walks the chord */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_BR,      DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_LYRICAL,      2, 0},
    /*  9 octave over the backbeat: the backbeat low, the wall an octave up, the keys hold the chord, the bass held */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_PAD,     DG_POSTROCK_GAZE, GM_OCT_UP,     BM_DRONE_LAMENT, 2, 0},
    /* 10 clean over the drag: the slow drag low, the clean guitars, the keys on the VERSE's melody, the bass in eighths */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_MAIN,    DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_PEDAL_8TH,    2, 0},
    /* 11 octave over half time: half time low, the wall an octave up, the keys hold the chord, the bass walks the chord */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      2, 0},
    /* 12 wall over the backbeat: the backbeat low, the fuzz wall, the keys on the CHORUS's melody, the bass in eighths */
    { 92, 50, 56, 50, 42,  0, RSEL_DR,   SSEL_CH,      DG_POSTROCK_GAZE, GM_DEF,        BM_PEDAL_8TH,    2, 0},
};
/* The BLAST is shrieked and stays the song's fastest section: the alternating blast, the hammer blast and the double
 * kick three times each, the skank twice and the gallop once */
static const bm_arr_t BANK_GAZE_BLAST[] = {
    /*  1 blast: an alternating blast, low fifths left and the riff as a lead right, the keys hold the chord, the bass in eighths */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 hammer: sixteenth kicks, a snare on every eighth, the fuzz wall, the keys hold the chord, the bass held */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_PAD,     DG_HAMMER_BLAST,  GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  3 double kick: sixteenth kicks, one snare a bar, the wall an octave up, the keys on the VERSE's melody, the bass in eighths */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_MAIN,    DG_BOMB_BLAST,    GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 thirds: the alternating blast, the two guitars in thirds, the keys on the CHORUS's melody, the bass locked to the riff */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_CH,      DG_TRAD_BLAST,    GM_TWIN3,      BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  5 lead over the hammer: low fifths and the lead, the keys' two melodies (the VERSE's then the CHORUS's), the bass walks the chord */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_MAIN_CH, DG_HAMMER_BLAST,  GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  6 skank: the wall an octave up, the keys hold the chord, the bass in eighths */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_PAD,     DG_SKANK_RAW,     GM_OCT_UP,     BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  7 wall over the double kick: the fuzz wall, the keys on the BRIDGE's line, the bass walks the chord */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_BR,      DG_BOMB_BLAST,    GM_DEF,        BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  8 octave over the blast: the alternating blast, the wall an octave up, the keys hold the chord, the bass held */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  9 gallop: low fifths and the lead, the keys on the CHORUS's melody, the bass locked to the riff */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_CH,      DG_GALLOP_MEL,    GM_RHY_LEAD,   BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /* 10 thirds over the hammer: the two guitars in thirds, the keys hold the chord, the bass in eighths */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_PAD,     DG_HAMMER_BLAST,  GM_TWIN3,      BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /* 11 thirds over the double kick: the two guitars in thirds, the keys on the VERSE's melody, the bass held */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_MAIN,    DG_BOMB_BLAST,    GM_TWIN3,      BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 12 wall over the skank: the fuzz wall, the keys hold the chord, the bass walks the chord */
    {100, 46,100,100, 16, 80, RSEL_BL,   SSEL_PAD,     DG_SKANK_RAW,     GM_DEF,        BM_LYRICAL,      2, ARR_CRASH_IN},
};
/* The BREAK is sung clean and stays light, as the VERSE: eight bars of chords held a bar or two. Five beats with no
 * blast and no run of kicks, and no drum in row 4. The lead is one held note here as in the DRIFT, and has the whole
 * band under it: its three rows have a drum */
static const bm_arr_t BANK_GAZE_BREAK[] = {
    /*  1 half time: a snare on three, the fuzz wall, the keys hold the chord, the bass held */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_DEF,        BM_DRONE_LAMENT, 2, 0},
    /*  2 collapse: a kick on one and a snare on three, the wall an octave up, the keys on the BRIDGE's line, the bass walks the chord */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_BR,      DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, 0},
    /*  3 clean: the backbeat under the clean guitars, the keys hold the chord, the bass in eighths */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_PAD,     DG_POSTROCK_GAZE, GM_CLEAN_ARP,  BM_PEDAL_8TH,    2, 0},
    /*  4 clean alone: no drum, the clean guitars, the keys on the VERSE's melody, the bass held */
    { 98, 44,100,  0, 22, 80, RSEL_BK,   SSEL_MAIN,    DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 2, 0},
    /*  5 d-beat: the fuzz wall, the keys hold the chord, the bass locked to the riff */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_PAD,     DG_DBEAT_WAR,     GM_DEF,        BM_RIFF_LOCK,    2, 0},
    /*  6 clean over half time: the clean guitars, the keys on the CHORUS's melody, the bass walks the chord */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_CH,      DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_LYRICAL,      2, 0},
    /*  7 lead over the collapse: low fifths left and the riff as a lead right, the keys' two melodies, the bass in eighths */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_MAIN_CH, DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, 0},
    /*  8 octave over the backbeat: the wall an octave up, the keys hold the chord, the bass held */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_PAD,     DG_POSTROCK_GAZE, GM_OCT_UP,     BM_DRONE_LAMENT, 2, 0},
    /*  9 stabs: the drums hit with the riff's accents, the fuzz wall, the keys on the BRIDGE's line, the bass locked to the riff */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_BR,      DG_BREAK_SYNC,    GM_DEF,        BM_RIFF_LOCK,    2, 0},
    /* 10 lead over half time: low fifths and the lead, the keys on the VERSE's melody, the bass in eighths */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_MAIN,    DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_PEDAL_8TH,    2, 0},
    /* 11 lead over the d-beat: low fifths and the lead, the keys hold the chord, the bass walks the chord */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_PAD,     DG_DBEAT_WAR,     GM_RHY_LEAD,   BM_LYRICAL,      2, 0},
    /* 12 octave over the stabs: the wall an octave up, the keys on the CHORUS's melody, the bass held */
    { 98, 44,100, 92, 22, 80, RSEL_BK,   SSEL_CH,      DG_BREAK_SYNC,    GM_OCT_UP,     BM_DRONE_LAMENT, 2, 0},
};
/* The OUTRO has no singer: eight bars of held chords, as the BREAK's. Four beats, and no drum in rows 3 and 7; the
 * lead's three rows have a drum, as in the BREAK */
static const bm_arr_t BANK_GAZE_OUTRO[] = {
    /*  1 backbeat: the kick ahead of a snare on two and four, the fuzz wall, the keys hold the chord, the bass held */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_PAD,     DG_POSTROCK_GAZE, GM_DEF,        BM_DRONE_LAMENT, 2, 0},
    /*  2 octave: half time, the wall an octave up, the keys on the VERSE's melody, the bass walks the chord */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_MAIN,    DG_HALF_ANTHEM,   GM_OCT_UP,     BM_LYRICAL,      2, 0},
    /*  3 clean alone: no drum, the clean guitars, the keys on the CHORUS's melody, the bass held */
    { 96, 54, 88,  0, 34, 20, RSEL_OUT,  SSEL_CH,      DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 2, 0},
    /*  4 lead: a slow drag, low fifths left and the riff as a lead right, the keys hold the chord, the bass in eighths */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, 0},
    /*  5 clean: the backbeat under the clean guitars, the keys on the BRIDGE's line, the bass walks the chord */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_BR,      DG_POSTROCK_GAZE, GM_CLEAN_ARP,  BM_LYRICAL,      2, 0},
    /*  6 wall over half time: the fuzz wall, the keys' two melodies (the VERSE's then the CHORUS's), the bass in eighths */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_MAIN_CH, DG_HALF_ANTHEM,   GM_DEF,        BM_PEDAL_8TH,    2, 0},
    /*  7 octave alone: no drum, the wall an octave up, the keys hold the chord, the bass walks the chord */
    { 96, 54, 88,  0, 34, 20, RSEL_OUT,  SSEL_PAD,     DG_NONE,          GM_OCT_UP,     BM_LYRICAL,      2, 0},
    /*  8 octave over a d-beat: the wall an octave up, the keys on the VERSE's melody, the bass locked to the riff */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_MAIN,    DG_DBEAT_WAR,     GM_OCT_UP,     BM_RIFF_LOCK,    2, 0},
    /*  9 clean over the drag: the clean guitars, the keys hold the chord, the bass held */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_PAD,     DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_DRONE_LAMENT, 2, 0},
    /* 10 lead over the backbeat: low fifths and the lead, the keys on the CHORUS's melody, the bass in eighths */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_CH,      DG_POSTROCK_GAZE, GM_RHY_LEAD,   BM_PEDAL_8TH,    2, 0},
    /* 11 lead over half time: low fifths and the lead, the keys hold the chord, the bass walks the chord */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_PAD,     DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_LYRICAL,      2, 0},
    /* 12 wall over the d-beat: the fuzz wall, the keys on the BRIDGE's line, the bass locked to the riff */
    { 96, 54, 88, 76, 34, 20, RSEL_OUT,  SSEL_BR,      DG_DBEAT_WAR,     GM_DEF,        BM_RIFF_LOCK,    2, 0},
};
/* 4. HELLENIC (Rotting Christ / Varathron / Necromantia / Kawir — mid-tempo Phrygian Dominant march, 8-str bass, occult organ!)
 * Its shriek is the band's voice, at one level here in the three sections it sings (SUNG).
 * A row of Hellenic's is told first by its beat and by the sound of its guitars, the two loudest layers and as loud
 * as each other; then by the bass, 3 dB under them, and by the keys: their chord at a level of 60 or more is 6 to 8 dB
 * under the guitars, a line of theirs 11 or more. Where the whole band plays, the guitars have four sounds that are
 * heard apart, each in three rows of a block, and no block has a beat under the same sound twice. Three are in every
 * block: both guitars on the riff, power chords, and low fifths on the left under the riff as a lead on the right.
 * The fourth is both guitars an octave up where the riff is low (the VERSE, the BRIDGE, the BREAK) and the two
 * guitars in thirds where it is high (the CHORUS, the BLAST, the OUTRO): this voicing folds a high riff into one
 * octave, where the octave plays what both on the riff play, and on a low riff of accents and palm mutes the thirds
 * play what both on the riff play.
 * Hellenic is mid-tempo: no row has a blast with the snare on every eighth, nor a d-beat */
static const bm_arr_t BANK_HELLENIC_INTRO[] = {
    { 90, 56, 86,  0, 34,  0, RSEL_INT,  SSEL_INT,     DG_NONE,            GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, ARR_PICKUP},
};
/* The VERSE is sung over the whole band, and is a march: the three beats a song could draw for it before, the
 * double-kick march (row 1), the tom stomp (2) and the gallop (3), each under each of the four sounds */
static const bm_arr_t BANK_HELLENIC_VERSE[] = {
    /*  1 march: a double-kick march with toms, both guitars on the riff, the keys on the VERSE's melody from bar 5, the bass locked to the riff */
    {100, 42, 98,100,  8, 80, RSEL_V12,  SSEL_MAIN,    DG_HELLENIC_MARCH,  GM_DEF,        BM_RIFF_LOCK,    2, ARR_SYN_BAR5 | ARR_CRASH_IN},
    /*  2 war toms: a tom stomp with the snare on three, both guitars an octave up, the keys hold the chord, the bass held */
    {100, 60, 98,100,  8, 80, RSEL_V12,  SSEL_PAD,     DG_HELLENIC_TRIBAL, GM_OCT_UP,     BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  3 gallop: a gallop under power chords, the keys on the VERSE's melody, the bass in eighths */
    {100,100, 98,100,  8, 80, RSEL_V12,  SSEL_MAIN,    DG_GALLOP_MEL,      GM_POWER_CHUG, BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  4 lead over the march: low fifths left and the riff as a lead right, the keys on the CHORUS's melody, the bass in eighths */
    {100,100, 98,100,  8, 80, RSEL_V12,  SSEL_CH,      DG_HELLENIC_MARCH,  GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  5 chords over the war toms: power chords, the keys on the VERSE's melody, the bass locked to the riff */
    {100,100, 98,100,  8, 80, RSEL_V12,  SSEL_MAIN,    DG_HELLENIC_TRIBAL, GM_POWER_CHUG, BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  6 octave over the gallop: both guitars an octave up, the keys on the BRIDGE's line, the bass walks the chord */
    {100,100, 98,100,  8, 80, RSEL_V12,  SSEL_BR,      DG_GALLOP_MEL,      GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  7 chords over the march: power chords, the keys hold the chord, the bass held */
    {100, 60, 98,100,  8, 80, RSEL_V12,  SSEL_PAD,     DG_HELLENIC_MARCH,  GM_POWER_CHUG, BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  8 lead over the war toms: low fifths and the lead, the keys' two melodies (the VERSE's then the CHORUS's), the bass in eighths */
    {100,100, 98,100,  8, 80, RSEL_V12,  SSEL_MAIN_CH, DG_HELLENIC_TRIBAL, GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  9 riff over the gallop: both guitars on the riff, the keys on the CHORUS's melody, the bass held */
    {100,100, 98,100,  8, 80, RSEL_V12,  SSEL_CH,      DG_GALLOP_MEL,      GM_DEF,        BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 10 octave over the march: both guitars an octave up, the keys hold the chord, the bass walks the chord */
    {100, 60, 98,100,  8, 80, RSEL_V12,  SSEL_PAD,     DG_HELLENIC_MARCH,  GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 11 riff over the war toms: both guitars on the riff, the keys on the BRIDGE's line, the bass locked to the riff */
    {100,100, 98,100,  8, 80, RSEL_V12,  SSEL_BR,      DG_HELLENIC_TRIBAL, GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /* 12 lead over the gallop: low fifths and the lead, the keys hold the chord, the bass walks the chord */
    {100, 60, 98,100,  8, 80, RSEL_V12,  SSEL_PAD,     DG_GALLOP_MEL,      GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
};
/* The BRIDGE has no singer: four bars of accents and palm mutes. Six beats twice each */
static const bm_arr_t BANK_HELLENIC_BRIDGE[] = {
    /*  1 war toms: a tom stomp with the snare on three under power chords, the keys' own line, the bass locked to the riff */
    { 98, 72,100, 96, 12, 46, RSEL_BR,   SSEL_BR,      DG_HELLENIC_TRIBAL, GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  2 stabs: the drums hit with the riff's accents and stop in its rests, both guitars on the riff, the keys hold the chord, the bass locked to the riff */
    { 98, 70,100, 96, 12, 46, RSEL_BR,   SSEL_PAD,     DG_BREAK_SYNC,      GM_DEF,        BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  3 march: a double-kick march with toms, low fifths left and the riff as a lead right, the keys' own line, the bass in eighths */
    { 98,100,100, 96, 12, 46, RSEL_BR,   SSEL_BR,      DG_HELLENIC_MARCH,  GM_RHY_LEAD,   BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  4 gallop: both guitars an octave up, the keys hold the chord, the bass walks the chord */
    { 98, 80,100, 96, 12, 46, RSEL_BR,   SSEL_PAD,     DG_GALLOP_MEL,      GM_OCT_UP,     BM_LYRICAL,      1, ARR_CRASH_IN},
    /*  5 half time: a snare on three, both guitars on the riff, the keys on the CHORUS's melody, the bass held */
    { 98,100,100, 96, 12, 46, RSEL_BR,   SSEL_CH,      DG_HALF_ANTHEM,     GM_DEF,        BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /*  6 double kick: sixteenth kicks with the snare on two and four under power chords, the keys on the VERSE's melody, the bass in eighths */
    { 98,100,100, 96, 12, 46, RSEL_BR,   SSEL_MAIN,    DG_BOMB_BLAST,      GM_POWER_CHUG, BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  7 octave over the war toms: both guitars an octave up, the keys on the CHORUS's melody, the bass walks the chord */
    { 98,100,100, 96, 12, 46, RSEL_BR,   SSEL_CH,      DG_HELLENIC_TRIBAL, GM_OCT_UP,     BM_LYRICAL,      1, ARR_CRASH_IN},
    /*  8 lead over the stabs: low fifths and the lead, the keys' own line, the bass held */
    { 98,100,100, 96, 12, 46, RSEL_BR,   SSEL_BR,      DG_BREAK_SYNC,      GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /*  9 chords over the march: power chords, the keys hold the chord, the bass locked to the riff */
    { 98, 70,100, 96, 12, 46, RSEL_BR,   SSEL_PAD,     DG_HELLENIC_MARCH,  GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /* 10 riff over the gallop: both guitars on the riff, the keys on the VERSE's melody, the bass in eighths */
    { 98,100,100, 96, 12, 46, RSEL_BR,   SSEL_MAIN,    DG_GALLOP_MEL,      GM_DEF,        BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /* 11 lead over half time: low fifths and the lead, the keys hold the chord, the bass walks the chord */
    { 98, 80,100, 96, 12, 46, RSEL_BR,   SSEL_PAD,     DG_HALF_ANTHEM,     GM_RHY_LEAD,   BM_LYRICAL,      1, ARR_CRASH_IN},
    /* 12 octave over the double kick: both guitars an octave up, the keys on the CHORUS's melody, the bass held */
    { 98,100,100, 96, 12, 46, RSEL_BR,   SSEL_CH,      DG_BOMB_BLAST,      GM_OCT_UP,     BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
};
/* The CHORUS is sung over the whole band. The three beats a song could draw for it before are rows 1 (the march), 2
 * (half time) and 3 (the tom stomp); the double kick is the fourth. Each three times. No row has power chords over
 * the tom stomp: it would be dearer than the CHORUS's costliest was */
static const bm_arr_t BANK_HELLENIC_CHORUS[] = {
    /*  1 march: a double-kick march with toms, low fifths left and the riff as a lead right, the keys on the CHORUS's melody, the bass in eighths */
    {100, 70,100,100, 10, 80, RSEL_CH,   SSEL_CH,      DG_HELLENIC_MARCH,  GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 half time: a snare on three, both guitars on the riff, the keys on the CHORUS's melody, the bass walks the chord */
    {100,100,100,100, 10, 80, RSEL_CH,   SSEL_CH,      DG_HALF_ANTHEM,     GM_DEF,        BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  3 war toms: a tom stomp with the snare on three, the two guitars in thirds, the keys hold the chord, the bass held */
    {100, 70,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_HELLENIC_TRIBAL, GM_TWIN3,      BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  4 double kick: sixteenth kicks with the snare on two and four under power chords, the keys on the VERSE's melody, the bass in eighths */
    {100,100,100,100, 10, 80, RSEL_CH,   SSEL_MAIN,    DG_BOMB_BLAST,      GM_POWER_CHUG, BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  5 thirds over the march: the two guitars in thirds, the keys hold the chord, the bass locked to the riff */
    {100, 80,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_HELLENIC_MARCH,  GM_TWIN3,      BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /*  6 lead over half time: low fifths and the lead, the keys' two melodies (the VERSE's then the CHORUS's), the bass held */
    {100,100,100,100, 10, 80, RSEL_CH,   SSEL_MAIN_CH, DG_HALF_ANTHEM,     GM_RHY_LEAD,   BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /*  7 riff over the war toms: both guitars on the riff, the keys on the BRIDGE's line, the bass in eighths */
    {100,100,100,100, 10, 80, RSEL_CH,   SSEL_BR,      DG_HELLENIC_TRIBAL, GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  8 thirds over the double kick: the two guitars in thirds, the keys on the CHORUS's melody, the bass walks the chord */
    {100,100,100,100, 10, 80, RSEL_CH,   SSEL_CH,      DG_BOMB_BLAST,      GM_TWIN3,      BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  9 chords over the march: power chords, the keys on the BRIDGE's line, the bass held */
    {100,100,100,100, 10, 80, RSEL_CH,   SSEL_BR,      DG_HELLENIC_MARCH,  GM_POWER_CHUG, BM_DRONE_LAMENT, 2, ARR_CRASH_IN},
    /* 10 chords over half time: power chords, the keys hold the chord, the bass locked to the riff */
    {100, 70,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_HALF_ANTHEM,     GM_POWER_CHUG, BM_RIFF_LOCK,    2, ARR_CRASH_IN},
    /* 11 lead over the war toms: low fifths and the lead, the keys on the VERSE's melody, the bass walks the chord */
    {100,100,100,100, 10, 80, RSEL_CH,   SSEL_MAIN,    DG_HELLENIC_TRIBAL, GM_RHY_LEAD,   BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 12 riff over the double kick: both guitars on the riff, the keys hold the chord, the bass locked to the riff */
    {100, 80,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_BOMB_BLAST,      GM_DEF,        BM_RIFF_LOCK,    2, ARR_CRASH_IN},
};
/* The DRIFT has no singer and is the song's clean passage: four bars of an arpeggio written for the clean guitar,
 * which both guitars pick in every row, over the keys, the bass and a drum. The block read as electronic
 * when six of its rows had the arpeggio tremolo picked on the amp and three had the keys as loud as the guitars, and
 * then so did the clean guitar itself, which had half of DSBM's level and less of its reverb and echo: it has DSBM's
 * now (ARP_UNDER). So no row has the amp (ARR_GTR_TREM), the keys are 11 dB or more under the guitars, as in row 1 (a
 * line at a level of 80, the chord at 18), and no row has the lead (GM_RHY_LEAD), whose left guitar holds one clean
 * note a bar, a steady tone. The recorded clean guitar plays every other role the same but the octave up (GM_OCT_UP:
 * 3, 6, 9, 12). The guitars are over the rest by 5 dB in row 1; past it the bass and the drums that have a kick and a
 * snare are 4 to 5 dB under them, so that a row is told by its drum (the frame drum, half time, the march, a tom
 * stomp, a slow drag) and by its bass (held, in eighths, walking the chord): no drum is under the same bass twice,
 * nor under the octave twice. Every row has a drum: a row that names no beat draws one more number in its last bar,
 * every line the singer has after it falls elsewhere, and song 0's lines were then longer than the check of
 * Hellenic's voice lets them be */
static const bm_arr_t BANK_HELLENIC_DRIFT[] = {
    /*  1 clean: both guitars on the arpeggio, the keys' own line under them, a frame drum, the bass held */
    { 78, 80, 74, 38, 62,  0, RSEL_DR,   SSEL_BR,      DG_RITUAL,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  2 half time: half time under the arpeggio, the keys hold the chord, the bass in eighths */
    { 78, 18, 90, 50, 62,  0, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,     GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, 0},
    /*  3 octave over the march: the march, the arpeggio an octave up, the keys on the CHORUS's melody, the bass held */
    { 78, 80, 90, 56, 62,  0, RSEL_DR,   SSEL_CH,      DG_HELLENIC_MARCH,  GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /*  4 war toms: the tom stomp under the arpeggio, the keys on the VERSE's melody, the bass walks the chord */
    { 78, 80, 90, 44, 62,  0, RSEL_DR,   SSEL_MAIN,    DG_HELLENIC_TRIBAL, GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /*  5 drag: a slow drag under the arpeggio, the keys' own line, the bass in eighths */
    { 78, 80, 90, 64, 62,  0, RSEL_DR,   SSEL_BR,      DG_DOOM_DSBM,       GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, 0},
    /*  6 octave over the frame drum: the arpeggio an octave up, the keys hold the chord, the bass walks the chord */
    { 78, 18, 90, 38, 62,  0, RSEL_DR,   SSEL_PAD,     DG_RITUAL,          GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /*  7 march: the march under the arpeggio, the keys on the CHORUS's melody, the bass in eighths */
    { 78, 80, 90, 56, 62,  0, RSEL_DR,   SSEL_CH,      DG_HELLENIC_MARCH,  GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, 0},
    /*  8 half time, the bass held: half time under the arpeggio, the keys on the VERSE's melody */
    { 78, 80, 90, 50, 62,  0, RSEL_DR,   SSEL_MAIN,    DG_HALF_ANTHEM,     GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  9 octave over the war toms: the tom stomp, the arpeggio an octave up, the keys' own line, the bass held */
    { 78, 80, 90, 44, 62,  0, RSEL_DR,   SSEL_BR,      DG_HELLENIC_TRIBAL, GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /* 10 drag, the bass walking: the slow drag under the arpeggio, the keys on the CHORUS's melody, the bass walks the chord */
    { 78, 80, 90, 64, 62,  0, RSEL_DR,   SSEL_CH,      DG_DOOM_DSBM,       GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /* 11 frame drum, the bass in eighths: the arpeggio, the keys on the VERSE's melody */
    { 78, 80, 90, 38, 62,  0, RSEL_DR,   SSEL_MAIN,    DG_RITUAL,          GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, 0},
    /* 12 octave over half time: half time, the arpeggio an octave up, the keys hold the chord, the bass walks the chord */
    { 78, 18, 90, 50, 62,  0, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,     GM_OCT_UP,     BM_LYRICAL,      1, 0},
};
/* The BLAST is sung over the whole band, on the song's fastest beats: the double kick, the skank, the thrash beat and
 * the gallop, each three times */
static const bm_arr_t BANK_HELLENIC_BLAST[] = {
    /*  1 double kick: sixteenth kicks with the snare on two and four, the two guitars in thirds, the keys' two melodies (the VERSE's then the CHORUS's), the bass in eighths */
    {100, 62,100,100, 12, 80, RSEL_BL,   SSEL_MAIN_CH, DG_BOMB_BLAST,      GM_TWIN3,      BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  2 skank: a skank beat, both guitars on the riff, the keys hold the chord, the bass locked to the riff */
    {100, 70,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_SKANK_RAW,       GM_DEF,        BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  3 thrash: a thrash beat, low fifths left and the riff as a lead right, the keys on the CHORUS's melody, the bass held */
    {100,100,100,100, 12, 80, RSEL_BL,   SSEL_CH,      DG_THRASH_1ST,      GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /*  4 gallop: a gallop under power chords, the keys on the VERSE's melody, the bass walks the chord */
    {100,100,100,100, 12, 80, RSEL_BL,   SSEL_MAIN,    DG_GALLOP_MEL,      GM_POWER_CHUG, BM_LYRICAL,      1, ARR_CRASH_IN},
    /*  5 riff over the double kick: both guitars on the riff, the keys on the BRIDGE's line, the bass held */
    {100,100,100,100, 12, 80, RSEL_BL,   SSEL_BR,      DG_BOMB_BLAST,      GM_DEF,        BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /*  6 lead over the skank: low fifths and the lead, the keys' two melodies, the bass in eighths */
    {100,100,100,100, 12, 80, RSEL_BL,   SSEL_MAIN_CH, DG_SKANK_RAW,       GM_RHY_LEAD,   BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  7 chords over the thrash beat: power chords, the keys hold the chord, the bass locked to the riff */
    {100, 80,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_THRASH_1ST,      GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_CRASH_IN},
    /*  8 thirds over the gallop: the two guitars in thirds, the keys on the CHORUS's melody, the bass in eighths */
    {100,100,100,100, 12, 80, RSEL_BL,   SSEL_CH,      DG_GALLOP_MEL,      GM_TWIN3,      BM_PEDAL_8TH,    1, ARR_CRASH_IN},
    /*  9 chords over the double kick: power chords, the keys hold the chord, the bass walks the chord */
    {100, 70,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_BOMB_BLAST,      GM_POWER_CHUG, BM_LYRICAL,      1, ARR_CRASH_IN},
    /* 10 thirds over the skank: the two guitars in thirds, the keys on the VERSE's melody, the bass held */
    {100,100,100,100, 12, 80, RSEL_BL,   SSEL_MAIN,    DG_SKANK_RAW,       GM_TWIN3,      BM_DRONE_LAMENT, 1, ARR_CRASH_IN},
    /* 11 riff over the thrash beat: both guitars on the riff, the keys on the CHORUS's melody, the bass walks the chord */
    {100,100,100,100, 12, 80, RSEL_BL,   SSEL_CH,      DG_THRASH_1ST,      GM_DEF,        BM_LYRICAL,      1, ARR_CRASH_IN},
    /* 12 lead over the gallop: low fifths and the lead, the keys on the BRIDGE's line, the bass locked to the riff */
    {100,100,100,100, 12, 80, RSEL_BL,   SSEL_BR,      DG_GALLOP_MEL,      GM_RHY_LEAD,   BM_RIFF_LOCK,    1, ARR_CRASH_IN},
};
/* The BREAK has no singer: four bars of slams and rests, under four slow beats three times each: the riff's stabs,
 * the collapse (the doom beat as a BREAK has it), the tom stomp and half time */
static const bm_arr_t BANK_HELLENIC_BREAK[] = {
    /*  1 stabs: the drums hit with the riff's accents and stop in its rests, power chords, the keys' own line, the bass locked to the riff */
    {100, 64,100, 96, 18, 42, RSEL_BK,   SSEL_BR,      DG_BREAK_SYNC,      GM_POWER_CHUG, BM_RIFF_LOCK,    1, 0},
    /*  2 collapse: a kick on one and a snare on three, both guitars an octave up, the keys hold the chord, the bass held */
    {100, 70,100, 96, 18, 42, RSEL_BK,   SSEL_PAD,     DG_DOOM_DSBM,       GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /*  3 war toms: a tom stomp with the snare on three, low fifths left and the riff as a lead right, the keys' own line, the bass in eighths */
    {100,100,100, 96, 18, 42, RSEL_BK,   SSEL_BR,      DG_HELLENIC_TRIBAL, GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /*  4 half time: a snare on three under power chords, the keys on the VERSE's melody, the bass locked to the riff */
    {100,100,100, 96, 18, 42, RSEL_BK,   SSEL_MAIN,    DG_HALF_ANTHEM,     GM_POWER_CHUG, BM_RIFF_LOCK,    1, 0},
    /*  5 riff over the stabs: both guitars on the riff, the keys on the CHORUS's melody, the bass held */
    {100,100,100, 96, 18, 42, RSEL_BK,   SSEL_CH,      DG_BREAK_SYNC,      GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  6 chords over the collapse: power chords, the keys on the CHORUS's melody, the bass walks the chord */
    {100,100,100, 96, 18, 42, RSEL_BK,   SSEL_CH,      DG_DOOM_DSBM,       GM_POWER_CHUG, BM_LYRICAL,      1, 0},
    /*  7 octave over the war toms: both guitars an octave up, the keys hold the chord, the bass walks the chord */
    {100, 80,100, 96, 18, 42, RSEL_BK,   SSEL_PAD,     DG_HELLENIC_TRIBAL, GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /*  8 lead over half time: low fifths and the lead, the keys on the VERSE's melody, the bass held */
    {100,100,100, 96, 18, 42, RSEL_BK,   SSEL_MAIN,    DG_HALF_ANTHEM,     GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, 0},
    /*  9 lead over the stabs: low fifths and the lead, the keys hold the chord, the bass in eighths */
    {100, 70,100, 96, 18, 42, RSEL_BK,   SSEL_PAD,     DG_BREAK_SYNC,      GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /* 10 riff over the collapse: both guitars on the riff, the keys' own line, the bass walks the chord */
    {100,100,100, 96, 18, 42, RSEL_BK,   SSEL_BR,      DG_DOOM_DSBM,       GM_DEF,        BM_LYRICAL,      1, 0},
    /* 11 riff over the war toms: both guitars on the riff, the keys on the VERSE's melody, the bass locked to the riff */
    {100,100,100, 96, 18, 42, RSEL_BK,   SSEL_MAIN,    DG_HELLENIC_TRIBAL, GM_DEF,        BM_RIFF_LOCK,    1, 0},
    /* 12 octave over half time: both guitars an octave up, the keys on the CHORUS's melody, the bass in eighths */
    {100,100,100, 96, 18, 42, RSEL_BK,   SSEL_CH,      DG_HALF_ANTHEM,     GM_OCT_UP,     BM_PEDAL_8TH,    1, 0},
};
/* The OUTRO has no singer and the drums low: four bars of held notes. Five beats twice each and no drum in rows 6 and
 * 12. The lead and the thirds are one held note a guitar here, a steady tone where no band plays over it (a pitch in
 * 0.97 to 0.99 of the frames, -24 dB between the harmonics): their six rows have a kick and a snare, and the rows
 * with no drum or with the frame drum have both guitars on the riff or power chords. No row has power chords over the
 * tom stomp or half time: it would be the preset's costliest section */
static const bm_arr_t BANK_HELLENIC_OUTRO[] = {
    /*  1 war toms: a tom stomp low, low fifths left and the riff as a lead right, the keys on the CHORUS's melody, the bass held */
    { 86, 78, 86, 68, 46, 20, RSEL_OUT,  SSEL_CH,      DG_HELLENIC_TRIBAL, GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, 0},
    /*  2 half time: half time low, the two guitars in thirds, the keys hold the chord, the bass walks the chord */
    { 86, 70, 86, 68, 46, 20, RSEL_OUT,  SSEL_PAD,     DG_HALF_ANTHEM,     GM_TWIN3,      BM_LYRICAL,      1, 0},
    /*  3 march: a double-kick march low under power chords, the keys on the CHORUS's melody, the bass in eighths */
    { 86,100, 86, 68, 46, 20, RSEL_OUT,  SSEL_CH,      DG_HELLENIC_MARCH,  GM_POWER_CHUG, BM_PEDAL_8TH,    1, 0},
    /*  4 ritual: a frame drum, both guitars on the riff, the keys on the VERSE's melody, the bass held */
    { 86,100, 86, 68, 46, 20, RSEL_OUT,  SSEL_MAIN,    DG_RITUAL,          GM_DEF,        BM_DRONE_LAMENT, 1, 0},
    /*  5 drag: a slow drag low, low fifths and the lead, the keys hold the chord, the bass in eighths */
    { 86, 70, 86, 68, 46, 20, RSEL_OUT,  SSEL_PAD,     DG_DOOM_DSBM,       GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /*  6 chords alone: no drum, power chords, the keys on the BRIDGE's line, the bass held */
    { 86,100, 86,  0, 46, 20, RSEL_OUT,  SSEL_BR,      DG_NONE,            GM_POWER_CHUG, BM_DRONE_LAMENT, 1, 0},
    /*  7 riff over the war toms: both guitars on the riff, the keys hold the chord, the bass walks the chord */
    { 86, 80, 86, 68, 46, 20, RSEL_OUT,  SSEL_PAD,     DG_HELLENIC_TRIBAL, GM_DEF,        BM_LYRICAL,      1, 0},
    /*  8 lead over half time: low fifths and the lead, the keys on the VERSE's melody, the bass locked to the riff */
    { 86,100, 86, 68, 46, 20, RSEL_OUT,  SSEL_MAIN,    DG_HALF_ANTHEM,     GM_RHY_LEAD,   BM_RIFF_LOCK,    1, 0},
    /*  9 thirds over the march: the two guitars in thirds, the keys on the BRIDGE's line, the bass locked to the riff */
    { 86,100, 86, 68, 46, 20, RSEL_OUT,  SSEL_BR,      DG_HELLENIC_MARCH,  GM_TWIN3,      BM_RIFF_LOCK,    1, 0},
    /* 10 chords over the frame drum: power chords, the keys on the CHORUS's melody, the bass walks the chord */
    { 86,100, 86, 68, 46, 20, RSEL_OUT,  SSEL_CH,      DG_RITUAL,          GM_POWER_CHUG, BM_LYRICAL,      1, 0},
    /* 11 thirds over the drag: the two guitars in thirds, the keys on the VERSE's melody, the bass locked to the riff */
    { 86,100, 86, 68, 46, 20, RSEL_OUT,  SSEL_MAIN,    DG_DOOM_DSBM,       GM_TWIN3,      BM_RIFF_LOCK,    1, 0},
    /* 12 riff alone: no drum, both guitars on the riff, the keys on the CHORUS's melody, the bass in eighths */
    { 86,100, 86,  0, 46, 20, RSEL_OUT,  SSEL_CH,      DG_NONE,            GM_DEF,        BM_PEDAL_8TH,    1, 0},
};
/* 5. DSBM (Lifelover / Thy Light / Nocturnal Depression / Austere — one riff a VERSE over a punk d-beat,
 * a half-time drag in BRIDGE and DRIFT, clean arpeggios as whole sections, and a blast only where a song has one.
 * Its BREAK chugs in the preset's own voicing: when it was written, before the piano was in front, GM_POWER_CHUG's
 * voicing left each bar's second half 1.5 dB under the VERSE at 120 BPM. Its shriek is the band's voice: at one
 * level here in every section the band plays, but the OUTRO; which of them it sings is in bar_start()).
 * What a row is told by. The piano is the loudest layer of every section, 2 to 5 dB over the guitars, and a section
 * without it is 3 to 5 dB under: every row has its two hands. Its right hand is in halves, as Density has it, in
 * quarters (ARR_SYN_X2) or in eighths (ARR_SYN_X4), and the added notes are struck softer; or in halves an octave
 * down (ARR_SYN_LOW), in the sung sections, where an octave up would be in the voice's band. Every row has the
 * piano at its block's first level, which the checks of a passage read: at that level it is 1 dB louder where the
 * hand adds notes and 0.5 dB louder where it is an octave down. Where the whole band plays, the guitars have four
 * sounds that are heard apart: both on the riff, low fifths left under the riff as a lead right, the right guitar
 * an octave up (GM_OCT_UP: gtr_set_strings()), and power chords. No row has the amp's two guitars in thirds, nor
 * both of them an octave up: each guitar alone is then one steady tone with no chord under it (a pitch in 0.97 to
 * 0.99 of the frames, -23 to -28 dB between the harmonics), and nothing in DSBM may sound like a synthesizer. Past
 * the INTRO the recorded clean guitar is in the DRIFT and the OUTRO alone, whose riff is written for it, and there
 * a row that names the octave has both guitars up. The beats are the few that fit DSBM: no snare on
 * two and four in any row, the VERSE and the CHORUS on the d-beat, the BRIDGE and the DRIFT in half time, the blast
 * in the BLAST and nowhere else. The bass is 12 dB under the guitars and tells no row apart, nor would a beat's
 * cymbals (the drums with no ride and a crash on one and three are within 0.5 dB of the drums under the ride in
 * every third of an octave) */
static const bm_arr_t BANK_DSBM_INTRO[] = {
    { 88, 60, 70,  0, 30,  0, RSEL_INT,  SSEL_PAD,     DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
};
/* The VERSE is sung: one riff, three times, on the d-beat in every row (the kick on one and before and after the
 * second snare, the snare on each offbeat, the ride in quarters). Three guitar sounds under the right hand's four
 * ways: each of the twelve once. No row has power chords: with them a held key has 2 to 3 times the band's power at
 * its pitch where the check asks for ten, as in Cradle's VERSE */
static const bm_arr_t BANK_DSBM_VERSE[] = {
    /*  1 riff over the d-beat, halves: the d-beat, both guitars on the riff, the piano's right hand in halves, the bass in eighths */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 lead over the d-beat, quarters: the d-beat, low fifths left and the riff as a lead right, the piano's right hand in quarters, the bass in eighths */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X2},
    /*  3 octave over the d-beat, halves an octave down: the d-beat, the riff on the left and an octave up on the right, the piano's right hand in halves an octave down, the bass walks the chord */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_LOW},
    /*  4 riff over the d-beat, eighths: the d-beat, both guitars on the riff, the piano's right hand in eighths, the bass in eighths */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X4},
    /*  5 lead over the d-beat, halves: the d-beat, low fifths left and the riff as a lead right, the piano's right hand in halves, the bass in eighths */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  6 octave over the d-beat, quarters: the d-beat, the riff on the left and an octave up on the right, the piano's right hand in quarters, the bass walks the chord */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_X2},
    /*  7 riff over the d-beat, halves an octave down: the d-beat, both guitars on the riff, the piano's right hand in halves an octave down, the bass in eighths */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_LOW},
    /*  8 lead over the d-beat, eighths: the d-beat, low fifths left and the riff as a lead right, the piano's right hand in eighths, the bass in eighths */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X4},
    /*  9 octave over the d-beat, halves: the d-beat, the riff on the left and an octave up on the right, the piano's right hand in halves, the bass walks the chord */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 10 riff over the d-beat, quarters: the d-beat, both guitars on the riff, the piano's right hand in quarters, the bass in eighths */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X2},
    /* 11 lead over the d-beat, halves an octave down: the d-beat, low fifths left and the riff as a lead right, the piano's right hand in halves an octave down, the bass in eighths */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_LOW},
    /* 12 octave over the d-beat, eighths: the d-beat, the riff on the left and an octave up on the right, the piano's right hand in eighths, the bass walks the chord */
    {100, 44, 96,100, 10, 80, RSEL_V1,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_X4},
};
/* The BRIDGE has no singer: four bars of held notes in half time. Every row has the snare on three alone: the drag
 * (the kick on one and before the snare, the ride in quarters) or half time (a busier kick, the ride in eighths).
 * Power chords are over the drag alone: over half time they cost more than DSBM's costliest section did */
static const bm_arr_t BANK_DSBM_BRIDGE[] = {
    /*  1 lead over the drag, halves: the drag, low fifths left and the riff as a lead right, the piano's right hand in halves, the bass held */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, 0},
    /*  2 riff over half time, quarters: half time, both guitars on the riff, the piano's right hand in quarters, the bass walks the chord */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_DEF,        BM_LYRICAL,      1, ARR_SYN_X2},
    /*  3 octave over the drag, eighths: the drag, the riff on the left and an octave up on the right, the piano's right hand in eighths, the bass in eighths */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_PEDAL_8TH,    1, ARR_SYN_X4},
    /*  4 chords over the drag, halves: the drag, power chords, the piano's right hand in halves, the bass locked to the riff */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_POWER_CHUG, BM_RIFF_LOCK,    1, 0},
    /*  5 lead over half time, eighths: half time, low fifths left and the riff as a lead right, the piano's right hand in eighths, the bass held */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, ARR_SYN_X4},
    /*  6 riff over the drag, halves: the drag, both guitars on the riff, the piano's right hand in halves, the bass walks the chord */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_LYRICAL,      1, 0},
    /*  7 octave over half time, quarters: half time, the riff on the left and an octave up on the right, the piano's right hand in quarters, the bass in eighths */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_PEDAL_8TH,    1, ARR_SYN_X2},
    /*  8 chords over the drag, eighths: the drag, power chords, the piano's right hand in eighths, the bass locked to the riff */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_SYN_X4},
    /*  9 lead over the drag, quarters: the drag, low fifths left and the riff as a lead right, the piano's right hand in quarters, the bass held */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_DRONE_LAMENT, 1, ARR_SYN_X2},
    /* 10 riff over half time, eighths: half time, both guitars on the riff, the piano's right hand in eighths, the bass walks the chord */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_DEF,        BM_LYRICAL,      1, ARR_SYN_X4},
    /* 11 octave over half time, halves: half time, the riff on the left and an octave up on the right, the piano's right hand in halves, the bass in eighths */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_PEDAL_8TH,    1, 0},
    /* 12 chords over the drag, quarters: the drag, power chords, the piano's right hand in quarters, the bass locked to the riff */
    { 96, 60, 94, 94, 14, 80, RSEL_BR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_SYN_X2},
};
/* The CHORUS is sung, over a slow tremolo line, on the d-beat in every row (the ride in eighths). Three guitar
 * sounds under the right hand's four ways: each of the twelve once. No row has power chords: under this beat they
 * cost more than DSBM's costliest section did */
static const bm_arr_t BANK_DSBM_CHORUS[] = {
    /*  1 lead over the d-beat, halves: the d-beat, low fifths left and the riff as a lead right, the piano's right hand in halves, the bass in eighths */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 octave over the d-beat, quarters: the d-beat, the riff on the left and an octave up on the right, the piano's right hand in quarters, the bass walks the chord */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_X2},
    /*  3 riff over the d-beat, halves an octave down: the d-beat, both guitars on the riff, the piano's right hand in halves an octave down, the bass in eighths */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_LOW},
    /*  4 lead over the d-beat, eighths: the d-beat, low fifths left and the riff as a lead right, the piano's right hand in eighths, the bass in eighths */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X4},
    /*  5 octave over the d-beat, halves: the d-beat, the riff on the left and an octave up on the right, the piano's right hand in halves, the bass walks the chord */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /*  6 riff over the d-beat, quarters: the d-beat, both guitars on the riff, the piano's right hand in quarters, the bass in eighths */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X2},
    /*  7 lead over the d-beat, halves an octave down: the d-beat, low fifths left and the riff as a lead right, the piano's right hand in halves an octave down, the bass in eighths */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_LOW},
    /*  8 octave over the d-beat, eighths: the d-beat, the riff on the left and an octave up on the right, the piano's right hand in eighths, the bass walks the chord */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_X4},
    /*  9 riff over the d-beat, halves: the d-beat, both guitars on the riff, the piano's right hand in halves, the bass in eighths */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /* 10 lead over the d-beat, quarters: the d-beat, low fifths left and the riff as a lead right, the piano's right hand in quarters, the bass in eighths */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X2},
    /* 11 octave over the d-beat, halves an octave down: the d-beat, the riff on the left and an octave up on the right, the piano's right hand in halves an octave down, the bass walks the chord */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_LOW},
    /* 12 riff over the d-beat, eighths: the d-beat, both guitars on the riff, the piano's right hand in eighths, the bass in eighths */
    {100, 58,100,100, 10, 80, RSEL_CH,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X4},
};
/* The DRIFT has no singer and is the song's clean passage: four bars of an arpeggio written for the clean guitar,
 * which every guitar role plays on the recorded clean guitar, and plays the same but an octave up (GM_OCT_UP: both
 * guitars here). It is loud and wet: every row has it at the first row's level. Two beats
 * with the snare on three alone (the drag, half time), the arpeggio in two octaves and the right hand at three
 * rates: each of the twelve once. No row has the lead, whose left guitar holds one clean note a bar, a steady tone */
static const bm_arr_t BANK_DSBM_DRIFT[] = {
    /*  1 arpeggio over the drag, halves: the drag, both guitars on the arpeggio, the piano's right hand in halves, the bass walks the chord */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /*  2 octave over half time, quarters: half time, the arpeggio an octave up, the piano's right hand in quarters, the bass held */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_DRONE_LAMENT, 1, ARR_SYN_X2},
    /*  3 arpeggio over the drag, eighths: the drag, both guitars on the arpeggio, the piano's right hand in eighths, the bass walks the chord */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, ARR_SYN_X4},
    /*  4 octave over half time, halves: half time, the arpeggio an octave up, the piano's right hand in halves, the bass held */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_DRONE_LAMENT, 1, 0},
    /*  5 arpeggio over half time, quarters: half time, both guitars on the arpeggio, the piano's right hand in quarters, the bass held */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, ARR_SYN_X2},
    /*  6 octave over the drag, eighths: the drag, the arpeggio an octave up, the piano's right hand in eighths, the bass walks the chord */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      1, ARR_SYN_X4},
    /*  7 arpeggio over half time, halves: half time, both guitars on the arpeggio, the piano's right hand in halves, the bass held */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  8 octave over the drag, quarters: the drag, the arpeggio an octave up, the piano's right hand in quarters, the bass walks the chord */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      1, ARR_SYN_X2},
    /*  9 arpeggio over half time, eighths: half time, both guitars on the arpeggio, the piano's right hand in eighths, the bass held */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, ARR_SYN_X4},
    /* 10 octave over the drag, halves: the drag, the arpeggio an octave up, the piano's right hand in halves, the bass walks the chord */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /* 11 arpeggio over the drag, quarters: the drag, both guitars on the arpeggio, the piano's right hand in quarters, the bass walks the chord */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, ARR_SYN_X2},
    /* 12 octave over half time, eighths: half time, the arpeggio an octave up, the piano's right hand in eighths, the bass held */
    { 88, 78, 84, 86, 24, 80, RSEL_DR,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_DRONE_LAMENT, 1, ARR_SYN_X4},
};
/* The BLAST is sung, and is the one place a DSBM song has a blast: every row has it. Three guitar sounds under the
 * right hand's four ways: each of the twelve once. No row has the hammer blast nor power chords: each costs 3 % more
 * than DSBM's costliest section did, this BLAST by its first row. The six rows whose right hand adds notes cost
 * 0.5 % more than it did (2, 4, 6, 8, 10 and 12) */
static const bm_arr_t BANK_DSBM_BLAST[] = {
    /*  1 riff over the blast, halves: the blast, both guitars on the riff, the piano's right hand in halves, the bass in eighths */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  2 lead over the blast, quarters: the blast, low fifths left and the riff as a lead right, the piano's right hand in quarters, the bass in eighths */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X2},
    /*  3 octave over the blast, halves an octave down: the blast, the riff on the left and an octave up on the right, the piano's right hand in halves an octave down, the bass walks the chord */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_LOW},
    /*  4 riff over the blast, eighths: the blast, both guitars on the riff, the piano's right hand in eighths, the bass in eighths */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X4},
    /*  5 lead over the blast, halves: the blast, low fifths left and the riff as a lead right, the piano's right hand in halves, the bass in eighths */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN},
    /*  6 octave over the blast, quarters: the blast, the riff on the left and an octave up on the right, the piano's right hand in quarters, the bass walks the chord */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_X2},
    /*  7 riff over the blast, halves an octave down: the blast, both guitars on the riff, the piano's right hand in halves an octave down, the bass in eighths */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_LOW},
    /*  8 lead over the blast, eighths: the blast, low fifths left and the riff as a lead right, the piano's right hand in eighths, the bass in eighths */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X4},
    /*  9 octave over the blast, halves: the blast, the riff on the left and an octave up on the right, the piano's right hand in halves, the bass walks the chord */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN},
    /* 10 riff over the blast, quarters: the blast, both guitars on the riff, the piano's right hand in quarters, the bass in eighths */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_DEF,        BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_X2},
    /* 11 lead over the blast, halves an octave down: the blast, low fifths left and the riff as a lead right, the piano's right hand in halves an octave down, the bass in eighths */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_RHY_LEAD,   BM_PEDAL_8TH,    2, ARR_CRASH_IN | ARR_SYN_LOW},
    /* 12 octave over the blast, eighths: the blast, the riff on the left and an octave up on the right, the piano's right hand in eighths, the bass walks the chord */
    {100, 50,100,100, 12, 80, RSEL_BL,   SSEL_PAD,     DG_TRAD_BLAST,    GM_OCT_UP,     BM_LYRICAL,      2, ARR_CRASH_IN | ARR_SYN_X4},
};
/* The BREAK has no singer: four bars of chugs, a held bII and half-step stabs. Three slow beats: the collapse (a
 * kick on one, the snare on three, a slow ride), the drums with the riff's strokes (a kick with each, the snare on
 * three, a crash on one and three) and half time. Three guitar sounds: both on the riff, low fifths under the riff
 * as a lead, and power chords, over the collapse alone: over the other two they cost more than DSBM's costliest
 * section did */
static const bm_arr_t BANK_DSBM_BREAK[] = {
    /*  1 riff over the collapse, halves: the collapse, both guitars on the riff, the piano's right hand in halves, the bass locked to the riff */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_DOOM_DSBM,     GM_DEF,        BM_RIFF_LOCK,    1, 0},
    /*  2 lead over the strokes, quarters: the drums with the riff's strokes, low fifths left and the riff as a lead right, the piano's right hand in quarters, the bass in eighths */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_BREAK_SYNC,    GM_RHY_LEAD,   BM_PEDAL_8TH,    1, ARR_SYN_X2},
    /*  3 chords over the collapse, eighths: the collapse, power chords, the piano's right hand in eighths, the bass locked to the riff */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_DOOM_DSBM,     GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_SYN_X4},
    /*  4 riff over half time, quarters: half time, both guitars on the riff, the piano's right hand in quarters, the bass locked to the riff */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_DEF,        BM_RIFF_LOCK,    1, ARR_SYN_X2},
    /*  5 lead over the collapse, eighths: the collapse, low fifths left and the riff as a lead right, the piano's right hand in eighths, the bass in eighths */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_DOOM_DSBM,     GM_RHY_LEAD,   BM_PEDAL_8TH,    1, ARR_SYN_X4},
    /*  6 riff over the strokes, eighths: the drums with the riff's strokes, both guitars on the riff, the piano's right hand in eighths, the bass locked to the riff */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_BREAK_SYNC,    GM_DEF,        BM_RIFF_LOCK,    1, ARR_SYN_X4},
    /*  7 chords over the collapse, halves: the collapse, power chords, the piano's right hand in halves, the bass locked to the riff */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_DOOM_DSBM,     GM_POWER_CHUG, BM_RIFF_LOCK,    1, 0},
    /*  8 lead over half time, halves: half time, low fifths left and the riff as a lead right, the piano's right hand in halves, the bass in eighths */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /*  9 riff over the strokes, halves: the drums with the riff's strokes, both guitars on the riff, the piano's right hand in halves, the bass locked to the riff */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_BREAK_SYNC,    GM_DEF,        BM_RIFF_LOCK,    1, 0},
    /* 10 chords over the collapse, quarters: the collapse, power chords, the piano's right hand in quarters, the bass locked to the riff */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_DOOM_DSBM,     GM_POWER_CHUG, BM_RIFF_LOCK,    1, ARR_SYN_X2},
    /* 11 lead over the strokes, halves: the drums with the riff's strokes, low fifths left and the riff as a lead right, the piano's right hand in halves, the bass in eighths */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_BREAK_SYNC,    GM_RHY_LEAD,   BM_PEDAL_8TH,    1, 0},
    /* 12 riff over half time, eighths: half time, both guitars on the riff, the piano's right hand in eighths, the bass locked to the riff */
    { 98, 40,100, 94, 12, 80, RSEL_BK,   SSEL_PAD,     DG_HALF_ANTHEM,   GM_DEF,        BM_RIFF_LOCK,    1, ARR_SYN_X4},
};
/* The OUTRO has no singer: four bars of the clean arpeggio under the piano, as the DRIFT's. No drum (rows 1, 5, 6
 * and 8), the drag or half time, both low; the arpeggio as it is or an octave up; the right hand at three rates */
static const bm_arr_t BANK_DSBM_OUTRO[] = {
    /*  1 arpeggio with no drum, halves: no drum, both guitars on the arpeggio, the piano's right hand in halves, the bass held */
    { 84, 80, 74,  0, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, 0},
    /*  2 octave over the drag, quarters: the drag, the arpeggio an octave up, the piano's right hand in quarters, the bass walks the chord */
    { 84, 80, 74, 60, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      1, ARR_SYN_X2},
    /*  3 arpeggio over half time, eighths: half time, both guitars on the arpeggio, the piano's right hand in eighths, the bass in eighths */
    { 84, 80, 74, 60, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, ARR_SYN_X4},
    /*  4 octave over half time, halves: half time, the arpeggio an octave up, the piano's right hand in halves, the bass in eighths */
    { 84, 80, 74, 60, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_PEDAL_8TH,    1, 0},
    /*  5 arpeggio with no drum, quarters: no drum, both guitars on the arpeggio, the piano's right hand in quarters, the bass held */
    { 84, 80, 74,  0, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_NONE,          GM_CLEAN_ARP,  BM_DRONE_LAMENT, 1, ARR_SYN_X2},
    /*  6 octave with no drum, eighths: no drum, the arpeggio an octave up, the piano's right hand in eighths, the bass held */
    { 84, 80, 74,  0, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_NONE,          GM_OCT_UP,     BM_DRONE_LAMENT, 1, ARR_SYN_X4},
    /*  7 arpeggio over the drag, halves: the drag, both guitars on the arpeggio, the piano's right hand in halves, the bass walks the chord */
    { 84, 80, 74, 60, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, 0},
    /*  8 octave with no drum, quarters: no drum, the arpeggio an octave up, the piano's right hand in quarters, the bass held */
    { 84, 80, 74,  0, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_NONE,          GM_OCT_UP,     BM_DRONE_LAMENT, 1, ARR_SYN_X2},
    /*  9 arpeggio over the drag, eighths: the drag, both guitars on the arpeggio, the piano's right hand in eighths, the bass walks the chord */
    { 84, 80, 74, 60, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_DOOM_DSBM,     GM_CLEAN_ARP,  BM_LYRICAL,      1, ARR_SYN_X4},
    /* 10 octave over the drag, halves: the drag, the arpeggio an octave up, the piano's right hand in halves, the bass walks the chord */
    { 84, 80, 74, 60, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_DOOM_DSBM,     GM_OCT_UP,     BM_LYRICAL,      1, 0},
    /* 11 arpeggio over half time, quarters: half time, both guitars on the arpeggio, the piano's right hand in quarters, the bass in eighths */
    { 84, 80, 74, 60, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_HALF_ANTHEM,   GM_CLEAN_ARP,  BM_PEDAL_8TH,    1, ARR_SYN_X2},
    /* 12 octave over half time, eighths: half time, the arpeggio an octave up, the piano's right hand in eighths, the bass in eighths */
    { 84, 80, 74, 60, 34, 16, RSEL_OUT,  SSEL_PAD,     DG_HALF_ANTHEM,   GM_OCT_UP,     BM_PEDAL_8TH,    1, ARR_SYN_X4},
};
#define BLOCK(rows) {rows, (uint8_t)(sizeof rows / sizeof rows[0])}
#define BLOCKS(p) {BLOCK(BANK_##p##_INTRO), BLOCK(BANK_##p##_VERSE), BLOCK(BANK_##p##_BRIDGE), BLOCK(BANK_##p##_CHORUS), \
                   BLOCK(BANK_##p##_DRIFT), BLOCK(BANK_##p##_BLAST), BLOCK(BANK_##p##_BREAK), BLOCK(BANK_##p##_OUTRO)}
/* a preset's blocks, in the order of the sections' numbers; n: the rows a block has */
static const struct {
    const bm_arr_t *row;
    uint8_t n;
} ARR[EN_NSUBGENRES][SEC_BUILDUP] = {BLOCKS(RAW), BLOCKS(COSMIC), BLOCKS(CRADLE), BLOCKS(GAZE), BLOCKS(HELLENIC), BLOCKS(DSBM)};

/* ------------------------------------------- the detour: a buildup, then a breakdown --- */
/* A tap of SEL takes the song, at the next bar line, out of its section into a buildup, then into a breakdown,
 * then on to its next VERSE, from that VERSE's first bar. Each of the two plays a pattern: a section's row of the
 * arrangement with a riff, a synth line and drum bars of its own, four bars long and repeated. A tap
 * draws one buildup and one breakdown among the twelve of each its preset has.
 * To add a pattern: a row in DET_BANK under its kind, after its preset's others, with a bit in `subs` for each
 * preset that draws it. `sh tests/run_tests.sh` then runs the engine tests with its number chosen (en_test_arr), and
 * holds it apart from the others of its kind and to the level of the preset's first four */
typedef struct {
    uint8_t subs;              /* bit s: preset s draws this pattern */
    uint8_t kit;               /* the drum kit, when arr.dgroove is DG_WRITTEN */
    uint16_t tom_steps;        /* and the steps of every bar where the snare's hits are toms, high to low over a half bar */
    bm_arr_t arr;              /* rsel is not read: the riff is gtr, and with ssel under SSEL_INT the synth holds chords only */
    const bm_phrase_t *gtr, *syn; /* 0: none. The chords are gtr's bar_deg, or syn's without it, or the root */
    uint16_t drm[4][EN_NDRUM]; /* each bar's kick, snare, ride and crash, when arr.dgroove is DG_WRITTEN */
} bm_det_t;
static const uint8_t DET_BARS[2] = {4, 8};
#define DET_N 72 /* rows of a kind, at most: twelve for each preset */
#define T(d) EV(ART_TREM, d)
#define S(d) EV(ART_SUST, d)
#define P(d) EV(ART_PM, d)
#define A(d) EV(ART_ACC, d)
#define C(d) EV(ART_CHROM, d)
#define R(d) EV(ART_ARP, d)
/* tremolo eighths that climb the scale over the root, and the line that climbs with them; the last beat a stop */
static const bm_phrase_t DET_CLIMB = {{0, 0, 0, 0}, 0, {
    {T(0), __, T(0), __, T(0), __, T(0), __, T(0), __, T(0), __, T(0), __, T(0), __},
    {T(2), __, T(2), __, T(2), __, T(2), __, T(2), __, T(2), __, T(2), __, T(2), __},
    {T(4), __, T(4), __, T(4), __, T(4), __, T(4), __, T(4), __, T(4), __, T(4), __},
    {T(5), __, T(5), __, T(6), __, T(6), __, T(7), __, T(7), __, XX, XX, XX, XX}}};
static const bm_phrase_t DET_CLIMB_LINE = {{0, 0, 0, 0}, 0, {
    {S(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(2), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(4), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(5), __, __, __, S(6), __, __, __, S(7), __, __, __, XX, XX, XX, XX}}};
/* half time: accents and palm-muted chugs on the low root, a tritone and a chromatic way back down to it */
static const bm_phrase_t DET_CHUG = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, P(0), P(0), __, P(0), P(0), A(0), __, __, P(0), P(0), __, P(0), P(0)},
    {A(0), __, __, P(0), P(0), __, P(0), P(0), C(6), __, __, __, C(1), __, __, __},
    {A(0), __, __, P(0), P(0), __, P(0), P(0), A(0), __, __, P(0), P(0), __, P(0), P(0)},
    {A(0), __, P(0), P(0), P(0), P(0), P(0), P(0), C(3), __, C(2), __, C(1), __, XX, XX}}};

/* Raw's and Cradle's own: four buildups and four breakdowns each, told apart by their drums and by their riff.
 * A guitar voice folds a note into its octave and a half, so a line is written where it climbs at the preset's
 * own root: Raw's tremolo from its key note at 7, Cradle's twin thirds from 7 too, the chugs from 0 */
/* Raw, hits: power chords struck once a bar, twice, four times, then in eighths up the semitones */
static const bm_phrase_t DET_HITS = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(0), __, __, __, __, __, __, __, A(0), __, __, __, __, __, __, __},
    {A(0), __, __, __, A(0), __, __, __, C(1), __, __, __, C(1), __, __, __},
    {C(2), __, C(2), __, C(3), __, C(3), __, C(4), __, C(5), __, XX, XX, XX, XX}}};
/* Raw, toll: a ringing arpeggio of the minor chord with its sixth, in quarters, over a kick roll */
static const bm_phrase_t DET_TOLL = {{0, 0, 0, 0}, 0, {
    {S(7), __, __, __, S(11), __, __, __, S(12), __, __, __, S(11), __, __, __},
    {S(7), __, __, __, S(11), __, __, __, S(12), __, __, __, S(11), __, __, __},
    {S(9), __, __, __, S(11), __, __, __, S(13), __, __, __, S(12), __, __, __},
    {S(9), __, S(11), __, S(12), __, S(13), __, S(12), __, S(13), __, XX, XX, XX, XX}}};
/* Raw, gather: a tremolo trill that changes note twice a bar, then four times, then eight, as the drums go from
 * half time to a skank to a blast */
static const bm_phrase_t DET_GATHER = {{0, 0, 0, 0}, 0, {
    {T(7), __, __, __, __, __, __, __, T(9), __, __, __, __, __, __, __},
    {T(7), __, __, __, T(9), __, __, __, T(7), __, __, __, T(10), __, __, __},
    {T(7), __, T(9), __, T(7), __, T(10), __, T(7), __, T(9), __, T(7), __, T(11), __},
    {T(11), __, T(12), __, T(11), __, T(12), __, T(13), __, T(13), __, XX, XX, XX, XX}}};
/* Raw, stomp: slow open power chords with a kick's pickup between them, as Celtic Frost's */
static const bm_phrase_t DET_STOMP = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, __, __, P(0), P(0), A(0), __, __, __, C(3), __, C(2), __},
    {A(0), __, __, __, __, __, P(0), P(0), C(1), __, __, __, __, __, __, __},
    {A(0), __, __, __, __, __, P(0), P(0), A(0), __, __, __, C(3), __, C(2), __},
    {C(6), __, __, __, __, __, __, __, C(5), __, __, __, C(1), __, XX, XX}}};
/* Raw, dirge: a wall of tremolo, two notes a bar over i, VI, iv, v, as Burzum's */
static const bm_phrase_t DET_DIRGE = {{0, 5, 3, 4}, 0, {
    {T(11), __, __, __, __, __, __, __, T(9), __, __, __, __, __, __, __},
    {T(12), __, __, __, __, __, __, __, T(11), __, __, __, __, __, __, __},
    {T(10), __, __, __, __, __, __, __, T(9), __, __, __, __, __, __, __},
    {T(11), __, __, __, __, __, __, __, T(8), __, __, __, __, __, __, __}}};
/* Raw, carpet: palm-muted sixteenths on the root under a kick roll, a tritone and the semitones for stabs */
static const bm_phrase_t DET_CARPET = {{0, 0, 0, 0}, 0, {
    {A(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0)},
    {A(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0), C(1), __, __, __, C(3), __, __, __},
    {A(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0)},
    {A(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0), C(6), __, __, __, C(5), __, C(1), __}}};
/* Raw's other eight of each kind.
 * No keys in any, and no guitar plays one line with no band under it. Its two guitars on one line fold it into 44
 * to 62, where it climbs from 3 to 13; in thirds (GM_TWIN3) into 50 to 69, from 6 to 17; the lead over low fifths
 * (GM_RHY_LEAD) into 56 to 74, from 10 to 19; its power chords into 38 to 49, from -1 to 5 */
/* Raw, raid: a punk riff of power chords in eighths, the third of each four palm-muted on the key note, as
 * Darkthrone's: half a bar of i and half of III, i and iv, III and iv, then a bar of v, every eighth a chord, with
 * no stop at its end */
static const bm_phrase_t DET_RAID = {{0, 0, 2, 4}, 0, {
    {A(0), __, A(0), __, P(0), __, A(0), __, A(2), __, A(2), __, P(0), __, A(2), __},
    {A(0), __, A(0), __, P(0), __, A(0), __, A(3), __, A(3), __, P(0), __, A(3), __},
    {A(2), __, A(2), __, P(0), __, A(2), __, A(3), __, A(3), __, P(0), __, A(3), __},
    {A(4), __, A(4), __, A(4), __, A(4), __, A(4), __, A(4), __, A(4), __, A(4), __}}};
/* Raw, toms: palm-muted sixteenths on the key note for a bar and a half, which open into a tremolo that climbs,
 * two notes in the third bar and three in the last */
static const bm_phrase_t DET_TOMS = {{0, 0, 2, 4}, 0, {
    {P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7)},
    {P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7), T(7), __, __, __, __, __, __, __},
    {T(9), __, __, __, __, __, __, __, T(10), __, __, __, __, __, __, __},
    {T(11), __, __, __, T(12), __, __, __, T(13), __, __, __, XX, XX, XX, XX}}};
/* Raw, thrash: palm-muted eighths on the key note with accents that climb over them, three to a bar for two
 * bars, then four, then every eighth */
static const bm_phrase_t DET_THRASH = {{0, 0, 0, 0}, 0, {
    {A(7), __, P(7), __, P(7), __, A(9), __, P(7), __, P(7), __, A(10), __, P(7), __},
    {A(7), __, P(7), __, P(7), __, A(10), __, P(7), __, P(7), __, A(11), __, P(7), __},
    {A(9), __, P(7), __, A(10), __, P(7), __, A(11), __, P(7), __, A(12), __, P(7), __},
    {A(11), __, A(12), __, A(13), __, A(12), __, A(13), __, A(13), __, XX, XX, XX, XX}}};
/* Raw, rise: the two guitars hold a tremolo in thirds, one note a bar, up the roots of i, III, iv and v */
static const bm_phrase_t DET_RISE = {{0, 2, 3, 4}, 0, {
    {T(7), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(9), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(10), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(11), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* Raw, hunger: a tremolo line, two dotted quarters and a quarter to a bar, that winds up the scale from the third
 * to the seventh, as Darkthrone's */
static const bm_phrase_t DET_HUNGER = {{0, 0, 5, 6}, 0, {
    {T(9), __, __, __, __, __, T(10), __, __, __, __, __, T(9), __, __, __},
    {T(9), __, __, __, __, __, T(10), __, __, __, __, __, T(11), __, __, __},
    {T(11), __, __, __, __, __, T(12), __, __, __, __, __, T(11), __, __, __},
    {T(12), __, __, __, __, __, T(13), __, __, __, __, __, XX, XX, XX, XX}}};
/* Raw, crawl: chugs on the key note and a stab on two and on four, a semitone higher each bar; then three stabs
 * in quarters up to the tritone */
static const bm_phrase_t DET_CRAWL = {{0, 0, 0, 0}, 0, {
    {A(0), __, P(0), __, C(1), __, __, __, P(0), __, P(0), __, C(1), __, __, __},
    {A(0), __, P(0), __, C(2), __, __, __, P(0), __, P(0), __, C(2), __, __, __},
    {A(0), __, P(0), __, C(3), __, __, __, P(0), __, P(0), __, C(3), __, C(4), __},
    {C(4), __, __, __, C(5), __, __, __, C(6), __, __, __, XX, XX, XX, XX}}};
/* Raw, march: a tremolo motif, a quarter, two eighths and two quarters, from the root of each bar's chord, i,
 * III and iv; then three quarters up to the seventh over v */
static const bm_phrase_t DET_MARCH = {{0, 2, 3, 4}, 0, {
    {T(7), __, __, __, T(7), __, T(9), __, T(10), __, __, __, T(9), __, __, __},
    {T(9), __, __, __, T(9), __, T(10), __, T(11), __, __, __, T(10), __, __, __},
    {T(10), __, __, __, T(10), __, T(11), __, T(12), __, __, __, T(11), __, __, __},
    {T(11), __, __, __, T(12), __, __, __, T(13), __, __, __, XX, XX, XX, XX}}};
/* Raw, charge: two palm-muted sixteenths and a chord on every beat, as Bathory's; the chords climb, one in the
 * first bar, two in the second, each beat's in the third, then VI in eighths */
static const bm_phrase_t DET_CHARGE = {{0, 0, 0, 5}, 0, {
    {P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(2), __},
    {P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(2), __, P(0), P(0), A(3), __},
    {P(0), P(0), A(2), __, P(0), P(0), A(3), __, P(0), P(0), A(4), __, P(0), P(0), A(5), __},
    {A(5), __, A(5), __, A(5), __, A(5), __, A(5), __, A(5), __, XX, XX, XX, XX}}};
/* Raw, tomb: an open chord a bar, on i, i, iv, III, and the semitone over the key note for the second half of
 * every other bar */
static const bm_phrase_t DET_TOMB = {{0, 0, 3, 2}, 0, {
    {A(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(0), __, __, __, __, __, __, __, C(1), __, __, __, __, __, __, __},
    {A(3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(2), __, __, __, __, __, __, __, C(1), __, __, __, __, __, __, __}}};
/* Raw, horns: a riff of eighths at a walk, chugs on the key note and chords on III and iv, as Darkthrone's after
 * Celtic Frost; the semitone ends the second bar, the tritone and the fourth the last */
static const bm_phrase_t DET_HORNS = {{0, 0, 0, 0}, 0, {
    {A(0), __, P(0), __, P(0), __, A(2), __, __, __, P(0), __, A(3), __, A(2), __},
    {A(0), __, P(0), __, P(0), __, A(2), __, __, __, P(0), __, C(1), __, __, __},
    {A(0), __, P(0), __, P(0), __, A(2), __, __, __, P(0), __, A(3), __, A(2), __},
    {A(0), __, P(0), __, P(0), __, A(2), __, __, __, C(6), __, __, __, C(5), __}}};
/* Raw, lurch: chords on three, three and two sixteenths with a palm-muted note before each, and stabs on the
 * semitones to end a bar */
static const bm_phrase_t DET_LURCH = {{0, 0, 0, 0}, 0, {
    {A(0), __, P(0), A(0), __, P(0), A(0), __, A(0), __, P(0), A(0), __, P(0), C(1), __},
    {A(0), __, P(0), A(0), __, P(0), A(0), __, C(3), __, __, __, C(1), __, __, __},
    {A(0), __, P(0), A(0), __, P(0), A(0), __, A(0), __, P(0), A(0), __, P(0), C(1), __},
    {A(0), __, P(0), A(0), __, P(0), A(0), __, C(6), __, __, C(5), __, __, C(1), __}}};
/* Raw, descent: the two guitars' tremolo in thirds comes down the scale twice, two notes a bar and three in the
 * last, from the sixth and then from the fifth to the key note, over i, iv, i, i */
static const bm_phrase_t DET_DESCENT = {{0, 3, 0, 0}, 0, {
    {T(12), __, __, __, __, __, __, __, T(11), __, __, __, __, __, __, __},
    {T(10), __, __, __, __, __, __, __, T(9), __, __, __, __, __, __, __},
    {T(11), __, __, __, __, __, __, __, T(10), __, __, __, __, __, __, __},
    {T(9), __, __, __, __, __, __, __, T(8), __, __, __, T(7), __, __, __}}};
/* Raw, hex: the key note's chord for half a bar and the tritone's for the other half, as Mayhem's; a fourth and
 * the semitone on the way down */
static const bm_phrase_t DET_HEX = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, __, __, __, __, C(6), __, __, __, __, __, __, __},
    {A(0), __, __, __, __, __, __, __, C(6), __, __, __, C(5), __, __, __},
    {A(0), __, __, __, __, __, __, __, C(6), __, __, __, __, __, __, __},
    {A(0), __, __, __, C(1), __, __, __, C(6), __, __, __, C(5), __, C(1), __}}};
/* Raw, hooves: a chord and two palm-muted sixteenths on every beat, at a gallop; stabs for the second half of
 * every other bar */
static const bm_phrase_t DET_HOOVES = {{0, 0, 0, 0}, 0, {
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0)},
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), C(3), __, P(0), P(0), C(2), __, P(0), P(0)},
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0)},
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), C(6), __, __, __, C(5), __, C(1), __}}};
/* Raw, shiver: a tremolo lead that trills in quarters, a semitone apart and then a tone, over low fifths on i,
 * i, VI, v, as Burzum's */
static const bm_phrase_t DET_SHIVER = {{0, 0, 5, 4}, 0, {
    {T(18), __, __, __, T(19), __, __, __, T(18), __, __, __, T(19), __, __, __},
    {T(18), __, __, __, T(19), __, __, __, T(18), __, __, __, T(17), __, __, __},
    {T(16), __, __, __, T(17), __, __, __, T(16), __, __, __, T(17), __, __, __},
    {T(16), __, __, __, T(15), __, __, __, T(14), __, __, __, T(15), __, __, __}}};
/* Raw, hammer: a chord on every quarter, as Hellhammer's; the semitone for half of the second bar, and down the
 * semitones in the fourth */
static const bm_phrase_t DET_HAMMER = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, A(0), __, __, __, A(0), __, __, __, A(0), __, __, __},
    {A(0), __, __, __, A(0), __, __, __, C(1), __, __, __, C(1), __, __, __},
    {A(0), __, __, __, A(0), __, __, __, A(0), __, __, __, A(0), __, __, __},
    {C(3), __, __, __, C(3), __, __, __, C(2), __, __, __, C(1), __, P(0), P(0)}}};
/* Cradle, gallop: the gallop of its VERSE on i, i, iv, V, under a choir line that rises */
static const bm_phrase_t DET_GALLOP = {{0, 0, 3, 4}, 0, {
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0)},
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(2), __, P(2), P(2), A(2), __, P(2), P(2)},
    {A(3), __, P(3), P(3), A(3), __, P(3), P(3), A(3), __, P(3), P(3), A(3), __, P(3), P(3)},
    {A(4), __, P(4), P(4), A(4), __, P(4), P(4), A(4), __, A(4), __, XX, XX, XX, XX}}};
static const bm_phrase_t DET_GALLOP_LINE = {{0, 0, 3, 4}, 0, {
    {S(7), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(9), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(10), __, __, __, __, __, __, __, S(12), __, __, __, __, __, __, __},
    {S(11), __, __, __, __, __, __, __, S(13), __, __, __, XX, XX, XX, XX}}};
/* Cradle, fanfare: the band and the choir hit together, three to a bar, then four, six and in eighths, on i,
 * iv, VI, V, over a tom roll that doubles */
static const bm_phrase_t DET_FANFARE = {{0, 3, 5, 4}, 0, {
    {A(0), __, __, __, __, __, A(0), __, __, __, __, __, A(0), __, __, __},
    {A(3), __, __, __, __, __, A(3), __, __, __, __, __, A(3), __, A(3), __},
    {A(5), __, __, A(5), __, __, A(5), __, __, A(5), __, __, A(5), __, A(5), __},
    {A(4), __, A(4), __, A(4), __, A(4), __, A(4), __, A(4), __, XX, XX, XX, XX}}};
static const bm_phrase_t DET_FANFARE_LINE = {{0, 3, 5, 4}, 0, {
    {A(9), __, __, __, __, __, A(9), __, __, __, __, __, A(9), __, __, __},
    {A(10), __, __, __, __, __, A(10), __, __, __, __, __, A(10), __, A(10), __},
    {A(12), __, __, A(12), __, __, A(12), __, __, A(12), __, __, A(12), __, A(12), __},
    {A(13), __, A(13), __, A(13), __, A(13), __, A(13), __, A(13), __, XX, XX, XX, XX}}};
/* Cradle, dread: the twin guitars trill in thirds around the notes of V, over a blast that swells */
static const bm_phrase_t DET_DREAD = {{4, 4, 4, 4}, 0, {
    {T(11), __, __, __, T(12), __, __, __, T(11), __, __, __, T(12), __, __, __},
    {T(11), __, __, __, T(12), __, __, __, T(13), __, __, __, T(12), __, __, __},
    {T(13), __, __, __, T(14), __, __, __, T(13), __, __, __, T(14), __, __, __},
    {T(13), __, T(14), __, T(13), __, T(14), __, T(15), __, __, __, XX, XX, XX, XX}}};
/* Cradle, run: the twin guitars run up the scale in thirds, in eighths, over a double kick that doubles */
static const bm_phrase_t DET_RUN = {{0, 0, 3, 4}, 0, {
    {S(7), __, S(8), __, S(9), __, S(8), __, S(9), __, S(10), __, S(11), __, S(10), __},
    {S(9), __, S(10), __, S(11), __, S(10), __, S(11), __, S(12), __, S(13), __, S(12), __},
    {S(10), __, S(11), __, S(12), __, S(11), __, S(12), __, S(13), __, S(14), __, S(13), __},
    {S(11), __, S(12), __, S(13), __, S(14), __, S(15), __, __, __, XX, XX, XX, XX}}};
/* Cradle, veil: the choir's slow line over the chugs of DET_CHUG, the fifth and its neighbours, then the
 * leading note home */
static const bm_phrase_t DET_VEIL_LINE = {{0, 0, 0, 0}, 0, {
    {S(11), __, __, __, __, __, __, __, S(12), __, __, __, __, __, __, __},
    {S(11), __, __, __, __, __, __, __, S(9), __, __, __, __, __, __, __},
    {S(11), __, __, __, __, __, __, __, S(12), __, __, __, __, __, __, __},
    {S(13), __, __, __, __, __, __, __, S(14), __, __, __, __, __, __, __}}};
/* Cradle, machine: bursts of three sixteenths with a stop after each, and a stab that the choir hits too */
static const bm_phrase_t DET_MACHINE = {{0, 0, 0, 0}, 0, {
    {A(0), P(0), P(0), XX, A(0), P(0), P(0), XX, A(0), P(0), P(0), P(0), C(1), __, XX, XX},
    {A(0), P(0), P(0), XX, A(0), P(0), P(0), XX, A(0), P(0), P(0), P(0), C(3), __, XX, XX},
    {A(0), P(0), P(0), XX, A(0), P(0), P(0), XX, A(0), P(0), P(0), P(0), C(1), __, XX, XX},
    {A(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), C(6), __, C(5), __, C(1), __, XX, XX}}};
static const bm_phrase_t DET_MACHINE_LINE = {{0, 0, 0, 0}, 0, {
    {XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, C(13), __, XX, XX},
    {XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, C(15), __, XX, XX},
    {XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, C(13), __, XX, XX},
    {XX, XX, XX, XX, XX, XX, XX, XX, C(18), __, C(17), __, C(13), __, XX, XX}}};
/* Cradle, thirds: half a bar of gallop on the low strings, half a bar of the twin guitars' melody in thirds,
 * on i, i, iv, V */
static const bm_phrase_t DET_THIRDS = {{0, 0, 3, 4}, 0, {
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), S(9), __, __, __, S(8), __, S(7), __},
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), S(6), __, __, __, S(7), __, __, __},
    {A(3), __, P(3), P(3), A(3), __, P(3), P(3), S(10), __, __, __, S(9), __, S(8), __},
    {A(4), __, P(4), P(4), A(4), __, P(4), P(4), S(6), __, __, __, S(8), __, S(6), __}}};
/* Cradle, pall: open chords on a rhythm of three, three and two under the choir, which comes down the
 * semitones from the key note; a tritone for the last half bar */
static const bm_phrase_t DET_PALL = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, A(0), __, __, A(0), __, A(0), __, __, A(0), __, __, A(0), __},
    {A(0), __, __, A(0), __, __, A(0), __, A(0), __, __, A(0), __, __, A(0), __},
    {A(0), __, __, A(0), __, __, A(0), __, A(0), __, __, A(0), __, __, A(0), __},
    {A(0), __, __, A(0), __, __, A(0), __, C(6), __, __, C(6), __, __, C(5), __}}};
static const bm_phrase_t DET_PALL_LINE = {{0, 0, 0, 0}, 0, {
    {C(12), __, __, __, __, __, __, __, C(11), __, __, __, __, __, __, __},
    {C(10), __, __, __, __, __, __, __, C(9), __, __, __, __, __, __, __},
    {C(8), __, __, __, __, __, __, __, C(7), __, __, __, __, __, __, __},
    {C(8), __, __, __, __, __, __, __, C(6), __, __, __, __, __, __, __}}};
/* Cradle's other eight of each kind. Its low strings (an accent,
 * a palm-muted note or a semitone stab by GM_DEF) fold into 40 to 52, where the scale climbs from 0 to 5 and the
 * semitones from -3 to 9; its twin guitars (GM_TWIN3) into 50 to 69, from 4 to 15; the lead over low fifths
 * (GM_RHY_LEAD) into 56 to 74, from 8 to 18; its chugs (GM_POWER_CHUG) into 38 to 49, with V and VI under the key
 * note. The choir's line is written from 55, the G under middle C, at 0 */
/* Cradle, overture: a march in dotted notes, a chord on every beat and a palm-muted note a sixteenth before the
 * next, on i, V, VI, V, with no stop at its end; the choir holds the chords */
static const bm_phrase_t DET_OVERTURE = {{0, 4, 5, 4}, 0, {
    {A(0), __, __, P(0), A(0), __, __, P(0), A(0), __, __, P(0), A(0), __, __, P(0)},
    {A(4), __, __, P(4), A(4), __, __, P(4), A(4), __, __, P(4), A(4), __, __, P(4)},
    {A(5), __, __, P(5), A(5), __, __, P(5), A(5), __, __, P(5), A(5), __, __, P(5)},
    {A(4), __, __, P(4), A(4), __, __, P(4), A(4), __, __, P(4), A(4), __, __, P(4)}}};
/* Cradle, spire: a lead that goes up a chord in three sixteenths to a note held to the half bar, twice a bar, the
 * second time from the chord's next note, over low fifths on i, iv and V: the chord of i, the chord of iv, whose
 * second run ends on its ninth, then the diminished chord over V, which the last bar goes up in sixteenths with no
 * hold */
static const bm_phrase_t DET_SPIRE = {{0, 3, 4, 4}, 0, {
    {T(9), T(11), T(14), T(16), __, __, __, __, T(11), T(14), T(16), T(18), __, __, __, __},
    {T(10), T(12), T(14), T(17), __, __, __, __, T(12), T(14), T(17), T(18), __, __, __, __},
    {T(8), T(10), T(12), T(13), __, __, __, __, T(10), T(12), T(13), T(15), __, __, __, __},
    {T(8), T(10), T(12), T(13), T(10), T(12), T(13), T(15), T(12), T(13), T(15), T(17), XX, XX, XX, XX}}};
/* Cradle, litany: the twin guitars' tremolo comes down three notes, two eighths and a quarter, and starts a step
 * higher each half bar, from the third to the ninth, over i, i, V, V; in the last half bar the ninth for a beat,
 * and a stop */
static const bm_phrase_t DET_LITANY = {{0, 0, 4, 4}, 0, {
    {T(9), __, T(8), __, T(7), __, __, __, T(10), __, T(9), __, T(8), __, __, __},
    {T(11), __, T(10), __, T(9), __, __, __, T(12), __, T(11), __, T(10), __, __, __},
    {T(13), __, T(12), __, T(11), __, __, __, T(14), __, T(13), __, T(12), __, __, __},
    {T(15), __, T(14), __, T(13), __, __, __, T(15), __, __, __, XX, XX, XX, XX}}};
/* Cradle, tower: no keys. Four chords up the semitones in eighths, the last held to the bar's end, from a semitone
 * higher each bar; the last bar goes up from the minor third to the fifth, the fifth struck twice */
static const bm_phrase_t DET_TOWER = {{0, 0, 0, 0}, 0, {
    {C(0), __, C(1), __, C(2), __, C(3), __, __, __, __, __, __, __, __, __},
    {C(1), __, C(2), __, C(3), __, C(4), __, __, __, __, __, __, __, __, __},
    {C(2), __, C(3), __, C(4), __, C(5), __, __, __, __, __, __, __, __, __},
    {C(3), __, C(4), __, C(5), __, C(6), __, C(7), __, C(7), __, XX, XX, XX, XX}}};
/* Cradle, wheel: a chord on every third sixteenth for three bars, across the bar lines, on i, iv and VI, so that
 * it falls on a bar's first beat again in the fourth: V there, two quarters, two eighths and a stop */
static const bm_phrase_t DET_WHEEL = {{0, 3, 5, 4}, 0, {
    {A(0), __, __, A(0), __, __, A(0), __, __, A(0), __, __, A(0), __, __, A(0)},
    {__, __, A(3), __, __, A(3), __, __, A(3), __, __, A(3), __, __, A(3), __},
    {__, A(5), __, __, A(5), __, __, A(5), __, __, A(5), __, __, A(5), __, __},
    {A(4), __, __, __, A(4), __, __, __, A(4), __, A(4), __, XX, XX, XX, XX}}};
/* Cradle, toccata: the twin guitars' tremolo in sixteenths, a note of a line and the pedal under it in turn. The
 * line goes two steps up and one back, a note a beat: from the third and then from the fifth over the key note,
 * then from the third of V over V's own root; in the last bar it has a note every other sixteenth, up to the
 * fifth of V */
static const bm_phrase_t DET_TOCCATA = {{0, 0, 4, 4}, 0, {
    {T(9), T(7), T(9), T(7), T(10), T(7), T(10), T(7), T(11), T(7), T(11), T(7), T(10), T(7), T(10), T(7)},
    {T(11), T(7), T(11), T(7), T(12), T(7), T(12), T(7), T(13), T(7), T(13), T(7), T(12), T(7), T(12), T(7)},
    {T(13), T(11), T(13), T(11), T(14), T(11), T(14), T(11), T(15), T(11), T(15), T(11), T(14), T(11), T(14), T(11)},
    {T(13), T(11), T(14), T(11), T(15), T(11), T(14), T(11), T(15), T(11), T(15), T(11), XX, XX, XX, XX}}};
/* Cradle, hunt: eighths, a palm-muted note on each beat and a chord after it: the chords on i, then on III for
 * half a bar, on iv with VI last, then V over its own palm-muted root, and V in eighths before the stop */
static const bm_phrase_t DET_HUNT = {{0, 0, 3, 4}, 0, {
    {P(0), __, A(0), __, P(0), __, A(0), __, P(0), __, A(0), __, P(0), __, A(0), __},
    {P(0), __, A(0), __, P(0), __, A(0), __, P(0), __, A(2), __, P(0), __, A(2), __},
    {P(0), __, A(3), __, P(0), __, A(3), __, P(0), __, A(3), __, P(0), __, A(5), __},
    {P(4), __, A(4), __, P(4), __, A(4), __, A(4), __, A(4), __, XX, XX, XX, XX}}};
/* Cradle, antiphon: the twin guitars ask and the choir answers: four eighths up to a note of the chord, which they
 * hold while the choir sings two quarters down, over i, VI, V; in the last bar the guitars go up to the fifth of V
 * in eighths and the choir holds it with them */
static const bm_phrase_t DET_ANTIPHON = {{0, 5, 4, 4}, 0, {
    {T(6), __, T(7), __, T(8), __, T(9), __, __, __, __, __, __, __, __, __},
    {T(9), __, T(10), __, T(11), __, T(12), __, __, __, __, __, __, __, __, __},
    {T(10), __, T(11), __, T(12), __, T(13), __, __, __, __, __, __, __, __, __},
    {T(11), __, T(12), __, T(13), __, T(14), __, T(15), __, T(15), __, XX, XX, XX, XX}}};
static const bm_phrase_t DET_ANTIPHON_LINE = {{0, 5, 4, 4}, 0, {
    {XX, XX, XX, XX, XX, XX, XX, XX, S(11), __, __, __, S(9), __, __, __},
    {XX, XX, XX, XX, XX, XX, XX, XX, S(12), __, __, __, S(9), __, __, __},
    {XX, XX, XX, XX, XX, XX, XX, XX, S(13), __, __, __, S(11), __, __, __},
    {XX, XX, XX, XX, XX, XX, XX, XX, S(15), __, __, __, XX, XX, XX, XX}}};
/* Cradle, elegy: the twin guitars' theme, a dotted quarter, an eighth and a half note to a bar, each three notes a
 * step apart: up from the key note over i, down from the third of VI, up to the root of iv, down from the third
 * of V. Each half note is a note of its chord with the chord's next note over it */
static const bm_phrase_t DET_ELEGY = {{0, 5, 3, 4}, 0, {
    {T(7), __, __, __, __, __, T(8), __, T(9), __, __, __, __, __, __, __},
    {T(14), __, __, __, __, __, T(13), __, T(12), __, __, __, __, __, __, __},
    {T(8), __, __, __, __, __, T(9), __, T(10), __, __, __, __, __, __, __},
    {T(13), __, __, __, __, __, T(12), __, T(11), __, __, __, __, __, __, __}}};
/* Cradle, guillotine: no keys. Two palm-muted sixteenths on the key note and a chord, every six sixteenths, three
 * times a bar, the third chord cut to an eighth: i, i and III, or iv in the second bar; in the fourth bar VI, V
 * and the leading note's. No stab on the semitones: Cradle's machine has those */
static const bm_phrase_t DET_GUILLOTINE = {{0, 0, 0, 0}, 0, {
    {P(0), P(0), A(0), __, __, __, P(0), P(0), A(0), __, __, __, P(0), P(0), A(2), __},
    {P(0), P(0), A(0), __, __, __, P(0), P(0), A(0), __, __, __, P(0), P(0), A(3), __},
    {P(0), P(0), A(0), __, __, __, P(0), P(0), A(0), __, __, __, P(0), P(0), A(2), __},
    {P(0), P(0), A(5), __, __, __, P(0), P(0), A(4), __, __, __, P(0), P(0), A(6), __}}};
/* Cradle, danse: chugs in threes, an accent and two palm-muted sixteenths four times and an accent and one
 * twice. The third accent of each bar is III, and the last two iv and III, the second and the leading note, iv and
 * III again, then VI and V under the key note. No stab on the semitones, as the guillotine */
static const bm_phrase_t DET_DANSE = {{0, 0, 0, 0}, 0, {
    {A(0), P(0), P(0), A(0), P(0), P(0), A(2), P(0), P(0), A(0), P(0), P(0), A(3), P(0), A(2), P(0)},
    {A(0), P(0), P(0), A(0), P(0), P(0), A(2), P(0), P(0), A(0), P(0), P(0), A(1), P(0), A(6), P(0)},
    {A(0), P(0), P(0), A(0), P(0), P(0), A(2), P(0), P(0), A(0), P(0), P(0), A(3), P(0), A(2), P(0)},
    {A(0), P(0), P(0), A(0), P(0), P(0), A(2), P(0), P(0), A(0), P(0), P(0), A(5), P(0), A(4), P(0)}}};
/* Cradle, sabbat: a wall of low tremolo chords, one a bar, on i, VI, iv, V, under the choir, over toms at a
 * gallop */
static const bm_phrase_t DET_SABBAT = {{0, 5, 3, 4}, 0, {
    {T(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(5), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(4), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __}}};
/* Cradle, serpent: the twin guitars' tremolo in eighths, which winds round the fifth, the sixth and the leading
 * note over V, plays the same a third lower over i, winds up to the key note over V and comes down from the
 * ninth with one turn, over V still */
static const bm_phrase_t DET_SERPENT = {{4, 0, 4, 4}, 0, {
    {T(11), __, T(12), __, T(13), __, T(12), __, T(11), __, T(12), __, T(11), __, T(10), __},
    {T(9), __, T(10), __, T(11), __, T(10), __, T(9), __, T(10), __, T(9), __, T(8), __},
    {T(11), __, T(12), __, T(13), __, T(12), __, T(11), __, T(12), __, T(13), __, T(14), __},
    {T(15), __, T(14), __, T(13), __, T(12), __, T(13), __, T(12), __, T(11), __, T(10), __}}};
/* Cradle, cortege: a funeral march's rhythm, a quarter, a dotted eighth, a palm-muted sixteenth and a half note,
 * on i, VI, i, V, with VI and V under the key note; the leading note's chord on the fourth bar's last beat. The
 * choir holds the fifth, the sixth over VI, and goes up to the leading note in the fourth bar */
static const bm_phrase_t DET_CORTEGE = {{0, 5, 0, 4}, 0, {
    {A(0), __, __, __, A(0), __, __, P(0), A(0), __, __, __, __, __, __, __},
    {A(5), __, __, __, A(5), __, __, P(5), A(5), __, __, __, __, __, __, __},
    {A(0), __, __, __, A(0), __, __, P(0), A(0), __, __, __, __, __, __, __},
    {A(4), __, __, __, A(4), __, __, P(4), A(4), __, __, __, A(6), __, __, __}}};
static const bm_phrase_t DET_CORTEGE_LINE = {{0, 5, 0, 4}, 0, {
    {S(11), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(12), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(11), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(11), __, __, __, __, __, __, __, S(13), __, __, __, __, __, __, __}}};
/* Cradle, whip: a chord held for a beat and a sixteenth, then three sixteenths up the semitones into the next,
 * twice a bar: into i, into iv from the second bar's end, and into V from the third's */
static const bm_phrase_t DET_WHIP = {{0, 0, 3, 4}, 0, {
    {A(0), __, __, __, __, C(-3), C(-2), C(-1), A(0), __, __, __, __, C(-3), C(-2), C(-1)},
    {A(0), __, __, __, __, C(-3), C(-2), C(-1), A(0), __, __, __, __, C(2), C(3), C(4)},
    {A(3), __, __, __, __, C(2), C(3), C(4), A(3), __, __, __, __, C(4), C(5), C(6)},
    {A(4), __, __, __, __, C(4), C(5), C(6), A(4), __, __, __, __, C(-3), C(-2), C(-1)}}};
/* Cradle, chaconne: a chord for half a bar, a quarter and two eighths, down the fifths as far as VI: i and iv, the
 * seventh under the key note and III, VI and iv, then V for a bar, the leading note's chord on its last beat. The
 * second bar's two chords have that seventh, which the scale has not: the choir holds iv under them. Its line
 * comes down a step a bar from the fifth, and to the leading note for the last half bar */
static const bm_phrase_t DET_CHACONNE = {{0, 3, 5, 4}, 0, {
    {A(0), __, __, __, A(0), __, A(0), __, A(3), __, __, __, A(3), __, A(3), __},
    {C(-2), __, __, __, C(-2), __, C(-2), __, A(2), __, __, __, A(2), __, A(2), __},
    {A(5), __, __, __, A(5), __, A(5), __, A(3), __, __, __, A(3), __, A(3), __},
    {A(4), __, __, __, A(4), __, A(4), __, A(4), __, __, __, C(-1), __, __, __}}};
static const bm_phrase_t DET_CHACONNE_LINE = {{0, 3, 5, 4}, 0, {
    {S(11), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(10), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(9), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {S(8), __, __, __, __, __, __, __, S(6), __, __, __, __, __, __, __}}};

/* Cosmic's first four of each kind and Gaze's four. Each guitar voice folds its notes into a range of its own
 * (gtr_set_strings()), so each line is written where it goes the way its comment says at the preset's own root:
 * Cosmic's tremolo and its lead up from 7, Gaze's lead and its arpeggios up from 7 too, Gaze's chords on the
 * degrees 0 to 6. Cosmic's chugs have the key note at the top of their range: a stab on another note is below it */
/* Cosmic, ascent: the guitars hold a tremolo on the key note under the synth's arpeggio, which climbs a chord
 * note a bar */
static const bm_phrase_t DET_ASCENT = {{0, 0, 0, 0}, 0, {
    {T(7), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(7), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(7), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(7), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
static const bm_phrase_t DET_ASCENT_LINE = {{0, 0, 0, 0}, 0, {
    {R(0), __, R(2), __, R(4), __, R(7), __, R(4), __, R(2), __, R(4), __, R(7), __},
    {R(2), __, R(4), __, R(7), __, R(9), __, R(7), __, R(4), __, R(7), __, R(9), __},
    {R(4), __, R(7), __, R(9), __, R(11), __, R(9), __, R(7), __, R(9), __, R(11), __},
    {R(7), __, R(9), __, R(11), __, R(14), __, R(11), __, R(14), __, XX, XX, XX, XX}}};
/* Cosmic, pulsar: palm-muted sixteenths with two accents a bar, then four, then eight; the last bar comes up to
 * the key note in eighths from a third below */
static const bm_phrase_t DET_PULSAR = {{0, 0, 0, 0}, 0, {
    {A(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0)},
    {A(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0)},
    {A(0), P(0), A(0), P(0), A(0), P(0), A(0), P(0), A(0), P(0), A(0), P(0), A(0), P(0), A(0), P(0)},
    {C(8), __, C(8), __, C(10), __, C(10), __, C(12), __, C(12), __, XX, XX, XX, XX}}};
/* Cosmic, flare: a held chord, then a burst of tremolo under a burst of blast: a beat of it, two, three, and the
 * whole last bar */
static const bm_phrase_t DET_FLARE = {{0, 1, 0, 0}, 0, {
    {A(7), __, __, __, __, __, __, __, __, __, __, __, T(7), __, __, __},
    {A(8), __, __, __, __, __, __, __, T(8), __, __, __, __, __, __, __},
    {A(7), __, __, __, T(9), __, __, __, __, __, __, __, __, __, __, __},
    {T(11), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* Cosmic, warp: a tremolo lead that winds up in quarters over the rhythm guitar on i, VI, II, vii, the kick on
 * every third sixteenth, then every second, then every one */
static const bm_phrase_t DET_WARP = {{0, 5, 1, 6}, 0, {
    {T(9), __, __, __, T(11), __, __, __, T(12), __, __, __, T(11), __, __, __},
    {T(11), __, __, __, T(12), __, __, __, T(14), __, __, __, T(12), __, __, __},
    {T(12), __, __, __, T(14), __, __, __, T(15), __, __, __, T(14), __, __, __},
    {T(14), __, __, __, T(15), __, __, __, T(16), __, __, __, XX, XX, XX, XX}}};
/* Cosmic, monolith: one chord a bar, held, the second a semitone over the key note; a snare every other bar */
static const bm_phrase_t DET_MONOLITH = {{0, 1, 0, 1}, 0, {
    {A(7), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(8), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(7), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(9), __, __, __, __, __, __, __, A(8), __, __, __, __, __, __, __}}};
/* Cosmic, engine: chugs in fives against the bar, the drums locked to them; a low stab on the scale's second
 * note, and two that come up from a third below the key note */
static const bm_phrase_t DET_ENGINE = {{0, 0, 0, 0}, 0, {
    {A(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), P(0)},
    {A(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), C(1), __, __, __, __, __},
    {A(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), P(0)},
    {A(0), P(0), P(0), P(0), P(0), A(0), P(0), P(0), P(0), P(0), C(8), __, __, C(10), __, __}}};
/* Cosmic, orbit: a wall of tremolo, one note a bar over i, VI, III, vii, under the synth, which comes down each
 * chord in threes, threes and twos */
static const bm_phrase_t DET_ORBIT = {{0, 5, 2, 6}, 0, {
    {T(7), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(12), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(9), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(13), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __}}};
static const bm_phrase_t DET_ORBIT_LINE = {{0, 5, 2, 6}, 0, {
    {R(14), __, __, R(11), __, __, R(9), __, R(14), __, __, R(11), __, __, R(9), __},
    {R(16), __, __, R(14), __, __, R(12), __, R(16), __, __, R(14), __, __, R(12), __},
    {R(13), __, __, R(11), __, __, R(9), __, R(13), __, __, R(11), __, __, R(9), __},
    {R(17), __, __, R(15), __, __, R(13), __, R(17), __, __, R(15), __, __, R(13), __}}};
/* Cosmic, collapse: down the semitones from the fifth to the key note, in quarters and then in eighths, over a
 * kick roll */
static const bm_phrase_t DET_COLLAPSE = {{0, 0, 0, 0}, 0, {
    {C(19), __, __, __, C(18), __, __, __, C(17), __, __, __, C(16), __, __, __},
    {C(15), __, __, __, C(14), __, __, __, C(13), __, __, __, C(12), __, __, __},
    {C(19), __, C(18), __, C(17), __, C(16), __, C(15), __, C(14), __, C(13), __, C(12), __},
    {T(7), __, __, __, __, __, __, __, C(13), __, __, __, C(12), __, __, __}}};
/* Cosmic's other eight of each kind. Its drums are one drum
 * machine: no tom in any. Its two guitars on one line fold it into 48 to 67, where it climbs from 7 to 17; in
 * thirds (GM_TWIN3) into 50 to 69, from 8 to 19; the lead over low fifths (GM_RHY_LEAD) into 54 to 81, from 3 to
 * 19; its chugs into 38 to 49, with the key note at the top. The keys' line is written from 61, the C sharp over
 * middle C, at 0 */
/* Cosmic, nova: the two guitars in thirds on an arpeggio in threes, threes and twos, up the chords of i, VI and
 * vii, then of i again from the key note, where the first bar's ended */
static const bm_phrase_t DET_NOVA = {{0, 5, 6, 0}, 0, {
    {T(9), __, __, T(11), __, __, T(14), __, T(9), __, __, T(11), __, __, T(14), __},
    {T(12), __, __, T(14), __, __, T(16), __, T(12), __, __, T(14), __, __, T(16), __},
    {T(13), __, __, T(15), __, __, T(17), __, T(13), __, __, T(15), __, __, T(17), __},
    {T(14), __, __, T(16), __, __, T(18), __, T(16), __, T(18), __, XX, XX, XX, XX}}};
/* Cosmic, ignition: bursts of palm-muted sixteenths that end on a chord, twice a bar: two of them and the chord,
 * four, six, then eight and two chords in eighths */
static const bm_phrase_t DET_IGNITION = {{0, 0, 0, 0}, 0, {
    {P(0), P(0), A(0), __, __, __, XX, XX, P(0), P(0), A(0), __, __, __, XX, XX},
    {P(0), P(0), P(0), P(0), A(0), __, __, __, P(0), P(0), P(0), P(0), A(0), __, __, __},
    {P(0), P(0), P(0), P(0), P(0), P(0), A(0), __, P(0), P(0), P(0), P(0), P(0), P(0), A(0), __},
    {P(0), P(0), P(0), P(0), P(0), P(0), P(0), P(0), A(0), __, A(0), __, XX, XX, XX, XX}}};
/* Cosmic, stair: a wall of tremolo that goes up to the next bar's chord an eighth before the bar line, over i,
 * III, iv and VI; in the third bar it goes up a step an eighth before the half bar too, and in the last to the
 * key note in quarters */
static const bm_phrase_t DET_STAIR = {{0, 2, 3, 5}, 0, {
    {T(7), __, __, __, __, __, __, __, __, __, __, __, __, __, T(9), __},
    {T(9), __, __, __, __, __, __, __, __, __, __, __, __, __, T(10), __},
    {T(10), __, __, __, __, __, T(11), __, __, __, __, __, __, __, T(12), __},
    {T(12), __, __, __, T(13), __, __, __, T(14), __, __, __, XX, XX, XX, XX}}};
/* Cosmic, comet: a tremolo lead that holds a note and goes up to the next bar's in three sixteenths, over the
 * rhythm guitar on i, III, vii, VI: a run in the first two bars, and from a step under its own note in the third */
static const bm_phrase_t DET_COMET = {{0, 2, 6, 5}, 0, {
    {T(9), __, __, __, __, __, __, __, __, __, __, __, __, T(10), T(11), T(12)},
    {T(13), __, __, __, __, __, __, __, __, __, __, __, __, T(14), T(15), T(16)},
    {T(17), __, __, __, __, __, __, __, __, __, __, __, __, T(16), T(17), T(18)},
    {T(19), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* Cosmic, binary: a tremolo that goes from a note to its octave and back on every beat, on the roots of i, III
 * and iv; in eighths in the last bar, on iv still */
static const bm_phrase_t DET_BINARY = {{0, 2, 3, 3}, 0, {
    {T(7), __, __, __, T(14), __, __, __, T(7), __, __, __, T(14), __, __, __},
    {T(9), __, __, __, T(16), __, __, __, T(9), __, __, __, T(16), __, __, __},
    {T(10), __, __, __, T(17), __, __, __, T(10), __, __, __, T(17), __, __, __},
    {T(10), __, T(17), __, T(10), __, T(17), __, T(10), __, T(17), __, XX, XX, XX, XX}}};
/* Cosmic, halo: a chord a bar, struck again before its second beat ends, on i, iv, VI and vii, under the keys'
 * slow line, which goes up in half notes */
static const bm_phrase_t DET_HALO = {{0, 3, 5, 6}, 0, {
    {A(7), __, __, __, __, __, A(7), __, __, __, __, __, __, __, __, __},
    {A(10), __, __, __, __, __, A(10), __, __, __, __, __, __, __, __, __},
    {A(12), __, __, __, __, __, A(12), __, __, __, __, __, __, __, __, __},
    {A(13), __, __, __, __, __, A(13), __, __, __, __, __, XX, XX, XX, XX}}};
static const bm_phrase_t DET_HALO_LINE = {{0, 3, 5, 6}, 0, {
    {S(9), __, __, __, __, __, __, __, S(11), __, __, __, __, __, __, __},
    {S(12), __, __, __, __, __, __, __, S(14), __, __, __, __, __, __, __},
    {S(14), __, __, __, __, __, __, __, S(16), __, __, __, __, __, __, __},
    {S(17), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* Cosmic, meteor: runs of four sixteenths down the scale, four to a bar, a step higher each bar over i, II, III
 * and iv; no keys */
static const bm_phrase_t DET_METEOR = {{0, 1, 2, 3}, 0, {
    {T(14), T(13), T(12), T(11), T(14), T(13), T(12), T(11), T(14), T(13), T(12), T(11), T(14), T(13), T(12), T(11)},
    {T(15), T(14), T(13), T(12), T(15), T(14), T(13), T(12), T(15), T(14), T(13), T(12), T(15), T(14), T(13), T(12)},
    {T(16), T(15), T(14), T(13), T(16), T(15), T(14), T(13), T(16), T(15), T(14), T(13), T(16), T(15), T(14), T(13)},
    {T(17), T(16), T(15), T(14), T(17), T(16), T(15), T(14), T(17), __, __, __, XX, XX, XX, XX}}};
/* Cosmic, zenith: the two guitars in thirds on a melody the keys play too, a half note and two quarters to a
 * bar, up over i, VI, vii and iv */
static const bm_phrase_t DET_ZENITH = {{0, 5, 6, 3}, 0, {
    {T(9), __, __, __, __, __, __, __, T(11), __, __, __, T(12), __, __, __},
    {T(14), __, __, __, __, __, __, __, T(12), __, __, __, T(14), __, __, __},
    {T(15), __, __, __, __, __, __, __, T(14), __, __, __, T(16), __, __, __},
    {T(17), __, __, __, __, __, __, __, T(18), __, __, __, XX, XX, XX, XX}}};
static const bm_phrase_t DET_ZENITH_LINE = {{0, 5, 6, 3}, 0, {
    {S(9), __, __, __, __, __, __, __, S(11), __, __, __, S(12), __, __, __},
    {S(14), __, __, __, __, __, __, __, S(12), __, __, __, S(14), __, __, __},
    {S(15), __, __, __, __, __, __, __, S(14), __, __, __, S(16), __, __, __},
    {S(17), __, __, __, __, __, __, __, S(18), __, __, __, XX, XX, XX, XX}}};
/* Cosmic, piston: a march in eighths, a chord on each beat and a palm-muted key note after it; two chords down
 * the scale end the first bar and the third, and a low chord is held for half of the second, on III, and of the
 * fourth, on II */
static const bm_phrase_t DET_PISTON = {{0, 0, 0, 0}, 0, {
    {A(0), __, P(0), __, A(0), __, P(0), __, A(0), __, P(0), __, A(6), __, A(5), __},
    {A(0), __, P(0), __, A(0), __, P(0), __, A(2), __, __, __, __, __, __, __},
    {A(0), __, P(0), __, A(0), __, P(0), __, A(0), __, P(0), __, A(6), __, A(5), __},
    {A(0), __, P(0), __, A(0), __, P(0), __, A(1), __, __, __, __, __, __, __}}};
/* Cosmic, cipher: five chords to a bar, after three, three, four, two and four sixteenths; the last two are low
 * stabs in every other bar, on the scale's third note and its second, then on its second twice */
static const bm_phrase_t DET_CIPHER = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, A(0), __, __, A(0), __, __, __, A(0), __, A(0), __, __, __},
    {A(0), __, __, A(0), __, __, A(0), __, __, __, C(3), __, C(1), __, __, __},
    {A(0), __, __, A(0), __, __, A(0), __, __, __, A(0), __, A(0), __, __, __},
    {A(0), __, __, A(0), __, __, A(0), __, __, __, C(1), __, C(1), __, __, __}}};
/* Cosmic, siren: a tremolo lead, a note held for three beats and two eighths after it, on the thirds of i, VI
 * and iv: a turn in the first two bars, two steps up in the third; then a half note and two quarters, down from
 * the third of vii to its root */
static const bm_phrase_t DET_SIREN = {{0, 5, 3, 6}, 0, {
    {T(16), __, __, __, __, __, __, __, __, __, __, __, T(15), __, T(16), __},
    {T(14), __, __, __, __, __, __, __, __, __, __, __, T(13), __, T(14), __},
    {T(12), __, __, __, __, __, __, __, __, __, __, __, T(13), __, T(14), __},
    {T(15), __, __, __, __, __, __, __, T(14), __, __, __, T(13), __, __, __}}};
/* Cosmic, aurora: the two guitars in thirds, two quarters and a half note to a bar: up the chord of i, down the
 * chord of III, up VI, down vii */
static const bm_phrase_t DET_AURORA = {{0, 2, 5, 6}, 0, {
    {T(11), __, __, __, T(14), __, __, __, T(16), __, __, __, __, __, __, __},
    {T(16), __, __, __, T(13), __, __, __, T(11), __, __, __, __, __, __, __},
    {T(12), __, __, __, T(14), __, __, __, T(16), __, __, __, __, __, __, __},
    {T(17), __, __, __, T(15), __, __, __, T(13), __, __, __, __, __, __, __}}};
/* Cosmic, lattice: a chord a bar, down i, vii, VI and iv, the next one struck an eighth before its bar, under the
 * keys' sequence: each chord's root, fifth and octave in sixteenths */
static const bm_phrase_t DET_LATTICE = {{0, 6, 5, 3}, 0, {
    {A(14), __, __, __, __, __, __, __, __, __, __, __, __, __, A(13), __},
    {A(13), __, __, __, __, __, __, __, __, __, __, __, __, __, A(12), __},
    {A(12), __, __, __, __, __, __, __, __, __, __, __, __, __, A(10), __},
    {A(10), __, __, __, __, __, __, __, __, __, __, __, __, __, A(14), __}}};
static const bm_phrase_t DET_LATTICE_LINE = {{0, 6, 5, 3}, 0, {
    {R(7), R(11), R(14), R(11), R(7), R(11), R(14), R(11), R(7), R(11), R(14), R(11), R(7), R(11), R(14), R(11)},
    {R(6), R(10), R(13), R(10), R(6), R(10), R(13), R(10), R(6), R(10), R(13), R(10), R(6), R(10), R(13), R(10)},
    {R(5), R(9), R(12), R(9), R(5), R(9), R(12), R(9), R(5), R(9), R(12), R(9), R(5), R(9), R(12), R(9)},
    {R(3), R(7), R(10), R(7), R(3), R(7), R(10), R(7), R(3), R(7), R(10), R(7), R(3), R(7), R(10), R(7)}}};
/* Cosmic, eclipse: half a bar of open tremolo and half a bar of palm-muted sixteenths, on the key note, its
 * third over the key note, then VI and vii */
static const bm_phrase_t DET_ECLIPSE = {{0, 0, 5, 6}, 0, {
    {T(7), __, __, __, __, __, __, __, P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7)},
    {T(9), __, __, __, __, __, __, __, P(7), P(7), P(7), P(7), P(7), P(7), P(7), P(7)},
    {T(12), __, __, __, __, __, __, __, P(12), P(12), P(12), P(12), P(12), P(12), P(12), P(12)},
    {T(13), __, __, __, __, __, __, __, P(13), P(13), P(13), P(13), P(13), P(13), P(13), P(13)}}};
/* Cosmic, coil: a tremolo riff in eighths that winds round the key note and the semitone over it, and reaches
 * the third, the fourth, the third again and the fifth; no keys */
static const bm_phrase_t DET_COIL = {{0, 0, 0, 0}, 0, {
    {T(7), __, T(7), __, T(8), __, T(7), __, T(9), __, T(8), __, T(7), __, T(8), __},
    {T(7), __, T(7), __, T(8), __, T(7), __, T(10), __, T(9), __, T(8), __, T(9), __},
    {T(7), __, T(7), __, T(8), __, T(7), __, T(9), __, T(8), __, T(7), __, T(8), __},
    {T(7), __, T(7), __, T(8), __, T(7), __, T(11), __, T(10), __, T(9), __, T(8), __}}};
/* Cosmic, quasar: a chord struck twice, three sixteenths apart, on one and on three, as a heart beats, on i, iv,
 * II and i; the keys' line comes down each chord in half notes */
static const bm_phrase_t DET_QUASAR = {{0, 3, 1, 0}, 0, {
    {A(7), __, __, A(7), __, __, __, __, A(7), __, __, A(7), __, __, __, __},
    {A(10), __, __, A(10), __, __, __, __, A(10), __, __, A(10), __, __, __, __},
    {A(8), __, __, A(8), __, __, __, __, A(8), __, __, A(8), __, __, __, __},
    {A(7), __, __, A(7), __, __, __, __, A(7), __, __, A(7), __, __, __, __}}};
static const bm_phrase_t DET_QUASAR_LINE = {{0, 3, 1, 0}, 0, {
    {S(16), __, __, __, __, __, __, __, S(14), __, __, __, __, __, __, __},
    {S(17), __, __, __, __, __, __, __, S(14), __, __, __, __, __, __, __},
    {S(15), __, __, __, __, __, __, __, S(12), __, __, __, __, __, __, __},
    {S(14), __, __, __, __, __, __, __, S(11), __, __, __, __, __, __, __}}};
/* Gaze, crescendo: the wall struck twice a bar, then four times, then in eighths, on I, vi, V, II, under a snare
 * roll that doubles */
static const bm_phrase_t DET_CRESCENDO = {{0, 5, 4, 1}, 0, {
    {S(0), __, __, __, __, __, __, __, S(0), __, __, __, __, __, __, __},
    {S(5), __, __, __, S(5), __, __, __, S(5), __, __, __, S(5), __, __, __},
    {S(4), __, S(4), __, S(4), __, S(4), __, S(4), __, S(4), __, S(4), __, S(4), __},
    {S(1), __, S(1), __, S(1), __, S(1), __, S(1), __, S(1), __, XX, XX, XX, XX}}};
/* Gaze, tide: a tremolo lead that climbs two notes a bar over the wall on I, I, vi, V, and toms */
static const bm_phrase_t DET_TIDE = {{0, 0, 5, 4}, 0, {
    {T(9), __, __, __, __, __, __, __, T(11), __, __, __, __, __, __, __},
    {T(11), __, __, __, __, __, __, __, T(12), __, __, __, __, __, __, __},
    {T(12), __, __, __, __, __, __, __, T(14), __, __, __, __, __, __, __},
    {T(13), __, __, __, T(14), __, __, __, T(15), __, __, __, XX, XX, XX, XX}}};
/* Gaze, glow: two held chords, I and II, then tremolo on iii and V under a blast */
static const bm_phrase_t DET_GLOW = {{0, 1, 2, 4}, 0, {
    {A(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(1), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(2), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(4), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* Gaze, scales: clean arpeggios in eighths over I, II, vi, V, as Alcest's, under the ride */
static const bm_phrase_t DET_SCALES = {{0, 1, 5, 4}, 0, {
    {R(7), __, R(11), __, R(9), __, R(11), __, R(14), __, R(11), __, R(9), __, R(11), __},
    {R(8), __, R(12), __, R(10), __, R(12), __, R(15), __, R(12), __, R(10), __, R(12), __},
    {R(9), __, R(12), __, R(14), __, R(12), __, R(16), __, R(14), __, R(12), __, R(14), __},
    {R(11), __, R(13), __, R(15), __, R(13), __, R(15), __, R(16), __, XX, XX, XX, XX}}};
/* Gaze, wall: one chord a bar, struck again at its half, on I, II, vi, V; half time, a crash on every quarter */
static const bm_phrase_t DET_WALL = {{0, 1, 5, 4}, 0, {
    {A(0), __, __, __, __, __, __, __, S(0), __, __, __, __, __, __, __},
    {A(1), __, __, __, __, __, __, __, S(1), __, __, __, __, __, __, __},
    {A(5), __, __, __, __, __, __, __, S(5), __, __, __, __, __, __, __},
    {A(4), __, __, __, __, __, __, __, S(4), __, __, __, __, __, __, __}}};
/* Gaze, surge: the wall in tremolo, two chords a bar, I and V, vi and V, then II for a bar, over bursts of
 * double kick */
static const bm_phrase_t DET_SURGE = {{0, 5, 0, 1}, 0, {
    {T(0), __, __, __, __, __, __, __, T(4), __, __, __, __, __, __, __},
    {T(5), __, __, __, __, __, __, __, T(4), __, __, __, __, __, __, __},
    {T(0), __, __, __, __, __, __, __, T(4), __, __, __, __, __, __, __},
    {T(1), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __}}};
/* Gaze, undertow: the wall comes down in pushes, vi, V and iii in a bar, then II and I, or II and V, over toms */
static const bm_phrase_t DET_UNDERTOW = {{5, 1, 5, 1}, 0, {
    {S(5), __, __, __, __, __, S(4), __, __, __, __, __, S(2), __, __, __},
    {S(1), __, __, __, __, __, __, __, S(0), __, __, __, __, __, __, __},
    {S(5), __, __, __, __, __, S(4), __, __, __, __, __, S(2), __, __, __},
    {S(1), __, __, __, __, __, __, __, S(4), __, __, __, __, __, __, __}}};
/* Gaze, bloom: the wall strummed in eighths at full time, I and II in turn, then V */
static const bm_phrase_t DET_BLOOM = {{0, 1, 0, 4}, 0, {
    {A(0), __, S(0), __, S(0), __, S(0), __, A(0), __, S(0), __, S(0), __, S(0), __},
    {A(1), __, S(1), __, S(1), __, S(1), __, A(1), __, S(1), __, S(1), __, S(1), __},
    {A(0), __, S(0), __, S(0), __, S(0), __, A(0), __, S(0), __, S(0), __, S(0), __},
    {A(4), __, S(4), __, S(4), __, S(4), __, A(4), __, S(4), __, S(4), __, S(4), __}}};
/* Gaze's other eight of each kind.
 * Its keys are 28 dB or more under its guitars, so a pattern is told by its guitars and its drums. Its wall folds a
 * chord's root into 44 to 56, where the chords on 0 to 6 climb, and has it an octave over that in a row that names
 * the octave (GM_OCT_UP); its two guitars in thirds (GM_TWIN3) fold into 50 to 69, from 3 to 14; an ART_ARP note is
 * the recorded clean guitar in any row, which folds into 48 to 74, from 2 to 16. None of the sixteen has the lead
 * (the right guitar of GM_RHY_LEAD); one of each kind has the two guitars in thirds, each on one line, the flight
 * and the hymn.
 * A drum of Gaze's costs by how long its voice rings, not by its strokes: a row with no ride, or with one crash in
 * four bars, has it so as to cost no more a second than the costliest of Gaze's first four of its kind */
/* Gaze, spark: the wall an octave up in tremolo, two chords a bar that climb: I and iii, II and V, iii and vi;
 * then V for two beats and vii for one */
static const bm_phrase_t DET_SPARK = {{0, 1, 2, 4}, 0, {
    {T(0), __, __, __, __, __, __, __, T(2), __, __, __, __, __, __, __},
    {T(1), __, __, __, __, __, __, __, T(4), __, __, __, __, __, __, __},
    {T(2), __, __, __, __, __, __, __, T(5), __, __, __, __, __, __, __},
    {T(4), __, __, __, __, __, __, __, T(6), __, __, __, XX, XX, XX, XX}}};
/* Gaze, gale: the wall in tremolo, a chord a bar, on I, V, vi, II */
static const bm_phrase_t DET_GALE = {{0, 4, 5, 1}, 0, {
    {T(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(4), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(5), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(1), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* Gaze, stride: the wall struck in pairs of eighths, three pairs a bar, three eighths apart, on I, iii and II; in
 * the last bar on V, its third pair on vi, with no stop at its end */
static const bm_phrase_t DET_STRIDE = {{0, 2, 1, 4}, 0, {
    {A(0), __, S(0), __, __, __, A(0), __, S(0), __, __, __, A(0), __, S(0), __},
    {A(2), __, S(2), __, __, __, A(2), __, S(2), __, __, __, A(2), __, S(2), __},
    {A(1), __, S(1), __, __, __, A(1), __, S(1), __, __, __, A(1), __, S(1), __},
    {A(4), __, S(4), __, __, __, A(4), __, S(4), __, __, __, A(5), __, S(5), __}}};
/* Gaze, dawn: the clean guitar and the wall in turn: half a bar of a clean arpeggio up a chord in eighths, then
 * that chord on the wall for half a bar, on I, vi, iii and V; the last chord stops after a beat */
static const bm_phrase_t DET_DAWN = {{0, 5, 2, 4}, 0, {
    {R(7), __, R(9), __, R(11), __, R(14), __, A(0), __, __, __, __, __, __, __},
    {R(5), __, R(7), __, R(9), __, R(12), __, A(5), __, __, __, __, __, __, __},
    {R(9), __, R(11), __, R(13), __, R(16), __, A(2), __, __, __, __, __, __, __},
    {R(8), __, R(11), __, R(13), __, R(15), __, A(4), __, __, __, XX, XX, XX, XX}}};
/* Gaze, ripple: the clean guitars' arpeggio in threes, threes and twos, up a chord and back down it, on I, iii
 * and vi; then up the chord of II, which rings for a beat before the stop */
static const bm_phrase_t DET_RIPPLE = {{0, 2, 5, 1}, 0, {
    {R(7), __, __, R(9), __, __, R(11), __, R(14), __, __, R(11), __, __, R(9), __},
    {R(9), __, __, R(11), __, __, R(13), __, R(16), __, __, R(13), __, __, R(11), __},
    {R(9), __, __, R(12), __, __, R(14), __, R(16), __, __, R(14), __, __, R(12), __},
    {R(8), __, __, R(10), __, __, R(12), __, R(15), __, __, __, XX, XX, XX, XX}}};
/* Gaze, wake: the wall struck on one and again an eighth after three, a chord a bar, on I, V and iii; then II for
 * two beats and V for one */
static const bm_phrase_t DET_WAKE = {{0, 4, 2, 1}, 0, {
    {A(0), __, __, __, __, __, __, __, __, __, S(0), __, __, __, __, __},
    {A(4), __, __, __, __, __, __, __, __, __, S(4), __, __, __, __, __},
    {A(2), __, __, __, __, __, __, __, __, __, S(2), __, __, __, __, __},
    {A(1), __, __, __, __, __, __, __, A(4), __, __, __, XX, XX, XX, XX}}};
/* Gaze, flight: the two guitars in thirds, three notes up the scale, two eighths and a quarter, and a leap of a
 * third to a note they hold for half a bar; from a step higher in each of the first three bars, over I, II and
 * iii; in the last bar four notes up, from the fifth to the key note, over V */
static const bm_phrase_t DET_FLIGHT = {{0, 1, 2, 4}, 0, {
    {T(7), __, T(8), __, T(9), __, __, __, T(11), __, __, __, __, __, __, __},
    {T(8), __, T(9), __, T(10), __, __, __, T(12), __, __, __, __, __, __, __},
    {T(9), __, T(10), __, T(11), __, __, __, T(13), __, __, __, __, __, __, __},
    {T(11), __, T(12), __, T(13), __, __, __, T(14), __, __, __, XX, XX, XX, XX}}};
/* Gaze, flutter: the wall struck on every beat, two chords in turn: I and II, II and iii, iii and V; then V and vi
 * in eighths */
static const bm_phrase_t DET_FLUTTER = {{0, 1, 2, 4}, 0, {
    {A(0), __, __, __, S(1), __, __, __, A(0), __, __, __, S(1), __, __, __},
    {A(1), __, __, __, S(2), __, __, __, A(1), __, __, __, S(2), __, __, __},
    {A(2), __, __, __, S(4), __, __, __, A(2), __, __, __, S(4), __, __, __},
    {A(4), __, S(5), __, A(4), __, S(5), __, A(4), __, S(5), __, XX, XX, XX, XX}}};
/* Gaze, sway: the wall strummed on one, on two and the eighth after it, and on the three eighths from the one
 * after three, a chord a bar, on I, vi, II, V */
static const bm_phrase_t DET_SWAY = {{0, 5, 1, 4}, 0, {
    {A(0), __, __, __, S(0), __, S(0), __, __, __, S(0), __, S(0), __, S(0), __},
    {A(5), __, __, __, S(5), __, S(5), __, __, __, S(5), __, S(5), __, S(5), __},
    {A(1), __, __, __, S(1), __, S(1), __, __, __, S(1), __, S(1), __, S(1), __},
    {A(4), __, __, __, S(4), __, S(4), __, __, __, S(4), __, S(4), __, S(4), __}}};
/* Gaze, breaker: the wall an octave up, two chords a bar, the second struck an eighth before the third beat: vi
 * and I, V and II, vi and I, V and iii */
static const bm_phrase_t DET_BREAKER = {{5, 4, 5, 4}, 0, {
    {A(5), __, __, __, __, __, A(0), __, __, __, __, __, __, __, __, __},
    {A(4), __, __, __, __, __, A(1), __, __, __, __, __, __, __, __, __},
    {A(5), __, __, __, __, __, A(0), __, __, __, __, __, __, __, __, __},
    {A(4), __, __, __, __, __, A(2), __, __, __, __, __, __, __, __, __}}};
/* Gaze, summit: the wall an octave up in tremolo climbs I, II, iii and V, a beat each, and holds vi for a bar;
 * the second time vi for half a bar and V for the other half */
static const bm_phrase_t DET_SUMMIT = {{0, 5, 0, 5}, 0, {
    {T(0), __, __, __, T(1), __, __, __, T(2), __, __, __, T(4), __, __, __},
    {T(5), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(0), __, __, __, T(1), __, __, __, T(2), __, __, __, T(4), __, __, __},
    {T(5), __, __, __, __, __, __, __, T(4), __, __, __, __, __, __, __}}};
/* Gaze, torrent: the wall in tremolo, a chord a bar, on iii, vi, I, V */
static const bm_phrase_t DET_TORRENT = {{2, 5, 0, 4}, 0, {
    {T(2), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(5), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(4), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __}}};
/* Gaze, hymn: the two guitars in thirds on a theme of a dotted quarter and an eighth, twice a bar: up a third from
 * the third of I and back, up from the fifth of V to its root and back, up from the fifth of vi to its root and a
 * step down, and from the third of II up to its sixth, which they hold for half a bar */
static const bm_phrase_t DET_HYMN = {{0, 4, 5, 1}, 0, {
    {T(9), __, __, __, __, __, T(10), __, T(11), __, __, __, __, __, T(9), __},
    {T(8), __, __, __, __, __, T(9), __, T(11), __, __, __, __, __, T(8), __},
    {T(9), __, __, __, __, __, T(11), __, T(12), __, __, __, __, __, T(11), __},
    {T(10), __, __, __, __, __, T(12), __, T(13), __, __, __, __, __, __, __}}};
/* Gaze, daze: the wall struck on one, an eighth before three and on three, a chord a bar, on I, iii, vi; then II,
 * with V on three */
static const bm_phrase_t DET_DAZE = {{0, 2, 5, 1}, 0, {
    {A(0), __, __, __, __, __, S(0), __, S(0), __, __, __, __, __, __, __},
    {A(2), __, __, __, __, __, S(2), __, S(2), __, __, __, __, __, __, __},
    {A(5), __, __, __, __, __, S(5), __, S(5), __, __, __, __, __, __, __},
    {A(1), __, __, __, __, __, S(1), __, A(4), __, __, __, __, __, __, __}}};
/* Gaze, ebb: the wall struck on one, and the next bar's chord three times in eighths before its bar, on I, V, II,
 * vi */
static const bm_phrase_t DET_EBB = {{0, 4, 1, 5}, 0, {
    {A(0), __, __, __, __, __, __, __, __, __, S(4), __, S(4), __, S(4), __},
    {A(4), __, __, __, __, __, __, __, __, __, S(1), __, S(1), __, S(1), __},
    {A(1), __, __, __, __, __, __, __, __, __, S(5), __, S(5), __, S(5), __},
    {A(5), __, __, __, __, __, __, __, __, __, S(0), __, S(0), __, S(0), __}}};
/* Gaze, canter: the wall on a chord for three beats and on V for the fourth: I, vi, iii, II */
static const bm_phrase_t DET_CANTER = {{0, 5, 2, 1}, 0, {
    {A(0), __, __, __, __, __, __, __, __, __, __, __, A(4), __, __, __},
    {A(5), __, __, __, __, __, __, __, __, __, __, __, A(4), __, __, __},
    {A(2), __, __, __, __, __, __, __, __, __, __, __, A(4), __, __, __},
    {A(1), __, __, __, __, __, __, __, __, __, __, __, A(4), __, __, __}}};

/* Hellenic's own, four of each kind, in E, where its scale has the notes 40, 41, 44, 45, 47, 48 and 50 from 0 to 6.
 * Its wall of fifths folds into 40 to 56 and its chugs into 38 to 49, so both climb from 0 to 5; its lead
 * (the right guitar of GM_RHY_LEAD) folds into 56 to 74, and climbs from 9 to 19, the last an event can hold */
/* Hellenic, chant: power chords in quarters, up the scale from the key note a bar at a time, the bass with them */
static const bm_phrase_t DET_CHANT = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, A(1), __, __, __, A(0), __, __, __, A(1), __, __, __},
    {A(0), __, __, __, A(1), __, __, __, A(2), __, __, __, A(1), __, __, __},
    {A(2), __, __, __, A(3), __, __, __, A(2), __, __, __, A(3), __, __, __},
    {A(3), __, __, __, A(4), __, __, __, A(5), __, __, __, XX, XX, XX, XX}}};
/* Hellenic, hijaz: a lead that sings up the scale, a long note and two short, over the rhythm guitar on I for
 * three bars, then on II */
static const bm_phrase_t DET_HIJAZ = {{0, 0, 0, 1}, 0, {
    {S(14), __, __, __, S(15), __, S(14), __, S(16), __, __, __, S(15), __, S(14), __},
    {S(14), __, __, __, S(15), __, S(16), __, S(17), __, __, __, S(16), __, S(15), __},
    {S(16), __, __, __, S(17), __, S(16), __, S(18), __, __, __, S(17), __, S(16), __},
    {S(17), __, __, __, S(18), __, S(17), __, S(19), __, __, __, XX, XX, XX, XX}}};
/* Hellenic, vigil: the guitars hold a chord a bar, I, II, iv, II, under the organ's slow line; the bass in eighths */
static const bm_phrase_t DET_VIGIL = {{0, 1, 3, 1}, 0, {
    {A(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(1), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(1), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
static const bm_phrase_t DET_VIGIL_LINE = {{0, 1, 3, 1}, 0, {
    {S(4), __, __, __, __, __, __, __, S(5), __, __, __, S(4), __, __, __},
    {S(5), __, __, __, __, __, __, __, S(7), __, __, __, S(5), __, __, __},
    {S(7), __, __, __, __, __, __, __, S(8), __, __, __, S(7), __, __, __},
    {S(8), __, __, __, S(9), __, __, __, S(10), __, __, __, XX, XX, XX, XX}}};
/* Hellenic, pedal: a melody in accents, each with a palm-muted key note after it, up the scale; the last bar open */
static const bm_phrase_t DET_PEDAL = {{0, 0, 0, 0}, 0, {
    {A(0), P(0), A(1), P(0), A(0), P(0), A(1), P(0), A(0), P(0), A(1), P(0), A(2), P(0), A(1), P(0)},
    {A(0), P(0), A(1), P(0), A(2), P(0), A(1), P(0), A(2), P(0), A(3), P(0), A(2), P(0), A(1), P(0)},
    {A(2), P(0), A(3), P(0), A(4), P(0), A(3), P(0), A(4), P(0), A(5), P(0), A(4), P(0), A(3), P(0)},
    {A(3), __, A(3), __, A(4), __, A(4), __, A(5), __, A(5), __, XX, XX, XX, XX}}};
/* Hellenic, swamp: two blows on the key note and a chord held for half a bar, on the scale's second note or its
 * third; the last bar comes down the scale to the key note in quarters */
static const bm_phrase_t DET_SWAMP = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, A(0), __, __, __, A(1), __, __, __, __, __, __, __},
    {A(0), __, __, __, A(0), __, __, __, A(2), __, __, __, __, __, __, __},
    {A(0), __, __, __, A(0), __, __, __, A(1), __, __, __, __, __, __, __},
    {A(3), __, __, __, A(2), __, __, __, A(1), __, __, __, A(0), __, __, __}}};
/* Hellenic, phalanx: chugs in a march's cadence, one that rings, one that stops and four that run, and stabs
 * on the notes over the key note */
static const bm_phrase_t DET_PHALANX = {{0, 0, 0, 0}, 0, {
    {A(0), __, A(0), XX, A(0), P(0), A(0), P(0), A(0), __, A(0), XX, A(0), P(0), A(0), P(0)},
    {A(0), __, A(0), XX, A(0), P(0), A(0), P(0), A(1), __, __, __, A(2), __, A(1), __},
    {A(0), __, A(0), XX, A(0), P(0), A(0), P(0), A(0), __, A(0), XX, A(0), P(0), A(0), P(0)},
    {A(0), __, A(0), XX, A(0), P(0), A(0), P(0), A(3), __, A(2), __, A(1), __, __, __}}};
/* Hellenic, lament: the lead, a half note and two quarters: down from the third, up the chord of vii, down
 * again, and back up to the third, over the rhythm guitar on I, vii, II, I */
static const bm_phrase_t DET_LAMENT = {{0, 6, 1, 0}, 0, {
    {S(16), __, __, __, __, __, __, __, S(15), __, __, __, S(14), __, __, __},
    {S(13), __, __, __, __, __, __, __, S(15), __, __, __, S(17), __, __, __},
    {S(17), __, __, __, __, __, __, __, S(16), __, __, __, S(15), __, __, __},
    {S(14), __, __, __, __, __, __, __, S(15), __, __, __, S(16), __, __, __}}};
/* Hellenic, war: a chord on one and three, four palm-muted sixteenths into each, which the toms play too */
static const bm_phrase_t DET_WAR = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, P(0), P(0), P(0), P(0), A(1), __, __, __, P(0), P(0), P(0), P(0)},
    {A(0), __, __, __, P(0), P(0), P(0), P(0), A(2), __, __, __, A(1), __, __, __},
    {A(0), __, __, __, P(0), P(0), P(0), P(0), A(1), __, __, __, P(0), P(0), P(0), P(0)},
    {A(0), __, __, __, P(0), P(0), P(0), P(0), A(3), __, A(2), __, A(1), __, P(0), P(0)}}};
/* Hellenic's other eight of each kind. Its wall of fifths has an
 * octave and a third, 40 to 56: the scale climbs it from 0 to 9, where 7, 8 and 9 are the key note, the note over it
 * and the third an octave up. The note under the key note is over it on the wall, at 50 (6), and under it on the
 * chugs, at 38 (-1). A chord on the key note, on the note over it, on the fourth or on the note under it has its
 * fifth in the scale; on the scale's other three notes it has not. No pattern has the lead (the right guitar of
 * GM_RHY_LEAD); one has the two guitars in thirds, the paean, where they fold into 50 to 69 and climb from 6 to 17.
 * The organ's line is written from 64, the E over middle C, at 0.
 * A buildup starts its kick and its snare at 0.45 of their level: each of the eight has ten strokes or more of
 * the two in its first bar. A pattern on the chugs has no organ, as the three of Hellenic's first eight that are on
 * them */
/* Hellenic, acropolis: a crawl, the key note struck twice, the third an eighth before the third beat, the note over
 * the key note on it, and the key note for the last beat, or the fourth; the same an octave up from the third bar,
 * where the note over the key note is held to the stop */
static const bm_phrase_t DET_ACROPOLIS = {{0, 0, 0, 0}, 0, {
    {A(0), __, S(0), __, __, __, A(2), __, S(1), __, __, __, A(0), __, __, __},
    {A(0), __, S(0), __, __, __, A(2), __, S(1), __, __, __, A(3), __, __, __},
    {A(7), __, S(7), __, __, __, A(9), __, S(8), __, __, __, A(7), __, __, __},
    {A(7), __, S(7), __, __, __, A(9), __, S(8), __, __, __, XX, XX, XX, XX}}};
/* Hellenic, hasapiko: the key note twice and the note over it, an eighth, a quarter and an eighth, twice a bar,
 * the third for the second bar's last stroke; from the third bar at twice the speed, a sixteenth, an eighth and a
 * sixteenth, the first stroke open and the second palm-muted; the last bar the same on the note over the key note
 * and the third, with two open eighths for its last beat and no stop */
static const bm_phrase_t DET_HASAPIKO = {{0, 0, 0, 1}, 0, {
    {A(0), __, A(0), __, __, __, A(1), __, A(0), __, A(0), __, __, __, A(1), __},
    {A(0), __, A(0), __, __, __, A(1), __, A(0), __, A(0), __, __, __, A(2), __},
    {A(0), P(0), __, A(1), A(0), P(0), __, A(1), A(0), P(0), __, A(1), A(0), P(0), __, A(2)},
    {A(1), P(1), __, A(2), A(1), P(1), __, A(2), A(1), P(1), __, A(2), A(1), __, A(1), __}}};
/* Hellenic, gates: palm-muted eighths on one chord a bar, I, II and I, the first of each bar open, and the third
 * bar's fifth too; in the last bar palm-muted sixteenths on vii, the first open, to the stop */
static const bm_phrase_t DET_GATES = {{0, 1, 0, 6}, 0, {
    {A(0), __, P(0), __, P(0), __, P(0), __, P(0), __, P(0), __, P(0), __, P(0), __},
    {A(1), __, P(1), __, P(1), __, P(1), __, P(1), __, P(1), __, P(1), __, P(1), __},
    {A(0), __, P(0), __, P(0), __, P(0), __, A(0), __, P(0), __, P(0), __, P(0), __},
    {A(6), P(6), P(6), P(6), P(6), P(6), P(6), P(6), P(6), P(6), P(6), P(6), XX, XX, XX, XX}}};
/* Hellenic, paean: the two guitars in thirds on a trumpet's call, a dotted eighth, a sixteenth and a quarter, twice
 * a bar: the root of I twice and its third, the root twice and its fifth; the third twice and the fifth, the third
 * twice and the octave; the first bar's two calls on II; then the third of II twice and its fifth, and II's
 * octave for a beat before the stop */
static const bm_phrase_t DET_PAEAN = {{0, 0, 1, 1}, 0, {
    {T(7), __, __, T(7), T(9), __, __, __, T(7), __, __, T(7), T(11), __, __, __},
    {T(9), __, __, T(9), T(11), __, __, __, T(9), __, __, T(9), T(14), __, __, __},
    {T(8), __, __, T(8), T(10), __, __, __, T(8), __, __, T(8), T(12), __, __, __},
    {T(10), __, __, T(10), T(12), __, __, __, T(15), __, __, __, XX, XX, XX, XX}}};
/* Hellenic, anabasis: a chord a bar, struck on one and four times in eighths from the eighth before three, up the
 * wall: I, iv, vii, and II an octave up, which stops after the third of those four */
static const bm_phrase_t DET_ANABASIS = {{0, 3, 6, 1}, 0, {
    {A(0), __, __, __, __, __, S(0), __, S(0), __, S(0), __, S(0), __, __, __},
    {A(3), __, __, __, __, __, S(3), __, S(3), __, S(3), __, S(3), __, __, __},
    {A(6), __, __, __, __, __, S(6), __, S(6), __, S(6), __, S(6), __, __, __},
    {A(8), __, __, __, __, __, S(8), __, S(8), __, S(8), __, XX, XX, XX, XX}}};
/* Hellenic, aegean: a tremolo riff: two eighths up the scale to a note held for a beat, a step back for a beat,
 * then the note over the held one and the held one, in eighths. From the key note twice, where the second bar's
 * last eighth is the fifth, and from the fourth; from the octave the last two eighths are the held note and the
 * note under it, the wall's top being that held note. No stop */
static const bm_phrase_t DET_AEGEAN = {{0, 0, 3, 0}, 0, {
    {T(0), __, T(1), __, T(2), __, __, __, T(1), __, __, __, T(3), __, T(2), __},
    {T(0), __, T(1), __, T(2), __, __, __, T(1), __, __, __, T(3), __, T(4), __},
    {T(3), __, T(4), __, T(5), __, __, __, T(4), __, __, __, T(6), __, T(5), __},
    {T(7), __, T(8), __, T(9), __, __, __, T(8), __, __, __, T(9), __, T(8), __}}};
/* Hellenic, charybdis: a gallop on the key note that the chord on the note over it swallows, a beat more each
 * bar: its last beat, its last two, its last three; then three beats of that chord in tremolo and a stop */
static const bm_phrase_t DET_CHARYBDIS = {{0, 0, 0, 1}, 0, {
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(1), __, __, __},
    {A(0), __, P(0), P(0), A(0), __, P(0), P(0), A(1), __, __, __, __, __, __, __},
    {A(0), __, P(0), P(0), A(1), __, __, __, __, __, __, __, __, __, __, __},
    {T(1), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* Hellenic, colossus: the key note for a beat, an answer struck three times, two eighths and a quarter, and two
 * palm-muted sixteenths and an eighth on the key note; the answer strides wider each bar: the note over the key
 * note, the fourth, the note under the octave, then the octave, where the guitars stop */
static const bm_phrase_t DET_COLOSSUS = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, A(1), __, A(1), __, S(1), __, __, __, P(0), P(0), A(0), __},
    {A(0), __, __, __, A(3), __, A(3), __, S(3), __, __, __, P(0), P(0), A(0), __},
    {A(0), __, __, __, A(6), __, A(6), __, S(6), __, __, __, P(0), P(0), A(0), __},
    {A(0), __, __, __, A(7), __, A(7), __, S(7), __, __, __, XX, XX, XX, XX}}};
/* Hellenic, pyrrhic: a war dance in sevens, a stroke after three, two and two sixteenths, twice, and one more two
 * to end the bar: the key note, but the note over it on the second two of each seven; the bar's last stroke is the
 * third in the second bar, and in the fourth the low note under the key note has the second seven's two twos */
static const bm_phrase_t DET_PYRRHIC = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, A(0), __, A(1), __, A(0), __, __, A(0), __, A(1), __, A(0), __},
    {A(0), __, __, A(0), __, A(1), __, A(0), __, __, A(0), __, A(1), __, A(2), __},
    {A(0), __, __, A(0), __, A(1), __, A(0), __, __, A(0), __, A(1), __, A(0), __},
    {A(0), __, __, A(0), __, A(1), __, A(0), __, __, A(-1), __, A(-1), __, A(0), __}}};
/* Hellenic, styx: a wall of tremolo, three chords a bar, a quarter and two dotted quarters: the key note, the note
 * over it and the key note again, or the third in the second bar; in the fourth bar the key note, the note under
 * its octave and the note over its octave */
static const bm_phrase_t DET_STYX = {{0, 0, 0, 0}, 0, {
    {T(0), __, __, __, T(1), __, __, __, __, __, T(0), __, __, __, __, __},
    {T(0), __, __, __, T(1), __, __, __, __, __, T(2), __, __, __, __, __},
    {T(0), __, __, __, T(1), __, __, __, __, __, T(0), __, __, __, __, __},
    {T(0), __, __, __, T(6), __, __, __, __, __, T(8), __, __, __, __, __}}};
/* Hellenic, orphic: a chord a bar, struck on one, on three and an eighth after three, on iv, I, vii and I; under the
 * organ's hymn, a dotted quarter and an eighth twice a bar: the fifth of iv, the note over it, the fifth again and
 * down to its third; the key note, the note under it, the key note and up to its third; down the chord of vii from
 * its fifth to its root and back to its third; then the fifth, the note under the key note and the key note, held
 * for half a bar */
static const bm_phrase_t DET_ORPHIC = {{3, 0, 6, 0}, 0, {
    {A(3), __, __, __, __, __, __, __, S(3), __, S(3), __, __, __, __, __},
    {A(0), __, __, __, __, __, __, __, S(0), __, S(0), __, __, __, __, __},
    {A(6), __, __, __, __, __, __, __, S(6), __, S(6), __, __, __, __, __},
    {A(0), __, __, __, __, __, __, __, S(0), __, S(0), __, __, __, __, __}}};
static const bm_phrase_t DET_ORPHIC_LINE = {{3, 0, 6, 0}, 0, {
    {S(7), __, __, __, __, __, S(8), __, S(7), __, __, __, __, __, S(5), __},
    {S(7), __, __, __, __, __, S(6), __, S(7), __, __, __, __, __, S(9), __},
    {S(10), __, __, __, __, __, S(8), __, S(6), __, __, __, __, __, S(8), __},
    {S(4), __, __, __, __, __, S(6), __, S(7), __, __, __, __, __, __, __}}};
/* Hellenic, hydra: two bursts of seven sixteenths a bar, every third one open and the others palm-muted: on the key
 * note and on the fourth, or on the low note under the key note in the second bar; in the fourth bar one burst,
 * then that low note and the note over the key note for a beat each */
static const bm_phrase_t DET_HYDRA = {{0, 0, 0, 0}, 0, {
    {A(0), P(0), P(0), A(0), P(0), P(0), A(0), __, A(3), P(3), P(3), A(3), P(3), P(3), A(3), __},
    {A(0), P(0), P(0), A(0), P(0), P(0), A(0), __, A(-1), P(-1), P(-1), A(-1), P(-1), P(-1), A(-1), __},
    {A(0), P(0), P(0), A(0), P(0), P(0), A(0), __, A(3), P(3), P(3), A(3), P(3), P(3), A(3), __},
    {A(0), P(0), P(0), A(0), P(0), P(0), A(0), __, A(-1), __, __, __, A(1), __, __, __}}};
/* Hellenic, embaterion: a march in anapests, two palm-muted eighths and a chord held for a beat, twice a bar: on
 * I, on I with II for its second chord, on II, then on I once, with a beat each of the note under the octave and of
 * the octave */
static const bm_phrase_t DET_EMBATERION = {{0, 0, 1, 0}, 0, {
    {P(0), __, P(0), __, A(0), __, __, __, P(0), __, P(0), __, A(0), __, __, __},
    {P(0), __, P(0), __, A(0), __, __, __, P(0), __, P(0), __, A(1), __, __, __},
    {P(1), __, P(1), __, A(1), __, __, __, P(1), __, P(1), __, A(1), __, __, __},
    {P(0), __, P(0), __, A(0), __, __, __, A(6), __, __, __, A(7), __, __, __}}};
/* Hellenic, cyclops: a stomp: the key note, two palm-muted sixteenths and the low note under it for a beat, then
 * the key note twice, an eighth and a quarter, and a breath for the bar's last eighth; the note over the key note
 * for the second bar's last chord; in the fourth bar the low note twice and the key note twice, in eighths, with
 * no breath */
static const bm_phrase_t DET_CYCLOPS = {{0, 0, 0, 0}, 0, {
    {A(0), __, P(0), P(0), A(-1), __, __, __, A(0), __, A(0), __, __, __, XX, XX},
    {A(0), __, P(0), P(0), A(-1), __, __, __, A(0), __, A(1), __, __, __, XX, XX},
    {A(0), __, P(0), P(0), A(-1), __, __, __, A(0), __, A(0), __, __, __, XX, XX},
    {A(0), __, P(0), P(0), A(-1), __, __, __, A(-1), __, A(-1), __, A(0), __, A(0), __}}};
/* Hellenic, triumph: a bounce: a chord, a palm-muted sixteenth into its second stroke, and after the half bar a
 * stroke, two palm-muted sixteenths and a stroke; the same on I, vii, iv and II */
static const bm_phrase_t DET_TRIUMPH = {{0, 6, 3, 1}, 0, {
    {A(0), __, __, P(0), A(0), __, __, __, A(0), __, P(0), P(0), A(0), __, __, __},
    {A(6), __, __, P(6), A(6), __, __, __, A(6), __, P(6), P(6), A(6), __, __, __},
    {A(3), __, __, P(3), A(3), __, __, __, A(3), __, P(3), P(3), A(3), __, __, __},
    {A(1), __, __, P(1), A(1), __, __, __, A(1), __, P(1), P(1), A(1), __, __, __}}};
/* Hellenic, labyrinth: the key note on one and on two, a leap through the note under the octave, for a sixteenth,
 * to the octave, held to the fourth beat, and the key note on four; the note over the octave in the octave's place
 * in the second bar; in the fourth bar the fourth beat is the note over the octave */
static const bm_phrase_t DET_LABYRINTH = {{0, 0, 0, 0}, 0, {
    {A(0), __, __, __, A(0), __, A(6), S(7), __, __, __, __, A(0), __, __, __},
    {A(0), __, __, __, A(0), __, A(6), S(8), __, __, __, __, A(0), __, __, __},
    {A(0), __, __, __, A(0), __, A(6), S(7), __, __, __, __, A(0), __, __, __},
    {A(0), __, __, __, A(0), __, A(6), S(7), __, __, __, __, A(8), __, __, __}}};

/* DSBM's own, four of each kind, in A minor, on i, iv, v and bVI alone, but for choke's stabs on B flat,
 * the one exception: its relative major reads as happy.
 * No voice in any: its singer has the VERSE, the
 * CHORUS and a BLAST (bar_start()). Its wall of fifths folds into 40 to 56, E to G sharp: A is 0, the F and the E
 * under it -2 and -3. Its chugs fold into 38 to 49, with D at the bottom: F, E and D come down from 5 to 3. Its
 * lead (the right guitar of GM_RHY_LEAD) folds into 56 to 74 and comes down from 16, and an ART_ARP note is the
 * recorded clean guitar in any row. All eight have the piano, which is in front in this preset: two rows tried
 * without it read -11.2 to -12.1 dB a bar, where the BREAK is at -10.3 */
/* DSBM, walk: a chord held for half a bar, then four palm-muted eighths that walk, the bass with them: up and
 * back on i, up to iv, a step down and back on iv, then v, struck in eighths. Lifelover's bass walk */
static const bm_phrase_t DET_WALK = {{0, 0, 3, 4}, 0, {
    {A(0), __, __, __, __, __, __, __, P(0), __, P(1), __, P(2), __, P(1), __},
    {A(0), __, __, __, __, __, __, __, P(0), __, P(1), __, P(2), __, P(2), __},
    {A(3), __, __, __, __, __, __, __, P(3), __, P(2), __, P(3), __, P(3), __},
    {A(4), __, A(4), __, A(4), __, A(4), __, A(4), __, A(4), __, XX, XX, XX, XX}}};
/* DSBM, keys: two bars of the clean guitar's arpeggios under the piano, on i and bVI, then the band's tremolo
 * on iv and v */
static const bm_phrase_t DET_KEYS = {{0, 5, 3, 4}, 0, {
    {R(7), __, R(9), __, R(11), __, R(9), __, R(7), __, R(9), __, R(11), __, R(9), __},
    {R(5), __, R(7), __, R(9), __, R(7), __, R(5), __, R(7), __, R(9), __, R(7), __},
    {T(3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(4), __, __, __, __, __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* DSBM, pound: a chord with each kick of its d-beat, a bar each of i, the bVI under it, iv and v */
static const bm_phrase_t DET_POUND = {{0, 5, 3, 4}, 0, {
    {A(0), __, __, A(0), __, A(0), __, __, A(0), __, __, A(0), __, A(0), __, __},
    {A(-2), __, __, A(-2), __, A(-2), __, __, A(-2), __, __, A(-2), __, A(-2), __, __},
    {A(3), __, __, A(3), __, A(3), __, __, A(3), __, __, A(3), __, A(3), __, __},
    {A(4), __, __, A(4), __, A(4), __, __, A(4), __, __, A(4), XX, XX, XX, XX}}};
/* DSBM, mourn: a tremolo lead over the rhythm guitar, three quarters down the scale and a hold, each bar from
 * where the last one ended: C, B, A over i, A, G, F over bVI, F, E, D over iv, then E, D, B over v */
static const bm_phrase_t DET_MOURN = {{0, 5, 3, 4}, 0, {
    {T(16), __, __, __, T(15), __, __, __, T(14), __, __, __, __, __, __, __},
    {T(14), __, __, __, T(13), __, __, __, T(12), __, __, __, __, __, __, __},
    {T(12), __, __, __, T(11), __, __, __, T(10), __, __, __, __, __, __, __},
    {T(11), __, __, __, T(10), __, __, __, T(8), __, __, __, XX, XX, XX, XX}}};
/* DSBM, choke: palm-muted eighths on the low E, the key's v, an accent on each bar's one, for three bars; then
 * stabs in quarters on A and B flat, as Lifelover's "Nackskott" has them. A first, on one and three, where the
 * piano strikes its notes of i */
static const bm_phrase_t DET_CHOKE = {{4, 4, 4, 0}, 0, {
    {A(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __},
    {A(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __},
    {A(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __, P(-3), __},
    {A(0), __, __, __, C(1), __, __, __, A(0), __, __, __, C(1), __, __, __}}};
/* DSBM, drag: a chord rings for three beats and is struck again on the fourth: i, the bVI under it, iv, and v
 * at the bottom of the guitars */
static const bm_phrase_t DET_DRAG = {{0, 5, 3, 4}, 0, {
    {A(0), __, __, __, __, __, __, __, __, __, __, __, S(0), __, __, __},
    {A(-2), __, __, __, __, __, __, __, __, __, __, __, S(-2), __, __, __},
    {A(3), __, __, __, __, __, __, __, __, __, __, __, S(3), __, __, __},
    {A(-3), __, __, __, __, __, __, __, __, __, __, __, S(-3), __, __, __}}};
/* DSBM, sink: low open chords in quarters, a bar of F and a bar of E, twice, the last quarter down to D, the
 * lowest the guitars have: bVI and v, the semitone of Burzum's "Dunkelheit" */
static const bm_phrase_t DET_SINK = {{5, 4, 5, 4}, 0, {
    {A(5), __, __, __, A(5), __, __, __, A(5), __, __, __, A(5), __, __, __},
    {A(4), __, __, __, A(4), __, __, __, A(4), __, __, __, A(4), __, __, __},
    {A(5), __, __, __, A(5), __, __, __, A(5), __, __, __, A(5), __, __, __},
    {A(4), __, __, __, A(4), __, __, __, A(4), __, __, __, A(3), __, __, __}}};
/* DSBM, burst: a wall of tremolo, a chord a bar, i, the bVI under it, and v for two bars */
static const bm_phrase_t DET_BURST = {{0, 5, 4, 4}, 0, {
    {T(0), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(-2), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(-3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {T(-3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __}}};

/* DSBM's other eight of each kind.
 * On i, iv, v and bVI alone, with no voice, no lead, no two guitars in thirds and no guitar an octave up. A chord
 * that is struck is one of the four: on A, D, E or F, and so are the tremor's bursts. A line in tremolo falls by
 * scale steps (the sigh leaps from one of its sighs to the next), and B is in it for an eighth at the most: the
 * guitars play a note with its fifth, and B's fifth is F sharp, which the scale has not. The wall comes down F3, E3
 * and D3 from 5 to 3, and has A2 at 0 and F2 and E2 at -2 and -3; the chugs have A2 at 0 and F2, E2 and D2 from 5
 * to 3. The recorded clean guitar (ART_ARP) folds into 48 to 74: E3 at 4, A3 at 7, and up the scale to D5 at 17.
 * All sixteen have the piano, and every breakdown has the guitars on the amp: with no guitar, or with the clean
 * guitar alone, a breakdown is not the heavy one a tap of SEL is for.
 * A buildup starts its kick and its snare at 0.45 of their level: each of the eight has five strokes or more of the
 * two in its first bar */
/* DSBM, tremor: the wall in tremolo for a beat and a rest of a beat, which the toms fill, twice a bar: the bar's
 * chord, and on three the chord under it: A and F over i, E and D over v, twice. No stop at its end */
static const bm_phrase_t DET_TREMOR = {{0, 4, 0, 4}, 0, {
    {T(0), __, __, __, XX, XX, XX, XX, T(-2), __, __, __, XX, XX, XX, XX},
    {T(4), __, __, __, XX, XX, XX, XX, T(3), __, __, __, XX, XX, XX, XX},
    {T(0), __, __, __, XX, XX, XX, XX, T(-2), __, __, __, XX, XX, XX, XX},
    {T(4), __, __, __, XX, XX, XX, XX, T(3), __, __, __, XX, XX, XX, XX}}};
/* DSBM, hush: the clean guitar alone of the guitars. A chord's notes come down, a quarter and two eighths, twice
 * a bar: E, C, A over i; E, B, G over v; F, C, A over bVI. Over v again six eighths, E, B, G, E, B, G, and a stop */
static const bm_phrase_t DET_HUSH = {{0, 4, 5, 4}, 0, {
    {R(11), __, __, __, R(9), __, R(7), __, R(11), __, __, __, R(9), __, R(7), __},
    {R(11), __, __, __, R(8), __, R(6), __, R(11), __, __, __, R(8), __, R(6), __},
    {R(12), __, __, __, R(9), __, R(7), __, R(12), __, __, __, R(9), __, R(7), __},
    {R(11), __, R(8), __, R(6), __, R(4), __, R(8), __, R(6), __, XX, XX, XX, XX}}};
/* DSBM, cascade: three chords down DSBM's four, two eighths and one held to the bar's end, from a chord lower
 * each bar: F, E, D; E, D, A; D, A, F; then A, F, E, which is held for two beats before the stop. The bar's chord
 * is the one held: iv, i, bVI, v */
static const bm_phrase_t DET_CASCADE = {{3, 0, 5, 4}, 0, {
    {S(5), __, S(4), __, A(3), __, __, __, __, __, __, __, __, __, __, __},
    {S(4), __, S(3), __, A(0), __, __, __, __, __, __, __, __, __, __, __},
    {S(3), __, S(0), __, A(-2), __, __, __, __, __, __, __, __, __, __, __},
    {S(0), __, S(-2), __, A(-3), __, __, __, __, __, __, __, XX, XX, XX, XX}}};
/* DSBM, falter: one chord a bar on a strum: on one, on two, on the eighth after it and on four; i, iv and i,
 * then v at the bottom of the guitars, where the stop takes the fourth stroke's place */
static const bm_phrase_t DET_FALTER = {{0, 3, 0, 4}, 0, {
    {A(0), __, __, __, S(0), __, S(0), __, __, __, __, __, S(0), __, __, __},
    {A(3), __, __, __, S(3), __, S(3), __, __, __, __, __, S(3), __, __, __},
    {A(0), __, __, __, S(0), __, S(0), __, __, __, __, __, S(0), __, __, __},
    {A(-3), __, __, __, S(-3), __, S(-3), __, __, __, __, __, XX, XX, XX, XX}}};
/* DSBM, hollow: no guitar at first, over the bass in eighths: the bar's chord on four alone, then on three and
 * four, then on two, three and four, then on every beat, with no stop at its end; iv, bVI, i, v */
static const bm_phrase_t DET_HOLLOW = {{3, 5, 0, 4}, 0, {
    {XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, XX, A(3), __, __, __},
    {XX, XX, XX, XX, XX, XX, XX, XX, A(5), __, __, __, S(5), __, __, __},
    {XX, XX, XX, XX, A(0), __, __, __, S(0), __, __, __, S(0), __, __, __},
    {A(4), __, __, __, S(4), __, __, __, S(4), __, __, __, S(4), __, __, __}}};
/* DSBM, embers: the bar's chord struck on one, and from two the clean guitar: three notes of the chord coming
 * down, two eighths and one held to the bar's end: A, F, D and D, A, F over iv; C, A, E over i. Over v, whose chord
 * is at the bottom of the guitars, the clean guitar has B, G, E, the E held for a beat before the stop */
static const bm_phrase_t DET_EMBERS = {{3, 3, 0, 4}, 0, {
    {A(3), __, __, __, R(14), __, R(12), __, R(10), __, __, __, __, __, __, __},
    {A(3), __, __, __, R(17), __, R(14), __, R(12), __, __, __, __, __, __, __},
    {A(0), __, __, __, R(16), __, R(14), __, R(11), __, __, __, __, __, __, __},
    {A(-3), __, __, __, R(15), __, R(13), __, R(11), __, __, __, XX, XX, XX, XX}}};
/* DSBM, plunge: a run in tremolo, four eighths down the scale to a note held for half a bar: from E to the root
 * of i, from C to the root of bVI, and the first again; then three eighths from A down to the root of v at the
 * bottom of the guitars, held for a beat and a half before the stop */
static const bm_phrase_t DET_PLUNGE = {{0, 5, 0, 4}, 0, {
    {T(4), __, T(3), __, T(2), __, T(1), __, T(0), __, __, __, __, __, __, __},
    {T(2), __, T(1), __, T(0), __, T(-1), __, T(-2), __, __, __, __, __, __, __},
    {T(4), __, T(3), __, T(2), __, T(1), __, T(0), __, __, __, __, __, __, __},
    {T(0), __, T(-1), __, T(-2), __, T(-3), __, __, __, __, __, XX, XX, XX, XX}}};
/* DSBM, gasp: the bar's chord four times in eighths, a breath of a beat, and the next bar's chord twice in
 * eighths: i, iv, bVI, v, up the guitars from A to D and to F, then down to E; in the last bar the four eighths
 * and a breath of two beats */
static const bm_phrase_t DET_GASP = {{0, 3, 5, 4}, 0, {
    {A(0), __, S(0), __, S(0), __, S(0), __, XX, XX, XX, XX, S(3), __, S(3), __},
    {A(3), __, S(3), __, S(3), __, S(3), __, XX, XX, XX, XX, S(5), __, S(5), __},
    {A(5), __, S(5), __, S(5), __, S(5), __, XX, XX, XX, XX, S(4), __, S(4), __},
    {A(4), __, S(4), __, S(4), __, S(4), __, XX, XX, XX, XX, XX, XX, XX, XX}}};
/* DSBM, numb: three palm-muted strokes a dotted eighth apart, from one, and the chord on three, held to the bar's
 * end: i, iv, iv, i */
static const bm_phrase_t DET_NUMB = {{0, 3, 3, 0}, 0, {
    {P(0), __, __, P(0), __, __, P(0), __, A(0), __, __, __, __, __, __, __},
    {P(3), __, __, P(3), __, __, P(3), __, A(3), __, __, __, __, __, __, __},
    {P(3), __, __, P(3), __, __, P(3), __, A(3), __, __, __, __, __, __, __},
    {P(0), __, __, P(0), __, __, P(0), __, A(0), __, __, __, __, __, __, __}}};
/* DSBM, stagger: one chord a bar on a limp: on one, on the eighth after two and on the eighth after three; iv, i,
 * iv and v */
static const bm_phrase_t DET_STAGGER = {{3, 0, 3, 4}, 0, {
    {A(3), __, __, __, __, __, S(3), __, __, __, S(3), __, __, __, __, __},
    {A(0), __, __, __, __, __, S(0), __, __, __, S(0), __, __, __, __, __},
    {A(3), __, __, __, __, __, S(3), __, __, __, S(3), __, __, __, __, __},
    {A(4), __, __, __, __, __, S(4), __, __, __, S(4), __, __, __, __, __}}};
/* DSBM, sigh: a line in tremolo, two sighs a bar, each a dotted quarter and the note under it for an eighth: D to
 * C and G to F over bVI; G to F and E to D over iv; F to E and D to C over i; A to G and F to E over v, at the
 * bottom of the guitars. Each ends on a note of the bar's chord */
static const bm_phrase_t DET_SIGH = {{5, 3, 0, 4}, 0, {
    {T(3), __, __, __, __, __, T(2), __, T(-1), __, __, __, __, __, T(-2), __},
    {T(6), __, __, __, __, __, T(5), __, T(4), __, __, __, __, __, T(3), __},
    {T(5), __, __, __, __, __, T(4), __, T(3), __, __, __, __, __, T(2), __},
    {T(0), __, __, __, __, __, T(-1), __, T(-2), __, __, __, __, __, T(-3), __}}};
/* DSBM, slump: the chord struck slower each bar: i four times, in quarters, then twice, in halves; then bVI once
 * and v once, each held for its bar */
static const bm_phrase_t DET_SLUMP = {{0, 0, 5, 4}, 0, {
    {A(0), __, __, __, S(0), __, __, __, S(0), __, __, __, S(0), __, __, __},
    {A(0), __, __, __, __, __, __, __, S(0), __, __, __, __, __, __, __},
    {A(-2), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {A(-3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __}}};
/* DSBM, turns: the wall and the clean guitar take turns, a bar each. The wall holds a chord, iv and then v at the
 * bottom of the guitars; after each the clean guitar comes down the chord of i in eighths: A, E, C, A twice; the
 * second time A, E, C, A and then E, C, A, E */
static const bm_phrase_t DET_TURNS = {{3, 0, 4, 0}, 0, {
    {A(3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {R(14), __, R(11), __, R(9), __, R(7), __, R(14), __, R(11), __, R(9), __, R(7), __},
    {A(-3), __, __, __, __, __, __, __, __, __, __, __, __, __, __, __},
    {R(14), __, R(11), __, R(9), __, R(7), __, R(11), __, R(9), __, R(7), __, R(4), __}}};
/* DSBM, knell: a low open chord on one and on two, a palm-muted stroke on the eighth after three and the chord
 * again on the eighth after four; down the chugs a bar at a time: i, bVI, v and iv, the lowest they have */
static const bm_phrase_t DET_KNELL = {{0, 5, 4, 3}, 0, {
    {A(0), __, __, __, A(0), __, __, __, __, __, P(0), __, __, __, A(0), __},
    {A(5), __, __, __, A(5), __, __, __, __, __, P(5), __, __, __, A(5), __},
    {A(4), __, __, __, A(4), __, __, __, __, __, P(4), __, __, __, A(4), __},
    {A(3), __, __, __, A(3), __, __, __, __, __, P(3), __, __, __, A(3), __}}};
/* DSBM, shudder: the bar's chord in tremolo for half a bar, then struck twice, on three and an eighth after it,
 * and left to ring: iv for two bars and i for two */
static const bm_phrase_t DET_SHUDDER = {{3, 3, 0, 0}, 0, {
    {T(3), __, __, __, __, __, __, __, A(3), __, S(3), __, __, __, __, __},
    {T(3), __, __, __, __, __, __, __, A(3), __, S(3), __, __, __, __, __},
    {T(0), __, __, __, __, __, __, __, A(0), __, S(0), __, __, __, __, __},
    {T(0), __, __, __, __, __, __, __, A(0), __, S(0), __, __, __, __, __}}};
/* DSBM, nocturne: the bar's chord struck on one and on two and left to ring under the piano's eighths: i and iv,
 * then bVI and v at the bottom of the guitars */
static const bm_phrase_t DET_NOCTURNE = {{0, 3, 5, 4}, 0, {
    {A(0), __, __, __, S(0), __, __, __, __, __, __, __, __, __, __, __},
    {A(3), __, __, __, S(3), __, __, __, __, __, __, __, __, __, __, __},
    {A(-2), __, __, __, S(-2), __, __, __, __, __, __, __, __, __, __, __},
    {A(-3), __, __, __, S(-3), __, __, __, __, __, __, __, __, __, __, __}}};

/* Each preset's rows are in the order of the number en_test_detour() takes */
static const bm_det_t DET_BANK[2][DET_N] = {
{ /* buildups */
    /* Raw's climb: a snare roll that doubles bar by bar, a stop */
    {1u << SUB_RAW, DS_SKANK, 0,
     {100, 90, 100, 100, 16, 60, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_CLIMB, &DET_CLIMB_LINE,
     {{0x1111u, 0x1111u, 0, 0x0001u}, {0x1111u, 0x5555u, 0, 0}, {0x1111u, 0xFFFFu, 0, 0}, {0x0555u, 0x0FFFu, 0, 0}}},
    /* Raw, hits: a kick with each chord and a crash with those on a beat, the hat counting quarters, then eighths;
     * in the last bar the snare with the kick */
    {1u << SUB_RAW, DS_SKANK, 0,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_HITS, 0,
     {{0x0001u, 0, 0x1111u, 0x0001u}, {0x0101u, 0, 0x1111u, 0x0101u}, {0x1111u, 0, 0x5555u, 0x1111u}, {0x0555u, 0x0555u, 0, 0x0111u}}},
    /* Raw, toll: a kick roll all through under the ride, the snare in the last bar only */
    {1u << SUB_RAW, DS_SKANK, 0,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_TOLL, 0,
     {{0xFFFFu, 0, 0x1111u, 0x0001u}, {0xFFFFu, 0, 0x1111u, 0}, {0xFFFFu, 0, 0x1111u, 0x0001u}, {0x0FFFu, 0x0555u, 0, 0x0001u}}},
    /* Raw, gather: half time, a skank, a blast */
    {1u << SUB_RAW, DS_BLAST, 0,
     {100, 0, 100, 100, 16, 70, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_GATHER, 0,
     {{0x0401u, 0x0100u, 0x1111u, 0x0001u}, {0x1111u, 0x4444u, 0x5555u, 0}, {0x5555u, 0xAAAAu, 0x5555u, 0x0001u}, {0x0555u, 0x0AAAu, 0x0555u, 0}}},
    /* Raw, raid: its d-beat from the first bar under the ride in eighths, the kick twice on one and on three in the
     * third bar; then a bar of skank, a crash on each quarter */
    {1u << SUB_RAW, DS_DBEAT, 0,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_RAID, 0,
     {{0x0949u, 0x1010u, 0x5555u, 0x0001u}, {0x2949u, 0x1010u, 0x5555u, 0}, {0x2B4Bu, 0x1010u, 0x5555u, 0x0001u}, {0x1111u, 0x4444u, 0, 0x1111u}}},
    /* Raw, toms: the kick in quarters under toms, one between each two of its strokes, then two between every
     * other two, then two or three to a beat, then a roll; a crash on each bar */
    {1u << SUB_RAW, DS_DOOM, 0xFFFFu,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_TOMS, 0,
     {{0x1111u, 0x4444u, 0, 0x0001u}, {0x1111u, 0xC4C4u, 0, 0x0001u}, {0x1111u, 0xDCDCu, 0, 0x0001u}, {0x0111u, 0x0FFFu, 0, 0x0001u}}},
    /* Raw, thrash: the kick on one and three and the snare on two and four under the ride in eighths, the kick
     * twice, then a skank, then the kick, the snare and the ride together in eighths */
    {1u << SUB_RAW, DS_SKANK, 0,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_THRASH, 0,
     {{0x0101u, 0x1010u, 0x5555u, 0x0001u}, {0x0505u, 0x1010u, 0x5555u, 0}, {0x1111u, 0x4444u, 0x5555u, 0x0001u}, {0x0555u, 0x0555u, 0x0555u, 0}}},
    /* Raw, rise: half time, the snare on three under the ride, over the kick in quarters, in eighths, in
     * sixteenths; a snare roll on the last bar's third beat */
    {1u << SUB_RAW, DS_BLAST, 0,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_TWIN3, BM_DRONE_LAMENT, 1, 0},
     &DET_RISE, 0,
     {{0x1111u, 0x0100u, 0x1111u, 0x0001u}, {0x5555u, 0x0100u, 0x1111u, 0}, {0xFFFFu, 0x0100u, 0x5555u, 0x0001u}, {0x0FFFu, 0x0F00u, 0, 0}}},
    /* Raw, hunger: a blast from the first bar, which the buildup's swell brings up; a double kick under it from
     * the third */
    {1u << SUB_RAW, DS_BLAST, 0,
     {100, 0, 100, 100, 16, 70, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_HUNGER, 0,
     {{0x5555u, 0xAAAAu, 0x1111u, 0x0001u}, {0x5555u, 0xAAAAu, 0x1111u, 0}, {0xFFFFu, 0xAAAAu, 0x5555u, 0x0001u}, {0x0FFFu, 0x0AAAu, 0x0555u, 0}}},
    /* Raw, crawl: a kick with each chug and the snare with the stabs on two and four, the ride in quarters, then in
     * eighths, a kick roll on the third bar's last beat; the kick, the snare and a crash with each stab of the last bar */
    {1u << SUB_RAW, DS_SKANK, 0,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_CRAWL, 0,
     {{0x0505u, 0x1010u, 0x1111u, 0x0001u}, {0x0505u, 0x1010u, 0x5555u, 0}, {0xF505u, 0x1010u, 0x5555u, 0x0001u}, {0x0111u, 0x0111u, 0, 0x0111u}}},
    /* Raw, march: the snare marches, a stroke and two quick ones, on two and four, then on every beat, over the
     * kick on one and three, then in quarters; then a roll */
    {1u << SUB_RAW, DS_SKANK, 0,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_LYRICAL, 1, 0},
     &DET_MARCH, 0,
     {{0x0101u, 0xD0D0u, 0, 0x0001u}, {0x0101u, 0xDDDDu, 0, 0}, {0x1111u, 0xDDDDu, 0, 0x0001u}, {0x0111u, 0x0FFFu, 0, 0}}},
    /* Raw, charge: a kick with each palm-muted note and the snare with the chords, on two and four, then on every
     * beat, and under the ride in the third bar; then a kick roll under the snare in eighths, which go on through
     * the guitars' stop, and a crash on each quarter before it */
    {1u << SUB_RAW, DS_GALLOP, 0,
     {100, 0, 100, 100, 16, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_CHARGE, 0,
     {{0x3333u, 0x4040u, 0, 0x0001u}, {0x3333u, 0x4444u, 0, 0}, {0x3333u, 0x4444u, 0x5555u, 0x0001u}, {0xFFFFu, 0x5555u, 0, 0x0111u}}},
    /* Cradle, gallop: the kick gallops with the guitars, the snare on two and four, then in quarters, then in eighths */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 90, 100, 100, 10, 60, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_GALLOP, &DET_GALLOP_LINE,
     {{0xDDDDu, 0x1010u, 0x1111u, 0x0001u}, {0xDDDDu, 0x1010u, 0x1111u, 0}, {0xDDDDu, 0x1111u, 0x1111u, 0x0001u}, {0x05DDu, 0x0555u, 0, 0}}},
    /* Cradle, fanfare: a kick with each hit and a crash on each bar, a tom roll from the second bar */
    {1u << SUB_CRADLE, DS_GALLOP, 0xFFFFu,
     {100, 100, 100, 100, 10, 60, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_FANFARE, &DET_FANFARE_LINE,
     {{0x1041u, 0, 0, 0x0001u}, {0x5041u, 0x1111u, 0, 0x0001u}, {0x5249u, 0x5555u, 0, 0x0001u}, {0x0555u, 0x0FFFu, 0, 0x0001u}}},
    /* Cradle, dread: a blast from the first bar, which the buildup's swell brings up */
    {1u << SUB_CRADLE, DS_BLAST, 0,
     {100, 96, 100, 100, 15, 78, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_DREAD, 0,
     {{0xFFFFu, 0x5555u, 0x5555u, 0x0001u}, {0xFFFFu, 0x5555u, 0x5555u, 0}, {0xFFFFu, 0x5555u, 0x5555u, 0x0001u}, {0x0FFFu, 0x0555u, 0x0555u, 0}}},
    /* Cradle, run: a double kick in eighths, then in sixteenths, the snare on two and four */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 90, 100, 100, 10, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_RUN, 0,
     {{0x5555u, 0x1010u, 0x1111u, 0x0001u}, {0x5555u, 0x1010u, 0x1111u, 0}, {0xFFFFu, 0x1010u, 0x1111u, 0x0001u}, {0x0FFFu, 0x0510u, 0, 0}}},
    /* Cradle, overture: a kick with each chord under the ride in quarters, and the snare with the palm-muted note
     * before the third beat and before the next bar, then before every beat, then with a second stroke before the
     * third beat and before the next bar; in the last bar no ride, two strokes before the third beat and before the
     * fourth, and a roll on the fourth */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 96, 100, 100, 10, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_OVERTURE, 0,
     {{0x1111u, 0x8080u, 0x1111u, 0x0001u}, {0x1111u, 0x8888u, 0x1111u, 0}, {0x1111u, 0xC8C8u, 0x1111u, 0x0001u}, {0x1111u, 0xFCC8u, 0, 0}}},
    /* Cradle, spire: a kick with the three notes that go up and the snare with the note they reach, under the ride
     * in quarters; in the third bar a kick on the two eighths after it too; then a kick roll, the snare with
     * every fourth note */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 90, 100, 100, 10, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_RHY_LEAD, BM_PEDAL_8TH, 1, 0},
     &DET_SPIRE, 0,
     {{0x0707u, 0x0808u, 0x1111u, 0x0001u}, {0x0707u, 0x0808u, 0x1111u, 0}, {0x5757u, 0x0808u, 0x1111u, 0x0001u}, {0x0FFFu, 0x0888u, 0, 0}}},
    /* Cradle, litany: a kick with each of the three notes and the snare an eighth after the third, under the ride
     * in quarters; then the kick in eighths with the snare between the beats, then a blast */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 96, 100, 100, 10, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_LITANY, 0,
     {{0x1515u, 0x4040u, 0x1111u, 0x0001u}, {0x1515u, 0x4040u, 0x1111u, 0}, {0x5555u, 0x4444u, 0x1111u, 0x0001u}, {0x0555u, 0x0AAAu, 0, 0}}},
    /* Cradle, tower: no keys. A kick with each of the four chords and the snare with the fourth, then a kick roll
     * under the held chord, for its last beat and then for its two; in the third bar the snare on three and four
     * too; then the kick and the snare with each chord, and a kick roll under the snare in eighths through the
     * guitars' stop: with no choir to ring through it, the stop was 290 ms of silence */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 0, 100, 100, 10, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_TOWER, 0,
     {{0xF055u, 0x0040u, 0, 0x0001u}, {0xFF55u, 0x0040u, 0, 0}, {0xFF55u, 0x1140u, 0, 0x0001u}, {0xF555u, 0x5555u, 0, 0}}},
    /* Cradle, wheel: the drums keep the bar the chords turn against: the snare on every beat over the kick in
     * eighths, and in sixteenths in the third bar; in the last bar a kick roll and the snare with each chord */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 90, 100, 100, 10, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_WHEEL, 0,
     {{0x5555u, 0x1111u, 0, 0x0001u}, {0x5555u, 0x1111u, 0, 0}, {0xFFFFu, 0x1111u, 0, 0x0001u}, {0x0FFFu, 0x0511u, 0, 0}}},
    /* Cradle, toccata: the kick twice on every beat under the ride in eighths, the snare on three for two bars and
     * then on two and four; then a kick roll, the snare in eighths over its second beat and its third */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 90, 100, 100, 10, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_TOCCATA, 0,
     {{0x3333u, 0x0100u, 0x5555u, 0x0001u}, {0x3333u, 0x0100u, 0x5555u, 0}, {0x3333u, 0x1010u, 0x5555u, 0x0001u}, {0x0FFFu, 0x0550u, 0, 0}}},
    /* Cradle, hunt: a skank, a kick with each palm-muted note and the snare with each chord, under the ride in
     * quarters; in the third bar the kick twice on every beat; in the last the kick on its three beats before the
     * stop and with the last chord, the snare with every chord */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 90, 100, 100, 10, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_HUNT, 0,
     {{0x1111u, 0x4444u, 0x1111u, 0x0001u}, {0x1111u, 0x4444u, 0x1111u, 0}, {0x3333u, 0x4444u, 0x1111u, 0x0001u}, {0x0511u, 0x0544u, 0, 0}}},
    /* Cradle, antiphon: a kick with each of the guitars' four notes and toms under the choir's answer: one with each
     * of its two notes, then in eighths, then a roll down them; in the last bar a kick with each of the guitars'
     * notes and a tom roll on the third beat. A crash on each bar */
    {1u << SUB_CRADLE, DS_GALLOP, 0xFF00u,
     {100, 100, 100, 100, 10, 60, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_ANTIPHON, &DET_ANTIPHON_LINE,
     {{0x0055u, 0x1100u, 0, 0x0001u}, {0x0055u, 0x5500u, 0, 0x0001u}, {0x0055u, 0xFF00u, 0, 0x0001u}, {0x0555u, 0x0F00u, 0, 0x0001u}}},
    /* Cosmic, ascent: the kick on every quarter, then in eighths, then in sixteenths, the hat between the beats; no snare */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 100, 100, 100, 50, 40, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_ASCENT, &DET_ASCENT_LINE,
     {{0x1111u, 0, 0x4444u, 0x0001u}, {0x1111u, 0, 0x4444u, 0}, {0x5555u, 0, 0x4444u, 0x0001u}, {0x0FFFu, 0, 0x0444u, 0}}},
    /* Cosmic, pulsar: a kick roll all through, the snare with each accent */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 76, 100, 100, 40, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_PULSAR, 0,
     {{0xFFFFu, 0x0101u, 0, 0x0001u}, {0xFFFFu, 0x1111u, 0, 0}, {0xFFFFu, 0x5555u, 0, 0x0001u}, {0x0FFFu, 0x0555u, 0, 0}}},
    /* Cosmic, flare: a crash and the ride under the held chord, then the blast's kick and snare in turn */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 90, 100, 100, 60, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_FLARE, 0,
     {{0x5001u, 0xA000u, 0x0111u, 0x0001u}, {0x5501u, 0xAA00u, 0x0011u, 0x0001u}, {0x5551u, 0xAAA0u, 0x0001u, 0x0001u}, {0x0555u, 0x0AAAu, 0, 0}}},
    /* Cosmic, warp: the kick on every third sixteenth with the snare on three, the kick in eighths with the
     * snare on two and four, then the kick in sixteenths with the snare in eighths from the second beat */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 82, 100, 100, 50, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_RHY_LEAD, BM_PEDAL_8TH, 1, 0},
     &DET_WARP, 0,
     {{0x9249u, 0x0100u, 0x1111u, 0x0001u}, {0x9249u, 0x0100u, 0x1111u, 0}, {0x5555u, 0x1010u, 0x1111u, 0x0001u}, {0x0FFFu, 0x0550u, 0, 0}}},
    /* Cosmic, nova: a kick with each note of the arpeggio, the snare on three, then on two and four under the hat
     * in eighths, then in eighths */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 84, 100, 100, 50, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_NOVA, 0,
     {{0x4949u, 0x0100u, 0x1111u, 0x0001u}, {0x4949u, 0x0100u, 0x1111u, 0}, {0x4949u, 0x1010u, 0x5555u, 0x0001u}, {0x0549u, 0x0555u, 0, 0}}},
    /* Cosmic, ignition: a kick with each palm-muted note and the snare with each chord, under the hat in quarters;
     * a crash with the first of the last two chords */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 84, 100, 100, 40, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_POWER_CHUG, BM_PEDAL_8TH, 1, 0},
     &DET_IGNITION, 0,
     {{0x0303u, 0x0404u, 0x1111u, 0x0001u}, {0x0F0Fu, 0x1010u, 0x1111u, 0}, {0x3F3Fu, 0x4040u, 0x1111u, 0x0001u}, {0x00FFu, 0x0500u, 0, 0x0100u}}},
    /* Cosmic, stair: half time, the kick on one and with each step of the wall, the snare on three under the hat
     * in eighths; then the kick in quarters under the snare in eighths */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 84, 100, 100, 50, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_STAIR, 0,
     {{0x4001u, 0x0100u, 0x5555u, 0x0001u}, {0x4001u, 0x0100u, 0x5555u, 0}, {0x4041u, 0x0100u, 0x5555u, 0x0001u}, {0x0111u, 0x0555u, 0, 0}}},
    /* Cosmic, comet: the kick on one and three, then twice, then three times, under the hat in quarters, and the
     * snare with the three notes of each run; then a bar of blast */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 84, 100, 100, 50, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_RHY_LEAD, BM_PEDAL_8TH, 1, 0},
     &DET_COMET, 0,
     {{0x0101u, 0xE000u, 0x1111u, 0x0001u}, {0x0505u, 0xE000u, 0x1111u, 0}, {0x1515u, 0xE000u, 0x1111u, 0x0001u}, {0x0555u, 0x0AAAu, 0, 0}}},
    /* Cosmic, binary: a kick roll under the hat in quarters, the snare on three, then on two and four; in the
     * last bar the roll with no hat, under the snare in quarters */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 90, 100, 100, 50, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_BINARY, 0,
     {{0xFFFFu, 0x0100u, 0x1111u, 0x0001u}, {0xFFFFu, 0x0100u, 0x1111u, 0}, {0xFFFFu, 0x1010u, 0x1111u, 0x0001u}, {0x0FFFu, 0x0111u, 0, 0}}},
    /* Cosmic, halo: the kick and the snare together, in quarters for a bar and then in eighths, a blast that the
     * buildup's swell brings up; with them in eighths from the first bar it cost more a second than any of
     * Cosmic's first four */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 100, 100, 100, 50, 60, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_HALO, &DET_HALO_LINE,
     {{0x1111u, 0x1111u, 0x1111u, 0x0001u}, {0x5555u, 0x5555u, 0x1111u, 0}, {0x5555u, 0x5555u, 0x1111u, 0x0001u}, {0x0555u, 0x0555u, 0x0111u, 0}}},
    /* Cosmic, meteor: no keys. The kick in eighths under the hat in quarters, the snare on three, then on two and
     * four, then on every quarter; then a kick roll under the snare in eighths */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 0, 100, 100, 50, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_METEOR, 0,
     {{0x5555u, 0x0100u, 0x1111u, 0x0001u}, {0x5555u, 0x1010u, 0x1111u, 0}, {0x5555u, 0x1111u, 0x1111u, 0x0001u}, {0x0FFFu, 0x0555u, 0, 0}}},
    /* Cosmic, zenith: half time, the kick on one and an eighth before the snare on three, and with it in the third
     * bar, under the hat in quarters, in eighths, then in sixteenths; a snare roll on the last bar's third beat */
    {1u << SUB_COSMIC, DS_DOOM, 0,
     {100, 100, 100, 100, 50, 50, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_ZENITH, &DET_ZENITH_LINE,
     {{0x0041u, 0x0100u, 0x1111u, 0x0001u}, {0x0041u, 0x0100u, 0x5555u, 0}, {0x0141u, 0x0100u, 0xFFFFu, 0x0001u}, {0x0111u, 0x0F00u, 0x0FFFu, 0}}},
    /* Gaze, crescendo: the snare alone in quarters, then in eighths, then in sixteenths over the kick */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 46, 100, 100, 16, 40, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_CRESCENDO, 0,
     {{0, 0x1111u, 0, 0x0001u}, {0, 0x5555u, 0, 0}, {0x1111u, 0xFFFFu, 0, 0x0001u}, {0x0555u, 0x0FFFu, 0, 0}}},
    /* Gaze, tide: toms in eighths, then in sixteenths, a crash on each bar */
    {1u << SUB_GAZE, DS_DOOM, 0xFFFFu,
     {100, 46, 100, 100, 18, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_RHY_LEAD, BM_LYRICAL, 1, 0},
     &DET_TIDE, 0,
     {{0x0101u, 0x5555u, 0, 0x0001u}, {0x0101u, 0x5555u, 0, 0x0001u}, {0x1111u, 0xFFFFu, 0, 0x0001u}, {0x0555u, 0x0FFFu, 0, 0x0001u}}},
    /* Gaze, glow: two bars of a slow kick, a crash and the ride, then a blast */
    {1u << SUB_GAZE, DS_BLAST, 0,
     {100, 48, 100, 100, 16, 70, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_GLOW, 0,
     {{0x0001u, 0, 0x1111u, 0x0001u}, {0x0101u, 0, 0x5555u, 0x0001u}, {0x5555u, 0xAAAAu, 0x5555u, 0x0001u}, {0x0555u, 0x0AAAu, 0x0555u, 0}}},
    /* Gaze, scales: the ride in eighths, the kick once a bar, twice, four times, the snare from the third bar */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 54, 100, 100, 30, 0, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_CLEAN_ARP, BM_LYRICAL, 1, 0},
     &DET_SCALES, 0,
     {{0x0001u, 0, 0x5555u, 0x0001u}, {0x0101u, 0, 0x5555u, 0}, {0x1111u, 0x1010u, 0x5555u, 0x0001u}, {0x0555u, 0x0FFFu, 0, 0}}},
    /* Gaze, spark: a skank, the kick on each beat and the snare between the beats; the kick in eighths in the third
     * bar; then a kick roll under that snare. No ride: with it in quarters the pattern counted within 0.4 of the
     * costliest of Gaze's first four */
    {1u << SUB_GAZE, DS_SKANK, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_OCT_UP, BM_PEDAL_8TH, 1, 0},
     &DET_SPARK, 0,
     {{0x1111u, 0x4444u, 0, 0x0001u}, {0x1111u, 0x4444u, 0, 0}, {0x5555u, 0x4444u, 0, 0x0001u}, {0x0FFFu, 0x0444u, 0, 0}}},
    /* Gaze, gale: its gallop, the snare on two and four under the ride in quarters; one more kick before the second
     * bar's end, the kick at a gallop on every beat in the third bar; then a kick roll under the snare in eighths,
     * with no ride */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_GALE, 0,
     {{0x4D4Du, 0x1010u, 0x1111u, 0x0001u}, {0xCD4Du, 0x1010u, 0x1111u, 0}, {0xDDDDu, 0x1010u, 0x1111u, 0x0001u}, {0x0FFFu, 0x0555u, 0, 0}}},
    /* Gaze, stride: a kick with each stroke of the wall and the snare on two and four, with no ride; the snare on
     * every beat in the third bar; then the kick and the snare together in eighths */
    {1u << SUB_GAZE, DS_SKANK, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_STRIDE, 0,
     {{0x5145u, 0x1010u, 0, 0x0001u}, {0x5145u, 0x1010u, 0, 0}, {0x5145u, 0x1111u, 0, 0x0001u}, {0x5555u, 0x5555u, 0, 0}}},
    /* Gaze, dawn: the ride with each note of the arpeggio and a kick on one; a kick and a crash with the wall's
     * chord and the snare in eighths under it; in the third bar one more kick and a snare roll on the fourth beat;
     * in the last a kick with each note of the arpeggio in the ride's place, and a snare roll under the chord */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 50, 100, 100, 22, 40, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_LYRICAL, 1, 0},
     &DET_DAWN, 0,
     {{0x0101u, 0x5500u, 0x0055u, 0x0100u}, {0x0101u, 0x5500u, 0x0055u, 0x0100u}, {0x0501u, 0xF500u, 0x0055u, 0x0100u}, {0x0155u, 0x0F00u, 0, 0x0100u}}},
    /* Gaze, ripple: the kick on one and three and a tom with each other note of the arpeggio; in the third bar a
     * tom a sixteenth before each of those too; in the last a tom roll on the third beat */
    {1u << SUB_GAZE, DS_DOOM, 0xFFFFu,
     {100, 54, 100, 100, 30, 0, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_CLEAN_ARP, BM_DRONE_LAMENT, 1, 0},
     &DET_RIPPLE, 0,
     {{0x0101u, 0x4848u, 0, 0x0001u}, {0x0101u, 0x4848u, 0, 0}, {0x0101u, 0x6C6Cu, 0, 0x0001u}, {0x0101u, 0x0F48u, 0, 0}}},
    /* Gaze, wake: on the deep kit under the ride in quarters, a bar of its half time, the snare on three; a bar of
     * its backbeat, the snare on two and four; a bar of the thrash beat with the snare on every beat; then the kick
     * and the snare together in eighths */
    {1u << SUB_GAZE, DS_DOOM, 0,
     {100, 46, 100, 100, 16, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_WAKE, 0,
     {{0x0C45u, 0x0100u, 0x1111u, 0x0001u}, {0x0905u, 0x1010u, 0x1111u, 0}, {0x4545u, 0x1111u, 0x1111u, 0x0001u}, {0x0555u, 0x0555u, 0, 0}}},
    /* Gaze, flight: no ride. The snare on every beat, over the kick on one and three, then on the eighth after each
     * too, then in eighths; then a kick roll under the snare in eighths */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_FLIGHT, 0,
     {{0x0101u, 0x1111u, 0, 0x0001u}, {0x0505u, 0x1111u, 0, 0}, {0x5555u, 0x1111u, 0, 0x0001u}, {0x0FFFu, 0x0555u, 0, 0}}},
    /* Gaze, flutter: a d-beat under the ride in quarters, the snare on two and four, and on the eighth after each
     * too in the third bar; then in eighths, with no ride */
    {1u << SUB_GAZE, DS_DBEAT, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_FLUTTER, 0,
     {{0x0949u, 0x1010u, 0x1111u, 0x0001u}, {0x0949u, 0x1010u, 0x1111u, 0}, {0x0949u, 0x5050u, 0x1111u, 0x0001u}, {0x0949u, 0x0555u, 0, 0}}},
    /* Hellenic, chant: war toms, two before each half bar, then three, then five, then at a gallop, over a slow kick */
    {1u << SUB_HELLENIC, DS_DOOM, 0xFFFFu,
     {100, 70, 100, 100, 10, 54, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_CHANT, 0,
     {{0x0101u, 0xC0C0u, 0, 0x0001u}, {0x0101u, 0xD0D0u, 0, 0}, {0x1111u, 0xDCDCu, 0, 0x0001u}, {0x0111u, 0x0DDDu, 0, 0}}},
    /* Hellenic, hijaz: no organ. Its half-time stomp with no cymbal but the first crash, its march, then a blast */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 10, 54, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_RHY_LEAD, BM_PEDAL_8TH, 1, 0},
     &DET_HIJAZ, 0,
     {{0x0445u, 0x0100u, 0, 0x0001u}, {0x0D45u, 0x1010u, 0x5555u, 0}, {0xFFFFu, 0x5555u, 0x5555u, 0}, {0x0FFFu, 0x0555u, 0x0555u, 0}}},
    /* Hellenic, vigil: the kick in eighths, two of them once a bar, two twice, three twice, then all through,
     * under the ride in quarters; no snare */
    {1u << SUB_HELLENIC, DS_DOOM, 0,
     {100, 100, 100, 100, 30, 54, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_VIGIL, &DET_VIGIL_LINE,
     {{0x0005u, 0, 0x1111u, 0x0001u}, {0x0505u, 0, 0x1111u, 0}, {0x1515u, 0, 0x1111u, 0x0001u}, {0x0555u, 0, 0x0111u, 0}}},
    /* Hellenic, pedal: no organ. The kick in quarters, then with each accent, the snare on two and four, then on
     * every quarter, then with the kick */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 10, 54, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_PEDAL, 0,
     {{0x1111u, 0x1010u, 0x5555u, 0x0001u}, {0x5555u, 0x1010u, 0x5555u, 0}, {0x5555u, 0x1111u, 0x5555u, 0}, {0x0555u, 0x0555u, 0, 0}}},
    /* Hellenic, acropolis: half time, the kick in eighths and in sixteenths on one and three, the snare on three;
     * from the third bar the kick in sixteenths and the snare with each stroke of the crawl */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 70, 100, 100, 10, 54, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_ACROPOLIS, 0,
     {{0x5757u, 0x0100u, 0, 0x0001u}, {0x5757u, 0x0100u, 0, 0}, {0xFFFFu, 0x1145u, 0, 0x0001u}, {0x0FFFu, 0x0145u, 0, 0}}},
    /* Hellenic, hasapiko: no organ. The kick in eighths and the snare with each half bar's last stroke; at twice
     * the speed two kicks on every beat, the snare with the stroke after them and on two and four, and with the
     * last bar's last stroke */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 10, 54, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_HASAPIKO, 0,
     {{0x5555u, 0x4040u, 0, 0x0001u}, {0x5555u, 0x4040u, 0, 0}, {0x3333u, 0x9898u, 0, 0}, {0x3333u, 0x5898u, 0, 0}}},
    /* Hellenic, gates: the organ at its loudest. Its march's kick with two more into the next bar, the snare on two
     * and four; one more snare before the third bar's end; then a kick roll under the snare in eighths */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 100, 100, 100, 10, 54, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_GATES, 0,
     {{0xCD45u, 0x1010u, 0, 0x0001u}, {0xCD45u, 0x1010u, 0, 0}, {0xCD45u, 0x5010u, 0, 0x0001u}, {0x0FFFu, 0x0555u, 0, 0}}},
    /* Hellenic, paean: a kick on every beat and a sixteenth before it, the snare on two and four, and on every beat
     * from the third bar */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 70, 100, 100, 10, 54, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_PAEAN, 0,
     {{0x9999u, 0x1010u, 0, 0x0001u}, {0x9999u, 0x1010u, 0, 0}, {0x9999u, 0x1111u, 0, 0x0001u}, {0x0999u, 0x0111u, 0, 0}}},
    /* Hellenic, anabasis: a kick roll from one, and the snare with each of the four strokes; from the third bar a
     * kick between those too */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 90, 100, 100, 10, 54, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_ANABASIS, 0,
     {{0x003Fu, 0x1540u, 0, 0x0001u}, {0x003Fu, 0x1540u, 0, 0}, {0x0ABFu, 0x1540u, 0, 0x0001u}, {0x0ABFu, 0x0540u, 0, 0}}},
    /* Hellenic, aegean: no organ. The kick in sixteenths on one and three and in eighths on two and four, the snare
     * on two and four; the kick in sixteenths all through the last bar */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 10, 54, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_AEGEAN, 0,
     {{0x5F5Fu, 0x1010u, 0, 0x0001u}, {0x5F5Fu, 0x1010u, 0, 0}, {0x5F5Fu, 0x1010u, 0, 0x0001u}, {0xFFFFu, 0x1010u, 0, 0}}},
    /* Hellenic, charybdis: no organ. The kick at a gallop under the gallop and in sixteenths under the held chord,
     * the snare on each beat of that chord, and a snare roll through the stop */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 10, 54, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_CHARYBDIS, 0,
     {{0xFDDDu, 0x1000u, 0, 0x0001u}, {0xFFDDu, 0x1100u, 0, 0}, {0xFFFDu, 0x1110u, 0, 0x0001u}, {0x0FFFu, 0xF111u, 0, 0}}},
    /* Hellenic, colossus: no organ. The kick in eighths and with the palm-muted notes, and a tom with each stroke of
     * the answer, the middle, the low and the high; through the stop a kick roll and the snare twice */
    {1u << SUB_HELLENIC, DS_GALLOP, 0x0150u,
     {100, 0, 100, 100, 10, 54, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_COLOSSUS, 0,
     {{0x7555u, 0x0150u, 0, 0x0001u}, {0x7555u, 0x0150u, 0, 0}, {0x7555u, 0x0150u, 0, 0x0001u}, {0xF555u, 0x5150u, 0, 0}}},
    /* DSBM, walk: a kick with the chord and with each note of the walk under the ride in quarters, the snare on
     * three, in the third bar on three and four; in the last bar the kick in quarters under the snare in eighths */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 44, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_WALK, 0,
     {{0x5501u, 0x0100u, 0x1111u, 0x0001u}, {0x5501u, 0x0100u, 0x1111u, 0}, {0x5501u, 0x1100u, 0x1111u, 0x0001u}, {0x0111u, 0x0555u, 0, 0}}},
    /* DSBM, keys: no drums, then the kick alone in quarters, then its d-beat with the band, a crash on each
     * quarter of the last bar before the stop */
    {1u << SUB_DSBM, DS_DBEAT, 0,
     {100, 60, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_KEYS, 0,
     {{0, 0, 0, 0}, {0x1111u, 0, 0, 0}, {0x2929u, 0x4444u, 0x1111u, 0x0001u}, {0x0929u, 0x0444u, 0, 0x0111u}}},
    /* DSBM, pound: its d-beat gathers: the kick alone under the ride in quarters, the snare on each offbeat, then
     * on every eighth but the first of each half bar under the ride in eighths, one more kick into the bar's end,
     * then a roll */
    {1u << SUB_DSBM, DS_DBEAT, 0,
     {100, 44, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_POUND, 0,
     {{0x2929u, 0, 0x1111u, 0x0001u}, {0x2929u, 0x4444u, 0x1111u, 0}, {0xA929u, 0x5454u, 0x5555u, 0x0001u}, {0x0929u, 0x0FFFu, 0, 0}}},
    /* DSBM, mourn: a funeral march on the snare: every beat and a stroke before the fourth, then a stroke before
     * every beat, then a roll; the kick on one and three, then in quarters. No ride, a crash on the first and the
     * third bar */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 60, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_RHY_LEAD, BM_PEDAL_8TH, 1, 0},
     &DET_MOURN, 0,
     {{0x0101u, 0x1911u, 0, 0x0001u}, {0x0101u, 0x1911u, 0, 0}, {0x1111u, 0x9999u, 0, 0x0001u}, {0x0111u, 0x0FFFu, 0, 0}}},
    /* DSBM, tremor: on the deep kit the kick in two sixteenths as each burst of tremolo begins, in three from the
     * third bar, and in each rest the toms: three sixteenths, the middle tom and the low one twice, into the next
     * beat. No ride */
    {1u << SUB_DSBM, DS_DOOM, 0xE0E0u,
     {100, 52, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, ARR_SYN_X2},
     &DET_TREMOR, 0,
     {{0x0303u, 0xE0E0u, 0, 0x0001u}, {0x0303u, 0xE0E0u, 0, 0}, {0x0707u, 0xE0E0u, 0, 0x0001u}, {0x0707u, 0xE0E0u, 0, 0}}},
    /* DSBM, hush: half time on the deep kit: the kick in eighths, in sixteenths from the third bar, and the snare
     * on three with two sixteenths into it; one more snare stroke an eighth after three in the last bar, where
     * both stop with the guitar. No ride, and a crash on the first bar alone */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 60, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_CLEAN_ARP, BM_LYRICAL, 1, 0},
     &DET_HUSH, 0,
     {{0x5555u, 0x01C0u, 0, 0x0001u}, {0x5555u, 0x01C0u, 0, 0}, {0xFFFFu, 0x01C0u, 0, 0}, {0x0FFFu, 0x05C0u, 0, 0}}},
    /* DSBM, cascade: the snare with each of the three chords and the kick with the third, with a crash in the first
     * bar and the third; under the held chord the kick again, in eighths through the bar's last beat, then through
     * its last two, then in sixteenths through them; in the last bar in sixteenths from the third chord to the stop */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 44, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, ARR_SYN_X2},
     &DET_CASCADE, 0,
     {{0x5010u, 0x0015u, 0, 0x0010u}, {0x5510u, 0x0015u, 0, 0}, {0xFF10u, 0x0015u, 0, 0x0010u}, {0x0FF0u, 0x0015u, 0, 0}}},
    /* DSBM, falter: half time: a kick with each stroke of the strum, one more on the bar's last eighth from the
     * second bar and one an eighth after three in the third; the snare on three, and an eighth after it too in the
     * third bar; the ride in quarters. In the last bar the kick in eighths and the snare three times, to the stop */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 44, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, ARR_SYN_X4},
     &DET_FALTER, 0,
     {{0x1051u, 0x0100u, 0x1111u, 0x0001u}, {0x5051u, 0x0100u, 0x1111u, 0}, {0x5451u, 0x0500u, 0x1111u, 0x0001u}, {0x0555u, 0x0540u, 0, 0}}},
    /* DSBM, hollow: its d-beat from the first bar, which the buildup's swell brings up, with one more kick into
     * the third bar's end. No ride */
    {1u << SUB_DSBM, DS_DBEAT, 0,
     {100, 52, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, ARR_SYN_X4},
     &DET_HOLLOW, 0,
     {{0x2929u, 0x4444u, 0, 0x0001u}, {0x2929u, 0x4444u, 0, 0}, {0xA929u, 0x4444u, 0, 0x0001u}, {0x2929u, 0x4444u, 0, 0}}},
    /* DSBM, embers: the kick on one and an eighth after it, the snare with each note of the clean guitar, the ride
     * in quarters; in the second bar one more kick an eighth after three, and two there in the third. In the last
     * bar a snare roll from the clean guitar's last note to the stop */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 60, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_DRONE_LAMENT, 1, 0},
     &DET_EMBERS, 0,
     {{0x0005u, 0x0150u, 0x1111u, 0x0001u}, {0x0405u, 0x0150u, 0x1111u, 0}, {0x0C05u, 0x0150u, 0x1111u, 0x0001u}, {0x0005u, 0x0F50u, 0, 0}}},
    /* DSBM, plunge: a kick roll through each bar's first half, under the run, and the snare and a crash on three,
     * where the first three land; two more kicks before the third bar's end; in the last bar no crash, and a snare
     * roll through the third beat, to the stop. No ride */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 44, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_PLUNGE, 0,
     {{0x00FFu, 0x0100u, 0, 0x0100u}, {0x00FFu, 0x0100u, 0, 0x0100u}, {0x50FFu, 0x0100u, 0, 0x0100u}, {0x00FFu, 0x0F00u, 0, 0}}},
    /* DSBM, gasp: a kick with each chord, and the snare alone in the breath, twice, in eighths; in the last bar
     * the toms too, in sixteenths through its last beat. No ride */
    {1u << SUB_DSBM, DS_DBEAT, 0xF000u,
     {100, 44, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, ARR_SYN_X2},
     &DET_GASP, 0,
     {{0x5055u, 0x0500u, 0, 0x0001u}, {0x5055u, 0x0500u, 0, 0}, {0x5055u, 0x0500u, 0, 0x0001u}, {0x0055u, 0xF500u, 0, 0}}},
},
{ /* breakdowns */
    /* Raw's chug: the chugs as power chords, the drums locked to the riff */
    {1u << SUB_RAW, 0, 0,
     {100, 84, 100, 100, 14, 44, RSEL_NONE, SSEL_PAD, DG_BREAK_SYNC, GM_POWER_CHUG, BM_RIFF_LOCK, 1, ARR_CRASH_IN},
     &DET_CHUG, 0, {{0}}},
    /* Raw, stomp: half time on the deep kit, the kick's pickup with the guitars', a crash with each chord of the last bar */
    {1u << SUB_RAW, DS_DOOM, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_STOMP, 0,
     {{0x04C1u, 0x0100u, 0x1111u, 0x0001u}, {0x04C1u, 0x0100u, 0x1111u, 0}, {0x04C1u, 0x0100u, 0x1111u, 0x0001u}, {0x1101u, 0x0100u, 0x1111u, 0x1101u}}},
    /* Raw, dirge: a slow beat under the ride in eighths, the bass in eighths on the chord */
    {1u << SUB_RAW, DS_DOOM, 0,
     {100, 0, 100, 100, 30, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_DIRGE, 0,
     {{0x0C01u, 0x0100u, 0x5555u, 0x0001u}, {0x0C01u, 0x0100u, 0x5555u, 0}, {0x0C01u, 0x0100u, 0x5555u, 0x0001u}, {0xCC01u, 0x0100u, 0x5555u, 0}}},
    /* Raw, carpet: a kick roll all through, the snare on three, a crash on every quarter */
    {1u << SUB_RAW, DS_BLAST, 0,
     {100, 0, 100, 100, 14, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_CARPET, 0,
     {{0xFFFFu, 0x0100u, 0, 0x1111u}, {0xFFFFu, 0x0100u, 0, 0x1111u}, {0xFFFFu, 0x0100u, 0, 0x1111u}, {0xFFFFu, 0x5100u, 0, 0x1111u}}},
    /* Raw, tomb: a funeral drag on the deep kit, the kick on one and before the snare on three, the ride in
     * quarters; toms down the fourth bar's last beat */
    {1u << SUB_RAW, DS_DOOM, 0xF000u,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_DRONE_LAMENT, 1, 0},
     &DET_TOMB, 0,
     {{0x0041u, 0x0100u, 0x1111u, 0x0001u}, {0x0041u, 0x0100u, 0x1111u, 0}, {0x0041u, 0x0100u, 0x1111u, 0x0001u}, {0x0041u, 0xF100u, 0x1111u, 0}}},
    /* Raw, horns: a backbeat, the snare on two and four under the ride in eighths, a kick with the riff's first two
     * notes, with its chord on III and with the chug after it; one more before each fourth bar's end */
    {1u << SUB_RAW, DS_SKANK, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_HORNS, 0,
     {{0x0445u, 0x1010u, 0x5555u, 0x0001u}, {0x0445u, 0x1010u, 0x5555u, 0}, {0x0445u, 0x1010u, 0x5555u, 0x0001u}, {0x4445u, 0x1010u, 0x5555u, 0}}},
    /* Raw, lurch: half time on the deep kit with no ride, a kick with each chord and each stab; a crash with each
     * stab of the fourth bar */
    {1u << SUB_RAW, DS_DOOM, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_LURCH, 0,
     {{0x4949u, 0x0100u, 0, 0x0001u}, {0x1149u, 0x0100u, 0, 0}, {0x4949u, 0x0100u, 0, 0x0001u}, {0x4949u, 0x0100u, 0, 0x4900u}}},
    /* Raw, descent: half time, the snare on three under the ride in quarters, the kick on one and three sixteenths
     * of it into the third beat and into the next bar, and into the fourth beat too in each fourth bar */
    {1u << SUB_RAW, DS_BLAST, 0,
     {100, 0, 100, 100, 14, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_DESCENT, 0,
     {{0xE0E1u, 0x0100u, 0x1111u, 0x0001u}, {0xE0E1u, 0x0100u, 0x1111u, 0}, {0xE0E1u, 0x0100u, 0x1111u, 0x0001u}, {0xEEE1u, 0x0100u, 0x1111u, 0}}},
    /* Raw, hex: a kick and a crash on one and three, and toms in eighths on two and on four; a roll of them down
     * the fourth bar's last beat */
    {1u << SUB_RAW, DS_DOOM, 0xFFFFu,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_HEX, 0,
     {{0x0101u, 0x5050u, 0, 0x0101u}, {0x0101u, 0x5050u, 0, 0x0101u}, {0x0101u, 0x5050u, 0, 0x0101u}, {0x0101u, 0xF050u, 0, 0x0101u}}},
    /* Raw, hooves: half time, the snare on three under the ride in quarters, a kick on one and with each
     * palm-muted note; in each fourth bar a kick and a crash with each stab */
    {1u << SUB_RAW, DS_GALLOP, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_HOOVES, 0,
     {{0xCCCDu, 0x0100u, 0x1111u, 0x0001u}, {0xCCCDu, 0x0100u, 0x1111u, 0}, {0xCCCDu, 0x0100u, 0x1111u, 0x0001u}, {0x51CDu, 0x0100u, 0x1111u, 0x5100u}}},
    /* Raw, shiver: half time, the kick in eighths all through, the snare on three, and on four too in each fourth
     * bar, the ride in quarters */
    {1u << SUB_RAW, DS_DOOM, 0,
     {100, 0, 100, 100, 14, 60, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_RHY_LEAD, BM_PEDAL_8TH, 1, 0},
     &DET_SHIVER, 0,
     {{0x5555u, 0x0100u, 0x1111u, 0x0001u}, {0x5555u, 0x0100u, 0x1111u, 0}, {0x5555u, 0x0100u, 0x1111u, 0x0001u}, {0x5555u, 0x1100u, 0x1111u, 0}}},
    /* Raw, hammer: the snare with every chord over the kick in eighths, a crash on every other bar; one more kick
     * before each fourth bar's end. With a crash on one and three of every bar it cost 4 % more a second than any
     * of Raw's first four */
    {1u << SUB_RAW, DS_DBEAT, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_HAMMER, 0,
     {{0x5555u, 0x1111u, 0, 0x0001u}, {0x5555u, 0x1111u, 0, 0}, {0x5555u, 0x1111u, 0, 0x0001u}, {0xD555u, 0x1111u, 0, 0}}},
    /* Cradle, veil: the chugs of its BREAK, the drums locked to the riff, under the choir's line */
    {1u << SUB_CRADLE, 0, 0,
     {100, 90, 100, 100, 14, 56, RSEL_NONE, SSEL_MAIN, DG_BREAK_SYNC, GM_POWER_CHUG, BM_RIFF_LOCK, 1, ARR_CRASH_IN},
     &DET_CHUG, &DET_VEIL_LINE, {{0}}},
    /* Cradle, machine: a kick with each note of the riff, the snare on two and four, a crash on every quarter */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 84, 100, 100, 10, 56, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_MACHINE, &DET_MACHINE_LINE,
     {{0x1F77u, 0x1010u, 0, 0x1111u}, {0x1F77u, 0x1010u, 0, 0x1111u}, {0x1F77u, 0x1010u, 0, 0x1111u}, {0x15FFu, 0x1010u, 0, 0x1111u}}},
    /* Cradle, thirds: half time on the deep kit, the kick galloping under the chugs and rolling under the melody */
    {1u << SUB_CRADLE, DS_DOOM, 0,
     {100, 96, 100, 100, 14, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_THIRDS, 0,
     {{0xFFDDu, 0x0100u, 0x1111u, 0x0001u}, {0xFFDDu, 0x0100u, 0x1111u, 0}, {0xFFDDu, 0x0100u, 0x1111u, 0x0001u}, {0xFFDDu, 0x0100u, 0x1111u, 0}}},
    /* Cradle, pall: the kick on the chords' three, three and two, the snare on two and four, toms down into each fourth bar's end */
    {1u << SUB_CRADLE, DS_DOOM, 0xE000u,
     {100, 100, 100, 100, 14, 60, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_PALL, &DET_PALL_LINE,
     {{0x4949u, 0x1010u, 0, 0x0001u}, {0x4949u, 0x1010u, 0, 0}, {0x4949u, 0x1010u, 0, 0x0001u}, {0x4949u, 0xF010u, 0, 0}}},
    /* Cradle, elegy: half time on the deep kit under the ride in eighths: the kick on one and twice into the snare
     * on three; in each fourth bar the snare on four too and a kick roll into the next bar */
    {1u << SUB_CRADLE, DS_DOOM, 0,
     {100, 96, 100, 100, 14, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_ELEGY, 0,
     {{0x00C1u, 0x0100u, 0x5555u, 0x0001u}, {0x00C1u, 0x0100u, 0x5555u, 0}, {0x00C1u, 0x0100u, 0x5555u, 0x0001u}, {0xF0C1u, 0x1100u, 0x5555u, 0}}},
    /* Cradle, guillotine: no keys. On the deep kit a kick with each palm-muted note and the snare with each chord;
     * a crash on the first bar and the third, and with each chord of the fourth */
    {1u << SUB_CRADLE, DS_DOOM, 0,
     {100, 0, 100, 100, 14, 56, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_GUILLOTINE, 0,
     {{0x30C3u, 0x4104u, 0, 0x0001u}, {0x30C3u, 0x4104u, 0, 0}, {0x30C3u, 0x4104u, 0, 0x0001u}, {0x30C3u, 0x4104u, 0, 0x4104u}}},
    /* Cradle, danse: a kick and the ride with each accent, the snare with the second and the fourth of the threes,
     * and with the last two accents of each fourth bar; a crash on the first bar and the third */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 90, 100, 100, 14, 56, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_DANSE, 0,
     {{0x5249u, 0x0208u, 0x5249u, 0x0001u}, {0x5249u, 0x0208u, 0x5249u, 0}, {0x5249u, 0x0208u, 0x5249u, 0x0001u}, {0x5249u, 0x5208u, 0x5249u, 0}}},
    /* Cradle, sabbat: on the deep kit the toms at a gallop, down them each half bar, with the snare on three in
     * their place; the kick on one and three, and on the eighth after three in each fourth bar */
    {1u << SUB_CRADLE, DS_DOOM, 0xDCDDu,
     {100, 100, 100, 100, 14, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_POWER_CHUG, BM_PEDAL_8TH, 1, 0},
     &DET_SABBAT, 0,
     {{0x0101u, 0xDDDDu, 0, 0x0001u}, {0x0101u, 0xDDDDu, 0, 0}, {0x0101u, 0xDDDDu, 0, 0x0001u}, {0x0501u, 0xDDDDu, 0, 0}}},
    /* Cradle, serpent: half time under the ride in eighths: the kick on one, an eighth before three and in eighths
     * from three on, the snare on three; a kick roll on each fourth bar's last beat */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 96, 100, 100, 14, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_SERPENT, 0,
     {{0x5541u, 0x0100u, 0x5555u, 0x0001u}, {0x5541u, 0x0100u, 0x5555u, 0}, {0x5541u, 0x0100u, 0x5555u, 0x0001u}, {0xF541u, 0x0100u, 0x5555u, 0}}},
    /* Cradle, cortege: on the deep kit a kick with each note of the march, the snare on four, the ride in
     * quarters; in each fourth bar a kick with the chord on four and two more into the next bar */
    {1u << SUB_CRADLE, DS_DOOM, 0,
     {100, 100, 100, 100, 14, 60, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_CORTEGE, &DET_CORTEGE_LINE,
     {{0x0191u, 0x1000u, 0x1111u, 0x0001u}, {0x0191u, 0x1000u, 0x1111u, 0}, {0x0191u, 0x1000u, 0x1111u, 0x0001u}, {0xD191u, 0x1000u, 0x1111u, 0}}},
    /* Cradle, whip: a kick with each chord and with the three notes into the next, the snare on two and four; in
     * each fourth bar the snare with the last three notes too */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 90, 100, 100, 14, 56, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_WHIP, 0,
     {{0xE1E1u, 0x1010u, 0, 0x0001u}, {0xE1E1u, 0x1010u, 0, 0}, {0xE1E1u, 0x1010u, 0, 0x0001u}, {0xE1E1u, 0xF010u, 0, 0}}},
    /* Cradle, chaconne: a kick with each stroke of the chords and the snare on two and four, under the ride in
     * quarters; in each fourth bar a kick with its four strokes of V, with the last chord and twice after it */
    {1u << SUB_CRADLE, DS_GALLOP, 0,
     {100, 100, 100, 100, 14, 60, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_CHACONNE, &DET_CHACONNE_LINE,
     {{0x5151u, 0x1010u, 0x1111u, 0x0001u}, {0x5151u, 0x1010u, 0x1111u, 0}, {0x5151u, 0x1010u, 0x1111u, 0x0001u}, {0xD151u, 0x1010u, 0x1111u, 0}}},
    /* Cosmic, monolith: a kick's double stroke on each bar, the snare on the third beat of every other bar */
    {1u << SUB_COSMIC, DS_DOOM, 0,
     {100, 90, 100, 100, 60, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_DRONE_LAMENT, 1, 0},
     &DET_MONOLITH, 0,
     {{0x0003u, 0, 0x1111u, 0x0001u}, {0x0003u, 0x0100u, 0x1111u, 0}, {0x0003u, 0, 0x1111u, 0x0001u}, {0x0C03u, 0x0100u, 0x1111u, 0}}},
    /* Cosmic, engine: the drums locked to the riff */
    {1u << SUB_COSMIC, 0, 0,
     {100, 76, 100, 100, 40, 44, RSEL_NONE, SSEL_PAD, DG_BREAK_SYNC, GM_POWER_CHUG, BM_RIFF_LOCK, 1, ARR_CRASH_IN},
     &DET_ENGINE, 0, {{0}}},
    /* Cosmic, orbit: the kick on every quarter, the snare on three, the hat between the beats; a kick roll into
     * each fourth bar's end */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 100, 100, 100, 56, 50, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_ORBIT, &DET_ORBIT_LINE,
     {{0x1111u, 0x0100u, 0x4444u, 0x0001u}, {0x1111u, 0x0100u, 0x4444u, 0}, {0x1111u, 0x0100u, 0x4444u, 0x0001u}, {0xF111u, 0x0100u, 0x4444u, 0}}},
    /* Cosmic, collapse: a kick roll all through, the snare on two and four */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 80, 100, 100, 50, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_COLLAPSE, 0,
     {{0xFFFFu, 0x1010u, 0x5555u, 0x0001u}, {0xFFFFu, 0x1010u, 0x5555u, 0}, {0xFFFFu, 0x1010u, 0x5555u, 0x0001u}, {0xFFFFu, 0x1010u, 0x5555u, 0}}},
    /* Cosmic, piston: the kick in eighths, with each chord and each palm-muted note, and the snare on two and
     * four; a kick roll into each fourth bar's end. No hat, and a crash on the first bar of each four alone: with
     * the hat in quarters it cost within 0.4 % of the costliest of Cosmic's first four breakdowns */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 80, 100, 100, 40, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_PISTON, 0,
     {{0x5555u, 0x1010u, 0, 0x0001u}, {0x5555u, 0x1010u, 0, 0}, {0x5555u, 0x1010u, 0, 0}, {0xF555u, 0x1010u, 0, 0}}},
    /* Cosmic, cipher: a kick with each chord and the snare on three, between the third chord and the fourth,
     * under the hat in quarters */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 80, 100, 100, 40, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_CIPHER, 0,
     {{0x1449u, 0x0100u, 0x1111u, 0x0001u}, {0x1449u, 0x0100u, 0x1111u, 0}, {0x1449u, 0x0100u, 0x1111u, 0x0001u}, {0x1449u, 0x0100u, 0x1111u, 0}}},
    /* Cosmic, siren: half time on the long kick, on one and a sixteenth before the snare on three, under the hat
     * in eighths; two more kicks into each fourth bar's end */
    {1u << SUB_COSMIC, DS_DOOM, 0,
     {100, 90, 100, 100, 56, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_RHY_LEAD, BM_PEDAL_8TH, 1, 0},
     &DET_SIREN, 0,
     {{0x0081u, 0x0100u, 0x5555u, 0x0001u}, {0x0081u, 0x0100u, 0x5555u, 0}, {0x0081u, 0x0100u, 0x5555u, 0x0001u}, {0x5081u, 0x0100u, 0x5555u, 0}}},
    /* Cosmic, aurora: the kick at a gallop and the snare on two and four, under the hat in quarters; a kick roll
     * into each fourth bar's end */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 90, 100, 100, 50, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_PEDAL_8TH, 1, 0},
     &DET_AURORA, 0,
     {{0xDDDDu, 0x1010u, 0x1111u, 0x0001u}, {0xDDDDu, 0x1010u, 0x1111u, 0}, {0xDDDDu, 0x1010u, 0x1111u, 0x0001u}, {0xFDDDu, 0x1010u, 0x1111u, 0}}},
    /* Cosmic, lattice: half time on the long kick: a kick on one, and two with the chord struck before the next
     * bar, the snare on three, under the hat in quarters */
    {1u << SUB_COSMIC, DS_DOOM, 0,
     {100, 100, 100, 100, 50, 50, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_DRONE_LAMENT, 1, 0},
     &DET_LATTICE, &DET_LATTICE_LINE,
     {{0xC001u, 0x0100u, 0x1111u, 0x0001u}, {0xC001u, 0x0100u, 0x1111u, 0}, {0xC001u, 0x0100u, 0x1111u, 0x0001u}, {0xC001u, 0x0100u, 0x1111u, 0}}},
    /* Cosmic, eclipse: the kick on one and rolling under the palm-muted half, the snare where that half begins,
     * the hat in eighths over the open half */
    {1u << SUB_COSMIC, DS_BLAST, 0,
     {100, 84, 100, 100, 50, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_ECLIPSE, 0,
     {{0xFF01u, 0x0100u, 0x0055u, 0x0001u}, {0xFF01u, 0x0100u, 0x0055u, 0}, {0xFF01u, 0x0100u, 0x0055u, 0x0001u}, {0xFF01u, 0x0100u, 0x0055u, 0}}},
    /* Cosmic, coil: no keys. The kick on one, on the eighth after it and on three, the snare on two and four,
     * under the hat in eighths; one more kick before each fourth bar's fourth beat */
    {1u << SUB_COSMIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 50, 50, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_COIL, 0,
     {{0x0105u, 0x1010u, 0x5555u, 0x0001u}, {0x0105u, 0x1010u, 0x5555u, 0}, {0x0105u, 0x1010u, 0x5555u, 0x0001u}, {0x0505u, 0x1010u, 0x5555u, 0}}},
    /* Cosmic, quasar: the long kick with each stroke of the chord and the snare on two and four, under the hat in
     * quarters; two more kicks into each fourth bar's end */
    {1u << SUB_COSMIC, DS_DOOM, 0,
     {100, 100, 100, 100, 56, 50, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_QUASAR, &DET_QUASAR_LINE,
     {{0x0909u, 0x1010u, 0x1111u, 0x0001u}, {0x0909u, 0x1010u, 0x1111u, 0}, {0x0909u, 0x1010u, 0x1111u, 0x0001u}, {0xC909u, 0x1010u, 0x1111u, 0}}},
    /* Gaze, wall: half time on the deep kit, a crash on every quarter */
    {1u << SUB_GAZE, DS_DOOM, 0,
     {100, 50, 100, 100, 22, 44, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_DRONE_LAMENT, 1, 0},
     &DET_WALL, 0,
     {{0x0401u, 0x0100u, 0, 0x1111u}, {0x0401u, 0x0100u, 0, 0x1111u}, {0x0401u, 0x0100u, 0, 0x1111u}, {0xC401u, 0x0100u, 0, 0x1111u}}},
    /* Gaze, surge: half time, the kick on one and rolling through the second and the fourth beat, through the
     * third too in each fourth bar */
    {1u << SUB_GAZE, DS_BLAST, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_SURGE, 0,
     {{0xF0F1u, 0x0100u, 0x1111u, 0x0001u}, {0xF0F1u, 0x0100u, 0x1111u, 0}, {0xF0F1u, 0x0100u, 0x1111u, 0x0001u}, {0xFFF1u, 0x0100u, 0x1111u, 0}}},
    /* Gaze, undertow: the kick with each chord, the snare on three, toms between them and down into each fourth
     * bar's end */
    {1u << SUB_GAZE, DS_DOOM, 0xFEFFu,
     {100, 50, 100, 100, 22, 40, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_DRONE_LAMENT, 1, 0},
     &DET_UNDERTOW, 0,
     {{0x1041u, 0x4504u, 0, 0x0001u}, {0x0101u, 0x4504u, 0, 0}, {0x1041u, 0x4504u, 0, 0x0001u}, {0x0101u, 0xF504u, 0, 0}}},
    /* Gaze, bloom: the kick on one and three and the eighth after each, the snare on two and four, the ride in eighths */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 48, 100, 100, 16, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_LYRICAL, 1, 0},
     &DET_BLOOM, 0,
     {{0x0505u, 0x1010u, 0x5555u, 0x0001u}, {0x0505u, 0x1010u, 0x5555u, 0}, {0x0505u, 0x1010u, 0x5555u, 0x0001u}, {0x0505u, 0x1010u, 0x5555u, 0}}},
    /* Gaze, sway: its half time on the deep kit, the snare on three, with no ride; the kick's last stroke is a
     * sixteenth before four, and on the eighth after four in every other bar; the snare on four too in each fourth
     * bar */
    {1u << SUB_GAZE, DS_DOOM, 0,
     {100, 50, 100, 100, 22, 44, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_LYRICAL, 1, 0},
     &DET_SWAY, 0,
     {{0x0C45u, 0x0100u, 0, 0x0001u}, {0x4445u, 0x0100u, 0, 0}, {0x0C45u, 0x0100u, 0, 0x0001u}, {0x4445u, 0x1100u, 0, 0}}},
    /* Gaze, breaker: a d-beat, the snare on two and four under the ride in quarters, a crash on the first bar of
     * each four alone; one more kick in every other bar's fourth beat, and one more snare at each fourth bar's end */
    {1u << SUB_GAZE, DS_DBEAT, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_OCT_UP, BM_RIFF_LOCK, 1, 0},
     &DET_BREAKER, 0,
     {{0x0949u, 0x1010u, 0x1111u, 0x0001u}, {0x2949u, 0x1010u, 0x1111u, 0}, {0x0949u, 0x1010u, 0x1111u, 0}, {0x2949u, 0x9010u, 0x1111u, 0}}},
    /* Gaze, summit: a thrash beat with no ride, the kick on one and three, on the eighth after each and on the
     * eighth after two and after four, the snare on two and four; one more snare before each fourth bar's end */
    {1u << SUB_GAZE, DS_SKANK, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_OCT_UP, BM_PEDAL_8TH, 1, 0},
     &DET_SUMMIT, 0,
     {{0x4545u, 0x1010u, 0, 0x0001u}, {0x4545u, 0x1010u, 0, 0}, {0x4545u, 0x1010u, 0, 0x0001u}, {0x4545u, 0x5010u, 0, 0}}},
    /* Gaze, torrent: its skank, the kick on each beat and the snare between the beats, the kick with the snare
     * after two and after four; the kick twice on three in every other bar, and a kick roll on each fourth bar's
     * last beat. A crash on the first bar of each four alone and no ride: a blast all through counted 7 more a
     * second than the costliest of Gaze's first four, and this skank with a crash every other bar 0.1 under it */
    {1u << SUB_GAZE, DS_BLAST, 0,
     {100, 46, 100, 100, 16, 70, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_TORRENT, 0,
     {{0x5151u, 0x4444u, 0, 0x0001u}, {0x5351u, 0x4444u, 0, 0}, {0x5151u, 0x4444u, 0, 0}, {0xF351u, 0x4444u, 0, 0}}},
    /* Gaze, hymn: its backbeat under the ride in quarters, the kick on one, the eighth after it, on three and a
     * sixteenth before four, the snare on two and four; in every other bar one more kick on the eighth after four
     * and one more snare at the bar's end */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 46, 100, 100, 16, 60, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_TWIN3, BM_LYRICAL, 1, 0},
     &DET_HYMN, 0,
     {{0x0905u, 0x1010u, 0x1111u, 0x0001u}, {0x4905u, 0x9010u, 0x1111u, 0}, {0x0905u, 0x1010u, 0x1111u, 0x0001u}, {0x4905u, 0x9010u, 0x1111u, 0}}},
    /* Gaze, daze: on the deep kit a kick with each stroke of the chord and the snare on four alone, under the ride
     * in quarters; one more snare before each fourth bar's end */
    {1u << SUB_GAZE, DS_DOOM, 0,
     {100, 50, 100, 100, 22, 44, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_DAZE, 0,
     {{0x0141u, 0x1000u, 0x1111u, 0x0001u}, {0x0141u, 0x1000u, 0x1111u, 0}, {0x0141u, 0x1000u, 0x1111u, 0x0001u}, {0x0141u, 0x5000u, 0x1111u, 0}}},
    /* Gaze, ebb: the kick on one and three, and the kick and the snare together with each of the three strokes into
     * the next bar, under the ride in quarters; the snare on three too in each fourth bar */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 48, 100, 100, 16, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_EBB, 0,
     {{0x5501u, 0x5400u, 0x1111u, 0x0001u}, {0x5501u, 0x5400u, 0x1111u, 0}, {0x5501u, 0x5400u, 0x1111u, 0x0001u}, {0x5501u, 0x5500u, 0x1111u, 0}}},
    /* Gaze, canter: its gallop with no ride, the snare on two and four; one more kick before every other bar's
     * end, and a kick roll on each fourth bar's last beat */
    {1u << SUB_GAZE, DS_GALLOP, 0,
     {100, 48, 100, 100, 16, 50, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_CANTER, 0,
     {{0x4D4Du, 0x1010u, 0, 0x0001u}, {0xCD4Du, 0x1010u, 0, 0}, {0x4D4Du, 0x1010u, 0, 0x0001u}, {0xFD4Du, 0x1010u, 0, 0}}},
    /* Hellenic, swamp: its wall of fifths over the organ. A kick with each blow, the snare with the held chord
     * and a crash with every other one, the kick twice into the next bar */
    {1u << SUB_HELLENIC, DS_DOOM, 0,
     {100, 84, 100, 100, 14, 44, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_SWAMP, 0,
     {{0xC011u, 0x0100u, 0, 0x0100u}, {0xC011u, 0x0100u, 0, 0}, {0xC011u, 0x0100u, 0, 0x0100u}, {0xD111u, 0x0100u, 0, 0}}},
    /* Hellenic, phalanx: no organ. A kick with each chug, the snare on two and four, a crash on the first and
     * the third bar and with the first stab of the other two */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 10, 54, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_PHALANX, 0,
     {{0xF5F5u, 0x1010u, 0, 0x0001u}, {0x51F5u, 0x1010u, 0, 0x0100u}, {0xF5F5u, 0x1010u, 0, 0x0001u}, {0x15F5u, 0x1010u, 0, 0x0100u}}},
    /* Hellenic, lament: no organ. Half time, the kick at a gallop under the bass's eighths, a kick roll into each
     * fourth bar's end */
    {1u << SUB_HELLENIC, DS_DOOM, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_RHY_LEAD, BM_PEDAL_8TH, 1, 0},
     &DET_LAMENT, 0,
     {{0xDDDDu, 0x0100u, 0, 0x0001u}, {0xDDDDu, 0x0100u, 0, 0}, {0xDDDDu, 0x0100u, 0, 0}, {0xFDDDu, 0x0100u, 0, 0}}},
    /* Hellenic, war: no organ. A kick with each chord, the snare on three, toms with the sixteenths, a crash on
     * each bar */
    {1u << SUB_HELLENIC, DS_DOOM, 0xF0F0u,
     {100, 0, 100, 100, 14, 54, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_WAR, 0,
     {{0x0101u, 0xF1F0u, 0, 0x0001u}, {0x1101u, 0x01F0u, 0, 0x0001u}, {0x0101u, 0xF1F0u, 0, 0x0001u}, {0x1501u, 0xC1F0u, 0, 0x0001u}}},
    /* Hellenic, pyrrhic: no organ. On the deep kit a kick on each seven's first stroke, the snare with the second
     * of them, and a tom with each other stroke; a tom roll through each fourth bar's last beat */
    {1u << SUB_HELLENIC, DS_DOOM, 0xF428u,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_PYRRHIC, 0,
     {{0x0081u, 0x54A8u, 0, 0x0001u}, {0x0081u, 0x54A8u, 0, 0}, {0x0081u, 0x54A8u, 0, 0x0001u}, {0x0081u, 0xF4A8u, 0, 0}}},
    /* Hellenic, styx: no organ. Half time under the kick in sixteenths, the snare on three; one more snare before
     * every other bar's end, and a snare roll on each fourth bar's last beat */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_STYX, 0,
     {{0xFFFFu, 0x0100u, 0, 0x0001u}, {0xFFFFu, 0x4100u, 0, 0}, {0xFFFFu, 0x0100u, 0, 0x0001u}, {0xFFFFu, 0xF100u, 0, 0}}},
    /* Hellenic, orphic: its tom stomp on the deep kit, toms on two and four and the snare on three; one more kick
     * before every other bar's end, and two toms at each fourth bar's end */
    {1u << SUB_HELLENIC, DS_DOOM, 0xF0F0u,
     {100, 100, 100, 100, 14, 44, RSEL_NONE, SSEL_MAIN, DG_WRITTEN, GM_DEF, BM_DRONE_LAMENT, 1, 0},
     &DET_ORPHIC, &DET_ORPHIC_LINE,
     {{0x0445u, 0x1110u, 0, 0x0001u}, {0x4445u, 0x1110u, 0, 0}, {0x0445u, 0x1110u, 0, 0x0001u}, {0x4445u, 0xD110u, 0, 0}}},
    /* Hellenic, hydra: no organ. A kick with each sixteenth of the bursts and the snare on three; in the fourth bar
     * a kick and the snare with each of its two chords */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_HYDRA, 0,
     {{0x7F7Fu, 0x0100u, 0, 0x0001u}, {0x7F7Fu, 0x0100u, 0, 0}, {0x7F7Fu, 0x0100u, 0, 0x0001u}, {0x117Fu, 0x1100u, 0, 0}}},
    /* Hellenic, embaterion: the kick on every beat; the snare on two and four with a stroke a sixteenth before each,
     * and two more into the next bar; in the fourth bar the snare on three too, and none into the next bar */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 90, 100, 100, 14, 44, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_EMBATERION, 0,
     {{0x1111u, 0xD818u, 0, 0x0001u}, {0x1111u, 0xD818u, 0, 0}, {0x1111u, 0xD818u, 0, 0x0001u}, {0x1111u, 0x1918u, 0, 0}}},
    /* Hellenic, cyclops: no organ. A kick with each stroke, the snare with the low note, and a kick roll through
     * the bar's last beat; in the fourth bar the kick and the snare with each of its last four strokes */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_CYCLOPS, 0,
     {{0xF51Du, 0x0010u, 0, 0x0001u}, {0xF51Du, 0x0010u, 0, 0}, {0xF51Du, 0x0010u, 0, 0x0001u}, {0x551Du, 0x5510u, 0, 0}}},
    /* Hellenic, triumph: its march, the kick at a bounce, the snare on two and four and toms after them: a tom an
     * eighth before the end of the first and the third bar; in the other two a tom an eighth after three and one
     * on the last sixteenth, with one more kick between them */
    {1u << SUB_HELLENIC, DS_GALLOP, 0xC400u,
     {100, 90, 100, 100, 14, 44, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_TRIUMPH, 0,
     {{0x0D45u, 0x5010u, 0, 0x0001u}, {0x4D45u, 0x9410u, 0, 0}, {0x0D45u, 0x5010u, 0, 0x0001u}, {0x4D45u, 0x9410u, 0, 0}}},
    /* Hellenic, labyrinth: no organ. The kick on one and in sixteenths from the leap to the fourth beat, the snare
     * on two and four; one more snare before each fourth bar's end */
    {1u << SUB_HELLENIC, DS_GALLOP, 0,
     {100, 0, 100, 100, 14, 44, RSEL_NONE, SSEL_NONE, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_LABYRINTH, 0,
     {{0x0FC1u, 0x1010u, 0, 0x0001u}, {0x0FC1u, 0x1010u, 0, 0}, {0x0FC1u, 0x1010u, 0, 0x0001u}, {0x0FC1u, 0x5010u, 0, 0}}},
    /* DSBM, choke: its d-beat with no ride, a crash on one and three; in the last bar a kick and a crash with
     * each stab, the snare still on the offbeats */
    {1u << SUB_DSBM, DS_DBEAT, 0,
     {100, 40, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, 0},
     &DET_CHOKE, 0,
     {{0x2929u, 0x4444u, 0, 0x0101u}, {0x2929u, 0x4444u, 0, 0x0101u}, {0x2929u, 0x4444u, 0, 0x0101u}, {0x1111u, 0x4444u, 0, 0x1111u}}},
    /* DSBM, drag: its own half time: the kick on one and before the snare on three, the ride in quarters, and on
     * four two toms, the middle and the low, with the chord struck again; two more kicks into each fourth bar's
     * end */
    {1u << SUB_DSBM, DS_DOOM, 0x5000u,
     {100, 60, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_DRONE_LAMENT, 1, 0},
     &DET_DRAG, 0,
     {{0x0041u, 0x5100u, 0x1111u, 0x0001u}, {0x0041u, 0x5100u, 0x1111u, 0}, {0x0041u, 0x5100u, 0x1111u, 0x0001u}, {0xC041u, 0x5100u, 0x1111u, 0}}},
    /* DSBM, sink: the kick and the snare with each chord, a crash on one and three; no ride */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 40, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, 0},
     &DET_SINK, 0,
     {{0x1111u, 0x1111u, 0, 0x0101u}, {0x1111u, 0x1111u, 0, 0x0101u}, {0x1111u, 0x1111u, 0, 0x0101u}, {0x1111u, 0x1111u, 0, 0x0101u}}},
    /* DSBM, burst: half time, the snare on three under the ride in quarters, and a double kick that comes in
     * bursts: the last beat of the first bar, the last two of the second, the last three of the third; then one
     * bar of blast, the blast as an event */
    {1u << SUB_DSBM, DS_BLAST, 0,
     {100, 44, 100, 100, 12, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_BURST, 0,
     {{0xF001u, 0x0100u, 0x1111u, 0x0001u}, {0xFF01u, 0x0100u, 0x1111u, 0}, {0xFFF1u, 0x0100u, 0x1111u, 0x0001u}, {0x5555u, 0xAAAAu, 0x5555u, 0x0001u}}},
    /* DSBM, numb: on the deep kit a kick with each muted stroke, with the chord and on four, and the snare with
     * the chord, on three, with a crash in the first bar and the third; two more snare strokes, in sixteenths, into
     * each fourth bar's end. No ride */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 40, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, ARR_SYN_LOW},
     &DET_NUMB, 0,
     {{0x1149u, 0x0100u, 0, 0x0100u}, {0x1149u, 0x0100u, 0, 0}, {0x1149u, 0x0100u, 0, 0x0100u}, {0x1149u, 0xC100u, 0, 0}}},
    /* DSBM, stagger: the kick in eighths, and the snare with each stroke of the limp; once more on each fourth
     * bar's last eighth. No ride */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 44, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, ARR_SYN_X2},
     &DET_STAGGER, 0,
     {{0x5555u, 0x0441u, 0, 0x0001u}, {0x5555u, 0x0441u, 0, 0}, {0x5555u, 0x0441u, 0, 0x0001u}, {0x5555u, 0x4441u, 0, 0}}},
    /* DSBM, sigh: a kick roll all through, and the snare with each sigh's second note, an eighth after two and
     * after four; one more snare stroke into each fourth bar's end. No ride */
    {1u << SUB_DSBM, DS_BLAST, 0,
     {100, 60, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, 0},
     &DET_SIGH, 0,
     {{0xFFFFu, 0x4040u, 0, 0x0001u}, {0xFFFFu, 0x4040u, 0, 0}, {0xFFFFu, 0x4040u, 0, 0x0001u}, {0xFFFFu, 0xC040u, 0, 0}}},
    /* DSBM, slump: the kick and the snare together with each chord, and a crash on each bar's one. From the second
     * bar a kick an eighth before three too, with one an eighth before the bar's end in the second and one an
     * eighth after three in the last two, where the snare is on three with no chord. The ride in quarters, and
     * three toms in sixteenths into each fourth bar's end */
    {1u << SUB_DSBM, DS_DOOM, 0xE000u,
     {100, 44, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_RIFF_LOCK, 1, ARR_SYN_X4},
     &DET_SLUMP, 0,
     {{0x1111u, 0x1111u, 0x1111u, 0x0001u}, {0x4141u, 0x0101u, 0x1111u, 0x0001u}, {0x0441u, 0x0101u, 0x1111u, 0x0001u}, {0x0441u, 0xE101u, 0x1111u, 0x0001u}}},
    /* DSBM, turns: under the wall the kick in two sixteenths on one and from the eighth after three, the snare on
     * three, the ride in quarters and a crash. Under the clean guitar the ride in eighths, the kick on one and on the
     * eighths after one, after two and after three, and the snare on the bar's last eighth alone; in each fourth
     * bar one more kick with it and one more snare stroke after it */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 52, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, ARR_SYN_X2},
     &DET_TURNS, 0,
     {{0x0C03u, 0x0100u, 0x1111u, 0x0001u}, {0x0445u, 0x4000u, 0x5555u, 0}, {0x0C03u, 0x0100u, 0x1111u, 0x0001u}, {0x4445u, 0xC000u, 0x5555u, 0}}},
    /* DSBM, knell: a kick with each open chord, and the snare late, with the palm-muted stroke an eighth after
     * three; on three too in each fourth bar. The ride in quarters */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 44, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_POWER_CHUG, BM_RIFF_LOCK, 1, ARR_SYN_X2},
     &DET_KNELL, 0,
     {{0x4011u, 0x0400u, 0x1111u, 0x0001u}, {0x4011u, 0x0400u, 0x1111u, 0}, {0x4011u, 0x0400u, 0x1111u, 0x0001u}, {0x4011u, 0x0500u, 0x1111u, 0}}},
    /* DSBM, shudder: on the deep kit the kick in two sixteenths on one, and the kick and the snare with each of the
     * two strokes; the snare once more on the bar's last eighth. No ride */
    {1u << SUB_DSBM, DS_DOOM, 0,
     {100, 44, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_PEDAL_8TH, 1, ARR_SYN_X2},
     &DET_SHUDDER, 0,
     {{0x0503u, 0x4500u, 0, 0x0001u}, {0x0503u, 0x4500u, 0, 0}, {0x0503u, 0x4500u, 0, 0x0001u}, {0x0503u, 0x4500u, 0, 0}}},
    /* DSBM, nocturne: its d-beat under the ride in quarters, with the middle tom where the third kick of each half
     * bar would be; one more snare stroke into each fourth bar's end */
    {1u << SUB_DSBM, DS_DBEAT, 0x2020u,
     {100, 48, 100, 100, 14, 80, RSEL_NONE, SSEL_PAD, DG_WRITTEN, GM_DEF, BM_LYRICAL, 1, ARR_SYN_X4},
     &DET_NOCTURNE, 0,
     {{0x0909u, 0x6464u, 0x1111u, 0x0001u}, {0x0909u, 0x6464u, 0x1111u, 0}, {0x0909u, 0x6464u, 0x1111u, 0x0001u}, {0x0909u, 0xE464u, 0x1111u, 0}}},
},
};
#undef T
#undef S
#undef P
#undef A
#undef C
#undef R

/* ------------------------------------------- the INTRO bank: twelve for each preset --- */
enum {
    IDRM_SILENT,
    IDRM_DOOM_STOMP,
    IDRM_TOM_MARCH,
    IDRM_SNARE_BUILD,
    IDRM_CYM_SWELL,
    IDRM_WAR_COUNTIN,
    IDRM_HALF_OVER,
    IDRM_TIMP_BELL,
    IDRM_GALLOP_BUILD,
    IDRM_FUNERAL_TOLL
};
enum {
    IPICK_NONE,
    IPICK_TOM_CASC,
    IPICK_SNARE_CRESC,
    IPICK_WAR_TRASH,
    IPICK_DOOM_FUNERAL,
    IPICK_DBLKICK_CHOKE,
    IPICK_DEADSTOP_FLAM,
    IPICK_TIMP_ROLL
};
#define IF_CLEAN_B02    (1u << 0)  /* GM_CLEAN_ARP bars 0-2 -> gmode_b3 roaring bar 3 */
#define IF_GTR_SWELL    (1u << 1)  /* slow volume-knob guitar swell */
#define IF_SYN_SWELL    (1u << 2)  /* slow dark synth/organ pad bloom */
#define IF_FEEDBACK     (1u << 3)  /* cranked 4x12 3rd-harmonic (+19st) feedback on ART_SUST */
#define IF_SOLO_R_B01   (1u << 4)  /* solo high R lead bars 0-1 -> low L bed slams bar 2 */
#define IF_SYN_SOLO_B01 (1u << 5)  /* hush chord voices bars 0-1 -> bloom bar 2 */
#define IF_SHRIEK_B2    (1u << 6)  /* trigger distant wail/shriek at bar 2 */
#define IF_SHRIEK_B3    (1u << 7)  /* trigger climax shriek at bar 3 */
#define IF_RIGHT_HAND   (1u << 8)  /* SC_PIANO: its right hand plays too, bars 0-3 */
#define IF_TWO_STRINGS  (1u << 9)  /* Raw: a guitar on the riff plays it on two strings, its strokes heard (gtr_alone) */
#define IF_OCT_WALL     (1u << 10) /* Gaze: GM_OCT_UP has the wall an octave up, as in its sections (gtr_set_strings) */
#define IF_WIND_GUST    (1u << 11) /* lift subtle wind during eerie Raw/Gaze intros */
#define IF_RIGHT_X4     (1u << 12) /* SC_PIANO: the right hand of IF_RIGHT_HAND strikes in eighths, as a row's ARR_SYN_X4 has it */

typedef struct {
    uint8_t gtr_b[4];
    uint8_t syn_b[4];
    uint8_t bas_b[4];
    uint8_t drm_b[4];
    uint8_t wnd_b[4];
    uint8_t shk_b[4];
    uint8_t gmode;
    uint8_t gmode_b3;
    uint8_t bmode;
    uint8_t ssel;
    uint8_t idrm;
    uint8_t ipick;
    uint8_t mono_bars;
    uint16_t flags;
} bm_intro_t;

/* The INTROs each preset has: six, or twelve once its rows 7 to 12 are written.
 * A song draws a number among twelve, and a preset with six counts it round its six: it plays the INTRO it has
 * always drawn. To add a preset's INTROs: its rows 7 to 12 here, the riff of each in gen_intro_phrase() (and its
 * line in gen_intro_syn_phrase()), and 12 for it in this table */
static const uint8_t INTRO_N[EN_NSUBGENRES] = {12, 12, 12, 12, 12, 12};
static const bm_intro_t INTRO_BANK[EN_NSUBGENRES][EN_NINTROS] = {
/* 0. RAW (Darkthrone / Burzum / Mayhem / Bathory — ZERO synth)
 * The first, the second and the fourth open with one guitar and no band under it: on two strings (IF_TWO_STRINGS),
 * because on one string each opened on one steady tone */
{
    {{94,96,98,100}, {0,0,0,0}, {0,0,68,85}, {0,0,0,92}, {95,88,65,45}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_NONE, IDRM_SILENT, IPICK_TOM_CASC, 4, IF_TWO_STRINGS | IF_WIND_GUST},
    {{88,92,98,100}, {0,0,0,0}, {0,0,72,86}, {0,0,0,82}, {100,95,80,60}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_NONE, IDRM_SILENT, IPICK_DOOM_FUNERAL, 2, IF_TWO_STRINGS | IF_WIND_GUST},
    {{98,98,100,100}, {0,0,0,0}, {82,86,94,100}, {84,86,92,96}, {55,48,40,30}, {0,0,0,0},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_RIFF_LOCK, SSEL_NONE, IDRM_DOOM_STOMP, IPICK_DEADSTOP_FLAM, 0, 0},
    {{96,98,100,100}, {0,0,0,0}, {0,0,88,96}, {0,0,84,96}, {45,35,20,15}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_RIFF_LOCK, SSEL_NONE, IDRM_TOM_MARCH, IPICK_WAR_TRASH, 2, IF_TWO_STRINGS},
    {{86,94,100,100}, {0,0,0,0}, {58,72,88,96}, {52,62,76,92}, {75,65,50,35}, {0,55,88,40},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_NONE, IDRM_CYM_SWELL, IPICK_TOM_CASC, 2, IF_FEEDBACK | IF_SHRIEK_B2 | IF_WIND_GUST},
    {{92,94,100,100}, {0,0,0,0}, {0,0,80,92}, {0,0,0,92}, {90,82,55,35}, {0,0,0,0},
     GM_RHY_LEAD, GM_RHY_LEAD, BM_PEDAL_8TH, SSEL_NONE, IDRM_SILENT, IPICK_TOM_CASC, 0, IF_SOLO_R_B01 | IF_WIND_GUST},
    /* 7 to 12. A guitar that plays with no band
     * under it is on power chords, or on two strings with strokes that are heard (IF_TWO_STRINGS, or the lead). They
     * are in the order in which every engine check passes with each number: a song's draws after its INTRO move
     * with the INTRO, and by numbers 10 and 12 Raw's sections have no second as quiet as its first buildup's quietest
     *  7: the lead over the low fifths and the whole band from the first bar, in half time */
    {{96,98,100,100}, {0,0,0,0}, {86,90,96,100}, {84,88,92,98}, {40,32,24,16}, {0,0,0,0},
     GM_RHY_LEAD, GM_RHY_LEAD, BM_PEDAL_8TH, SSEL_NONE, IDRM_HALF_OVER, IPICK_SNARE_CRESC, 0, 0},
    /*  8: power chords held over the bass, no drum before the snare's crescendo; one cry in the third bar */
    {{92,94,98,100}, {0,0,0,0}, {80,84,90,96}, {0,0,0,92}, {90,84,70,50}, {0,55,88,40},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_DRONE_LAMENT, SSEL_NONE, IDRM_SILENT, IPICK_SNARE_CRESC, 0, IF_SHRIEK_B2 | IF_WIND_GUST},
    /*  9: one guitar's power chord rings into feedback under the d-beat; both on the riff, and the bass, from the third bar */
    {{84,88,98,100}, {0,0,0,0}, {0,0,90,96}, {88,92,96,100}, {70,60,40,30}, {0,0,0,0},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_RIFF_LOCK, SSEL_NONE, IDRM_WAR_COUNTIN, IPICK_WAR_TRASH, 2, IF_FEEDBACK},
    /* 10: one guitar's tremolo line over a funeral toll; the bass under its second half */
    {{92,94,98,100}, {0,0,0,0}, {0,0,76,90}, {84,86,90,96}, {85,78,60,40}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_NONE, IDRM_FUNERAL_TOLL, IPICK_DOOM_FUNERAL, 4, IF_TWO_STRINGS | IF_WIND_GUST},
    /* 11: the toms and the bass march alone; both guitars on the riff from the third bar */
    {{0,0,98,100}, {0,0,0,0}, {88,92,96,100}, {86,90,94,98}, {50,42,28,18}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_NONE, IDRM_TOM_MARCH, IPICK_TOM_CASC, 0, 0},
    /* 12: one guitar on a pedal riff over the bass, both from the third bar, where the drums build in */
    {{94,96,100,100}, {0,0,0,0}, {70,78,90,98}, {0,0,84,96}, {60,50,35,25}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_NONE, IDRM_SNARE_BUILD, IPICK_DBLKICK_CHOKE, 2, IF_TWO_STRINGS},
},
/* 1. COSMIC (Space/Astral: Darkspace / Mesarthim / Mare Cognitum / Spectral Lore / Blut Aus Nord)
 * No shriek in an INTRO of it: its singer never sings where the band plays low (shriek_trigger()) */
{
    {{0,0,66,100}, {58,82,92,86}, {68,82,92,98}, {0,0,68,94}, {100,96,84,68}, {0,48,96,55},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_INT, IDRM_CYM_SWELL, IPICK_SNARE_CRESC, 0, IF_GTR_SWELL | IF_SYN_SWELL},
    {{0,0,76,100}, {94,98,96,90}, {0,0,76,94}, {0,0,0,94}, {72,64,56,48}, {0,0,0,0},
     GM_OCT_UP, GM_OCT_UP, BM_DRONE_LAMENT, SSEL_INT, IDRM_SILENT, IPICK_DBLKICK_CHOKE, 0, IF_GTR_SWELL | IF_SYN_SOLO_B01},
    {{92,96,100,100}, {48,62,78,86}, {0,54,86,98}, {0,0,0,94}, {76,68,58,48}, {0,0,0,0},
     GM_RHY_LEAD, GM_RHY_LEAD, BM_PEDAL_8TH, SSEL_PAD, IDRM_SILENT, IPICK_DBLKICK_CHOKE, 0, IF_SOLO_R_B01},
    {{88,92,96,100}, {58,68,78,84}, {0,46,76,94}, {0,0,0,92}, {86,80,72,64}, {0,0,0,0},
     GM_CLEAN_ARP, GM_DEF, BM_DRONE_LAMENT, SSEL_PAD, IDRM_SILENT, IPICK_SNARE_CRESC, 0, IF_CLEAN_B02},
    {{94,96,100,100}, {68,78,86,82}, {82,88,94,100}, {74,80,86,92}, {84,78,70,62}, {0,55,98,50},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_INT, IDRM_FUNERAL_TOLL, IPICK_DEADSTOP_FLAM, 0, IF_FEEDBACK},
    {{92,96,100,100}, {72,80,88,92}, {78,86,94,100}, {78,86,94,100}, {64,58,50,42}, {0,0,52,92},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_INT, IDRM_SNARE_BUILD, IPICK_DBLKICK_CHOKE, 2, 0},
    /* 7 to 12. No tom and no gong, as in its
     * sections: its kit is one drum machine. The four ways in that are new to its INTROs are beats its sections play
     * (half time, a slow stomp, a gallop, the d-beat). The tenth has no keys and the eleventh no drum in its first two
     * bars: with them each counted over what the cost guard allows an INTRO (tools/bm_cost.py, INTRO_MAX; Cosmic's
     * keys are a fifth of what a second of it costs)
     * They are in the order in which every engine check passes with each number: a song's draws after its INTRO move
     * with the INTRO, and three checks of the keys read where they fall
     *  7: one guitar alone on a tremolo riff; both, the bass and the keys' chord from the third bar, over a gallop */
    {{92,96,100,100}, {0,0,70,82}, {0,0,90,98}, {0,0,88,96}, {90,84,60,48}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_GALLOP_BUILD, IPICK_DBLKICK_CHOKE, 2, 0},
    /*  8: a chug in power chords over a slow stomp, the bass locked to it; the keys hold the chord */
    {{96,98,100,100}, {60,68,76,80}, {88,92,96,100}, {84,88,92,98}, {60,52,44,36}, {0,0,0,0},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_RIFF_LOCK, SSEL_PAD, IDRM_DOOM_STOMP, IPICK_DEADSTOP_FLAM, 0, 0},
    /*  9: the two guitars in thirds on a run of eighths over a cymbal swell and the bass; the keys hold one note a bar */
    {{92,96,100,100}, {56,62,70,76}, {70,78,88,96}, {60,66,80,92}, {80,72,62,52}, {0,0,0,0},
     GM_TWIN3, GM_TWIN3, BM_DRONE_LAMENT, SSEL_INT, IDRM_CYM_SWELL, IPICK_DBLKICK_CHOKE, 0, 0},
    /* 10: the lead over its bed of fifths, the bass and the drums in half time from the first bar; no keys */
    {{94,96,100,100}, {0,0,0,0}, {82,88,94,100}, {80,86,92,98}, {70,62,54,46}, {0,0,0,0},
     GM_RHY_LEAD, GM_RHY_LEAD, BM_PEDAL_8TH, SSEL_NONE, IDRM_HALF_OVER, IPICK_SNARE_CRESC, 0, 0},
    /* 11: both guitars an octave up on a slow line, the keys' line against it, the bass held; the d-beat from the third bar */
    {{94,96,100,100}, {70,78,86,90}, {84,88,94,100}, {0,0,94,100}, {58,50,42,34}, {0,0,0,0},
     GM_OCT_UP, GM_OCT_UP, BM_DRONE_LAMENT, SSEL_INT, IDRM_WAR_COUNTIN, IPICK_WAR_TRASH, 0, 0},
    /* 12: the drum machine, the bass and the keys' sequence with no guitar; both guitars from the third bar */
    {{0,0,98,100}, {86,90,84,80}, {86,90,96,100}, {80,86,94,100}, {56,50,42,34}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_INT, IDRM_SNARE_BUILD, IPICK_SNARE_CRESC, 0, 0},
},
/* 2. CRADLE (Symphonic: Cradle of Filth / Emperor / Obtained Enslavement) */
{
    {{0,0,0,0}, {96,98,100,100}, {0,0,76,90}, {0,0,0,94}, {24,20,16,12}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_INT, IDRM_SILENT, IPICK_TOM_CASC, 0, IF_SYN_SOLO_B01},
    {{0,0,0,0}, {58,82,96,100}, {76,84,92,98}, {0,0,68,94}, {28,22,16,12}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_INT, IDRM_CYM_SWELL, IPICK_DBLKICK_CHOKE, 0, IF_SYN_SWELL},
    {{94,96,100,100}, {88,90,94,96}, {88,90,96,100}, {86,88,92,98}, {14,12,10,8}, {0,0,0,0},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_RIFF_LOCK, SSEL_INT, IDRM_DOOM_STOMP, IPICK_DBLKICK_CHOKE, 0, 0},
    {{0,0,0,92}, {92,96,98,86}, {0,0,78,94}, {0,0,0,94}, {22,18,14,10}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_INT, IDRM_SILENT, IPICK_TOM_CASC, 0, IF_SYN_SOLO_B01},
    {{0,0,94,100}, {96,98,88,82}, {52,62,92,100}, {0,0,86,96}, {16,14,10,8}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_INT, IDRM_GALLOP_BUILD, IPICK_DBLKICK_CHOKE, 0, 0},
    {{0,0,0,0}, {52,76,94,100}, {68,78,88,96}, {78,80,88,96}, {32,26,20,14}, {0,0,55,88},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_INT, IDRM_TIMP_BELL, IPICK_TIMP_ROLL, 0, IF_SYN_SWELL | IF_SHRIEK_B3},
    /* 7 to 12. The keys play in every one, as
     * in its sections. Its distorted guitars are oscillators: none plays one line with no band under it, and none is
     * the lead over its fifths. Five ways in are new to its INTROs: four are beats its sections play, on the kit they
     * play them on (half time, the d-beat, a march on the toms, a slow toll), and the fifth is the snare's build.
     * In the seventh the keys wait for the third bar and in the eighth for the second: with the keys in all four
     * bars each counted over what the cost guard allows an INTRO (tools/bm_cost.py, INTRO_MAX; Cradle's keys are
     * over a quarter of what a second of it costs).
     * They are in the order in which every engine check passes with each number: a song's draws after its INTRO move
     * with the INTRO, and two checks of the keys read where they fall
     *  7: both guitars an octave up on an anthem, half time from the first bar; the keys' long notes over it from the third */
    {{94,96,100,100}, {0,0,92,96}, {86,90,96,100}, {84,88,92,98}, {16,14,10,8}, {0,0,0,0},
     GM_OCT_UP, GM_OCT_UP, BM_LYRICAL, SSEL_INT, IDRM_HALF_OVER, IPICK_SNARE_CRESC, 0, 0},
    /*  8: both guitars on a tremolo run over the d-beat from the first bar; the keys hold the chord from the second,
     * and one cry in the third */
    {{96,98,100,100}, {0,84,90,94}, {88,92,96,100}, {88,92,96,100}, {14,12,10,8}, {0,55,88,40},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_WAR_COUNTIN, IPICK_WAR_TRASH, 0, IF_SHRIEK_B2},
    /*  9: both guitars' muted chug under the keys' chord, the bass in eighths and no drum; the snare builds in from the third bar */
    {{88,92,98,100}, {76,82,88,92}, {78,84,92,98}, {0,0,86,96}, {22,18,12,8}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_SNARE_BUILD, IPICK_DBLKICK_CHOKE, 0, 0},
    /* 10: the clean guitars' arpeggio over the keys' chord, which swells in, and the bass from the second bar; no drum
     * before the snare's crescendo in the last bar, where both guitars strike the chord and run up in tremolo */
    {{88,92,96,100}, {50,60,70,80}, {0,60,76,94}, {0,0,0,94}, {26,22,16,12}, {0,0,0,0},
     GM_CLEAN_ARP, GM_DEF, BM_DRONE_LAMENT, SSEL_PAD, IDRM_SILENT, IPICK_SNARE_CRESC, 0, IF_CLEAN_B02 | IF_SYN_SWELL},
    /* 11: power chords held under the keys' slow line, over a funeral toll */
    {{92,94,98,100}, {86,90,94,96}, {84,88,94,100}, {84,86,90,96}, {22,18,14,10}, {0,0,0,0},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_DRONE_LAMENT, SSEL_INT, IDRM_FUNERAL_TOLL, IPICK_DOOM_FUNERAL, 0, 0},
    /* 12: the toms' march, the bass and the keys' fanfare with no guitar; power chords on the march from the third bar */
    {{0,0,98,100}, {92,96,92,90}, {86,90,96,100}, {86,90,94,98}, {18,14,10,8}, {0,0,0,0},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_PEDAL_8TH, SSEL_INT, IDRM_TOM_MARCH, IPICK_TOM_CASC, 0, 0},
},
/* 3. GAZE (Blackgaze: Alcest / Deafheaven / MBV / Slowdive) */
{
    {{94,96,98,100}, {42,46,50,48}, {58,68,84,96}, {54,60,74,94}, {42,36,28,20}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_PAD, IDRM_CYM_SWELL, IPICK_SNARE_CRESC, 0, 0},
    {{34,64,88,100}, {44,62,72,56}, {0,48,78,94}, {0,0,0,90}, {60,52,42,30}, {0,0,0,0},
     GM_CLEAN_ARP, GM_DEF, BM_LYRICAL, SSEL_PAD, IDRM_SILENT, IPICK_SNARE_CRESC, 0, IF_CLEAN_B02 | IF_GTR_SWELL | IF_SYN_SWELL},
    {{92,94,100,100}, {30,36,48,50}, {0,0,86,98}, {0,0,80,98}, {38,32,22,16}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_LYRICAL, SSEL_PAD, IDRM_SNARE_BUILD, IPICK_SNARE_CRESC, 2, 0},
    {{36,66,90,98}, {48,64,74,64}, {0,0,76,92}, {0,0,0,88}, {100,92,76,55}, {0,0,0,0},
     GM_CLEAN_ARP, GM_CLEAN_ARP, BM_DRONE_LAMENT, SSEL_INT, IDRM_SILENT, IPICK_SNARE_CRESC, 0, IF_GTR_SWELL | IF_WIND_GUST},
    {{96,98,100,100}, {44,48,52,50}, {88,92,96,100}, {86,90,94,98}, {30,26,20,16}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_LYRICAL, SSEL_PAD, IDRM_HALF_OVER, IPICK_SNARE_CRESC, 0, 0},
    {{26,56,86,100}, {42,54,62,54}, {0,52,82,96}, {0,0,76,96}, {52,44,32,20}, {0,0,0,0},
     GM_OCT_UP, GM_OCT_UP, BM_PEDAL_8TH, SSEL_PAD, IDRM_SNARE_BUILD, IPICK_SNARE_CRESC, 0, IF_GTR_SWELL},
    /* 7 to 12. The keys hold the chord in every
     * one, as in five of its first six, 30 dB under the guitars: an INTRO of Gaze's is told by its guitars and its drums. No
     * clean guitar: with the song stopped a key plays that INTRO's guitar, and on the clean one its note is not held
     * to its pitch (as in the second and the fourth). No lead over its fifths, the oscillators'
     * one line that reads as a synth, no cry, no tom and no gong. Gaze's wall is three notes on each guitar;
     * in tremolo the left guitar keeps three and the right plays one line. Where no drum plays under the guitars they
     * play the wall's chords, never in tremolo. Four ways in are new to its INTROs and are beats its sections
     * play, on the kit they play them on: the d-beat, a gallop, and a slow stomp and a slow toll on the doom kit.
     * They are in the order in which every engine check passes with each number: a song's draws after its INTRO move
     * with the INTRO, and two checks of the keys read where they fall
     *  7: the wall with no band under it but the keys' chord, on a build: two chords in the first bar, four in the
     * second, eight in each of the last two; the bass from the second bar, no drum before the snare's crescendo */
    {{92,94,98,100}, {42,46,50,48}, {0,60,80,94}, {0,0,0,92}, {50,44,34,24}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_PAD, IDRM_SILENT, IPICK_SNARE_CRESC, 0, 0},
    /*  8: the drums in half time, the bass and the keys' chord with no guitar; the wall from the third bar, a chord
     * on each beat */
    {{0,0,98,100}, {42,46,50,48}, {88,92,96,100}, {90,94,98,100}, {40,34,24,16}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_HALF_OVER, IPICK_DBLKICK_CHOKE, 0, 0},
    /*  9: both guitars in tremolo on a run of eighths over a slow stomp, the whole band from the first bar */
    {{96,98,100,100}, {44,48,52,50}, {88,92,96,100}, {86,90,94,98}, {30,26,20,16}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_DOOM_STOMP, IPICK_DOOM_FUNERAL, 0, 0},
    /* 10: the two guitars in thirds on a run of eighths over the d-beat, the whole band from the first bar */
    {{96,98,100,100}, {44,48,52,50}, {86,90,96,100}, {88,92,96,100}, {30,26,20,16}, {0,0,0,0},
     GM_TWIN3, GM_TWIN3, BM_DRONE_LAMENT, SSEL_PAD, IDRM_WAR_COUNTIN, IPICK_WAR_TRASH, 0, 0},
    /* 11: the wall an octave up, two chords a bar over a slow toll and the bass */
    {{94,96,98,100}, {42,46,50,48}, {70,78,88,96}, {80,84,90,96}, {42,36,28,20}, {0,0,0,0},
     GM_OCT_UP, GM_OCT_UP, BM_LYRICAL, SSEL_PAD, IDRM_FUNERAL_TOLL, IPICK_SNARE_CRESC, 0, IF_OCT_WALL},
    /* 12: one guitar strums the chord in eighths with no band under it but the keys' chord; both guitars, the bass and
     * a gallop from the third bar */
    {{94,96,100,100}, {42,46,50,48}, {0,0,88,98}, {0,0,84,98}, {40,34,24,16}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_GALLOP_BUILD, IPICK_DBLKICK_CHOKE, 2, 0},
},
/* 4. HELLENIC (Rotting Christ / Varathron / Necromantia / Kawir / Macabre Omen) */
{
    /* 0: Byzantine/Phrygian Clean Acoustic Lament (bars 0-2) -> Bar-3 Roaring Band Drop */
    {{92,95,98,100}, {42,52,62,56}, {0,0,78,96}, {0,0,0,92}, {62,54,42,24}, {0,0,0,0},
     GM_CLEAN_ARP, GM_DEF, BM_DRONE_LAMENT, SSEL_INT, IDRM_SILENT, IPICK_TOM_CASC, 0, IF_CLEAN_B02 | IF_SYN_SWELL},
    /* 1: Necromantia Lone 8-String Fuzzed Bass + Occult Organ Drone -> Bar-2 Guitar Eruption */
    {{0,0,94,100}, {88,94,80,72}, {100,100,100,100}, {74,78,86,94}, {42,34,22,14}, {0,0,76,38},
     GM_DEF, GM_DEF, BM_RIFF_LOCK, SSEL_INT, IDRM_TIMP_BELL, IPICK_TOM_CASC, 0, IF_SHRIEK_B2},
    /* 2: Varathron Swamp Doom Stomp -> Dead-Stop Flam */
    {{98,98,100,100}, {62,68,74,70}, {96,98,100,100}, {88,90,94,98}, {48,40,32,20}, {0,0,0,0},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_RIFF_LOCK, SSEL_INT, IDRM_DOOM_STOMP, IPICK_DEADSTOP_FLAM, 0, 0},
    /* 3: Rotting Christ Mid-Tempo Gallop March (lone mono L bars 0-1 -> full band bar 2) */
    {{96,98,100,100}, {0,0,52,60}, {0,0,96,100}, {0,0,90,98}, {24,18,10,8}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_RIFF_LOCK, SSEL_PAD, IDRM_GALLOP_BUILD, IPICK_DBLKICK_CHOKE, 2, 0},
    /* 4: Tribal Aegean Tom Ritual + Swelling Guitar Chant + Climax Bark */
    {{48,82,98,100}, {54,66,76,70}, {88,92,98,100}, {90,94,98,100}, {38,30,22,16}, {0,0,50,86},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_INT, IDRM_TOM_MARCH, IPICK_TOM_CASC, 0, IF_GTR_SWELL | IF_SHRIEK_B3},
    /* 5: Occult Cathedral Organ + Soaring Heroic Hellenic Solo Lead (R alone bars 0-1 -> L bed slams bar 2) */
    {{92,96,100,100}, {74,80,76,68}, {0,0,96,100}, {0,0,88,96}, {34,26,18,12}, {0,0,0,0},
     GM_RHY_LEAD, GM_RHY_LEAD, BM_PEDAL_8TH, SSEL_INT, IDRM_HALF_OVER, IPICK_TOM_CASC, 0, IF_SOLO_R_B01},
    /* 7 to 12. Its distorted guitars are
     * oscillators, on a note, its fifth and its octave: struck, muted or in tremolo they measure as chords, and a
     * chord they hold measures as the steady tone that reads as a synth in Raw's INTROs. So no new INTRO holds
     * a chord on them (the eighth holds a power chord for a beat: power chords have a voicing of their own, and
     * measure as chords held too), none is the lead over its fifths, and none has the guitars an octave up, where
     * a chord measures steadier still. The keys play in every one, 6 to 15 dB under the guitars, and 11 dB or more
     * under the clean ones. Two ways in are new to its INTROs, a slow toll and the snare's build, on the kits its
     * sections play the collapse and the double kick on; the twelfth has half time on the kit the sixth INTRO has
     * always had it on. None has a d-beat, as none of its sections does.
     * They are in the order in which every engine check passes with each number: a song's draws after its INTRO move
     * with the INTRO, and by number 7's rows a detour is under the quietest second of a song that opens with the
     * twelfth
     *  7: both guitars in tremolo on a pedal riff under the keys' slow line, over a slow toll and the bass, held */
    {{94,96,98,100}, {70,76,80,74}, {84,88,94,100}, {84,86,90,96}, {40,34,26,18}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_INT, IDRM_FUNERAL_TOLL, IPICK_DOOM_FUNERAL, 0, 0},
    /*  8: a chant in power chords, one on each beat, over the keys' chord and the bass in eighths with no drum before
     * the snare's crescendo; one cry in the third bar */
    {{92,94,98,100}, {66,72,78,72}, {86,90,94,100}, {0,0,0,92}, {56,48,38,24}, {0,55,88,40},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_PEDAL_8TH, SSEL_PAD, IDRM_SILENT, IPICK_SNARE_CRESC, 0, IF_SHRIEK_B2},
    /*  9: both guitars' muted chug over the keys' chord and the bass in eighths with no drum; struck from the third
     * bar, where the snare builds in */
    {{88,92,98,100}, {56,62,68,66}, {80,86,94,100}, {0,0,88,96}, {30,24,16,10}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_SNARE_BUILD, IPICK_DBLKICK_CHOKE, 0, 0},
    /* 10: the clean guitars' arpeggio in all four bars, over a timpani, a bell and the keys' chord; the bass from the
     * second bar, and a timpani roll in the last */
    {{90,94,98,100}, {34,38,42,40}, {0,60,78,90}, {70,74,80,88}, {58,50,40,26}, {0,0,0,0},
     GM_CLEAN_ARP, GM_CLEAN_ARP, BM_DRONE_LAMENT, SSEL_PAD, IDRM_TIMP_BELL, IPICK_TIMP_ROLL, 0, 0},
    /* 11: the war toms and the bass in eighths with no guitar and no keys; both guitars in tremolo on a turn of four
     * chords a bar, and the keys' chord, from the third bar */
    {{0,0,98,100}, {0,0,66,72}, {88,92,96,100}, {88,92,96,100}, {34,28,20,14}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_TOM_MARCH, IPICK_TOM_CASC, 0, 0},
    /* 12: the two guitars strike the chord and run in thirds over half time, the whole band from the first bar */
    {{96,98,100,100}, {60,66,72,70}, {88,92,96,100}, {86,90,94,98}, {30,24,18,12}, {0,0,0,0},
     GM_TWIN3, GM_TWIN3, BM_PEDAL_8TH, SSEL_PAD, IDRM_HALF_OVER, IPICK_SNARE_CRESC, 0, 0},
},
/* 5. DSBM (Lifelover / Thy Light / Nocturnal Depression / Austere / Burzum's "Dunkelheit") */
{
    /* 0: a clean arpeggio alone, the bass under its second half; the band comes in with the VERSE */
    {{88,92,96,100}, {0,0,40,56}, {0,0,70,84}, {0,0,0,0}, {40,36,30,24}, {0,0,0,0},
     GM_CLEAN_ARP, GM_CLEAN_ARP, BM_DRONE_LAMENT, SSEL_PAD, IDRM_SILENT, IPICK_NONE, 0, 0},
    /* 1: the same arpeggio over the keys, which swell */
    {{70,78,86,96}, {60,72,84,90}, {0,0,66,80}, {0,0,0,0}, {34,30,26,22}, {0,0,0,0},
     GM_CLEAN_ARP, GM_CLEAN_ARP, BM_DRONE_LAMENT, SSEL_PAD, IDRM_SILENT, IPICK_NONE, 0, IF_SYN_SWELL | IF_RIGHT_HAND},
    /* 2: one guitar alone on a pedal riff, then the band on a slow stomp */
    {{94,96,100,100}, {0,0,44,52}, {0,0,88,96}, {0,0,84,92}, {30,26,20,16}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_DOOM_STOMP, IPICK_NONE, 2, 0},
    /* 3: a slow tremolo over a funeral toll, a shriek in its last bar */
    {{86,92,98,100}, {40,48,56,60}, {70,78,88,96}, {70,74,80,88}, {36,30,24,20}, {0,0,40,84},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_PAD, IDRM_FUNERAL_TOLL, IPICK_DOOM_FUNERAL, 0, IF_SHRIEK_B3},
    /* 4: the keys, the bass and the guitars swelling in: keys and bass alone are 10 dB under the VERSE */
    {{44,66,86,100}, {84,90,94,90}, {72,78,86,94}, {0,0,0,80}, {38,32,26,20}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_PAD, IDRM_SILENT, IPICK_DOOM_FUNERAL, 0, IF_GTR_SWELL | IF_RIGHT_HAND},
    /* 5: the lead without its bed for two bars, over a cymbal swell and the keys, then the bed of fifths */
    {{90,94,100,100}, {0,36,50,58}, {0,0,86,96}, {50,56,72,90}, {32,28,22,18}, {0,0,0,0},
     GM_RHY_LEAD, GM_RHY_LEAD, BM_DRONE_LAMENT, SSEL_PAD, IDRM_CYM_SWELL, IPICK_NONE, 0, IF_SOLO_R_B01},
    /* 7 to 12. Nothing in them may sound like a
     * synthesizer: none has the lead, the two guitars in thirds or a guitar an octave up, each of which is one line
     * of the oscillators, a steady tone (the comment on DSBM's blocks). Where a riff strikes chords they are the
     * bar's and the nearest of DSBM's four under it, and a line in tremolo moves by scale steps and falls
     * (gen_intro_phrase). The piano plays its left hand or both, and no line: a line over them would put them 22 dB
     * back (render_synth). No cry: Silencer's intros have none, and at 200 BPM one in the third bar reads as one
     * phrase with the VERSE's first.
     * No backbeat: the d-beat is Lover's own, as its VERSE has it, and the half time is on the kit its BRIDGE has it
     * on; the toms' march is new to Lover, on the kit of its recipe (its last bar has four strokes of the snare in
     * eighths before the toms' cascade, as every preset's march has).
     * The piano is a seventh of what a second of an INTRO costs. In the tenth and the twelfth, both guitars on the
     * amp over the bass and the drums from the first bar, its left hand comes in at the second, and they cost more
     * than the costliest of the first six and less than the VERSE: an INTRO may cost what the VERSE does
     * (tools/bm_cost.py, INTRO_MAX). It is not in their first bar: after an INTRO whose first bar has
     * the piano, the last fifth of a second of a key's note in the VERSE reads a quarter of what it does after the
     * others, and with the piano there the twelfth fails the check of a held key with every number and the tenth
     * passes it with its own by 0.02 %. None leaves the piano out of its last
     * bar, after which the VERSE's first bar was 1 dB under what it is after the others.
     * They are in the order in which every engine check passes with each number: a song's draws after its INTRO move
     * with the INTRO, and four checks read where they fall (a key held in a VERSE, the voice's cries and its cracks
     * in two minutes, a detour against the song's quietest second)
     *  7: the toms' march under the piano's two hands and the bass; both guitars on a line of four tremolo notes a bar
     * from the third bar */
    {{0,0,98,100}, {72,74,78,80}, {88,92,96,100}, {86,90,94,98}, {32,28,22,18}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_TOM_MARCH, IPICK_TOM_CASC, 0, IF_RIGHT_HAND},
    /*  8: both guitars' muted chug over the bass, with no drum, the piano's left hand from the second bar; struck from
     * the third, where a kick on one and on three and the cymbals come in; the snare's crescendo in the last half bar */
    {{88,92,98,100}, {0,50,56,60}, {78,84,92,98}, {0,0,84,92}, {34,30,24,20}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_CYM_SWELL, IPICK_SNARE_CRESC, 0, 0},
    /*  9: the clean guitars on an arpeggio that falls, over half time and the bass; the piano's two hands from the
     * third bar */
    {{90,94,98,100}, {0,0,76,82}, {70,78,86,92}, {76,80,86,92}, {34,30,24,20}, {0,0,0,0},
     GM_CLEAN_ARP, GM_CLEAN_ARP, BM_LYRICAL, SSEL_PAD, IDRM_HALF_OVER, IPICK_SNARE_CRESC, 0, IF_RIGHT_HAND},
    /* 10: power chords struck over a slow stomp, the bass locked to them; the piano's left hand from the second bar */
    {{96,98,100,100}, {0,50,56,60}, {88,92,96,100}, {84,88,92,96}, {30,26,20,16}, {0,0,0,0},
     GM_POWER_CHUG, GM_POWER_CHUG, BM_RIFF_LOCK, SSEL_PAD, IDRM_DOOM_STOMP, IPICK_DEADSTOP_FLAM, 0, 0},
    /* 11: the piano alone, its right hand in eighths; the bass under its second half; the band comes in with the VERSE */
    {{0,0,0,0}, {86,92,96,100}, {0,0,70,84}, {0,0,0,0}, {38,34,28,22}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_DRONE_LAMENT, SSEL_PAD, IDRM_SILENT, IPICK_NONE, 0, IF_RIGHT_HAND | IF_RIGHT_X4},
    /* 12: both guitars on a run in tremolo that falls, over the d-beat and the bass in eighths, from the first bar; the
     * piano's left hand from the second */
    {{96,98,100,100}, {0,50,56,60}, {88,92,96,100}, {86,90,94,98}, {30,26,20,16}, {0,0,0,0},
     GM_DEF, GM_DEF, BM_PEDAL_8TH, SSEL_PAD, IDRM_WAR_COUNTIN, IPICK_WAR_TRASH, 0, 0},
},
};

/* ----------------------------------------------------- engine internals --- */
static int16_t par[P_NPARAMS];
int en_sounding(int p) { return (unsigned)p < P_NPARAMS ? par[p] : 0; }
static uint32_t pool = 0x5ADu;
uint32_t en_sounding_pool(void) { return pool; }
static int nsteps, steps[12];
static int deg;
static int chord_pcs[4], chord_nt;
static float tunefac = 1.0f;
static uint32_t rng = 0x6661993Au;
static uint32_t nstate = 0x1337BEEFu;

static uint8_t cur_sub = SUB_RAW, sub_changed;

/* The six layers of the band. Each has its knobs: its level, then its settings */
enum { LAY_GTR, LAY_SYN, LAY_BASS, LAY_DRM, LAY_WIND, LAY_SHK, LAY_N };
static const uint8_t LAY_VOL[LAY_N] = {P_GUITAR, P_SYNTH, P_BASS, P_DRUMS, P_WIND, P_SHRIEK};
static const uint32_t LAY_PARS[LAY_N] = {
    1u << P_GUITAR | 1u << P_GAIN | 1u << P_TREM | 1u << P_GVOIC,
    1u << P_SYNTH | 1u << P_SDENS | 1u << P_SCOL | 1u << P_SOCT,
    1u << P_BASS | 1u << P_BFUZZ,
    1u << P_DRUMS | 1u << P_DSTYLE | 1u << P_DFILL | 1u << P_CYM,
    1u << P_WIND,
    1u << P_SHRIEK,
};
#define LAY_CHOICES (1u << P_GVOIC | 1u << P_SCOL | 1u << P_SOCT | 1u << P_DSTYLE)

/* The passage: a preset switched to while the song plays arrives over PAS_BARS bars from the next bar
 * line. The amounts (PAS_GLIDE) glide from the knob turn to its end. The band and the values that are
 * choices turn at the bar line in its middle; the song goes on, its riffs and its order of sections.
 * Its key moves by steps on bar lines spread over the passage: the notes are transposed, not replaced.
 * A layer only one of its two bands plays in the bar outlives the turn: it is that band's all the way
 * (by_alt), with that preset's choices, and fades across the passage, out or in (fade).
 * PRESETS turned again cuts the passage short and starts a new one where the sound is: each layer goes on
 * from the level it has (lev0), to full when the new band plays it and to nothing when it does not.
 * While REC holds the song the passage waits. Its bar lines are the song's, so a release on another
 * sixteenth of the bar leaves the glides and fades more sixteenths or fewer: they go on from where they
 * waited, over the sixteenths there are (left).
 * At its last bar line the song's riffs are written again in the new preset's style (song_restyle()). */
#define PAS_BARS 16
#define PAS_HALF (PAS_BARS / 2)
#define PAS_GLIDE                                                                                              \
    (1u << P_TEMPO | 1u << P_GUITAR | 1u << P_GAIN | 1u << P_TREM | 1u << P_SYNTH | 1u << P_SDENS |            \
     1u << P_BASS | 1u << P_BFUZZ | 1u << P_WIND | 1u << P_SHRIEK | 1u << P_DRUMS | 1u << P_DFILL |            \
     1u << P_CYM | 1u << P_KVLT | 1u << P_REVERB | 1u << P_SIZE | 1u << P_ECHO)
static struct {
    uint8_t bars;            /* bar lines left, PAS_BARS + 1 at the knob turn; 0: no passage */
    uint8_t sub;             /* the preset it goes to */
    uint8_t alt;             /* of its two bands, the one that does not play the song: the new one to the middle, then the old */
    uint8_t at_turn;         /* the band that played the song at the knob turn */
    uint8_t on[2];           /* bit l: its preset has layer l on, for the band that plays the song [0] and for alt [1] */
    uint8_t by_alt;          /* bit l: layer l is alt's in this bar */
    uint8_t root0;           /* the root the key steps from: the one that sounded as it began */
    uint16_t pool0;          /* and the scale */
    uint16_t pool, len;      /* that preset's scale; the sixteenths of the glide, from the knob turn to the end */
    float left;              /* what the glides and fades have left, in sixteenths: those to the last bar line, until REC holds the song */
    uint32_t glide;          /* the amounts still gliding: a knob turned takes its own out */
    int16_t par[P_NPARAMS];  /* that preset's values */
    int16_t from[P_NPARAMS]; /* the values at the knob turn: the old preset's */
    float fade[LAY_N];       /* each layer's level in the passage: 1, its way out or in, or 0 */
    float lev[LAY_N][2];     /* that level, were the playing band's section without the layer [0] or with it [1] */
    float lev0[LAY_N][2];    /* where a layer starts from: lev at the knob turn, by at_turn's section; 0 and 1 when no passage ran */
} pas;
typedef char pas_glide_fits[P_NPARAMS <= 32 ? 1 : -1]; /* one bit a parameter */

/* The mode's passage: ALGORITHM turned while the song plays. The song goes on, and its scale takes the new mode's
 * notes over MODE_BARS bars by the rule a preset's passage has. The mode itself, which some of the writing reads
 * by name (the cadences of Phrygian, harmonic minor and Phrygian dominant), is the new one at its last bar line:
 * a scale one or two notes away is there four or two bars before that, under the old mode's cadences.
 * REC holds it. A stop or a new song ends it on the new mode; the mode set outright (a preset's values loaded)
 * ends it where it is; a scale set by hand ends it on that scale; a preset turned to takes the scale from where
 * it is */
#define MODE_BARS 8
static struct {
    uint8_t bars;  /* bar lines left, MODE_BARS + 1 at the knob turn; 0: no passage */
    uint8_t mode;  /* the mode it goes to */
    uint16_t pool0, pool; /* the scale that sounded as it began, and that mode's */
} mode_pas;
static void mode_key(void);
static void mode_end(void);
static void mode_land(void);
static void pas_step(uint32_t step);
static void pas_layers(void);
static void pas_key(void);
/* is a passage running, or a live switch waiting for its C_REGROW? */
static int passing(void) { return pas.bars || sub_changed; }

static void pas_swap(void) /* the two bands of a passage change places */
{
    uint8_t t;
    t = cur_sub, cur_sub = pas.alt, pas.alt = t;
    t = pas.on[0], pas.on[0] = pas.on[1], pas.on[1] = t;
}

/* The code of one layer runs as the band that plays that layer: lay_on() before it, and after it lay_to()
 * with what lay_on() gave back. Outside a passage that is always the band that plays the song */
static uint8_t lay_alt; /* cur_sub is the passage's other band for now */
static int lay_to(int alt)
{
    int was = lay_alt;
    if (alt != was) {
        pas_swap();
        lay_alt = (uint8_t)alt;
    }
    return was;
}
static int lay_on(int l) { return lay_to(pas.bars && (pas.by_alt >> l & 1u)); }

static uint8_t form_pos, song_cycle;
static uint8_t form_kept; /* a live preset switch keeps the song's order of sections until a new song starts */
static uint8_t sec = SEC_INTRO;
static uint8_t sec_bar, sec_len = 2;
static uint8_t sec_next_pending;
static uint8_t det_tap;               /* a tap of SEL waits for the bar line */
static const bm_det_t *det_pat[2];    /* the buildup and the breakdown the tap drew */
static inline const bm_det_t *det_of(uint8_t s) { return det_pat[s - SEC_BUILDUP]; } /* the pattern of a detour's section */
/* the row of the arrangement a section plays by: the playing band's, or in a detour its pattern's */
#ifdef EN_HOST
/* a test or a render chooses a kind's arrangement: its block's arr_pick-th, and of a detour's two kinds the preset's
 * arr_pick-th pattern; 0: the song's, and the one a tap draws */
static uint8_t arr_pick[EN_NSECTIONS];
#define ARR_PICK(s) arr_pick[s]
#elif defined(BM_ARR) /* a firmware that measures one draw on fm1-emu: -DBM_ARR=13,8,11,5,4,1,2,6, a number for each kind from the INTRO (13 for the INTRO: the one the song draws among six); two more choose the buildup and the breakdown */
static const uint8_t arr_pick[EN_NSECTIONS] = {BM_ARR};
#define ARR_PICK(s) arr_pick[s]
#else
#define ARR_PICK(s) 0
#endif
/* which row of the playing band's block a kind of section plays by: the song's, or the block's last when it has fewer */
static inline uint8_t arr_at(uint8_t s)
{
    const uint8_t i = ARR_PICK(s) ? (uint8_t)(ARR_PICK(s) - 1) : song.arr[s];
    return i < ARR[cur_sub][s].n ? i : (uint8_t)(ARR[cur_sub][s].n - 1u);
}
static inline const bm_arr_t *arr_row(uint8_t s)
{
    return s < SEC_BUILDUP ? &ARR[cur_sub][s].row[arr_at(s)] : &det_of(s)->arr;
}
/* The keys. key_down: the white keys that are down, the last pressed last; the band's chord is that one's.
 * live_pull_deg: the scale degree the band's chord is held on, the last white key's, kept after it is let go until
 * another white key, A#3, a new song or a stop (-1: the song's own harmony) */
#define KEY_MAX 8
static uint8_t key_down[KEY_MAX], key_n;
static int live_pull_deg = -1;
/* The black keys of the two middle octaves:
 * ty_down, the ones down, the last pressed last; key_ty, its chord type (-1: none). ty_shift: what the type moves each
 * pitch class by, so a note of the riff, the lead or the bass on the scale chord's third or fifth takes the type's
 * (chord_type()); all 0 while no type applies */
static uint8_t ty_down[KEY_MAX], ty_n;
static int8_t key_ty = -1, ty_shift[12];
static inline int ty_note(int n) { return n + ty_shift[n % 12]; }
static void pull_end(void) /* the band's chord is the song's own again */
{
    int i;
    live_pull_deg = -1;
    en_live_pc = 0xFFu;
    en_live_key = 0;
    for (i = 0; i < 12; i++)
        ty_shift[i] = 0;
}
/* The chord keys: a white key is the scale degree of its place, F I to E VII in
 * any octave; a black key is none (-1) */
static int key_deg(int note)
{
    static const int8_t DEG[12] = {4, -1, 5, -1, 6, 0, -1, 1, -1, 2, -1, 3};
    return DEG[note % 12];
}
/* the degree the keys hold, in the scale that sounds now; en_live_pc is its root. It is the degree of the key that
 * holds the chord, wrapped round by the scale's count: a scale that was short and is whole again gives the key its
 * own degree back */
static void pull_hold(void)
{
    if (live_pull_deg >= 0) {
        live_pull_deg = key_deg(en_live_key) % (nsteps > 0 ? nsteps : 1);
        en_live_pc = (uint8_t)((par[P_ROOT] + steps[live_pull_deg]) % 12);
    }
}

typedef struct {
    int8_t transpose_deg;
    int8_t oct_shift;
    uint8_t use_alt_bar4;
    uint8_t ornament_bar;
} bm_var_t;
static bm_var_t cur_var;

static float chaos_f = 0.34f, intens_f = 0.74f;
static float gtr_vol = 0.74f, gtr_gain = 0.86f, gtr_trem = 0.78f;
static float syn_vol = 0.0f, syn_dens = 0.20f;
static float bass_vol = 0.31f, bass_fuzz = 0.62f;
static float wind_vol = 0.02f, shriek_vol = 0.05f;
static float drm_vol = 0.70f, drm_fill = 0.44f, cym_tone = 0.64f;
static float kvlt_f = 0.78f, rev_send = 0.14f, echo_send = 0.01f;

/* Smoothed per-section arrangement multipliers */
static float arr_gtr = 1.0f, arr_syn = 0.0f, arr_bass = 0.0f, arr_drm = 0.0f, arr_wind = 0.5f, arr_shk = 0.0f;
static float kick_duck_env;
/* each layer's level after its arrangement (the guitars' after the amp): under 1 only in a passage */
static float lay_fade[LAY_N] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

static inline uint8_t cur_ib(void)
{
    return (sec_bar > 0u) ? (uint8_t)((sec_bar - 1u) & 3u) : 0u;
}
/* the INTRO the song has in a preset, 0 to 11: the number it drew, counted round the INTROs that preset has (six or
 * twelve). With no division: the guitars' render reads it, and with one every preset took 0.4 % more instructions.
 * shortcut: one subtraction, right while no preset has under half of EN_NINTROS; a remainder when one does */
typedef char intro_of_counts_round_once[EN_NINTROS <= 2 * EN_NINTROS_FIRST ? 1 : -1];
static inline uint8_t intro_of(int sub)
{
    const uint8_t n = INTRO_N[sub];
    return (uint8_t)(song.intro_style >= n ? song.intro_style - n : song.intro_style);
}
static inline const bm_intro_t *intro_spec(void)
{
    return &INTRO_BANK[cur_sub][intro_of(cur_sub)];
}
static inline uint8_t effective_gmode(uint8_t ib)
{
    if (sec == SEC_INTRO) {
        const bm_intro_t *is = intro_spec();
        if (is->flags & IF_CLEAN_B02)
            return (ib < 3u) ? GM_CLEAN_ARP : is->gmode_b3;
        return is->gmode;
    }
    return arr_row(sec)->gmode;
}
static inline uint8_t effective_bmode(void)
{
    return (sec == SEC_INTRO) ? intro_spec()->bmode : arr_row(sec)->bmode;
}
static inline uint8_t effective_rsel(void)
{
    if (sec == SEC_INTRO) {
        const bm_intro_t *is = intro_spec();
        return (is->gtr_b[0] | is->gtr_b[1] | is->gtr_b[2] | is->gtr_b[3]) ? RSEL_INT : RSEL_NONE;
    }
    return arr_row(sec)->rsel;
}
static inline uint8_t effective_ssel(void)
{
    return (sec == SEC_INTRO) ? intro_spec()->ssel : arr_row(sec)->ssel;
}

static uint32_t rnd(void)
{
    uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    rng = x ^ (x << 5);
    return rng;
}
static float frand(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }
static int irand(int n) { return n > 0 ? (int)((rnd() >> 8) % (uint32_t)n) : 0; }
static inline float wnoise_of(uint32_t *s) /* the noise generator from the state `s`, for a loop that keeps it */
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(int32_t)*s * (1.0f / 2147483648.0f);
}
static inline float wnoise(void) { return wnoise_of(&nstate); }

static void midi(uint32_t st, uint32_t d1, uint32_t d2)
{
    if (par[P_MIDI])
        en_midi_out(st, d1, d2);
}

static void notes_off(void) /* not through midi(): it also answers MIDI out going off */
{
    int i;
    for (i = 0; i < 4; i++)
        en_midi_out(0xB0 | (uint32_t)i, 123, 0);
    en_midi_out(0xB9, 123, 0);
}

static float mtof(float n) { return 440.0f * tunefac * fm_exp2f((n - 69.0f) * (1.0f / 12.0f)); }

/* 1024-point sine table */
#define SN 1024
static float sint[SN + 1];
static inline float sine(float ph)
{
    float x = (ph - (float)(int)ph) * (float)SN;
    int i;
    float f;
    if (x < 0.0f)
        x += (float)SN;
    i = (int)x;
    if (i < 0)
        i = 0;
    else if (i >= SN)
        i = SN - 1;
    f = x - (float)i;
    return sint[i] + (sint[i + 1] - sint[i]) * f;
}

/* The sine of a phase that is never negative: sine without its tests for a negative phase and for the table's
 * two ends, a third of its cost. The same value to the last bit: 1024 times a float is exact, and so is what is
 * left of it past its whole part.
 * shortcut: a phase from 0 to two million turns (below 0 it reads the wrong cell, above that the index
 * overflows), a phase that can go negative needs sine */
static inline float sine_nonneg(float ph)
{
    const float x = ph * (float)SN;
    const int k = (int)x, i = k & (SN - 1);
    return sint[i] + (sint[i + 1] - sint[i]) * (x - (float)k);
}

#ifdef EN_HOST /* tests/host/bm_test.c holds the two equal */
float en_test_sine(float ph, int from_0) { return from_0 ? sine_nonneg(ph) : sine(ph); }
#endif

static inline float blep_saw(float t, float dt)
{
    float y = 2.0f * t - 1.0f;
    if (__builtin_expect(t < dt, 0)) { /* the two ends of the ramp are a few samples of a period: the middle goes straight */
        float x = t / dt;
        y -= x + x - x * x - 1.0f;
    } else if (__builtin_expect(t > 1.0f - dt, 0)) {
        float x = (t - 1.0f) / dt;
        y -= x * x + x + x + 1.0f;
    }
    return y;
}

/* Bandlimited magnetic-pickup guitar string comb (zero DC, zero aliasing) */
static inline float blep_str(float ph, float dt, float w, float beta)
{
    float p2 = ph + w;
    if (p2 >= 1.0f)
        p2 -= 1.0f;
    return 0.55f * (blep_saw(ph, dt) - beta * blep_saw(p2, dt));
}

/* Monotonic brutal asymmetric diode/transistor fuzz clipper (exact 0->0, NEVER folds down!): the curve itself,
 * level out for drive in, upwards or downwards. dirt_init draws the table from it; no sample computes it */
static float dirt_curve(float s, int down)
{
    if (down)
        return s > 1.00f ? 0.74f + 0.10f * fm_tanhf((s - 1.00f) * 3.4f) : s / (1.0f + 0.36f * s);
    return s > 1.18f ? 0.89f + 0.11f * fm_tanhf((s - 1.18f) * 3.0f) : s / (1.0f + 0.28f * s);
}

/* The curve as a table read between two cells: a divide below the knee and a tanh above it cost every sample of
 * every voice some 85 cycles a call on the chip. A cell is a hundredth of drive, so both knees (1.18, 1.00) fall
 * on a cell's edge, where the curve steps up by 0.003 and 0.005: the table climbs that step over one cell. The
 * last two cells hold the ceiling. A cell holds the level upwards, then the level downwards, negative as it
 * leaves the clipper */
#define DIRT_N 256
#define DIRT_CELLS 100.0f
static float dirt_tab[2 * (DIRT_N + 2)] EN_POOL;

static void dirt_init(void)
{
    int i;
    for (i = 0; i < DIRT_N + 2; i++) {
        const float s = i < DIRT_N ? (float)i * (1.0f / DIRT_CELLS) : 1e9f;
        dirt_tab[2 * i] = dirt_curve(s, 0);
        dirt_tab[2 * i + 1] = -dirt_curve(s, 1);
    }
}

/* A bite of the clipper, worked out once for a chunk and not for every sample: the dead zone of its cracked
 * solid-state crossover grit (a cranked 90s Norwegian practice amp; none up to a bite of 0.30), and its drive
 * upwards and downwards, in cells of the table */
typedef struct {
    float dz, drive[2];
} dirt_t;

static inline dirt_t dirt_of(float bite)
{
    dirt_t d;
    d.dz = bite > 0.30f ? 0.042f * (bite - 0.30f) : 0.0f;
    d.drive[0] = (1.55f + 1.65f * bite) * DIRT_CELLS;
    d.drive[1] = (2.05f + 2.05f * bite) * DIRT_CELLS;
    return d;
}

static inline __attribute__((always_inline)) float dirt_shape(float u, const dirt_t *d)
{
    fm_bits_t b;
    uint32_t down;
    int32_t i;
    float a, t;
    const float *cell;
    a = fm_fabsf(u);
    if (__builtin_expect(a <= d->dz, 0)) { /* inside the dead zone a fifth of the signal gets through */
        volatile float fifth = 0.20f * a;  /* read back from memory: the compiler keeps it off the straight path */
        a = fifth;
    } else {
        a -= d->dz;
    }
    b.f = u;
    down = b.u >> 31;
    t = a * d->drive[down];
    t = t < (float)DIRT_N ? t : (float)DIRT_N; /* in this order a NaN lands on the ceiling, not outside the table */
    i = (int32_t)t;
    cell = dirt_tab + 2 * i + down;
    return cell[0] + (t - (float)i) * (cell[2] - cell[0]); /* cell[2]: the same direction, one cell on */
}
BM_STAGE static inline float dirt_clip(float u, const dirt_t *d) { return dirt_shape(u, d); }
/* the same for the master stage, which runs from RAM and cannot call the flash's copy */
EN_RAM_CODE BM_STAGE static inline float dirt_clip_ram(float u, const dirt_t *d) { return dirt_shape(u, d); }

#ifdef EN_HOST
float en_test_dirt(float u, float bite) /* tests/host/bm_test.c holds the table to the curve it replaced */
{
    const dirt_t d = dirt_of(bite);
    return dirt_clip(u, &d);
}
#endif

/* tanh for the master stage's saturation and limiter, the guitars' clean arpeggio, and the drums' chest and room:
 * a ratio of two polynomials, with no branch and no exp2, at less than half of fm_tanhf's cost in the master stage. Within 2e-5 of tanh up to 2 and 4e-4 up to 3; from 3.6 on it holds 0.9998 */
static inline float tanh_r(float x)
{
    float z;
    x = fm_clampf(x, -3.6f, 3.6f);
    z = x * x;
    return x * (945.0f + z * (105.0f + z)) / (945.0f + z * (420.0f + z * 15.0f));
}

/* tanh for the voices and the synth, read from a table between two cells: a voice takes it twice a sample and
 * the synth once a voice, and fm_tanhf ran an exp2 and a divide for each where its input is over 0.5. A cell is
 * a 64th, so it is within 0.00003 of tanh; from 8 on it holds tanh of 8 */
#define TANH_N 512
#define TANH_CELLS 64.0f
static float tanh_tab[TANH_N + 2] EN_POOL;

static void tanh_init(void)
{
    int i;
    for (i = 0; i < TANH_N + 2; i++) { /* never under the cell before: fm_tanhf is within 3e-7, the cells near 8 closer */
        const float y = fm_tanhf((float)(i < TANH_N ? i : TANH_N) * (1.0f / TANH_CELLS));
        tanh_tab[i] = i && y < tanh_tab[i - 1] ? tanh_tab[i - 1] : y;
    }
}

static inline __attribute__((always_inline)) float tanh_tab_at(float x)
{
    fm_bits_t in, out;
    float t;
    int32_t i;
    const float *cell;
    in.f = x;
    t = fm_fabsf(x) * TANH_CELLS;
    t = t < (float)TANH_N ? t : (float)TANH_N; /* in this order a NaN lands on the ceiling, not outside the table */
    i = (int32_t)t;
    cell = tanh_tab + i;
    out.f = cell[0] + (t - (float)i) * (cell[1] - cell[0]);
    out.u |= in.u & 0x80000000u;
    return out.f;
}

#ifdef EN_HOST
float en_test_tanh(float x) { return tanh_r(x); } /* tests/host/bm_test.c holds tanh_r to the tanh it replaced */
float en_test_tanh_tab(float x) { return tanh_tab_at(x); } /* and the table's to the same */
#endif

static void svf_coefs(float *c, float f, float k)
{
    float g = fm_tanf(FM_PI * fm_clampf(f, 35.0f, 16500.0f) * (1.0f / EN_SR));
    c[0] = 1.0f / (1.0f + g * (g + k));
    c[1] = g * c[0];
    c[2] = g * c[1];
    c[3] = k;
}

/* Pitch-safe scale lookup: ALWAYS C-aligned ((base_oct / 12) * 12) so guitars/bass/synth NEVER drift out of key! */
static int scale_note(int d, int base_oct)
{
    int oct, idx, root = par[P_ROOT], n;
    base_oct = (base_oct / 12) * 12;
    if (nsteps <= 0)
        return base_oct + root;
    oct = d >= 0 ? d / nsteps : (d - nsteps + 1) / nsteps;
    idx = d - oct * nsteps;
    n = base_oct + root + steps[idx] + 12 * oct;
    while (n < 28)
        n += 12;
    while (n > 96)
        n -= 12;
    return n;
}

static int wrap_above(int n, int lo)
{
    while (n < lo)
        n += 12;
    while (n >= lo + 12)
        n -= 12;
    return n;
}

static int is_gaze_ctx(void)
{
    if (cur_sub == SUB_COSMIC)
        return 0;
    return (cur_sub == SUB_GAZE) || ((par[P_GVOIC] == GV_GAZE || par[P_SCOL] == SC_SHIMMER) && kvlt_f < 0.25f);
}

/* Chord-aware twin-guitar harmonizer: clean +3rd (hmode 0) or wide soaring -3rd/+6th (hmode 1), zero m2/tritone clashes */
static int harm_twin_note(int deg_abs, int n0, int bar_root_pc, uint8_t hmode)
{
    int h, rel, iv;
    if (hmode == 1u) {
        /* Wide Sacramentum / Dissection Chorus harmony: diatonic 3rd below (or 6th above) */
        h = scale_note(deg_abs - 2, 48);
        while (h < n0 - 5)
            h += 12;
        while (h > n0 - 2)
            h -= 12;
        rel = ((h % 12) - bar_root_pc + 12) % 12;
        if (rel == 6 || rel == 1)
            h = n0 - 5; /* clean 4th below (5th inversion) */
        return h;
    }
    h = wrap_above(scale_note(deg_abs + 2, 48), n0 + 2);
    iv = h - n0;
    rel = ((h % 12) - bar_root_pc + 12) % 12;
    if (iv < 3 || iv > 5 || rel == 6 || rel == 1) {
        int alt = scale_note(deg_abs - 2, 48);
        while (alt < n0 - 5)
            alt += 12;
        while (alt > n0 - 2)
            alt -= 12;
        h = ((((alt % 12) - bar_root_pc + 12) % 12) != 6) ? alt : (n0 + 7);
    }
    if (h > 74)
        h -= 12;
    return h;
}

/* ------------------------------------------- generative song composer --- */
static inline bm_ev_t ev_mk(uint8_t art, int d)
{
    if (d < -12)
        d = -12;
    if (d > 19)
        d = 19;
    return EV(art, d);
}

static int safe_deg(int d, int sub, int bar_deg)
{
    int m = nsteps > 0 ? nsteps : 7;
    int sd = ((d % m) + m) % m;
    if ((sub == SUB_GAZE || par[P_MODE] == MODE_LYDIAN) && sd == 3)
        d += 1; /* resolve Lydian #4 up to radiant 5th */
    if (par[P_MODE] == MODE_HARM_MIN && bar_deg == 5 && sd == 6)
        d -= 1; /* avoid #7 clash over bVI */
    if ((sub == SUB_HELLENIC || par[P_MODE] == MODE_PHRYG_DOM) && bar_deg == 6 && sd == 2)
        d -= 1; /* resolve #4 tritone over bvii (Dm) down to minor 3rd (F) */
    if ((sub == SUB_HELLENIC || par[P_MODE] == MODE_PHRYG_DOM) && bar_deg == 5 && sd == 2)
        d += 1; /* avoid augmented clash if live-pulled to bVI */
    return d;
}

/* Fold melody degree cleanly so sequential transpositions stay musical on the guitar neck */
static int fold_deg(int d, int lo, int hi)
{
    while (d < lo)
        d += 7;
    while (d > hi)
        d -= 7;
    return d;
}

static void ph_clear(bm_phrase_t *p, const uint8_t pr[4], uint8_t flags)
{
    int b, s;
    p->pflags = flags;
    for (b = 0; b < 4; b++) {
        p->bar_deg[b] = pr[b];
        for (s = 0; s < 16; s++)
            p->st[b][s] = __;
    }
}

/* One bar of DSBM's pedal riff, in eighths: the chord's root palm-muted, then a note of the melody, which has two
 * notes a bar (the open-string riff of Lifelover's "Nackskott") */
static void dsbm_pedal_bar(bm_ev_t st[16], int bd, int b)
{
    static const int8_t MEL[4][2] = {{4, 6}, {5, 2}, {4, 6}, {5, 4}};
    int k;
    for (k = 0; k < 8; k++)
        st[k * 2] = (k & 1) ? ev_mk(ART_SUST, bd + MEL[b][k >> 2]) : ev_mk(ART_PM, bd);
}

/* Curated 8-option Verse, 6-option Chorus, 4-option Bridge, 4-option Break/Outro progressions per subgenre */
static const uint8_t PROG_V[EN_NSUBGENRES][8][4] = {
    /* Raw (Aeolian) */      {{0,5,6,4},{0,5,3,4},{0,6,5,4},{0,3,5,4},{0,2,5,6},{0,5,2,6},{0,4,5,3},{0,3,4,5}},
    /* Cosmic (Phrygian) */  {{0,5,1,6},{0,1,6,5},{0,6,5,1},{0,3,5,1},{0,5,6,1},{0,1,5,4},{0,3,1,6},{0,5,3,1}},
    /* Cradle (HarmMin) */   {{0,4,5,4},{0,5,3,4},{0,3,5,4},{0,5,6,4},{0,3,4,4},{0,5,0,4},{0,1,3,4},{0,3,6,4}},
    /* Gaze (Lydian) */      {{0,4,5,1},{5,4,0,1},{0,1,2,4},{2,0,1,4},{0,2,4,1},{5,0,4,1},{0,1,4,2},{5,2,1,4}},
    /* Hellenic (PhrygDom)*/ {{0,1,6,0},{0,6,1,0},{0,3,1,0},{0,1,3,1},{0,6,3,1},{0,0,1,6},{0,3,6,1},{0,1,6,1}},
    /* DSBM (Aeolian) */     {{0,0,5,4},{0,5,0,4},{0,3,0,4},{0,4,5,4},{0,5,3,4},{0,3,5,4},{0,4,3,0},{0,0,3,5}},
};
static const uint8_t PROG_CH[EN_NSUBGENRES][6][4] = {
    /* Raw */      {{5,6,0,2},{5,6,0,4},{3,5,0,6},{2,5,6,4},{5,3,6,4},{3,6,5,4}},
    /* Cosmic */   {{5,1,6,0},{5,6,0,1},{1,5,6,0},{5,3,1,0},{6,5,1,0},{5,2,1,0}},
    /* Cradle */   {{5,3,0,4},{5,3,6,4},{3,5,0,4},{5,4,3,4},{3,0,5,4},{5,6,3,4}},
    /* Gaze */     {{0,1,5,4},{4,5,0,1},{5,4,0,1},{2,4,5,0},{5,0,2,4},{1,2,4,0}},
    /* Hellenic */ {{1,6,0,1},{3,1,0,6},{6,1,0,0},{3,6,1,0},{1,3,6,0},{6,3,1,0}},
    /* DSBM */     {{5,4,0,0},{3,4,0,0},{5,3,4,0},{5,4,3,0},{3,5,4,0},{5,0,4,0}},
};
static const uint8_t PROG_BR[EN_NSUBGENRES][4][4] = {
    /* Raw */      {{3,5,6,4},{5,3,6,4},{3,2,5,4},{5,6,3,4}},
    /* Cosmic */   {{3,5,1,4},{6,5,3,1},{3,1,6,4},{5,3,1,4}},
    /* Cradle */   {{3,5,6,4},{5,3,6,4},{3,4,5,4},{1,3,5,4}},
    /* Gaze */     {{5,2,1,4},{5,0,1,4},{2,5,1,4},{5,4,2,1}},
    /* Hellenic */ {{3,6,1,1},{6,3,1,0},{3,1,6,1},{1,3,6,1}},
    /* DSBM */     {{3,0,3,4},{5,3,0,4},{3,0,5,4},{5,4,3,4}},
};
static const uint8_t PROG_BK[EN_NSUBGENRES][4][4] = {
    /* Raw */      {{0,4,3,1},{0,5,3,4},{0,3,5,4},{0,6,5,0}},
    /* Cosmic */   {{0,1,0,6},{0,5,1,0},{0,6,1,4},{0,0,5,1}},
    /* Cradle */   {{0,5,3,4},{0,3,5,4},{5,3,4,0},{0,4,5,4}},
    /* Gaze */     {{5,0,4,1},{0,1,4,0},{2,0,4,1},{5,4,0,0}},
    /* Hellenic */ {{0,1,0,1},{0,6,1,0},{0,3,1,0},{0,0,6,1}},
    /* DSBM */     {{4,4,4,0},{0,3,4,0},{0,0,5,4},{0,5,4,0}},
};

static void pick_prog(uint8_t out[4], const uint8_t bank[][4], int count)
{
    int idx = irand(count), i;
    for (i = 0; i < 4; i++)
        out[i] = bank[idx][i];
}

/* Functional Black Metal chord progression composer (cadence-preserving!) */
static void compose_prog(uint8_t out[4], int sub, int role)
{
    /* role: 0=Verse1, 1=Bridge, 2=Chorus, 3=Blast, 4=Break, 5=Drift, 6=Outro */
    if (sub == SUB_COSMIC) {
        static const uint8_t CS_MIDS[5] = {5, 1, 6, 3, 2};
        static const uint8_t CS_CH[3]   = {5, 1, 6};
        static const uint8_t CS_CADS[4] = {1, 6, 4, 5};
        if (irand(100) < 65) { /* 65% curated iconic Cosmic Phrygian progressions (zero rotation!) */
            if (role == 2) pick_prog(out, PROG_CH[sub], 6);
            else if (role == 1) pick_prog(out, PROG_BR[sub], 4);
            else if (role >= 4) pick_prog(out, PROG_BK[sub], 4);
            else pick_prog(out, PROG_V[sub], 8);
            if (role == 6)
                out[3] = 0u;
            return;
        }
        /* 35% functional Cosmic Phrygian grammar: Maj7 bVI/bII & m7 bvii/iv -> bII or event-horizon v°! */
        out[0] = (role == 2) ? CS_CH[irand(3)] : (role == 1) ? (irand(2) ? 3u : 6u) : 0u;
        out[1] = (role == 0 && irand(4) == 0) ? 0u : CS_MIDS[irand(4)];
        if (role != 0 && out[1] == out[0]) out[1] = (out[0] == 5u) ? 1u : 5u;
        out[2] = CS_MIDS[irand(5)];
        if (out[2] == out[1]) out[2] = (out[1] == 1u) ? 6u : 1u;
        out[3] = (role == 6) ? 0u : (role == 1) ? (irand(2) ? 4u : 1u) : (role == 2) ? (irand(3) ? 0u : 1u) : CS_CADS[irand(4)];
        return;
    }

    /* 55% curated iconic progression (NEVER cadence-rotated; optional inner-bar modal twist). DSBM's are all
     * written, on i, iv, v and bVI alone: the grammar below brings in III and bVII, the relative major and its
     * dominant, and a song that leans on them sounds happy */
    if (sub == SUB_DSBM || irand(100) < 55) {
        if (role == 2) pick_prog(out, PROG_CH[sub], 6);
        else if (role == 1) pick_prog(out, PROG_BR[sub], 4);
        else if (role >= 4) pick_prog(out, PROG_BK[sub], 4);
        else pick_prog(out, PROG_V[sub], 8);
        if (role == 6)
            out[3] = 0u;
        else if ((role == 0 || role == 3) && irand(4) == 0) {
            if (sub == SUB_GAZE) out[2] = (out[2] == 5u) ? 2u : 5u;
            else if (sub == SUB_HELLENIC) out[2] = (out[2] == 6u) ? 3u : 6u;
            else out[2] = (out[2] == 5u) ? 3u : 5u;
        }
        return;
    }

    /* 45% functional subgenre grammar generator */
    if (sub == SUB_GAZE) {
        static const uint8_t G_OPEN[5] = {0, 5, 2, 0, 4};
        static const uint8_t G_CH[4]   = {5, 4, 2, 1};
        static const uint8_t G_MID[5]  = {1, 2, 4, 5, 0};
        static const uint8_t G_CAD[4]  = {4, 1, 5, 2};
        out[0] = (role == 2) ? G_CH[irand(4)] : (role == 1) ? 5u : G_OPEN[irand(5)];
        out[1] = G_MID[irand(5)];
        if (out[1] == out[0]) out[1] = (out[0] == 4u) ? 5u : 4u;
        out[2] = G_MID[irand(5)];
        if (out[2] == out[1]) out[2] = (out[1] == 5u) ? 1u : 5u;
        out[3] = (role == 6) ? 0u : (role == 1 ? 4u : G_CAD[irand(4)]);
    } else if (sub == SUB_HELLENIC) {
        /* Phrygian Dominant / Byzantine Hijaz grammar: consonant roots {0=I, 1=bII, 3=iv, 6=bvii}, bII->I gravity! */
        static const uint8_t H_MID[4] = {1, 6, 3, 0};
        static const uint8_t H_CH[3]  = {1, 3, 6};
        out[0] = (role == 2) ? H_CH[irand(3)] : (role == 1 ? (irand(2) ? 3u : 6u) : 0u);
        out[1] = (role == 0 && irand(4) == 0) ? 0u : H_MID[irand(3)];
        if (role != 0 && out[1] == out[0]) out[1] = (out[0] == 1u) ? 6u : 1u;
        out[2] = H_MID[irand(3)];
        if (out[2] == out[1]) out[2] = (out[1] == 6u) ? 1u : 6u;
        out[3] = (role == 6) ? 0u : (role == 1 ? 1u : (irand(3) ? 1u : (irand(2) ? 6u : 0u)));
    } else if (sub == SUB_CRADLE) {
        /* Harmonic Minor Baroque: strong pre-dominant iv(3)/bVI(5) -> Major V(4) */
        static const uint8_t T_MID[4] = {5, 3, 4, 6};
        out[0] = (role == 2) ? (irand(2) ? 5u : 3u) : (role == 1 ? 3u : 0u);
        out[1] = T_MID[irand(3)];
        if (out[1] == out[0]) out[1] = (out[0] == 5u) ? 3u : 5u;
        out[2] = (out[1] == 3u) ? 5u : 3u;
        if (irand(3) == 0 && out[1] != 6u) out[2] = 6u;
        out[3] = (role == 6) ? 0u : 4u;
    } else {
        /* Raw's Aeolian: dark i / bVI / iv / III / bVII -> V(4) or bVII(6) cadence */
        static const uint8_t D_CH[4]  = {5, 2, 3, 6};
        static const uint8_t D_MID[5] = {5, 3, 6, 2, 4};
        out[0] = (role == 2) ? D_CH[irand(4)] : (role == 1 ? (irand(2) ? 3u : 5u) : 0u);
        out[1] = D_MID[irand(5)];
        if (out[1] == out[0]) out[1] = (out[0] == 5u) ? 3u : 5u;
        out[2] = D_MID[irand(4)];
        if (out[2] == out[1]) out[2] = (out[1] == 6u) ? 5u : 6u;
        if (role == 6) out[3] = 0u;
        else if (role == 1) out[3] = (irand(4) != 0) ? 4u : 6u;
        else out[3] = (irand(2) ? 4u : 6u);
    }
}

/* Compose a thematically related yet escalated Verse 2 progression from Verse 1 */
static void compose_prog_v2(uint8_t out[4], const uint8_t pv1[4], int sub)
{
    int i;
    if (sub == SUB_COSMIC) {
        if (irand(2) == 0) {
            out[0] = pv1[0];
            out[1] = (pv1[1] == 5u) ? 1u : 5u;
            out[2] = (pv1[2] == 6u) ? 3u : 6u;
            if (out[2] == out[1]) out[2] = 5u;
            out[3] = (pv1[3] == 1u) ? 4u : 1u; /* escalate to Phrygian bII or event-horizon v°! */
        } else {
            compose_prog(out, sub, 0);
            if (out[0] == pv1[0] && out[1] == pv1[1] && out[2] == pv1[2])
                for (i = 0; i < 4; i++) out[i] = PROG_V[sub][(irand(7) + 1) & 7][i];
        }
        return;
    }
    if (irand(2) == 0) {
        out[0] = pv1[0];
        out[1] = (sub == SUB_GAZE) ? ((pv1[1] == 4u) ? 5u : 4u)
               : (sub == SUB_HELLENIC) ? ((pv1[1] == 1u) ? 6u : 1u)
               : ((pv1[1] == 5u) ? 3u : 5u);
        out[2] = (sub == SUB_GAZE) ? 2u
               : (sub == SUB_HELLENIC) ? 3u
               : 6u;
        if (out[2] == out[1]) out[2] = (sub == SUB_GAZE) ? 1u : (sub == SUB_HELLENIC ? 1u : 5u);
        out[3] = (sub == SUB_HELLENIC) ? (irand(3) ? 1u : 6u)
               : (sub == SUB_CRADLE || sub == SUB_GAZE)
                     ? 4u
                     : (irand(2) ? 4u : 6u);
    } else {
        compose_prog(out, sub, 0);
        if (out[0] == pv1[0] && out[1] == pv1[1] && out[2] == pv1[2]) {
            for (i = 0; i < 4; i++) out[i] = PROG_V[sub][(irand(7) + 1) & 7][i];
        }
    }
}

/* Write a genuine subgenre-authentic Bar 3 cadence locked to bar_deg `bd` */
static void write_cadence_bar(bm_phrase_t *p, int sub, int bd, int role, int hi_reg, int style)
{
    bm_ev_t *st = p->st[3];
    if (role == 6) {
        st[0] = ev_mk((sub == SUB_COSMIC) ? ART_ARP : ART_SUST, safe_deg(0, sub, 0));
        if (sub == SUB_COSMIC) {
            st[4] = ev_mk(ART_ARP, 4); st[8] = ev_mk(ART_ARP, 9);
        }
        st[12] = XX;
        return;
    }
    if (sub == SUB_CRADLE) {
        int r = (role == 2) ? bd : fold_deg(bd + 4, 4, 10);
        if (bd == 4 && role != 2) {
            st[0] = ev_mk(ART_ACC, 4); st[2] = ev_mk(ART_PM, 4); st[3] = ev_mk(ART_PM, 4);
            st[4] = ev_mk(ART_TREM, 6); st[6] = ev_mk(ART_TREM, 7);
            st[8] = ev_mk(ART_TREM, 9); st[10] = ev_mk(ART_TREM, 7);
            st[12] = ev_mk(ART_TREM, 6); st[14] = ev_mk(ART_TREM, 4);
        } else {
            st[0] = ev_mk(ART_TREM, safe_deg(r, sub, bd));
            st[6] = ev_mk(ART_TREM, safe_deg(r + 1, sub, bd));
            st[8] = ev_mk(ART_TREM, safe_deg(r + 2, sub, bd));
            st[12] = ev_mk(ART_TREM, safe_deg(r + 1, sub, bd));
            st[14] = ev_mk(ART_TREM, safe_deg(r, sub, bd));
        }
    } else if (sub == SUB_RAW) {
        if (style & 1) {
            st[0] = ev_mk(ART_TREM, bd); st[4] = ev_mk(ART_TREM, bd - 1);
            st[6] = ev_mk(ART_TREM, bd - 2); st[8] = EV(ART_CHROM, 6);
            st[12] = EV(ART_CHROM, (style & 2) ? 1 : 11); st[14] = XX;
        } else {
            int h = fold_deg(hi_reg, 4, 11);
            st[0] = ev_mk(ART_TREM, h); st[4] = ev_mk(ART_TREM, h - 1);
            st[8] = ev_mk(ART_TREM, h - 2); st[12] = EV(ART_CHROM, 6);
            st[14] = EV(ART_CHROM, 1);
        }
    } else if (sub == SUB_HELLENIC) {
        /* Authentic Byzantine Hijaz b2->1 & augmented-2nd (3->b2->1) heavy-metal cadences */
        if (role == 2) {
            int h = fold_deg(hi_reg, 7, 13);
            st[0]  = ev_mk(ART_TREM, safe_deg(h + 2, sub, bd));
            st[4]  = ev_mk(ART_TREM, safe_deg(h + 1, sub, bd));
            st[8]  = ev_mk(ART_TREM, safe_deg(h, sub, bd));
            st[10] = ev_mk(ART_TREM, safe_deg(h - 1, sub, bd));
            st[12] = ev_mk(ART_SUST, safe_deg((bd == 1) ? 8 : 7, sub, bd));
            st[14] = XX;
        } else if (style & 1) {
            st[0]  = ev_mk(ART_ACC, bd);
            st[2]  = ev_mk(ART_PM, bd);  st[3] = ev_mk(ART_PM, bd);
            st[4]  = ev_mk(ART_ACC, safe_deg(2, sub, bd)); /* exotic G# */
            st[6]  = ev_mk(ART_ACC, 1);                    /* Phrygian b2 (F) */
            st[8]  = ev_mk(ART_SUST, 2);                   /* augmented-2nd tension */
            st[10] = ev_mk(ART_ACC, 1);
            st[12] = ev_mk(ART_ACC, 0);                    /* tonic E slam */
            st[14] = XX;
        } else {
            st[0]  = ev_mk(ART_ACC, safe_deg(3, sub, bd)); /* A */
            st[4]  = ev_mk(ART_ACC, safe_deg(2, sub, bd)); /* G# */
            st[8]  = ev_mk(ART_ACC, 1);                    /* F (b2) */
            st[10] = ev_mk(ART_PM, 1);
            st[12] = ev_mk(ART_ACC, 0);                    /* E */
            st[14] = XX;
        }
    } else if (sub == SUB_COSMIC) {
        int h = fold_deg(hi_reg, (role == 2 || role == 3) ? 7 : 4, (role == 2 || role == 3) ? 14 : 11);
        if (style & 1) {
            /* Darkspace / Blut Aus Nord event-horizon #4 -> b2 alien cadence */
            st[0]  = ev_mk(ART_TREM, h + 2);
            st[4]  = ev_mk(ART_TREM, h);
            st[8]  = EV(ART_CHROM, 6); /* cosmic #4 / b5 gravity pull */
            st[12] = EV(ART_CHROM, 1); /* freezing Phrygian b2 -> tonic! */
            st[14] = (role == 3) ? ev_mk(ART_TREM, h - 1) : XX;
        } else {
            /* Mare Cognitum wide ascending interstellar spiral */
            st[0]  = ev_mk(ART_TREM, h);
            st[4]  = ev_mk(ART_TREM, h + 2);
            st[8]  = ev_mk(ART_TREM, h + 4);
            st[12] = ev_mk(ART_TREM, h + 3);
            st[14] = ev_mk(ART_TREM, h + 1);
        }
    } else if (sub == SUB_GAZE) {
        int h = safe_deg(fold_deg(hi_reg, (role == 2 || role == 3) ? 7 : 2, (role == 2 || role == 3) ? 13 : 9), sub, bd);
        st[0] = ev_mk(ART_TREM, h);
        st[6] = ev_mk(ART_TREM, safe_deg(h + 1, sub, bd));
        st[8] = ev_mk(ART_TREM, safe_deg(h + 2, sub, bd));
        st[12] = ev_mk(ART_TREM, safe_deg(h + 1, sub, bd));
        st[14] = ev_mk(ART_TREM, safe_deg(h, sub, bd));
    } else {
        int h = fold_deg(hi_reg, (role == 2) ? 7 : 2, (role == 2) ? 13 : 9);
        st[0] = ev_mk(ART_TREM, h);
        st[6] = ev_mk(ART_TREM, h - 1);
        st[8] = ev_mk(ART_TREM, h - 2);
        st[12] = ev_mk(ART_TREM, (bd == 0) ? h - 2 : h - 1);
        st[14] = ev_mk(ART_TREM, (bd == 0) ? h - 2 : h);
    }
}

/* Motif-driven A / A' / B / Cadence procedural guitar composer (respects subgenre idioms!) */
static void compose_proc_gtr(bm_phrase_t *p, int sub, const uint8_t pr[4], int role)
{
    static const int8_t CELL_DARK[8][6] = {
        {0, 2, 1, 0, 4, 2},   /* 2nd-wave hypnotic upper-voice oscillation */
        {0, 1, 2, 4, 2, 1},   /* freezing scalar arch */
        {4, 5, 4, 2, 1, 0},   /* weeping b6->5->b3 lament */
        {0, 4, 2, 5, 4, 2},   /* angular occult leaps */
        {7, 5, 4, 2, 4, 5},   /* alpine / northern descending wave */
        {0, 2, 4, 7, 5, 4},   /* sweeping northern horizon */
        {4, 2, 0, 2, 4, 5},   /* brooding valley surge */
        {0, 5, 4, 2, 0, -1}   /* grim pedal-to-6th drop */
    };
    static const int8_t CELL_GAZE[6][6] = {
        {0, 2, 4, 6, 4, 2},   /* euphoric Lydian arch */
        {4, 6, 7, 6, 4, 2},   /* Sunbather skyward crest */
        {7, 6, 4, 2, 4, 6},   /* bittersweet Dream House sigh */
        {0, 4, 6, 7, 6, 4},   /* soaring 5th-to-octave bloom */
        {2, 4, 6, 4, 2, 0},   /* radiant descending cascade */
        {0, 2, 4, 2, 6, 4}    /* suspended post-rock shimmer */
    };
    static const int8_t CELL_COSMIC[6][6] = {
        {0, 4, 7, 6, 4, 2},   /* Mare Cognitum wide 5th-to-octave astral arch */
        {7, 6, 4, 2, 4, 7},   /* weightless orbital horizon reflection */
        {0, 2, 4, 7, 9, 7},   /* Mesarthim ascending starlight bloom */
        {4, 7, 9, 7, 6, 4},   /* high-altitude nebula suspension */
        {0, 4, 6, 7, 4, 1},   /* Darkspace cold Phrygian b2 gravity dive */
        {7, 9, 7, 4, 2, 0}    /* Spectral Lore dizzying cosmic cascade */
    };
    static const uint16_t RHY_RAW[6]    = {0x5555u, 0x5141u, 0x1541u, 0x5451u, 0x5115u, 0x4541u};
    static const uint16_t RHY_OPEN[5]  = {0x5141u, 0x1145u, 0x5511u, 0x1541u, 0x5111u};
    static const uint16_t RHY_COSMIC[5] = {0x5555u, 0x5141u, 0x1541u, 0x5151u, 0x1145u};
    static const uint16_t RHY_MEL[6]   = {0x5555u, 0x5141u, 0x5541u, 0x1551u, 0x4545u, 0x5151u};
    static const uint16_t RHY_ARP[6]   = {0x5555u, 0x4949u, 0x1555u, 0x5149u, 0x4545u, 0x1151u};
    static const uint16_t RHY_CHUG[5]  = {0x2D4Du, 0x5757u, 0x154Du, 0x0D49u, 0x252Du};
    static const int8_t ARP_ORD[8][8] = {
        {0, 4, 7, 8, 7, 4, 2, 4},  {7, 4, 2, 0, 2, 4, 7, 5},
        {0, 2, 4, 7, 9, 7, 4, 2},  {4, 7, 9, 7, 4, 2, 0, 2},
        {0, 7, 4, 9, 7, 4, 2, 0},  {9, 7, 4, 2, 4, 7, 8, 7},
        {0, 4, 6, 9, 8, 6, 4, 2},  {2, 4, 7, 9, 7, 6, 4, 2}
    };

    int b, s;
    int style = irand(4);
    int is_v2 = (role == 7);
    int clean_mode = (role == 5 && sub != SUB_GAZE);

    /* 1. Clean arpeggio Drift with A / A' / B-lift / Cadence */
    if (clean_mode) {
        uint16_t mask = RHY_ARP[irand(6)];
        int ord = irand(8);
        int rest_tail = irand(2);
        for (b = 0; b < 4; b++) {
            int bd = pr[b], ni = 0;
            int lift = (b == 2) ? 2 : 0;
            for (s = 0; s < 16; s++) {
                if ((b == 3 && s >= 14) || (rest_tail && b == 1 && s >= 14)) {
                    p->st[b][s] = XX;
                    continue;
                }
                if (mask >> s & 1u) {
                    int idx = (b == 1 && ni >= 4) ? (7 - ni) : (ni & 7);
                    int dn = bd + ARP_ORD[ord][idx] + lift;
                    p->st[b][s] = ev_mk(ART_ARP, safe_deg(dn, sub, bd));
                    ni++;
                }
            }
        }
        return;
    }

    /* 2. Riff-Locked Breakdown (Raw / Cradle: A / A' / B-tritone / Cadence) */
    if (role == 4 && sub != SUB_GAZE && sub != SUB_COSMIC && sub != SUB_HELLENIC) {
        uint16_t mask = RHY_CHUG[irand(5)];
        int acc1 = 1 + irand(3);
        int acc2 = (acc1 == 1) ? 4 : 1;
        int use_tri = (sub == SUB_RAW);
        for (b = 0; b < 4; b++) {
            int bd = pr[b];
            if (b == 3) {
                write_cadence_bar(p, sub, bd, role, bd, style);
                continue;
            }
            for (s = 0; s < 16; s++) {
                if (!(mask >> s & 1u)) {
                    if (s == 4 || s == 7 || s == 12 || s == 14 || s == 15)
                        p->st[b][s] = XX;
                    continue;
                }
                if (s == 0 || s == 6 || s == 10 || s == 13) {
                    if (b == 2 && s == 10 && use_tri) {
                        p->st[b][s] = EV(ART_CHROM, 6);
                    } else {
                        int off = (s == 0) ? 0 : (s == 6 ? (b == 1 ? acc2 : acc1) : (b == 2 ? acc2 + 1 : 1));
                        p->st[b][s] = ev_mk(ART_ACC, safe_deg(bd + off, sub, bd));
                    }
                } else {
                    p->st[b][s] = ev_mk(ART_PM, bd);
                }
            }
        }
        return;
    }

    /* 2b. Hellenic Procedural Riff & Swamp-Doom Composer (Byzantine Hijaz / NWOBHM gallop!) */
    if (sub == SUB_HELLENIC) {
        static const int8_t CELL_HEL[6][6] = {
            {0, 1, 2, 3, 2, 1},   /* Hijaz Byzantine snake-arch (E F G# A G# F) */
            {4, 5, 4, 3, 2, 1},   /* archaic Aegean tragic descent (B C B A G# F) */
            {0, 1, 0, -1, 0, 2},  /* Rotting Christ militant chant (E F E D E G#) */
            {2, 3, 4, 3, 2, 1},   /* augmented-2nd heroic crest */
            {7, 8, 7, 5, 4, 3},   /* high octave Phrygian anthem */
            {0, 4, 3, 2, 1, 0}    /* Varathron/Kawir 5th leap + Hijaz fall */
        };
        static const uint16_t RHY_HEL[5] = {0x5141u, 0x1541u, 0x4545u, 0x5115u, 0x1145u};
        if (role == 4) {
            /* Varathron Swamp-Doom Chug Breakdown (Phrygian b2 gravity, ZERO Locrian tritone!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    write_cadence_bar(p, SUB_HELLENIC, bd, role, bd, style);
                    continue;
                }
                p->st[b][0]  = ev_mk(ART_ACC, bd);
                p->st[b][2]  = ev_mk(ART_PM, bd);  p->st[b][3] = ev_mk(ART_PM, bd);
                p->st[b][4]  = XX;
                p->st[b][6]  = ev_mk(ART_ACC, safe_deg(bd + (b == 2 ? 2 : 1), sub, bd));
                p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b == 1 ? 3 : 1), sub, bd));
                p->st[b][12] = ev_mk(ART_ACC, bd);
                p->st[b][14] = XX;
            }
            return;
        }
        /* NWOBHM Gallop + Byzantine Hijaz Call-and-Response (V1 / V2) */
        if ((role == 0 || role == 7) && (style & 1)) {
            int cid = irand(6);
            int reg_b = is_v2 ? 4 : 0;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int anchor = fold_deg(bd + reg_b + (b == 2 ? 2 : 0), reg_b, reg_b + 7);
                if (b == 3) {
                    write_cadence_bar(p, SUB_HELLENIC, bd, role, anchor, style);
                    continue;
                }
                p->st[b][0]  = ev_mk(ART_ACC, bd);
                p->st[b][2]  = ev_mk(ART_PM, bd);  p->st[b][3] = ev_mk(ART_PM, bd);
                p->st[b][4]  = ev_mk(ART_ACC, bd);
                p->st[b][6]  = ev_mk(ART_PM, bd);  p->st[b][7] = ev_mk(ART_PM, bd);
                p->st[b][8]  = ev_mk(ART_TREM, safe_deg(anchor + CELL_HEL[cid][0], sub, bd));
                p->st[b][10] = ev_mk(ART_TREM, safe_deg(anchor + CELL_HEL[cid][1], sub, bd));
                p->st[b][12] = ev_mk(ART_SUST, safe_deg(anchor + CELL_HEL[cid][2], sub, bd));
                p->st[b][14] = (b == 1) ? XX : ev_mk(ART_ACC, safe_deg(anchor + CELL_HEL[cid][3], sub, bd));
            }
            return;
        }
        /* Modal Hellenic Chant & Heroic Lead Phrase */
        {
            uint16_t mask = RHY_HEL[irand(5)];
            int cid = irand(6);
            int reg_lo = (role == 2) ? 7 : (is_v2 || role == 3) ? 4 : 0;
            int reg_hi = reg_lo + 7;
            uint8_t main_art = (role == 2 || role == 3) ? ART_TREM : ART_SUST;
            for (b = 0; b < 4; b++) {
                int bd = pr[b], ni = 0;
                int anchor = fold_deg(bd + reg_lo + (b == 2 ? 2 : 0), reg_lo, reg_hi);
                if (b == 3) {
                    write_cadence_bar(p, SUB_HELLENIC, bd, role, anchor, style);
                    continue;
                }
                for (s = 0; s < 16; s++) {
                    if (mask >> s & 1u) {
                        int ci = (b == 1 && ni >= 3) ? (5 - (ni % 3)) : (ni % 6);
                        int d = fold_deg(anchor + CELL_HEL[cid][ci], reg_lo, reg_hi);
                        uint8_t a_ev = (s == 0 && role != 2 && role != 3) ? ART_ACC : main_art;
                        p->st[b][s] = ev_mk(a_ev, safe_deg(d, sub, bd));
                        ni++;
                    }
                }
                if (b == 1 && role != 2 && role != 3)
                    p->st[b][14] = XX;
            }
            return;
        }
    }

    /* 3. Call-and-Response Gallop + Soaring Twin/Neoclassical Answer (Cradle V1 & V2, two riffs in three) */
    if (sub == SUB_CRADLE && (role == 0 || role == 7) && irand(3) != 0) {
        int dir = irand(2) ? 1 : -1;
        int reg_base = is_v2 ? 7 : 4;
        for (b = 0; b < 4; b++) {
            int bd = pr[b];
            int hi = fold_deg(bd + reg_base + (b == 2 ? 2 : 0), reg_base, reg_base + 6);
            if (b == 3) {
                write_cadence_bar(p, sub, bd, role, hi, style);
                continue;
            }
            p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][1] = ev_mk(ART_PM, bd); p->st[b][2] = ev_mk(ART_PM, bd);
            p->st[b][3] = ev_mk(ART_ACC, bd); p->st[b][4] = ev_mk(ART_PM, bd); p->st[b][5] = ev_mk(ART_PM, bd);
            p->st[b][6] = ev_mk(ART_ACC, bd);
            if (b == 1) {
                p->st[b][8]  = ev_mk(ART_TREM, safe_deg(hi + 2 * dir, sub, bd));
                p->st[b][10] = ev_mk(ART_TREM, safe_deg(hi + dir, sub, bd));
                p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                p->st[b][14] = (style & 1) ? XX : ev_mk(ART_TREM, safe_deg(hi - dir, sub, bd));
            } else {
                p->st[b][8]  = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                p->st[b][10] = ev_mk(ART_TREM, safe_deg(hi + dir, sub, bd));
                p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi + 2 * dir, sub, bd));
                p->st[b][14] = ev_mk(ART_TREM, safe_deg(hi + (b == 2 ? 3 * dir : dir), sub, bd));
            }
        }
        return;
    }

    /* 4. Universal Motif-Driven A / A' / B / Cadence Tremolo Composer */
    {
        uint16_t mask;
        int cid, reg_lo, reg_hi, base_lift, pedal_mode;
        int chrom_raw = (sub == SUB_RAW && (style & 1));
        int chrom_cosmic = (sub == SUB_COSMIC && (style == 1));
        if (sub == SUB_GAZE) {
            mask = (role == 2 || role == 3) ? RHY_OPEN[irand(5)] : RHY_MEL[irand(4)];
            cid = irand(6);
        } else if (sub == SUB_COSMIC) {
            mask = RHY_COSMIC[irand(5)];
            cid = irand(6);
        } else if (sub == SUB_CRADLE) {
            mask = (role == 2) ? RHY_OPEN[irand(5)] : RHY_MEL[irand(6)];
            cid = irand(8);
        } else {
            mask = RHY_RAW[irand(6)];
            cid = irand(8);
        }

        if (role == 2 || (sub == SUB_COSMIC && (is_v2 || role == 3))) {
            reg_lo = 7; reg_hi = 14; base_lift = 7;
        } else if (is_v2 || role == 3 || sub == SUB_COSMIC) {
            reg_lo = 4; reg_hi = 12; base_lift = 4;
        } else {
            reg_lo = 0; reg_hi = 8;  base_lift = (irand(3) == 0) ? 2 : 0;
        }
        pedal_mode = (sub == SUB_CRADLE && role == 0 && (style == 3));

        for (b = 0; b < 4; b++) {
            int bd = pr[b], ni = 0;
            int bar_lift = (b == 2) ? 2 : 0;
            int anchor = fold_deg(bd + base_lift + bar_lift, reg_lo, reg_hi);

            if (b == 3) {
                write_cadence_bar(p, sub, bd, role, anchor, style);
                continue;
            }
            for (s = 0; s < 16; s++) {
                if (mask >> s & 1u) {
                    int off, d;
                    int ci = ni % 6;
                    if (b == 1 && ni >= 3)
                        ci = 5 - (ni % 3);
                    off = (sub == SUB_GAZE) ? CELL_GAZE[cid][ci]
                        : (sub == SUB_COSMIC) ? CELL_COSMIC[cid][ci]
                                              : CELL_DARK[cid][ci];
                    if (b == 1 && ni >= 3)
                        off = (sub == SUB_GAZE || sub == SUB_COSMIC) ? (off + 1) : (off - 1);
                    if (b == 2 && ni == 2)
                        off += 2;

                    d = fold_deg(anchor + off, reg_lo, reg_hi);

                    if (chrom_raw && s == 14 && (b == 0 || b == 2))
                        p->st[b][s] = EV(ART_CHROM, (b == 0) ? 1 : 6);
                    else if (chrom_cosmic && s == 14 && b == 2)
                        p->st[b][s] = EV(ART_CHROM, 6);
                    else if (pedal_mode && (ni & 1) == 0)
                        p->st[b][s] = ev_mk(ART_PM, bd);
                    else
                        p->st[b][s] = ev_mk(ART_TREM, safe_deg(d, sub, bd));
                    ni++;
                }
            }
            if (b == 1 && sub == SUB_RAW && role != 2 && role != 3 && (style == 2))
                p->st[b][14] = XX;
        }
    }
}

static inline int cosmic_arp_deg(int bd, int off)
{
    /* Avoid harsh b9 mud on Phrygian clean/synth arpeggios over i (bd=0) and v° (bd=4) -> lift to m10! */
    if (par[P_MODE] == MODE_PHRYGIAN && (bd == 0 || bd == 4) && off == 8)
        off = 9;
    return bd + off;
}

/* Compose a complex, album-authentic 4-bar guitar phrase */
static void gen_gtr_phrase(bm_phrase_t *p, int sub, const uint8_t pr[4], int arch, int role)
{
    /* role: 0=Verse1, 1=Bridge, 2=Chorus, 3=Blast, 4=Break, 5=Drift/Clean, 6=Outro, 7=Verse2 */
    uint8_t pf = 0;
    int b, dir = irand(2) ? 1 : -1;
    int a_u = (arch < 0) ? 0 : arch;
    int dom_cad = (pr[3] == 4 && (sub == SUB_CRADLE || sub == SUB_RAW));
    if (dom_cad && par[P_MODE] == MODE_AEOLIAN)
        pf |= PH_DOM_V_B4;
    if (role == 2)
        pf |= PH_CH_ALT8;
    ph_clear(p, pr, pf);

    /* ---- 1. COSMIC (Space/Astral: Darkspace / Mare Cognitum / Mesarthim / Spectral Lore / Blut Aus Nord) ---- */
    if (sub == SUB_COSMIC) {
        int var = irand(4);
        /* 35% Motif-Driven procedural cosmic tremolo on V1/V2/Chorus/Blast (curated Bridge/Break/Drift/Outro!) */
        if ((role == 0 || role == 2 || role == 3 || role == 7) && irand(100) < 35) {
            compose_proc_gtr(p, sub, pr, role);
            return;
        }

        if (role == 5 || role == 6) {
            /* DRIFT & OUTRO: Spectral Lore Echoing Clean Crystalline Space Arpeggios */
            static const int8_t CS_ARP[4][8] = {
                {0, 4, 7, 9, 7, 6, 4, 2}, /* wide Maj9/m11 interstellar cascade */
                {0, 4, 6, 7, 9, 7, 6, 4}, /* shimmering Maj7/m7 orbital wave */
                {7, 6, 4, 2, 4, 6, 7, 9}, /* weightless top-down reflection */
                {0, 7, 4, 9, 6, 4, 7, 2}  /* angular Spectral Lore space-harp */
            };
            int ai = (a_u + var) & 3, k;
            int sparse = (role == 5 && irand(3) == 0);
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (role == 6 && b == 3) {
                    p->st[b][0]  = ev_mk(ART_ARP, 0);
                    p->st[b][4]  = ev_mk(ART_ARP, 4);
                    p->st[b][8]  = ev_mk(ART_ARP, 9);
                    p->st[b][12] = XX;
                    p->st[b][14] = XX;
                    continue;
                }
                if (sparse) {
                    p->st[b][0]  = ev_mk(ART_ARP, cosmic_arp_deg(bd, 0));
                    p->st[b][4]  = ev_mk(ART_ARP, cosmic_arp_deg(bd, 4));
                    p->st[b][8]  = ev_mk(ART_ARP, cosmic_arp_deg(bd, (b == 2) ? 10 : 7));
                    p->st[b][12] = (b == 3) ? XX : ev_mk(ART_ARP, cosmic_arp_deg(bd, 6));
                } else {
                    for (k = 0; k < 8; k++) {
                        if (b == 3 && k == 7)
                            p->st[b][k * 2] = XX;
                        else
                            p->st[b][k * 2] = ev_mk(ART_ARP, cosmic_arp_deg(bd, CS_ARP[ai][k]));
                    }
                }
            }
            return;
        }

        if (role == 4) {
            /* BREAK: Blut Aus Nord / Darkspace Zero-Gravity Monolithic Chord Slabs */
            int bi = (a_u + var) % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (bi == 0) {
                    p->st[b][0]  = (b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_ACC, bd);
                    p->st[b][8]  = (b == 3) ? EV(ART_CHROM, 1) : ev_mk(ART_SUST, cosmic_arp_deg(bd, 4));
                    if (b == 3) p->st[b][12] = XX;
                } else if (bi == 1) {
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][8]  = ev_mk(ART_SUST, cosmic_arp_deg(bd, (b == 2) ? 9 : 7));
                    p->st[b][14] = XX;
                } else {
                    if (b < 3) {
                        p->st[b][0] = ev_mk(ART_ACC, bd);
                        p->st[b][8] = ev_mk(ART_SUST, cosmic_arp_deg(bd, 4));
                    } else {
                        p->st[b][0]  = ev_mk(ART_TREM, bd);
                        p->st[b][4]  = ev_mk(ART_TREM, bd + 4);
                        p->st[b][8]  = ev_mk(ART_TREM, bd + 7);
                        p->st[b][12] = ev_mk(ART_TREM, bd + 9);
                    }
                }
            }
            return;
        }

        if (role == 1) {
            /* BRIDGE: Zero-Gravity High-Octave Orbital Glide -> Supernova Ascent */
            static const int8_t BR_C[2][8] = {{0, 4, 7, 9, 7, 6, 4, 2}, {0, 4, 6, 7, 9, 7, 4, 2}};
            int bi = (a_u + var) % 3, k;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (bi == 0) {
                    if (b < 2) {
                        for (k = 0; k < 8; k++)
                            p->st[b][k * 2] = ev_mk(ART_ARP, cosmic_arp_deg(bd, BR_C[var & 1][k]));
                    } else {
                        int lift = (b == 3) ? 2 : 0;
                        p->st[b][0]  = ev_mk(ART_TREM, bd + lift);
                        p->st[b][4]  = ev_mk(ART_TREM, bd + 4 + lift);
                        p->st[b][8]  = ev_mk(ART_TREM, bd + 7 + lift);
                        p->st[b][12] = ev_mk(ART_TREM, bd + 9 + lift);
                    }
                } else if (bi == 1) {
                    int hi = fold_deg(bd + 4, 3, 10);
                    if (b < 3) {
                        p->st[b][0]  = ev_mk(ART_SUST, hi);
                        p->st[b][8]  = ev_mk(ART_SUST, hi + (b == 2 ? 3 : 2));
                        if (b == 1) p->st[b][14] = ev_mk(ART_SUST, hi + 1);
                    } else {
                        p->st[b][0]  = ev_mk(ART_TREM, hi);
                        p->st[b][4]  = ev_mk(ART_TREM, hi + 2);
                        p->st[b][8]  = ev_mk(ART_TREM, hi + 4);
                        p->st[b][12] = ev_mk(ART_TREM, hi + 6);
                    }
                } else {
                    if (b == 2) {
                        p->st[b][0] = EV(ART_CHROM, 6);
                        p->st[b][8] = ev_mk(ART_SUST, bd + 4);
                    } else if (b == 3) {
                        p->st[b][0]  = ev_mk(ART_TREM, bd + 4);
                        p->st[b][6]  = ev_mk(ART_TREM, bd + 6);
                        p->st[b][10] = ev_mk(ART_TREM, bd + 7);
                        p->st[b][14] = EV(ART_CHROM, 1);
                    } else {
                        p->st[b][0] = ev_mk(ART_SUST, bd);
                        p->st[b][8] = ev_mk(ART_SUST, bd + 4);
                    }
                }
            }
            return;
        }

        if (role == 2) {
            /* CHORUS: Mare Cognitum / Mesarthim / Midnight Odyssey Supernova (GM_RHY_LEAD!) */
            int ci = a_u & 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7 + (b == 2 ? 2 : 0), 7, 14);
                if (ci == 0) {
                    /* Mare Cognitum Solar Paroxysm wide-interval soaring anthem */
                    p->st[b][0]  = ev_mk(ART_TREM, hi + 2);
                    p->st[b][6]  = ev_mk(ART_TREM, hi + 1);
                    p->st[b][8]  = ev_mk(ART_TREM, hi);
                    p->st[b][12] = ev_mk(ART_TREM, (b == 3) ? hi - 2 : hi - 1);
                    p->st[b][14] = ev_mk(ART_TREM, (b == 3) ? hi : hi + 2);
                } else if (ci == 1) {
                    /* Mesarthim Supernova Starlight Glide (wide luminous steps above synth arp) */
                    p->st[b][0]  = ev_mk(ART_TREM, hi);
                    p->st[b][6]  = ev_mk(ART_TREM, hi + 4);
                    p->st[b][10] = ev_mk(ART_TREM, hi + 2);
                    p->st[b][14] = (b == 3) ? ev_mk(ART_TREM, hi + 1) : ev_mk(ART_TREM, hi);
                } else if (ci == 2) {
                    /* Midnight Odyssey Celestial Lament */
                    p->st[b][0]  = ev_mk(ART_TREM, hi + 3);
                    p->st[b][4]  = ev_mk(ART_TREM, hi + 2);
                    p->st[b][8]  = ev_mk(ART_TREM, hi);
                    p->st[b][12] = ev_mk(ART_TREM, hi - 2);
                    p->st[b][14] = (b == 3) ? EV(ART_CHROM, 1) : ev_mk(ART_TREM, hi - 1);
                } else {
                    /* Spectral Lore Interstellar Vertigo */
                    static const int8_t SLV[6] = {0, 2, 4, 2, 1, -1};
                    p->st[b][0]  = ev_mk(ART_TREM, hi + SLV[0]);
                    p->st[b][4]  = ev_mk(ART_TREM, hi + SLV[1]);
                    p->st[b][6]  = ev_mk(ART_TREM, hi + SLV[2]);
                    p->st[b][8]  = ev_mk(ART_TREM, hi + SLV[3]);
                    p->st[b][12] = ev_mk(ART_TREM, hi + SLV[4]);
                    p->st[b][14] = ev_mk(ART_TREM, hi + SLV[5]);
                }
            }
            return;
        }

        if (role == 3) {
            /* BLAST: Darkspace / Mare Cognitum Hyper-Velocity Singularity (GM_RHY_LEAD!) */
            int bi = a_u % 3, k;
            static const int8_t CBL[2][8] = {
                {0, 4, 6, 7, 6, 4, 2, 1}, /* Darkspace freezing singularity wave */
                {7, 6, 4, 6, 7, 9, 7, 4}  /* Mare Cognitum hyper-velocity nebula shred */
            };
            for (b = 0; b < 4; b++) {
                int bd = pr[b], lift = (b == 2) ? 2 : 0;
                int hi = fold_deg(bd + 7 + lift, 6, 13);
                if (b == 3) {
                    write_cadence_bar(p, SUB_COSMIC, bd, role, hi, a_u);
                    continue;
                }
                if (bi < 2) {
                    for (k = 0; k < 8; k++) {
                        if (bi == 0 && b == 2 && k == 7)
                            p->st[b][k * 2] = EV(ART_CHROM, 6);
                        else
                            p->st[b][k * 2] = ev_mk(ART_TREM, fold_deg(bd + CBL[bi][k] + lift, 6, 15));
                    }
                } else {
                    /* Blut Aus Nord Cosmic Dissonance Vortex */
                    p->st[b][0]  = ev_mk(ART_TREM, hi);
                    p->st[b][4]  = ev_mk(ART_TREM, hi + 3);
                    p->st[b][6]  = EV(ART_CHROM, 6);
                    p->st[b][8]  = ev_mk(ART_TREM, hi + 2);
                    p->st[b][12] = ev_mk(ART_TREM, hi - 1);
                    p->st[b][14] = EV(ART_CHROM, 1);
                }
            }
            return;
        }

        /* VERSE 1 (role == 0) & ESCALATED VERSE 2 (role == 7) */
        for (b = 0; b < 4; b++) {
            int bd = pr[b], lift = (b == 2) ? 2 : 0;
            if (b == 3) {
                write_cadence_bar(p, SUB_COSMIC, bd, role, bd + (role == 7 ? 7 : 4), a_u);
                continue;
            }
            if (role == 7) {
                int a = a_u & 3, k;
                int hi = fold_deg(bd + 7 + lift, 6, 13);
                if (a == 0) {
                    static const int8_t CV2[8] = {0, 2, 4, 2, 0, -1, 0, 2};
                    for (k = 0; k < 8; k++)
                        p->st[b][k * 2] = ev_mk(ART_TREM, hi + CV2[k] * (b == 1 ? -1 : 1));
                } else if (a == 1) {
                    /* Darkspace Freezing Void Pedal-to-Starlight */
                    p->st[b][0]  = ev_mk(ART_TREM, bd + 4); p->st[b][2]  = ev_mk(ART_TREM, hi + 2);
                    p->st[b][4]  = ev_mk(ART_TREM, bd + 4); p->st[b][6]  = ev_mk(ART_TREM, hi + 3);
                    p->st[b][8]  = ev_mk(ART_TREM, bd + 4); p->st[b][10] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][12] = ev_mk(ART_TREM, hi);     p->st[b][14] = ev_mk(ART_TREM, hi - 1);
                } else if (a == 2) {
                    /* Cosmic Cascade with Event-Horizon #4 */
                    p->st[b][0]  = ev_mk(ART_TREM, hi + 2);
                    p->st[b][6]  = ev_mk(ART_TREM, hi);
                    p->st[b][8]  = (b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, hi - 1);
                    p->st[b][12] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][14] = ev_mk(ART_TREM, hi);
                } else {
                    /* Mesarthim Euphoric Void Surge */
                    p->st[b][0]  = ev_mk(ART_TREM, hi);
                    p->st[b][4]  = ev_mk(ART_TREM, hi + 2);
                    p->st[b][8]  = ev_mk(ART_TREM, hi + 4);
                    p->st[b][10] = ev_mk(ART_TREM, hi + 2);
                    p->st[b][12] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][14] = ev_mk(ART_TREM, hi);
                }
            } else {
                int a = a_u % 5, k;
                int hi = fold_deg(bd + 4 + lift, 4, 11);
                if (a == 0) {
                    /* Darkspace Hypnotic High-Altitude Nebula Wall */
                    p->st[b][0]  = ev_mk(ART_TREM, hi + 3);
                    p->st[b][6]  = ev_mk(ART_TREM, hi + 2);
                    p->st[b][8]  = ev_mk(ART_TREM, hi);
                    p->st[b][12] = ev_mk(ART_TREM, hi + (b == 1 ? 1 : -2));
                    p->st[b][14] = (b == 2) ? EV(ART_CHROM, 1) : ev_mk(ART_TREM, hi);
                } else if (a == 1) {
                    /* Mare Cognitum Sprawling Astral Spiral */
                    static const int8_t MC1[8] = {0, 4, 7, 9, 7, 6, 4, 2};
                    for (k = 0; k < 8; k++)
                        p->st[b][k * 2] = ev_mk(ART_TREM, fold_deg(bd + MC1[k] + lift, 4, 13));
                } else if (a == 2) {
                    /* Mesarthim / Alrakis Pulsing Interstellar Tremolo */
                    p->st[b][0]  = ev_mk(ART_TREM, bd);
                    p->st[b][4]  = ev_mk(ART_TREM, bd + 7 + lift);
                    p->st[b][8]  = ev_mk(ART_TREM, bd + 6 + lift);
                    p->st[b][10] = ev_mk(ART_TREM, bd + 4 + lift);
                    p->st[b][12] = ev_mk(ART_TREM, bd + 2 + lift);
                    p->st[b][14] = ev_mk(ART_TREM, bd + 4 + lift);
                } else if (a == 3) {
                    /* Blut Aus Nord Rotating Alien Geometry */
                    p->st[b][0]  = ev_mk(ART_TREM, hi);
                    p->st[b][4]  = ev_mk(ART_TREM, hi + 2 * dir);
                    p->st[b][8]  = (b == 1 || b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, hi + 3);
                    p->st[b][12] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][14] = (b == 1) ? EV(ART_CHROM, 1) : ev_mk(ART_TREM, hi);
                } else {
                    /* Spectral Lore Wide-Horizon Tremolo Odyssey */
                    p->st[b][0]  = ev_mk(ART_TREM, hi);
                    p->st[b][4]  = ev_mk(ART_TREM, hi + 3);
                    p->st[b][8]  = ev_mk(ART_TREM, hi + 5);
                    p->st[b][12] = ev_mk(ART_TREM, hi + 3);
                    p->st[b][14] = ev_mk(ART_TREM, hi + 2);
                }
            }
        }
        return;
    }

    /* ---- 5. DSBM (Lifelover / Thy Light / Nocturnal Depression / Austere): one chord a bar, few notes, no run ---- */
    if (sub == SUB_DSBM) {
        /* a lead of two notes a bar, in scale steps over the bar's chord: 7 its root, 9 its third, 11 its fifth.
         * Each bar falls, and so does each line: none climbs to a chord's third or fifth and stays there */
        static const int8_t SIGH[6][4][2] = {
            {{9, 8}, {9, 7}, {9, 8}, {7, 6}},      {{9, 8}, {8, 7}, {9, 8}, {8, 7}},
            {{11, 9}, {11, 9}, {10, 9}, {8, 7}},   {{12, 11}, {12, 11}, {10, 9}, {8, 7}},
            {{11, 10}, {9, 8}, {11, 10}, {8, 7}},  {{11, 12}, {11, 9}, {11, 12}, {9, 8}},
        };
        enum { STRUM, PEDAL, LEAD, CHUG }; /* a VERSE takes one of the first three, by its archetype */
        const int fig = (role == 4) ? CHUG : (role == 0 || role == 7) ? a_u % 3 : LEAD, k_sigh = (a_u + role) % 6;
        const uint8_t held = (role == 1) ? ART_SUST : ART_TREM; /* BRIDGE: sung over the bed; else a slow tremolo */
        int k;
        if (role == 5 || role == 6) { /* DRIFT and OUTRO: a clean arpeggio */
            compose_proc_gtr(p, sub, pr, 5);
            return;
        }
        for (b = 0; b < 4; b++) {
            const int bd = pr[b];
            bm_ev_t *const st = p->st[b];
            if (fig == STRUM) { /* the chord in straight eighths, the last half bar a third lower: v goes down a
                                 * step, to iv, because a third under it is III */
                for (k = 0; k < 8; k++)
                    st[k * 2] = ev_mk((k & 3) ? ART_SUST : ART_ACC, bd - (b == 3 && k >= 4 ? (bd == 4 ? 1 : 2) : 0));
            } else if (fig == PEDAL) {
                dsbm_pedal_bar(st, bd, b);
            } else if (fig == LEAD) {
                st[0] = ev_mk(held, bd + SIGH[k_sigh][b][0]);
                st[8] = ev_mk(held, bd + SIGH[k_sigh][b][1]);
            } else if (b < 3) { /* BREAK, the chug of "Nackskott": a stroke on each beat and a palm-muted one after it;
                                 * bII held to end the third bar */
                for (k = 0; k < (b == 2 ? 4 : 8); k++)
                    st[k * 2] = ev_mk((k & 1) ? ART_PM : ART_ACC, bd);
                if (b == 2)
                    st[8] = EV(ART_CHROM, 1);
            } else { /* and its half-step stabs, bII, i, bII, i, over the key's own chord whatever the progression ends on */
                p->bar_deg[b] = 0u;
                for (k = 0; k < 4; k++)
                    st[k * 4] = (k & 1) ? ev_mk(ART_ACC, 0) : EV(ART_CHROM, 1);
            }
        }
        return;
    }

    /* 50% Motif-Driven A/A'/B/Cadence procedural composer — NEVER overrides Bridge, Cradle Chorus, Gaze Walls, or Hellenic Drift/Outro! */
    if (role != 1 &&
        !(sub == SUB_CRADLE && (role == 2 || role == 6)) &&
        !(sub == SUB_GAZE && (role == 0 || role == 4 || role == 5 || role == 6)) &&
        !(sub == SUB_HELLENIC && (role == 5 || role == 6)) &&
        irand(2) == 0) {
        compose_proc_gtr(p, sub, pr, role);
        return;
    }

    /* ---- 0. RAW (2nd Wave: Darkthrone / Burzum / Mayhem / Immortal) ---- */
    if (sub == SUB_RAW) {
        if (role == 4) { /* 3 Celtic Frost / Darkthrone / Mayhem Breakdowns */
            int bi = a_u % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0] = EV(ART_CHROM, 1); p->st[b][4] = (bi == 2) ? XX : EV(ART_CHROM, 3);
                    p->st[b][8] = EV(ART_CHROM, 6); p->st[b][12] = XX; p->st[b][14] = XX;
                } else if (bi == 0) {
                    p->st[b][0] = (b == 1) ? EV(ART_CHROM, 6) : ev_mk(ART_ACC, bd);
                    p->st[b][4] = XX; p->st[b][6] = ev_mk(ART_ACC, bd);
                    p->st[b][8] = ev_mk(ART_SUST, bd + (b == 2 ? 2 : 1));
                    p->st[b][12] = (b == 0) ? EV(ART_CHROM, 1) : ev_mk(ART_ACC, bd);
                    p->st[b][14] = XX;
                } else if (bi == 1) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][2] = ev_mk(ART_PM, bd); p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4] = XX; p->st[b][6] = ev_mk(ART_ACC, bd + (b == 2 ? 4 : 2)); p->st[b][8] = XX;
                    p->st[b][10] = ev_mk(ART_ACC, bd); p->st[b][12] = ev_mk(ART_PM, bd); p->st[b][14] = XX;
                } else {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][6] = EV(ART_CHROM, (b & 1) ? 6 : 1);
                    p->st[b][8] = ev_mk(ART_SUST, bd); p->st[b][12] = XX; p->st[b][14] = XX;
                }
            }
            return;
        }
        if (role == 1) { /* 3 Grim Pre-Chorus Bridges */
            int bi = a_u % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][4] = ev_mk(ART_ACC, bd);
                    p->st[b][8] = EV(ART_CHROM, (bi == 1) ? 6 : 11); p->st[b][12] = XX; p->st[b][14] = XX;
                } else if (bi == 0) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][2] = ev_mk(ART_PM, bd); p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4] = ev_mk(ART_TREM, bd + 2 + (b == 2 ? 2 : 0)); p->st[b][8] = ev_mk(ART_ACC, bd);
                    p->st[b][10] = ev_mk(ART_PM, bd); p->st[b][11] = ev_mk(ART_PM, bd);
                    p->st[b][12] = ev_mk(ART_TREM, bd + 1); p->st[b][14] = ev_mk(ART_TREM, bd);
                } else if (bi == 1) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][6] = ev_mk(ART_SUST, bd + 2);
                    p->st[b][8] = ev_mk(ART_ACC, bd + (b == 2 ? 4 : 1)); p->st[b][14] = XX;
                } else {
                    int hi = fold_deg(bd + 4 + b, 4, 11);
                    p->st[b][0] = ev_mk(ART_TREM, hi); p->st[b][4] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][8] = ev_mk(ART_TREM, hi + 2); p->st[b][12] = EV(ART_CHROM, 6);
                }
            }
            return;
        }
        if (role == 2) { /* 4 Soaring Norwegian Choruses (GM_RHY_LEAD) */
            int ci = a_u % 4;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7 + (b == 2 ? 2 : 0), 7, 14);
                if (ci == 0) {
                    p->st[b][0] = ev_mk(ART_TREM, hi); p->st[b][6] = ev_mk(ART_TREM, hi - 1);
                    p->st[b][8] = ev_mk(ART_TREM, (b == 1) ? hi + 1 : hi - 2);
                    p->st[b][12] = ev_mk(ART_TREM, (b == 3) ? hi - 3 : hi - 1);
                    p->st[b][14] = (b == 3) ? EV(ART_CHROM, 11) : ev_mk(ART_TREM, hi);
                } else if (ci == 1) {
                    p->st[b][0] = ev_mk(ART_TREM, hi + 1); p->st[b][4] = ev_mk(ART_TREM, hi);
                    p->st[b][8] = ev_mk(ART_TREM, hi - 2); p->st[b][12] = ev_mk(ART_TREM, hi - 1);
                    p->st[b][14] = (b == 3) ? EV(ART_CHROM, 1) : ev_mk(ART_TREM, hi - 2);
                } else if (ci == 2) {
                    p->st[b][0] = ev_mk(ART_TREM, hi - 2); p->st[b][4] = ev_mk(ART_TREM, hi);
                    p->st[b][8] = ev_mk(ART_TREM, hi + 2); p->st[b][12] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][14] = (b == 3) ? EV(ART_CHROM, 11) : ev_mk(ART_TREM, hi - 1);
                } else {
                    p->st[b][0] = ev_mk(ART_TREM, hi); p->st[b][6] = ev_mk(ART_TREM, hi + 2);
                    p->st[b][8] = (b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, hi - 1);
                    p->st[b][12] = ev_mk(ART_TREM, hi - 2);
                    p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, hi);
                }
            }
            return;
        }
        if (role == 5 || role == 6) {
            int di = a_u % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3 && role == 6) {
                    p->st[b][0] = ev_mk(ART_SUST, 0); p->st[b][12] = XX;
                } else if (di == 0) {
                    p->st[b][0] = ev_mk(ART_TREM, bd + 4); p->st[b][6] = ev_mk(ART_TREM, bd + 5);
                    p->st[b][8] = ev_mk(ART_TREM, bd + 4); p->st[b][12] = ev_mk(ART_TREM, bd + 2);
                    if (b == 3) p->st[b][14] = XX;
                } else if (di == 1) {
                    p->st[b][0] = ev_mk(ART_SUST, bd); p->st[b][6] = ev_mk(ART_SUST, bd + 2);
                    p->st[b][10] = (b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_SUST, bd + 1);
                    p->st[b][14] = XX;
                } else {
                    int hi = fold_deg(bd + 7, 5, 12);
                    p->st[b][0] = ev_mk(ART_TREM, hi); p->st[b][8] = ev_mk(ART_TREM, hi - 2);
                    p->st[b][12] = ev_mk(ART_TREM, hi - 3);
                }
            }
            return;
        }
        for (b = 0; b < 4; b++) {
            int bd = pr[b];
            int lift = (b == 2) ? 2 : 0;
            if (b == 3) {
                write_cadence_bar(p, SUB_RAW, bd, role, bd + (role == 7 ? 7 : 4), a_u);
                continue;
            }
            if (role == 7) {
                int a = a_u % 4;
                int hi = fold_deg(bd + 7 + lift, 5, 12);
                if (a == 0) {
                    p->st[b][0] = ev_mk(ART_TREM, hi); p->st[b][2] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][4] = ev_mk(ART_TREM, hi + 2); p->st[b][6] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][8] = ev_mk(ART_TREM, hi); p->st[b][10] = ev_mk(ART_TREM, (b == 1) ? hi - 1 : hi - 2);
                    p->st[b][12] = ev_mk(ART_TREM, hi); p->st[b][14] = (b == 1) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, hi + 1);
                } else if (a == 1) {
                    p->st[b][0] = ev_mk(ART_TREM, bd); p->st[b][2] = ev_mk(ART_TREM, hi);
                    p->st[b][4] = ev_mk(ART_TREM, bd); p->st[b][6] = ev_mk(ART_TREM, hi + 1);
                    p->st[b][8] = ev_mk(ART_TREM, bd); p->st[b][10] = ev_mk(ART_TREM, hi + (b == 1 ? -1 : 2));
                    p->st[b][12] = ev_mk(ART_TREM, hi); p->st[b][14] = ev_mk(ART_TREM, hi - 1);
                } else if (a == 2) {
                    p->st[b][0] = ev_mk(ART_TREM, hi); p->st[b][6] = ev_mk(ART_TREM, hi + 2);
                    p->st[b][8] = ev_mk(ART_TREM, hi + 1); p->st[b][10] = ev_mk(ART_TREM, hi - 1);
                    p->st[b][12] = (b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, hi);
                    p->st[b][14] = ev_mk(ART_TREM, hi - 2);
                } else {
                    static const int8_t V2S[8] = {0, 2, 1, 3, 2, 4, 2, 1};
                    int k;
                    for (k = 0; k < 8; k++) p->st[b][k * 2] = ev_mk(ART_TREM, hi + V2S[k] - 2);
                }
            } else if (role == 3) {
                int a = a_u % 3;
                int hi = fold_deg(bd + 4 + lift, 4, 11);
                if (a == 0) {
                    static const int8_t BL0[8] = {0, 1, 2, 1, 4, 2, 1, 0};
                    int k;
                    for (k = 0; k < 8; k++) p->st[b][k * 2] = ev_mk(ART_TREM, hi + BL0[k] * (b == 1 ? -1 : 1));
                } else if (a == 1) {
                    p->st[b][0] = ev_mk(ART_TREM, hi + 2); p->st[b][2] = ev_mk(ART_TREM, hi);
                    p->st[b][4] = ev_mk(ART_TREM, hi + 1); p->st[b][6] = ev_mk(ART_TREM, hi - 1);
                    p->st[b][8] = (b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, hi + 2);
                    p->st[b][10] = ev_mk(ART_TREM, hi); p->st[b][12] = ev_mk(ART_TREM, hi - 1);
                    p->st[b][14] = EV(ART_CHROM, 1);
                } else {
                    p->st[b][0] = ev_mk(ART_TREM, bd); p->st[b][4] = ev_mk(ART_TREM, bd + 4 + lift);
                    p->st[b][6] = ev_mk(ART_TREM, bd + 5 + lift); p->st[b][8] = ev_mk(ART_TREM, bd + 4 + lift);
                    p->st[b][10] = ev_mk(ART_TREM, bd + 2); p->st[b][12] = ev_mk(ART_TREM, bd + 1);
                    p->st[b][14] = ev_mk(ART_TREM, bd);
                }
            } else {
                int a = a_u % 6;
                if (a == 0) {
                    p->st[b][0] = ev_mk(ART_TREM, bd);
                    p->st[b][4] = ev_mk(ART_TREM, bd + 2 + lift);
                    p->st[b][6] = ev_mk(ART_TREM, bd + 1 + lift);
                    p->st[b][8] = ev_mk(ART_TREM, bd);
                    p->st[b][12] = ev_mk(ART_TREM, (b == 1) ? bd + 5 : bd + 4);
                    p->st[b][14] = ev_mk(ART_TREM, (b == 1) ? bd + 4 : bd + 2);
                } else if (a == 1) {
                    p->st[b][0] = ev_mk(ART_TREM, bd);
                    p->st[b][4] = ev_mk(ART_TREM, bd + 2 + lift);
                    p->st[b][8] = (b == 0) ? EV(ART_CHROM, 1) : ev_mk(ART_TREM, bd + 1);
                    p->st[b][12] = ev_mk(ART_TREM, bd);
                    p->st[b][14] = (b == 0 || b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, bd - 1);
                } else if (a == 2) {
                    p->st[b][0] = ev_mk(ART_TREM, bd + 4 + lift);
                    p->st[b][6] = ev_mk(ART_TREM, bd + 5 + lift);
                    p->st[b][8] = ev_mk(ART_TREM, bd + 4 + lift);
                    p->st[b][10] = ev_mk(ART_TREM, bd + (b == 1 ? 5 : 2));
                    p->st[b][12] = ev_mk(ART_TREM, bd + (b == 1 ? 2 : 0));
                } else if (a == 3) {
                    static const int8_t SW[8] = {0, 1, 2, 4, 2, 1, 0, -1};
                    int k, d2 = (b == 1) ? -dir : dir;
                    for (k = 0; k < 8; k++) p->st[b][k * 2] = ev_mk(ART_TREM, bd + SW[k] * d2 + lift);
                } else if (a == 4) {
                    static const int8_t PD0[4] = {2, 3, 4, 2};
                    static const int8_t PD1[4] = {4, 5, 4, 2};
                    int k;
                    for (k = 0; k < 4; k++) {
                        p->st[b][k * 4] = ev_mk(ART_TREM, bd);
                        p->st[b][k * 4 + 2] = ev_mk(ART_TREM, bd + ((b == 1) ? PD1[k] : PD0[k]) + lift);
                    }
                } else {
                    p->st[b][0] = ev_mk(ART_TREM, bd); p->st[b][4] = ev_mk(ART_TREM, bd + 7);
                    p->st[b][6] = ev_mk(ART_TREM, bd + 5 + lift); p->st[b][8] = ev_mk(ART_TREM, bd + 4 + lift);
                    p->st[b][12] = (b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, bd + 2);
                    p->st[b][14] = ev_mk(ART_TREM, bd + 1);
                }
            }
        }
        return;
    }

    /* ---- 2. CRADLE (Symphonic: Cradle of Filth / Emperor — Harmonic Minor) ---- */
    if (sub == SUB_CRADLE) {
        if (role == 1 || role == 4) {
            int bi = a_u % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][4] = ev_mk(ART_ACC, bd);
                    p->st[b][8] = ev_mk(ART_ACC, (bd == 4) ? 6 : bd); p->st[b][12] = XX; p->st[b][14] = XX;
                } else if (bi == 0) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][3] = XX;
                    p->st[b][4] = ev_mk(ART_PM, bd); p->st[b][5] = ev_mk(ART_PM, bd);
                    p->st[b][6] = ev_mk(ART_ACC, bd); p->st[b][8] = XX;
                    p->st[b][10] = ev_mk(ART_ACC, safe_deg(bd + 2, sub, bd));
                    p->st[b][12] = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 4 : 1), sub, bd));
                    p->st[b][14] = XX;
                } else if (bi == 1) {
                    int r = bd + b;
                    p->st[b][0] = ev_mk(ART_ACC, safe_deg(r, sub, bd)); p->st[b][4] = ev_mk(ART_ACC, safe_deg(r + 2, sub, bd));
                    p->st[b][8] = ev_mk(ART_TREM, safe_deg(r + 4, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(r + 2, sub, bd)); p->st[b][14] = XX;
                } else {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][1] = ev_mk(ART_PM, bd); p->st[b][2] = ev_mk(ART_PM, bd);
                    p->st[b][3] = ev_mk(ART_ACC, bd); p->st[b][6] = XX;
                    p->st[b][8] = ev_mk(ART_ACC, safe_deg(bd + 4, sub, bd));
                    p->st[b][12] = ev_mk(ART_ACC, safe_deg(bd + 2, sub, bd)); p->st[b][14] = XX;
                }
            }
            return;
        }
        if (role == 2 || role == 6) {
            int ci = a_u % 4;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3 && role == 6) {
                    p->st[b][0] = ev_mk(ART_SUST, 0); p->st[b][12] = XX;
                } else if (ci == 0) {
                    p->st[b][0] = ev_mk(ART_TREM, bd);
                    p->st[b][8] = ev_mk(ART_TREM, (b == 3) ? safe_deg(bd + 2, sub, bd) : bd);
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg((b == 3) ? bd + 3 : bd + 2, sub, bd));
                    if (b == 3) p->st[b][14] = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
                } else if (ci == 1) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][2] = ev_mk(ART_TREM, bd);
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + (b == 2 ? 4 : 2), sub, bd));
                } else if (ci == 2) {
                    p->st[b][0] = ev_mk(ART_TREM, bd); p->st[b][8] = ev_mk(ART_TREM, safe_deg(bd + 4, sub, bd));
                    if (b == 3) p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
                } else {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][4] = ev_mk(ART_TREM, bd);
                    p->st[b][8] = ev_mk(ART_ACC, safe_deg(bd + (b == 3 ? 2 : 0), sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
                }
            }
            return;
        }
        for (b = 0; b < 4; b++) {
            int bd = pr[b], lift = (b == 2) ? 2 : 0;
            if (b == 3 && role != 3) {
                write_cadence_bar(p, SUB_CRADLE, bd, role, bd + 4, a_u);
                continue;
            }
            if (role == 7) {
                int a = a_u % 4;
                int hi = fold_deg(bd + 4 + lift, 4, 10);
                if (a == 0) {
                    static const int8_t T2[8] = {0, 2, 4, 2, 3, 2, 1, 0};
                    int k;
                    for (k = 0; k < 8; k++) p->st[b][k * 2] = ev_mk(ART_TREM, safe_deg(hi + T2[k], sub, bd));
                } else if (a == 1) {
                    p->st[b][0] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][4] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][6] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][8] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi - 2, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(hi - 1, sub, bd));
                } else if (a == 2) {
                    p->st[b][0] = ev_mk(ART_PM, bd); p->st[b][2] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][4] = ev_mk(ART_PM, bd); p->st[b][6] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][8] = ev_mk(ART_PM, bd); p->st[b][10] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd)); p->st[b][14] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                } else {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][1] = ev_mk(ART_PM, bd); p->st[b][2] = ev_mk(ART_PM, bd);
                    p->st[b][3] = ev_mk(ART_ACC, bd);
                    p->st[b][4] = ev_mk(ART_TREM, safe_deg(hi + 3, sub, bd));
                    p->st[b][6] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][8] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][10] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi - 1, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                }
            } else if (role == 3) {
                int a = a_u % 3, k;
                static const int8_t TB[3][8] = {
                    {0, 2, 4, 5, 4, 2, 1, 0}, {4, 5, 7, 5, 4, 2, 4, 2}, {7, 5, 4, 2, 4, 5, 6, 4}
                };
                for (k = 0; k < 8; k++) p->st[b][k * 2] = ev_mk(ART_TREM, safe_deg(bd + TB[a][k] + lift, sub, bd));
            } else {
                int a = a_u % 5;
                if (a == 0) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][1] = ev_mk(ART_PM, bd);
                    p->st[b][2] = ev_mk(ART_PM, bd);  p->st[b][3] = ev_mk(ART_ACC, bd);
                    p->st[b][4] = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                    p->st[b][6] = ev_mk(ART_TREM, safe_deg(bd + 5 + lift, sub, bd));
                    p->st[b][8] = ev_mk(ART_TREM, safe_deg(bd + (b == 1 ? 7 : 4) + lift, sub, bd));
                    p->st[b][10] = ev_mk(ART_TREM, safe_deg(bd + (b == 1 ? 5 : 2), sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 1, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, bd);
                } else if (a == 1) {
                    int hi = fold_deg(bd + 4 + lift, 2, 9);
                    p->st[b][0] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][4] = ev_mk(ART_TREM, safe_deg(hi - 1, sub, bd));
                    p->st[b][6] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][8] = ev_mk(ART_TREM, bd);
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + (b == 1 ? 4 : 2), sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(bd + 1, sub, bd));
                } else if (a == 2) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][2] = ev_mk(ART_PM, bd); p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4] = ev_mk(ART_ACC, safe_deg(bd + 2, sub, bd)); p->st[b][6] = ev_mk(ART_PM, bd); p->st[b][7] = ev_mk(ART_PM, bd);
                    p->st[b][8] = ev_mk(ART_ACC, safe_deg(bd + 4 + lift, sub, bd));
                    p->st[b][10] = ev_mk(ART_TREM, safe_deg(bd + 5 + lift, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 4, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
                } else if (a == 3) {
                    static const int8_t BQ[8] = {0, 2, 4, 5, 4, 2, 1, 0};
                    int k;
                    for (k = 0; k < 8; k++) p->st[b][k * 2] = ev_mk(ART_TREM, safe_deg(bd + BQ[k] + lift, sub, bd));
                } else {
                    static const int8_t PO[4] = {4, 5, 7, 4};
                    int k;
                    for (k = 0; k < 4; k++) {
                        p->st[b][k * 4] = ev_mk(ART_PM, bd);
                        p->st[b][k * 4 + 2] = ev_mk(ART_TREM, safe_deg(bd + PO[k] + lift, sub, bd));
                    }
                }
            }
        }
        return;
    }

    /* ---- 3. GAZE (Blackgaze: MBV / Slowdive / Alcest / Deafheaven — Lydian) ---- */
    if (sub == SUB_GAZE) {
        if (role == 5) {
            int di = a_u % 3;
            uint8_t c0 = pr[0], c1 = (pr[1] != pr[0]) ? pr[1] : pr[2];
            p->bar_deg[0] = p->bar_deg[1] = c0;
            p->bar_deg[2] = p->bar_deg[3] = c1;
            p->st[0][0] = ev_mk(ART_SUST, safe_deg(c0, sub, c0));
            if (di == 1) p->st[1][8] = ev_mk(ART_SUST, safe_deg(c0 + 2, sub, c0));
            p->st[2][0] = ev_mk(ART_SUST, safe_deg(c1, sub, c1));
            if (di != 2) p->st[3][8] = ev_mk(ART_SUST, safe_deg(c1 + (di == 0 ? 4 : 2), sub, c1));
            return;
        }
        if (role == 4 || role == 6) {
            int bi = a_u % 3;
            if (bi != 2 || role == 6) {
                uint8_t c0 = pr[0], c1 = (pr[2] != pr[0]) ? pr[2] : pr[1];
                p->bar_deg[0] = p->bar_deg[1] = c0;
                p->bar_deg[2] = p->bar_deg[3] = c1;
                p->st[0][0] = ev_mk(ART_ACC, safe_deg(c0, sub, c0));
                if (bi == 0) p->st[1][12] = ev_mk(ART_SUST, safe_deg(c0 + 2, sub, c0));
                p->st[2][0] = ev_mk(ART_ACC, safe_deg(c1, sub, c1));
                if (role == 4) {
                    p->st[3][0] = ev_mk(ART_TREM, safe_deg(c1, sub, c1));
                    p->st[3][6] = ev_mk(ART_TREM, safe_deg(c1 + 2, sub, c1));
                    p->st[3][10] = ev_mk(ART_TREM, safe_deg(c1 + 4, sub, c1));
                    p->st[3][14] = ev_mk(ART_TREM, safe_deg(c1 + 6, sub, c1));
                }
            } else {
                for (b = 0; b < 4; b++) {
                    int bd = pr[b];
                    p->st[b][0] = ev_mk(ART_ACC, safe_deg(bd, sub, bd));
                    if (b == 1 || b == 3) p->st[b][10] = ev_mk(ART_SUST, safe_deg(bd + 4, sub, bd));
                }
            }
            return;
        }
        if (role == 1) {
            int bi = a_u % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if ((bi == 0 && b < 2) || (bi == 1 && b < 3) || (bi == 2 && (b & 1) == 0)) {
                    p->st[b][0] = ev_mk(ART_SUST, safe_deg(bd, sub, bd));
                    if (b == 1 || b == 2) p->st[b][10] = ev_mk(ART_SUST, safe_deg(bd + 4, sub, bd));
                } else {
                    int lift = (b == 3) ? 2 : 0;
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(bd + lift, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(bd + 2 + lift, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 6 + lift, sub, bd));
                }
            }
            return;
        }
        if (role == 2 || role == 3) {
            int ci = a_u % 4;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = safe_deg(fold_deg(bd + 7 + (b == 2 ? 2 : 0), 7, 14), sub, bd);
                if (ci == 0) {
                    p->st[b][0]  = ev_mk(ART_TREM, hi);
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(hi + (b == 1 ? 0 : 1), sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi - 1, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                } else if (ci == 1) {
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, hi);
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi - 2, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(hi - 1, sub, bd));
                } else if (ci == 2) {
                    p->st[b][0]  = ev_mk(ART_TREM, hi);
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(hi + 4, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                } else {
                    static const int8_t GZ[8] = {0, 2, 4, 2, 1, 2, 4, 2};
                    int k;
                    for (k = 0; k < 8; k++) p->st[b][k * 2] = ev_mk(ART_TREM, safe_deg(hi + GZ[k], sub, bd));
                }
            }
            return;
        }
        if (role == 7) {
            int a = a_u % 4;
            for (b = 0; b < 4; b++) {
                int bd = pr[b], lift = (b == 2) ? 2 : 0;
                if (a == 0) {
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(bd + lift, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(bd + 2 + lift, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 6 + lift, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                } else if (a == 1) {
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(bd + lift, sub, bd));
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(bd + 6 + lift, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(bd + 2 + lift, sub, bd));
                } else if (a == 2) {
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(bd + 2 + lift, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(bd + lift, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 2 + lift, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                } else {
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(bd + 2 + lift, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                    p->st[b][10] = ev_mk(ART_TREM, safe_deg(bd + 6 + lift, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(bd + 4 + lift, sub, bd));
                }
            }
            return;
        }
        {
            int a = a_u % 4;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (a == 0) {
                    p->st[b][0] = ev_mk(ART_SUST, safe_deg(bd, sub, bd));
                    if (b == 3) p->st[b][12] = ev_mk(ART_SUST, safe_deg(bd + 4, sub, bd));
                } else if (a == 1) {
                    p->st[b][0] = ev_mk(ART_SUST, safe_deg(bd, sub, bd));
                    p->st[b][12] = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 4 : 2), sub, bd));
                } else if (a == 2) {
                    p->st[b][0] = ev_mk(ART_SUST, safe_deg(bd, sub, bd));
                    p->st[b][8] = ev_mk(ART_SUST, safe_deg(bd + 4, sub, bd));
                } else {
                    p->st[b][0] = ev_mk(ART_ACC, safe_deg(bd, sub, bd));
                    if (b == 1 || b == 3) p->st[b][10] = ev_mk(ART_SUST, safe_deg(bd + 2, sub, bd));
                }
            }
        }
        return;
    }

    /* ---- 4. HELLENIC (Greek 90s: Rotting Christ / Varathron / Necromantia / Thou Art Lord / Kawir / Macabre Omen) ---- */
    if (sub == SUB_HELLENIC) {
        if (role == 5) {
            /* DRIFT: Dark Greek Acoustic / Clean Byzantine Modal Lament (3 archetypes) */
            static const int8_t HA[3][8] = {
                {0, 4, 7, 8, 9, 8, 7, 4},   /* Rotting Christ / Kawir Hijaz acoustic arpeggio */
                {4, 5, 4, 3, 2, 1, 0, 1},   /* Ancient Aegean descending lament */
                {0, 2, 4, 7, 8, 7, 4, 2}    /* Necromantia gothic courtyard pluck */
            };
            int ai = a_u % 3, k;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (ai == 1) {
                    /* Spacious singing modal acoustic melody */
                    p->st[b][0]  = ev_mk(ART_ARP, safe_deg(bd + 4, sub, bd));
                    p->st[b][4]  = ev_mk(ART_ARP, safe_deg(bd + 5, sub, bd));
                    p->st[b][6]  = ev_mk(ART_ARP, safe_deg(bd + 4, sub, bd));
                    p->st[b][8]  = ev_mk(ART_ARP, safe_deg(bd + 3, sub, bd));
                    p->st[b][10] = ev_mk(ART_ARP, safe_deg(bd + 2, sub, bd));
                    p->st[b][12] = ev_mk(ART_ARP, safe_deg(bd + 1, sub, bd));
                    p->st[b][14] = (b == 3) ? XX : ev_mk(ART_ARP, safe_deg(bd, sub, bd));
                } else {
                    for (k = 0; k < 8; k++) {
                        if (b == 3 && k >= 6)
                            p->st[b][k * 2] = XX;
                        else
                            p->st[b][k * 2] = ev_mk(ART_ARP, safe_deg(bd + HA[ai][k], sub, bd));
                    }
                }
            }
            return;
        }
        if (role == 6) {
            /* OUTRO: Ceremonial Archaic Greek Finale (GM_RHY_LEAD -> solemn tonic sustain) */
            int oi = a_u % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7, 7, 13);
                if (b == 3) {
                    p->st[b][0]  = ev_mk(ART_SUST, 7);
                    p->st[b][12] = XX;
                } else if (oi == 0) {
                    p->st[b][0]  = ev_mk(ART_SUST, safe_deg(hi + 2, sub, bd));
                    p->st[b][6]  = ev_mk(ART_SUST, safe_deg(hi + 1, sub, bd));
                    p->st[b][10] = ev_mk(ART_SUST, safe_deg(hi, sub, bd));
                    p->st[b][14] = ev_mk(ART_SUST, safe_deg(hi - 1, sub, bd));
                } else if (oi == 1) {
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(hi + 4, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(hi + 3, sub, bd));
                    p->st[b][10] = ev_mk(ART_SUST, safe_deg(hi + 2, sub, bd));
                    p->st[b][14] = ev_mk(ART_SUST, safe_deg(hi + 1, sub, bd));
                } else {
                    p->st[b][0]  = ev_mk(ART_SUST, safe_deg(hi, sub, bd));
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(hi + 2, sub, bd));
                    p->st[b][12] = ev_mk(ART_SUST, safe_deg(hi + 1, sub, bd));
                }
            }
            return;
        }
        if (role == 4) {
            /* BREAK: Varathron Swamp Doom Stomp (3 riff-locked heavy-metal doom breakdowns) */
            int bi = a_u % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    write_cadence_bar(p, SUB_HELLENIC, bd, role, bd, a_u);
                } else if (bi == 0) {
                    /* His Majesty at the Swamp: monolithic accented slams + b2 crunch */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][4]  = XX;
                    p->st[b][6]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 2 : 0), sub, bd));
                    p->st[b][12] = ev_mk(ART_ACC, bd);
                    p->st[b][14] = XX;
                } else if (bi == 1) {
                    /* Celtic Frost / Thou Art Lord galloping doom-march stomp */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);  p->st[b][2] = ev_mk(ART_PM, bd);  p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][6]  = XX;
                    p->st[b][8]  = ev_mk(ART_ACC, bd);
                    p->st[b][10] = ev_mk(ART_ACC, safe_deg(bd + (b == 1 ? 3 : 2), sub, bd));
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    /* Necromantia occult cathedral stomp: ringing half-note doom chords */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][2]  = ev_mk(ART_SUST, bd);
                    p->st[b][8]  = ev_mk(ART_ACC, safe_deg(bd + (b == 2 ? 3 : 1), sub, bd));
                    p->st[b][12] = ev_mk(ART_SUST, safe_deg(bd + 1, sub, bd));
                    p->st[b][14] = XX;
                }
            }
            return;
        }
        if (role == 1) {
            /* BRIDGE: Occult Tension & Heavy-Metal Call-and-Response Pre-Chorus (3 archetypes) */
            int bi = a_u % 3;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    /* Climax Phrygian bII tension slams -> breath into Chorus */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][4]  = ev_mk(ART_ACC, bd);
                    p->st[b][8]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][10] = ev_mk(ART_ACC, bd);
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else if (bi == 0) {
                    /* Tight palm-mute gallop answered by Hijaz augmented-2nd stabs */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);  p->st[b][1] = ev_mk(ART_PM, bd);  p->st[b][2] = ev_mk(ART_PM, bd);
                    p->st[b][3]  = ev_mk(ART_ACC, bd);  p->st[b][4] = ev_mk(ART_PM, bd);  p->st[b][5] = ev_mk(ART_PM, bd);
                    p->st[b][6]  = ev_mk(ART_ACC, bd);
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + 2, sub, bd));
                    p->st[b][11] = ev_mk(ART_ACC,  safe_deg(bd + 1, sub, bd));
                    p->st[b][14] = XX;
                } else if (bi == 1) {
                    /* Varathron menacing syncopated power-chord march */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][3]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][6]  = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 3 : 2), sub, bd));
                    p->st[b][10] = ev_mk(ART_ACC, bd);
                    p->st[b][12] = ev_mk(ART_PM, bd);  p->st[b][13] = ev_mk(ART_PM, bd);
                    p->st[b][14] = XX;
                } else {
                    /* Zemial / Macabre Omen rising heavy-metal modal ascent */
                    int hi = fold_deg(bd + 4 + b, 4, 10);
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][4]  = ev_mk(ART_SUST, safe_deg(hi, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][14] = XX;
                }
            }
            return;
        }
        if (role == 2) {
            /* CHORUS: Heroic Ancient Greek Anthem (GM_RHY_LEAD: L = warm power bed, R = soaring Hijaz lead!) */
            int ci = a_u % 4;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7 + (b == 2 ? 2 : 0), 7, 13);
                if (ci == 0) {
                    /* Triarchy of the Lost Lovers: soaring Hijaz b2-3-4-3-b2-1 epic melody */
                    static const int8_t CH0[4][5] = {
                        { 7,  8,  9, 10,  9},
                        { 8,  9, 10,  9,  8},
                        {11, 12, 11, 10,  9},
                        { 9,  8,  7,  8,  7}
                    };
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(CH0[b][0], sub, bd));
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(CH0[b][1], sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(CH0[b][2], sub, bd));
                    p->st[b][10] = ev_mk(ART_SUST, safe_deg(CH0[b][3], sub, bd));
                    p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, safe_deg(CH0[b][4], sub, bd));
                } else if (ci == 1) {
                    /* Non Serviam: militant anthemic chant (B-C-B-A-G#-F-E) */
                    static const int8_t CH1[4][5] = {
                        {11, 12, 11, 10,  9},
                        { 9,  8,  7,  8,  9},
                        {12, 11, 10,  9,  8},
                        { 8,  9,  8,  7,  7}
                    };
                    p->st[b][0]  = ev_mk(ART_SUST, safe_deg(CH1[b][0], sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(CH1[b][1], sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(CH1[b][2], sub, bd));
                    p->st[b][12] = ev_mk(ART_SUST, safe_deg(CH1[b][3], sub, bd));
                    p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, safe_deg(CH1[b][4], sub, bd));
                } else if (ci == 2) {
                    /* Macabre Omen / Kawir: wide archaic Aegean 5th/octave war-hymn */
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(hi + 4, sub, bd));
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(hi + 3, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg((b == 3) ? 7 : hi + 1, sub, bd));
                } else {
                    /* Varathron: hypnotic singing occult anthem with dramatic sustain peaks */
                    p->st[b][0]  = ev_mk(ART_SUST, safe_deg(hi + 2, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][12] = ev_mk(ART_SUST, safe_deg(hi - 1, sub, bd));
                    p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                }
            }
            return;
        }
        if (role == 3) {
            /* BLAST: Climactic Mid-Tempo Martial Fury with Twin-3rd Greek Harmony (GM_TWIN3, 3 archetypes) */
            int bi = a_u % 3, k;
            for (b = 0; b < 4; b++) {
                int bd = pr[b], lift = (b == 2) ? 2 : 0;
                int hi = fold_deg(bd + 4 + lift, 4, 11);
                if (b == 3) {
                    write_cadence_bar(p, SUB_HELLENIC, bd, role, hi, a_u);
                } else if (bi == 0) {
                    /* Fast 8th-note Byzantine Hijaz scalar rush */
                    static const int8_t HB0[8] = {0, 1, 2, 3, 2, 1, 0, -1};
                    for (k = 0; k < 8; k++)
                        p->st[b][k * 2] = ev_mk(ART_TREM, safe_deg(hi + HB0[k], sub, bd));
                } else if (bi == 1) {
                    /* Galloping low unison 5th -> twin-3rd Hijaz answer */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);  p->st[b][1] = ev_mk(ART_PM, bd);  p->st[b][2] = ev_mk(ART_PM, bd);
                    p->st[b][3]  = ev_mk(ART_ACC, bd);
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][10] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][14] = ev_mk(ART_TREM, safe_deg(hi + 3, sub, bd));
                } else {
                    /* Descending heroic Aegean twin-3rd war-hymn */
                    static const int8_t HB2[8] = {4, 5, 4, 3, 2, 1, 2, 1};
                    for (k = 0; k < 8; k++)
                        p->st[b][k * 2] = ev_mk(ART_TREM, safe_deg(hi + HB2[k], sub, bd));
                }
            }
            return;
        }
        /* VERSE 1 (role == 0: 6 archetypes) & VERSE 2 (role == 7: 4 escalated archetypes) */
        for (b = 0; b < 4; b++) {
            int bd = pr[b], lift = (b == 2) ? 2 : 0;
            if (b == 3) {
                write_cadence_bar(p, SUB_HELLENIC, bd, role, bd + (role == 7 ? 7 : 4), a_u);
                continue;
            }
            if (role == 7) {
                int a = a_u % 4;
                int hi = fold_deg(bd + 4 + lift, 4, 11);
                if (a == 0) {
                    /* Escalated Rotting Christ double-gallop + upper Hijaz melody */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);  p->st[b][1] = ev_mk(ART_PM, bd);  p->st[b][2] = ev_mk(ART_PM, bd);
                    p->st[b][3]  = ev_mk(ART_ACC, bd);  p->st[b][4] = ev_mk(ART_PM, bd);  p->st[b][5] = ev_mk(ART_PM, bd);
                    p->st[b][6]  = ev_mk(ART_ACC, bd);
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][10] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][12] = ev_mk(ART_SUST, safe_deg(hi, sub, bd));
                    p->st[b][14] = ev_mk(ART_ACC,  safe_deg(hi - 1, sub, bd));
                } else if (a == 1) {
                    /* Soaring upper-octave Byzantine chant */
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(hi + 1, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                    p->st[b][14] = (b == 1) ? XX : ev_mk(ART_TREM, safe_deg(hi - 1, sub, bd));
                } else if (a == 2) {
                    /* Heavy-metal pedal-and-octave hook (Iron Maiden / Varathron) */
                    p->st[b][0]  = ev_mk(ART_PM, bd);  p->st[b][2]  = ev_mk(ART_ACC, safe_deg(hi + 1, sub, bd));
                    p->st[b][4]  = ev_mk(ART_PM, bd);  p->st[b][6]  = ev_mk(ART_ACC, safe_deg(hi + 2, sub, bd));
                    p->st[b][8]  = ev_mk(ART_PM, bd);  p->st[b][10] = ev_mk(ART_ACC, safe_deg(hi + 3, sub, bd));
                    p->st[b][12] = ev_mk(ART_SUST, safe_deg(hi + 2, sub, bd));
                    p->st[b][14] = ev_mk(ART_ACC,  safe_deg(hi + 1, sub, bd));
                } else {
                    /* Driving 8th-note Aegean war-march lead */
                    static const int8_t V2H[8] = {0, 1, 2, 1, 3, 2, 1, 0};
                    int k;
                    for (k = 0; k < 8; k++)
                        p->st[b][k * 2] = ev_mk(ART_TREM, safe_deg(hi + V2H[k], sub, bd));
                }
            } else {
                int a = a_u % 6;
                if (a == 0) {
                    /* 0: Rotting Christ "The Sign of Evil Existence" — NWOBHM gallop + Hijaz 1-b2-3-b2-1 tail */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);  p->st[b][2] = ev_mk(ART_PM, bd);  p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4]  = ev_mk(ART_ACC, bd);  p->st[b][6] = ev_mk(ART_PM, bd);  p->st[b][7] = ev_mk(ART_PM, bd);
                    p->st[b][8]  = ev_mk(ART_ACC,  safe_deg(bd + 1, sub, bd));
                    p->st[b][10] = ev_mk(ART_SUST, safe_deg(bd + (b == 1 ? 3 : 2), sub, bd));
                    p->st[b][12] = ev_mk(ART_ACC,  safe_deg(bd + 1, sub, bd));
                    p->st[b][14] = ev_mk(ART_ACC,  bd);
                } else if (a == 1) {
                    /* 1: Non Serviam — militant open-string pedal alternating with b2 / 3 / 4 / b7 */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][2]  = ev_mk(ART_PM, bd);
                    p->st[b][4]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][6]  = ev_mk(ART_PM, bd);
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 3 : 2), sub, bd));
                    p->st[b][11] = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][13] = ev_mk(ART_PM, bd);
                    p->st[b][14] = ev_mk(ART_ACC, safe_deg(bd - 1, sub, bd));
                } else if (a == 2) {
                    /* 2: Varathron — sinister heavy-metal power-chord bounce */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][3]  = ev_mk(ART_PM, bd);
                    p->st[b][4]  = ev_mk(ART_SUST, safe_deg(bd + 2 + lift, sub, bd));
                    p->st[b][8]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][10] = ev_mk(ART_PM, bd);  p->st[b][11] = ev_mk(ART_PM, bd);
                    p->st[b][12] = ev_mk(ART_ACC, safe_deg(bd + (b == 1 ? 4 : 3), sub, bd));
                    p->st[b][14] = XX;
                } else if (a == 3) {
                    /* 3: Necromantia — brooding occult Phrygian crawl with breathing space for 8-str bass & organ */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][2]  = ev_mk(ART_SUST, bd);
                    p->st[b][6]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 4 : 2), sub, bd));
                    p->st[b][12] = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][14] = XX;
                } else if (a == 4) {
                    /* 4: Thou Art Lord — heroic descending 5->b6->5->4->3->b2->1 heavy-metal riff */
                    static const int8_t TAL[8] = {4, 5, 4, 3, 2, 1, 0, 1};
                    int k;
                    for (k = 0; k < 8; k++) {
                        uint8_t ae = (k == 0 || k == 4) ? ART_ACC : ART_TREM;
                        p->st[b][k * 2] = ev_mk(ae, safe_deg(bd + TAL[k] + lift, sub, bd));
                    }
                } else {
                    /* 5: Kawir / Zemial — archaic Greek ritual march (bold accent + exotic flourish + PM turn) */
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(bd + 1, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(bd + 2 + lift, sub, bd));
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + 3 + lift, sub, bd));
                    p->st[b][12] = ev_mk(ART_PM, bd);  p->st[b][13] = ev_mk(ART_PM, bd);
                    p->st[b][14] = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                }
            }
        }
    }
}

/* Compose matching Synth / Baroque Pipe Organ / Counterpoint themes */
static void gen_syn_phrase(bm_phrase_t *p, int sub, const uint8_t pr[4], int srole, int var)
{
    /* srole: 0=Main/Intro, 1=Chorus/Heroic Lift, 2=Bridge/Interlude */
    int b, k, s;
    int v_u = (var < 0) ? 0 : var;
    ph_clear(p, pr, 0);

    if (sub == SUB_CRADLE) {
        static const int8_t TOC[6][8] = {
            {0, 2, 4, 7, 6, 7, 4, 2},   /* Bachian gothic toccata */
            {7, 6, 7, 4, 5, 4, 2, 0},   /* descending cathedral fugato */
            {4, 2, 0, 2, 4, 6, 7, 4},   /* Emperor imperial arch */
            {0, 4, 2, 5, 4, 7, 6, 4},   /* Limbonic Art wide baroque arpeggio */
            {7, 4, 5, 2, 4, 1, 2, 0},   /* tragic suspension cascade */
            {2, 4, 7, 6, 4, 5, 4, 2}    /* nocturnal royal procession */
        };
        static const uint16_t ORG_RHY[4] = {0x5555u, 0x5141u, 0x1541u, 0x5115u};
        int ti = (v_u + irand(6)) % 6;
        uint16_t rm = (srole == 1) ? ORG_RHY[1 + irand(3)] : ORG_RHY[irand(4)];
        int reg_lo = (srole == 1) ? 7 : (srole == 2) ? 4 : 2;
        int reg_hi = reg_lo + 7;
        int base_r = (srole == 1) ? 7 : (srole == 2) ? 4 : 2;

        for (b = 0; b < 4; b++) {
            int bd = pr[b], ni = 0, lift = (b == 2) ? 2 : 0;
            if (b == 3) {
                int cbase = fold_deg(bd + base_r, reg_lo, reg_hi);
                p->st[b][0]  = ev_mk(ART_ACC, safe_deg(cbase, sub, bd));
                p->st[b][4]  = ev_mk(ART_ARP, safe_deg(cbase + 1, sub, bd));
                p->st[b][8]  = ev_mk(ART_ACC, safe_deg((bd == 4) ? (srole == 1 ? 13 : 6) : (cbase + 2), sub, bd));
                p->st[b][12] = ev_mk(ART_ARP, safe_deg((bd == 4) ? (srole == 1 ? 14 : 7) : (cbase + 1), sub, bd));
                p->st[b][14] = XX;
                continue;
            }
            for (s = 0; s < 16; s++) {
                if (rm >> s & 1u) {
                    int idx = (b == 1 && ni >= 4) ? (7 - (ni & 3)) : (ni & 7);
                    int d = fold_deg(bd + base_r + TOC[ti][idx] + lift, reg_lo, reg_hi);
                    p->st[b][s] = ev_mk((s == 0 || s == 8) ? ART_ACC : ART_ARP, safe_deg(d, sub, bd));
                    ni++;
                }
            }
        }
    } else if (sub == SUB_GAZE) {
        static const uint16_t SHM_M[4] = {0x1141u, 0x4111u, 0x5111u, 0x1111u};
        static const int8_t SHM_C[4][4] = {{0, 2, 4, 2}, {4, 2, 0, 2}, {0, 4, 2, 0}, {2, 4, 6, 4}};
        uint16_t sm = SHM_M[irand(4)];
        int ci = irand(4);
        int reg_lo = (srole == 1) ? 7 : 5;
        int reg_hi = reg_lo + 7;
        for (b = 0; b < 4; b++) {
            int bd = pr[b], ni = 0, lift = (b == 2) ? 2 : 0;
            for (s = 0; s < 16; s++) {
                if (b == 3 && s >= 12) { p->st[b][s] = XX; continue; }
                if (sm >> s & 1u) {
                    int d = fold_deg(bd + reg_lo + SHM_C[ci][ni & 3] + lift, reg_lo, reg_hi);
                    p->st[b][s] = ev_mk(ART_SUST, safe_deg(d, sub, bd));
                    ni++;
                }
            }
        }
    } else if (sub == SUB_COSMIC) {
        /* Mesarthim Crystalline Star-Arpeggios + Midnight Odyssey Floating Celestial Nebula Leads (Voice 3!) */
        static const int8_t CS_SYN[6][8] = {
            {0, 4, 7, 9, 7, 6, 4, 2}, /* Mesarthim glittering Maj9/m11 star-arpeggio */
            {0, 2, 4, 7, 9, 7, 4, 2}, /* ascending interstellar cascade */
            {7, 6, 4, 2, 4, 6, 7, 9}, /* weightless orbital mirror */
            {0, 4, 6, 7, 4, 6, 7, 9}, /* sparkling Phrygian Maj7 trance-cosmic pulse */
            {9, 7, 4, 2, 4, 7, 6, 4}, /* Midnight Odyssey silver-fade shimmer */
            {0, 7, 4, 9, 7, 6, 4, 7}  /* wide stellar constellation harp */
        };
        int ci = (v_u + irand(6)) % 6;
        int reg_base = (srole == 1) ? 7 : 0;
        if (srole == 2) {
            /* Bridge & Drift: spacious zero-gravity echoing pulsar beacons */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ARP, cosmic_arp_deg(bd, 7));
                p->st[b][6]  = ev_mk(ART_ARP, cosmic_arp_deg(bd, (b == 2) ? 11 : 9));
                p->st[b][10] = ev_mk(ART_ARP, cosmic_arp_deg(bd, 6));
                if (b == 3) p->st[b][14] = XX;
            }
        } else if (srole == 0 && (v_u & 1) != 0) {
            /* Midnight Odyssey cold floating celestial stratosphere melody */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7 + (b == 2 ? 2 : 0), 7, 14);
                p->st[b][0]  = ev_mk(ART_SUST, hi);
                p->st[b][6]  = ev_mk(ART_SUST, hi + 2);
                p->st[b][10] = ev_mk(ART_SUST, hi + 1);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_SUST, hi - 1);
            }
        } else {
            /* Sparkling 8th-note Mesarthim crystalline arpeggio (Verse & Supernova Chorus!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b], lift = (b == 2) ? 2 : 0;
                for (k = 0; k < 8; k++) {
                    if (b == 3 && k == 7) {
                        p->st[b][k * 2] = XX;
                    } else {
                        int d = cosmic_arp_deg(bd, CS_SYN[ci][k]) + reg_base + lift;
                        d = fold_deg(d, (srole == 1) ? 7 : 2, (srole == 1) ? 16 : 13);
                        p->st[b][k * 2] = ev_mk((k == 0 || k == 4) ? ART_ACC : ART_ARP, d);
                    }
                }
            }
        }
    } else if (sub == SUB_HELLENIC) {
        /* Dark Athens cathedral organ: solemn Byzantine stabs & sustained modal counter-melodies */
        static const int8_t HEL_CH[3][4][3] = {
            {{ 7,  8,  9}, { 8,  7,  6}, { 9,  8,  7}, { 8,  7,  7}}, /* Byzantine Hijaz liturgical chant */
            {{ 9,  8,  7}, { 7, 10,  9}, {11, 10,  9}, { 8,  7,  7}}, /* Necromantia gothic cathedral arch */
            {{11, 12, 11}, { 9,  8,  7}, {10,  9,  8}, { 8,  7,  7}}  /* Varathron nocturnal swamp organ */
        };
        int hi_i = (v_u + irand(3)) % 3;
        for (b = 0; b < 4; b++) {
            int bd = pr[b];
            if (srole == 0) {
                /* SPH_MAIN (Verse, enters bar 5): brooding sparse occult organ stabs */
                p->st[b][0]  = ev_mk(ART_ACC, safe_deg(bd + 4, sub, bd));
                p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b == 3 ? 1 : 2), sub, bd));
                if (b == 3) p->st[b][14] = XX;
            } else if (srole == 1) {
                /* SPH_CH (Chorus / Outro): soaring ancient Greek organ counter-line */
                p->st[b][0]  = ev_mk(ART_ACC,  safe_deg(HEL_CH[hi_i][b][0], sub, bd));
                p->st[b][6]  = ev_mk(ART_SUST, safe_deg(HEL_CH[hi_i][b][1], sub, bd));
                p->st[b][12] = ev_mk(ART_SUST, safe_deg(HEL_CH[hi_i][b][2], sub, bd));
                if (b == 3) p->st[b][14] = XX;
            } else {
                /* SPH_BR (Bridge / Drift / Break): eerie haunted liturgical sigh */
                p->st[b][0]  = ev_mk(ART_SUST, safe_deg(bd + 7, sub, bd));
                p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 9 : 8), sub, bd));
                p->st[b][12] = (b == 3) ? XX : ev_mk(ART_SUST, safe_deg(bd + 7, sub, bd));
            }
        }
    }
}

/* Tune 4-bar intro chord progression for iconic genre architecture before syncing gtr + syn */
static void intro_tune_prog(uint8_t pr[4], int sub, uint8_t istyle)
{
    if (sub == SUB_GAZE && (istyle == 0u || istyle == 4u)) {
        /* True 2-bar monolithic MBV / post-rock chord walls synced across guitar, bass, shimmer */
        uint8_t c0 = pr[0], c1 = (pr[1] != pr[0]) ? pr[1] : pr[2];
        pr[0] = pr[1] = c0;
        pr[2] = pr[3] = c1;
    } else if (sub == SUB_CRADLE && (istyle == 0u || istyle == 3u || istyle == 4u)) {
        /* Dominant V7 bar-3 cadence resolving cleanly into tonic Verse */
        pr[3] = 4u;
    } else if (sub == SUB_COSMIC) {
        if (istyle == 0u || istyle == 4u) {
            pr[0] = 0u;
            pr[3] = (istyle == 4u) ? 4u : 1u; /* Darkspace bII or Blut Aus Nord event-horizon v°! */
        } else if (istyle == 1u) {
            pr[0] = 0u;
            if (pr[1] == 0u) pr[1] = 5u;
            if (pr[2] == pr[1]) pr[2] = 1u;
        }
    } else if (sub == SUB_HELLENIC) {
        /* Iconic Phrygian Dominant intro arcs resolving cleanly into tonic Verse */
        if (istyle == 0u)      { pr[0] = 0u; pr[1] = 3u; pr[2] = 6u; pr[3] = 1u; } /* E -> Am -> Dm -> F */
        else if (istyle == 1u) { pr[0] = 0u; pr[1] = 0u; pr[2] = 6u; pr[3] = 1u; } /* 2-bar Necromantia bass drone -> Dm -> F */
        else if (istyle == 2u) { pr[0] = 0u; pr[1] = 1u; pr[2] = 0u; pr[3] = 1u; } /* Varathron swamp stomp E-F-E-F */
        else if (istyle == 4u) { pr[0] = 0u; pr[3] = 6u; }                         /* Tribal march -> Dm cadence */
        else                   { pr[0] = 0u; pr[3] = 1u; }                         /* Gallop / Solo lead, and INTROs 7 to 12 -> bII cadence */
    } else if ((sub == SUB_RAW && istyle == 2u) || (sub == SUB_DSBM && istyle >= 2u)) {
        /* Ground ominous doom stomp, pedal or drone firmly on tonic root at bar 0 */
        pr[0] = 0u;
    }
}

/* The riff of each INTRO of INTRO_BANK: six styles for each preset, twelve for a preset that has its rows 7 to 12 */
static void gen_intro_phrase(bm_phrase_t *p, int sub, const uint8_t pr[4], uint8_t istyle)
{
    uint8_t pf = (pr[3] == 4u && (sub == SUB_CRADLE || sub == SUB_RAW))
                     ? PH_DOM_V_B4
                     : 0u;
    int b, k, dir = irand(2) ? 1 : -1;
    int var = irand(3);
    ph_clear(p, pr, pf);

    /* ---- 0. RAW (Darkthrone / Burzum / Mayhem / Bathory) ---- */
    if (sub == SUB_RAW) {
        if (istyle == 0u) {
            /* Darkthrone Mono Frost Tremolo: lone freezing upper-voice shift + venomous bar-3 b5/b2 */
            static const int8_t DT[3][6] = {{0, 2, 1, 0, 4, 2}, {0, 4, 2, 1, 0, -1}, {2, 4, 2, 0, 1, 0}};
            for (b = 0; b < 4; b++) {
                int bd = pr[b], lift = (b == 2) ? 2 : 0;
                if (b == 3) {
                    p->st[b][0]  = ev_mk(ART_TREM, bd);
                    p->st[b][4]  = ev_mk(ART_TREM, bd - 1);
                    p->st[b][8]  = EV(ART_CHROM, 6);
                    p->st[b][12] = EV(ART_CHROM, (var & 1) ? 1 : 11);
                    p->st[b][14] = XX; p->st[b][15] = XX;
                } else {
                    p->st[b][0]  = ev_mk(ART_TREM, bd + DT[var][0]);
                    p->st[b][4]  = ev_mk(ART_TREM, bd + DT[var][1] + lift);
                    p->st[b][6]  = ev_mk(ART_TREM, bd + DT[var][2] + lift);
                    p->st[b][8]  = ev_mk(ART_TREM, bd + DT[var][3]);
                    p->st[b][12] = ev_mk(ART_TREM, bd + DT[var][4]);
                    p->st[b][14] = ev_mk(ART_TREM, bd + DT[var][5]);
                }
            }
        } else if (istyle == 1u) {
            /* Burzum Hypnotic Slow Lament + Wind */
            int hi_off = (var == 0) ? 4 : (var == 1 ? 2 : 5);
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                uint8_t a_main = (b < 2) ? ART_SUST : ART_TREM;
                p->st[b][0]  = ev_mk(a_main, bd + hi_off);
                p->st[b][6]  = ev_mk(a_main, bd + hi_off + 1);
                p->st[b][8]  = ev_mk(a_main, bd + hi_off);
                p->st[b][12] = ev_mk(a_main, bd + hi_off - 2);
                if (b == 3) { p->st[b][14] = XX; p->st[b][15] = XX; }
            }
        } else if (istyle == 2u) {
            /* Mayhem Freezing Moon / Celtic Frost Slow Doom Stomp -> Dead Stop */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0] = EV(ART_CHROM, 6);
                    p->st[b][4] = EV(ART_CHROM, 1);
                    p->st[b][8] = XX; p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][4]  = XX;
                    p->st[b][6]  = ev_mk(ART_ACC, bd);
                    p->st[b][8]  = (b == 1) ? EV(ART_CHROM, 6) : ev_mk(ART_SUST, bd + (b == 2 ? 2 : 1));
                    p->st[b][12] = (b == 2) ? EV(ART_CHROM, 1) : ev_mk(ART_ACC, bd);
                    p->st[b][14] = XX;
                }
            }
        } else if (istyle == 3u) {
            /* Bathory Jagged Palm-Mute Pickup */
            int acc2 = 1 + (var & 1) * 2;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][2] = ev_mk(ART_PM, bd); p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4] = ev_mk(ART_ACC, bd + 1); p->st[b][6] = EV(ART_CHROM, 6);
                    p->st[b][8] = EV(ART_CHROM, 1); p->st[b][10] = ev_mk(ART_ACC, 0);
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    p->st[b][0] = ev_mk(ART_ACC, bd); p->st[b][2] = ev_mk(ART_PM, bd); p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4] = XX; p->st[b][6] = ev_mk(ART_ACC, bd + acc2);
                    p->st[b][8] = ev_mk(ART_PM, bd); p->st[b][9] = ev_mk(ART_PM, bd);
                    p->st[b][10] = ev_mk(ART_ACC, bd + 1); p->st[b][12] = XX;
                    p->st[b][13] = ev_mk(ART_ACC, bd); p->st[b][14] = XX;
                }
            }
        } else if (istyle == 4u) {
            /* Tritone Feedback Crawl + Distant Shriek (ART_SUST engages IF_FEEDBACK!) */
            static const int8_t FB_C[4][3] = {{0, 1, 6}, {6, 5, 1}, {0, 6, 7}, {6, 3, 1}};
            for (b = 0; b < 4; b++) {
                if (b == 3) {
                    p->st[b][0]  = EV(ART_CHROM, 6);
                    p->st[b][4]  = EV(ART_CHROM, 5);
                    p->st[b][8]  = EV(ART_CHROM, 3);
                    p->st[b][11] = EV(ART_CHROM, 1);
                    p->st[b][14] = XX; p->st[b][15] = XX;
                } else {
                    p->st[b][0]  = (b == 0) ? ev_mk(ART_SUST, pr[0]) : EV(ART_CHROM, FB_C[b][0]);
                    p->st[b][6]  = EV(ART_CHROM, FB_C[b][1]);
                    p->st[b][10] = (b == 1) ? ev_mk(ART_SUST, pr[b]) : EV(ART_CHROM, FB_C[b][2]);
                    if (b == 2) p->st[b][14] = EV(ART_CHROM, 6);
                }
            }
        } else if (istyle == 5u) {
            /* Style 5: Solo Weeping High Lead (R alone bars 0-1 -> L power-5th bed slams bar 2!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7 + (var == 2 ? 2 : 0), 6, 12);
                p->st[b][0]  = ev_mk(ART_TREM, hi);
                p->st[b][4]  = ev_mk(ART_TREM, hi + dir);
                p->st[b][6]  = ev_mk(ART_TREM, hi + 2 * dir);
                p->st[b][8]  = ev_mk(ART_TREM, hi + dir);
                p->st[b][12] = ev_mk(ART_TREM, (b == 3) ? hi - 2 : hi);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, hi - 1);
                if (b == 3) p->st[b][15] = XX;
            }
        } else if (istyle == 6u) {
            /* INTRO 7: the lead over the low fifths from the first bar: a line that falls through each bar, with a
             * breath at the end of the first */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + (var == 1 ? 2 : 4), 6, 12);
                p->st[b][0] = ev_mk(ART_TREM, hi + 2);
                p->st[b][6] = ev_mk(ART_TREM, hi + 1);
                p->st[b][8] = ev_mk(ART_TREM, hi);
                if (b == 3)
                    p->st[b][12] = ev_mk(ART_TREM, hi - 2);
                if (b == 0 || b == 3) {
                    p->st[b][14] = XX; p->st[b][15] = XX;
                } else {
                    p->st[b][14] = ev_mk(ART_TREM, hi + dir);
                }
            }
        } else if (istyle == 7u) {
            /* INTRO 8: power chords held with no drum: the bar's chord, one a step or two away, and back */
            static const int8_t AWAY[3][3] = {{2, -1, 2}, {-1, 2, -1}, {3, 2, -1}};
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0] = ev_mk(ART_ACC, bd);
                if (b == 3) {
                    p->st[b][8]  = EV(ART_CHROM, 6);
                    p->st[b][12] = EV(ART_CHROM, 1);
                    p->st[b][14] = XX; p->st[b][15] = XX;
                } else {
                    p->st[b][8]  = ev_mk(ART_SUST, bd + AWAY[var][b]);
                    p->st[b][14] = ev_mk(ART_SUST, bd);
                }
            }
        } else if (istyle == 8u) {
            /* INTRO 9: one power chord rings into feedback for two bars under the d-beat, then power chords on its kicks */
            int turn = (var == 0) ? 2 : (var == 1) ? 3 : -1;
            p->st[0][0] = ev_mk(ART_SUST, pr[0]);
            for (b = 2; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0] = ev_mk(ART_ACC, bd);
                p->st[b][3] = ev_mk(ART_ACC, bd);
                p->st[b][6] = ev_mk(ART_ACC, bd + turn);
                if (b == 3) {
                    p->st[b][8] = ev_mk(ART_SUST, bd);
                    p->st[b][14] = XX; p->st[b][15] = XX;
                } else {
                    p->st[b][8]  = ev_mk(ART_ACC, bd);
                    p->st[b][11] = ev_mk(ART_ACC, bd);
                    p->st[b][14] = ev_mk(ART_ACC, bd - 1);
                }
            }
        } else if (istyle == 9u) {
            /* INTRO 10: one guitar's slow tremolo line over a funeral toll: two notes a bar and a note beside the
             * second, falling to the last chord's root */
            static const int8_t LINE[4][2] = {{0, -2}, {-1, -3}, {0, 1}, {-2, 0}};
            int top = (var == 0) ? 4 : (var == 1) ? 2 : 5;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0] = ev_mk(ART_TREM, bd + top + LINE[b][0]);
                if (b == 3) {
                    p->st[b][8] = ev_mk(ART_TREM, bd);
                    p->st[b][14] = XX; p->st[b][15] = XX;
                } else {
                    p->st[b][8]  = ev_mk(ART_TREM, bd + top + LINE[b][1]);
                    p->st[b][12] = ev_mk(ART_TREM, bd + top + LINE[b][1] + dir);
                }
            }
        } else if (istyle == 10u) {
            /* INTRO 11: a tremolo riff that climbs the chord and steps back, after two bars of the toms and the bass */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_TREM, bd);
                p->st[b][4]  = ev_mk(ART_TREM, bd + 2);
                p->st[b][8]  = ev_mk(ART_TREM, bd + (var == 2 ? 5 : 4));
                p->st[b][12] = (b == 3) ? EV(ART_CHROM, 1) : ev_mk(ART_TREM, bd + (var == 1 ? 3 : 2));
                if (b == 3) { p->st[b][14] = XX; p->st[b][15] = XX; }
            }
        } else {
            /* INTRO 12: a pedal riff in tremolo, a note of the melody and the chord's root in turn */
            static const int8_t MEL[3][4] = {{4, 5, 4, 2}, {2, 4, 5, 4}, {4, 2, 1, 2}};
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                for (k = 0; k < 4; k++) {
                    p->st[b][4 * k]     = ev_mk(ART_TREM, bd + MEL[var][k] + (b == 2 ? dir : 0));
                    p->st[b][4 * k + 2] = ev_mk(ART_TREM, bd);
                }
                if (b == 3) { p->st[b][14] = XX; p->st[b][15] = XX; }
            }
        }
        return;
    }

    /* ---- 1. COSMIC (Space/Astral: Darkspace / Mesarthim / Mare Cognitum / Spectral Lore / Blut Aus Nord) ---- */
    if (sub == SUB_COSMIC) {
        if (istyle == 0u) {
            /* 0: Darkspace Deep-Space Void Drone (bars 0-1 silent gtr) -> Bars 2-3 Icy Tremolo Materialization */
            for (b = 2; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7, 6, 13);
                p->st[b][0]  = ev_mk(ART_TREM, hi);
                p->st[b][6]  = ev_mk(ART_TREM, hi + 2);
                p->st[b][10] = (b == 3) ? EV(ART_CHROM, 1) : ev_mk(ART_TREM, hi + 1);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, hi);
            }
        } else if (istyle == 1u) {
            /* 1: Mesarthim Crystalline Synth Bloom -> Bars 2-3 High-Octave Guitar Swell (GM_OCT_UP!) */
            for (b = 2; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_TREM, bd);
                p->st[b][4]  = ev_mk(ART_TREM, bd + 4);
                p->st[b][8]  = ev_mk(ART_TREM, bd + (b == 3 ? 7 : 6));
                p->st[b][12] = ev_mk(ART_TREM, bd + 4);
                if (b == 3) p->st[b][14] = XX;
            }
        } else if (istyle == 2u) {
            /* 2: Mare Cognitum Solitary High Astral Tremolo (R solo bars 0-1 -> L orbital bed bar 2!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7 + (b == 2 ? 2 : 0), 7, 14);
                p->st[b][0]  = ev_mk(ART_TREM, hi);
                p->st[b][4]  = ev_mk(ART_TREM, hi + 2 * dir);
                p->st[b][6]  = ev_mk(ART_TREM, hi + dir);
                p->st[b][8]  = ev_mk(ART_TREM, hi);
                p->st[b][12] = ev_mk(ART_TREM, (b == 3) ? hi + 2 : hi - 1);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, hi + 1);
            }
        } else if (istyle == 3u) {
            /* 3: Spectral Lore Cosmic Clean Guitar Void Drift (bars 0-2) -> Bar-3 Icy Tremolo Eruption! */
            static const int8_t SLA[3][8] = {
                {0, 4, 7, 9, 7, 6, 4, 2}, {0, 4, 6, 7, 9, 7, 6, 4}, {7, 6, 4, 2, 4, 6, 7, 9}
            };
            for (b = 0; b < 3; b++) {
                int bd = pr[b];
                for (k = 0; k < 8; k++)
                    p->st[b][k * 2] = ev_mk(ART_ARP, cosmic_arp_deg(bd, SLA[var][k]));
            }
            p->st[3][0]  = ev_mk(ART_TREM, pr[3] + 4);
            p->st[3][4]  = ev_mk(ART_TREM, pr[3] + 6);
            p->st[3][8]  = ev_mk(ART_TREM, pr[3] + 7);
            p->st[3][12] = ev_mk(ART_TREM, pr[3] + 9);
        } else if (istyle == 4u) {
            /* 4: Blut Aus Nord / Darkspace Interstellar Monolith Feedback Pulse (ART_SUST -> IF_FEEDBACK!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 2) {
                    p->st[b][0] = EV(ART_CHROM, 6);
                    p->st[b][8] = ev_mk(ART_SUST, bd + 4);
                } else if (b == 3) {
                    p->st[b][0] = ev_mk(ART_ACC, bd);
                    p->st[b][4] = EV(ART_CHROM, 6);
                    p->st[b][8] = EV(ART_CHROM, 1);
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    p->st[b][0] = ev_mk(ART_SUST, bd);
                    p->st[b][8] = ev_mk(ART_SUST, cosmic_arp_deg(bd, 4));
                }
            }
        } else if (istyle == 5u) {
            /* 5: Darkspace Hypersonic Pulsar Drum-Machine Count-In (mono bars 0-1 -> full stereo bar 2!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 4 + (b >= 2 ? 3 : 0), 4, 13);
                p->st[b][0]  = ev_mk(ART_TREM, hi);
                p->st[b][4]  = ev_mk(ART_TREM, hi + 2);
                p->st[b][8]  = ev_mk(ART_TREM, hi + 3);
                p->st[b][12] = (b == 3) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, hi + 1);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, hi);
            }
        } else if (istyle == 6u) {
            /* INTRO 7: one guitar's tremolo riff, the chord's root and three notes that turn over it; both guitars
             * play it from the third bar */
            static const int8_t TURN[3][3] = {{2, 1, 4}, {4, 2, 1}, {1, 4, 2}};
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_TREM, bd);
                p->st[b][6]  = ev_mk(ART_TREM, bd + TURN[var][0]);
                p->st[b][8]  = ev_mk(ART_TREM, bd + TURN[var][1]);
                p->st[b][12] = (b == 3) ? EV(ART_CHROM, 1) : ev_mk(ART_TREM, bd + TURN[var][2]);
                if (b == 3) p->st[b][14] = XX;
            }
        } else if (istyle == 7u) {
            /* INTRO 8: a machine's chug in power chords: the chord struck, muted sixteenths, a chord beside it on four */
            int beside = (var == 0) ? 1 : (var == 1) ? -1 : 2;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0] = ev_mk(ART_ACC, bd);
                p->st[b][2] = ev_mk(ART_PM, bd); p->st[b][3] = ev_mk(ART_PM, bd);
                if (b == 3) {
                    p->st[b][4] = ev_mk(ART_ACC, bd + beside);
                    p->st[b][8] = ev_mk(ART_ACC, bd);
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    p->st[b][4]  = ev_mk(ART_PM, bd);
                    p->st[b][6]  = ev_mk(ART_PM, bd); p->st[b][7] = ev_mk(ART_PM, bd);
                    p->st[b][8]  = ev_mk(ART_ACC, bd);
                    p->st[b][10] = ev_mk(ART_PM, bd); p->st[b][11] = ev_mk(ART_PM, bd);
                    p->st[b][12] = ev_mk(ART_ACC, bd + beside);
                }
            }
        } else if (istyle == 8u) {
            /* INTRO 9: a line for the two guitars in thirds: a run of four eighths up the scale, or down, its last
             * note held, and two eighths back (the INTRO of an octave up, the eleventh, has a slow line) */
            for (b = 0; b < 4; b++) {
                int hi = pr[b] + 2 + var;
                for (k = 0; k < 4; k++)
                    p->st[b][2 * k] = ev_mk(ART_TREM, hi + k * dir);
                p->st[b][12] = ev_mk(ART_TREM, hi + 2 * dir);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, hi + dir);
            }
        } else if (istyle == 9u) {
            /* INTRO 10: the lead over its bed from the first bar: three notes a bar that climb the chord, or fall */
            static const int8_t CLIMB[3][3] = {{2, 4, 7}, {0, 2, 4}, {4, 6, 7}};
            for (b = 0; b < 4; b++) {
                int lo = fold_deg(pr[b] + 7, 5, 11);
                for (k = 0; k < 3; k++)
                    p->st[b][6 * k] = ev_mk(ART_TREM, lo + CLIMB[var][dir > 0 ? k : 2 - k]);
            }
            p->st[3][14] = XX;
        } else if (istyle == 10u) {
            /* INTRO 11: both guitars an octave up on a slow line, two notes a bar and a note beside the second */
            static const int8_t SLOW[4][2] = {{4, 2}, {4, 1}, {4, 5}, {2, 0}};
            int top = (var == 0) ? 0 : (var == 1) ? 2 : -2;
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0] = ev_mk(ART_TREM, bd + top + SLOW[b][0]);
                p->st[b][8] = ev_mk(ART_TREM, bd + top + SLOW[b][1]);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, bd + top + SLOW[b][1] + dir);
            }
        } else {
            /* INTRO 12: after two bars with no guitar, both on a run of eighths up the chord */
            static const int8_t RUN[3][8] = {{0, 2, 4, 2, 0, 2, 4, 6}, {0, 4, 2, 4, 0, 4, 6, 4}, {0, 1, 2, 4, 0, 1, 2, 6}};
            for (b = 2; b < 4; b++)
                for (k = 0; k < 8; k++)
                    p->st[b][2 * k] = ev_mk(ART_TREM, pr[b] + RUN[var][k]);
            p->st[3][14] = XX;
        }
        return;
    }

    /* ---- 2. CRADLE (Symphonic: Cradle of Filth / Emperor — Harmonic Minor) ---- */
    if (sub == SUB_CRADLE) {
        int pat = (int)((pr[0] + pr[1] + pr[2]) & 1u);
        if (istyle == 2u) {
            /* Symphonic Tutti Stab Overture (100% locked to SPH_INT!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0] = ev_mk(ART_ACC, bd);
                    p->st[b][4] = ev_mk(ART_ACC, bd);
                    p->st[b][8] = ev_mk(ART_ACC, bd + 2);
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    p->st[b][0]  = ev_mk(ART_ACC, bd); p->st[b][3] = XX;
                    p->st[b][4]  = ev_mk(ART_PM, bd);  p->st[b][5] = ev_mk(ART_PM, bd);
                    p->st[b][6]  = ev_mk(ART_ACC, bd + (pat ? 2 : 0)); p->st[b][8] = XX;
                    p->st[b][10] = ev_mk(ART_ACC, bd + 2);
                    p->st[b][12] = ev_mk(ART_SUST, bd + 1);
                    p->st[b][14] = XX;
                }
            }
        } else if (istyle == 3u) {
            /* Brooding Organ Prelude bars 0-2 -> Bar-3 Ascending Guitar Swell */
            p->st[3][0]  = ev_mk(ART_TREM, pr[3]);
            p->st[3][4]  = ev_mk(ART_TREM, pr[3] + 2);
            p->st[3][8]  = ev_mk(ART_TREM, pr[3] + 3);
            p->st[3][12] = ev_mk(ART_TREM, pr[3] + 2);
            p->st[3][14] = XX; p->st[3][15] = XX;
        } else if (istyle == 4u) {
            /* Soaring Guitar + Organ Unison March (guitars slam in bars 2-3 locked to SPH_INT!) */
            for (b = 2; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ACC, bd);
                p->st[b][2]  = ev_mk(ART_PM, bd); p->st[b][3] = ev_mk(ART_PM, bd);
                p->st[b][4]  = ev_mk(ART_TREM, bd + (pat ? 4 : 2));
                p->st[b][8]  = ev_mk(ART_TREM, bd + (b == 3 ? 3 : 4));
                p->st[b][12] = ev_mk(ART_TREM, bd + 2);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, bd + 1);
            }
        } else if (istyle == 6u) {
            /* INTRO 7: an anthem for both guitars an octave up: the bar's chord struck on one, then three notes of a
             * line that climbs from the chord's fifth to its octave over two bars, and falls again (a step higher in
             * one song in three) */
            static const int8_t ANTHEM[4][3] = {{4, 5, 4}, {4, 6, 7}, {7, 6, 4}, {4, 3, 2}};
            for (b = 0; b < 4; b++) {
                p->st[b][0] = ev_mk(ART_ACC, pr[b]);
                for (k = 0; k < 3; k++)
                    p->st[b][4 + 4 * k] = ev_mk(ART_TREM, pr[b] + ANTHEM[b][k] + (var == 2 ? 1 : 0));
            }
            p->st[3][14] = XX; p->st[3][15] = XX;
        } else if (istyle == 7u) {
            /* INTRO 8: a tremolo run in eighths over the d-beat, eight notes a bar on the chord's root, third and
             * fifth and the note over the fifth, in one of three turns */
            static const int8_t RUN[3][8] = {{0, 2, 4, 2, 0, 2, 4, 5}, {0, 4, 2, 4, 0, 4, 5, 4}, {4, 2, 0, 2, 4, 5, 4, 2}};
            for (b = 0; b < 4; b++)
                for (k = 0; k < 8; k++)
                    p->st[b][2 * k] = ev_mk(ART_TREM, pr[b] + RUN[var][k]);
            p->st[3][14] = XX; p->st[3][15] = XX;
        } else if (istyle == 8u) {
            /* INTRO 9: a chug in eighths, the chord struck on one, with a chord over it and one beside it three and
             * six eighths in: muted with the rest for two bars, struck from the third, where the drums come in */
            for (b = 0; b < 4; b++) {
                const uint8_t hit = (b >= 2) ? ART_ACC : ART_PM;
                int bd = pr[b];
                for (k = 1; k < 8; k++)
                    p->st[b][2 * k] = ev_mk(ART_PM, bd);
                p->st[b][0]  = ev_mk(ART_ACC, bd);
                p->st[b][6]  = ev_mk(hit, bd + 2 + var);
                p->st[b][12] = ev_mk(hit, bd + dir);
            }
            p->st[3][14] = XX; p->st[3][15] = XX;
        } else if (istyle == 9u) {
            /* INTRO 10: the clean guitars' arpeggio, up the chord to its tenth and back; in the last bar both guitars
             * strike the chord and run up the scale from its third in tremolo */
            static const int8_t ARP[3][8] = {{0, 2, 4, 7, 9, 7, 4, 2}, {0, 4, 7, 9, 7, 4, 2, 4}, {0, 4, 7, 4, 9, 7, 4, 2}};
            for (b = 0; b < 3; b++)
                for (k = 0; k < 8; k++)
                    p->st[b][2 * k] = ev_mk(ART_ARP, pr[b] + ARP[var][k]);
            p->st[3][0] = ev_mk(ART_ACC, pr[3]);
            for (k = 2; k < 7; k++)
                p->st[3][2 * k] = ev_mk(ART_TREM, pr[3] + k);
            p->st[3][14] = XX; p->st[3][15] = XX;
        } else if (istyle == 10u) {
            /* INTRO 11: a power chord held through each bar, and on three a chord one to three steps away */
            for (b = 0; b < 4; b++) {
                p->st[b][0] = ev_mk(ART_ACC, pr[b]);
                p->st[b][8] = ev_mk(ART_SUST, pr[b] + ((b & 1) ? dir : 1 + var));
            }
            p->st[3][14] = XX; p->st[3][15] = XX;
        } else if (istyle == 11u) {
            /* INTRO 12: after two bars with no guitar, power chords on the march: the chord on one and on three, muted
             * eighths between them */
            for (b = 2; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0] = ev_mk(ART_ACC, bd);
                p->st[b][4] = ev_mk(ART_PM, bd); p->st[b][6] = ev_mk(ART_PM, bd);
                p->st[b][8] = ev_mk(ART_ACC, bd + (b == 2 ? (pat ? 2 : 1) : 0));
                p->st[b][12] = (b == 3) ? XX : ev_mk(ART_PM, bd);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_ACC, bd);
            }
        }
        return;
    }

    /* ---- 3. GAZE (Blackgaze: MBV / Slowdive / Deafheaven / Alcest — Lydian safe_deg!) ---- */
    if (sub == SUB_GAZE) {
        if (istyle == 0u) {
            /* 2-Bar MBV Monolithic Fuzz Wall + Cymbal Swell */
            p->st[0][0] = ev_mk(ART_SUST, safe_deg(pr[0], sub, pr[0]));
            if (var == 0) p->st[1][12] = ev_mk(ART_SUST, safe_deg(pr[0] + 4, sub, pr[0]));
            p->st[2][0] = ev_mk(ART_SUST, safe_deg(pr[2], sub, pr[2]));
            p->st[3][8] = ev_mk(ART_SUST, safe_deg(pr[2] + (var == 2 ? 4 : 2), sub, pr[2]));
        } else if (istyle == 1u) {
            /* Slowdive Dreamy Slow Chord Bloom (clean bars 0-2 -> warm fuzz wall bar 3!) */
            static const int8_t SA[2][6] = {{0, 2, 4, 6, 4, 2}, {0, 4, 6, 7, 6, 4}};
            for (b = 0; b < 3; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ARP, safe_deg(bd + SA[var & 1][0], sub, bd));
                p->st[b][3]  = ev_mk(ART_ARP, safe_deg(bd + SA[var & 1][1], sub, bd));
                p->st[b][6]  = ev_mk(ART_ARP, safe_deg(bd + SA[var & 1][2], sub, bd));
                p->st[b][8]  = ev_mk(ART_ARP, safe_deg(bd + SA[var & 1][3], sub, bd));
                p->st[b][11] = ev_mk(ART_ARP, safe_deg(bd + SA[var & 1][4], sub, bd));
                p->st[b][14] = ev_mk(ART_ARP, safe_deg(bd + SA[var & 1][5], sub, bd));
            }
            p->st[3][0] = ev_mk(ART_SUST, safe_deg(pr[3], sub, pr[3]));
            p->st[3][8] = ev_mk(ART_SUST, safe_deg(pr[3] + 4, sub, pr[3]));
        } else if (istyle == 2u) {
            /* Deafheaven Lone Shimmering Guitar -> Bar-2 Wall -> Bar-3 Snare Crescendo */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b < 2) {
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(bd + 4, sub, bd));
                    p->st[b][6]  = ev_mk(ART_TREM, safe_deg(bd + 6, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(bd + 4, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
                } else if (b == 2) {
                    p->st[b][0]  = ev_mk(ART_SUST, safe_deg(bd, sub, bd));
                    p->st[b][10] = ev_mk(ART_SUST, safe_deg(bd + 4, sub, bd));
                } else {
                    p->st[b][0]  = ev_mk(ART_TREM, safe_deg(bd, sub, bd));
                    p->st[b][4]  = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
                    p->st[b][8]  = ev_mk(ART_TREM, safe_deg(bd + 4, sub, bd));
                    p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + 6, sub, bd));
                }
            }
        } else if (istyle == 3u) {
            /* Hazy Chorus Swell + Wind */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ARP, safe_deg(bd, sub, bd));
                p->st[b][4]  = ev_mk(ART_ARP, safe_deg(bd + 4, sub, bd));
                p->st[b][8]  = ev_mk(ART_ARP, safe_deg(bd + 6, sub, bd));
                p->st[b][12] = ev_mk(ART_ARP, safe_deg(bd + 4, sub, bd));
            }
        } else if (istyle == 4u) {
            /* Half-Time Crashing Post-Rock Overture (2-bar walls -> bar-3 tremolo surge) */
            p->st[0][0]  = ev_mk(ART_ACC,  safe_deg(pr[0], sub, pr[0]));
            p->st[1][12] = ev_mk(ART_SUST, safe_deg(pr[0] + 2, sub, pr[0]));
            p->st[2][0]  = ev_mk(ART_ACC,  safe_deg(pr[2], sub, pr[2]));
            p->st[3][0]  = ev_mk(ART_TREM, safe_deg(pr[2], sub, pr[2]));
            p->st[3][6]  = ev_mk(ART_TREM, safe_deg(pr[2] + 2, sub, pr[2]));
            p->st[3][10] = ev_mk(ART_TREM, safe_deg(pr[2] + 4, sub, pr[2]));
            p->st[3][14] = ev_mk(ART_TREM, safe_deg(pr[2] + 6, sub, pr[2]));
        } else if (istyle == 5u) {
            /* Style 5: High Octave Tremolo Fade-In (GM_OCT_UP) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_TREM, safe_deg(bd, sub, bd));
                p->st[b][4]  = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
                p->st[b][8]  = ev_mk(ART_TREM, safe_deg(bd + 4, sub, bd));
                p->st[b][12] = ev_mk(ART_TREM, safe_deg(bd + (b == 3 ? 6 : 2), sub, bd));
            }
        } else if (istyle == 6u) {
            /* INTRO 7: a build for the wall: two chords in the first bar, four in the second and eight in each of
             * the last two, each a step of a walk away from the bar's chord, which two walks of three turn back on */
            static const int8_t WALK[3][4] = {{0, 2, 4, 2}, {0, 4, 2, 4}, {0, 1, 2, 4}};
            for (b = 0; b < 4; b++) {
                const int every = (b == 0) ? 8 : (b == 1) ? 4 : 2;
                for (k = 0; k < 16; k += every)
                    p->st[b][k] = ev_mk(ART_ACC, safe_deg(pr[b] + dir * WALK[var][(k / every) & 3], sub, pr[b]));
            }
        } else if (istyle == 7u) {
            /* INTRO 8: after two bars with no guitar, the wall struck on each beat: four chords a bar, the one on the
             * chord's octave and three under it, in one of three turns, forwards or backwards */
            static const int8_t BEATS[3][4] = {{7, 6, 4, 2}, {7, 4, 6, 4}, {7, 6, 4, 6}};
            for (b = 2; b < 4; b++)
                for (k = 0; k < 4; k++)
                    p->st[b][4 * k] = ev_mk(k ? ART_SUST : ART_ACC,
                                            safe_deg(pr[b] + BEATS[var][dir > 0 ? k : 3 - k], sub, pr[b]));
        } else if (istyle == 8u || istyle == 9u) {
            /* INTROs 9 and 10: a run of eighths in tremolo, in one of three turns, forwards or backwards, with a
             * rest for the fourth bar's last: the ninth's round the chord, the tenth's, for the two guitars in thirds,
             * round the chord's fifth */
            static const int8_t RUN[2][3][8] = {
                {{0, 2, 4, 2, 6, 4, 2, 4}, {4, 2, 0, 2, 4, 6, 4, 2}, {0, 4, 2, 4, 6, 4, 2, 0}},
                {{4, 5, 6, 5, 4, 2, 4, 5}, {4, 2, 4, 5, 6, 5, 4, 2}, {6, 5, 4, 5, 6, 7, 6, 4}}};
            for (b = 0; b < 4; b++)
                for (k = 0; k < 8; k++)
                    p->st[b][2 * k] = ev_mk(ART_TREM, safe_deg(pr[b] + RUN[istyle - 8u][var][dir > 0 ? k : 7 - k], sub, pr[b]));
            p->st[3][14] = XX;
        } else if (istyle == 10u) {
            /* INTRO 11: two chords a bar for the wall an octave up: the bar's chord, and on three a chord two to four
             * steps over it */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0] = ev_mk(ART_ACC, safe_deg(bd, sub, bd));
                p->st[b][8] = ev_mk(ART_SUST, safe_deg(bd + ((b & 1) ? 2 + var : 4), sub, bd));
            }
        } else {
            /* INTRO 12: the chord strummed in eighths, the last two of each bar on a chord one or two steps away (one
             * of them in the fourth bar, which ends on a rest) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                for (k = 0; k < 8; k++)
                    p->st[b][2 * k] = ev_mk((k & 3) ? ART_SUST : ART_ACC,
                                            safe_deg(bd + (k >= 6 ? dir * (1 + (var & 1)) : 0), sub, bd));
            }
            p->st[3][14] = XX;
        }
        return;
    }

    /* ---- 4. HELLENIC (Rotting Christ / Necromantia / Varathron / Kawir / Macabre Omen — Phrygian Dominant!) ---- */
    if (sub == SUB_HELLENIC) {
        if (istyle == 0u) {
            /* 0: Byzantine Clean Acoustic Lament (bars 0-2) -> Bar-3 Roaring Band Drop! */
            static const int8_t HIA[3][8] = {
                {0, 4, 7, 8, 9, 8, 7, 4},
                {0, 1, 2, 4, 3, 2, 1, 0},
                {0, 2, 4, 7, 8, 7, 4, 2}
            };
            for (b = 0; b < 3; b++) {
                int bd = pr[b];
                for (k = 0; k < 8; k++)
                    p->st[b][k * 2] = ev_mk(ART_ARP, safe_deg(bd + HIA[var][k], sub, bd));
            }
            p->st[3][0]  = ev_mk(ART_ACC, 1);  p->st[3][2] = ev_mk(ART_PM, 1);  p->st[3][3] = ev_mk(ART_PM, 1);
            p->st[3][4]  = ev_mk(ART_ACC, 2);  p->st[3][6] = ev_mk(ART_ACC, 1);
            p->st[3][8]  = ev_mk(ART_SUST, 0);
            p->st[3][14] = XX;
        } else if (istyle == 1u) {
            /* 1: Necromantia Lone 8-String Fuzzed Bass (bars 0-1, guitars muted -> bass reads PH_INT!) -> Bar-2 Guitar Eruption */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b < 2) {
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][4]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][6]  = ev_mk(ART_ACC, safe_deg(bd + 2, sub, bd));
                    p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b ? 3 : 1), sub, bd));
                    p->st[b][12] = ev_mk(ART_ACC, bd);
                    p->st[b][14] = ev_mk(ART_ACC, safe_deg(bd - 1, sub, bd));
                } else if (b == 2) {
                    p->st[b][0]  = ev_mk(ART_ACC, bd);  p->st[b][2] = ev_mk(ART_PM, bd);  p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4]  = ev_mk(ART_SUST, safe_deg(bd + 3, sub, bd));
                    p->st[b][8]  = ev_mk(ART_ACC, bd);
                    p->st[b][10] = ev_mk(ART_SUST, safe_deg(bd + 1, sub, bd));
                    p->st[b][14] = XX;
                } else {
                    p->st[b][0]  = ev_mk(ART_ACC, 1);
                    p->st[b][4]  = ev_mk(ART_ACC, 2);
                    p->st[b][8]  = ev_mk(ART_ACC, 1);
                    p->st[b][12] = ev_mk(ART_ACC, 0);
                    p->st[b][14] = XX;
                }
            }
        } else if (istyle == 2u) {
            /* 2: Varathron Swamp Doom Stomp -> Dead-Stop Flam */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0]  = ev_mk(ART_ACC, 1);
                    p->st[b][4]  = ev_mk(ART_ACC, 2);
                    p->st[b][8]  = ev_mk(ART_ACC, 1);
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    p->st[b][0]  = ev_mk(ART_ACC, bd);
                    p->st[b][2]  = ev_mk(ART_SUST, bd);
                    p->st[b][6]  = XX;
                    p->st[b][8]  = ev_mk(ART_ACC, safe_deg(bd + (b == 1 ? 2 : 1), sub, bd));
                    p->st[b][12] = ev_mk(ART_ACC, bd);
                    p->st[b][14] = XX;
                }
            }
        } else if (istyle == 3u) {
            /* 3: Rotting Christ Mid-Tempo Gallop March (mono L bars 0-1 -> full band bar 2!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0]  = ev_mk(ART_ACC, 1);  p->st[b][2] = ev_mk(ART_PM, 1);  p->st[b][3] = ev_mk(ART_PM, 1);
                    p->st[b][4]  = ev_mk(ART_ACC, 2);  p->st[b][6] = ev_mk(ART_ACC, 1);
                    p->st[b][8]  = ev_mk(ART_ACC, 0);
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    p->st[b][0]  = ev_mk(ART_ACC, bd);  p->st[b][2] = ev_mk(ART_PM, bd);  p->st[b][3] = ev_mk(ART_PM, bd);
                    p->st[b][4]  = ev_mk(ART_ACC, bd);  p->st[b][6] = ev_mk(ART_PM, bd);  p->st[b][7] = ev_mk(ART_PM, bd);
                    p->st[b][8]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][10] = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 3 : 2), sub, bd));
                    p->st[b][12] = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                    p->st[b][14] = ev_mk(ART_ACC, bd);
                }
            }
        } else if (istyle == 4u) {
            /* 4: Tribal Aegean Tom Ritual -> Militant Byzantine Chant Riff */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ACC, bd);
                p->st[b][4]  = ev_mk(ART_SUST, safe_deg(bd + 1, sub, bd));
                p->st[b][8]  = ev_mk(ART_ACC, safe_deg(bd + (b == 2 ? 3 : 2), sub, bd));
                p->st[b][12] = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_ACC, bd);
            }
        } else if (istyle == 5u) {
            /* 5: Occult Organ + Soaring Heroic Hellenic Solo Lead (R alone bars 0-1 -> L power bed bar 2!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7 + (var == 1 ? 2 : 0), 7, 13);
                p->st[b][0]  = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd));
                p->st[b][4]  = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
                p->st[b][6]  = ev_mk(ART_TREM, safe_deg(hi, sub, bd));
                p->st[b][8]  = ev_mk(ART_SUST, safe_deg(hi + 1, sub, bd));
                p->st[b][12] = ev_mk(ART_TREM, safe_deg((b == 3) ? 8 : hi, sub, bd));
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_TREM, safe_deg(hi - 1, sub, bd));
            }
        } else if (istyle == 6u) {
            /* INTRO 7: a pedal riff in tremolo, eighths: a chord of the melody and the bar's chord in turn. One of
             * three melodies, forwards or backwards, a step higher in the third bar; the fourth bar ends on a rest */
            static const int8_t MEL[3][4] = {{2, 1, 2, 4}, {4, 2, 1, 2}, {1, 2, 4, 2}};
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                for (k = 0; k < 4; k++) {
                    p->st[b][4 * k]     = ev_mk(ART_TREM, safe_deg(bd + MEL[var][dir > 0 ? k : 3 - k] + (b == 2), sub, bd));
                    p->st[b][4 * k + 2] = ev_mk(ART_TREM, bd);
                }
            }
            p->st[3][14] = XX;
        } else if (istyle == 7u) {
            /* INTRO 8: a chant in power chords, one on each beat: the bar's chord twice, one a step or two away, and
             * the bar's again, held; the last bar stops on its third */
            static const int8_t AWAY[3][4] = {{1, 2, 1, 1}, {1, -1, 2, 1}, {2, 1, -1, 1}};
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ACC, bd);
                p->st[b][4]  = ev_mk(ART_ACC, bd);
                p->st[b][8]  = ev_mk(ART_ACC, safe_deg(bd + AWAY[var][b], sub, bd));
                p->st[b][12] = (b == 3) ? XX : ev_mk(ART_SUST, bd);
            }
        } else if (istyle == 8u) {
            /* INTRO 9: a chug in eighths, the chord struck on one, with a chord one to three steps over it and one
             * beside it three and six eighths in: muted with the rest for two bars, struck from the third, where the
             * drums come in; the fourth bar ends on a rest */
            for (b = 0; b < 4; b++) {
                const uint8_t hit = (b >= 2) ? ART_ACC : ART_PM;
                int bd = pr[b];
                for (k = 1; k < 8; k++)
                    p->st[b][2 * k] = ev_mk(ART_PM, bd);
                p->st[b][0]  = ev_mk(ART_ACC, bd);
                p->st[b][6]  = ev_mk(hit, safe_deg(bd + 1 + var, sub, bd));
                p->st[b][12] = ev_mk(hit, safe_deg(bd + dir, sub, bd));
            }
            p->st[3][14] = XX;
        } else if (istyle == 9u) {
            /* INTRO 10: the clean guitars' arpeggio, six notes a bar, three and three and two sixteenths apart: up the
             * chord and back, or down it and back, in one of three turns */
            static const int8_t ARP[3][6] = {{0, 4, 7, 9, 7, 4}, {0, 2, 4, 7, 4, 2}, {7, 4, 2, 0, 2, 4}};
            static const uint8_t ON_STEP[6] = {0, 3, 6, 8, 11, 14};
            for (b = 0; b < 4; b++)
                for (k = 0; k < 6; k++)
                    p->st[b][ON_STEP[k]] = ev_mk(ART_ARP, safe_deg(pr[b] + ARP[var][k], sub, pr[b]));
        } else if (istyle == 10u) {
            /* INTRO 11: after two bars with no guitar, a turn of four chords a bar in tremolo, on the bar's chord and
             * the two over it, or the two under it; the last bar ends on a rest */
            static const int8_t TURN[3][4] = {{0, 1, 2, 1}, {0, 2, 1, 0}, {0, 1, 0, 2}};
            for (b = 2; b < 4; b++)
                for (k = 0; k < 4; k++)
                    p->st[b][4 * k] = ev_mk(ART_TREM, safe_deg(pr[b] + dir * TURN[var][k], sub, pr[b]));
            p->st[3][14] = XX;
        } else {
            /* INTRO 12: the bar's chord struck on one and on three, and after each a run of three eighths for the two
             * guitars in thirds: one of three turns round the chord, forwards or backwards, with a rest for the fourth
             * bar's last. A run of eighths with no chord in it, written first, was nearer one steady tone */
            static const int8_t RUN[3][6] = {{1, 2, 1, 2, 4, 2}, {2, 1, 2, 5, 4, 2}, {4, 5, 4, 1, 0, 1}};
            for (b = 0; b < 4; b++)
                for (k = 0; k < 8; k++) {
                    const int n = k - 1 - k / 4; /* the run's note in the eighth after a chord, 0 to 5 */
                    p->st[b][2 * k] = (k & 3) ? ev_mk(ART_TREM, safe_deg(pr[b] + RUN[var][dir > 0 ? n : 5 - n], sub, pr[b]))
                                              : ev_mk(ART_ACC, pr[b]);
                }
            p->st[3][14] = XX;
        }
        return;
    }
    /* ---- 5. DSBM: 0, 1 a clean arpeggio; 2 an open pedal under a melody in eighths (Lifelover's "Nackskott");
     * 3 to 5 two slow notes a bar over the chord, the lower neighbour in every other bar (Burzum's "Dunkelheit");
     * from 6, the riffs of INTROs 7 to 12 ---- */
    if (sub == SUB_DSBM) {
        static const int8_t ARP[2][8] = {{0, 4, 7, 9, 7, 4, 7, 4}, {0, 4, 7, 8, 7, 4, 9, 7}};
        const uint8_t held = (istyle == 5u) ? ART_SUST : ART_TREM;
        for (b = 0; b < 4; b++) {
            const int bd = pr[b];
            /* the nearest of DSBM's four chords under the bar's, in scale steps from it: bVI under i, i under iv, iv
             * under v, v under bVI. A riff past the sixth that strikes another chord than the bar's strikes this
             * one: a song that leans on III or on bVII sounds happy (compose_prog) */
            const int under = bd == 0 ? -2 : bd == 3 ? -3 : -1;
            if (istyle < 2u) {
                for (k = 0; k < 8; k++)
                    p->st[b][k * 2] = ev_mk(ART_ARP, bd + ARP[var & 1][k]);
            } else if (istyle == 2u) {
                dsbm_pedal_bar(p->st[b], bd, b);
            } else if (istyle < 6u) {
                p->st[b][0] = ev_mk(held, bd + 9);
                p->st[b][8] = ev_mk(held, bd + ((b & 1) ? 8 : 9));
            } else if (istyle == 6u) {
                /* INTRO 7: after two bars with no guitar, a line of four notes a bar in tremolo that falls by a step
                 * each, from two, three or four steps over the bar's chord */
                if (b >= 2)
                    for (k = 0; k < 4; k++)
                        p->st[b][4 * k] = ev_mk(ART_TREM, bd + 2 + var - k);
            } else if (istyle == 7u) {
                /* INTRO 8: a chug in eighths that rocks between the bar's chord and the chord under it, a beat on
                 * each: all muted for two bars; from the third the first stroke of each beat is struck */
                for (k = 0; k < 8; k++)
                    p->st[b][2 * k] = ev_mk((b >= 2 && !(k & 1)) ? ART_ACC : ART_PM, bd + ((k & 2) ? under : 0));
            } else if (istyle == 8u) {
                /* INTRO 9: the chord's notes in eighths for the clean guitars, falling twice a bar */
                static const int8_t DOWN[2][8] = {{11, 9, 7, 4, 9, 7, 4, 0}, {9, 7, 4, 2, 7, 4, 2, 0}};
                for (k = 0; k < 8; k++)
                    p->st[b][k * 2] = ev_mk(ART_ARP, bd + DOWN[var & 1][k]);
            } else if (istyle == 9u) {
                /* INTRO 10: the bar's chord struck and held, then the chord under it struck on three and on four. No
                 * rest: with no piano under its first two bars and the stomp's two strokes a bar, the riff's rests
                 * were a quarter of a second of silence each */
                p->st[b][0]  = ev_mk(ART_ACC, bd);
                p->st[b][2]  = ev_mk(ART_SUST, bd);
                p->st[b][8]  = ev_mk(ART_ACC, bd + under);
                p->st[b][12] = ev_mk(ART_ACC, bd + under);
            } else if (istyle == 11u) {
                /* INTRO 12: the bar's chord struck, then a run of seven eighths in tremolo, down by steps with one
                 * step back up on the way, from four steps over the chord, from six or from two; the run from two
                 * goes a step under the chord and ends on it (INTRO 11 has no guitar) */
                static const int8_t FALL[3][7] = {{4, 3, 2, 1, 2, 1, 0}, {6, 5, 4, 3, 4, 3, 2}, {2, 1, 0, 1, 0, -1, 0}};
                p->st[b][0] = ev_mk(ART_ACC, bd);
                for (k = 1; k < 8; k++)
                    p->st[b][2 * k] = ev_mk(ART_TREM, bd + FALL[var][k - 1]);
            }
        }
        if (istyle == 6u || istyle == 7u || istyle == 11u)
            p->st[3][14] = XX; /* the seventh, the eighth and the twelfth end on a rest: a breath before the VERSE */
    }
}

/* Procedural Intro Synth / Pipe Organ / Choir Counterpart, for the presets whose intros have a synth line */
static void gen_intro_syn_phrase(bm_phrase_t *p, int sub, const uint8_t pr[4], uint8_t istyle)
{
    uint8_t pf = (pr[3] == 4u && sub == SUB_CRADLE) ? PH_DOM_V_B4 : 0u;
    int b, s, dir = irand(2) ? 1 : -1;
    int var = irand(4);
    ph_clear(p, pr, pf);

    /* ---- CRADLE: INTROs 1 to 6 (Iconic Symphonic Pipe Organ Overtures), and the lines of INTROs 7, 11 and 12 (the
     * keys of the eighth, the ninth and the tenth hold the chord) ---- */
    if (sub == SUB_CRADLE) {
        int pat = (int)((pr[0] + pr[1] + pr[2]) & 1u);
        if (istyle == 0u) {
            /* Solo Cathedral Pipe Organ Toccata (baroque 8ths -> bar-3 V7 trill!) */
            static const int8_t TOC_I[4][8] = {
                {0, 2, 4, 7, 6, 7, 4, 2}, {7, 6, 7, 4, 5, 4, 2, 0},
                {4, 2, 0, 2, 4, 6, 7, 4}, {2, 4, 7, 6, 4, 5, 4, 2}
            };
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0]  = ev_mk(ART_ACC, 7); p->st[b][2]  = ev_mk(ART_ARP, 6);
                    p->st[b][4]  = ev_mk(ART_ARP, 7); p->st[b][6]  = ev_mk(ART_ARP, 6);
                    p->st[b][8]  = ev_mk(ART_ACC, 7); p->st[b][10] = ev_mk(ART_ARP, 4);
                    p->st[b][12] = ev_mk(ART_ARP, 6); p->st[b][14] = XX;
                } else {
                    for (s = 0; s < 8; s++) {
                        int d = fold_deg(bd + 4 + TOC_I[var][s] * (s == 0 ? 1 : dir), 2, 12);
                        p->st[b][s * 2] = ev_mk((s == 0 || s == 4) ? ART_ACC : ART_ARP, d);
                    }
                }
            }
        } else if (istyle == 1u) {
            /* Emperor Bass-Drone + Organ Majesty (stately regal cantus firmus) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7, 6, 13);
                p->st[b][0]  = ev_mk(ART_ACC, hi);
                p->st[b][6]  = ev_mk(ART_ARP, hi - 1);
                p->st[b][8]  = ev_mk(ART_ACC, (b == 3) ? 6 : hi + (b == 2 ? 1 : -2));
                p->st[b][12] = (b == 3) ? ev_mk(ART_ACC, 7) : ev_mk(ART_ARP, hi - 1);
                if (b == 3) p->st[b][14] = XX;
            }
        } else if (istyle == 2u) {
            /* Symphonic Tutti Stab Overture (100% locked to guitar PH_INT!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                if (b == 3) {
                    p->st[b][0] = ev_mk(ART_ACC, bd + 7);
                    p->st[b][4] = ev_mk(ART_ACC, bd + 7);
                    p->st[b][8] = ev_mk(ART_ACC, bd + 9);
                    p->st[b][12] = XX; p->st[b][14] = XX;
                } else {
                    p->st[b][0]  = ev_mk(ART_ACC, bd + 7); p->st[b][3] = XX;
                    p->st[b][6]  = ev_mk(ART_ACC, bd + 7 + (pat ? 2 : 0)); p->st[b][8] = XX;
                    p->st[b][10] = ev_mk(ART_ACC, bd + 9);
                    p->st[b][12] = ev_mk(ART_ARP, bd + 8);
                    p->st[b][14] = XX;
                }
            }
        } else if (istyle == 3u) {
            /* Brooding Organ Minor Prelude (staccato Gothic arpeggio) */
            static const int8_t PR[2][8] = {{0, 2, 4, 6, 7, 6, 4, 2}, {0, 4, 6, 7, 6, 4, 2, 1}};
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                for (s = 0; s < 8; s++)
                    p->st[b][s * 2] = (b == 3 && s >= 7) ? XX : ev_mk(ART_ARP, fold_deg(bd + PR[var & 1][s], 0, 10));
            }
        } else if (istyle == 4u) {
            /* Soaring Guitar + Organ Unison March (bars 0-1 organ solo -> bars 2-3 guitar unison!) */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ACC, bd + 7);
                p->st[b][4]  = ev_mk(ART_ARP, bd + 7 + (pat ? 4 : 2));
                p->st[b][8]  = ev_mk(ART_ACC, bd + 7 + (b == 3 ? 3 : 4));
                p->st[b][12] = ev_mk(ART_ARP, bd + 9);
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_ARP, bd + 8);
            }
        } else if (istyle == 5u) {
            /* Style 5: Ominous Timpani/Bell Cathedral Swell */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ACC, fold_deg(bd + (b >= 2 ? 7 : 4), 3, 11));
                p->st[b][8]  = ev_mk(ART_ARP, fold_deg(bd + (b == 3 ? 6 : 5), 3, 11));
                p->st[b][14] = (b == 3) ? XX : ev_mk(ART_ARP, fold_deg(bd + 4, 3, 11));
            }
        } else if (istyle == 6u) {
            /* INTRO 7: two long notes a bar over the guitars' anthem: the chord's octave and the third over it, in turn */
            for (b = 0; b < 4; b++) {
                int hi = fold_deg(pr[b] + 7, 6, 12);
                p->st[b][0] = ev_mk(ART_ACC, hi + ((b & 1) ? 2 : 0));
                p->st[b][8] = ev_mk(ART_ARP, hi + ((b & 1) ? 0 : 2));
            }
            p->st[3][14] = XX;
        } else if (istyle == 10u) {
            /* INTRO 11: a slow line over the held chords, two notes a bar that fall by a step from the chord's octave
             * or from the third over it */
            for (b = 0; b < 4; b++) {
                int hi = fold_deg(pr[b] + 7 + ((b & 1) ? 0 : 2), 6, 12);
                p->st[b][0] = ev_mk(ART_ACC, hi);
                p->st[b][8] = ev_mk(ART_ARP, hi - 1);
            }
            p->st[3][14] = XX;
        } else if (istyle == 11u) {
            /* INTRO 12: a fanfare over the toms' march: the chord's fifth in a dotted figure, a step or two away on
             * three, and back */
            for (b = 0; b < 4; b++) {
                int hi = fold_deg(pr[b] + 4, 4, 10);
                p->st[b][0]  = ev_mk(ART_ACC, hi);
                p->st[b][3]  = ev_mk(ART_ARP, hi);
                p->st[b][4]  = ev_mk(ART_ACC, hi);
                p->st[b][8]  = ev_mk(ART_ACC, hi + dir * (1 + (var & 1)));
                p->st[b][12] = (b == 3) ? XX : ev_mk(ART_ARP, hi);
            }
        }
        return;
    }

    /* ---- COSMIC (INTROs 1, 2, 5 and 6: Darkspace void beacons / Mesarthim crystalline bloom / Pulsar seq;
     * and INTROs 9, 11 and 12. The others' keys hold the chord, or are silent) ---- */
    if (sub == SUB_COSMIC) {
        if (istyle == 0u) {
            /* Darkspace sparse deep-space beacons (bars 0-1) -> rising nebula cry (bars 2-3) */
            p->st[0][0]  = ev_mk(ART_SUST, 7);
            p->st[1][8]  = ev_mk(ART_SUST, 6);
            p->st[2][0]  = ev_mk(ART_SUST, 7); p->st[2][8]  = ev_mk(ART_SUST, 9);
            p->st[3][0]  = ev_mk(ART_SUST, 11); p->st[3][8] = ev_mk(ART_SUST, 12);
            p->st[3][14] = XX;
        } else if (istyle == 1u) {
            /* Mesarthim Iconic 4-Bar Sparkling Crystalline Star-Arpeggio Bloom! */
            static const int8_t MS_I[2][8] = {
                {0, 4, 7, 9, 7, 6, 4, 2}, {0, 2, 4, 7, 9, 7, 6, 4}
            };
            for (b = 0; b < 4; b++) {
                int bd = pr[b], lift = (b >= 2) ? 2 : 0;
                for (s = 0; s < 8; s++) {
                    if (b == 3 && s == 7)
                        p->st[b][s * 2] = XX;
                    else
                        p->st[b][s * 2] = ev_mk((s == 0 || s == 4) ? ART_ACC : ART_ARP,
                                                fold_deg(cosmic_arp_deg(bd, MS_I[var & 1][s]) + lift, 4, 15));
                }
            }
        } else if (istyle == 4u) {
            /* Blut Aus Nord Interstellar Monolith alien stratosphere shimmer */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                int hi = fold_deg(bd + 7, 7, 14);
                p->st[b][0] = (b == 2) ? EV(ART_CHROM, 6) : ev_mk(ART_SUST, hi);
                p->st[b][8] = (b == 3) ? XX : ev_mk(ART_SUST, hi + 2);
            }
        } else if (istyle == 5u) {
            /* Darkspace Hypersonic Pulsar Mechanical 8th-Note Sci-Fi Sequence */
            static const int8_t PS[8] = {0, 4, 7, 4, 6, 4, 2, 4};
            for (b = 0; b < 4; b++) {
                int bd = pr[b], lift = (b >= 2) ? 2 : 0;
                for (s = 0; s < 8; s++)
                    p->st[b][s * 2] = (b == 3 && s >= 7) ? XX
                                    : ev_mk((s == 0 || s == 4) ? ART_ACC : ART_ARP,
                                            fold_deg(cosmic_arp_deg(bd, PS[s]) + lift, 4, 14));
            }
        } else if (istyle == 8u) {
            /* INTRO 9: one held note a bar, the chord's fifth and its third in turn */
            for (b = 0; b < 4; b++)
                p->st[b][0] = ev_mk(ART_SUST, fold_deg(pr[b] + ((b & 1) ? 2 : 4), 7, 13));
            p->st[3][14] = XX;
        } else if (istyle == 10u) {
            /* INTRO 11: a line of three notes a bar, from the chord's octave up by steps, or down */
            for (b = 0; b < 4; b++) {
                int hi = fold_deg(pr[b] + 7 + (var & 1) * 2, 7, 13);
                p->st[b][0]  = ev_mk(ART_ACC, hi);
                p->st[b][6]  = ev_mk(ART_SUST, hi + dir);
                p->st[b][12] = (b == 3) ? XX : ev_mk(ART_SUST, hi + 2 * dir);
            }
        } else if (istyle == 11u) {
            /* INTRO 12: a sequencer's bar of six notes, three sixteenths and three and two apart, twice; a third
             * higher from the third bar, where the guitars come in */
            static const int8_t SEQ[4][6] = {{0, 4, 7, 0, 4, 9}, {0, 7, 4, 0, 7, 9}, {7, 4, 0, 7, 4, 2}, {0, 4, 9, 7, 4, 7}};
            static const uint8_t ON_STEP[6] = {0, 3, 6, 8, 11, 14};
            for (b = 0; b < 4; b++)
                for (s = 0; s < 6; s++)
                    p->st[b][ON_STEP[s]] = (b == 3 && s == 5) ? XX
                                    : ev_mk((s == 0 || s == 3) ? ART_ACC : ART_ARP,
                                            fold_deg(pr[b] + SEQ[var][s] + (b >= 2 ? 2 : 0), 4, 14));
        }
        return;
    }

    /* ---- GAZE (Style 3: floating Lydian shimmer melody over wind & chorus swell) ---- */
    if (sub == SUB_GAZE && istyle == 3u) {
        for (b = 0; b < 4; b++) {
            int bd = pr[b];
            int hi = safe_deg(fold_deg(bd + 7, 7, 13), sub, bd);
            p->st[b][0]  = ev_mk(ART_ARP, hi);
            p->st[b][6]  = ev_mk(ART_ARP, safe_deg(hi + 2, sub, bd));
            p->st[b][10] = ev_mk(ART_ARP, safe_deg(hi + 1, sub, bd));
            if (b == 3) p->st[b][14] = XX;
        }
        return;
    }

    /* ---- HELLENIC: Occult Athens Cathedral Organ Counterparts for Intros 0, 1, 2, 4, 5 (as istyle counts them: the
     * first, the second, the third, the fifth and the sixth), and the line of the seventh; the keys of the other five
     * past the sixth hold the chord ---- */
    if (sub == SUB_HELLENIC) {
        if (istyle == 1u) {
            /* Necromantia eerie gothic church-organ melody floating over lone 8-string fuzzed bass! */
            static const int8_t NEC[4][3] = {{7, 8, 9}, {9, 8, 7}, {10, 9, 8}, {8, 7, 7}};
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ACC,  safe_deg(NEC[b][0], sub, bd));
                p->st[b][6]  = ev_mk(ART_SUST, safe_deg(NEC[b][1], sub, bd));
                p->st[b][12] = ev_mk(ART_SUST, safe_deg(NEC[b][2], sub, bd));
                if (b == 3) p->st[b][14] = XX;
            }
        } else if (istyle == 2u) {
            /* Varathron swamp doom organ stabs locked to heavy guitar slams */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_ACC, safe_deg(bd + 4, sub, bd));
                p->st[b][8]  = ev_mk(ART_ACC, safe_deg(bd + (b == 3 ? 1 : 5), sub, bd));
                if (b == 3) p->st[b][12] = XX;
            }
        } else if (istyle == 5u) {
            /* Occult cathedral overture supporting the solo R Hellenic lead */
            for (b = 0; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_SUST, safe_deg(bd + 4, sub, bd));
                p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b == 2 ? 5 : 2), sub, bd));
                if (b == 3) p->st[b][14] = XX;
            }
        } else if (istyle == 6u) {
            /* INTRO 7: a slow line over the guitars' pedal riff, two notes a bar that fall by a step from the chord's
             * tenth, or from its ninth in the second bar and the fourth, which ends on a rest */
            for (b = 0; b < 4; b++) {
                int bd = pr[b], hi = bd + ((b & 1) ? 8 : 9);
                p->st[b][0] = ev_mk(ART_ACC, safe_deg(hi, sub, bd));
                p->st[b][8] = ev_mk(ART_SUST, safe_deg(hi - 1, sub, bd));
            }
            p->st[3][14] = XX;
        } else if (istyle == 0u || istyle == 4u) {
            /* Solemn Byzantine cathedral organ veil entering gently on bars 1-3 */
            p->st[0][0] = XX;
            for (b = 1; b < 4; b++) {
                int bd = pr[b];
                p->st[b][0]  = ev_mk(ART_SUST, safe_deg(bd + 7, sub, bd));
                p->st[b][8]  = ev_mk(ART_SUST, safe_deg(bd + (b == 3 ? 8 : 9), sub, bd));
                if (b == 3) p->st[b][14] = XX;
            }
        }
    }
}

/* Chord-aware, seed-varied pass-2 bar-8 turnaround generator (100% locked to bar_deg[3]!) */
static void gen_alt4(bm_ev_t out[16], int sub, uint8_t b3_deg, int is_chorus, int style)
{
    int s, bd = (int)b3_deg;
    int hi = fold_deg(bd + (is_chorus ? 7 : 4), is_chorus ? 7 : 4, is_chorus ? 14 : 11);
    for (s = 0; s < 16; s++)
        out[s] = __;

    if (sub == SUB_COSMIC) {
        int st = style % 3;
        if (is_chorus) {
            /* Supernova bar-8 high-altitude crest */
            out[0]  = ev_mk(ART_TREM, hi);
            out[4]  = ev_mk(ART_TREM, hi + 2);
            out[8]  = ev_mk(ART_TREM, hi + 4);
            out[12] = (st == 0) ? EV(ART_CHROM, 6) : ev_mk(ART_TREM, hi + 2);
            out[14] = ev_mk(ART_TREM, hi + 1);
        } else if (st == 0) {
            /* Event-horizon alien #4 -> b2 turnaround */
            out[0]  = ev_mk(ART_TREM, hi + 2);
            out[4]  = ev_mk(ART_TREM, hi);
            out[8]  = EV(ART_CHROM, 6);
            out[12] = EV(ART_CHROM, 1);
            out[14] = XX;
        } else {
            /* Mare Cognitum dizzying upward spiral */
            out[0]  = ev_mk(ART_TREM, hi);
            out[4]  = ev_mk(ART_TREM, hi + 2);
            out[6]  = ev_mk(ART_TREM, hi + 3);
            out[8]  = ev_mk(ART_TREM, hi + 4);
            out[12] = ev_mk(ART_TREM, hi + 2);
            out[14] = ev_mk(ART_TREM, hi);
        }
        return;
    }
    if (sub == SUB_HELLENIC) {
        int st = style % 3;
        if (st == 0) {
            /* Heroic Byzantine Hijaz descending turnaround (A -> G# -> F -> E) */
            int top = is_chorus ? 10 : 3;
            out[0]  = ev_mk(ART_ACC,  safe_deg(top, sub, bd));
            out[4]  = ev_mk(ART_ACC,  safe_deg(top - 1, sub, bd));
            out[8]  = ev_mk(ART_ACC,  safe_deg(top - 2, sub, bd));
            out[12] = ev_mk(ART_SUST, safe_deg(top - 3, sub, bd));
            out[14] = XX;
        } else if (st == 1) {
            /* Heavy-metal gallop into exotic augmented-2nd stab (b2 -> 3 -> b2 -> 1) */
            out[0]  = ev_mk(ART_ACC, bd);  out[1] = ev_mk(ART_PM, bd);  out[2] = ev_mk(ART_PM, bd);
            out[3]  = ev_mk(ART_ACC, bd);
            out[4]  = ev_mk(ART_ACC, 1);
            out[6]  = ev_mk(ART_ACC, safe_deg(2, sub, bd));
            out[8]  = ev_mk(ART_ACC, 1);
            out[12] = ev_mk(ART_ACC, 0);
            out[14] = XX;
        } else {
            /* Tribal-stomp accented cadence with dramatic breath */
            out[0]  = ev_mk(ART_ACC, bd);
            out[4]  = ev_mk(ART_ACC, safe_deg(bd + 1, sub, bd));
            out[8]  = ev_mk(ART_ACC, bd);
            out[12] = XX; out[14] = XX;
        }
    } else if (sub == SUB_RAW) {
        int st = style % 3;
        if (st == 0 && !is_chorus) {
            out[0] = ev_mk(ART_TREM, bd); out[4] = EV(ART_CHROM, 6);
            out[8] = EV(ART_CHROM, 3); out[10] = EV(ART_CHROM, 1);
            out[12] = XX; out[14] = XX;
        } else if (st == 1) {
            out[0] = ev_mk(ART_TREM, hi + 2); out[2] = ev_mk(ART_TREM, hi + 1);
            out[4] = ev_mk(ART_TREM, hi); out[6] = ev_mk(ART_TREM, hi - 1);
            out[8] = EV(ART_CHROM, 6); out[12] = EV(ART_CHROM, 11); out[14] = XX;
        } else {
            out[0] = ev_mk(ART_TREM, hi); out[4] = ev_mk(ART_TREM, hi - 1);
            out[8] = ev_mk(ART_TREM, hi - 2); out[12] = EV(ART_CHROM, 1); out[14] = EV(ART_CHROM, 11);
        }
    } else if (sub == SUB_CRADLE) {
        int st = style % 3;
        if (is_chorus) {
            out[0] = ev_mk(ART_ACC, bd); out[4] = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
            out[8] = ev_mk(ART_ACC, safe_deg((bd == 4) ? 6 : bd + 4, sub, bd));
            out[12] = ev_mk(ART_TREM, safe_deg(bd + 2, sub, bd));
        } else if (st == 0) {
            out[0] = ev_mk(ART_TREM, safe_deg(hi, sub, bd)); out[2] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
            out[4] = ev_mk(ART_TREM, safe_deg(hi + 2, sub, bd)); out[6] = ev_mk(ART_TREM, safe_deg(hi + 1, sub, bd));
            out[8] = ev_mk(ART_TREM, safe_deg(bd == 4 ? 6 : hi, sub, bd));
            out[12] = ev_mk(ART_TREM, safe_deg(bd == 4 ? 7 : hi - 1, sub, bd));
            out[14] = ev_mk(ART_TREM, safe_deg(bd == 4 ? 6 : hi - 2, sub, bd));
        } else {
            out[0] = ev_mk(ART_ACC, bd); out[4] = ev_mk(ART_ACC, safe_deg(bd + 2, sub, bd));
            out[8] = ev_mk(ART_ACC, safe_deg(bd == 4 ? 6 : bd + 4, sub, bd));
            out[12] = XX; out[14] = XX;
        }
    } else if (sub == SUB_GAZE) {
        int st = style % 3;
        int gh = safe_deg(hi, sub, bd);
        if (st == 0) {
            out[0] = ev_mk(ART_TREM, gh); out[4] = ev_mk(ART_TREM, safe_deg(gh + 2, sub, bd));
            out[8] = ev_mk(ART_TREM, safe_deg(gh + 4, sub, bd)); out[12] = ev_mk(ART_TREM, safe_deg(gh + 2, sub, bd));
        } else if (st == 1) {
            out[0] = ev_mk(ART_TREM, safe_deg(gh + 2, sub, bd)); out[6] = ev_mk(ART_TREM, gh);
            out[8] = ev_mk(ART_TREM, safe_deg(gh + 1, sub, bd)); out[12] = ev_mk(ART_TREM, safe_deg(gh + 2, sub, bd));
        } else {
            out[0] = ev_mk(ART_SUST, safe_deg(bd, sub, bd));
            out[8] = ev_mk(ART_TREM, safe_deg(gh, sub, bd));
            out[12] = ev_mk(ART_TREM, safe_deg(gh + 2, sub, bd));
        }
    } else {
        int st = style % 3;
        if (st == 0) {
            out[0] = ev_mk(ART_TREM, hi); out[4] = ev_mk(ART_TREM, hi + 2);
            out[8] = ev_mk(ART_TREM, hi + 1); out[12] = ev_mk(ART_TREM, hi - 1);
            out[14] = ev_mk(ART_TREM, hi);
        } else if (st == 1) {
            out[0] = ev_mk(ART_TREM, hi + 2); out[6] = ev_mk(ART_TREM, hi);
            out[8] = ev_mk(ART_TREM, hi - 2); out[12] = ev_mk(ART_TREM, hi - 1);
        } else {
            out[0] = ev_mk(ART_TREM, bd); out[4] = ev_mk(ART_TREM, bd + 4);
            out[8] = ev_mk(ART_TREM, bd + 7); out[12] = ev_mk(ART_TREM, bd + 5);
        }
    }
}

/* Two numbers pass unread. A band drew a beat for its VERSE and one for its CHORUS here before each arrangement
 * named its own, and what is drawn after them stays as it was: a song's riffs, chords and order, and where the
 * fills and the cries fall after a preset passage begins.
 * shortcut: two numbers are drawn for nothing, take them out with a change that may move every song's writing */
static void keep_draw_sequence(void)
{
    (void)rnd();
    (void)rnd();
}

/* Compose a brand-new, complete, genuinely distinct Black Metal album track for subgenre `sub` */
static void song_compose(int sub)
{
    static const uint8_t SUB_FORMS[EN_NSUBGENRES][2] = {
        {2, 0}, {4, 1}, {0, 1}, {1, 0}, {3, 0}, {5, 1},
    };
    uint8_t pint[4], pv1[4], pv2[4], pbr[4], pch[4], pbl[4], pbk[4], pdr[4], pout[4];
    int fi, i, swap;

    song_sub = (uint8_t)sub;
    kept.on = 0u; /* a whole song is written: nothing older waits to go into it */

    /* 1. Pick dramatic 12-section album arc — ALWAYS begins with a real 4-bar SEC_INTRO, one of the preset's (INTRO_N) */
    fi = SUB_FORMS[sub][irand(2)];
    song.intro_style = (uint8_t)irand(EN_NINTROS);
    /* chosen, or with a number past the twelve (EN_INTRO_OF_SIX) counted round six; the riffs, chords and order stay the song's */
    if (ARR_PICK(SEC_INTRO))
        song.intro_style = (uint8_t)(ARR_PICK(SEC_INTRO) > EN_NINTROS ? song.intro_style % EN_NINTROS_FIRST : ARR_PICK(SEC_INTRO) - 1);
    { /* an arrangement for each kind of section, from the state of the draws with no number drawn: the song's
       * riffs, chords and order are what they were before a song drew any */
        uint32_t mixed = rng;
        for (i = 0; i < SEC_BUILDUP; i++) {
            mixed = (mixed ^ mixed >> 15) * 2654435761u;
            song.arr[i] = (uint8_t)((mixed >> 16) % ARR_MAX);
        }
    }
    swap = chaos_f > 0.40f && irand(2);
    if (!form_kept) { /* a kept order makes the same draws, so the riffs do not depend on it */
        for (i = 0; i < SONG_FORM_LEN; i++)
            song.form[i] = FORM_BANK[fi][i];
        song.form[0] = SEC_INTRO;
        if (swap) {
            song.form[6] = FORM_BANK[fi][7];
            song.form[7] = FORM_BANK[fi][6];
        }
    }

    /* 2. Where a song drew its two beats */
    keep_draw_sequence();

    /* 3. Functional harmonic progressions & archetype pairing */
    compose_prog(pint, sub, 0);
    compose_prog(pv1, sub, 0);
    if (pv1[0] == pint[0] && pv1[1] == pint[1] && pv1[2] == pint[2])
        compose_prog(pv1, sub, 0);
    compose_prog_v2(pv2, pv1, sub);
    compose_prog(pbr, sub, 1);
    compose_prog(pch, sub, 2);
    compose_prog(pbl, sub, 3);
    compose_prog(pbk, sub, 4);
    compose_prog(pdr, sub, 5);
    for (i = 0; i < 4; i++)
        pout[i] = (i == 3) ? 0u : pch[i];
    song.arch_v1 = (uint8_t)irand(6);
    song.arch_v2 = (uint8_t)((song.arch_v1 + 1 + irand(4)) % 6);
    song.arch_ch = (uint8_t)irand(6);
    song.harm_mode = (uint8_t)irand(2);
    song.arp_pat_id = (uint8_t)irand(6);

    /* 5. Generate all 9 cohesive multi-bar guitar phrases (incl. the INTRO's + escalated role-7 V2!) */
    intro_tune_prog(pint, sub, intro_of(sub));
    gen_intro_phrase(&song.gtr[PH_INT], sub, pint, intro_of(sub));
    gen_gtr_phrase(&song.gtr[PH_V1],  sub, pv1,  song.arch_v1, 0);
    gen_gtr_phrase(&song.gtr[PH_V2],  sub, pv2,  song.arch_v2, 7);
    gen_gtr_phrase(&song.gtr[PH_BR],  sub, pbr,  irand(4),     1);
    gen_gtr_phrase(&song.gtr[PH_CH],  sub, pch,  song.arch_ch, 2);
    gen_gtr_phrase(&song.gtr[PH_BL],  sub, pbl,  irand(6),     3);
    gen_gtr_phrase(&song.gtr[PH_BK],  sub, pbk,  irand(4),     4);
    gen_gtr_phrase(&song.gtr[PH_DR],  sub, pdr,  irand(4),     5);
    gen_gtr_phrase(&song.gtr[PH_OUT], sub, pout, song.arch_ch, 6);

    /* 6. Generate 4 matching Synth / Organ / Choir / Ballad counterpoint phrases (incl. dedicated INTRO!) */
    gen_intro_syn_phrase(&song.syn[SPH_INT], sub, pint, intro_of(sub));
    gen_syn_phrase(&song.syn[SPH_MAIN], sub, pv1, 0, song.arch_v1);
    gen_syn_phrase(&song.syn[SPH_CH],   sub, pch, 1, song.arch_ch);
    gen_syn_phrase(&song.syn[SPH_BR],   sub, pdr, 2, song.arch_v2);

    /* 7. Generate chord-locked pass-2 bar-8 turnarounds (distinct for Verse vs Chorus!) */
    gen_alt4(song.alt4[0], sub, pv2[3], 0, irand(4));
    gen_alt4(song.alt4[1], sub, pch[3], 1, irand(4));
}

/* Evolve song on Movement II+ cycle wrap according to Chaos */
static void song_evolve(int sub)
{
    if (chaos_f > 0.65f) {
        song_compose(sub);
    } else if (chaos_f > 0.25f) {
        uint8_t pv2[4], pbr[4], pch[4], pbl[4], pout[4];
        int i;
        compose_prog_v2(pv2, song.gtr[PH_V1].bar_deg, sub);
        compose_prog(pbr, sub, 1);
        compose_prog(pch, sub, 2);
        compose_prog(pbl, sub, 3);
        for (i = 0; i < 4; i++)
            pout[i] = (i == 3) ? 0u : pch[i];

        song.arch_v2 = (uint8_t)((song.arch_v2 + 1u + (uint8_t)irand(4)) % 6u);
        song.arch_ch = (uint8_t)((song.arch_ch + 1u + (uint8_t)irand(4)) % 6u);
        song.harm_mode ^= 1u;
        song.arp_pat_id = (uint8_t)((song.arp_pat_id + 1u + (uint8_t)irand(4)) % 6u);

        gen_gtr_phrase(&song.gtr[PH_V2],  sub, pv2,  song.arch_v2, 7);
        gen_gtr_phrase(&song.gtr[PH_BR],  sub, pbr,  irand(4),     1);
        gen_gtr_phrase(&song.gtr[PH_CH],  sub, pch,  song.arch_ch, 2);
        gen_gtr_phrase(&song.gtr[PH_BL],  sub, pbl,  irand(6),     3);
        gen_gtr_phrase(&song.gtr[PH_OUT], sub, pout, song.arch_ch, 6);
        gen_syn_phrase(&song.syn[SPH_CH], sub, pch,  1, song.arch_ch);
        gen_syn_phrase(&song.syn[SPH_BR], sub, pbr,  2, song.arch_v2);
        gen_alt4(song.alt4[0], sub, pv2[3], 0, irand(4));
        gen_alt4(song.alt4[1], sub, pch[3], 1, irand(4));
    } else {
        uint8_t pbk[4], pbr[4];
        compose_prog(pbk, sub, 4);
        compose_prog(pbr, sub, 1);
        gen_gtr_phrase(&song.gtr[PH_BK], sub, pbk, irand(4), 4);
        gen_gtr_phrase(&song.gtr[PH_BR], sub, pbr, irand(4), 1);
        gen_syn_phrase(&song.syn[SPH_BR], sub, pbr, 2, irand(6));
        gen_alt4(song.alt4[0], sub, song.gtr[PH_V2].bar_deg[3], 0, irand(4));
        gen_alt4(song.alt4[1], sub, song.gtr[PH_CH].bar_deg[3], 1, irand(4));
    }
}

/* ------------------------------------------- dual L/R filthy 4x12 guitars --- */
#define GTR_NSTR 3
#define ARP_DRIVE 12.0f  /* the recorded clean guitar: how far its quietest sound is turned up, */
#define ARP_SQUASH 18.0f /* how much less its loudest is, */
#define ARP_LEVEL 1.7f  /* and its level out: as loud alone in DSBM's INTRO as the arpeggio it replaced; */
#define ARP_UNDER 0.50f /* in Cosmic the arpeggio is lower in the song, as its was. Hellenic's was too, and with less
                         * reverb and echo than DSBM's: it read as a synth, and is now as DSBM has it */
#define CHOR_N 1024u /* 23.2 ms stereo BBD chorus in .pool (8 KB) */
#define CHOR_M (CHOR_N - 1u)
static float chor_buf[2][CHOR_N] EN_POOL;
static uint32_t chor_w;
static float chor_lfo;

#define CABR_N 512u  /* 11.6 ms cab-air floor-bounce early reflection comb in .pool (4 KB) */
#define CABR_M (CABR_N - 1u)
static float cabr_buf[2][CABR_N] EN_POOL;
static uint32_t cabr_w;

typedef struct {
    float ph[GTR_NSTR], inc[GTR_NSTR], str_g[GTR_NSTR];
    float str_env[GTR_NSTR];
    int32_t str_wait[GTR_NSTR];
    /* the clean arpeggio is a recorded guitar: where each string is in its recorded note (in 65536ths of a frame),
     * the string's last sample, what still falls away of the notes the strings left, the note each string is set
     * to and the recorded note it reads */
    uint32_t pos[GTR_NSTR];
    float last[GTR_NSTR], tail;
    uint8_t note[GTR_NSTR], rec[GTR_NSTR];
    uint32_t line_at[GTR_NSTR]; /* a guitar on one line (gtr_line()): where each string is in its recorded note; 0: picked */
    float pick_env, pick_dec;
    float bright_env, bright_dec;
    float pick_pitch;
    float str_lp, pick_noise, pick_lp, pick_hp;
    float hp_s, post_hp, sag_env, drift_ph;
    float scoop_s0, scoop_s1, scoop_c[4]; /* 560 Hz boxy-synth scoop */
    float mid_s0, mid_s1, mid_c[4];       /* post-clip Celestion V30 bite (2.6 kHz) / HM-2 (1.45 kHz) */
    float cab_s0, cab_s1, cab2_s0, cab2_s1, cab_c[4]; /* cascaded 4-pole 24 dB/oct paper-cone rolloff */
    float gate_env, vib_ph;
    int32_t wait, subtrem;
    uint8_t cur_note, chug_muted, gated, stroke;
} gtr_t;
static gtr_t gtr[2];
static float gtr_play_gate;
static uint8_t last_gtr_art = ART_REST;
/* The key or the band has changed under the notes that are held: at the next sixteenth a tied note of the
 * guitars or of the synth's lead is struck again, where it is now. gtr_ev and syn_ev are those notes. The
 * player gives back one of the two, and that one alone is struck again */
enum { RS_GTR = 1, RS_SYN = 2, RS_BOTH = 3 };
static uint8_t restrike;
static bm_ev_t gtr_ev, syn_ev;

static int effective_gvoic(void)
{
    uint8_t gm = effective_gmode(cur_ib());
    if (gm == GM_CLEAN_ARP)
        return GV_GAZE;
    if (gm == GM_POWER_CHUG)
        return GV_CHUG;
    if (gm == GM_TWIN3)
        return GV_HARM3;
    return par[P_GVOIC];
}

static void gtr_update_filters(void)
{
    const int was = lay_on(LAY_GTR);
    int s, v = effective_gvoic();
    uint8_t gm = effective_gmode(cur_ib());
    int cosmic = (cur_sub == SUB_COSMIC);
    int hel = (cur_sub == SUB_HELLENIC);
    int gaze_wall = (v == GV_GAZE && gm != GM_CLEAN_ARP && last_gtr_art != ART_ARP &&
                     (last_gtr_art == ART_SUST || last_gtr_art == ART_ACC));
    for (s = 0; s < 2; s++) {
        int arp_side = (gm == GM_CLEAN_ARP) || (last_gtr_art == ART_ARP);
        float f_cab, k_cab, f_mid, k_mid, f_sc = 560.0f;
        if (arp_side) /* the clean arpeggio is a recorded guitar, which goes through none of these filters */
            continue;
        if (hel) {
            if (v == GV_CHUG) {
                /* Warm thick heavy-metal Bridge/Break palm-mute chug (NEVER Swedish HM-2 chainsaw!) */
                f_cab = gtr[s].chug_muted ? 4250.0f : 5050.0f;
                k_cab = 0.60f;
                f_mid = gtr[s].chug_muted ? 1720.0f : 1960.0f;
                k_mid = 0.56f;
                f_sc  = 460.0f;
            } else {
                /* Thick, warm, mid-forward 1993 Athens Storm Studio heavy-metal crunch */
                f_cab = gtr[s].chug_muted ? 4300.0f : (5100.0f + 550.0f * gtr_trem);
                k_cab = 0.62f;
                f_mid = gtr[s].chug_muted ? 1780.0f : 2050.0f;
                k_mid = 0.58f;
                f_sc  = 480.0f;
            }
        } else if (v == GV_GAZE) {
            if (gaze_wall) {
                /* MBV / Slowdive / Sunbather Long Shoegaze Fuzz Wall: huge, warm, enveloping */
                f_cab = 5500.0f - 700.0f * kvlt_f;
                k_cab = 0.62f;
                f_mid = 2450.0f + 300.0f * kvlt_f;
                k_mid = 0.60f;
                f_sc = 580.0f;
            } else {
                /* Deafheaven Dream House Blistering High-Gain Black Metal Tremolo */
                f_cab = 6100.0f + 800.0f * gtr_trem - 600.0f * kvlt_f;
                k_cab = 0.60f;
                f_mid = 2800.0f + 350.0f * kvlt_f;
                k_mid = 0.56f;
                f_sc = 580.0f;
            }
        } else if (v == GV_DOUBLE) {
            if (cosmic) {
                /* Icy, high-altitude, razor-clear Darkspace / Mare Cognitum interstellar tremolo wall */
                f_cab = (s == 0 ? 6100.0f : 6550.0f) + 650.0f * gtr_trem;
                k_cab = 0.58f;
                f_mid = (s == 0 ? 2950.0f : 3250.0f) + 320.0f * kvlt_f;
                k_mid = 0.54f;
                f_sc  = 640.0f; /* carve warm wooden boxiness -> freezing vacuum */
            } else {
                /* Raw frostbitten Norwegian chainsaw edge */
                f_cab = 5800.0f + 1000.0f * gtr_trem;
                k_cab = 0.60f;
                f_mid = 2750.0f + 700.0f * kvlt_f; /* wasp-nest MT-2 / V30 presence bite */
                k_mid = 0.56f;
                f_sc = 560.0f;
            }
        } else if (v == GV_FIFTHS) {
            /* Massive filthy Sunn Model T / JCM800 power-chord avalanche */
            f_cab = 5500.0f + 850.0f * gtr_trem;
            k_cab = 0.60f;
            f_mid = (cur_sub == SUB_CRADLE) ? 2650.0f : 2500.0f;
            k_mid = 0.56f;
            f_sc = (cur_sub == SUB_CRADLE) ? 820.0f : 560.0f;
        } else if (v == GV_HARM3) {
            /* Razor-sharp Dissection 5150/V30 — palm mutes STAY biting at 2.15 kHz! */
            f_cab = gtr[s].chug_muted ? 4400.0f : (5900.0f + 750.0f * gtr_trem);
            k_cab = gtr[s].chug_muted ? 0.62f : 0.60f;
            f_mid = gtr[s].chug_muted ? 2150.0f : 2850.0f;
            k_mid = gtr[s].chug_muted ? 0.58f : 0.56f;
            f_sc = 540.0f;
        } else { /* GV_CHUG: Violently disgusting Boss HM-2 Swedish/War chainsaw on BOTH PM & open! */
            f_cab = gtr[s].chug_muted ? 4300.0f : 5600.0f;
            k_cab = 0.56f;
            f_mid = gtr[s].chug_muted ? 1280.0f : 1420.0f; /* HM-2 1.35 kHz gyrator snarl */
            k_mid = gtr[s].chug_muted ? 0.46f : 0.42f;
            f_sc = 460.0f;
        }
        svf_coefs(gtr[s].scoop_c, f_sc * (s ? 1.04f : 0.96f), 0.86f);
        svf_coefs(gtr[s].mid_c, f_mid * (s ? 1.03f : 0.97f), k_mid);
        svf_coefs(gtr[s].cab_c, f_cab * (s ? 1.03f : 0.97f), k_cab);
    }
    lay_to(was);
}

#define LEAD_UNDER 0.60f /* Raw's guitar alone: how much of the string under the note is in it */
/* Is this a guitar of Raw's on one note in a section Raw plays without its band by its first row? The right guitar
 * of a row with low fifths and a lead, in the INTRO, the DRIFT and the OUTRO, and in the last two a guitar on the
 * riff (GM_DEF); some rows of those two have a low drum and a bass under it. So is a guitar on the riff in an
 * INTRO that names it (IF_TWO_STRINGS: the first, the second, the fourth, the tenth and the twelfth).
 * One note into the fuzz is a pure, steady tone, which reads as a synth in the INTRO's lead,
 * and in the first, the second and the fourth INTRO, an octave under it: such a guitar plays on
 * two strings, the note and its fifth on the string under it (a fourth down). The one guitar the DRIFT and the
 * OUTRO have always had (GM_SOLO_RAW, their first rows) plays on one */
static inline int gtr_alone(uint8_t gm, int side)
{
    if (cur_sub != SUB_RAW)
        return 0;
    if (gm == GM_RHY_LEAD)
        return side == 1 && (sec == SEC_INTRO || sec == SEC_DRIFT || sec == SEC_OUTRO);
    return gm == GM_DEF && (sec == SEC_DRIFT || sec == SEC_OUTRO || (sec == SEC_INTRO && (intro_spec()->flags & IF_TWO_STRINGS)));
}
/* Are the band's guitars a recorded string into the amplifier, where they play on the stack? Raw's and Cosmic's.
 * Three oscillators into the fuzz read as a synth wherever a guitar played one line, on two strings too. Beside
 * Burzum's guitars alone on "Jesus' Tod" they were a clean tone that stood still, dull and full from 300 to 800 Hz.
 * Of four ways this is the one that read nearest that record: the recorded notes of the clean arpeggio's electric
 * guitar in the oscillators' place, into the amplifier voiced to the record. Raw's guitars on the riff measured as
 * its lead had, so they are on the recorded string beside it, and Cosmic's the same way.
 * The note a key plays in Raw is Raw's lead and is still the oscillators: on a recorded string its pitch has a
 * fiftieth of its power where the oscillators' has two fifths, and the checks that a key's note is heard at its
 * pitch through the band do not hold */
/* In the other four presets the guitars that play one line are a recorded string too: both guitars of a row in
 * thirds (GM_TWIN3), the lead over low fifths (GM_RHY_LEAD, the right guitar) and the right guitar of the Gaze voice,
 * which plays the line over the left guitar's wall. On the oscillators each read as Raw's lead had (0.36 to 0.46 of
 * its power from 300 to 800 Hz, its wave repeating by 0.78 to 0.86). The voice is a knob, so the rule reads the
 * voice and not the preset */
static inline int gtr_line(uint8_t gm, int side, int v)
{
    if (cur_sub == SUB_RAW || cur_sub == SUB_COSMIC)
        return 1;
    return gm == GM_TWIN3 || (side == 1 && (gm == GM_RHY_LEAD || v == GV_GAZE));
}
#define LINE_GAIN 1.5f      /* the recorded string's level into the amplifier, and its low-pass there (pcm_at()) */
#define LINE_LP 0.42f
#define LINE_HISS 0.02f     /* the amplifier voiced to the record: its noise into the fuzz, */
#define LINE_PRE_HP 0.055f  /* its high-pass before the fuzz, */
#define LINE_SCOOP 0.85f    /* its scoop at 560 Hz, */
#define LINE_BITE 1.6f      /* its bite at 2.7 kHz against the other guitars', */
#define LINE_TOP 0.72f      /* and its low-pass after the cabinet */
#define LINE_TREM 0.6f      /* its level on a low amplifier, against the clean guitars' (ARR_GTR_TREM) */
#define LINE_LATE 400u      /* a stroke starts up to this many frames (25 ms) into the recorded note */
#define LINE_LOOP (2048u << 16) /* a note held past the recording's end goes back and forth over its last 128 ms */
/* The chord the keys hold with a black key's type (chord_type()), over its root: its third and its fifth in semitones,
 * and its added tone on top (12: none, the octave; a ninth over the fifth) */
static int ty_chord(int *t5, int *top)
{
    const int r = chord_pcs[0];
    int i, t3 = (chord_pcs[1] - r + 12) % 12;
    *t5 = (ty_note(scale_note(deg + 4, 60)) - r) % 12;
    *top = 12;
    for (i = 2; i < chord_nt; i++) {
        const int iv = (chord_pcs[i] - r + 12) % 12;
        if (iv && iv != t3 && iv != *t5)
            *top = iv < *t5 ? iv + 12 : iv;
    }
    return t3;
}
static void gtr_set_strings(int side, int root_midi, int deg_abs, uint8_t art, int bar_root_pc)
{
    gtr_t *g = &gtr[side];
    uint8_t gm = effective_gmode(cur_ib());
    int v = effective_gvoic();
    int cosmic = (cur_sub == SUB_COSMIC);
    int n0 = root_midi, n1 = root_midi + 7, n2 = root_midi + 12, pc;
    float g0 = 0.85f, g1 = 0.50f, g2 = 0.25f;
    float det = side ? 1.0036f : 0.9964f;

    if (art == ART_ARP) {
        if (cosmic) {
            /* Glassy 12-string-like Spectral Lore space-clean arpeggio */
            n0 = root_midi + 12;
            while (n0 < 50) n0 += 12;
            while (n0 > 78) n0 -= 12;
            n1 = n0 + 12; n2 = n0;
            g0 = 0.92f; g1 = 0.28f; g2 = 0.0f;
            det = side ? 1.0032f : 0.9968f;
        } else {
            n0 = root_midi;
            while (n0 < 48) n0 += 12;
            while (n0 > 74) n0 -= 12;
            n1 = n0 + 12; n2 = n0;
            g0 = 0.94f; g1 = 0.20f; g2 = 0.0f;
            det = side ? 1.0024f : 0.9976f;
        }
    } else if (gm == GM_RHY_LEAD && side == 0 && v != GV_CHUG) {
        n0 = root_midi;
        while (n0 < 40) n0 += 12;
        while (n0 > 52) n0 -= 12;
        if (cosmic) {
            /* Vast orbital 5th+octave bed beneath Mare Cognitum soaring lead */
            if (n0 < 42) n0 += 12;
            n1 = n0 + 7; n2 = n0 + 12;
            g0 = 0.84f; g1 = 0.56f; g2 = 0.42f;
            det = 0.9956f;
        } else if (v == GV_GAZE) {
            int d9 = wrap_above(scale_note(deg_abs + 1, 60), n0 + 13);
            n1 = n0 + 7;
            n2 = (d9 == n0 + 13) ? (n0 + 12) : d9;
            g0 = 0.84f; g1 = 0.56f; g2 = 0.34f;
            det = 0.9962f;
        } else {
            n1 = n0 + 7; n2 = n0 + 12;
            g0 = 0.86f; g1 = 0.58f; g2 = 0.26f;
            det = 0.9962f;
        }
    } else if (gm == GM_RHY_LEAD && side == 1 && v != GV_CHUG) {
        if (cosmic) {
            /* Soaring high-altitude astral spiral lead with crystalline upper-octave glint */
            n0 = root_midi + 12;
            while (n0 < 54) n0 += 12;
            while (n0 > 81) n0 -= 12;
            n1 = n0; n2 = n0 + 12;
            g0 = 0.90f; g1 = 0.34f; g2 = 0.22f;
            det = 1.0042f;
        } else {
            n0 = root_midi;
            while (n0 < 56) n0 += 12;
            while (n0 > 74) n0 -= 12;
            n1 = n0; n2 = n0 + 12;
            g0 = 0.90f; g1 = 0.36f; g2 = 0.14f;
            det = 1.0034f;
            if (gtr_alone(gm, 1)) {
                /* Raw's lead where no band plays under it: two strings distort as a chord does ("quando distorce
                 * fica um pouco melhor"). Over the band, in the CHORUS, it plays on one */
                n1 = n0 - 5;
                g1 = LEAD_UNDER;
            }
        }
    } else if (v == GV_DOUBLE) {
        if (cosmic) {
            /* High-altitude icy Darkspace / Mesarthim wide stereo tremolo wall */
            n0 = root_midi;
            while (n0 < 48) n0 += 12;
            while (n0 > 67) n0 -= 12;
            n1 = (side == 0) ? (n0 + 7) : n0;
            n2 = n0 + 12;
            g0 = 0.82f; g1 = (side == 0) ? 0.46f : 0.36f; g2 = (side == 0) ? 0.30f : 0.34f;
            det = side ? 1.0046f : 0.9954f;
        } else {
            n0 = root_midi;
            while (n0 < 44) n0 += 12;
            while (n0 > 62) n0 -= 12;
            n1 = n0; n2 = n0 + 12;
            g0 = 0.84f; g1 = 0.36f; g2 = 0.16f;
            if (gtr_alone(gm, side)) { /* on two strings, as the lead above */
                n1 = n0 - 5;
                g1 = LEAD_UNDER;
            }
        }
    } else if (v == GV_FIFTHS) {
        /* Massive wide Sunn/Marshall 5th+octave wall (trimmed 5th prevents mud, huge detune!) */
        n0 = root_midi;
        while (n0 < 40) n0 += 12;
        while (n0 > 56) n0 -= 12;
        /* DSBM's rows that name the octave have the right guitar's wall an octave up: the fold above takes the octave
         * back out, and Hellenic's rows keep what they have always played. The left guitar stays low: with both of
         * them up no chord is left under the steady tone each is alone (the bank's comment on DSBM has the figures) */
        if (gm == GM_OCT_UP && cur_sub == SUB_DSBM && side == 1)
            n0 += 12;
        n1 = n0 + 7; n2 = n0 + 12;
        g0 = 0.86f; g1 = 0.54f; g2 = side ? 0.34f : 0.30f;
        det = side ? 1.0046f : 0.9954f;
    } else if (v == GV_HARM3) {
        /* Dissection/Sacramentum Twin Guitars: tight low unison 5ths on PM/Acc, razor twin 3rds/6ths on Trem/Sust */
        int melody = (art == ART_TREM || art == ART_SUST);
        if (!melody) {
            n0 = root_midi;
            while (n0 < 40) n0 += 12;
            while (n0 > 52) n0 -= 12;
            n1 = n0 + 7; n2 = n0 + 12;
            g0 = 0.88f; g1 = 0.62f; g2 = (art == ART_PM) ? 0.18f : 0.32f;
            det = side ? 1.0030f : 0.9970f;
        } else {
            uint8_t hmode = (gm == GM_TWIN3) ? 0u : song.harm_mode;
            n0 = root_midi;
            while (n0 < 50) n0 += 12;
            while (n0 > 69) n0 -= 12;
            if (side == 1)
                n0 = harm_twin_note(deg_abs, n0, bar_root_pc, hmode);
            n1 = n0;
            n2 = n0 + 12; /* razor Swedish harmonic shimmer — ZERO muddy sub-octave! */
            g0 = 0.88f; g1 = 0.36f; g2 = 0.14f;
            det = side ? 1.0024f : 0.9976f;
        }
    } else if (v == GV_GAZE) {
        /* MBV / Slowdive / Deafheaven Polychordal Stereo Maj9/Min9 Wall:
         * L = stacked 5ths (root + 5th + 9th); R = lush maj9 wall on SUST/ACC, or soaring 10th+unison+upper 5th on TREM! */
        int r = root_midi, d3, d7, d9, d10;
        while (r < 44) r += 12;
        while (r > 56) r -= 12;
        /* Gaze's rows that name the wall an octave up have it there, and an INTRO of its that says so (IF_OCT_WALL):
         * the fold above takes the octave back out, and Gaze's sixth INTRO, which names the octave, and the other
         * presets with this voicing keep the wall where it has always been. The left guitar goes up whole; the right
         * guitar's top notes are folded under 74 and 71 below, as they always were */
        if (gm == GM_OCT_UP && cur_sub == SUB_GAZE && (sec != SEC_INTRO || (intro_spec()->flags & IF_OCT_WALL)))
            r += 12;
        d3 = wrap_above(scale_note(deg_abs + 2, 48), r + 2);
        d7 = wrap_above(scale_note(deg_abs + 6, 48), r + 9);
        d10 = d3 + 12;
        if (d10 > 74) d10 -= 12;
        d9 = wrap_above(scale_note(deg_abs + 1, 60), r + 13);
        if (d9 == r + 13)
            d9 = r + 12; /* 100% in-scale octave fallback, zero b9 clash */
        if (side == 0) {
            n0 = r; n1 = r + 7; n2 = d9;
            g0 = 0.84f; g1 = 0.60f; g2 = (art == ART_SUST || art == ART_ACC) ? 0.46f : 0.36f;
            det = 0.9964f;
        } else if (art == ART_SUST || art == ART_ACC) {
            /* Huge open MBV/Slowdive maj9 / m9 wall: guard against dominant-7th tritone clash! */
            int mid_n = ((d10 - d7) == 6 || (d7 - d10) == 6) ? (r + 7) : d7;
            n0 = r; n1 = mid_n; n2 = d10;
            g0 = 0.76f; g1 = 0.54f; g2 = 0.52f;
            det = 1.0036f;
        } else {
            int iv;
            int d3_hi = d3 + 12;
            int d7_hi;
            if (d3_hi > 71) d3_hi -= 12;
            d7_hi = wrap_above(scale_note(deg_abs + 6, 48), d3_hi + 4);
            iv = (d7_hi - d3_hi + 12) % 12;
            if (iv == 6 || iv == 1 || iv == 11) {
                d7_hi = r + 24;
                while (d7_hi > 76) d7_hi -= 12;
            }
            n0 = d3_hi; n1 = d3_hi; n2 = d7_hi;
            g0 = 0.86f; g1 = 0.36f; g2 = 0.42f;
            det = 1.0036f;
        }
    } else { /* GV_CHUG: Brutal D2..C#3 HM-2 war-metal tuning (NO sub-HPF 58 Hz mud!) */
        n0 = root_midi;
        while (n0 > 49) n0 -= 12;
        while (n0 < 38) n0 += 12;
        n1 = n0 + 7; n2 = n0 + 12;
        g0 = 0.88f; g1 = 0.64f; g2 = (art == ART_PM) ? 0.20f : 0.44f;
        det = side ? 1.0038f : 0.9962f;
    }

    if (sec == SEC_INTRO && (intro_spec()->flags & IF_FEEDBACK) && art == ART_SUST) {
        /* Cranked 4x12 Marshall/HM-2 harmonic feedback squeal (pure 3rd harmonic = +19st) */
        int mono_fb = (cur_ib() < intro_spec()->mono_bars);
        n2 = n0 + ((side || mono_fb) ? 19 : 12);
        while (n2 > 81) n2 -= 12;
        g2 = (side || mono_fb) ? 0.60f : 0.44f;
    }
    { /* a black key's type (chord_type()): the strings over the first move with it, so a power chord stays one */
        const int d = ty_note(n0) - n0, fifths = n1 == n0 + 7;
        /* the right guitar of a tremolo both guitars play, the root doubled and its octave (GV_DOUBLE) */
        const int doubled = side && v == GV_DOUBLE && art != ART_ARP && gm != GM_RHY_LEAD && n1 == n0 && n2 == n0 + 12;
        int t3, t5, top;
        n0 += d;
        n1 = ty_note(n1 + d);
        n2 = ty_note(n2 + d);
        pc = n0; /* the riff's note, which the screen reads */
        /* While a black key is down the guitars that play chords play the type's whole chord on the held root, in the
         * riff's rhythm: two of them split it, the left the root, the fifth and the third an octave up, the
         * right the third, the fifth and the added tone; one alone (one guitar in the row, the bed under a lead, or the
         * right of a line both guitars double, whose left keeps the line) the root, the third and the note that makes
         * the type. A line, clean or lead, stays a line on the type's notes. Every string as loud as the first: through
         * the fuzz a third on the riff's quieter strings is lost under the root's harmonics */
        if (key_ty >= 0 && live_pull_deg >= 0 && (fifths || doubled)) {
            const int r = n0 + (chord_pcs[0] - n0 % 12 + 18) % 12 - 6; /* the held root nearest the riff's note */
            const int alone = (sec == SEC_INTRO ? cur_ib() < intro_spec()->mono_bars ||
                                                      ((intro_spec()->flags & IF_SOLO_R_B01) && cur_ib() < 2u)
                                                : (arr_row(sec)->flags & ARR_GTR_MONO_L) != 0u) ||
                              gm == GM_RHY_LEAD || (doubled && !cosmic);
            t3 = ty_chord(&t5, &top);
            n0 = side && !alone ? r + t3 : r;
            n1 = r + (alone ? t3 : t5);
            n2 = r + (alone ? (top == 12 ? t5 : top) : side ? top : t3 + 12);
            if (!alone && top == 14) /* a ninth on the left's top string, where Gaze's wall has it, the third on the right's */
                n2 = r + (side ? t3 + 12 : top);
            g1 = g2 = g0;
        }
    }

    g->inc[0] = mtof((float)n0) * det * (1.0f / EN_SR);
    g->inc[1] = mtof((float)n1) * (det * (n1 == n0 ? 1.0042f : 1.0022f)) * (1.0f / EN_SR);
    g->inc[2] = mtof((float)n2) * (det * 0.9988f) * (1.0f / EN_SR);
    g->str_g[0] = g0; g->str_g[1] = g1; g->str_g[2] = g2;
    g->note[0] = (uint8_t)n0; g->note[1] = (uint8_t)n1; g->note[2] = (uint8_t)n2;
    g->cur_note = (uint8_t)n0;
    g->chug_muted = (uint8_t)(art == ART_PM);
    if (side == 0)
        en_gtr_pc_l = (uint8_t)(pc % 12);
    else
        en_gtr_pc_r = (uint8_t)(pc % 12);
}

static void gtr_trigger(int side, float str, uint8_t art)
{
    gtr_t *g = &gtr[side];
    int v = effective_gvoic();
    uint8_t gm = effective_gmode(cur_ib());
    int cosmic = (cur_sub == SUB_COSMIC);
    int hel = (cur_sub == SUB_HELLENIC);
    int arp_side = (gm == GM_CLEAN_ARP) || (art == ART_ARP);
    int cosmic_sust = (cosmic && !arp_side && (art == ART_SUST || art == ART_ACC));
    float stroke_mul;
    g->gated = 0;
    g->stroke ^= 1u;
    if (!arp_side && last_gtr_art != ART_ARP && gtr_line(gm, side, v))
        g->line_at[0] = g->line_at[1] = g->line_at[2] = 0u; /* a recorded string is picked: render_guitars() */
    stroke_mul = g->stroke ? (0.78f + 0.08f * frand()) : (0.95f + 0.07f * frand());
    str = fm_clampf(str * stroke_mul, 0.44f, 1.0f);

    if (arp_side) {
        if (art == ART_ARP) {
            g->str_wait[0] = side ? (55 + irand(55)) : 1;
            g->str_wait[1] = side ? (95 + irand(55)) : 1;
            g->str_wait[2] = 0;
        } else {
            g->str_wait[0] = side ? (90 + irand(45)) : 1;
            g->str_wait[1] = side ? (360 + irand(70)) : (260 + irand(60));
            g->str_wait[2] = side ? (680 + irand(80)) : (540 + irand(70));
        }
    } else if (v == GV_GAZE && (art == ART_SUST || art == ART_ACC)) {
        /* Long Blooming Shoegaze Wall of Sound + MBV Jazzmaster Whammy Glide! */
        g->pick_env = fm_maxf(g->pick_env, 0.94f * str);
        g->bright_env = 1.0f;
        g->pick_noise = 0.55f * str;
        g->pick_pitch = (side ? -0.016f : -0.022f) * str; /* swoops UP smoothly into chord! */
        g->pick_dec = fm_expf(-6.9f / (2.60f * EN_SR));
        g->bright_dec = fm_expf(-6.9f / (0.65f * EN_SR));
    } else if (cosmic_sust) {
        /* Monolithic Blut Aus Nord / Darkspace interstellar sustain (2.40s cold stability!) */
        g->pick_env = fm_maxf(g->pick_env, 0.94f * str);
        g->bright_env = 1.0f;
        g->pick_noise = 0.50f * str;
        g->pick_pitch = 0.008f * str;
        g->pick_dec = fm_expf(-6.9f / (2.40f * EN_SR));
        g->bright_dec = fm_expf(-6.9f / (0.55f * EN_SR));
    } else {
        /* Blistering High-Gain Black Metal Picking (Raw / Gaze Trem / Cosmic / Hellenic) */
        g->pick_env = str;
        g->bright_env = 1.0f;
        g->pick_noise = 1.0f * str;
        g->pick_pitch = (v == GV_CHUG ? 0.025f : v == GV_DOUBLE ? 0.022f : 0.020f) * str;
        if (hel) {
            /* Tight percussive NWOBHM palm-mutes + fat ringing heavy-metal sustains & singing leads */
            g->pick_dec   = fm_expf(-6.9f / ((art == ART_PM ? 0.088f : art == ART_SUST ? 0.650f : 0.145f) * EN_SR));
            g->bright_dec = fm_expf(-6.9f / ((art == ART_PM ? 0.034f : art == ART_SUST ? 0.180f : 0.056f) * EN_SR));
        } else if (v == GV_CHUG) {
            g->pick_dec = fm_expf(-6.9f / ((art == ART_PM ? 0.115f : 0.145f) * EN_SR));
            g->bright_dec = fm_expf(-6.9f / ((art == ART_PM ? 0.036f : 0.068f) * EN_SR));
        } else if (v == GV_HARM3) {
            g->pick_dec = fm_expf(-6.9f / ((art == ART_PM ? 0.078f : 0.102f) * EN_SR));
            g->bright_dec = fm_expf(-6.9f / ((art == ART_PM ? 0.030f : 0.046f) * EN_SR));
        } else if (v == GV_DOUBLE) {
            g->pick_dec = fm_expf(-6.9f / ((cosmic ? 0.118f : 0.092f) * EN_SR));
            g->bright_dec = fm_expf(-6.9f / ((cosmic ? 0.052f : 0.042f) * EN_SR));
        } else if (v == GV_GAZE) { /* Deafheaven blistering ART_TREM */
            g->pick_dec = fm_expf(-6.9f / (0.118f * EN_SR));
            g->bright_dec = fm_expf(-6.9f / (0.048f * EN_SR));
        } else { /* GV_FIFTHS */
            g->pick_dec = fm_expf(-6.9f / (0.106f * EN_SR));
            g->bright_dec = fm_expf(-6.9f / (0.048f * EN_SR));
        }
    }
}

/* ------------------------------------------- dark synth / lead layer --- */
typedef struct {
    float ph[2], inc[2];
    float note, target;
    float amp, env, dec, att, chiff;
    float vib_ph, vib_env;
    float ic[6], c1[4], c2[4], c3[4];
    float hp_s, lp_s, br_lp;
    float pan, gl, gr;
    uint32_t pos;         /* the piano: where the voice is in its recorded note, in 65536ths of a frame */
    uint8_t midi_note, on, lead_on, zone; /* zone: which of the piano's recorded notes it reads */
} syn_t;
static syn_t syn[EN_NSYN];
static const float SYN_PAN[EN_NSYN] = {-0.62f, -0.22f, 0.22f, 0.62f};
static float syn_gate;
static float choir_lfo;
static float syn_wow_ph;

/* ----------------------------------------- bass, wind & spectral shriek --- */
static struct {
    float ph, inc, note, target, amp, pluck;
    float hp_sub, hp_mid, lp_mid;
    uint8_t midi_note, choked;
} bass;

static struct {
    float l0, l1, lc[4];
    float r0, r1, rc[4];
    float lfo, lfo2, gust;
} wind;

/* A preset's singer: whose voice its Shriek is, in front of the band. Every preset has
 * one, and a new preset needs one: SING_NONE is the layer before its first phrase and has no throat */
enum { SING_NONE, SING_BURZUM, SING_SILENCER, SING_FILTH, SING_DEAFHEAVEN, SING_COGNITUM, SING_TOLIS };
static const uint8_t SINGER[EN_NSUBGENRES] = {[SUB_RAW] = SING_BURZUM, [SUB_COSMIC] = SING_COGNITUM,
                                              [SUB_CRADLE] = SING_FILTH, [SUB_GAZE] = SING_DEAFHEAVEN,
                                              [SUB_HELLENIC] = SING_TOLIS, [SUB_DSBM] = SING_SILENCER};
/* The sections a singer sings; the others are the band's alone. Sung passages and passages with no voice take
 * turns in Silencer's songs and in Burzum's, 20 to 50 s of each. Dani Filth's voice
 * is in three fifths of a song, in passages of half a minute to three minutes.
 * Deafheaven's shrieks where the band plays hardest and sings clean where it plays lightest:
 * under its clean voice the band has 11 dB less over 3150 Hz, where the cymbals
 * and the guitars' fizz are. In Gaze the sections with a blast beat are the CHORUS and the BLAST, and those
 * are shrieked; of the others the VERSE and the BREAK are sung clean (SUNG_CLEAN). Mare Cognitum's vocalist
 * sings over the whole band and never where it plays low, in passages that are two to three times as long as
 * the ones he leaves to the band: Cosmic's sections with a blast beat. Sakis
 * Tolis of Rotting Christ sings over the whole band too, in passages of 12 to 65 s, and his voice is in a
 * seventh to a fifth of a song: Hellenic's march, its CHORUS and its BLAST */
#define SUNG_CLEAN (1u << SEC_VERSE | 1u << SEC_BREAK)
static const uint8_t SUNG[] = {[SING_BURZUM] = 1u << SEC_VERSE | 1u << SEC_BLAST,
                               [SING_SILENCER] = 1u << SEC_VERSE | 1u << SEC_CHORUS | 1u << SEC_BLAST,
                               [SING_FILTH] = 1u << SEC_VERSE | 1u << SEC_BRIDGE | 1u << SEC_CHORUS | 1u << SEC_BLAST,
                               [SING_DEAFHEAVEN] = SUNG_CLEAN | 1u << SEC_CHORUS | 1u << SEC_BLAST,
                               [SING_COGNITUM] = 1u << SEC_VERSE | 1u << SEC_CHORUS | 1u << SEC_BLAST,
                               [SING_TOLIS] = 1u << SEC_VERSE | 1u << SEC_CHORUS | 1u << SEC_BLAST};
/* and a singer's level, HOWL_LEVEL times a shriek's and this: Silencer's as loud as the first howl, which was clipped
 * harder; Burzum's at the level his voice has against his band, 4 dB over it between 800 and 3150 Hz; Dani
 * Filth's guttural at the level his has as it is heard, with its reverb, 3 dB over the band between 300 and
 * 800 Hz; his shriek where Raw's voice is with its own reverb, 6 to 8 dB over the band between 800 and 3150 Hz,
 * which is over his: 0.6 to 5.9 dB; Mare Cognitum's vocalist's 1.5 to 3.3 dB
 * over the band between 800 and 3150 Hz, in front as every preset's is, where his own is 2 to 5 dB under his band;
 * Sakis Tolis's where its power is, at the band's level or over it between
 * 300 and 800 Hz, as his is: 0.2 dB under his band to 3.1 dB over it. Hellenic's
 * recipe has Shriek at 36, where a voice is two fifths as loud as at Raw's 58. Raw's guitars on the recorded string
 * have over half of their power between 800 and 3150 Hz, where they had a quarter, and its voice is up to 2.9 dB
 * under them there. Raised by 3.75 dB to their level it was too loud, and the band went under it:
 * it is the 5.0 it was */
static const float SING_LEVEL[] = {[SING_BURZUM] = 5.0f, [SING_SILENCER] = 1.8f, [SING_FILTH] = 4.4f,
                                   [SING_DEAFHEAVEN] = 2.1f, [SING_COGNITUM] = 6.8f, [SING_TOLIS] = 20.0f};
/* and how much of it goes to the reverb and to the echo. Dani Filth's is close: Cradle's reverb is the longest but
 * Cosmic's, and with a whole send its tail was three quarters of the voice heard and filled the breaths. Mare
 * Cognitum's vocalist's is closer still, and Cosmic's reverb and echo are the longest: with 15 % of the voice
 * in them the lines ran into one another. In the stems a line of his is 20 dB down a quarter of a second to
 * a second after it ends, which 0.7 to 1.5 % gave here. This one, where a line is 20 dB
 * down after 1.8 s, was chosen over 1.5 % for its longer reverb. Sakis Tolis's is the driest of all in the
 * stems: a line is 20 dB down 0.11 to 0.23 s after it ends */
static const float SING_WET[] = {[SING_BURZUM] = 1.0f, [SING_SILENCER] = 1.0f, [SING_FILTH] = 0.37f,
                                 [SING_DEAFHEAVEN] = 0.5f, [SING_COGNITUM] = 0.06f, [SING_TOLIS] = 0.06f};

static struct {
    float ph, inc, env, tgt, dec;
    float ph2;           /* the band's voice: the phase of its lower octave, */
    float breath, growl; /* how much breath is in it, and how much of the lower octave and of the throat itself
                          * beside the vowels: a high scream is its throat, not its breath, */
    float f1s[2], f1c[4], f2s[2], f2c[4], f3s[2], f3c[4];
    float vib, pitch_bend, pan_l, pan_r;
    float rasp, rasp_hz; /* the band's voice (a singer's): where its rasp is in its turn and how fast it turns, */
    float inc_to;     /* the pitch it glides to, */
    float rise, waver; /* how fast it comes up to its level, and how wide its slow waver is, */
    float mouth;       /* how far up its three vowel bands are moved: a scream's mouth is small, */
    float waver_hz;    /* how fast it wavers, */
    float crack;       /* and how far over its note it has just cracked: a share of the pitch, which dies away, */
    uint8_t note, lo; /* the note that is, and the lowest of its octave, */
    uint8_t singer;   /* whose voice it is, to its end, */
    float peak;       /* the level it is held at, */
    uint8_t hold;     /* the sixteenths its phrase still has, before it falls and dies away, */
    uint8_t start_in; /* and the sixteenths to its start: in the first beat of the riff's first bar */
    uint8_t active;
    /* A singer's phrase is a row of cries (voice_cry()): the sixteenths left of the cry that sounds, of the breath
     * after it, and the last ones of the cry, in which its pitch falls by this much a sixteenth; */
    uint8_t cry, gap, fall, trembles; /* whether its waver widens as it goes; */
    uint8_t low, joined; /* Dani Filth's: the cry is a guttural, and it came with no breath after the last, */
    uint8_t turn_in;     /* and the syllables to his next change of register; */
    uint8_t cracks;      /* whether its pitch cracks within a cry too (voice_sixteenth()); */
    float fall_by;
    float jit, jitter;      /* the noise that keeps its pitch from ever being steady, and how far it moves it; */
    float dirt, rasp_cut;   /* how hard the voice is driven into the clipper, and the share of that between two rasps; */
    float lp[2], dull;      /* the top taken off after the clipper (1: none); */
    float chest;            /* and how much of its lowest vowel band is in it */
} shriek;

/* Gaze's clean voice: two men who sing the same line, each a recorded note (notes_pcm.h) read faster or slower
 * for the line's notes, from five semitones under the recording to two over it: the G under middle C to the D
 * over it, 196 to 294 Hz */
#define CLEAN_LO 55
#define CLEAN_HI 62
static struct {
    uint32_t pos[2];   /* where each singer is in his note, in 65536ths of a frame, */
    float hz, hz_to;   /* the pitch that sounds and the one it glides to, */
    float amp, level;  /* the level that sounds and the breath's, */
    float lp[2][2];    /* each singer's low-pass: the recordings are at 11.025 kHz, */
    uint8_t note;      /* the note that is, */
    uint8_t hold;      /* the sixteenths its phrase still has, */
    uint8_t breath, gap, note_in; /* those left of the breath that sounds, of the pause after it and of the note, */
    uint16_t dip;      /* the frames a new syllable still holds the level down, */
    uint8_t on;
} clean;

/* ------------------------------------------- organic cellar/forest drum engine --- */
#define DROOM_N 4096u /* 92.9 ms deep stone-cellar & pine-valley drum room in .pool (8 KB) */
#define DROOM_M (DROOM_N - 1u)
static int16_t droom[DROOM_N] EN_POOL;
static uint32_t droom_w;
static uint32_t droom_quiet = DROOM_N; /* samples of silence last written into the room: DROOM_N of them and it is empty */
static float droom_lp_l, droom_lp_r, droom_hp_l, droom_hp_r, droom_env;

typedef struct {
    float ph, inc, inc_end, pitch_rate;
    float amp, adec, att;
    float w_amp, w_dec;
    float s0, s1, c[4];
    float s2, s3, c2[4];
    uint32_t mph[6]; /* a cymbal's six partials: phases as whole numbers, 2^32 to a period */
    float rev_s, sub_g, room_s;
    uint8_t on, gm, tom_mode, gong_mode;
} drum_t;
static drum_t drum[EN_NDRUM];
static const uint8_t DRUM_GM[EN_NDRUM] = {36, 38, 51, 49};
/* Darker, hammered B20 bronze irrational partials (washes into tape instead of digital hiss), 389 to 2113 Hz. A
 * partial's phase is a whole number, 2^32 to a period, and this is what it grows by each sample: it wraps by
 * itself, and its top bit says which half of the period it is in. A float phase cost every sample a wrap and a
 * compare for each partial */
#define CYM_STEP(hz) ((uint32_t)((hz) * (4294967296.0 / (double)EN_SR) + 0.5))
static const uint32_t CYM_INC[6] = {
    CYM_STEP(389.0), CYM_STEP(577.0), CYM_STEP(823.0), CYM_STEP(1151.0), CYM_STEP(1543.0), CYM_STEP(2113.0)
};

/* ----------------------------------------- plate reverb + octave shimmer --- */
#define DS(n) (((n) * 14818 + 5000) / 10000)
#define PRE_N 1102
#define EXC DS(16)
/* The plate's thirteen delay lines lie end to end in two rings whose lengths are powers of two, and share one
 * write position, which steps back a sample at a time: a tap is one add and one mask. (A ring for each line cost
 * every tap and every write a wrap of its own, a third of the reverb.) Each line holds one sample more than its
 * longest tap, which is read before the sample's write lands on the slot after it */
#define PL_BIG 32768u
#define PL_SMALL 2048u
static float pl_big[PL_BIG] EN_POOL, pl_small[PL_SMALL] EN_POOL;
static uint32_t pl_w;
/* The plate takes its input and gives its outputs PL_RUN samples at a time, before its tank runs those samples */
#define PL_RUN 128
#define PL_TAP_MIN DS(121) /* the shortest of the plate's output taps */
enum { /* where each line starts: S_ in the small ring (the predelay and three of the input all-passes), B_ in the big */
    S_PRE = 0, S_IN1 = S_PRE + PRE_N + 1, S_IN2 = S_IN1 + DS(142) + 1, S_IN4 = S_IN2 + DS(107) + 1,
    S_END = S_IN4 + DS(277) + 1,
    B_IN3 = 0, B_APL = B_IN3 + DS(379) + 1, B_D1L = B_APL + DS(672) + EXC + 3, B_AP2L = B_D1L + DS(4453) + 1,
    B_D2L = B_AP2L + DS(1800) + 1, B_APR = B_D2L + DS(3720) + 1, B_D1R = B_APR + DS(908) + EXC + 3,
    B_AP2R = B_D1R + DS(4217) + 1, B_D2R = B_AP2R + DS(2656) + 1, B_END = B_D2R + DS(3163) + 1
};
/* The predelay, written a run ahead of the tank, lands on the slots after the small ring's last line: they are free.
 * And no output tap is shorter than a run, so every output read ahead of the tank is already written */
typedef char pl_lines_fit[(S_END + PL_RUN <= (int)PL_SMALL && B_END <= (int)PL_BIG && PL_TAP_MIN > PL_RUN) ? 1 : -1];
/* The slot of a line that starts at `at`, `k` samples behind the write position `w`. Before the line's write of a
 * sample, k is the tap's delay; after it, the delay less one */
#define PL_S(w, at, k) pl_small[((w) + (uint32_t)((at) + (k))) & (PL_SMALL - 1u)]
#define PL_B(w, at, k) pl_big[((w) + (uint32_t)((at) + (k))) & (PL_BIG - 1u)]
static float pl_bw, pl_damp_l, pl_damp_r, pl_decay = 0.72f, pl_decay_t = 0.72f, pl_dd2 = 0.5f, lfo_s, lfo_c = 1.0f;
static float rev_in_gain = 1.0f;
static float rev_hp1, rev_hp2, rev_in_lp;

#define SHIM_N 2048
static float shim_buf[SHIM_N] EN_POOL;
static uint32_t shim_w;
static float shim_hp, shim_fb;

/* a grain of the shimmer, `at` of SHIM_N into its sweep: it reads (1 - at / SHIM_N) * (SHIM_N - 4) samples back */
static inline float shim_rd(uint32_t at)
{
    const uint32_t d = (SHIM_N - at) * (SHIM_N - 4u), k = d / SHIM_N; /* the delay in parts of SHIM_N of a sample */
    const uint32_t i0 = (shim_w - k) & (SHIM_N - 1u), i1 = (i0 - 1u) & (SHIM_N - 1u);
    return shim_buf[i0] + (shim_buf[i1] - shim_buf[i0]) * ((float)(d & (SHIM_N - 1u)) * (1.0f / (float)SHIM_N));
}
/* The octave up: two grains that read the buffer at twice the pace, half a buffer apart. A grain's phase is the
 * write position's share of the buffer, and the buffer's length is a power of two: the phase, the grain's delay
 * and the window's place in the sine table are whole numbers, as exact as the floats they were */
typedef char shim_fits_sine[(SHIM_N == 2 * SN) ? 1 : -1];
EN_RAM_CODE BM_STAGE static inline float shimmer_oct(float in)
{
    const float g1 = shim_rd(shim_w), g2 = shim_rd((shim_w + SHIM_N / 2u) & (SHIM_N - 1u));
    const float *cell = sint + (shim_w >> 2); /* the sine of half the phase: SN / 2 cells for SHIM_N positions */
    float w1 = cell[0] + (cell[1] - cell[0]) * ((float)(shim_w & 3u) * 0.25f), w2, y;
    w1 *= w1;
    w2 = 1.0f - w1;
    shim_buf[shim_w] = in;
    shim_w = (shim_w + 1u) & (SHIM_N - 1u);
    y = g1 * w1 + g2 * w2;
    shim_hp += 0.075f * (y - shim_hp);
    return y - shim_hp;
}

/* An all-pass on a line: `z` is the slot its delay reads, `in` the slot this sample's write lands on */
static inline float allpass(float z, float *in, float x, float g)
{
    const float v = x - g * z;
    *in = fm_flush(v);
    return z + g * v;
}

/* The plate's tank for the `n` samples whose first is written at `w`: from the predelay's end, through the four
 * input all-passes, around the two arms. Its input is already in the predelay, and its outputs are taken before
 * it runs (render_sends) */
EN_RAM_CODE BM_STAGE static inline void reverb(uint32_t w, uint32_t n, float damp_c, float bw_c)
{
    const float decay = pl_decay, dd2 = pl_dd2;
    float bw = pl_bw, damp_l = pl_damp_l, damp_r = pl_damp_r, ls = lfo_s, lc = lfo_c;
    for (; n; n--, w--) {
        float x, a, b, len, z;
        const float fb_l = PL_B(w, B_D2R, DS(3163)), fb_r = PL_B(w, B_D2L, DS(3720));
        int k;
        x = PL_S(w, S_PRE, PRE_N - 1);
        bw += bw_c * (x - bw);
        x = allpass(PL_S(w, S_IN1, DS(142)), &PL_S(w, S_IN1, 0), bw, 0.75f);
        x = allpass(PL_S(w, S_IN2, DS(107)), &PL_S(w, S_IN2, 0), x, 0.75f);
        x = allpass(PL_B(w, B_IN3, DS(379)), &PL_B(w, B_IN3, 0), x, 0.625f);
        x = allpass(PL_S(w, S_IN4, DS(277)), &PL_S(w, S_IN4, 0), x, 0.625f);
        ls += 0.00012f * lc;
        lc -= 0.00012f * ls;

        len = (float)DS(672) + (float)EXC * ls;
        k = (int)len;
        z = PL_B(w, B_APL, k) + (PL_B(w, B_APL, k + 1) - PL_B(w, B_APL, k)) * (len - (float)k);
        a = allpass(z, &PL_B(w, B_APL, 0), x + decay * fb_l, -0.7f);
        PL_B(w, B_D1L, 0) = a;
        b = PL_B(w, B_D1L, DS(4453) - 1);
        damp_l += damp_c * (b - damp_l);
        PL_B(w, B_D2L, 0) = allpass(PL_B(w, B_AP2L, DS(1800)), &PL_B(w, B_AP2L, 0), damp_l * decay, dd2);

        len = (float)DS(908) + (float)EXC * lc;
        k = (int)len;
        z = PL_B(w, B_APR, k) + (PL_B(w, B_APR, k + 1) - PL_B(w, B_APR, k)) * (len - (float)k);
        a = allpass(z, &PL_B(w, B_APR, 0), x + decay * fb_r, -0.7f);
        PL_B(w, B_D1R, 0) = a;
        b = PL_B(w, B_D1R, DS(4217) - 1);
        damp_r += damp_c * (b - damp_r);
        PL_B(w, B_D2R, 0) = allpass(PL_B(w, B_AP2R, DS(2656)), &PL_B(w, B_AP2R, 0), damp_r * decay, dd2);
    }
    pl_bw = bw; pl_damp_l = damp_l; pl_damp_r = damp_r; lfo_s = ls; lfo_c = lc;
}

static void plate_init(void)
{
    uint32_t i;
    for (i = 0; i < PL_BIG; i++) pl_big[i] = 0.0f;
    for (i = 0; i < PL_SMALL; i++) pl_small[i] = 0.0f;
    for (i = 0; i < SHIM_N; i++) shim_buf[i] = 0.0f;
    pl_w = shim_w = 0;
    shim_hp = shim_fb = 0.0f;
    pl_bw = pl_damp_l = pl_damp_r = rev_hp1 = rev_hp2 = rev_in_lp = 0.0f;
    lfo_s = 0.0f; lfo_c = 1.0f;
}

/* Lo-fi 11 kHz stereo tape echo (3 seconds in .pool = 64 KB) */
#define TAPE_N 32768
#define TAPE_SR 11025.0f
static int16_t tape[TAPE_N] EN_POOL;
typedef char tape_is_a_ring[(TAPE_N & (TAPE_N - 1)) == 0 ? 1 : -1]; /* its positions wrap with a mask */
static int tape_w, tape_ph;
static float tape_acc, tape_lp, tape_hp, tape_p1, tape_p2, tape_c1, tape_c2;
static float echo_len = 4000.0f, echo_len_t = 4000.0f, echo_fb = 0.42f;

static inline int16_t s16(float x)
{
    x *= 12000.0f;
    return (int16_t)(x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x);
}
static inline float tape_read(float d)
{
    int k = (int)d, i0, i1;
    float f = d - (float)k, a, c;
    i0 = (tape_w - k) & (TAPE_N - 1); i1 = (i0 - 1) & (TAPE_N - 1);
    a = (float)tape[i0]; c = (float)tape[i1];
    return (a + (c - a) * f) * (1.0f / 12000.0f);
}
static void echo_time(void)
{
    float beat, t;
    if (par[P_TEMPO] <= 0) return;
    beat = 60.0f / (float)par[P_TEMPO];
    t = 1.5f * beat;
    while (t * TAPE_SR > (float)(TAPE_N - 16)) t *= 0.5f;
    echo_len_t = fm_maxf(t * TAPE_SR, 400.0f);
    if (echo_len <= 0.0f) echo_len = echo_len_t;
}
/* 3-zone KVLT master bus states */
static float kv_hp_l, kv_hp_r, kv_lp1_l, kv_lp1_r, kv_lp2_l, kv_lp2_r;
static float kv_bp_s0l, kv_bp_s1l, kv_bp_s0r, kv_bp_s1r, kv_bp_c[4];
static float kv_air_l, kv_air_r;
static float hiss_gate;

/* Master "Recorded in a Freezing Forest on Cassette" Tape FX (.pool: 4 KB + 8 KB = 12 KB) */
/* Both delay lines hold floats: as 16-bit words they cost the master stage a third of a point of a block in
 * conversions. They clip where those did, at 32767 / 16000 */
#define DL_CLIP 2.0479375f
#define WF_N 512u   /* 11.6 ms stereo analog tape wow & flutter delay line (4 KB) */
#define WF_M (WF_N - 1u)
static float wf_buf[2][WF_N] EN_POOL;

#define FOR_N 1024u /* 23.2 ms stereo pine-forest tree-trunk scatter delay line (8 KB) */
#define FOR_M (FOR_N - 1u)
static float for_buf[2][FOR_N] EN_POOL;

typedef struct {
    uint32_t wf_w, for_w;
    /* Capstan wow (0.37 Hz), irregular cassette flutter (5.9/9.3 Hz), cold-motor wander */
    float wow_ph, flt_ph;
    float wf_l, wf_r, wf_dl, wf_dr; /* wow, flutter and wander in samples of delay, and their step a sample */
    int32_t wf_n;                   /* samples left of that line */
    float wand, wand_d, wand_tgt;   /* the wander at the line's end, its step a sample, where it is heading */
    float wf_amp;                   /* the wow's depth the line was drawn with: Kvlt moves it */
    int32_t wand_cd;
    /* Outdoor pine-forest night-air floor & stereo tree-trunk scatter */
    float air_lfo1, air_lfo2;
    float air_lp_l, air_lp_r, air_hp_l, air_hp_r;
    float air_low_l, air_low_r;
    float for_lp_l, for_lp_r, for_hp_l, for_hp_r;
    /* Cassette ALC squash, head-bump, feedforward hysteresis, cold dropouts, dust crackle */
    float alc_env;
    float bump_l, bump_r;
    float hyst_l, hyst_r;
    float dc_l, dc_r;
    float drop_env_l, drop_env_r, drop_tgt_l, drop_tgt_r;
    int32_t drop_cd, drop_hold;
    float crk_l, crk_r, crk_lp;
} tape_fx_t;
static tape_fx_t tfx;

#define WOW_INC (0.37f * (1.0f / EN_SR))
#define FLT_INC (5.90f * (1.0f / EN_SR))
/* Wow and flutter move at 0.4 to 9 Hz and the wander slower: their eight sines and the wander's filter once in 32
 * samples, and a line between, which is within a hundredth of a sample of the sines computed for every sample */
#define WF_SEG 32
#define WAND_SEG 0.9955297f /* the wander's filter, 0.99986 of the way left a sample, over WF_SEG samples */
/* wow plus flutter of the left or the right channel at these phases, in samples of delay */
EN_RAM_CODE __attribute__((noinline)) static float wf_mod(float wp, float fp, float wow_a, float flt_a, int right)
{
    if (right)
        return wow_a * (sine(wp + 0.06f) + 0.24f * sine(wp * 2.0f + 0.27f)) +
               flt_a * (sine(fp + 0.11f) + 0.38f * sine(fp * 1.576f + 0.21f));
    return wow_a * (sine(wp) + 0.24f * sine(wp * 2.0f + 0.19f)) + flt_a * (sine(fp) + 0.38f * sine(fp * 1.576f));
}

static inline float wf_rd(int ch, uint32_t w, float d, int may_overrun)
{
    int k;
    float f, a, b;
    uint32_t i0, i1;
    if (__builtin_expect(may_overrun, 0)) /* only near the top of Kvlt is the tape too short for the wow */
        d = fm_clampf(d, 1.0f, (float)(WF_N - 3u));
    k = (int)d;
    f = d - (float)k;
    i0 = (w - (uint32_t)k) & WF_M;
    i1 = (i0 - 1u) & WF_M;
    a = wf_buf[ch][i0];
    b = wf_buf[ch][i1];
    return a + (b - a) * f;
}

/* ----------------------------------------------------- harmony & synth --- */
static void scale_set(void) { nsteps = en_scale(pool, steps); }

static void syn_note_off(syn_t *v) /* midi_note is the note the voice turned on, 0 for none */
{
    if (en_playing && v->midi_note)
        midi(0x81, v->midi_note, 0);
    v->midi_note = 0;
}

static void syn_note_on(syn_t *v, int n, uint32_t vel) /* a note-off for each note-on, a note struck again too */
{
    syn_note_off(v);
    if (!en_playing || par[P_SYNTH] <= 0 || arr_syn <= 0.05f)
        return;
    v->midi_note = (uint8_t)n;
    midi(0x91, v->midi_note, vel);
}

static void syn_notes_off(void) /* for a change that leaves the held notes to no later note-off */
{
    int i;
    for (i = 0; i < EN_NSYN; i++)
        syn_note_off(&syn[i]);
}

static void syn_strike(int voice, int midi_note, float vel, uint8_t art)
{
    syn_t *v = &syn[voice & 3];
    v->note = (float)midi_note;
    v->target = (float)midi_note;
    v->env = vel;
    v->att = 0.0f;
    v->chiff = 1.0f;
    v->lead_on = 1;
    v->on = 1;
    if (par[P_SCOL] == SC_PIANO) { /* the recorded note of the note's octave, from its start: it dies away by itself */
        v->pos = 0u;
        v->zone = (uint8_t)(midi_note < 60 ? 0 : midi_note < 72 ? 1 : midi_note < 84 ? 2 : 3);
        v->hp_s += v->lp_s; /* what still rings of the voice's last note falls away from where it is: no step */
        v->lp_s = 0.0f;
    } else if (par[P_SCOL] == SC_SHIMMER)
        v->dec = fm_expf(-6.9f / ((cur_sub == SUB_COSMIC
                                       ? (art == ART_SUST ? 2.60f : art == ART_ACC ? 1.85f : 1.35f)
                                       : 1.85f) * EN_SR));
    else if (par[P_SCOL] == SC_CHOIR)
        v->dec = fm_expf(-6.9f / (2.65f * EN_SR));
    else
        v->dec = fm_expf(-6.9f / ((art == ART_ACC ? 1.40f : 0.85f) * EN_SR));
    syn_note_on(v, midi_note, (uint32_t)(vel * 105.0f));
}

/* A black key's chord on the chord the scale stacks on a degree (as fm1-chord's eight do): for a minor, a
 * major and a diminished chord, its third, its fifth, its seventh and a tone it adds (0: none) */
static const int8_t TY[8][3][4] = {
    {{4, 7, 0, 0}, {3, 7, 0, 0}, {3, 7, 0, 0}},     /* C#4 Turned */
    {{4, 7, 10, 0}, {4, 7, 10, 0}, {4, 7, 10, 0}},  /* D#4 Dominant */
    {{3, 7, 10, 0}, {4, 7, 11, 0}, {3, 6, 10, 0}},  /* F#4 Seventh */
    {{3, 7, 10, 2}, {4, 7, 11, 2}, {3, 6, 10, 0}},  /* G#4 Ninth */
    {{5, 7, 0, 0}, {5, 7, 0, 0}, {5, 7, 0, 0}},     /* A#4 Sus 4 */
    {{2, 7, 0, 0}, {4, 7, 0, 9}, {2, 7, 0, 0}},     /* C#5 Sus 2 */
    {{3, 6, 0, 0}, {3, 6, 0, 0}, {3, 7, 0, 0}},     /* D#5 Dim */
    {{4, 8, 0, 0}, {4, 8, 0, 0}, {4, 8, 0, 0}},     /* F#5 Aug */
};

/* The chord the keys hold takes the black key's type: chord_pcs is the type's chord, and ty_shift moves the scale
 * chord's third and fifth to the type's, the other seventh to its seventh, and a second a semitone under its ninth or
 * its sus 2 up to it, for the notes the riff, the lead, the clean voice and the bass take from the scale */
static void chord_type(void)
{
    int sc[4], r, r3, r5, n = 1, i;
    const int8_t *t;
    for (i = 0; i < 12; i++)
        ty_shift[i] = 0;
    if (key_ty < 0 || live_pull_deg < 0 || en_chord_tones(pool, par[P_ROOT], deg, sc) < 3)
        return;
    r = sc[0];
    r3 = (sc[1] - r + 12) % 12;
    r5 = (sc[2] - r + 12) % 12;
    t = TY[key_ty][r3 == 4 ? 1 : r5 == 6 ? 2 : 0];
    ty_shift[sc[1]] = (int8_t)(t[0] - r3);
    ty_shift[sc[2]] = (int8_t)(t[1] - r5);
    if (t[2])
        ty_shift[(r + 21 - t[2]) % 12] = (int8_t)(t[2] == 10 ? -1 : 1);
    if (t[0] == 2 || t[3] == 2)
        ty_shift[(r + 1) % 12] = 1;
    chord_pcs[n++] = (r + t[0]) % 12;
    if (t[3] != 2) /* a ninth's four voices leave out the fifth, which the guitars' power chords sound */
        chord_pcs[n++] = (r + t[1]) % 12;
    for (i = 2; i < 4; i++)
        if (t[i])
            chord_pcs[n++] = (r + t[i]) % 12;
    chord_pcs[0] = r;
    chord_nt = n;
}

static void syn_retarget(int dom_v_cad)
{
    int from[4], to[4], i, lo = 48 + 12 * par[P_SOCT], hi = 76 + 12 * par[P_SOCT];
    if (lo < 36) lo = 36;
    if (hi > 96) hi = 96;
    chord_nt = en_chord_tones(pool, par[P_ROOT], deg, chord_pcs);
    /* Cure Harmonic Minor i mM7 clash & Phrygian bIII bluesy dom7 -> gleaming celestial major triad! */
    if (par[P_MODE] == MODE_HARM_MIN && deg == 0 && chord_nt >= 4)
        chord_pcs[3] = chord_pcs[0];
    if (par[P_MODE] == MODE_PHRYGIAN && deg == 2 && chord_nt >= 4)
        chord_pcs[3] = chord_pcs[0];
    /* Keep Phrygian Dominant I (E), bII (F) & iv (Am) pure occult Byzantine triads (zero bluesy dom7/mM7 mud!) */
    if ((cur_sub == SUB_HELLENIC || par[P_MODE] == MODE_PHRYG_DOM) &&
        (deg == 0 || deg == 1 || deg == 3) && chord_nt >= 4)
        chord_pcs[3] = chord_pcs[0];
    /* Authentic Swedish / Baroque Major V dominant cadence on bar 4 in Aeolian */
    if (dom_v_cad && par[P_MODE] == MODE_AEOLIAN && deg == 4 && chord_nt >= 2)
        chord_pcs[1] = (chord_pcs[1] + 1) % 12;
    chord_type();

    for (i = 0; i < EN_NSYN; i++)
        from[i] = (int)(syn[i].target + 0.5f);
    en_voice_lead(from, chord_pcs, chord_nt, to, lo, hi);
    for (i = 0; i < EN_NSYN; i++) {
        if (i == 3 && (par[P_SCOL] == SC_CHOIR || (cur_sub == SUB_COSMIC && par[P_SCOL] == SC_SHIMMER)) &&
            syn[3].lead_on && effective_ssel() >= SSEL_INT) {
            en_chord[i] = (uint8_t)to[i];
            continue;
        }
        syn[i].target = (float)to[i];
        en_chord[i] = (uint8_t)to[i];
        if (par[P_SCOL] == SC_ORGAN) {
            syn[i].amp *= 0.55f;
            syn[i].chiff = 0.9f;
        }
        if (par[P_SCOL] != SC_PIANO) {
            if (par[P_SCOL] != SC_CHOIR && !(cur_sub == SUB_COSMIC && par[P_SCOL] == SC_SHIMMER))
                syn[i].note = (float)to[i];
            syn[i].on = 1;
            syn_note_on(&syn[i], to[i], 72);
        }
    }
    if (par[P_SCOL] == SC_PIANO) /* the left hand strikes the chord's root in the octave under middle C, and no lower:
                                  * the lowest recorded note read slower than its own octave is slow and dull */
        syn_strike(0, 48 + 12 * (par[P_SOCT] > 0 ? par[P_SOCT] : 0) + chord_pcs[0], 0.74f, ART_ARP);
    en_chord_root = (uint8_t)chord_pcs[0];
    en_chord_n = (uint8_t)chord_nt;
}

static void bass_to(int pc, int accented)
{
    int n = 36 + ty_note((pc % 12 + 12) % 12 + 12) % 12; /* the root stays: a type moves its third and fifth */
    if (n > 43) n -= 12;
    bass.target = (float)n;
    bass.choked = 0;
    if (accented)
        bass.pluck = 1.0f;
    if (en_playing && bass.midi_note != n) {
        if (bass.midi_note)
            midi(0x82, bass.midi_note, 0);
        if (par[P_BASS] > 0 && arr_bass > 0.05f)
            midi(0x92, (uint32_t)n, 92);
    }
    bass.midi_note = (uint8_t)n;
}

static float step_len; /* the samples of a sixteenth (tempo_set()) */

/* A cry's vowel: the voice's three bands move to one of four mouths, never quite the same twice */
static void voice_vowel(void)
{
    static const float MOUTH[4][3] = {{820.0f, 1250.0f, 2800.0f}, {560.0f, 1900.0f, 2700.0f},
                                      {480.0f, 950.0f, 2750.0f},  {390.0f, 2250.0f, 3250.0f}};
    const float *m = MOUTH[irand(4)];
    svf_coefs(shriek.f1c, m[0] * shriek.mouth * (0.94f + 0.12f * frand()), 0.22f);
    svf_coefs(shriek.f2c, m[1] * shriek.mouth * (0.94f + 0.12f * frand()), 0.22f);
    svf_coefs(shriek.f3c, m[2] * shriek.mouth * (0.94f + 0.12f * frand()), 0.26f);
}

/* A cry takes one of the chord's notes, in the octave from the singer's lowest note (Silencer's from the E above
 * middle C's octave, 659 to 1245 Hz), at least two semitones from the last cry's. (When each phrase
 * started on the riff's first note the voice never changed its pitch. In Silencer's songs the held pitch moves 1.7 to 4.7
 * semitones from one scream to the next, and stays under a semitone in a quarter to a third of them) */
static void voice_note(void)
{
    int n = shriek.note, k;
    for (k = 0; k < 6 && n - shriek.note < 2 && shriek.note - n < 2; k++)
        n = shriek.lo + (chord_pcs[irand(chord_nt > 0 ? chord_nt : 1)] - shriek.lo % 12 + 12) % 12;
    shriek.note = (uint8_t)n;
    shriek.inc_to = mtof((float)n) * (1.0f / EN_SR);
}

/* Cradle's phrase is Dani Filth's: gutturals that take turns with shrieks, sung fast. Measured on the voice of
 * three of his songs, separated from the band: two to three syllables a second; the
 * shriek is two thirds of his voice, at about 1000 to 1270 Hz with four fifths of its power between 800 and
 * 3150 Hz, the guttural at 250 to 500 Hz with half of its power between 300 and 800 Hz; the register changes each
 * 2.4 to 4.7 s of voice, three times in four with no breath. So a cry here is a syllable in one of two throats, on
 * a note of the band's chord that the syllables keep until a breath or a change of register, and one shriek in
 * five is held */
static void filth_cry(float sps)
{
    static const struct {
        uint8_t lo; /* the lowest note of the register's octave: 831 to 1568 Hz, and 262 to 494 Hz */
        float chest, mouth, breath, jitter, dirt, rasp_cut, dull, growl, level;
    } THROAT[2] = {{80, 0.10f, 1.5f, 0.85f, 2.4f, 14.0f, 0.3f, 0.25f, 0.0f, 1.0f},
                   {60, 0.70f, 0.80f, 1.2f, 4.5f, 16.0f, 0.2f, 0.18f, 0.30f, 1.05f}}, *t;
    const int was = shriek.low;
    int len;
    if (!shriek.turn_in) { /* the register changes after 2 to 5 syllables of guttural, 3 to 8 of shriek */
        shriek.low ^= 1u;
        shriek.turn_in = (uint8_t)(shriek.low ? 2 + irand(4) : 3 + irand(6));
    }
    shriek.turn_in--;
    t = &THROAT[shriek.low];
    len = (int)((!shriek.low && !irand(5) ? 1.2f + 1.8f * frand() : 0.2f + 0.35f * frand()) * sps);
    if (len < 2)
        len = 2; /* a phrase's first cry ends a sixteenth early: tick() counts the sixteenth it starts in */
    if (shriek.hold - len < (int)(0.5f * sps))
        len = shriek.hold; /* no room for one more syllable: this one runs to the phrase's end */
    shriek.cry = (uint8_t)len;
    shriek.fall = (uint8_t)(1 + len * 3 / 10);
    shriek.fall_by = fm_expf(-0.05776f * 2.0f * frand() / (float)shriek.fall); /* it falls under two semitones */
    shriek.active = 1;
    shriek.lo = t->lo;
    shriek.chest = t->chest;
    shriek.mouth = t->mouth;
    shriek.breath = t->breath;
    shriek.jitter = t->jitter;
    shriek.dirt = t->dirt;
    shriek.rasp_cut = t->rasp_cut;
    shriek.dull = t->dull;
    shriek.growl = t->growl;
    shriek.tgt = shriek.peak = t->level * (0.7f + 0.3f * frand());
    shriek.rise = 0.001f + 0.001f * frand(); /* 90 % of its level in 25 to 50 ms */
    shriek.crack = 0.0f;
    if (shriek.env < 0.01f)
        shriek.env = 0.01f;
    shriek.waver = 0.01f;
    shriek.trembles = (uint8_t)(len > (int)sps);
    if (!shriek.joined || shriek.low != was) {
        voice_note();
        shriek.inc = shriek.inc_to;
    } else { /* a joined syllable glides back to its run's note: the last one's fall does not carry over */
        shriek.inc_to = mtof((float)shriek.note) * (1.0f / EN_SR);
    }
    voice_vowel();
}

/* Gaze's shriek is Deafheaven's, measured on the voice of two of their songs, separated from the band:
 * it is at 820 to 930 Hz; he shrieks words, a syllable of 0.5 to 2 s each with
 * its own mouth, joined into stretches of 2.2 s in the middle, as long as Silencer's screams and twice Burzum's
 * cries; the pitch is never still and falls through a syllable, a semitone in the middle and up to an octave;
 * its level comes up in a fifth of a second. So a cry here is a syllable: six in ten come with no breath after
 * the last and glide to their note, and each falls 1 to 6 semitones over its last third */
static void deafheaven_cry(float sps)
{
    int len = (int)((0.5f + 1.5f * frand() * frand()) * sps);
    float fall_st = frand();
    if (len < 3)
        len = 3; /* a phrase's first cry ends a sixteenth early: tick() counts the sixteenth it starts in */
    if (shriek.hold - len < (int)(0.6f * sps))
        len = shriek.hold; /* no room for one more syllable: this one runs to the phrase's end */
    shriek.cry = (uint8_t)len;
    shriek.fall = (uint8_t)(1 + len * 3 / 10);
    shriek.fall_by = fm_expf(-0.05776f * (1.0f + 5.0f * fall_st * fall_st) / (float)shriek.fall);
    shriek.active = 1;
    shriek.tgt = shriek.peak = 0.7f + 0.3f * frand();
    shriek.rise = 0.00025f + 0.0003f * frand(); /* 90 % of its level in 95 to 210 ms */
    shriek.growl = 0.0f;
    shriek.crack = irand(5) ? 0.0f : 0.26f + 0.24f * frand();
    if (shriek.env < 0.01f)
        shriek.env = 0.01f;
    shriek.waver = 0.02f;
    shriek.trembles = (uint8_t)irand(2);
    voice_note();
    if (!shriek.joined)
        shriek.inc = shriek.inc_to;
    voice_vowel();
}

/* Cosmic's voice is Mare Cognitum's vocalist's, measured on the voice of three of his songs, separated from the
 * band: he screams words, 1.6 to 2.4 syllables a second, in lines of 2.5 to
 * 4 s that hold one pitch, and between two syllables the level dips 5 to 7 dB. So a phrase here is one line, and
 * a cry is a syllable of it: on the line's note, with a new mouth, and with no breath after the last.
 * Hellenic's is Sakis Tolis's: he barks his words, 3.2 to 3.7 syllables a second, in
 * lines of 1.5 to 1.7 s. The same row of syllables, each of `least` to `least` and `span` seconds and of
 * `fewest` sixteenths or more, with this much of the octave under the note and of the throat itself in it. His
 * pitch moves 4 to 8 semitones within a line where Mare Cognitum's holds: with `moves`, each syllable glides to
 * a note of its own */
static void line_cry(float sps, float least, float span, int fewest, float growl, int moves)
{
    int len = (int)((least + span * frand()) * sps);
    if (!shriek.joined)
        fewest = 2; /* a phrase's first cry ends a sixteenth early: tick() counts the sixteenth it starts in */
    if (len < fewest)
        len = fewest;
    if (shriek.hold - len < (int)(2.5f * least * sps))
        len = shriek.hold; /* no room for two and a half of the shortest syllables: this one runs to the phrase's end */
    shriek.cry = (uint8_t)len;
    shriek.fall = 0; /* a syllable holds its note to its end */
    shriek.active = 1;
    shriek.tgt = shriek.peak = 0.8f + 0.2f * frand();
    shriek.rise = 0.001f + 0.001f * frand(); /* 90 % of its level in 25 to 50 ms */
    shriek.growl = growl;
    shriek.crack = 0.0f;
    if (shriek.env < 0.01f)
        shriek.env = 0.01f;
    shriek.waver = 0.015f;
    shriek.trembles = 0;
    if (!shriek.joined || moves)
        voice_note();
    if (!shriek.joined)
        shriek.inc = shriek.inc_to;
    voice_vowel();
}

/* Gaze's clean voice sings as Deafheaven's does in "Heathen" and "Great Mass of Color":
 * its notes are at 150 to 420 Hz, 220 in the middle; a note lasts a third of a
 * second and there are two a second; from one note to the next it moves a semitone or a tone nine times in ten,
 * and its notes are the scale's more than the chord's (a third of them are among the band's three strongest
 * pitch classes). So a line here walks the scale by steps, a note a quarter of a bar in the middle, from a note
 * of the chord to a note of the chord. */
static int clean_fits(int n, const int *pcs, int count, int off)
{
    int i;
    for (i = 0; i < count; i++)
        if ((n - pcs[i] - off + 120) % 12 == 0)
            return 1;
    return 0;
}

/* the note of the band's chord nearest `from`, in the voice's range */
static int clean_chord_note(int from)
{
    int d;
    for (d = 0; d <= CLEAN_HI - CLEAN_LO; d++) {
        if (from + d <= CLEAN_HI && clean_fits(from + d, chord_pcs, chord_nt, 0))
            return from + d;
        if (from - d >= CLEAN_LO && clean_fits(from - d, chord_pcs, chord_nt, 0))
            return from - d;
    }
    return from;
}

/* the scale's next note from `n`, up or down, or `n` where the voice's range ends */
static int clean_step(int n, int dir)
{
    int m = n;
    do
        m += dir;
    while (m >= CLEAN_LO && m <= CLEAN_HI && nsteps > 0 && !clean_fits(m, steps, nsteps, par[P_ROOT]));
    return (m >= CLEAN_LO && m <= CLEAN_HI) ? m : n;
}

/* the line's next note: `lands` on the chord (a breath's first note and its last), or a step along the scale */
static void clean_note(int lands)
{
    int n = clean.note, len = irand(10), dir, k;
    len = len < 3 ? 2 : len < 9 ? 4 : 8; /* an eighth, a quarter (six in ten) or a half of a bar of four */
    if (clean.breath - len < 3) {
        len = clean.breath; /* no room for one more note: this one runs to the breath's end, and lands */
        lands = 1;
    }
    clean.note_in = (uint8_t)len;
    if (lands) {
        n = clean_chord_note(n);
    } else if ((k = irand(20)) < 15) { /* one step in thirteen notes of twenty, two in two, and the same note in five */
        dir = irand(2) ? 1 : -1;
        if (clean_step(n, dir) == n)
            dir = -dir; /* at an end of the range it turns back */
        for (k = k < 13 ? 1 : 2; k; k--)
            n = clean_step(n, dir);
    }
    if (irand(4))
        clean.dip = 2000; /* a new syllable, three notes in four: the level dips for 45 ms; else the vowel goes on */
    clean.note = (uint8_t)n;
    clean.hz_to = mtof((float)ty_note(n));
}

/* a breath of the clean voice: both singers start their note again, and it lasts 1.2 to 2 s: read two
 * semitones up, a recorded note is 2.5 s long */
static void clean_breath(void)
{
    const float sps = EN_SR / step_len; /* sixteenths a second */
    int len = (int)((1.2f + 0.8f * frand()) * sps);
    if (len < 4)
        len = 4;
    if (clean.hold - len < (int)(1.5f * sps))
        len = clean.hold; /* no room for a pause and one more breath: this one runs to the phrase's end */
    if (len > (int)(2.1f * sps))
        len = (int)(2.1f * sps);
    clean.breath = (uint8_t)len;
    clean.pos[0] = clean.pos[1] = 0u;
    clean.level = 0.75f + 0.25f * frand();
    clean.amp = 0.0f;
    clean.on = 1;
    clean_note(1);
    clean.dip = 0; /* a recorded note has its own start */
    clean.hz = clean.hz_to;
}

/* the clean voice's phrase ends, at its last sixteenth or where the song stops or starts again: the voice dies
 * away in 60 ms (clean_run()) */
static void clean_end(void) { clean.hold = clean.breath = clean.gap = 0; }

/* a sixteenth of the clean voice's phrase: the next note of the breath, or after a pause of two sixteenths and
 * 0.3 s the next breath, where the phrase has a second left for it */
static void clean_sixteenth(void)
{
    const float sps = EN_SR / step_len; /* sixteenths a second */
    if (clean.breath) {
        if (!--clean.breath)
            clean.gap = (uint8_t)(2 + (int)(0.3f * sps));
        else if (!--clean.note_in)
            clean_note(0);
    } else if (clean.gap && !--clean.gap && clean.hold >= (int)sps)
        clean_breath();
}

/* DSBM's phrase is a row of screams with a breath between, as Silencer's voice is. Measured on the voice of three
 * of its songs, separated from the band: a scream lasts 1 to
 * 3.4 s (2 s in the middle) and half of them come under 2 s after the last; its pitch is about 810 Hz and no higher
 * than 1100; it comes up from a semitone under, stays, and over its last third falls 4 to 7 semitones; its level
 * takes a third of a second to come up. Each scream starts on a note of the band's chord (voice_note()) and draws
 * its length, its fall, its swell, its vowel and its throat.
 * Raw's is a row of cries too, as Burzum's voice is in "Det som en gang var", measured the same way:
 * a cry lasts 0.5 to 2.2 s (1.2 s in the middle) and most come under a second after
 * the last; its pitch is about 790 Hz; it stays on its note to the end, where Silencer's falls (one in four falls
 * far), and one in four starts from a fourth or a fifth over its note; its level comes up in 80 to 520 ms.
 * Those are the recording's figures, not what the voice here reads by the same script */
static void voice_cry(void)
{
    const float sps = EN_SR / step_len; /* sixteenths a second */
    const int burzum = shriek.singer == SING_BURZUM;
    float fall_st;
    int len;
    if (shriek.singer == SING_FILTH) {
        filth_cry(sps);
        return;
    }
    if (shriek.singer == SING_DEAFHEAVEN) {
        deafheaven_cry(sps);
        return;
    }
    if (shriek.singer == SING_COGNITUM) {
        line_cry(sps, 0.2f, 0.5f, 2, 0.0f, 0);
        return;
    }
    if (shriek.singer == SING_TOLIS) {
        line_cry(sps, 0.12f, 0.2f, 1, 0.27f, 1);
        return;
    }
    len = (int)((burzum ? 0.6f + 1.2f * frand() : 1.2f + 2.2f * frand()) * sps);
    if (shriek.hold - len < (int)((burzum ? 1.3f : 1.4f) * sps))
        len = shriek.hold; /* no room for a breath and one more cry: this one runs to the phrase's end */
    shriek.cry = (uint8_t)len;
    shriek.fall = (uint8_t)(1 + len * 3 / 10);
    shriek.active = 1;
    /* the semitones it falls in all: Silencer's 3 to 9, Burzum's under 2, and 5 to 10 in one cry of four */
    fall_st = !burzum ? 3.0f + 6.0f * frand() : irand(4) ? 2.0f * frand() : 5.0f + 5.0f * frand();
    shriek.fall_by = fm_expf(-0.05776f * fall_st / (float)shriek.fall);
    shriek.tgt = shriek.peak = 0.7f + 0.3f * frand();
    if (burzum) {
        shriek.rise = 0.0002f + 0.0008f * frand(); /* 90 % of its level in 50 to 260 ms */
        shriek.growl = 0.0f;
        shriek.crack = irand(4) ? 0.0f : 0.26f + 0.24f * frand();
    } else {
        shriek.rise = 0.00012f + 0.0006f * frand() * frand(); /* 90 % of its level in 70 to 430 ms */
        shriek.growl = irand(4) ? 0.0f : 0.25f; /* one in four is forced: the octave under the note is heard in it */
        shriek.crack = 0.0f;
    }
    if (shriek.env < 0.01f)
        shriek.env = 0.01f;
    shriek.waver = burzum ? 0.03f : 0.004f;
    shriek.trembles = (uint8_t)irand(2);
    voice_note();
    shriek.inc = shriek.inc_to;
    voice_vowel();
}

/* a sixteenth of a singer's phrase: the cry that sounds falls at its end or trembles more and more, and stops for a
 * breath of 0.3 to 0.9 s; after the breath, the next. Dani Filth sings with few breaths (three of his changes of
 * register in four come with none), so Cradle's next syllable comes with none seven times in ten, after a
 * sixteenth in which the level dips, and its breath is 0.25 to 0.5 s. Deafheaven's syllables are joined the
 * same way six times in ten (deafheaven_cry()).
 * shortcut: the dip is a whole sixteenth, 14 dB deep at 220 BPM and a short breath under 100 BPM; upgrade if
 * Cradle's voice or Gaze's shriek is heard to stutter at a slow Tempo */
static void voice_sixteenth(void)
{
    if (shriek.cry) {
        if (!--shriek.cry) {
            shriek.tgt = 0.0f;
            shriek.joined = (shriek.singer == SING_FILTH && irand(10) < 7) ||
                            (shriek.singer == SING_DEAFHEAVEN && irand(10) < 6) ||
                            shriek.singer == SING_COGNITUM || shriek.singer == SING_TOLIS;
            shriek.gap = (uint8_t)(shriek.joined ? 1
                                   : 1 + (int)((shriek.singer == SING_FILTH ? 0.25f + 0.25f * frand() : 0.3f + 0.5f * frand()) *
                                               EN_SR / step_len));
        } else if (shriek.cry <= shriek.fall)
            shriek.inc_to *= shriek.fall_by;
        else if (shriek.trembles && shriek.waver < 0.05f)
            shriek.waver += 0.05f * step_len * (1.0f / EN_SR); /* a semitone wide after a second */
        else if (irand(100) < 4) {
            /* it cracks: a fourth to a fifth over its note for a moment. Drawn for every singer, so that each
             * preset's songs keep their draws, and heard in the ones that crack (SING_THROAT) */
            const float crack = 0.26f + 0.24f * frand();
            if (shriek.cracks)
                shriek.crack = crack;
        }
    } else if (shriek.gap && !--shriek.gap)
        voice_cry();
}

#ifdef EN_HOST
float en_test_crack(int *cry)
{
    *cry = shriek.cry;
    return shriek.crack;
}
#endif

/* A singer's throat and phrase, set when a phrase starts (shriek_trigger()): the lowest note of its octave; how
 * much of its lowest vowel band is in it, how far up its three vowel bands are moved, how much breath, how far
 * the noise moves its pitch, how hard it is driven into the clipper and the share of that between two rasps, and
 * the top taken off after it (1: none); how fast its rasp turns, `rasp_hz` and up to `rasp_span` more, and its
 * waver, `waver_hz` and up to 1.5 Hz more; the sixteenths of a phrase, `hold` and up to `hold_span` less one more
 * (counted in sixteenths, so at any tempo); the seconds its voice takes to die away; and whether its pitch
 * cracks within a cry (voice_sixteenth()). Lover's alone does: the code was Lover's before every preset had a
 * singer, and that voice was kept with it. A cry that starts cracked is its singer's own (voice_cry(),
 * deafheaven_cry()) and not this column's */
static const struct sing_throat {
    uint8_t lo;
    float chest, mouth, breath, jitter, dirt, rasp_cut, dull, rasp_hz, rasp_span, waver_hz;
    uint8_t hold, hold_span;
    float die_s;
    uint8_t cracks;
} SING_THROAT[] = {
    /* Raw's is Burzum's wail in "Det som en gang var", set to the same measures of it
     * and told from Silencer's by them: nine tenths of its power is between 620 and
     * 1790 Hz and 1 % over 3150 (Silencer's 9 %), a quarter between 300 and 800 (a seventh), and its level moves
     * by an eighth with its rasp. So: the octave from the D above middle C's octave (587 to 1109 Hz), a mouth no
     * smaller than a speaker's, the top taken off from 1.2 kHz, and a clipper driven so little between two rasps
     * that the level falls there. A phrase of two and a half bars */
    [SING_BURZUM] = {74, 0.12f, 0.95f, 0.8f, 1.8f, 12.0f, 0.3f, 0.16f, 5.0f, 12.0f, 5.0f, 36, 9, 0.3f, 0},
    /* DSBM's is the screams of someone in despair, pitched much higher, as Silencer's are:
     * a row of screams (voice_cry()). What
     * makes it a throat and not an oscillator is measured there too: the pitch is never steady (it moves 10 cents
     * from one 6 ms to the next), the tones between its harmonics are 15 to 19 dB under them, and nine tenths of
     * its power is between 500 and 3150 Hz. So: a noise moves its pitch, little breath, a clipper driven far less
     * hard than the first howl's, and the top taken off after it. A phrase of about two bars */
    [SING_SILENCER] = {76, 0.10f, 1.5f, 0.4f, 0.8f, 14.0f, 0.6f, 0.42f, 38.0f, 30.0f, 4.5f, 28, 9, 0.3f, 1},
    /* Cradle's is Dani Filth's: each cry sets its register's throat (filth_cry()). A phrase of about three bars */
    [SING_FILTH] = {0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 4.0f, 5.0f, 42, 7, 0.3f, 0},
    /* Gaze's is Deafheaven's shriek: two thirds to seven tenths of its power
     * between 800 and 3150 Hz, a quarter between 300 and 800 and 1 to 5 % over 3150. So: the octave from the E
     * flat an octave and a third over middle C (622 to 1175 Hz), and Burzum's throat with more of its lowest
     * vowel band and a little more of the top */
    [SING_DEAFHEAVEN] = {75, 0.25f, 1.0f, 0.6f, 1.6f, 13.0f, 0.4f, 0.26f, 8.0f, 14.0f, 5.0f, 38, 7, 0.3f, 0},
    /* Cosmic's is Mare Cognitum's vocalist's: a scream with more breath than
     * tone in it (a pitch is found in half of its frames, in four fifths of Burzum's), three fifths to seven
     * tenths of its power between 800 and 3150 Hz, most of that from 800 to 1600 Hz, and a fifth between 300 and
     * 800. So: the octave from the F sharp an octave and a half over middle C (740 to 1397 Hz), more breath than
     * any other throat here, a mouth a little larger than a speaker's, much of its lowest vowel band, and the
     * top taken off from 1.2 kHz. It dies away in 0.8 s: between two syllables it dips 7 dB, not 18, and a
     * line's end is 20 dB down a quarter of a second after it, as his is */
    [SING_COGNITUM] = {78, 0.4f, 0.9f, 1.8f, 1.8f, 12.0f, 0.45f, 0.17f, 2.0f, 8.0f, 5.0f, 32, 9, 0.8f, 0},
    /* Hellenic's is Sakis Tolis's of Rotting Christ: a low rasp, three quarters to
     * five sixths of it with more power under 800 Hz than over, most of all in the third-octave bands at 500 and
     * 630 Hz, and a pitch found in half of its frames, at 330 to 430 Hz. So: the octave from the C sharp over
     * middle C (277 to 523 Hz), half of its lowest vowel band, more breath than any throat here but Cosmic's,
     * and the top taken off a little higher than Burzum's. A phrase is one line of 11 to 14 sixteenths, under
     * a bar. It dies away in half a second, 20 dB in a sixth of one: between two syllables it dips 8 to 10 dB,
     * as his does, and the script that read his lines 20 dB down 0.13 to 0.23 s after their end reads 0.13 s */
    [SING_TOLIS] = {61, 0.50f, 1.15f, 1.4f, 3.0f, 16.0f, 0.2f, 0.23f, 2.0f, 4.0f, 5.0f, 12, 4, 0.5f, 0},
};

static void shriek_trigger(void)
{
    const struct sing_throat *t;
    if (shriek_vol < 0.002f || arr_shk < 0.05f || en_frozen)
        return;
    if (shriek.hold)
        return; /* a phrase that is held is not cut short by the next one, in one of its breaths either */
    if (clean.hold)
        return; /* nor does any band's voice start over Gaze's clean phrase, in a passage out of Gaze either */
    /* no voice of Gaze's in an INTRO, which is not one of the heavy sections, nor of Cosmic's, whose singer
     * never sings where the band plays low */
    if ((SINGER[cur_sub] == SING_DEAFHEAVEN || SINGER[cur_sub] == SING_COGNITUM) && !(SUNG[SINGER[cur_sub]] >> sec & 1u))
        return;
    /* Gaze's two voices: each has its sections, and never both at once. A clean phrase of about two and a half
     * bars, in breaths of 1.2 to 2 s */
    if (SINGER[cur_sub] == SING_DEAFHEAVEN && (SUNG_CLEAN >> sec & 1u)) {
        clean.hold = (uint8_t)(38 + irand(7));
        clean.note = (uint8_t)(CLEAN_LO + irand(CLEAN_HI - CLEAN_LO + 1));
        clean_breath();
        return;
    }
    /* The band's voice, above the band and dirty: a phrase of its singer's length (one cry of under a bar in an
     * INTRO that has one in its last bar, so it ends where the VERSE begins). No two are alike: each draws how
     * fast its throat rasps, and each of its cries its note, its length and its level */
    shriek.active = 1;
    shriek.env = 0.01f;
    shriek.vib = 0.0f;
    shriek.singer = SINGER[cur_sub];
    t = &SING_THROAT[shriek.singer];
    (void)frand(); /* a phrase drew its level here before each cry drew its own: Lover's songs keep their draws */
    shriek.hold = (uint8_t)(sec == SEC_INTRO ? 14 : t->hold + irand(t->hold_span));
    shriek.cry = shriek.gap = shriek.joined = 0;
    shriek.dec = fm_expf(-6.9f / (t->die_s * EN_SR));
    shriek.lo = t->lo;
    shriek.chest = t->chest;
    shriek.mouth = t->mouth;
    shriek.breath = t->breath;
    shriek.jitter = t->jitter;
    shriek.dirt = t->dirt;
    shriek.rasp_cut = t->rasp_cut;
    shriek.dull = t->dull;
    shriek.cracks = t->cracks;
    shriek.rasp_hz = t->rasp_hz + t->rasp_span * frand();
    shriek.waver_hz = t->waver_hz + 1.5f * frand();
    shriek.pitch_bend = -0.06f - 0.06f * frand();
    shriek.pan_l = irand(2) ? 0.74f : 0.46f;
    shriek.pan_r = (shriek.pan_l > 0.5f) ? 0.46f : 0.74f;
    voice_cry();
}

/* ------------------------------------------- active phrase selectors --- */
static const bm_phrase_t *active_gtr_phrase(uint8_t sbar)
{
    if (sec >= SEC_BUILDUP)
        return det_of(sec)->gtr;
    switch (effective_rsel()) {
    case RSEL_INT: return &song.gtr[PH_INT];
    case RSEL_V1:  return &song.gtr[PH_V1];
    case RSEL_V12: return ((sbar & 4u) == 0u) ? &song.gtr[PH_V1] : &song.gtr[PH_V2];
    case RSEL_BR:  return &song.gtr[PH_BR];
    case RSEL_CH:  return &song.gtr[PH_CH];
    case RSEL_BL:  return &song.gtr[PH_BL];
    case RSEL_BK:  return &song.gtr[PH_BK];
    case RSEL_DR:  return &song.gtr[PH_DR];
    case RSEL_OUT: return &song.gtr[PH_OUT];
    default:       return 0;
    }
}

static const bm_phrase_t *active_syn_phrase(uint8_t sbar)
{
    if (sec >= SEC_BUILDUP)
        return det_of(sec)->syn;
    switch (effective_ssel()) {
    case SSEL_INT:     return &song.syn[SPH_INT];
    case SSEL_MAIN:    return &song.syn[SPH_MAIN];
    case SSEL_CH:      return &song.syn[SPH_CH];
    case SSEL_BR:      return &song.syn[SPH_BR];
    case SSEL_MAIN_CH: return ((sbar & 4u) == 0u) ? &song.syn[SPH_MAIN] : &song.syn[SPH_CH];
    default:           return 0;
    }
}

static void swap_bytes(void *a, void *b, unsigned n)
{
    uint8_t *p = a, *q = b, t;
    while (n--)
        t = *p, *p++ = *q, *q++ = t;
}

static void kept_swap(void) /* what is kept aside and what the song has in its place change places */
{
    int i;
    for (i = 0; i < (int)(sizeof kept.at / sizeof kept.at[0]); i++)
        if (kept.at[i])
            swap_bytes(kept.at[i], &kept.ph[i], sizeof kept.ph[i]);
    swap_bytes(song.alt4, kept.alt4, sizeof kept.alt4);
    swap_bytes(&song.arch_v1, &kept.arch_v1, 1u);
    swap_bytes(&song.harm_mode, &kept.harm_mode, 1u);
    swap_bytes(&song.arp_pat_id, &kept.arp_pat_id, 1u);
}

/* A preset passage has ended, at its last bar line or at a stop: the song is written again as a new song of
 * the preset that plays, in the order of sections it has. The section that plays goes on as it is, and
 * section_advance() gives it its new writing when the song leaves it. The INTRO's style stays, which an
 * INTRO that plays is arranged by */
static void song_restyle(void)
{
    const uint8_t intro_style = song.intro_style;
    const uint8_t sub = cur_sub;
    uint8_t arr[SEC_BUILDUP];
    const int room = (int)(sizeof kept.at / sizeof kept.at[0]);
    int n = 0, i, j;
    if (song_sub == cur_sub) /* PRESETS came back to the preset the song is written in */
        return;
    /* what any of the bands plays in this section, not only the one that plays now: PRESETS turned again
     * before the section ends hands it to another band, which reads other riffs (Raw no line).
     * The tables give a section two riffs and four lines at most; one past `room` would not be kept */
    for (i = 0; i < room; i++)
        kept.at[i] = 0;
    for (cur_sub = 0; cur_sub < EN_NSUBGENRES; cur_sub++) {
        bm_phrase_t *const ph[4] = {(bm_phrase_t *)active_gtr_phrase(0), (bm_phrase_t *)active_gtr_phrase(4),
                                    (bm_phrase_t *)active_syn_phrase(0), (bm_phrase_t *)active_syn_phrase(4)};
        for (i = 0; i < 4; i++) {
            for (j = 0; j < n && kept.at[j] != ph[i]; j++)
                ;
            if (ph[i] && j == n && n < room)
                kept.at[n++] = ph[i];
        }
    }
    cur_sub = sub;
    kept_swap(); /* the section's writing aside, */
    form_kept = 1u; /* set at the turn already, unless the band changed while stopped and no new song followed */
    for (i = 0; i < SEC_BUILDUP; i++) /* the arrangements stay too: the new band plays its rows of the same numbers */
        arr[i] = song.arr[i];
    song_compose(cur_sub);
    for (i = 0; i < SEC_BUILDUP; i++)
        song.arr[i] = arr[i];
    kept_swap(); /* and back into the song: the new one waits */
    kept.on = 1u;
    song.intro_style = intro_style;
}

static void phrase_prepare(uint8_t sbar)
{
    int second_pass = (sbar >= 4u);
    cur_var.transpose_deg = 0;
    cur_var.oct_shift = 0;
    cur_var.use_alt_bar4 = 0;
    cur_var.ornament_bar = 0xFFu;

    if ((second_pass || song_cycle > 0u) && (sec == SEC_CHORUS || sec == SEC_BLAST) && chaos_f > 0.28f &&
        frand() < chaos_f * 0.55f)
        cur_var.oct_shift = 1;
    /* Only fire Verse alt4[0] on PH_V2 passes ((sbar & 4u) != 0u) so bar-3 chord always locks! A VERSE that
     * plays its first riff alone (DSBM's) has none, and repeats the riff as it is */
    if (second_pass && (sec == SEC_CHORUS || (sec == SEC_VERSE && (sbar & 4u) != 0u && arr_row(sec)->rsel == RSEL_V12)) &&
        frand() < 0.35f + 0.50f * chaos_f)
        cur_var.use_alt_bar4 = 1;
    if (chaos_f > 0.55f && sec != SEC_INTRO && sec != SEC_OUTRO && frand() < (chaos_f - 0.50f) * 0.55f)
        cur_var.ornament_bar = (uint8_t)irand(3);
}

static void publish_bar_riff(const bm_phrase_t *gp, const bm_phrase_t *sp, uint8_t bidx)
{
    const bm_phrase_t *src = gp ? gp : sp;
    int i, last = 0;
    for (i = 0; i < EN_NRIFF; i++) {
        bm_ev_t ev = src ? src->st[bidx & 3u][i] : XX;
        uint8_t art = EV_ART(ev);
        if (art == ART_REST)
            en_riff_step[i] = -128;
        else if (art == ART_TIE)
            en_riff_step[i] = (int8_t)last;
        else {
            last = EV_DEG(ev);
            en_riff_step[i] = (int8_t)last;
        }
    }
}

/* ------------------------------------------- 14-groove cellar BM drums --- */
static int resolve_dgroove(void)
{
    int dg = arr_row(sec)->dgroove; /* the beat the section's arrangement names */
    if (dg != DG_NONE && sec == SEC_VERSE && par[P_DSTYLE] != PIECES[cur_sub].v[P_DSTYLE]) {
        static const uint8_t DS_TO_DG[EN_NDSTYLE] = {
            DG_TRAD_BLAST, DG_SKANK_RAW, DG_DBEAT_WAR, DG_DOOM_DSBM, DG_GALLOP_MEL, DG_RITUAL
        };
        dg = DS_TO_DG[(unsigned)par[P_DSTYLE] < EN_NDSTYLE ? par[P_DSTYLE] : 0];
    }
    return dg;
}

static int groove_to_kit(int dg)
{
    switch (dg) {
    case DG_TRAD_BLAST: case DG_HAMMER_BLAST: case DG_BOMB_BLAST: return DS_BLAST;
    case DG_SKANK_RAW: case DG_THRASH_1ST: return DS_SKANK;
    case DG_DBEAT_WAR: case DG_BREAK_SYNC: return DS_DBEAT;
    case DG_DOOM_DSBM: case DG_HALF_ANTHEM: case DG_HELLENIC_TRIBAL: return DS_DOOM;
    case DG_GALLOP_MEL: case DG_POSTROCK_GAZE: case DG_HELLENIC_MARCH: return DS_GALLOP;
    case DG_WRITTEN: return det_of(sec)->kit;
    default: return DS_RITUAL;
    }
}

static void drum_fire(int d, float vel, int kit, int tom_idx)
{
    drum_t *v = &drum[d];
    int gaze = is_gaze_ctx();
    v->on = 1; v->amp = vel; v->att = 0.0f;
    v->tom_mode = 0; v->gong_mode = 0;
    v->rev_s = 0.0f; v->sub_g = 0.0f; v->room_s = 1.0f;

    switch (d) {
    case 0: /* Deep Chest-Thumping Kick */
        v->ph = 0.0f; v->w_amp = vel;
        if (kit == DS_RITUAL) {
            v->inc = 108.0f * (1.0f / EN_SR); v->inc_end = 48.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0018f;
            v->adec = fm_expf(-6.9f / (0.360f * EN_SR));
            v->w_dec = fm_expf(-6.9f / (0.015f * EN_SR));
            svf_coefs(v->c, 320.0f, 0.85f);
            v->sub_g = 0.72f; v->rev_s = 0.34f; v->room_s = 1.05f;
        } else if (kit == DS_DOOM) {
            v->inc = 165.0f * (1.0f / EN_SR); v->inc_end = 40.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0032f;
            v->adec = fm_expf(-6.9f / (0.310f * EN_SR));
            v->w_dec = fm_expf(-6.9f / (0.0075f * EN_SR));
            svf_coefs(v->c, 1450.0f, 0.68f);
            v->sub_g = 0.86f; v->rev_s = 0.24f; v->room_s = 1.15f;
        } else if (gaze) {
            v->inc = 172.0f * (1.0f / EN_SR); v->inc_end = 43.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0040f;
            v->adec = fm_expf(-6.9f / (0.215f * EN_SR));
            v->w_dec = fm_expf(-6.9f / (0.0060f * EN_SR));
            svf_coefs(v->c, 1850.0f, 0.65f);
            v->sub_g = 0.76f; v->rev_s = 0.16f; v->room_s = 1.00f;
        } else if (kit == DS_GALLOP) {
            v->inc = 190.0f * (1.0f / EN_SR); v->inc_end = 45.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0054f;
            v->adec = fm_expf(-6.9f / (0.155f * EN_SR));
            v->w_dec = fm_expf(-6.9f / (0.0048f * EN_SR));
            svf_coefs(v->c, 2600.0f, 0.58f);
            v->sub_g = 0.68f; v->rev_s = 0.12f; v->room_s = 0.90f;
        } else if (kit == DS_DBEAT) {
            v->inc = 176.0f * (1.0f / EN_SR); v->inc_end = 44.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0044f;
            v->adec = fm_expf(-6.9f / (0.195f * EN_SR));
            v->w_dec = fm_expf(-6.9f / (0.0055f * EN_SR));
            svf_coefs(v->c, 1950.0f, 0.64f);
            v->sub_g = 0.80f; v->rev_s = 0.16f; v->room_s = 1.10f;
        } else { /* Raw / Blast / Skank */
            v->inc = 182.0f * (1.0f / EN_SR); v->inc_end = 42.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0048f;
            v->adec = fm_expf(-6.9f / (0.165f * EN_SR));
            v->w_dec = fm_expf(-6.9f / (0.0052f * EN_SR));
            svf_coefs(v->c, 2300.0f, 0.60f);
            v->sub_g = 0.74f; v->rev_s = 0.14f; v->room_s = 1.00f;
        }
        kick_duck_env = fm_maxf(kick_duck_env, vel);
        break;

    case 1: /* Deep Cavern Snare OR Thunderous Descending Fill Toms */
        v->ph = 0.0f;
        if (tom_idx > 0) {
            static const float T_HI[3]  = {160.0f, 122.0f, 92.0f};
            static const float T_LO[3]  = {95.0f,  68.0f,  48.0f};
            static const float T_DEC[3] = {0.220f, 0.280f, 0.360f};
            int ti = (tom_idx - 1) % 3;
            v->tom_mode = (uint8_t)(ti + 1); /* 1=rack L, 2=mid C, 3=floor R */
            v->inc = T_HI[ti] * (1.0f / EN_SR); v->inc_end = T_LO[ti] * (1.0f / EN_SR);
            v->pitch_rate = 0.0028f;
            v->adec = fm_expf(-6.9f / (T_DEC[ti] * EN_SR));
            v->w_amp = vel * 0.70f;
            v->w_dec = fm_expf(-6.9f / (0.011f * EN_SR));
            svf_coefs(v->c, 760.0f, 0.65f);
            v->sub_g = 0.55f; v->rev_s = 0.34f; v->room_s = 1.35f;
        } else if (gaze) {
            v->inc = 202.0f * (1.0f / EN_SR); v->inc_end = 150.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0034f;
            v->adec = fm_expf(-6.9f / (0.135f * EN_SR));
            v->w_amp = vel * 0.96f;
            v->w_dec = fm_expf(-6.9f / (0.225f * EN_SR));
            svf_coefs(v->c, 1350.0f, 0.70f); svf_coefs(v->c2, 2350.0f, 0.76f);
            v->sub_g = 0.50f; v->rev_s = 0.38f; v->room_s = 1.35f;
        } else if (kit == DS_DOOM) {
            v->inc = 178.0f * (1.0f / EN_SR); v->inc_end = 128.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0026f;
            v->adec = fm_expf(-6.9f / (0.185f * EN_SR));
            v->w_amp = vel * 1.05f;
            v->w_dec = fm_expf(-6.9f / (0.310f * EN_SR));
            svf_coefs(v->c, 1050.0f, 0.68f); svf_coefs(v->c2, 1850.0f, 0.74f);
            v->sub_g = 0.64f; v->rev_s = 0.45f; v->room_s = 1.45f;
        } else if (kit == DS_GALLOP) {
            v->inc = 212.0f * (1.0f / EN_SR); v->inc_end = 158.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0038f;
            v->adec = fm_expf(-6.9f / (0.110f * EN_SR));
            v->w_amp = vel;
            v->w_dec = fm_expf(-6.9f / (0.175f * EN_SR));
            svf_coefs(v->c, 1400.0f, 0.66f); svf_coefs(v->c2, 2400.0f, 0.72f);
            v->sub_g = 0.48f; v->rev_s = 0.30f; v->room_s = 1.25f;
        } else if (kit == DS_DBEAT) {
            v->inc = 190.0f * (1.0f / EN_SR); v->inc_end = 138.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0035f;
            v->adec = fm_expf(-6.9f / (0.130f * EN_SR));
            v->w_amp = vel * 1.04f;
            v->w_dec = fm_expf(-6.9f / (0.205f * EN_SR));
            svf_coefs(v->c, 1100.0f, 0.68f); svf_coefs(v->c2, 2050.0f, 0.72f);
            v->sub_g = 0.58f; v->rev_s = 0.32f; v->room_s = 1.40f;
        } else { /* Raw / Blast / Skank */
            v->inc = 200.0f * (1.0f / EN_SR); v->inc_end = 144.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0036f;
            v->adec = fm_expf(-6.9f / (0.120f * EN_SR));
            v->w_amp = vel * 1.02f;
            v->w_dec = fm_expf(-6.9f / (0.185f * EN_SR));
            svf_coefs(v->c, 1200.0f, 0.68f); svf_coefs(v->c2, 2150.0f, 0.74f);
            v->sub_g = 0.54f; v->rev_s = 0.34f; v->room_s = 1.38f;
        }
        break;

    case 2: /* Dark Hammered Bronze Ride / Open Hi-Hat */
        {
            int k;
            float dec_s = gaze ? 0.165f : (kit == DS_DOOM) ? 0.210f : (kit == DS_DBEAT) ? 0.125f :
                          (kit == DS_GALLOP) ? 0.095f : 0.072f;
            for (k = 0; k < 6; k++)
                v->mph[k] = rnd() & 0xFFFFFF00u; /* where frand() started it: 24 bits of a period */
            v->adec = fm_expf(-6.9f / (dec_s * EN_SR));
            svf_coefs(v->c, 3400.0f + 2000.0f * cym_tone + 650.0f * vel, 0.68f);
            v->rev_s = gaze ? 0.26f : 0.16f;
            v->room_s = 0.85f;
        }
        break;

    default: /* Dark Trashy Washed-Out Bronze Crash OR the Ritual kit's Deep Gong */
        if (kit == DS_RITUAL) {
            v->gong_mode = 1; v->ph = 0.0f;
            v->adec = fm_expf(-6.9f / (2.15f * EN_SR));
            v->rev_s = 0.52f; v->room_s = 0.90f;
        } else {
            int k;
            float dec_s = (gaze || kit == DS_DOOM) ? 1.35f : (kit == DS_DBEAT) ? 0.78f : 0.92f;
            for (k = 0; k < 6; k++)
                v->mph[k] = rnd() & 0xFFFFFF00u; /* where frand() started it: 24 bits of a period */
            v->adec = fm_expf(-6.9f / (dec_s * EN_SR));
            svf_coefs(v->c, 2400.0f + 1600.0f * cym_tone + 550.0f * vel, 0.56f);
            v->rev_s = gaze ? 0.46f : 0.34f;
            v->room_s = 1.05f;
        }
        break;
    }
    if (cur_sub == SUB_COSMIC) {
        if (d == 0) {
            /* Darkspace mechanical sub-orbital trigger kick */
            v->inc = 210.0f * (1.0f / EN_SR); v->inc_end = 42.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0062f;
            v->adec = fm_expf(-6.9f / ((kit == DS_DOOM ? 0.260f : 0.145f) * EN_SR));
            svf_coefs(v->c, 3100.0f, 0.52f);
            v->sub_g = 0.82f; v->rev_s = 0.26f; v->room_s = 0.85f;
        } else if (d == 1 && tom_idx == 0) {
            /* Sterile, icy, cavern-drenched cyber/Darkspace snare */
            v->inc = 218.0f * (1.0f / EN_SR); v->inc_end = 162.0f * (1.0f / EN_SR);
            v->pitch_rate = 0.0044f;
            v->adec = fm_expf(-6.9f / (0.115f * EN_SR));
            v->w_dec = fm_expf(-6.9f / (0.215f * EN_SR));
            svf_coefs(v->c, 1550.0f, 0.62f); svf_coefs(v->c2, 2950.0f, 0.68f);
            v->sub_g = 0.46f; v->rev_s = 0.56f; v->room_s = 1.05f;
        } else if (d == 2) {
            v->rev_s = 0.34f; v->adec = fm_expf(-6.9f / (0.145f * EN_SR));
        } else if (d == 3 && !v->gong_mode) {
            v->rev_s = 0.58f; v->adec = fm_expf(-6.9f / (1.55f * EN_SR));
        }
    } else if (cur_sub == SUB_HELLENIC) {
        if (d == 0) {
            v->sub_g = 0.84f; v->rev_s = 0.20f; v->room_s = 1.20f;
        } else if (d == 1 && tom_idx > 0) {
            /* Deep, booming, stone-temple Aegean war toms */
            static const float HT_DEC[3] = {0.255f, 0.325f, 0.420f};
            int ti = (tom_idx - 1) % 3;
            v->adec = fm_expf(-6.9f / (HT_DEC[ti] * EN_SR));
            v->sub_g = 0.68f; v->rev_s = 0.44f; v->room_s = 1.50f;
        } else if (d == 1) {
            /* Fat warm 90s Athens heavy-metal snare */
            v->inc = 192.0f * (1.0f / EN_SR); v->inc_end = 136.0f * (1.0f / EN_SR);
            v->sub_g = 0.60f; v->rev_s = 0.42f; v->room_s = 1.48f;
        } else if (d == 3) {
            v->rev_s = 0.40f;
        }
    }
    en_drum_glow[d] = 1.0f;
    if (par[P_DRUMS] > 0 && arr_drm > 0.05f) {
        midi(0x99, v->gm, (uint32_t)(fm_clampf(vel, 0.1f, 1.0f) * 115.0f));
        midi(0x89, v->gm, 0);
    }
}

static void intro_drum_masks(uint8_t bidx, int is_pickup, int *eff_kit, uint16_t m[EN_NDRUM])
{
    const bm_intro_t *is = intro_spec();
    uint8_t ib = bidx & 3u;
    m[0] = m[1] = m[2] = m[3] = 0u;
    *eff_kit = par[P_DSTYLE];

    if (is->drm_b[ib] == 0u && !is_pickup)
        return;

    switch (is->idrm) {
    case IDRM_SILENT:
        break;
    case IDRM_DOOM_STOMP:
        /* Gaze's sections play a slow beat on the doom kit (groove_to_kit); no INTRO of its first six has the stomp */
        *eff_kit = (cur_sub == SUB_RAW || cur_sub == SUB_GAZE) ? DS_DOOM : par[P_DSTYLE];
        if (ib == 0u)      { m[0] = 0x0001u; m[1] = 0x0100u; m[3] = 0x0001u; }
        else if (ib == 1u) { m[0] = 0x0101u; m[2] = 0x0101u; }
        else if (ib == 2u) { m[0] = 0x0101u; m[1] = 0x0100u; m[3] = 0x0001u; }
        else               { m[0] = 0x0001u; m[3] = 0x0001u; }
        break;
    case IDRM_TOM_MARCH:
        *eff_kit = (cur_sub == SUB_HELLENIC) ? DS_DOOM : par[P_DSTYLE];
        if (ib == 0u)      { m[0] = 0x0101u; m[1] = 0x1111u; }
        else if (ib == 1u) { m[0] = 0x0501u; m[1] = 0x5111u; }
        else if (ib == 2u) { m[0] = 0x1111u; m[1] = 0x5555u; m[3] = 0x0001u; }
        else               { m[0] = 0x0011u; m[1] = 0x0055u; }
        break;
    case IDRM_SNARE_BUILD:
        *eff_kit = DS_BLAST;
        if (cur_sub == SUB_COSMIC && ib == 0u)      { m[0] = 0x1111u; m[2] = 0x5555u; }
        else if (cur_sub == SUB_COSMIC && ib == 1u) { m[0] = 0x5555u; m[1] = 0x0100u; m[2] = 0x5555u; }
        else if (ib == 2u) { m[0] = (cur_sub == SUB_COSMIC) ? 0xFFFFu : 0x0101u; m[1] = 0x1010u; m[2] = 0x5555u; m[3] = 0x0001u; }
        else if (ib == 3u) { m[0] = (cur_sub == SUB_COSMIC) ? 0x00FFu : 0x0001u; m[1] = 0x0055u; m[3] = 0x0001u; }
        break;
    case IDRM_CYM_SWELL:
        *eff_kit = par[P_DSTYLE];
        if (ib == 0u)      { m[0] = 0x0001u; m[3] = 0x0001u; }
        else if (ib == 1u) { m[2] = 0x1111u; }
        else if (ib == 2u) { m[0] = 0x0101u; m[2] = 0x5555u; m[3] = 0x0001u; }
        else               { m[0] = 0x0001u; m[2] = 0x0055u; }
        break;
    case IDRM_WAR_COUNTIN:
        *eff_kit = DS_DBEAT;
        /* the d-beat from the first bar, before the band's riff (no row had this way in before Raw's seventh INTRO;
         * its first two bars were a kick and a crash on one and three, 6 dB under the other INTROs' bars). Lover's is
         * its own in all four bars, as its VERSE has it (drum_masks): the snare on each offbeat and never on two and
         * four, the ride in quarters, a crash on one of the first bar and of the third */
        if (cur_sub == SUB_DSBM) { m[0] = (ib & 1u) ? 0xA929u : 0x2929u; m[1] = 0x4444u; m[2] = 0x1111u; m[3] = (ib & 1u) ? 0u : 0x0001u; }
        else if (ib < 3u)        { m[0] = 0x0949u; m[1] = 0x1010u; m[2] = 0x5555u; m[3] = (ib == 1u) ? 0u : 0x0001u; }
        else                     { m[0] = 0x0049u; m[1] = 0x0010u; m[3] = 0x0001u; }
        break;
    case IDRM_HALF_OVER:
        /* Raw has no gallop kit; Gaze's, Cosmic's, Cradle's and Lover's half time is on the kit their sections play it on (groove_to_kit) */
        *eff_kit = (cur_sub == SUB_GAZE || cur_sub == SUB_COSMIC || cur_sub == SUB_CRADLE || cur_sub == SUB_DSBM) ? DS_DOOM
                 : (cur_sub == SUB_RAW) ? par[P_DSTYLE] : DS_GALLOP;
        if (ib < 3u) {
            m[0] = (ib & 1u) ? 0x4445u : 0x0C45u;
            m[1] = 0x0100u;
            m[2] = 0x5555u;
            m[3] = (ib == 0u || ib == 2u) ? 0x0001u : 0x0000u;
        } else {
            m[0] = 0x0045u; m[2] = 0x0055u;
        }
        break;
    case IDRM_TIMP_BELL:
        *eff_kit = DS_RITUAL; /* kick = orchestral timpani, crash = cathedral bronze bell! */
        if (ib == 0u)      { m[0] = 0x0001u; m[3] = 0x0001u; }
        else if (ib == 1u) { m[0] = 0x1001u; }
        else if (ib == 2u) { m[0] = 0x1101u; m[3] = 0x0001u; }
        break;
    case IDRM_GALLOP_BUILD:
        *eff_kit = DS_GALLOP;
        if (ib == 2u)      { m[0] = 0x4D4Du; m[1] = 0x1010u; m[2] = 0x5555u; m[3] = 0x0001u; }
        else if (ib == 3u) { m[0] = 0x004Du; m[1] = 0x0010u; m[2] = 0x0055u; }
        break;
    case IDRM_FUNERAL_TOLL:
        *eff_kit = DS_DOOM;
        if (ib == 0u || ib == 2u) { m[0] = 0x0001u; m[3] = 0x0001u; }
        else if (ib == 1u)        { m[1] = 0x0100u; }
        else                      { m[0] = 0x0001u; }
        break;
    }

    if (is_pickup) {
        switch (is->ipick) {
        case IPICK_TOM_CASC:
            m[0] = (uint16_t)((m[0] & 0x03FFu) | 0x8000u);
            m[1] = (uint16_t)((m[1] & 0x03FFu) | 0xFC00u);
            m[2] &= 0x03FFu;
            break;
        case IPICK_SNARE_CRESC:
            m[0] = (uint16_t)((m[0] & 0x00FFu) | 0x0100u);
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0xF500u); /* 8ths into 16ths cannon crescendo! */
            m[2] &= 0x00FFu;
            m[3] |= 0x0100u;
            break;
        case IPICK_WAR_TRASH:
            *eff_kit = DS_DBEAT;
            m[0] = (uint16_t)((m[0] & 0x00FFu) | 0x5500u);
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0xF500u);
            m[2] = 0u;
            m[3] = (uint16_t)((m[3] & 0x00FFu) | 0x5100u);
            break;
        case IPICK_DOOM_FUNERAL:
            *eff_kit = DS_DOOM;
            m[0] = (uint16_t)((m[0] & 0x00FFu) | 0x0100u);
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0xA800u);
            m[2] &= 0x00FFu;
            break;
        case IPICK_DBLKICK_CHOKE:
            m[0] = (uint16_t)((m[0] & 0x00FFu) | 0xFF00u);
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0xD000u);
            m[2] &= 0x00FFu;
            m[3] |= 0x1000u;
            break;
        case IPICK_DEADSTOP_FLAM:
            m[0] = 0x0011u; m[1] = 0xC000u; m[2] = 0u; m[3] = 0x0001u;
            break;
        case IPICK_TIMP_ROLL:
            *eff_kit = DS_RITUAL;
            m[0] = 0x5555u; m[1] = 0u; m[2] = 0u; m[3] = 0x0001u;
            break;
        default:
            break;
        }
    }
}

static void drum_masks(const bm_phrase_t *gp, uint8_t bidx, int is_fill, int is_pickup, int *eff_kit, uint16_t m[EN_NDRUM])
{
    int dg = resolve_dgroove();
    int bar2 = (int)((sec_bar > 0 ? sec_bar - 1u : 0u) & 1u);

    if (sec == SEC_INTRO) {
        intro_drum_masks(bidx, is_pickup, eff_kit, m);
        en_drum_pat[0] = m[0]; en_drum_pat[1] = m[1]; en_drum_pat[2] = m[2]; en_drum_pat[3] = m[3];
        return;
    }

    *eff_kit = groove_to_kit(dg);
    m[0] = m[1] = m[2] = m[3] = 0;

    if (dg == DG_NONE) {
        if (is_pickup) {
            if (cur_sub == SUB_GAZE) {
                m[1] = 0x5500u; /* post-rock / atmospheric snare crescendo pickup */
                m[3] = 0x0100u;
            } else if (cur_sub == SUB_COSMIC) {
                /* Hypersonic mechanical double-kick + snare crescendo launch! */
                m[0] = 0xFF00u; m[1] = 0x5500u; m[3] = 0x0100u;
            } else if (cur_sub == SUB_HELLENIC) {
                m[0] = 0x5500u; m[1] = 0xFC00u; m[3] = 0x0100u; /* tribal war-tom + double-kick pickup */
            } else {
                m[0] = 0x8000u; m[1] = 0xFC00u; /* booming 3-tom cascade pickup! */
            }
            *eff_kit = par[P_DSTYLE];
        }
        en_drum_pat[0] = m[0]; en_drum_pat[1] = m[1]; en_drum_pat[2] = m[2]; en_drum_pat[3] = m[3];
        return;
    }

    switch (dg) {
    case DG_TRAD_BLAST:
        m[0] = (intens_f > 0.86f && sec == SEC_BLAST) ? 0xFFFFu : 0x5555u;
        m[1] = 0xAAAAu; m[2] = 0x5555u; m[3] = 0x0001u;
        break;
    case DG_HAMMER_BLAST:
        m[0] = 0xFFFFu; m[1] = 0xAAAAu; m[2] = 0x5555u; m[3] = 0x0101u;
        break;
    case DG_BOMB_BLAST: /* Iconic Dissection / Emperor / Blackgaze / Cosmic Blast: 16th kicks + wide snare! */
        m[0] = 0xFFFFu;
        m[1] = (cur_sub == SUB_GAZE || cur_sub == SUB_COSMIC) ? 0x0100u : 0x1010u;
        m[2] = 0x5555u; m[3] = 0x0101u;
        break;
    case DG_SKANK_RAW:
        m[0] = bar2 ? 0x5351u : 0x5151u;
        m[1] = 0x4444u; m[2] = 0x5555u; m[3] = 0x0001u;
        break;
    case DG_GALLOP_MEL:
        m[0] = bar2 ? 0xCD4Du : 0x4D4Du;
        m[1] = 0x1010u; m[2] = 0x5555u; m[3] = 0x0001u;
        break;
    case DG_HALF_ANTHEM:
        m[0] = bar2 ? 0x4445u : 0x0C45u;
        m[1] = 0x0100u; m[2] = 0x5555u; m[3] = 0x0001u;
        break;
    case DG_DBEAT_WAR:
        m[0] = bar2 ? 0x2949u : 0x0949u;
        m[1] = 0x1010u; m[2] = 0x5555u; m[3] = 0x0001u;
        break;
    case DG_THRASH_1ST:
        m[0] = 0x4545u; m[1] = bar2 ? 0x4444u : 0x1010u;
        m[2] = 0x5555u; m[3] = 0x0001u;
        break;
    case DG_DOOM_DSBM:
        if (sec == SEC_BREAK) {
            /* Funeral Doom Collapse: monolithic bar-1 kick, half-time cavern snare, slow quarter ride */
            m[0] = bar2 ? 0x0401u : 0x0001u;
            m[1] = 0x0100u;
            m[2] = 0x1111u;
            m[3] = bar2 ? 0x0000u : 0x0001u;
        } else if (cur_sub == SUB_DSBM && (sec == SEC_VERSE || sec == SEC_CHORUS)) {
            /* DSBM's own VERSE and CHORUS: Lifelover's punk d-beat, in double time at 120 BPM (the snare on each
             * offbeat), on the D-beat kit */
            *eff_kit = DS_DBEAT;
            m[0] = bar2 ? 0xA929u : 0x2929u;
            m[1] = 0x4444u;
            m[2] = (sec == SEC_CHORUS) ? 0x5555u : 0x1111u;
            m[3] = 0x0001u;
        } else if (cur_sub != SUB_DSBM && (song.arch_v1 & 3u) == 0u && sec != SEC_BRIDGE &&
                   arr_row(sec)->dgroove != DG_DOOM_DSBM) {
            /* Lifelover / Shining / Psychonaut 4 resigned post-punk backbeat on 2 & 4: for another preset with
             * Style at Doom, one song in three. An arrangement that names the doom beat has the drag below in
             * every song: this one reads the song's writing, which a preset passage's end changes */
            m[0] = bar2 ? 0x4401u : 0x0401u;
            m[1] = 0x1010u;
            m[2] = (sec == SEC_CHORUS) ? 0x5555u : 0x1111u;
            m[3] = 0x0001u;
        } else {
            /* Austere / Thy Light / Xasthur exhausted half-time funeral drag (heavy snare on 3!) */
            m[0] = bar2 ? 0x4041u : 0x0041u;
            m[1] = 0x0100u;
            m[2] = (sec == SEC_CHORUS) ? 0x5555u : 0x1111u;
            m[3] = 0x0001u;
        }
        break;
    case DG_POSTROCK_GAZE:
        m[0] = bar2 ? 0x4905u : 0x0905u;
        m[1] = bar2 ? 0x9010u : 0x1010u;
        m[2] = 0x5555u; m[3] = 0x0001u;
        break;
    case DG_BREAK_SYNC: /* Riff-Locked Breakdown: drums slam accents & go DEAD SILENT on XX rests! */
        if (gp) {
            int s, rest_run = 0;
            for (s = 0; s < 16; s++) {
                uint8_t art = EV_ART(gp->st[bidx & 3u][s]);
                if (art == ART_REST) {
                    rest_run++;
                    continue;
                }
                rest_run = 0;
                if (art == ART_ACC || art == ART_CHROM) {
                    m[0] |= (uint16_t)(1u << s);
                    if (s == 0 || s == 6 || s == 8 || s == 10)
                        m[3] |= (uint16_t)(1u << s);
                } else if (art == ART_PM && (s & 1) == 0) {
                    m[0] |= (uint16_t)(1u << s);
                }
                if (s == 8 && art != ART_REST)
                    m[1] |= (uint16_t)(1u << s);
                if ((s & 3) == 0 && rest_run == 0)
                    m[2] |= (uint16_t)(1u << s);
            }
        } else {
            m[0] = 0x0401u; m[1] = 0x0100u; m[2] = 0x1111u; m[3] = 0x0001u;
        }
        break;
    case DG_HELLENIC_MARCH:
        /* Rotting Christ / Non Serviam mid-tempo NWOBHM martial march:
         * Bouncing double-kick + cracking 2&4 snare (steps 4,12) + tribal mid/floor toms (10,14,15)! */
        m[0] = bar2 ? 0x4D45u : 0x0D45u;
        m[1] = bar2 ? 0x9410u : 0x5010u;
        m[2] = 0x5555u;
        m[3] = 0x0001u;
        break;
    case DG_HELLENIC_TRIBAL:
        /* Kawir / Varathron half-time Aegean war-tom stomp:
         * Deep kick pulse + cavern snare on beat 3 (step 8) + resonant war-toms on beats 2 & 4 (4,12,14,15)! */
        m[0] = bar2 ? 0x4445u : 0x0445u;
        m[1] = bar2 ? 0xD110u : 0x1110u;
        m[2] = (sec == SEC_CHORUS) ? 0x5555u : 0x1111u;
        m[3] = 0x0001u;
        break;
    case DG_WRITTEN:
        {
            const uint16_t *w = det_of(sec)->drm[bidx & 3u];
            m[0] = w[0]; m[1] = w[1]; m[2] = w[2]; m[3] = w[3];
        }
        break;
    default: /* DG_RITUAL: 4-bar medieval Bodhran frame drum + rare bronze gong */
        {
            static const uint16_t B_PAT[4] = {0x1001u, 0x0401u, 0x1041u, 0x0101u};
            m[0] = B_PAT[bidx & 3u];
            m[1] = 0x0000u; m[2] = 0x0000u;
            m[3] = ((bidx & 3u) == 0u) ? 0x0001u : 0x0000u;
        }
        break;
    }

    /* 6 Section-Aware Idiomatic Drum Fills */
    if (is_fill && dg != DG_RITUAL && drm_fill > 0.08f) {
        uint8_t next_s = song.form[(form_pos + 1u) < SONG_FORM_LEN ? (form_pos + 1u) : FORM_ROUND];
        if (sec == SEC_BRIDGE && next_s == SEC_CHORUS && (cur_sub == SUB_CRADLE)) {
            /* Double-kick + crash choke slam into Chorus */
            m[0] = (uint16_t)((m[0] & 0x00FFu) | 0xFF00u);
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0xD000u);
            m[2] &= 0x00FFu; m[3] |= 0x1000u;
        } else if (cur_sub == SUB_GAZE) {
            /* Post-rock snare crescendo into Chorus/Blast */
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0x5500u);
            m[2] &= 0x00FFu; m[3] |= 0x0100u;
        } else if (cur_sub == SUB_COSMIC) {
            /* Darkspace mechanized double-kick + pulsar snare roll */
            m[0] = (uint16_t)((m[0] & 0x00FFu) | 0xFF00u);
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0xF500u);
            m[2] &= 0x00FFu; m[3] |= 0x0100u;
        } else if (cur_sub == SUB_HELLENIC) {
            /* Booming Aegean tribal war-tom cascade + double-kick stomp */
            m[0] = (uint16_t)((m[0] & 0x00FFu) | 0x5500u);
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0xFD00u);
            m[2] &= 0x00FFu;
            m[3] |= 0x0100u;
        } else if (dg == DG_BREAK_SYNC || next_s == SEC_BREAK) {
            /* Dead-stop flam */
            m[0] = (uint16_t)((m[0] & 0x00FFu) | 0x0500u);
            m[1] = (uint16_t)((m[1] & 0x00FFu) | 0xC500u);
            m[2] &= 0x00FFu;
        } else {
            /* Classic 3-tom descending cascade */
            m[0] = (uint16_t)((m[0] & 0x03FFu) | 0x8000u);
            m[1] = (uint16_t)((m[1] & 0x03FFu) | 0xFC00u);
            m[2] &= 0x03FFu;
        }
    }
    en_drum_pat[0] = m[0]; en_drum_pat[1] = m[1]; en_drum_pat[2] = m[2]; en_drum_pat[3] = m[3];
}

/* ------------------------------------------- section & timing tick --- */
static uint32_t sixteenth;
static float step_len, pulse_left;
static int pulse;
static uint32_t ext_age;

static void tempo_set(void) { step_len = EN_SR * 60.0f / ((float)par[P_TEMPO] * 4.0f); }

static uint8_t section_target_bars(uint8_t s)
{
    const bm_arr_t *a;
    int base = form_bars(par[P_FORM]);
    if (s >= SEC_BUILDUP)
        return DET_BARS[s - SEC_BUILDUP];
    a = arr_row(s);
    if (s == SEC_INTRO)
        return 4u; /* Every single subgenre gets a real, dramatic 4-bar intro! */
    if ((cur_sub == SUB_GAZE && (s == SEC_DRIFT || s == SEC_BREAK || s == SEC_OUTRO)) ||
        (cur_sub == SUB_COSMIC && s == SEC_DRIFT))
        return 8u;
    if (s == SEC_BRIDGE || s == SEC_BREAK || s == SEC_DRIFT || s == SEC_OUTRO)
        return 4u;
    if (a->bars_mult >= 2)
        return (uint8_t)(base < 8 ? 8 : base);
    return (uint8_t)(base < 4 ? 4 : base);
}

static void section_begin(uint8_t s) /* section s plays from its first bar */
{
    sec = s;
    en_section = sec;
    sec_bar = 0;
    sec_len = section_target_bars(sec);
    phrase_prepare(0);
    gtr_update_filters();
    if ((arr_row(sec)->flags & ARR_CRASH_IN) && par[P_DRUMS] > 0 && arr_row(sec)->drm > 0)
        drum_fire(3, 0.92f, groove_to_kit(arr_row(sec)->dgroove), 0);
}

static void form_next(void) /* the song's place moves on one section in its order: round again after the last */
{
    if (kept.on) { /* the section a passage ended in is over: its new writing goes into the song */
        kept_swap();
        kept.on = 0u;
    }
    form_pos++;
    if (form_pos >= SONG_FORM_LEN) {
        form_pos = FORM_ROUND;
        song_cycle++;
        song_evolve(cur_sub);
    }
    en_form_pos = form_pos;
}

static void section_advance(void)
{
    form_next();
    section_begin(song.form[form_pos]);
}

#ifdef EN_HOST
void en_test_arr_kind(int s, int k)
{
    if (s >= 0 && s < EN_NSECTIONS)
        arr_pick[s] = (uint8_t)(k < 0 ? 0 : s == SEC_INTRO && k == EN_INTRO_OF_SIX ? k : k > ARR_MAX ? ARR_MAX : k);
}
void en_test_arr(int k)
{
    int s;
    for (s = 0; s < EN_NSECTIONS; s++)
        en_test_arr_kind(s, k);
}
void en_test_detour(int k)
{
    en_test_arr_kind(SEC_BUILDUP, k);
    en_test_arr_kind(SEC_BREAKDOWN, k);
}
/* the patterns preset sub has of a detour's section s in the bank's rows up to `last`: the number of `last` among them */
static int det_number(int sub, int s, const bm_det_t *last)
{
    const bm_det_t *d;
    int n = 0;
    for (d = DET_BANK[s - SEC_BUILDUP]; d <= last; d++)
        n += d->subs >> sub & 1u;
    return n;
}
int en_test_arr_count(int sub, int s)
{
    return s == SEC_INTRO ? INTRO_N[sub] : s < SEC_BUILDUP ? ARR[sub][s].n : det_number(sub, s, &DET_BANK[s - SEC_BUILDUP][DET_N - 1]);
}
int en_test_arr_now(void)
{
    return sec == SEC_INTRO ? intro_of(cur_sub) + 1 : sec < SEC_BUILDUP ? arr_at(sec) + 1 : det_number(cur_sub, sec, det_of(sec));
}
/* what a row is heard by in a section of `bars` bars: its beat, the guitars' role and whether they play a riff
 * written for the clean guitar on the amp, the bass, what the keys play and when they come in. A layer at 0 has no
 * role; GM_SOLO_RAW is told as GM_DEF, which it plays as but where Raw's guitar is alone (gtr_alone), so two such
 * rows have to differ in something else; under SSEL_INT the keys hold chords; and a section under eight bars ends
 * before the keys' second melody, or before keys that wait for bar 5; a piano's right hand is told by how often it
 * strikes and in which octave */
enum { HEARD_BEAT, HEARD_GUITARS, HEARD_GUITARS_AMP, HEARD_BASS, HEARD_KEYS, HEARD_KEYS_LATE, HEARD_KEYS_HAND, HEARD_N };
static void arr_heard(const bm_arr_t *r, int bars, int h[HEARD_N])
{
    const int late = (r->flags & ARR_SYN_BAR5) != 0, keys = r->syn && !(late && bars < 8);
    h[HEARD_BEAT] = r->drm ? r->dgroove : DG_NONE;
    h[HEARD_GUITARS] = !r->gtr ? -1 : r->gmode == GM_SOLO_RAW ? GM_DEF : r->gmode;
    h[HEARD_GUITARS_AMP] = r->gtr && (r->flags & ARR_GTR_TREM);
    h[HEARD_BASS] = r->bass ? r->bmode : -1;
    h[HEARD_KEYS] = !keys ? -1 : r->ssel < SSEL_INT ? SSEL_PAD : r->ssel == SSEL_MAIN_CH && bars < 8 ? SSEL_MAIN : r->ssel;
    h[HEARD_KEYS_LATE] = keys && late;
    h[HEARD_KEYS_HAND] = keys ? r->flags & (ARR_SYN_X2 | ARR_SYN_X4 | ARR_SYN_LOW) : 0;
}
/* and an INTRO: the bars its guitars, its keys and its drums play in, the guitars' role (one guitar or two, clean
 * bars, feedback, two strings), the keys' line or chord, the drums' way in and their pickup, and a cry. Not its
 * bass, which is 12 dB or more under the guitars or the drums in every INTRO of Raw's, nor its wind */
static int intro_same(const bm_intro_t *x, const bm_intro_t *y)
{
    const int keys = x->syn_b[0] | x->syn_b[1] | x->syn_b[2] | x->syn_b[3], drums = x->idrm != IDRM_SILENT;
    int b, same = 1;
    for (b = 0; b < 4; b++)
        same &= !x->gtr_b[b] == !y->gtr_b[b] && !x->syn_b[b] == !y->syn_b[b] &&
                (drums && x->drm_b[b]) == (y->idrm != IDRM_SILENT && y->drm_b[b]);
    return same && x->gmode == y->gmode &&
           (!(x->flags & IF_CLEAN_B02) || x->gmode_b3 == y->gmode_b3) && x->mono_bars == y->mono_bars &&
           (!keys || x->ssel == y->ssel) && (!drums || x->idrm == y->idrm) && x->ipick == y->ipick &&
           (x->flags & ~IF_WIND_GUST) == (y->flags & ~IF_WIND_GUST);
}
int en_test_arr_same(int sub, int s, int a, int b)
{
    const uint8_t playing = cur_sub;
    int x[HEARD_N], y[HEARD_N], i, same = 1, bars;
    if (s == SEC_INTRO)
        return intro_same(&INTRO_BANK[sub][a - 1], &INTRO_BANK[sub][b - 1]);
    cur_sub = (uint8_t)sub; /* a section's length is the playing band's */
    bars = section_target_bars((uint8_t)s);
    cur_sub = playing;
    arr_heard(&ARR[sub][s].row[a - 1], bars, x);
    arr_heard(&ARR[sub][s].row[b - 1], bars, y);
    for (i = 0; i < HEARD_N; i++)
        same &= x[i] == y[i];
    return same;
}
#endif

static const bm_det_t *det_draw(int kind) /* one of the patterns of a kind the playing preset has */
{
    const bm_det_t *got = &DET_BANK[kind][0];
    const int pick = ARR_PICK(SEC_BUILDUP + kind); /* chosen: the preset's pick-th, or its last past those */
    int i, n = 0;
    for (i = 0; i < DET_N; i++) /* drawn: the n-th found takes the place of one of n */
        if ((DET_BANK[kind][i].subs >> cur_sub & 1u) && (pick ? ++n <= pick : irand(++n) == 0))
            got = &DET_BANK[kind][i];
    return got;
}

/* A bar line, unless frozen, with a tap waiting or in a detour: the section that begins there, if one does.
 * In a detour the song keeps its place in its order, the section the detour left */
static void det_bar(void)
{
    const int tap = det_tap;
    det_tap = 0;
    if (sec < SEC_BUILDUP) {
        det_pat[0] = det_draw(0);
        det_pat[1] = det_draw(1);
        section_begin(SEC_BUILDUP);
    } else if (passing()) { /* PRESETS turned: the passage runs in the song, in the section the detour left */
        section_begin(song.form[form_pos]);
    } else if (sec == SEC_BREAKDOWN && sec_bar >= sec_len) {
        /* the breakdown is over: on to the next VERSE ahead, the sections between skipped. With none ahead the
         * song goes round, and a round begins with a VERSE in every order (FORM_BANK); the loop ends there in
         * any order */
        do
            form_next();
        while (song.form[form_pos] != SEC_VERSE && form_pos != FORM_ROUND);
        section_begin(song.form[form_pos]);
    } else if (sec == SEC_BUILDUP && (tap || sec_bar >= sec_len)) {
        section_begin(SEC_BREAKDOWN);
    }
}

/* the degree the song's own harmony has in a bar. An INTRO with no guitar and no line for the keys has neither
 * phrase (Lover's eleventh, the piano alone): its chords are its riff's all the same, and not the key's own chord for
 * four bars */
static int song_deg(const bm_phrase_t *gp, const bm_phrase_t *sp, uint8_t bidx)
{
    const bm_phrase_t *hp = gp ? gp : sp ? sp : sec == SEC_INTRO ? &song.gtr[PH_INT] : 0;
    const int m = nsteps > 0 ? nsteps : 1, d = ((hp ? (int)hp->bar_deg[bidx] : 0) + cur_var.transpose_deg) % m;
    return d < 0 ? d + m : d;
}

/* the song's own harmony plays the fourth bar of a phrase that ends on V as a dominant (syn_retarget()); a chord the
 * keys hold is the scale's in every bar */
static int song_dom_v(const bm_phrase_t *gp, const bm_phrase_t *sp, uint8_t bidx)
{
    const bm_phrase_t *hp = gp ? gp : sp;
    return live_pull_deg < 0 && hp && (hp->pflags & PH_DOM_V_B4) && bidx == 3u && deg == 4;
}

static void bar_start(void)
{
    const bm_phrase_t *gp, *sp;
    uint8_t bidx;
    if (!en_frozen) {
        int was;
        if (sec_next_pending) { /* EDIT ends a detour too, and a tap that waits in it: the song goes on to its next section */
            sec_next_pending = 0;
            if (sec >= SEC_BUILDUP)
                det_tap = 0;
            section_advance();
        } else if (sec_bar >= sec_len && sec < SEC_BUILDUP && !det_tap) { /* a tap in a section's last bar leaves from that section */
            section_advance();
        }
        if (det_tap || sec >= SEC_BUILDUP)
            det_bar();
        if ((sec_bar & 3u) == 0u)
            phrase_prepare(sec_bar);

        gp = active_gtr_phrase(sec_bar);
        sp = active_syn_phrase(sec_bar);
        bidx = sec_bar & 3u;

        deg = live_pull_deg >= 0 ? live_pull_deg % (nsteps > 0 ? nsteps : 1) : song_deg(gp, sp, bidx);
        syn_retarget(song_dom_v(gp, sp, bidx));
        bass_to(chord_pcs[0], 1);
        publish_bar_riff((sec == SEC_INTRO && intro_spec()->gtr_b[bidx] == 0u) ? 0 : gp, sp, bidx);

        /* shortcut: whose the shriek is dates from the sixteenth before, so a section's first bar line rolls
         * for the band of the section that ended; upgrade if a shriek is heard to miss or to stray there */
        was = lay_on(LAY_SHK);
        if (sec == SEC_INTRO) {
            uint16_t ifl = intro_spec()->flags;
            if (shriek_vol > 0.005f &&
                (((ifl & IF_SHRIEK_B2) && bidx == 2u) || ((ifl & IF_SHRIEK_B3) && bidx == 3u)))
                shriek_trigger();
        } else {
            /* A singer's is the band's voice, and it is in the song where a singer is, as Silencer's is. Measured on
             * three of its songs: in a sung passage a
             * phrase starts every 4 bars, four times in five (else after 8 or 12), lasts about 2 bars and rests for
             * the others; sung passages and passages with no voice take turns; the intro has none. Burzum's does
             * the same. So here: the singer's sections are sung (SUNG), the others are
             * the band's alone, and a phrase starts at the first bar of the riff's four (in its first beat), where
             * the section has three bars left for it */
            /* Gaze's recipe has Shriek at 38 where Cradle's has it at 55: both sing four rounds in five. Cosmic's
             * has it at 54 and sings every round: Mare Cognitum's lines come one after the other.
             * Hellenic's line is under a bar and comes round every two bars, at the riff's first bar and its
             * third, where the section has two bars left for it: a line of Sakis Tolis's starts 3.2 to 4.9 s
             * after the last, and two bars at Hellenic's Tempo are 3.5 s. Its recipe has Shriek at 36 and sings
             * three such rounds in four */
            const int singer = SINGER[cur_sub], tolis = singer == SING_TOLIS;
            if ((bidx == 0u || (tolis && bidx == 2u)) && (SUNG[singer] >> sec & 1u) && sec_len - sec_bar >= (tolis ? 2 : 3) &&
                shriek_vol > 0.005f && arr_row(sec)->shk > 20 &&
                frand() < 0.55f + (singer == SING_DEAFHEAVEN || singer == SING_COGNITUM || tolis ? 1.6f : 0.75f) * shriek_vol)
                shriek.start_in = (uint8_t)(2 + irand(2)); /* not on the bar line: after an INTRO its level is still 0 there */
        }
        lay_to(was);
    }
    en_sec_prog = sec_len > 0 ? fm_clampf((float)sec_bar / (float)sec_len, 0.0f, 1.0f) : 0.0f;
    sec_bar++;
    if (sec == SEC_INTRO && (intro_spec()->flags & IF_CLEAN_B02) && cur_ib() == 3u)
        gtr_update_filters();
}

static void tick(void)
{
    static const float STEP_ACC[16] = {
        1.00f, 0.62f, 0.74f, 0.62f, 0.88f, 0.62f, 0.72f, 0.62f,
        0.94f, 0.62f, 0.74f, 0.62f, 0.86f, 0.62f, 0.72f, 0.64f
    };
    static const uint8_t ARP_BANK[6][8] = {
        {0, 2, 1, 3, 2, 1, 0, 2}, {0, 1, 2, 3, 2, 1, 2, 0}, {0, 2, 3, 2, 1, 2, 3, 1},
        {3, 2, 1, 0, 1, 2, 3, 2}, {0, 3, 1, 2, 0, 2, 3, 1}, {0, 2, 0, 3, 1, 2, 1, 0}
    };
    uint32_t step = sixteenth & 15u;
    const bm_arr_t *a;
    const bm_phrase_t *gp, *sp, *dgp;
    uint8_t bidx, sbar;
    int eff_kit = DS_RITUAL, is_last_bar, is_fill, is_pickup;
    uint16_t dm[EN_NDRUM];
    int d;

    if (step == 0u) {
        if (pas.bars && !en_frozen) /* before the song's own bar line, whose chord and bass are then in the bar's key */
            pas_key();
        else if (mode_pas.bars && !en_frozen)
            mode_key();
        bar_start();
    }
    if (pas.bars && !en_frozen) /* after the song's own bar line, so the middle turns the bar that begins */
        pas_step(step);
    if (shriek.start_in && !--shriek.start_in) { /* a singer's phrase, at the sixteenth it drew */
        const int was = lay_on(LAY_SHK);
        shriek_trigger();
        lay_to(was);
    }
    if (shriek.hold && !--shriek.hold)
        shriek.tgt = 0.0f; /* held to its end: it falls and dies away */
    else if (shriek.hold)
        voice_sixteenth(); /* a singer's phrase is a row of cries */
    if (clean.hold && !--clean.hold)
        clean_end();
    else if (clean.hold)
        clean_sixteenth();

    sbar = (uint8_t)(sec_bar > 0 ? sec_bar - 1u : 0u);
    bidx = sbar & 3u;

    en_drum_step = (uint8_t)step;
    en_riff_pos = (uint8_t)step;

    {
        /* each layer as the band that plays it (lay_on): `a` and dgp are the drums' arrangement and riff */
        uint8_t gm, bm, ssel;
        int gtr_on, bas_on, syn_on;
        const int was = lay_on(LAY_DRM);

    a = arr_row(sec);
    dgp = active_gtr_phrase(sbar);
    is_last_bar = (!en_frozen && sec_bar >= sec_len);
    is_pickup = (sec == SEC_INTRO)
                    ? (is_last_bar && intro_spec()->ipick != IPICK_NONE)
                    : (is_last_bar && (a->flags & ARR_PICKUP) && a->dgroove == DG_NONE);
    is_fill = ((is_last_bar && a->dgroove != DG_NONE) || (!en_frozen && bidx == 3u && frand() < drm_fill * 0.18f)) &&
              a->dgroove != DG_WRITTEN;

    lay_on(LAY_BASS);
    bm = effective_bmode();
    bas_on = (sec == SEC_INTRO) ? (intro_spec()->bas_b[bidx] > 0u) : (arr_row(sec)->bass > 0);

    /* ---- 1. Generative Guitar Execution (with 2-Guitar Role Split & Twin 3rd/6th!) ---- */
    lay_on(LAY_GTR);
    gp = active_gtr_phrase(sbar);
    gm = effective_gmode(bidx);
    gtr_on = (sec == SEC_INTRO) ? (intro_spec()->gtr_b[bidx] > 0u) : (arr_row(sec)->gtr > 0);
    if (gp && gtr_on && par[P_GUITAR] > 0) {
        int alt_slot = (sec == SEC_CHORUS) ? 1 : 0;
        bm_ev_t ev0 = (bidx == 3u && cur_var.use_alt_bar4 && (sec == SEC_VERSE || sec == SEC_CHORUS))
                          ? song.alt4[alt_slot][step]
                          : gp->st[bidx][step];
        bm_ev_t ev = ((restrike & RS_GTR) && EV_ART(ev0) == ART_TIE && !(gtr[0].gated && gtr[1].gated)) ? gtr_ev : ev0;
        uint8_t art = EV_ART(ev);
        int edeg = EV_DEG(ev);

        /* Cosmic's DRIFT and OUTRO are written as a clean arpeggio, which every guitar role plays on the recorded
         * clean guitar: the rows that have the amp there name it */
        if (art == ART_ARP && (arr_row(sec)->flags & ARR_GTR_TREM))
            art = ART_TREM;

        /* Pre-blast dramatic 2-step breath before BLAST slams in */
        if (is_last_bar && step >= 14u &&
            song.form[(form_pos + 1u) < SONG_FORM_LEN ? (form_pos + 1u) : FORM_ROUND] == SEC_BLAST &&
            gm != GM_CLEAN_ARP)
            art = ART_REST;

        if (art == ART_REST) {
            last_gtr_art = ART_REST;
            gtr[0].subtrem = gtr[1].subtrem = 0;
            if (gm != GM_CLEAN_ARP) {
                gtr[0].gated = gtr[1].gated = 1;
                gtr[0].pick_env *= 0.08f;
                gtr[1].pick_env *= 0.08f;
            }
            if (bm == BM_RIFF_LOCK)
                bass.choked = 1;
        } else if (art == ART_TIE) {
            if (last_gtr_art == ART_TREM) {
                int v = effective_gvoic();
                if (gm == GM_CLEAN_ARP) {
                    if (gtr_trem > 0.50f && (step & 1u) == 0u) {
                        int k = 1 + (int)((step >> 1) & 1u);
                        gtr[0].str_wait[k] = gtr[1].str_wait[k] = 1; /* the string is picked again */
                    }
                } else {
                    float pstr = 0.72f + 0.26f * gtr_trem;
                    gtr_trigger(0, pstr, ART_TREM);
                    gtr[1].pick_dec = gtr[0].pick_dec;
                    gtr[1].bright_dec = gtr[0].bright_dec;
                    gtr[1].wait = (v == GV_HARM3) ? (16 + irand(32))
                                : (v == GV_GAZE)  ? (24 + irand(64))
                                                  : (30 + irand(85));
                    if (gtr_trem > 0.60f &&
                        (par[P_TEMPO] < 158 || (cur_sub == SUB_COSMIC && par[P_TEMPO] <= 168 && gtr_trem > 0.72f)) &&
                        sec != SEC_DRIFT && sec != SEC_OUTRO) {
                        int32_t half = (int32_t)(step_len * 0.5f);
                        gtr[0].subtrem = half;
                        gtr[1].subtrem = half + ((v == GV_HARM3) ? 28 : 58);
                    }
                }
            }
        } else {
            /* New articulated note event! (ALL C-aligned via base_oct = 36!) */
            int gnote, abs_d, lnote, l_deg;
            int shift = (live_pull_deg >= 0) ? (live_pull_deg - (int)gp->bar_deg[bidx]) : cur_var.transpose_deg;
            if (step == 14u && bidx == cur_var.ornament_bar && art != ART_CHROM)
                edeg += 1;
            if (art == ART_CHROM) {
                gnote = 36 + par[P_ROOT] + edeg;
                abs_d = deg;
            } else {
                abs_d = edeg + shift;
                gnote = scale_note(abs_d, 36) + 12 * cur_var.oct_shift;
            }
            if (gm == GM_OCT_UP)
                gnote += 12;
            last_gtr_art = art;
            gtr_ev = ev;
            /* In GM_RHY_LEAD, L anchors the roaring low bar-root power-5th while R plays the singing melody! */
            l_deg = (gm == GM_RHY_LEAD) ? ((int)gp->bar_deg[bidx] + shift) : abs_d;
            lnote = (gm == GM_RHY_LEAD) ? scale_note(l_deg, 36) : gnote;

            gtr_set_strings(0, lnote, l_deg, art, chord_pcs[0]);
            gtr_trigger(0, (art == ART_ACC || step == 0u) ? 0.96f : 0.88f, art);
            gtr_set_strings(1, gnote, abs_d, art, chord_pcs[0]);
            gtr_update_filters();

            if (gm == GM_CLEAN_ARP || art == ART_ARP ||
                (effective_gvoic() == GV_GAZE && (art == ART_SUST || art == ART_ACC))) {
                gtr_trigger(1, (art == ART_ACC || step == 0u) ? 0.96f : 0.88f, art);
            } else {
                gtr[1].pick_dec = gtr[0].pick_dec;
                gtr[1].bright_dec = gtr[0].bright_dec;
                gtr[1].wait = (effective_gvoic() == GV_HARM3) ? (14 + irand(26))
                            : (effective_gvoic() == GV_GAZE)  ? (22 + irand(56))
                                                              : (28 + irand(80));
            }
            /* Schedule 32nd-note subtrem on articulated ART_TREM steps too (incl. Darkspace freezing hyper-trem!) */
            if (art == ART_TREM && gm != GM_CLEAN_ARP &&
                gtr_trem > 0.60f &&
                (par[P_TEMPO] < 158 || (cur_sub == SUB_COSMIC && par[P_TEMPO] <= 168 && gtr_trem > 0.72f)) &&
                sec != SEC_DRIFT && sec != SEC_OUTRO) {
                int32_t half = (int32_t)(step_len * 0.5f);
                gtr[0].subtrem = half;
                gtr[1].subtrem = half + ((effective_gvoic() == GV_HARM3) ? 28 : 58);
            }

            if (bm == BM_RIFF_LOCK) {
                /* Lock to low H/P/C chugs; anchor steady bar root under soaring twin leads! */
                int bpc = (art == ART_PM || art == ART_ACC || art == ART_CHROM) ? (gnote % 12) : chord_pcs[0];
                bass_to(bpc, (art == ART_ACC || art == ART_PM || (step & 3u) == 0u));
            }
        }
    } else if (!gtr_on) {
        gtr[0].gated = gtr[1].gated = 1;
    }

    /* ---- 2. Four Idiomatic Bass Modes (+ Necromantia Lone 8-String Bass Intro!) ---- */
    lay_on(LAY_BASS);
    if (par[P_BASS] > 0 && bas_on) {
        if (cur_sub == SUB_HELLENIC && sec == SEC_INTRO && intro_of(cur_sub) == 1u && bidx < 2u && gp) {
            bm_ev_t bev = gp->st[bidx][step];
            uint8_t bart = EV_ART(bev);
            if (bart == ART_REST) {
                bass.choked = 1;
            } else if (bart != ART_TIE) {
                int bdeg = EV_DEG(bev);
                int bnote = (bart == ART_CHROM) ? (36 + par[P_ROOT] + bdeg) : scale_note(bdeg, 36);
                bass_to(bnote % 12, 1);
            }
        } else if (bm == BM_PEDAL_8TH) {
            if ((step & 1u) == 0u)
                bass_to((step == 14u && chord_nt >= 3) ? chord_pcs[2] : chord_pcs[0], (step & 3u) == 0u);
        } else if (bm == BM_LYRICAL) {
            if (step == 0u)
                bass_to(chord_pcs[0], 1);
            else if (step == 6u && chord_nt >= 3)
                bass_to(chord_pcs[2], 0);
            else if (step == 8u && chord_nt >= 2)
                bass_to(chord_pcs[1], 1);
            else if (step == 14u && chord_nt >= 3)
                bass_to(chord_pcs[2], 0);
        } else if (bm == BM_DRONE_LAMENT) {
            if (step == 8u && (bidx == 0u || bidx == 2u) && chord_nt >= 3)
                bass_to(chord_pcs[2], 0);
        }
    }

    /* ---- 3. Generative Synth / Baroque Pipe Organ / Medieval Ballad Execution ---- */
    lay_on(LAY_SYN);
    sp = active_syn_phrase(sbar);
    gm = effective_gmode(bidx);
    ssel = effective_ssel();
    syn_on = (sec == SEC_INTRO) ? (intro_spec()->syn_b[bidx] > 0u) : (arr_row(sec)->syn > 0);
    if (syn_on && par[P_SYNTH] > 0) {
        int col = par[P_SCOL];
        if (col == SC_PIANO && (sec != SEC_INTRO || (intro_spec()->flags & IF_RIGHT_HAND))) {
            /* the right hand: the chord's notes from middle C up, two a bar, four with Dens from 40, eight from 70
             * (half a point under each: Dens times 0.01f may fall a hair short of 0.4f and 0.7f); a row may double
             * that or double it twice, to eight a bar at the most, and an INTRO's row double it twice (IF_RIGHT_X4) */
            const uint8_t fl = arr_row(sec)->flags | ((sec == SEC_INTRO && (intro_spec()->flags & IF_RIGHT_X4)) ? ARR_SYN_X4 : 0u);
            const uint32_t dens_every = syn_dens > 0.695f ? 2u : syn_dens > 0.395f ? 4u : 8u; /* steps from note to note */
            const uint32_t fast = dens_every >> ((fl & ARR_SYN_X4) ? 2 : (fl & ARR_SYN_X2) ? 1 : 0);
            const uint32_t every = fast < 2u ? 2u : fast;
            /* the notes it adds are struck softer than the ones Density sets, which are as they were: at the same
             * level the piano is 1 dB louder than by a row that adds none. How soft goes by how many it does add,
             * three for each of Density's or one */
            const float soft = step % dens_every == 0u ? 1.0f : every * 4u == dens_every ? KEYS_SOFT_X4 : KEYS_SOFT_X2;
            if (step % every == 0u && syn_dens > 0.15f) {
                int ai = (int)((step >> 1) & 7u);
                int v = 1 + (int)((step / every) & 1u); /* two voices, struck in turn: each rings under the next note */
                int pc = chord_pcs[ARP_BANK[song.arp_pat_id % 6u][ai] % chord_nt];
                /* an octave up where no melody plays over it: above the guitars' chords, where it is heard */
                int n = (ssel >= SSEL_INT ? 60 : 72) + 12 * par[P_SOCT] + pc - ((fl & ARR_SYN_LOW) ? 12 : 0);
                while (n > 96) n -= 12;
                if ((fl & ARR_SYN_LOW) && n < 48) n += 12; /* not under the piano's lowest recorded octave: with Octave at -2 */
                syn_strike(v, n, ((ai == 0 || ai == 4) ? 0.82f : 0.60f) * soft, ART_ARP);
            }
        }
        if (sp && ssel >= SSEL_INT) {
            bm_ev_t ev0 = sp->st[bidx][step];
            bm_ev_t ev = ((restrike & RS_SYN) && EV_ART(ev0) == ART_TIE && syn[3].lead_on) ? syn_ev : ev0;
            uint8_t art = EV_ART(ev);
            if (art != ART_TIE)
                syn_ev = ev; /* a rest too: a lead struck again (restrike) is struck where the band's line is */
            if (art == ART_REST) {
                syn[3].lead_on = 0;
                syn[3].env *= 0.25f;
            } else if (art != ART_TIE) {
                int edeg = EV_DEG(ev);
                /* C-aligned bases (48/60/72 — ZERO out-of-key +8st drift!) */
                int base = (col == SC_ORGAN || col == SC_SHIMMER) ? 60 : (col == SC_PIANO) ? 72 : 48;
                /* on the chord the keys hold the line moves with it, as the riff does */
                const int shift = live_pull_deg >= 0 ? live_pull_deg - (int)sp->bar_deg[bidx] : cur_var.transpose_deg;
                int n = (art == ART_CHROM) ? (base + par[P_ROOT] + edeg) : scale_note(edeg + shift, base + 12 * par[P_SOCT]);
                if (gm == GM_OCT_UP && col == SC_PIANO) {
                    n += 12;
                    while (n > 88) n -= 12;
                }
                while (n > 94) n -= 12;
                syn_strike(3, ty_note(n), (art == ART_ACC) ? 1.0f : 0.84f, art);
            }
        }
    }

    /* ---- 4. 12-Groove Drums + the INTROs' drums + Riff-Locked Breakdowns + 6 Idiomatic Fills ---- */
    lay_on(LAY_DRM);
    drum_masks(dgp, bidx, is_fill, is_pickup, &eff_kit, dm);
    if (par[P_DRUMS] > 0 && (a->drm > 0 || is_pickup ||
                             (sec == SEC_INTRO && (dm[0] | dm[1] | dm[2] | dm[3]) != 0u))) {
        for (d = 0; d < EN_NDRUM; d++) {
            if (dm[d] >> step & 1u) {
                float vel = STEP_ACC[step] * (0.92f + 0.08f * frand());
                int tom = 0;
                if (sec == SEC_INTRO) {
                    const bm_intro_t *is = intro_spec();
                    if (d == 1) {
                        if (is_pickup) {
                            if (is->ipick == IPICK_TOM_CASC && step >= 10u)
                                tom = (int)((step - 10u) / 2u + 1u);
                            else if (is->ipick == IPICK_DOOM_FUNERAL && step >= 11u)
                                tom = (step >= 14u) ? 3 : 2;
                            else if (is->ipick == IPICK_SNARE_CRESC)
                                vel = (step < 8u) ? (0.24f + 0.015f * (float)step)
                                                  : (0.36f + 0.085f * (float)(step - 8u));
                        } else if (is->idrm == IDRM_TOM_MARCH) {
                            tom = (bidx >= 2u && (step & 2u)) ? 2 : 3;
                        }
                    } else if (d == 0 && is_pickup && is->ipick == IPICK_TIMP_ROLL) {
                        vel = 0.36f + 0.042f * (float)step;
                    } else if (d == 3) {
                        vel = (is->idrm == IDRM_CYM_SWELL && bidx < 2u) ? 0.56f : 0.88f;
                    }
                } else {
                    {
                        int cur_dg = resolve_dgroove();
                        if (d == 1 && (is_fill || is_pickup) && step >= 10u &&
                            cur_sub != SUB_GAZE && cur_sub != SUB_COSMIC) {
                            tom = (int)((step - 10u) / 2u + 1u);
                        } else if (d == 1 && cur_dg == DG_HELLENIC_MARCH && step != 4u && step != 12u) {
                            tom = (step == 10u) ? 2 : 3; /* mid tom on 3-and, deep floor tom on 4-and / 4-a */
                        } else if (d == 1 && cur_dg == DG_HELLENIC_TRIBAL && step != 8u) {
                            tom = (step == 4u || step == 14u) ? 2 : 3; /* tribal mid & floor toms flanking beat-3 snare! */
                        } else if (d == 1 && cur_dg == DG_WRITTEN && (det_of(sec)->tom_steps >> step & 1u)) {
                            tom = 1 + (int)(step & 7u) * 3 / 8; /* a detour's roll: the high tom, the middle, the low, each half bar */
                        }
                    }
                    if (d == 3) {
                        int allow_crash = (sec_bar == 1u) || (a->dgroove == DG_BREAK_SYNC) || a->dgroove == DG_WRITTEN ||
                                          is_fill || is_pickup ||
                                          (bidx == 0u && (sec == SEC_BLAST || sec == SEC_CHORUS || is_gaze_ctx() || eff_kit == DS_RITUAL));
                        if (!allow_crash)
                            continue;
                        vel = 0.88f;
                    }
                    if (d == 1 && eff_kit == DS_BLAST && is_gaze_ctx())
                        vel *= 0.88f; /* Deafheaven cannon snare crack! */
                    if (d == 1 && eff_kit == DS_BLAST && !is_gaze_ctx())
                        vel *= (cur_sub == SUB_COSMIC) ? ((step & 2u) ? 0.88f : 0.96f) : ((step & 2u) ? 0.78f : 0.96f);
                    if (d == 1 && is_fill && (cur_sub == SUB_GAZE) && step >= 8u)
                        vel = 0.45f + 0.07f * (float)(step - 8u); /* post-rock crescendo! */
                    if (sec == SEC_BUILDUP && d < 2) /* the roll swells toward the breakdown; held by REC, no further */
                        vel *= 0.45f + 0.55f * fm_minf((float)(sbar * 16u + step) / (float)(sec_len * 16u), 1.0f);
                }
                if (d == 2)
                    vel *= (0.68f + 0.28f * cym_tone);
                drum_fire(d, vel, eff_kit, tom);
            }
        }
    }
    lay_to(was);
    }

    restrike = 0u;
    sixteenth++;
    en_bars = sixteenth;
}

/* -------------------------------------------------------- parameters --- */
static int par_clamp(int p, int v)
{
    const en_param_t *pi = &PARAMS[p];
    return v < pi->lo ? pi->lo : v > pi->hi ? pi->hi : v;
}

static void pull_rekey(void) /* the root or the scale changed under a held chord: it stays that degree */
{
    if (live_pull_deg >= 0) {
        pull_hold();
        deg = live_pull_deg;
    }
}

static void apply(int p, int v)
{
    int was = par[p];
    v = par_clamp(p, v);
    par[p] = (int16_t)v;
    switch (p) {
    case P_TEMPO: tempo_set(); echo_time(); break;
    case P_CHAOS: chaos_f = (float)v * 0.01f; break;
    case P_FORM: sec_len = section_target_bars(sec); break;
    case P_INTENS: intens_f = (float)v * 0.01f; break;
    case P_GUITAR: gtr_vol = (float)(v * v) * 0.0001f; break;
    case P_GAIN: gtr_gain = (float)v * 0.01f; gtr_update_filters(); break;
    case P_TREM: gtr_trem = (float)v * 0.01f; gtr_update_filters(); break;
    case P_GVOIC: gtr_update_filters(); break;
    case P_SYNTH:
        syn_vol = (float)(v * v) * 0.0001f;
        if (!v) syn_notes_off(); /* at 0 no chord sends the note-off of the last one */
        break;
    case P_SCOL:
        if (v != was && (v == SC_PIANO || was == SC_PIANO)) { /* the piano strikes its notes and the others hold theirs: a note
                                                 * of the one would sound on as a note of the other */
            int i;
            syn_notes_off();
            for (i = 0; i < EN_NSYN; i++) {
                syn[i].pos = ~0u;
                syn[i].env = 0.0f;
            }
        }
        break;
    case P_SDENS: syn_dens = (float)v * 0.01f; break;
    case P_SOCT: if (nsteps && !sub_changed) syn_retarget(0); break;
    case P_BASS: bass_vol = (float)(v * v) * 0.0001f; break;
    case P_BFUZZ: bass_fuzz = (float)v * 0.01f; break;
    case P_WIND: wind_vol = (float)(v * v) * 0.0001f; break;
    case P_SHRIEK: shriek_vol = (float)(v * v) * 0.0001f; break;
    case P_DRUMS: drm_vol = (float)(v * v) * 0.0001f; break;
    case P_DFILL: drm_fill = (float)v * 0.01f; break;
    case P_CYM: cym_tone = (float)v * 0.01f; break;
    case P_KVLT:
        kvlt_f = (float)v * 0.01f;
        gtr_update_filters();
        svf_coefs(kv_bp_c, 1650.0f, 0.78f);
        break;
    case P_REVERB: rev_send = (float)(v * v) * 0.0001f; break;
    case P_SIZE:
        pl_decay_t = 0.48f + 0.39f * (float)v * 0.01f;
        echo_fb = 0.28f + 0.42f * (float)v * 0.01f;
        break;
    case P_ECHO: echo_send = (float)(v * v) * 0.0001f; break;
    case P_ROOT:
        pull_rekey();
        if (nsteps && !sub_changed) {
            syn_retarget(0);
            bass_to(chord_pcs[0], 0);
        }
        break;
    case P_TUNE: tunefac = fm_exp2f((float)v * (1.0f / 1200.0f)); break;
    case P_MIDI:
        if (was && !v) notes_off(); /* as it goes off only: every preset loaded while it is off sets it again */
        break;
    default: break;
    }
}

static void pool_set(uint32_t p)
{
    pool = (p | 1u) & 0xFFFu;
    scale_set();
    pull_rekey();
    if (deg >= nsteps) deg = 0;
    if (!sub_changed) {
        syn_retarget(0);
        bass_to(chord_pcs[0], 0);
    }
}

/* A black key of the two middle octaves is a chord type, C#4 0 to F#5 7 (TY); the others, F#3 to A#3 and MIDI's
 * outside the keys, are none (-1) */
static int key_type(int note)
{
    static const int8_t TYPE[18] = {0, -1, 1, -1, -1, 2, -1, 3, -1, 4, -1, -1, 5, -1, 6, -1, -1, 7};
    return note >= 61 && note <= 78 ? TYPE[note - 61] : -1;
}

static void pull_strike(int dom_v) /* the band's chord goes to deg now, and the guitars strike it */
{
    syn_retarget(dom_v);
    bass_to(chord_pcs[0], 1);
    if (par[P_GUITAR] > 0) {
        int gn = scale_note(deg, 36);
        gtr_set_strings(0, gn, deg, ART_ACC, chord_pcs[0]);
        gtr_set_strings(1, gn, deg, ART_ACC, chord_pcs[0]);
        gtr_trigger(0, 1.0f, ART_ACC);
        gtr_trigger(1, 1.0f, ART_ACC);
    }
}

static void pull_deg(int d) /* the band's chord goes to a degree of the scale, and the guitars strike it */
{
    live_pull_deg = d;
    pull_rekey();
    pull_strike(0);
}

static void pull_free(void) /* A#3: the band's chord is the song's own at once, the one it has in this bar, struck */
{
    const uint8_t cur_bar = sec_bar > 0u ? (uint8_t)(sec_bar - 1u) : 0u;
    const bm_phrase_t *gp = active_gtr_phrase(cur_bar), *sp = active_syn_phrase(cur_bar);
    pull_end();
    deg = song_deg(gp, sp, cur_bar & 3u);
    pull_strike(song_dom_v(gp, sp, cur_bar & 3u));
}

/* A white key goes down (0: every key is up). While the song plays the band's chord goes to its degree; stopped,
 * nothing sounds and the band keeps no chord */
static void key_play(int note)
{
    if (!note) /* let go, the band holds the chord until another white key or A#3 */
        return;
    if (en_playing) {
        en_live_key = (uint8_t)note;
        pull_deg(key_deg(note));
    }
}

static void key_retype(void) /* the last black key still down gives its type to the chord the keys hold, struck again */
{
    key_ty = (int8_t)(ty_n ? key_type(ty_down[ty_n - 1]) : -1);
    if (en_playing && live_pull_deg >= 0) {
        pull_deg(live_pull_deg);
        restrike |= RS_SYN; /* a lead note held over the change is struck again in the type */
    }
}

/* a key goes down or up: the band's chord is the last white key's still down, its type the last black key's */
static void key_set(int note, int down)
{
    const int black = note && key_deg(note) < 0;
    uint8_t *ks = black ? ty_down : key_down, *kn = black ? &ty_n : &key_n;
    const int was = *kn ? ks[*kn - 1] : 0;
    int i, k = 0, now;
    if (note == 58) { /* A#3 gives the harmony back to the song; with no chord held it does nothing */
        if (down && en_playing && live_pull_deg >= 0)
            pull_free();
        return;
    }
    if (black && key_type(note) < 0) /* F#3 and G#3 do nothing */
        return;
    if (!note) { /* 0 is no note here: let go, it is every key let go (MIDI's all notes off) */
        if (!down && ty_n) {
            ty_n = 0;
            key_retype();
        }
        if (!down && key_n) {
            key_n = 0;
            key_play(0);
        }
        return;
    }
    for (i = 0; i < *kn; i++) /* the note leaves its place among the keys that are down */
        if (ks[i] != note)
            ks[k++] = ks[i];
    if (down) {
        if (k == KEY_MAX) /* more keys than places: the first one pressed is forgotten */
            for (k = 0; k < KEY_MAX - 1; k++)
                ks[k] = ks[k + 1];
        ks[k++] = (uint8_t)note;
    }
    *kn = (uint8_t)k;
    now = k ? ks[k - 1] : 0;
    if (black) {
        if (now != was) /* the type changes: a black key pressed, or let go over none or another */
            key_retype();
    } else if (down ? now : now != was) { /* a key pressed again strikes its chord again; let go, the key under it takes the chord back */
        key_play(now);
    }
}

static void regrow(void)
{
    const bm_arr_t *a;
    const bm_phrase_t *gp, *sp, *hp;
    int transposing = sub_changed; /* a live switch: set only while playing, or by the stop that ends a passage */
    uint8_t cur_bar = 0u, bidx = 0u;
    int dom_v = 0;

    sub_changed = 0u;
    if (transposing) { /* the new band takes the song over as it is: its riffs, its order and its place in it */
        cur_bar = (sec_bar > 0u) ? (uint8_t)(sec_bar - 1u) : 0u;
        bidx = cur_bar & 3u;
        sec_len = section_target_bars(sec); /* the section's length is the band's */
    } else {
        form_kept = 0u;
        song_compose(cur_sub);
        form_pos = 0u;
        song_cycle = 0u;
        sec = song.form[0];
        en_section = sec;
        en_form_pos = 0u;
        sec_bar = 0u;
        sec_len = section_target_bars(sec);
        cur_bar = 0u;
        bidx = 0u;
        en_sec_prog = 0.0f;
        sec_next_pending = 0; /* only a new song drops an EDIT that waits */
        det_tap = 0;
        phrase_prepare(0);
    }

    if (!transposing) {
        pull_end();
        if (en_playing && key_n) { /* a new song under a key still down starts on that key's chord (PLAY starts stopped) */
            live_pull_deg = key_deg(key_down[key_n - 1]);
            en_live_key = key_down[key_n - 1];
        }
    }
    pull_hold(); /* a chord held at the middle of a passage stays held, on its degree */
    if (transposing)
        shriek.tgt = 0.0f;
    else
        shriek.active = 0;
    shriek.hold = shriek.start_in = 0; /* no howl waits or is held on into the song that begins */
    clean_end(); /* nor the clean voice */

    gp = active_gtr_phrase(cur_bar);
    sp = active_syn_phrase(cur_bar);
    hp = gp ? gp : sp;

    if (live_pull_deg >= 0) {
        deg = live_pull_deg;
    } else if (transposing && hp) {
        int m = (nsteps > 0) ? nsteps : 1;
        deg = ((int)hp->bar_deg[bidx] + cur_var.transpose_deg) % m;
        if (deg < 0) deg += m;
        dom_v = ((hp->pflags & PH_DOM_V_B4) != 0u && bidx == 3u && deg == 4);
    } else {
        deg = 0;
        dom_v = 0;
    }

    if (!transposing) {
        if (sec == SEC_INTRO) {
            const bm_intro_t *is = intro_spec();
            arr_gtr  = (is->flags & IF_GTR_SWELL) ? ((float)is->gtr_b[0] * 0.002f) : ((float)is->gtr_b[0] * 0.01f);
            arr_syn  = (is->flags & IF_SYN_SWELL) ? ((float)is->syn_b[0] * 0.002f) : ((float)is->syn_b[0] * 0.01f);
            arr_bass = (float)is->bas_b[0] * 0.01f;
            arr_drm  = (float)is->drm_b[0] * 0.01f;
            arr_wind = (float)is->wnd_b[0] * 0.01f;
            if ((is->flags & IF_WIND_GUST) && wind_vol < 0.08f)
                arr_wind *= 1.85f;
            arr_shk  = (float)is->shk_b[0] * 0.01f;
        } else {
            a = arr_row(sec);
            arr_gtr = (float)a->gtr * 0.01f;
            arr_syn = (float)a->syn * 0.01f;
            arr_bass = (float)a->bass * 0.01f;
            arr_drm = (float)a->drm * 0.01f;
            arr_wind = (float)a->wind * 0.01f;
            arr_shk = (float)a->shk * 0.01f;
        }
    }

    syn_retarget(dom_v);
    bass_to(chord_pcs[0], transposing ? 0 : 1);

    restrike = transposing ? RS_BOTH : 0u; /* a note that is held is the new band's now */
    if (!transposing) {
        gtr_set_strings(0, scale_note(0, 36), 0, ART_SUST, chord_pcs[0]);
        gtr_set_strings(1, scale_note(0, 36), 0, ART_SUST, chord_pcs[0]);
    }
    gtr_update_filters();

    if (!transposing && sec != SEC_INTRO) {
        a = arr_row(sec);
        if (en_playing && (a->flags & ARR_CRASH_IN) && par[P_DRUMS] > 0 && a->drm > 0)
            drum_fire(3, 0.90f, groove_to_kit(a->dgroove), 0);
    }

    publish_bar_riff((sec == SEC_INTRO && intro_spec()->gtr_b[bidx] == 0u) ? 0 : gp, sp, bidx);
    {
        uint16_t dm[EN_NDRUM];
        int ek;
        drum_masks(gp, bidx, 0, 0, &ek, dm);
    }
}

/* ------------------------------------------------- the preset passage --- */
/* How cur_sub's band arranges the six layers in the bar that plays, each 0 to 1 */
static void arr_levels(float t[LAY_N])
{
    const bm_arr_t *a = arr_row(sec);
    t[LAY_GTR] = (float)a->gtr * 0.01f;
    t[LAY_SYN] = ((a->flags & ARR_SYN_BAR5) && sec_bar < 5u) ? 0.0f : (float)a->syn * 0.01f;
    t[LAY_BASS] = (float)a->bass * 0.01f;
    t[LAY_DRM] = (float)a->drm * 0.01f;
    t[LAY_WIND] = (float)a->wind * 0.01f;
    t[LAY_SHK] = (float)a->shk * 0.01f;

    /* Progressive 4-bar INTRO Bank envelopes (per-bar instrument staging + guitar/synth swells!) */
    if (sec == SEC_INTRO) {
        const bm_intro_t *is = intro_spec();
        uint8_t ib = cur_ib();
        t[LAY_GTR] = (float)is->gtr_b[ib] * 0.01f;
        t[LAY_SYN] = (float)is->syn_b[ib] * 0.01f;
        t[LAY_BASS] = (float)is->bas_b[ib] * 0.01f;
        t[LAY_DRM] = (float)is->drm_b[ib] * 0.01f;
        t[LAY_WIND] = (float)is->wnd_b[ib] * 0.01f;
        if ((is->flags & IF_WIND_GUST) && wind_vol < 0.08f)
            t[LAY_WIND] *= 1.85f;
        t[LAY_SHK] = (float)is->shk_b[ib] * 0.01f;
    }
}

static void alt_levels(float t[LAY_N]) /* and how the passage's other band does */
{
    pas_swap();
    arr_levels(t);
    pas_swap();
}

/* PRESETS turned while the song plays, before the new preset's values come: where each layer starts from.
 * A passage this cuts short leaves its two bands, what each has on and the levels of its layers. With none,
 * the band that plays has on what sounds, at full */
static void pas_cut(void)
{
    int l;
    if (pas.bars) {
        for (l = 0; l < LAY_N; l++)
            pas.lev0[l][0] = pas.lev[l][0], pas.lev0[l][1] = pas.lev[l][1];
        return;
    }
    pas.on[0] = pas.on[1] = 0u;
    for (l = 0; l < LAY_N; l++) {
        const int on = par[LAY_VOL[l]] > 0;
        pas.on[0] |= (uint8_t)(on << l);
        pas.lev0[l][0] = 0.0f;
        pas.lev0[l][1] = (float)on;
    }
}

static void pas_start(void) /* C_REGROW after a C_SUBGENRE while playing: the values between them wait in pas */
{
    uint8_t sounded = 0u, has_on = 0u; /* bit l: layer l has a level above 0 in what sounds, and in the new preset */
    int p, l;
    sub_changed = 0u;
    det_tap = 0; /* no detour starts in a passage; one that plays ends at the next bar line (det_bar()) */
    pas.bars = PAS_BARS + 1;
    pas.root0 = (uint8_t)par[P_ROOT];
    pas.pool0 = (uint16_t)pool;
    pas.len = (uint16_t)(((16u - (sixteenth & 15u)) & 15u) + PAS_BARS * 16 + 1); /* sixteenths from the knob to the end */
    pas.left = (float)pas.len;
    pas.glide = PAS_GLIDE;
    pas.by_alt = 0u;
    pas.at_turn = cur_sub;
    /* the new band waits beside the one that plays. When PRESETS came back to the preset that plays, the
     * band the passage cut short had beside it stays, for the layers it alone plays.
     * shortcut: a passage has two bands, so a second switch to a third preset drops one. A layer that band
     * alone played goes on in whichever of the two plays it, at the level it has; when neither does in this
     * section, it is dropped in a fifth of a second. Upgrade if a second switch is still heard to cut a layer */
    if (pas.sub != cur_sub) {
        pas.alt = pas.sub;
        keep_draw_sequence();
    }
    for (l = 0; l < LAY_N; l++) {
        const int had = par[LAY_VOL[l]] > 0, has = pas.par[LAY_VOL[l]] > 0;
        sounded |= (uint8_t)(had << l);
        has_on |= (uint8_t)(has << l);
        if (had == has)
            continue;
        /* a layer off in what sounds or in the new preset does not glide: its fade is its way. Its amounts
         * stay as they sound until the passage ends, or are the new preset's from here */
        pas.glide &= ~LAY_PARS[l];
        for (p = 0; has && p < P_NPARAMS; p++)
            if ((LAY_PARS[l] & PAS_GLIDE) >> p & 1u)
                apply(p, pas.par[p]);
    }
    for (p = 0; p < P_NPARAMS; p++)
        pas.from[p] = par[p];
    /* the new preset's layers are the new band's, or the playing band's when PRESETS came back to it */
    pas.on[pas.sub != cur_sub] = has_on;
    pas_layers();
    for (l = 0; l < LAY_N; l++) /* a layer that was off is not heard: its fade starts where it is to be */
        if (!(sounded >> l & 1u))
            lay_fade[l] = pas.fade[l];
}

/* The new band takes the song over, at the middle or at a stop before it: the song is still the one written for
 * the old band's preset. Not when PRESETS came back to the preset that plays */
static void pas_band(void)
{
    if (pas.sub == cur_sub)
        return;
    if (pas.bars) { /* the two bands change places */
        pas_swap();
        pas.by_alt = 0u;
    } else { /* a stop before the passage began */
        cur_sub = pas.sub;
        keep_draw_sequence();
    }
    sub_changed = 1u; /* a live switch, to apply() and to regrow() */
    form_kept = 1u;
}

/* Each sixteenth of a passage: whose each layer is. A band plays a layer when it arranges it in this bar and
 * its preset has it on. A layer both bands play is the playing band's. One that only one of them plays is
 * that band's, before the middle and after it, and fades across the passage: out when that is the old band,
 * in when it is the new one. So a layer's level crosses from what the old band does with it to what the new
 * one does, and steps only where a section line changes either. One neither plays is silent, whatever the
 * knobs that sound say. A layer's choices are those of its band's preset, so they turn at the middle only
 * for a layer the playing band has.
 * The level a layer crosses from is the one it had at the knob turn (lev0): 1 where the band that played
 * then plays the layer and 0 where it does not, or what a passage cut short there had made of them */
static void pas_layers(void)
{
    /* the part of the sixteen bars that is played: 0 through the bar of the knob turn.
     * shortcut: REC held in the bar of the knob turn moves the start of the fades off the first bar line, by
     * a bar at most, as the glides, which start at the knob, share pas.left; upgrade if that is heard */
    const float done = fm_clampf(1.0f - pas.left / (float)(PAS_BARS * 16), 0.0f, 1.0f);
    const int cur_new = cur_sub == pas.sub, cur_at_turn = cur_sub == pas.at_turn;
    float cur[LAY_N], alt[LAY_N];
    int l, p, k;
    arr_levels(cur);
    alt_levels(alt);
    pas.by_alt = 0u;
    for (l = 0; l < LAY_N; l++) {
        const int cur_on = pas.on[0] >> l & 1, alt_on = pas.on[1] >> l & 1;
        const int cur_plays = cur[l] > 0.0f && cur_on, alt_plays = alt[l] > 0.0f && alt_on;
        const int by_new = (alt_plays && !cur_plays) ? !cur_new : cur_new; /* is the layer the new band's? */
        if (alt_plays && !cur_plays)
            pas.by_alt |= (uint8_t)(1u << l);
        for (k = 0; k < 2; k++) { /* were the playing band's section without the layer, or with it */
            const int plays = k && cur_on;
            const int at_turn_has = cur_at_turn ? k : alt[l] > 0.0f; /* is it in the section of the band of the knob turn? */
            const float from = plays || alt_plays ? pas.lev0[l][at_turn_has] : 0.0f;
            pas.lev[l][k] = from + ((float)(cur_new ? plays : alt_plays) - from) * done;
        }
        pas.fade[l] = pas.lev[l][cur[l] > 0.0f];
        for (p = 0; p < P_NPARAMS; p++)
            if ((LAY_PARS[l] & LAY_CHOICES) >> p & 1u) {
                const int v = by_new ? pas.par[p] : pas.from[p];
                if (v != par[p])
                    apply(p, v);
            }
    }
}

/* How many of n steps a passage of `of` bars has made `done` bar lines after its first: they are spread evenly
 * over it, none at its first bar line and all at its last */
static int share(int n, int done, int of) { return (2 * n * done + of) / (2 * of); }
static int pas_share(int n) { return share(n, PAS_BARS + 1 - pas.bars, PAS_BARS); }

/* The scale `from` on its way to the scale `to`, `done` bar lines into a passage of `of` bars: it takes its notes
 * one at a time, the lowest that leaves for the lowest that comes */
static uint32_t scale_toward(uint32_t from, uint32_t to, int done, int of)
{
    uint32_t out = from & ~to, in = to & ~from, a, b; /* the notes that leave, and that come */
    int n = 0;
    for (a = out, b = in; a | b; a &= a - 1u, b &= b - 1u)
        n++; /* the larger of the two counts: a scale that grows or shrinks has notes with no partner */
    for (n = share(n, done, of); n > 0; n--) {
        from = (from & ~(out & (0u - out))) | (in & (0u - in));
        out &= out - 1u;
        in &= in - 1u;
    }
    return from;
}

/* A passage's bar line moves the key: nothing of the old one stays on, and the bar line that follows makes the
 * chord and the bass */
static void key_step(int root, uint32_t scale)
{
    if (root == par[P_ROOT] && scale == pool)
        return;
    syn_notes_off();
    par[P_ROOT] = (int16_t)root;
    pool = scale;
    scale_set();
    pull_hold(); /* a degree held on the keys stays that degree */
    restrike = RS_BOTH;
}

static void mode_key(void) /* each bar line of the mode's passage, unless frozen */
{
    mode_pas.bars--;
    key_step(par[P_ROOT], scale_toward(mode_pas.pool0, mode_pas.pool | 1u, MODE_BARS - mode_pas.bars, MODE_BARS));
    if (!mode_pas.bars)
        par[P_MODE] = (int16_t)mode_pas.mode;
}

static void mode_end(void) /* the mode's passage cut short: the new mode at once, the scale where it is */
{
    if (mode_pas.bars)
        par[P_MODE] = (int16_t)mode_pas.mode;
    mode_pas.bars = 0;
}

/* Each bar line of a passage, unless frozen: the key is a step nearer the new preset's when its turn comes.
 * The root goes a semitone at a time, by the shorter way round. The scale takes its notes one at a time,
 * the lowest that leaves for the lowest that comes */
static void pas_key(void)
{
    int d = (pas.par[P_ROOT] - (int)pas.root0 + 18) % 12 - 6; /* -6..5: a tritone goes down */
    key_step(((int)pas.root0 + (d < 0 ? -pas_share(-d) : pas_share(d)) + 12) % 12,
             scale_toward(pas.pool0, pas.pool | 1u, PAS_BARS + 1 - pas.bars, PAS_BARS));
}

static void pas_step(uint32_t step) /* each sixteenth of a passage, unless frozen */
{
    int p, to_end;
    float u;
    if (step == 0u && --pas.bars == PAS_HALF) { /* the bar line in the middle */
        pas_band();
        for (p = 0; p < P_NPARAMS; p++) /* the root and the scale are pas_key()'s, a layer's choices pas_layers()'s */
            if (!((PAS_GLIDE | LAY_CHOICES) >> p & 1u) && p != P_ROOT && pas.par[p] != par[p])
                apply(p, pas.par[p]);
    }
    /* This sixteenth takes its share of what the glides and fades have left: one sixteenth, while pas.left
     * is the sixteenths to the last bar line. REC released on another sixteenth of the bar than it was
     * pressed on changes that count, and they go on from where they waited, over the sixteenths there are.
     * The product first: of two whole numbers and under 2^24, it is exact, so pas.left stays whole without
     * REC. A release in the passage's last bar leaves few sixteenths, and what is left is made in them */
    to_end = (int)pas.bars * 16 - (int)step;
    pas.left = pas.left * (float)to_end / (float)(to_end + 1);
    u = fm_clampf(1.0f - pas.left / (float)pas.len, 0.0f, 1.0f);
    for (p = 0; p < P_NPARAMS; p++)
        if (pas.glide >> p & 1u) {
            int v = (int)((float)pas.from[p] + (float)(pas.par[p] - pas.from[p]) * u + 0.5f);
            if (v != par[p])
                apply(p, v); /* whole steps: the filters behind Gain, Trem and Kvlt move a few times a bar */
        }
    if (pas.bars)
        pas_layers();
    else { /* its last bar line: what did not glide is the new preset's too, and then the song's riffs */
        for (p = 0; p < P_NPARAMS; p++)
            if (pas.par[p] != par[p])
                apply(p, pas.par[p]);
        song_restyle();
    }
    if (sub_changed) /* after the turn, with the band's knobs in place */
        regrow();
}

static void pas_land(void) /* a passage cut short: the whole new preset, its key too, at once */
{
    int p;
    pas.bars = 0;
    sub_changed = 1u; /* as in a live switch, apply() leaves the chord to the regrow() that follows */
    cur_sub = pas.sub;
    for (p = 0; p < P_NPARAMS; p++)
        apply(p, pas.par[p]);
    pool_set(pas.pool);
}

static void mode_land(void) /* a stop or a new song ends the mode's passage on the new mode, its scale too */
{
    if (mode_pas.bars) {
        mode_end();
        pool_set(mode_pas.pool);
    }
}

static void new_song(void) /* a new song ends a passage: it is the new preset's, or in the new mode */
{
    if (passing())
        pas_land();
    mode_land();
    sub_changed = 0u; /* no live switch: regrow() composes */
    regrow();
}

static void quiet(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        gtr[i].pick_env = gtr[i].gate_env = 0.0f;
        gtr[i].str_env[0] = gtr[i].str_env[1] = gtr[i].str_env[2] = 0.0f;
        gtr[i].gated = 1;
    }
    for (i = 0; i < EN_NSYN; i++)
        syn[i].amp = syn[i].env = 0.0f;
    for (i = 0; i < EN_NDRUM; i++)
        drum[i].on = 0;
    bass.amp = 0.0f;
    shriek.active = 0; shriek.env = 0.0f; shriek.hold = shriek.singer = shriek.start_in = 0;
    clean_end();
    clean.on = 0;
    notes_off();
}

static void zero(void *at, uint32_t bytes) /* the device has no memset */
{
    uint8_t *b = (uint8_t *)at;
    while (bytes--) *b++ = 0;
}

void en_init(void)
{
    int i;
    for (i = 0; i <= SN; i++)
        sint[i] = fm_sinf((float)i * (FM_TWO_PI / (float)SN));
    plate_init();
    dirt_init();
    tanh_init();
    for (i = 0; i < TAPE_N; i++) tape[i] = 0;
    for (i = 0; i < (int)CHOR_N; i++) chor_buf[0][i] = chor_buf[1][i] = 0.0f;
    for (i = 0; i < (int)CABR_N; i++) cabr_buf[0][i] = cabr_buf[1][i] = 0.0f;
    for (i = 0; i < (int)DROOM_N; i++) droom[i] = 0;
    for (i = 0; i < (int)WF_N; i++) wf_buf[0][i] = wf_buf[1][i] = 0.0f;
    for (i = 0; i < (int)FOR_N; i++) for_buf[0][i] = for_buf[1][i] = 0.0f;
    chor_w = cabr_w = droom_w = 0;
    droom_quiet = DROOM_N;
    chor_lfo = 0.0f;
    droom_lp_l = droom_lp_r = droom_hp_l = droom_hp_r = droom_env = 0.0f;
    zero(&tfx, sizeof tfx);
    tfx.drop_env_l = tfx.drop_env_r = 1.0f;
    tfx.drop_tgt_l = tfx.drop_tgt_r = 1.0f;
    tfx.drop_cd = (int32_t)(1.4f * EN_SR);
    tfx.wand_cd = (int32_t)(0.3f * EN_SR);
    tape_w = tape_ph = 0;
    tape_acc = tape_lp = tape_hp = tape_p1 = tape_p2 = tape_c1 = tape_c2 = 0.0f;
    echo_len = 0.0f;
    q_r = q_w = 0;
    en_playing = en_frozen = en_ext = 0; /* stopped, so that a preset loaded next is not a live switch */
    pulse = 0; sixteenth = en_bars = 0; pulse_left = 0.0f; /* a MIDI Continue goes on from the song's start */
    /* every en_init starts the same songs with the same sound, so a test can play one song twice: the song's draws
     * and the noise start again */
    rng = 0x6661993Au;
    nstate = 0x1337BEEFu;
    cur_sub = SUB_RAW;
    mode_pas.bars = 0;
    sub_changed = 0u;
    pas.bars = 0;
    lay_alt = 0u;
    key_n = ty_n = 0; /* no key is down, white or black */
    key_ty = -1;
    last_gtr_art = ART_REST; /* a tie that opens a song is played by what the guitars did last */
    for (i = 0; i < 2; i++) {
        gtr[i].ph[0] = 0.0f; gtr[i].ph[1] = 0.33f; gtr[i].ph[2] = 0.67f;
        gtr[i].str_env[0] = gtr[i].str_env[1] = gtr[i].str_env[2] = 0.0f;
        gtr[i].str_wait[0] = gtr[i].str_wait[1] = gtr[i].str_wait[2] = 0;
        gtr[i].pos[0] = gtr[i].pos[1] = gtr[i].pos[2] = ~0u; /* no recorded note plays */
        gtr[i].last[0] = gtr[i].last[1] = gtr[i].last[2] = gtr[i].tail = 0.0f;
        gtr[i].rec[0] = gtr[i].rec[1] = gtr[i].rec[2] = 0;
        gtr[i].line_at[0] = gtr[i].line_at[1] = gtr[i].line_at[2] = 0u;
        gtr[i].pick_env = 0.0f; gtr[i].pick_dec = fm_expf(-6.9f / (0.10f * EN_SR));
        gtr[i].bright_env = 0.0f; gtr[i].bright_dec = fm_expf(-6.9f / (0.05f * EN_SR));
        gtr[i].pick_pitch = 0.0f; gtr[i].sag_env = 0.0f; gtr[i].drift_ph = 0.27f * (float)i;
        gtr[i].str_lp = gtr[i].pick_noise = gtr[i].pick_lp = gtr[i].pick_hp = 0.0f;
        gtr[i].hp_s = gtr[i].post_hp = 0.0f;
        gtr[i].scoop_s0 = gtr[i].scoop_s1 = 0.0f;
        gtr[i].mid_s0 = gtr[i].mid_s1 = 0.0f;
        gtr[i].cab_s0 = gtr[i].cab_s1 = gtr[i].cab2_s0 = gtr[i].cab2_s1 = 0.0f;
        gtr[i].gate_env = 0.0f; gtr[i].vib_ph = 0.35f * (float)i;
        gtr[i].wait = gtr[i].subtrem = 0;
        gtr[i].gated = 1; gtr[i].stroke = (uint8_t)i;
    }
    /* each voice is zeroed whole, as it is when the device starts: no field of it sounds on from the last song */
    zero(syn, sizeof syn);
    for (i = 0; i < EN_NSYN; i++) {
        float p = (SYN_PAN[i] + 1.0f) * (FM_PI / 4.0f);
        syn[i].note = syn[i].target = (float)(52 + 5 * i);
        syn[i].pan = SYN_PAN[i];
        syn[i].gl = fm_cosf(p); syn[i].gr = fm_sinf(p);
        syn[i].ph[0] = 0.17f * (float)i; syn[i].ph[1] = 0.43f * (float)i;
        syn[i].vib_ph = 0.25f * (float)i;
    }
    zero(drum, sizeof drum);
    for (i = 0; i < EN_NDRUM; i++)
        drum[i].gm = DRUM_GM[i];
    zero(&bass, sizeof bass);
    zero(&wind, sizeof wind);
    zero(&shriek, sizeof shriek);
    zero(&clean, sizeof clean);
    kv_hp_l = kv_hp_r = kv_lp1_l = kv_lp1_r = kv_lp2_l = kv_lp2_r = 0.0f;
    kv_bp_s0l = kv_bp_s1l = kv_bp_s0r = kv_bp_s1r = kv_air_l = kv_air_r = 0.0f;
    hiss_gate = kick_duck_env = gtr_play_gate = syn_gate = choir_lfo = syn_wow_ph = 0.0f;
    for (i = 0; i < LAY_N; i++)
        lay_fade[i] = 1.0f;
    /* apply() moves the chord by the scale and by a note the band holds: neither is the last song's */
    nsteps = deg = 0;
    pull_end();
    for (i = 0; i < P_NPARAMS; i++)
        apply(i, PARAMS[i].def);
    pool_set(EN_MODE_POOL[par[P_MODE]]);
    regrow();
    pl_decay = pl_decay_t;
    rev_in_gain = 1.0f; /* a freeze shut the reverb's input */
}

/* ----------------------------------------------------------- transport --- */
static void clock_pulse(void)
{
    if (pulse == 0)
        tick();
    if (!en_ext)
        midi(0xF8, 0, 0);
    if (++pulse >= 6)
        pulse = 0;
}

static void play_start(int from_top)
{
    if (from_top) {
        pulse = 0;
        sixteenth = 0;
        new_song();
    }
    pulse_left = 0.0f;
    en_playing = 1;
    if (!en_ext)
        midi(from_top ? 0xFA : 0xFB, 0, 0);
}

static void play_stop(void)
{
    en_playing = 0; /* first, so the turn below sends no note */
    if (sec >= SEC_BUILDUP) { /* a stop drops a detour: the song is back in the section it left, at its first bar */
        sec = song.form[form_pos];
        en_section = sec;
        sec_bar = 0;
        sec_len = section_target_bars(sec);
        en_sec_prog = 0.0f;
        det_tap = 0; /* and the second tap that waited in it, which would start a new buildup */
    }
    /* a stop ends a passage on the new preset. The song turns here as it does at the middle, if it has not
     * yet, so MIDI continue goes on from its place, and in the new key */
    if (passing()) {
        pas_band();
        pas_land();
        regrow();
        song_restyle();
    }
    mode_land(); /* and the mode's passage on the new mode */
    pull_end(); /* stopped, the band keeps no chord: no bar line comes to give it back */
    gtr[0].wait = gtr[1].wait = gtr[0].subtrem = gtr[1].subtrem = 0;
    shriek.tgt = 0.0f;
    shriek.hold = shriek.start_in = 0;
    clean_end();
    if (!en_ext)
        midi(0xFC, 0, 0);
    notes_off();
}

/* does a tap of SEL start anything? Not while stopped, in a preset passage or in the breakdown */
static int det_open(void) { return en_playing && !passing() && sec != SEC_BREAKDOWN; }

int en_detour(void) /* on the UI's side: the answer is as the engine stands, as en_sounding()'s is */
{
    if (!det_open())
        return 0;
    post(C_DETOUR, 0, 0);
    return sec == SEC_BUILDUP ? SEC_BREAKDOWN : SEC_BUILDUP;
}

static void drain(void)
{
    while (q_r != q_w) {
        uint32_t c = q[q_r % QN];
        int a = (int)(c >> 16 & 0xFFu), b = (int)(int16_t)(c & 0xFFFFu);
        BARRIER();
        q_r++;
        switch (c >> 24) {
        case C_SET:
            if (a >= P_NPARAMS)
                break;
            if (sub_changed) { /* the new preset's value: it waits for the passage */
                pas.par[a] = (int16_t)par_clamp(a, b);
                break;
            }
            if (a == P_MODE)
                mode_pas.bars = 0; /* the mode set outright: no passage of its own goes on to another */
            apply(a, b);
            if (pas.bars) { /* a knob turned during a passage: that value is where the knob says, at once */
                int l;
                pas.par[a] = pas.from[a] = par[a];
                pas.glide &= ~(1u << a);
                for (l = 0; l < LAY_N; l++) /* a layer's level: both presets have the layer on, or off, as the knob says */
                    if (LAY_VOL[l] == a) {
                        const unsigned on = par[a] > 0;
                        if (on && !(pas.on[cur_sub != pas.at_turn] >> l & 1u))
                            pas.lev0[l][1] = 1.0f; /* on for the band of the knob turn from here: full where it plays the layer, not the silence it had */
                        pas.on[0] = (uint8_t)((pas.on[0] & ~(1u << l)) | on << l);
                        pas.on[1] = (uint8_t)((pas.on[1] & ~(1u << l)) | on << l);
                        pas_layers(); /* here, not at the next sixteenth: REC holding the song keeps that one waiting */
                    }
                if (a == P_ROOT)
                    pas.root0 = (uint8_t)par[a]; /* the key steps from here, and this is where it is going */
            }
            break;
        case C_POOL:
            pas.pool = (uint16_t)(b & 0xFFF);
            mode_end(); /* a scale set by hand ends the mode's passage: the scale is this one */
            if (!passing()) /* in a passage it is where the scale is going, a note at each of its steps */
                pool_set(pas.pool);
            break;
        case C_MODE:
            a = (unsigned)a < EN_NMODES ? a : 0;
            if (passing()) { /* in a preset's passage: where its scale is going, from the scale that sounds (no note
                              * that has left comes back), and the mode as a knob turned in it */
                pas.pool = (uint16_t)(b & 0xFFF);
                pas.pool0 = (uint16_t)pool;
                if (!sub_changed)
                    apply(P_MODE, a);
                pas.par[P_MODE] = pas.from[P_MODE] = (int16_t)a;
            } else if (en_playing) {
                mode_pas.bars = MODE_BARS + 1;
                mode_pas.mode = (uint8_t)a;
                mode_pas.pool0 = (uint16_t)pool;
                mode_pas.pool = (uint16_t)(b & 0xFFF);
            } else {
                mode_pas.bars = 0;
                apply(P_MODE, a);
                pool_set((uint32_t)b & 0xFFFu);
            }
            break;
        case C_PLAY:
            if (a && !en_playing) play_start(1);
            else if (!a && en_playing) play_stop();
            break;
        case C_NEXT:
            if (en_playing) sec_next_pending = 1;
            else section_advance();
            break;
        case C_DETOUR:
            if (det_open()) det_tap = 1;
            break;
        case C_FREEZE: en_frozen = (uint8_t)(a != 0); break;
        case C_KEY: key_set(a, b); break;
        case C_SUBGENRE:
            {
                uint8_t ns = (uint8_t)((unsigned)a < EN_NSUBGENRES ? a : 0);
                int p;
                if (en_playing && ns != (passing() ? pas.sub : cur_sub)) {
                    /* a live switch: a passage that runs stops where it is, and the new one starts at C_REGROW */
                    if (!sub_changed) /* not a turn more before C_REGROW: the passage is stopped by then */
                        pas_cut();
                    mode_end(); /* the preset's passage takes the scale from where the mode's has it */
                    for (p = 0; p < P_NPARAMS; p++)
                        pas.par[p] = par[p];
                    pas.pool = (uint16_t)pool;
                    pas.bars = 0;
                    pas.sub = ns;
                    sub_changed = 1u;
                } else if (!passing()) {
                    cur_sub = ns;
                }
            }
            break;
        case C_SEED:
            rng ^= ((uint32_t)(uint16_t)b * 2654435761u) ^ ((uint32_t)a * 0x9E3779B9u);
            if (!rng) rng = 0x6661993Au;
            rnd(); rnd();
            break;
        case C_CLOCK:
            en_ext = 1; ext_age = 0;
            if (a == EN_CLK_TICK) { if (en_playing) clock_pulse(); }
            else if (a == EN_CLK_START) play_start(1);
            else if (a == EN_CLK_CONTINUE) { if (!en_playing) play_start(0); }
            else if (en_playing) play_stop();
            break;
        case C_PANIC: quiet(); break;
        case C_REGROW:
            if (sub_changed && en_playing) pas_start();
            else new_song();
            break;
        }
    }
}

/* ----------------------------------------------------------- DSP render --- */
#define BLK 256
static float mixl[BLK], mixr[BLK], rsend[BLK], esend[BLK];
static float gtrl[BLK], gtrr[BLK];

static inline float chor_rd(int s, float d)
{
    int k = (int)d;
    float f = d - (float)k;
    uint32_t i0 = (chor_w - (uint32_t)k) & CHOR_M;
    uint32_t i1 = (i0 - 1u) & CHOR_M;
    float a = chor_buf[s][i0], c = chor_buf[s][i1];
    return a + (c - a) * f;
}

/* A slow sine's phase after n samples, stepped one add at a time as a sample loop steps it. The sum rounds as it
 * always did (a tenth of a percent of so small a step), so the sine keeps its pace and the layer its sound */
static inline float phase_run(float ph, float inc, uint32_t n)
{
    if (ph + (float)n * inc < 0.999f) { /* no wrap in sight */
        while (n--)
            ph += inc;
    } else {
        while (n--) {
            ph += inc;
            if (ph >= 1.0f) ph -= 1.0f;
        }
    }
    return ph;
}

/* A slow sine drawn as a straight line over a chunk of n samples encloses less than the sine does, by a twelfth of
 * the square of the angle it turns in the chunk. Its depth times this, and what sums the line over the chunk (a
 * string's phase, from a bend of its pitch) ends the chunk where the sine itself would have left it */
static inline float chord_lift(float inc, uint32_t n)
{
    const float turn = FM_TWO_PI * inc * (float)n;
    return 1.0f + turn * turn * (1.0f / 12.0f);
}

/* A countdown that a sample loop would test for every sample (`if (c > 0 && --c == 0)`), taken a stretch of
 * samples at a time. countdown_due: 1 when it runs out at this sample; else `len` ends before the sample where
 * it does. countdown_spend: the stretch is rendered */
static inline int countdown_due(int32_t *c, uint32_t *len)
{
    if (*c == 1) {
        *c = 0;
        return 1;
    }
    if (*c > 1 && (uint32_t)(*c - 1) < *len)
        *len = (uint32_t)(*c - 1);
    return 0;
}
static inline void countdown_spend(int32_t *c, uint32_t len)
{
    if (*c > 0)
        *c -= (int32_t)len;
}

#ifdef EN_HOST /* tests/host/bm_test.c holds both to what a loop does that steps and tests for every sample */
int en_test_countdown(int32_t *c, uint32_t n, uint32_t most)
{
    uint32_t j, len;
    int at = -1;
    for (j = 0; j < n; j += len) {
        len = n - j < most ? n - j : most;
        if (countdown_due(c, &len))
            at = (int)j;
        countdown_spend(c, len);
    }
    return at;
}
float en_test_phase_run(float ph, float inc, uint32_t n) { return phase_run(ph, inc, n); }
#endif

/* A string of a guitar on one line (gtr_line()): its recorded note at `at`, which goes back and forth over the
 * note's last LINE_LOOP once it is past `end` */
static inline __attribute__((always_inline)) float line_str(const uint8_t *pcm, uint32_t at, uint32_t end)
{
    return pcm_at(pcm, at < end ? at : at - end < LINE_LOOP ? end - (at - end) : at - 2u * LINE_LOOP);
}

/* The strings of a guitar on a recorded string over a stretch of `n` samples, into line_raw: each reads the recorded
 * note of its range (C3 to 53, B3 to 64, B4 to 76, G#5 above) at its pitch's speed, one string a note (`bend` is the
 * pitch's bend at the stretch's first sample). With `stroke`, or where a trigger picked the string (line_at 0),
 * the note starts again, from a place in its first 25 ms that the noise's state `ns` chooses: from the same frame
 * every stroke was the same sound. Its strings' state is its own, in render_guitars() where it is inlined: among
 * that function's own for a whole stretch, or behind a call, it cost every preset 0.5 to 1.5 % more instructions */
static float line_raw[BLK] EN_POOL;
static inline __attribute__((always_inline)) void line_fill(gtr_t *g, uint32_t n, float bend, int stroke, uint32_t ns)
{
    const float frames = (1.0f + bend) * EN_SR * 65536.0f;
    const pcm_note_t *r0, *r1, *r2;
    const uint8_t *p0, *p1, *p2;
    uint32_t e0, e1, e2, i0, i1, i2, a0, a1, a2, j;
    float g0, g1, g2;
    int k;
    for (k = 0; k < GTR_NSTR; k++)
        if (stroke || g->line_at[k] == 0u) {
            const uint32_t r = (ns + (uint32_t)k * 0x9E3779B9u) * 2654435761u;
            g->line_at[k] = 1u + (r >> 16) * LINE_LATE;
            g->rec[k] = (uint8_t)(g->note[k] <= 53 ? 0 : g->note[k] <= 64 ? 1 : g->note[k] <= 76 ? 2 : 3);
        }
    r0 = &GUITAR_NOTE[g->rec[0]]; r1 = &GUITAR_NOTE[g->rec[1]]; r2 = &GUITAR_NOTE[g->rec[2]];
    p0 = NOTES_PCM + r0->at; p1 = NOTES_PCM + r1->at; p2 = NOTES_PCM + r2->at;
    e0 = (r0->len - 2u) << 16; e1 = (r1->len - 2u) << 16; e2 = (r2->len - 2u) << 16;
    i0 = (uint32_t)(g->inc[0] * frames * r0->step); i1 = (uint32_t)(g->inc[1] * frames * r1->step);
    i2 = (uint32_t)(g->inc[2] * frames * r2->step);
    a0 = g->line_at[0]; a1 = g->line_at[1]; a2 = g->line_at[2];
    /* a string no stroke has started since the clean arpeggio chose its recorded note: within this one */
    if (a0 >= e0 + 2u * LINE_LOOP) a0 = e0;
    if (a1 >= e1 + 2u * LINE_LOOP) a1 = e1;
    if (a2 >= e2 + 2u * LINE_LOOP) a2 = e2;
    g0 = g->str_g[0] * LINE_GAIN; g1 = g->str_g[1] * LINE_GAIN; g2 = g->str_g[2] * LINE_GAIN;
    if (g->note[1] == g->note[0]) { /* one string a note: a second one in unison is not read, as on most guitars */
        for (j = 0; j < n; j++) {
            line_raw[j] = g0 * line_str(p0, a0, e0) + g2 * line_str(p2, a2, e2);
            a0 += i0; if (a0 >= e0 + 2u * LINE_LOOP) a0 -= 2u * LINE_LOOP;
            a2 += i2; if (a2 >= e2 + 2u * LINE_LOOP) a2 -= 2u * LINE_LOOP;
        }
    } else {
        for (j = 0; j < n; j++) {
            line_raw[j] = g0 * line_str(p0, a0, e0) + g1 * line_str(p1, a1, e1) + g2 * line_str(p2, a2, e2);
            a0 += i0; if (a0 >= e0 + 2u * LINE_LOOP) a0 -= 2u * LINE_LOOP;
            a1 += i1; if (a1 >= e1 + 2u * LINE_LOOP) a1 -= 2u * LINE_LOOP;
            a2 += i2; if (a2 >= e2 + 2u * LINE_LOOP) a2 -= 2u * LINE_LOOP;
        }
    }
    g->line_at[0] = a0; g->line_at[1] = a1; g->line_at[2] = a2;
}

BM_STAGE static void render_guitars(uint32_t n)
{
    int s, v = effective_gvoic();
    uint8_t ib = cur_ib();
    uint8_t gm = effective_gmode(ib);
    int arp_path = (gm == GM_CLEAN_ARP) || (last_gtr_art == ART_ARP);
    int gaze_wall = (v == GV_GAZE && !arp_path && (last_gtr_art == ART_SUST || last_gtr_art == ART_ACC));
    int cosmic = (cur_sub == SUB_COSMIC);
    int hel = (cur_sub == SUB_HELLENIC);
    int mono_l = (sec == SEC_INTRO)
                     ? (ib < intro_spec()->mono_bars)
                     : ((arr_row(sec)->flags & ARR_GTR_MONO_L) != 0u);
    int mono_r = (sec == SEC_INTRO) && ((intro_spec()->flags & IF_SOLO_R_B01) != 0u) && (ib < 2u);
    const float tgt_gate = (en_playing && par[P_GUITAR] > 0) ? arr_gtr : 0.0f;
    const float g_rate = tgt_gate > gtr_play_gate ? 1.0f / (0.03f * EN_SR) : 1.0f / (0.22f * EN_SR);
    const float g2 = gtr_gain * gtr_gain;
    const float vol = gtr_vol * (arp_path ? 0.38f : 0.34f) * lay_fade[LAY_GTR];
    const float r_send = (cosmic && arp_path) ? 0.88f : cosmic ? 0.76f : gaze_wall ? 0.78f :
                         (hel && arp_path) ? 0.62f : hel ? 0.36f :
                         (v == GV_GAZE) ? 0.62f : (v == GV_FIFTHS) ? 0.38f :
                         (v == GV_CHUG) ? 0.14f : (v == GV_HARM3) ? 0.24f : 0.20f;
    const float e_send = (cosmic && arp_path) ? 0.68f : cosmic ? 0.52f : gaze_wall ? 0.58f :
                         (hel && arp_path) ? 0.44f : hel ? 0.22f :
                         (v == GV_GAZE) ? 0.44f : (v == GV_FIFTHS) ? 0.22f :
                         (v == GV_HARM3) ? 0.12f : 0.10f;
    float lvl = 0.0f;
    uint32_t j;
    int band_off;

    gtr_play_gate += (tgt_gate - gtr_play_gate) * fm_minf((float)n * g_rate, 1.0f);
    band_off = gtr_play_gate < 1e-4f && tgt_gate == 0.0f; /* the band's guitars are silent */
    if (band_off) {
        en_gtr_level = 0.0f;
        return;
    }
    for (j = 0; j < n; j++)
        gtrl[j] = gtrr[j] = 0.0f;

    for (s = 0; s < 2; s++) {
        gtr_t *g = &gtr[s];
        float p0 = g->ph[0], p1 = g->ph[1], p2 = g->ph[2];
        float i0 = g->inc[0], i1 = g->inc[1], i2 = g->inc[2];
        float g0 = g->str_g[0], g1 = g->str_g[1], g2s = g->str_g[2];
        float pe = g->pick_env, be = g->bright_env, pp = g->pick_pitch, slp = g->str_lp;
        float pn = g->pick_noise, plp = g->pick_lp, php = g->pick_hp;
        float hp = g->hp_s, post = g->post_hp, ge = g->gate_env, vp = g->vib_ph;
        float sag = g->sag_env, dph = g->drift_ph;
        float sc0 = g->scoop_s0, sc1 = g->scoop_s1;
        float m0 = g->mid_s0, m1 = g->mid_s1;
        float s0 = g->cab_s0, s1 = g->cab_s1, c20 = g->cab2_s0, c21 = g->cab2_s1;
        const float *scc = g->scoop_c, *mc = g->mid_c, *cc = g->cab_c;
        uint32_t cw = cabr_w;
        const float play_gate = gtr_play_gate, vol_s = vol;
        int arp_side = (gm == GM_CLEAN_ARP) || (last_gtr_art == ART_ARP);
        int cosmic_sust = (cosmic && !arp_side && (last_gtr_art == ART_SUST || last_gtr_art == ART_ACC));
        /* The guitar plays one of three voices for the chunk: the clean arpeggio (a recorded guitar, which goes
         * through no amplifier here), the chug, or the stack */
        const int chug = !arp_side && v == GV_CHUG;
        const int line = !arp_side && !chug && gtr_line(gm, s, v); /* on the stack, a recorded string into it */
        const float arp_lvl = cosmic ? ARP_LEVEL * ARP_UNDER : ARP_LEVEL;
        /* The two clippers of the chug and of the stack, before and after the mid filter */
        const float bite = hel ? 0.80f : (v == GV_DOUBLE) ? 0.98f : (v == GV_GAZE) ? 0.90f : 0.92f;
        const dirt_t clip_pre = dirt_of(chug ? (hel ? 0.80f : 1.0f) : bite);
        const dirt_t clip_post = dirt_of(chug ? (hel ? 0.78f : 0.96f) : bite * 0.88f);
        const float drift_inc = (s ? 0.31f : 0.23f) * (1.0f / EN_SR), drift_amt = 0.0010f + 0.0016f * kvlt_f;
        const float pp_dec = gaze_wall ? 0.99935f : 0.9946f;
        const float bright_dec = g->bright_dec, pick_dec = g->pick_dec;
        const uint32_t tap1 = s ? 127u : 109u, tap2 = s ? 311u : 277u;
        /* The voice's vibrato: the arpeggio's, MBV's Jazzmaster glide (a deep dreamy float on walls, a subtle
         * shimmer on BM trem), Cosmic's icy interstellar phase-shimmer, the Hellenic lead's singing Mediterranean
         * heavy-metal vibrato (Sakis Tolis / Varathron). The chug has none */
        const int sings = hel && gm == GM_RHY_LEAD && s == 1; /* Gaze's guitars have their own */
        const float vib_inc = (arp_side ? (s ? 0.44f : 0.35f) : chug ? 0.0f : (v == GV_GAZE) ? (s ? 0.48f : 0.37f) :
                               cosmic ? (s ? 0.41f : 0.29f) : sings ? 4.60f : 0.0f) * (1.0f / EN_SR);
        const float vib_amt = arp_side ? 0.0016f + 0.0030f * kvlt_f : chug ? 0.0f :
                              (v == GV_GAZE) ? (gaze_wall ? 0.0046f + 0.0028f * kvlt_f : 0.0016f + 0.0022f * kvlt_f) :
                              cosmic ? 0.0018f : sings ? 0.0034f : 0.0f;
        float *const out = s ? gtrr : gtrl;
        float peak = 0.0f, bend, bend_d, wander, vib, wander_amt, vib_lifted;
        uint32_t ns;
        if (mono_l && s == 1)
            continue;
        if (mono_r && s == 0)
            continue;
        if (!arp_side) { /* no recorded note rings on into the arpeggio's next chunk, nor a rest of one */
            g->pos[0] = g->pos[1] = g->pos[2] = ~0u;
            g->last[0] = g->last[1] = g->last[2] = g->tail = 0.0f;
        }

        /* Slow organic pitch wander, and the vibrato on it: two sines for every sample cost a tenth of the guitars.
         * The bend they give the pitch is a straight line over the chunk, between where the two sines are at its
         * first sample and at the next chunk's first. The line is of the bend, not of 1 + the bend: a float near 1
         * is too coarse to climb it.
         * shortcut: a line for sines of 5 Hz at most (the Hellenic lead's is 4.6) over 256 samples at most, a
         * faster vibrato or a longer chunk needs shorter lines */
        wander_amt = drift_amt * chord_lift(drift_inc, n);
        vib_lifted = vib_amt * chord_lift(vib_inc, n);
        wander = wander_amt * sine(dph + drift_inc);
        vib = vib_lifted * sine(vp + vib_inc);
        bend = wander + vib + wander * vib;
        dph = phase_run(dph, drift_inc, n);
        if (vib_inc != 0.0f)
            vp = phase_run(vp, vib_inc, n);
        wander = wander_amt * sine(dph + drift_inc);
        vib = vib_lifted * sine(vp + vib_inc);
        bend_d = (wander + vib + wander * vib - bend) / (float)n;
        ns = nstate;
        for (j = 0; j < n;) {
            /* A note, a stroke or a string starts once in hundreds of samples. The samples up to the next start are
             * a stretch: what a voice, a stroke or a gate chooses is worked out once for it, not for every sample */
            uint32_t len = n - j, end;
            float w_str, wp0, wp1, a_lo, a_hi, pre_hp, dr, bias_in, bias_out, scr_g, fizz_g, sc_g, v30_g, stg2;
            float hold = 0.0f, ge_fall = 0.0f, pick_g = 0.0f, c20_c, post_c, r1_g, r2_g, out_g;
            float env0, env1, env2;
            int k, gated, muted, stroke = 0;
            if (countdown_due(&g->wait, &len)) {
                g->stroke ^= 1u;
                pe = gaze_wall ? 0.94f : (g->stroke ? 0.78f : 0.96f);
                be = 1.0f; pn = gaze_wall ? 0.55f : 1.0f;
                pp = gaze_wall ? -0.016f : (v == GV_CHUG ? 0.025f : v == GV_DOUBLE ? 0.022f : 0.020f);
                g->gated = 0;
                stroke = 1;
            }
            if (countdown_due(&g->subtrem, &len) && en_playing && !g->gated) {
                g->stroke ^= 1u;
                pe = g->stroke ? 0.74f : 0.90f;
                be = 0.92f; pn = 0.86f; pp = 0.015f;
                stroke = 1;
            }
            for (k = 0; k < GTR_NSTR; k++)
                if (countdown_due(&g->str_wait[k], &len)) {
                    g->str_env[k] = 1.0f;
                    be = fm_maxf(be, 0.96f);
                    pn = fm_maxf(pn, 0.78f);
                    pp = fm_maxf(pp, 0.015f);
                    if (arp_side) {
                        /* the recorded note of the string's range (C3 to 53, B3 to 64, B4 to 76, G#5 above), from its
                         * start. What the string still played falls away from where it is, so there is no step */
                        g->tail += g->last[k];
                        g->last[k] = 0.0f;
                        g->pos[k] = 0u;
                        g->rec[k] = (uint8_t)(g->note[k] <= 53 ? 0 : g->note[k] <= 64 ? 1 : g->note[k] <= 76 ? 2 : 3);
                    }
                }
            env0 = g->str_env[0]; env1 = g->str_env[1]; env2 = g->str_env[2];
            w_str = g->stroke ? 0.78f : 1.0f;
            gated = g->gated;
            muted = g->chug_muted;

            if (arp_side) {
                /* ---- A RECORDED CLEAN ELECTRIC GUITAR: each string reads the note of its range at its pitch's speed ---- */
                const pcm_note_t *const rec0 = &GUITAR_NOTE[g->rec[0]], *const rec1 = &GUITAR_NOTE[g->rec[1]],
                                 *const rec2 = &GUITAR_NOTE[g->rec[2]];
                const float frames = (1.0f + bend) * EN_SR * 65536.0f; /* the bend of the stretch's first sample */
                /* each string's recorded note, its last frame, the frames it moves on a sample and where it is */
                const uint8_t *const pcm0 = NOTES_PCM + rec0->at, *const pcm1 = NOTES_PCM + rec1->at, *const pcm2 = NOTES_PCM + rec2->at;
                const uint32_t end0 = (rec0->len - 1u) << 16, end1 = (rec1->len - 1u) << 16, end2 = (rec2->len - 1u) << 16;
                const uint32_t inc0 = (uint32_t)(i0 * frames * rec0->step), inc1 = (uint32_t)(i1 * frames * rec1->step),
                               inc2 = (uint32_t)(i2 * frames * rec2->step);
                uint32_t at0 = g->pos[0], at1 = g->pos[1], at2 = g->pos[2];
                float l0 = g->last[0], l1 = g->last[1], l2 = g->last[2], rest = g->tail; /* its last sample; the rest */
                wp0 = wp1 = dr = bias_in = bias_out = scr_g = fizz_g = sc_g = v30_g = stg2 = 0.0f;
                a_lo = a_hi = pre_hp = c20_c = post_c = r1_g = r2_g = out_g = 0.0f; /* the other voices' */
                /* A loop of its own: in the loop below it made the chug and the stack slower */
                for (end = j + len; j < end; j++) {
                    float x, y;
                    l0 = l1 = l2 = 0.0f;
                    if (at0 < end0) { l0 = g0 * env0 * pcm_at(pcm0, at0); at0 += inc0; }
                    if (at1 < end1) { l1 = g1 * env1 * pcm_at(pcm1, at1); at1 += inc1; }
                    if (at2 < end2) { l2 = g2s * env2 * pcm_at(pcm2, at2); at2 += inc2; }
                    rest *= 0.98f; /* the rest of the notes the strings left, a millisecond of it */
                    /* a compressor, as a clean guitar has on a record: the louder the strings, the less they are
                     * turned up, so a note's start does not clip and its ring is heard */
                    x = (l0 + l1 + l2 + rest) * gtr_play_gate;
                    sag += (fm_fabsf(x) - sag) * 0.0025f;
                    y = tanh_r(x * (ARP_DRIVE / (1.0f + ARP_SQUASH * sag))) * arp_lvl;
                    /* and the end of the other voices' path: the low-pass (pcm_at()) and the cabinet's room */
                    c20 += 0.62f * (y - c20);
                    post += 0.0135f * (c20 - post);
                    y = c20 - post;
                    cabr_buf[s][cw] = fm_clampf(y, -DL_CLIP, DL_CLIP);
                    y = (y * 0.86f - cabr_buf[s][(cw - tap1) & CABR_M] * 0.20f + cabr_buf[s][(cw - tap2) & CABR_M] * 0.15f) *
                        vol * 1.12f;
                    cw = (cw + 1u) & CABR_M;
                    out[j] = y;
                    peak = fm_maxf(peak, fm_fabsf(y));
                }
                bend += bend_d * (float)len;
                g->pos[0] = at0; g->pos[1] = at1; g->pos[2] = at2;
                g->last[0] = l0; g->last[1] = l1; g->last[2] = l2; g->tail = fm_flush(rest);
            } else if (chug) {
                /* ---- BESTIAL / BREAKDOWN VIOLENT BOSS HM-2 CHAINSAW CHUG (EXACT 0.0f ON XX RESTS!) ---- */
                wp0 = 0.15f * w_str;
                wp1 = 0.17f * w_str;
                a_lo = muted ? 0.13f : 0.28f;
                a_hi = muted ? 0.52f : 0.64f;
                pre_hp = muted ? 0.0235f : 0.0265f;
                ge_fall = gated ? 0.018f : 0.010f;
                dr = hel ? (16.0f + 34.0f * g2) : (24.0f + 56.0f * g2);
                bias_in = hel ? 0.22f : 0.34f;
                bias_out = hel ? 0.18f : 0.28f;
                scr_g = hel ? 0.10f : 0.16f;
                fizz_g = hel ? 0.26f : 0.54f;
                sc_g = hel ? 0.26f : 0.50f;
                v30_g = hel ? 0.95f : (muted ? 1.35f : 1.25f);
                stg2 = hel ? 2.35f : 3.10f;
                c20_c = 0.58f; post_c = 0.0120f; r1_g = 0.22f; r2_g = 0.16f; out_g = 1.08f;
            } else {
                /* ---- UNIFIED FEROCIOUS 8-STAGE 4x12 BLACK METAL STACK: Raw / Gaze ---- */
                const int damped = (v == GV_HARM3 || hel) && muted;
                wp0 = ((v == GV_DOUBLE) ? (s ? 0.17f : 0.14f) :
                       (v == GV_HARM3)  ? (s ? 0.16f : 0.14f) :
                       (v == GV_GAZE)   ? (s ? 0.19f : 0.16f) :
                                          (s ? 0.18f : 0.15f)) * w_str;
                wp1 = wp0 * 1.18f;
                a_lo = damped ? 0.14f : (v == GV_DOUBLE || v == GV_HARM3) ? 0.26f : 0.24f;
                a_hi = damped ? 0.48f : 0.38f;
                pick_g = (gaze_wall || cosmic_sust) ? 0.24f : (v == GV_DOUBLE) ? 0.42f : 0.40f;
                scr_g = gaze_wall ? 0.07f : 0.125f;
                pre_hp = hel ? 0.0235f :
                         (v == GV_DOUBLE) ? (cosmic ? 0.0345f : 0.0325f) :
                         (v == GV_HARM3)  ? (muted ? 0.0285f : 0.0305f) :
                         (v == GV_GAZE)   ? (gaze_wall ? 0.0225f : 0.0295f) :
                                            0.0305f;
                hold = gated ? 0.0f :
                       (gaze_wall || cosmic_sust) ? 0.62f :
                       damped ? 0.05f :
                       (hel && (last_gtr_art == ART_SUST || last_gtr_art == ART_ACC)) ? 0.42f :
                       (v == GV_GAZE)   ? 0.26f :
                       (v == GV_FIFTHS) ? 0.22f : 0.20f;
                dr = hel ? (16.0f + 36.0f * g2 + 4.0f * kvlt_f) :
                     (v == GV_DOUBLE) ? (20.0f + 50.0f * g2) :
                     (v == GV_HARM3)  ? (20.0f + 48.0f * g2) :
                     (v == GV_GAZE)   ? (20.0f + 46.0f * g2 + 8.0f * kvlt_f) :
                                        (19.0f + 48.0f * g2 + 6.0f * kvlt_f);
                bias_in = gated ? 0.0f : (hel ? 0.20f : v == GV_DOUBLE ? 0.28f : 0.25f);
                bias_out = bias_in * 0.85f;
                fizz_g = hel ? 0.30f : (v == GV_DOUBLE) ? 0.48f : (v == GV_FIFTHS) ? 0.46f :
                         (v == GV_GAZE) ? (gaze_wall ? 0.40f : 0.46f) : 0.45f;
                sc_g = hel ? 0.28f : (cur_sub == SUB_CRADLE) ? 0.52f : (v == GV_GAZE) ? 0.44f : 0.48f;
                v30_g = hel ? (0.96f + 0.32f * kvlt_f) :
                        (v == GV_DOUBLE) ? (1.05f + 0.55f * kvlt_f) :
                        (v == GV_HARM3)  ? (1.18f + 0.42f * kvlt_f) :
                        (v == GV_GAZE)   ? (gaze_wall ? (0.96f + 0.34f * kvlt_f) : (1.12f + 0.38f * kvlt_f)) :
                                           (1.20f + 0.48f * kvlt_f);
                stg2 = hel ? 2.45f : (v == GV_DOUBLE) ? 2.85f : (gaze_wall ? 2.65f : 2.75f);
                c20_c = (v == GV_GAZE || v == GV_HARM3) ? 0.58f : 0.56f;
                post_c = hel ? 0.0102f : gaze_wall ? 0.0108f :
                         (v == GV_FIFTHS) ? 0.0110f :
                         (v == GV_HARM3 && muted) ? 0.0115f :
                         (v == GV_GAZE)   ? 0.0128f :
                         (v == GV_DOUBLE) ? (cosmic ? 0.0155f : 0.0145f) : 0.0135f;
                r1_g = 0.22f; r2_g = 0.16f;
                out_g = (v == GV_HARM3) ? 1.06f : (v == GV_FIFTHS) ? 1.04f :
                        (v == GV_GAZE)  ? 1.02f : cosmic ? 0.96f : 0.98f;
                if (line) {
                    /* ---- A RECORDED STRING INTO THE STACK: the recording has its own strokes and its own ring, and
                     * the amplifier is voiced for it. A loop of its own, as the clean arpeggio's: one branch more in
                     * the loop below cost every preset 0.3 to 0.9 % more instructions ---- */
                    const float lhold = gated ? 0.0f : 1.0f, bite_g = v30_g * LINE_BITE;
                    const float *string = line_raw;
                    /* its level out: where Cosmic picks its clean riff in tremolo on a low amplifier (ARR_GTR_TREM)
                     * the recorded string, which holds its level between two strokes, was 4.5 dB over the clean
                     * guitars it is to be as loud as */
                    const float out_l = vol_s * out_g *
                                        ((sec != SEC_INTRO && (arr_row(sec)->flags & ARR_GTR_TREM)) ? LINE_TREM : 1.0f);
                    line_fill(g, len, bend, stroke, ns);
                    for (end = j + len; j < end; j++) {
                        float wn, fizz, scratch, x, y, u, v1, v2, v3, v30_bp;
                        wn = wnoise_of(&ns);
                        plp += 0.50f * (wn - plp);
                        php += 0.21f * (plp - php);
                        fizz = plp - php;
                        scratch = fizz * pn;
                        pn *= 0.946f;

                        slp += LINE_LP * (*string++ - slp);
                        x = slp + LINE_HISS * fizz;
                        hp += LINE_PRE_HP * (x - hp);
                        x -= hp;
                        pe = lhold + (pe - lhold) * pick_dec;
                        x *= pe * play_gate;

                        sag += (fm_fabsf(x) - sag) * 0.0025f;
                        u = x * (dr / (1.0f + 0.46f * sag)) + bias_in;
                        y = dirt_clip(u, &clip_pre) - bias_out;
                        y += scr_g * scratch * (0.4f + 0.6f * pe) + fizz_g * fm_fabsf(y) * fizz;

                        v3 = y - sc1; v1 = scc[0] * sc0 + scc[1] * v3; v2 = sc1 + scc[1] * sc0 + scc[2] * v3;
                        sc0 = 2.0f * v1 - sc0; sc1 = 2.0f * v2 - sc1;
                        y -= LINE_SCOOP * (v1 * scc[3]);

                        v3 = y - m1; v1 = mc[0] * m0 + mc[1] * v3; v2 = m1 + mc[1] * m0 + mc[2] * v3;
                        m0 = 2.0f * v1 - m0; m1 = 2.0f * v2 - m1; v30_bp = v1 * mc[3];
                        y = dirt_clip((y + bite_g * v30_bp) * stg2, &clip_post);

                        v3 = y - s1; v1 = cc[0] * s0 + cc[1] * v3; v2 = s1 + cc[1] * s0 + cc[2] * v3;
                        s0 = 2.0f * v1 - s0; s1 = 2.0f * v2 - s1;
                        y = v2 + 0.15f * v1 * cc[3];

                        c20 += LINE_TOP * (y - c20);
                        post += post_c * (c20 - post);
                        y = c20 - post;
                        cabr_buf[s][cw] = fm_clampf(y, -DL_CLIP, DL_CLIP);
                        y = (y * 0.86f - cabr_buf[s][(cw - tap1) & CABR_M] * r1_g + cabr_buf[s][(cw - tap2) & CABR_M] * r2_g) *
                            out_l;
                        cw = (cw + 1u) & CABR_M;
                        out[j] = y;
                        peak = fm_maxf(peak, fm_fabsf(y));
                    }
                    bend += bend_d * (float)len;
                    be = pp = 0.0f; /* the oscillators' pick, which the recording has in itself: none is left for them */
                }
            }

            for (end = (arp_side || line) ? j : j + len; j < end; j++) { /* the arpeggio's stretch and the recorded string's are played above */
                float wn, fizz, scratch, pmod, raw, x, y, u, v1, v2, v3, v30_bp;
                float gate = 1.0f; /* the chug's gate, which closes on its rests; open for the other voices */

                /* Pick snap (fast) OR MBV whammy glide! */
                pmod = (1.0f + pp) * (1.0f + bend);
                bend += bend_d;
                pp *= pp_dec;

                /* Bandpass pick scrape + signal-modulated amp sizzle (ZERO hiss on silent rests!) */
                wn = wnoise_of(&ns);
                plp += 0.50f * (wn - plp);
                php += 0.21f * (plp - php);
                fizz = plp - php;
                scratch = fizz * pn;
                pn *= 0.946f;

                if (chug) {
                    float g_tgt;
                    raw = g0 * blep_str(p0, i0 * pmod, wp0, 0.70f) +
                          g1 * blep_str(p1, i1 * pmod, wp1, 0.68f) +
                          g2s * blep_saw(p2, i2 * pmod);
                    p0 += i0 * pmod; if (p0 >= 1.0f) p0 -= 1.0f;
                    p1 += i1 * pmod; if (p1 >= 1.0f) p1 -= 1.0f;
                    p2 += i2 * pmod; if (p2 >= 1.0f) p2 -= 1.0f;
                    slp += (a_lo + (a_hi - a_lo) * be) * (raw - slp);
                    be *= bright_dec;
                    x = slp + scratch * 0.44f;
                    hp += pre_hp * (x - hp);
                    x -= hp;
                    if (gated) {
                        pe *= 0.992f;
                        g_tgt = 0.0f;
                    } else if (muted) {
                        pe *= pick_dec;
                        g_tgt = (pe < 0.042f) ? 0.0f : 1.0f;
                    } else {
                        pe = 0.24f + (pe - 0.24f) * pick_dec;
                        g_tgt = 1.0f;
                    }
                    ge += (g_tgt - ge) * (g_tgt > ge ? 0.065f : ge_fall);
                    if (gated && ge < 0.0005f) {
                        ge = 0.0f;
                        pe = 0.0f;
                    }
                    gate = ge;
                    x *= pe * ge * gtr_play_gate;
                    sag += (fm_fabsf(x) - sag) * 0.0025f;
                    u = x * (dr / (1.0f + 0.42f * sag)) + bias_in * ge;
                    y = dirt_clip(u, &clip_pre) - bias_out * ge;
                    y += (scr_g * scratch * (0.45f + 0.55f * pe) + fizz_g * fm_fabsf(y) * fizz) * ge;
                    v3 = y - sc1; v1 = scc[0] * sc0 + scc[1] * v3; v2 = sc1 + scc[1] * sc0 + scc[2] * v3;
                    sc0 = 2.0f * v1 - sc0; sc1 = 2.0f * v2 - sc1;
                    y -= sc_g * (v1 * scc[3]);
                    v3 = y - m1; v1 = mc[0] * m0 + mc[1] * v3; v2 = m1 + mc[1] * m0 + mc[2] * v3;
                    m0 = 2.0f * v1 - m0; m1 = 2.0f * v2 - m1; v30_bp = v1 * mc[3];
                    y = dirt_clip((y + v30_g * v30_bp) * stg2, &clip_post);
                    v3 = y - s1; v1 = cc[0] * s0 + cc[1] * v3; v2 = s1 + cc[1] * s0 + cc[2] * v3;
                    s0 = 2.0f * v1 - s0; s1 = 2.0f * v2 - s1;
                    y = v2 + 0.16f * v1 * cc[3];
                } else {
                    raw = g0 * blep_str(p0, i0 * pmod, wp0, 0.72f) +
                          g1 * blep_str(p1, i1 * pmod, wp1, 0.68f) +
                          g2s * blep_saw(p2, i2 * pmod);
                    p0 += i0 * pmod; if (p0 >= 1.0f) p0 -= 1.0f;
                    p1 += i1 * pmod; if (p1 >= 1.0f) p1 -= 1.0f;
                    p2 += i2 * pmod; if (p2 >= 1.0f) p2 -= 1.0f;

                    slp += (a_lo + a_hi * be) * (raw - slp);
                    be *= bright_dec;
                    x = slp + scratch * pick_g;
                    hp += pre_hp * (x - hp);
                    x -= hp;
                    pe = hold + (pe - hold) * pick_dec;
                    x *= pe * play_gate;

                    sag += (fm_fabsf(x) - sag) * 0.0025f;
                    u = x * (dr / (1.0f + 0.46f * sag)) + bias_in;
                    y = dirt_clip(u, &clip_pre) - bias_out;
                    y += scr_g * scratch * (0.4f + 0.6f * pe) + fizz_g * fm_fabsf(y) * fizz;

                    v3 = y - sc1; v1 = scc[0] * sc0 + scc[1] * v3; v2 = sc1 + scc[1] * sc0 + scc[2] * v3;
                    sc0 = 2.0f * v1 - sc0; sc1 = 2.0f * v2 - sc1;
                    y -= sc_g * (v1 * scc[3]);

                    v3 = y - m1; v1 = mc[0] * m0 + mc[1] * v3; v2 = m1 + mc[1] * m0 + mc[2] * v3;
                    m0 = 2.0f * v1 - m0; m1 = 2.0f * v2 - m1; v30_bp = v1 * mc[3];
                    y = dirt_clip((y + v30_g * v30_bp) * stg2, &clip_post);

                    v3 = y - s1; v1 = cc[0] * s0 + cc[1] * v3; v2 = s1 + cc[1] * s0 + cc[2] * v3;
                    s0 = 2.0f * v1 - s0; s1 = 2.0f * v2 - s1;
                    y = v2 + 0.15f * v1 * cc[3];
                }
                c20 += c20_c * (y - c20); y = c20;
                post += post_c * (y - post);
                y = (y - post) * gate;
                cabr_buf[s][cw] = fm_clampf(y, -DL_CLIP, DL_CLIP);
                y = (y * 0.86f - cabr_buf[s][(cw - tap1) & CABR_M] * r1_g + cabr_buf[s][(cw - tap2) & CABR_M] * r2_g) *
                    gate * vol_s * out_g;
                cw = (cw + 1u) & CABR_M;

                out[j] = y;
                peak = fm_maxf(peak, fm_fabsf(y));
            }
            g->str_env[0] = env0; g->str_env[1] = env1; g->str_env[2] = env2;
            countdown_spend(&g->wait, len);
            countdown_spend(&g->subtrem, len);
            for (k = 0; k < GTR_NSTR; k++)
                countdown_spend(&g->str_wait[k], len);
        }
        nstate = ns;
        lvl = fm_maxf(lvl, peak * 2.5f);
        g->ph[0] = p0; g->ph[1] = p1; g->ph[2] = p2;
        g->pick_env = pe; g->bright_env = be; g->pick_pitch = fm_flush(pp); g->str_lp = fm_flush(slp);
        g->pick_noise = pn; g->pick_lp = fm_flush(plp); g->pick_hp = fm_flush(php);
        g->hp_s = fm_flush(hp); g->post_hp = fm_flush(post); g->gate_env = ge; g->vib_ph = vp;
        g->sag_env = fm_flush(sag); g->drift_ph = dph;
        g->scoop_s0 = fm_flush(sc0); g->scoop_s1 = fm_flush(sc1);
        g->mid_s0 = fm_flush(m0); g->mid_s1 = fm_flush(m1);
        g->cab_s0 = fm_flush(s0); g->cab_s1 = fm_flush(s1);
        g->cab2_s0 = fm_flush(c20); g->cab2_s1 = fm_flush(c21);
    }
    cabr_w = (cabr_w + n) & CABR_M;

    if (v == GV_GAZE || arp_path || cosmic) {
        const float rate = (cosmic ? 0.22f : kvlt_f > 0.35f ? 0.34f : 0.48f) * (1.0f / EN_SR);
        const float depth = (cosmic && arp_path) ? (165.0f + 50.0f * kvlt_f)
                          : cosmic               ? (145.0f + 50.0f * kvlt_f)
                          : gaze_wall            ? (155.0f + 70.0f * kvlt_f)
                          : arp_path             ? (135.0f + 75.0f * kvlt_f)
                                                 : (85.0f  + 55.0f * kvlt_f);
        const float dry_g = (cosmic && arp_path) ? 0.62f : cosmic ? 0.66f : gaze_wall ? 0.64f : arp_path ? 0.64f : 0.80f;
        const float wet_g = (cosmic && arp_path) ? 0.56f : cosmic ? 0.48f : gaze_wall ? 0.56f : arp_path ? 0.54f : 0.32f;
        const float x_g   = cosmic ? 0.14f : gaze_wall ? 0.12f : arp_path ? 0.06f : 0.08f;
        const float *const inl = mono_r ? gtrr : gtrl, *const inr = mono_l ? gtrl : gtrr;
        /* The two delays sweep at half a hertz or less, and their two sines for every sample cost a third of the
         * chorus: each delay is a straight line over the chunk, between where its sine is at the chunk's first
         * sample and at the next chunk's first.
         * shortcut: a line for a sweep of 0.5 Hz at most over 256 samples at most (a few thousandths of a sample
         * off the sine), a faster sweep or a longer chunk needs shorter lines */
        const float sweep = depth * chord_lift(rate, n);
        float dly_l = 485.0f + sweep * sine(chor_lfo + rate), dly_r = 485.0f + sweep * sine(chor_lfo + rate + 0.25f);
        float dly_l_d, dly_r_d;
        chor_lfo = phase_run(chor_lfo, rate, n);
        dly_l_d = (485.0f + sweep * sine(chor_lfo + rate) - dly_l) / (float)n;
        dly_r_d = (485.0f + sweep * sine(chor_lfo + rate + 0.25f) - dly_r) / (float)n;
        for (j = 0; j < n; j++) {
            const float xl = inl[j], xr = inr[j];
            float cl, cr, ol, or_;
            chor_buf[0][chor_w] = fm_clampf(xl, -DL_CLIP, DL_CLIP);
            chor_buf[1][chor_w] = fm_clampf(xr, -DL_CLIP, DL_CLIP);
            cl = chor_rd(0, dly_l);
            cr = chor_rd(1, dly_r);
            dly_l += dly_l_d;
            dly_r += dly_r_d;
            chor_w = (chor_w + 1u) & CHOR_M;
            ol = dry_g * xl + wet_g * cl + x_g * cr;
            or_ = dry_g * xr + wet_g * cr + x_g * cl;
            mixl[j] += ol; mixr[j] += or_;
            rsend[j] += (ol + or_) * r_send;
            esend[j] += (ol + or_) * e_send;
        }
    } else {
        /* Natural room-glued stereo spread (supports both mono-L & solo-R high lead!) */
        const int solo_one = mono_l || mono_r;
        const float main_p = solo_one ? 0.72f : 0.86f;
        const float cross_p = solo_one ? 0.58f : 0.22f;
        for (j = 0; j < n; j++) {
            float xl = mono_r ? 0.0f : gtrl[j];
            float xr = mono_l ? 0.0f : gtrr[j];
            mixl[j] += xl * main_p + xr * cross_p;
            mixr[j] += xl * cross_p + xr * main_p;
            rsend[j] += (xl + xr) * r_send;
            esend[j] += (xl + xr) * e_send;
        }
    }
    en_gtr_level = fm_minf(lvl, 1.0f);
}

/* What a voice of the synth is for a whole chunk, where its colour tells voices apart: the lowest voice of the
 * organ, the top voice while it plays the lead phrase, and SV_MID for every other voice (and for all the piano's) */
enum { SV_LOW, SV_MID, SV_LEAD };

/* One synth voice's samples for a chunk. `col`, `hel`, `cosmic_s` and `role` are constants at every call, so the
 * loop is compiled once for each kind of voice with its choices already made: the compiler does not move a choice
 * out of a sample loop, and these cost a quarter of it. Returns the level meter's peak */
static inline __attribute__((always_inline)) float synth_voice(syn_t *v, int i, uint32_t n, const int col,
                                                               const int hel, const int cosmic_s, const int role,
                                                               float i0, float i1, float syn_sat, float syn_sat_norm,
                                                               float g, float v_scale, int solo_dim, float lvl,
                                                               const float gate)
{
    float p0 = v->ph[0], p1 = v->ph[1], amp = v->amp, env = v->env, att = v->att, chf = v->chiff;
    float vp = v->vib_ph, ve = v->vib_env, hps = v->hp_s, lps = v->lp_s, blp = v->br_lp;
    float s0 = v->ic[0], s1 = v->ic[1], s2 = v->ic[2], s3 = v->ic[3], s4 = v->ic[4], s5 = v->ic[5];
    const int cosmic_lead = cosmic_s && role == SV_LEAD, lead_on = v->lead_on;
    const int sub_oct = par[P_GUITAR] == 0 || arr_gtr < 0.1f; /* no guitar holds the bottom: the organ does */
    const float dec = v->dec, choir_vib = (4.8f + 0.35f * (float)i) * (1.0f / EN_SR);
    const float tg_pad = (solo_dim && i < 3) ? gate * 0.28f : gate;
    const float neb = 0.5f + 0.5f * sine_nonneg(choir_lfo + 0.22f * (float)i); /* Cosmic's pad: its sweeping band */
    /* the piano: its recorded note, the last frame it reads from, and (in i0) the frames it moves on a sample */
    const uint8_t *const pcm = NOTES_PCM + PIANO_NOTE[v->zone].at;
    const uint32_t pcm_end = (PIANO_NOTE[v->zone].len - 1u) << 16, pcm_inc = (uint32_t)(i0 * 65536.0f);
    uint32_t pos = v->pos;
    const float lpc = cosmic_s ? 0.14f + (0.16f + 0.12f * syn_dens) * neb : 0.095f + 0.065f * syn_dens;
    uint32_t j;

    for (j = 0; j < n; j++) {
        float x = 0.0f;
        if (col == SC_ORGAN) {
            if (hel) {
                /* Dark warm Athens occult cathedral / Farfisa drawbar organ (brooding, never shrill!) */
                float reed = blep_saw(p0, i0) * (0.14f + 0.08f * syn_dens);
                float pipes = sine_nonneg(p0) * 0.48f + sine_nonneg(p0 * 0.5f) * 0.18f +
                              sine_nonneg(p0 * 2.003f) * 0.22f + sine_nonneg(p1 * 2.992f) * 0.12f;
                float tg = (role == SV_LEAD) ? (lead_on ? env * gate : 0.0f) : tg_pad;
                blp += 0.14f * (wnoise() - blp);
                amp += (tg - amp) * (tg > amp ? 0.006f : 0.0018f);
                x = (pipes + reed + blp * (0.03f + chf * 0.12f)) * amp;
                lps += 0.24f * (x - lps); /* warm stone-cathedral rolloff */
                x = lps;
                chf *= 0.992f;
                if (role == SV_LEAD)
                    env *= dec;
                if (role != SV_LOW) {
                    hps += 0.030f * (x - hps);
                    x -= hps;
                }
            } else {
                /* Grieghallen detuned Baroque Pipe Organ + bellows wind-chest air */
                float reed = blep_saw(p0, i0) * (0.24f + 0.14f * syn_dens);
                float pipes = sine_nonneg(p0) * 0.40f + sine_nonneg(p0 * 2.0025f) * 0.28f +
                              sine_nonneg(p1 * 2.994f) * 0.18f + sine_nonneg(p0 * 4.006f) * (0.14f + 0.18f * syn_dens);
                float tg = (role == SV_LEAD) ? (lead_on ? env * gate : 0.0f) : tg_pad;
                blp += 0.18f * (wnoise() - blp);
                if (role == SV_LOW && sub_oct)
                    pipes += sine_nonneg(p0 * 0.5f) * 0.24f;
                amp += (tg - amp) * (tg > amp ? 0.008f : 0.002f);
                x = (pipes + reed + blp * (0.04f + chf * 0.18f)) * amp;
                chf *= 0.992f;
                if (role == SV_LEAD)
                    env *= dec;
                if (role != SV_LOW) {
                    hps += 0.036f * (x - hps);
                    x -= hps;
                }
            }
        } else if (col == SC_CHOIR) {
            float vmod, raw, v3, v1, v2, b1, b2, b3;
            vp += choir_vib;
            if (vp >= 1.0f) vp -= 1.0f;
            ve += (1.0f - ve) * 0.00004f;
            vmod = 1.0f + 0.0095f * ve * sine_nonneg(vp);
            raw = 0.55f * blep_saw(p0, i0 * vmod) + 0.45f * blep_saw(p1, i1 * vmod) + 0.09f * wnoise();
            p0 += i0 * vmod; if (p0 >= 1.0f) p0 -= 1.0f;
            p1 += i1 * vmod; if (p1 >= 1.0f) p1 -= 1.0f;
            v3 = raw - s1; v1 = v->c1[0] * s0 + v->c1[1] * v3; v2 = s1 + v->c1[1] * s0 + v->c1[2] * v3;
            s0 = 2.0f * v1 - s0; s1 = 2.0f * v2 - s1; b1 = v1 * v->c1[3];
            v3 = raw - s3; v1 = v->c2[0] * s2 + v->c2[1] * v3; v2 = s3 + v->c2[1] * s2 + v->c2[2] * v3;
            s2 = 2.0f * v1 - s2; s3 = 2.0f * v2 - s3; b2 = v1 * v->c2[3];
            v3 = raw - s5; v1 = v->c3[0] * s4 + v->c3[1] * v3; v2 = s5 + v->c3[1] * s4 + v->c3[2] * v3;
            s4 = 2.0f * v1 - s4; s5 = 2.0f * v2 - s5; b3 = v1 * v->c3[3];
            if (role == SV_LEAD) {
                float tg = lead_on ? (env * gate) : 0.0f;
                amp += (tg - amp) * (tg > amp ? 0.0018f : 0.00055f);
                env *= dec;
            } else {
                amp += (gate - amp) * 0.0009f;
            }
            x = (b1 * 0.85f + b2 * 0.72f + b3 * 0.42f) * amp * 1.35f;
            hps += 0.034f * (x - hps);
            x -= hps;
            goto syn_out;
        } else if (col == SC_PIANO) {
            /* A recorded note of a grand piano, every voice of it, read at the speed of the note that plays (the
             * one-pole low-pass: pcm_at()) */
            if (pos < pcm_end) {
                lps += 0.55f * (pcm_at(pcm, pos) - lps);
                pos += pcm_inc;
            } else {
                env = 0.0f; /* the note has died away */
                lps *= 0.45f;
            }
            hps *= 0.98f; /* the last note's rest, a millisecond of it (syn_strike()) */
            amp += (env * gate - amp) * 0.05f; /* no step where the voice is damped or the synth goes out */
            x = (lps + hps) * amp;
            goto syn_out;
        } else if (cosmic_lead) {
            /* COSMIC VOICE 3: Mesarthim / Midnight Odyssey Crystalline Star-Arpeggio & Nebula Bell! */
            float vmod, fm_m, tg = lead_on ? (env * gate) : 0.0f;
            vp += 4.2f * (1.0f / EN_SR);
            if (vp >= 1.0f) vp -= 1.0f;
            vmod = 1.0f + 0.0028f * sine_nonneg(vp);
            att += (1.0f - att) * 0.018f;
            fm_m = sine_nonneg(p1) * (0.38f * env * env);
            x = (sine_nonneg(p0 + fm_m + 2.0f) * 0.62f +
                 sine_nonneg(p0 * 2.001f) * 0.26f +
                 sine_nonneg(p0 * 3.0f) * (0.09f * env)) * tg * att * 1.15f;
            hps += 0.048f * (x - hps);
            x -= hps;
            p0 += i0 * vmod; if (p0 >= 1.0f) p0 -= 1.0f;
            p1 += i1 * vmod; if (p1 >= 1.0f) p1 -= 1.0f;
            env *= dec;
            amp = tg * att;
            goto syn_out;
        } else if (cosmic_s) {
            /* COSMIC VOICES 0..2: Cold Interstellar Sci-Fi Nebula Pad (slow sweeping starlight band!) */
            float raw = blep_saw(p0, i0) * 0.42f + blep_saw(p1, i1) * 0.38f +
                        sine_nonneg(p0 * 2.002f) * 0.14f + sine_nonneg(p1 * 3.001f) * 0.06f;
            amp += (gate - amp) * 0.00045f;
            lps += lpc * (raw - lps);
            hps += 0.046f * (lps - hps);
            x = (lps - hps) * amp * 0.96f;
        } else {
            /* Gaze SC_SHIMMER: Dark, Blurred, Tape-Warped Shoegaze Reverb Veil */
            float raw = blep_saw(p0, i0) * 0.52f + blep_saw(p1, i1) * 0.48f;
            amp += (gate - amp) * 0.00045f;
            lps += lpc * (raw - lps);
            hps += 0.032f * (lps - hps);
            x = (lps - hps) * amp * 0.92f;
        }
        p0 += i0; if (p0 >= 1.0f) p0 -= 1.0f;
        p1 += i1; if (p1 >= 1.0f) p1 -= 1.0f;

    syn_out:
        x = (tanh_tab_at(x * syn_sat + 0.05f * amp) - 0.049f * amp) * syn_sat_norm * g * v_scale;
        {
            const float dry_s = cosmic_lead ? 0.72f : cosmic_s ? 0.46f : (col == SC_SHIMMER) ? 0.38f : 1.0f;
            mixl[j] += x * v->gl * dry_s;
            mixr[j] += x * v->gr * dry_s;
            rsend[j] += x * (cosmic_lead ? 0.94f : (col == SC_SHIMMER) ? 0.90f :
                             (col == SC_ORGAN && hel) ? 0.60f :
                             (col == SC_CHOIR) ? 0.55f : 0.42f);
            esend[j] += x * (cosmic_lead ? 0.78f : cosmic_s ? 0.66f : (col == SC_SHIMMER) ? 0.62f :
                             (col == SC_PIANO) ? 0.55f :
                             (col == SC_ORGAN && hel) ? 0.32f : 0.22f);
        }
        lvl = fm_maxf(lvl, amp);
    }
    v->ph[0] = p0; v->ph[1] = p1; v->amp = amp; v->env = env; v->att = att; v->chiff = chf; v->pos = pos;
    v->vib_ph = vp; v->vib_env = ve; v->hp_s = fm_flush(hps); v->lp_s = fm_flush(lps); v->br_lp = fm_flush(blp);
    v->ic[0] = fm_flush(s0); v->ic[1] = fm_flush(s1); v->ic[2] = fm_flush(s2);
    v->ic[3] = fm_flush(s3); v->ic[4] = fm_flush(s4); v->ic[5] = fm_flush(s5);
    return lvl;
}

BM_STAGE static void render_synth(uint32_t n)
{
    int i, col = par[P_SCOL];
    const float tgt = (en_playing && par[P_SYNTH] > 0) ? arr_syn * lay_fade[LAY_SYN] : 0.0f;
    const float g = syn_vol * 0.36f;
    const uint8_t ssel = effective_ssel();
    const int solo_dim = (sec == SEC_INTRO && (intro_spec()->flags & IF_SYN_SOLO_B01) && cur_ib() < 2u);
    float lvl = 0.0f;

    int band_off;

    syn_gate += (tgt - syn_gate) * fm_minf((float)n / ((tgt > syn_gate ? 0.25f : 0.85f) * EN_SR), 1.0f);
    band_off = syn_gate < 1e-4f && tgt == 0.0f; /* the band's synth is silent */
    if (band_off) {
        en_syn_level = 0.0f;
        return;
    }

    if (col == SC_CHOIR || (col == SC_SHIMMER && cur_sub == SUB_COSMIC)) {
        choir_lfo += (float)n * ((cur_sub == SUB_COSMIC ? 0.065f : 0.11f) / EN_SR);
        if (choir_lfo >= 1.0f) choir_lfo -= 1.0f;
    }
    syn_wow_ph += (float)n * (0.42f / EN_SR);
    if (syn_wow_ph >= 1.0f) syn_wow_ph -= 1.0f;

    for (i = 0; i < EN_NSYN; i++) {
        syn_t *v = &syn[i];
        float f, i0, i1, v_scale = 1.0f;
        int cosmic_s = (col == SC_SHIMMER && cur_sub == SUB_COSMIC);
        int lead = (i == 3 && ssel >= SSEL_INT), cosmic_lead = (cosmic_s && lead);
        float wow_d = cosmic_s           ? (0.0014f + 0.0024f * kvlt_f)
                    : (col == SC_SHIMMER) ? (0.0028f + 0.0040f * kvlt_f)
                                          : (0.0032f + 0.0056f * kvlt_f);
        float wow = 1.0f + wow_d * (0.68f * sine(syn_wow_ph + 0.17f * (float)i) + 0.32f * sine(syn_wow_ph * 5.7f));
        float syn_sat = cosmic_s           ? (1.35f + 0.85f * kvlt_f)
                      : (col == SC_SHIMMER) ? (2.35f + 1.85f * kvlt_f)
                      : (col == SC_ORGAN) ? 3.20f
                      : (col == SC_PIANO) ? (1.20f + 1.60f * kvlt_f) /* little drive: a struck note keeps its shape */
                                          : (2.60f + 2.40f * kvlt_f);
        float syn_sat_norm = 1.0f / fm_tanhf(syn_sat * 0.82f);

        if (col == SC_CHOIR) {
            float m = 0.5f + 0.5f * sine(choir_lfo);
            v->note += (v->target - v->note) * fm_minf((float)n / (0.18f * EN_SR), 1.0f);
            svf_coefs(v->c1, 340.0f + 240.0f * m, 0.24f);
            svf_coefs(v->c2, 780.0f + 670.0f * m, 0.20f);
            svf_coefs(v->c3, 2450.0f + 280.0f * m, 0.28f);
        } else if (cosmic_s && !cosmic_lead) {
            /* Weightless 280 ms interstellar chord-pad morph */
            v->note += (v->target - v->note) * fm_minf((float)n / (0.28f * EN_SR), 1.0f);
        }

        f = mtof(v->note) * wow;
        i0 = f * ((col == SC_PIANO) ? PIANO_NOTE[v->zone].step : 1.0f / EN_SR);
        i1 = f * (cosmic_lead ? 2.0015f : 1.0042f) * (1.0f / EN_SR);

        /* the piano's two hands with no melody over them: in front of the band, as loud alone as the rest of it at
         * DSBM's Synth of 90 (in Lifelover's songs it is above everything) */
        if (col == SC_PIANO && i < 3)
            v_scale = (ssel < SSEL_INT) ? 12.0f : solo_dim ? 0.28f : 1.0f;
        else if (ssel >= SSEL_INT && i < 3)
            v_scale = cosmic_s ? (solo_dim ? 0.34f : 0.62f) : 0.48f;
        else if (lead)
            v_scale = (solo_dim && (col == SC_ORGAN || cosmic_s)) ? 1.55f : (cosmic_s ? 1.40f : 1.35f);

/* Each call below is its own copy of the loop, so its first four arguments are written out as constants. The two
 * macros live here because they read this loop's locals */
#define SYN_VOICE(colour, hel, cosmic, role) \
    lvl = synth_voice(v, i, n, colour, hel, cosmic, role, i0, i1, syn_sat, syn_sat_norm, g, v_scale, solo_dim, \
                      lvl, syn_gate)
#define SYN_ROLES(colour, hel, top) do { \
        if (i == 0) SYN_VOICE(colour, hel, 0, SV_LOW); \
        else if (top) SYN_VOICE(colour, hel, 0, SV_LEAD); \
        else SYN_VOICE(colour, hel, 0, SV_MID); \
    } while (0)
        if (col == SC_ORGAN && cur_sub == SUB_HELLENIC)
            SYN_ROLES(SC_ORGAN, 1, lead);
        else if (col == SC_ORGAN)
            SYN_ROLES(SC_ORGAN, 0, lead);
        else if (col == SC_CHOIR && lead)
            SYN_VOICE(SC_CHOIR, 0, 0, SV_LEAD);
        else if (col == SC_CHOIR)
            SYN_VOICE(SC_CHOIR, 0, 0, SV_MID);
        else if (col == SC_PIANO)
            SYN_VOICE(SC_PIANO, 0, 0, SV_MID);
        else if (cosmic_lead)
            SYN_VOICE(SC_SHIMMER, 0, 1, SV_LEAD);
        else if (cosmic_s)
            SYN_VOICE(SC_SHIMMER, 0, 1, SV_MID);
        else
            SYN_VOICE(SC_SHIMMER, 0, 0, SV_MID);
#undef SYN_ROLES
#undef SYN_VOICE
    }
    en_syn_level = fm_minf(lvl * (float)par[P_SYNTH] * 0.01f * arr_syn, 1.0f);
}

/* The bass's sample loop; `hel` is a constant where it is called, so each of its two strings is a loop of its own */
static inline __attribute__((always_inline)) void bass_run(uint32_t n, const int hel, float tgt, float inc)
{
    uint32_t j;
    const float g = bass_vol * (hel ? 0.44f : 0.38f);
    const float lpm_c = hel ? 0.34f : 0.29f; /* ~2.7 kHz Necromantia 8-string steel clank */
    const float drive = 6.5f + 24.0f * bass_fuzz * bass_fuzz;
    const float inv_d = 1.0f / fm_tanhf(drive * 0.78f + 0.22f);
    const float mid_g = 0.58f + 0.92f * bass_fuzz, duck = 1.0f - 0.35f * kick_duck_env;
    const dirt_t clip = dirt_of(hel ? 0.88f : 0.84f);
    float ph = bass.ph, amp = bass.amp, plk = bass.pluck;
    float hps = bass.hp_sub, hpm = bass.hp_mid, lpm = bass.lp_mid;
    /* the level never crosses its target, so which way it is heading holds for the chunk */
    const float amp_c = tgt > amp ? 0.009f : 0.005f;
    for (j = 0; j < n; j++) {
        float sub = sine_nonneg(ph);
        float saw_b = blep_saw(ph, inc);
        float raw_b, grit, x;
        if (hel) {
            float ph2 = ph + ph;
            if (ph2 >= 1.0f) ph2 -= 1.0f;
            saw_b += 0.36f * blep_saw(ph2, inc * 2.0f); /* Necromantia 8-string upper-octave string! */
        }
        raw_b = saw_b * drive + 0.24f;
        grit = (dirt_clip(raw_b, &clip) - 0.18f) * inv_d;
        hps += 0.0051f * (sub - hps);
        sub -= hps;
        lpm += lpm_c * (grit - lpm); /* snarling Rat/SansAmp / 8-string steel pick clank */
        hpm += 0.039f * (lpm - hpm);
        grit = (lpm - hpm) * mid_g;
        plk = 0.60f + (plk - 0.60f) * 0.9993f;
        amp += (tgt - amp) * amp_c;
        x = (sub * 0.78f + grit) * plk * amp * duck * g;
        mixl[j] += x; mixr[j] += x;
        ph += inc; if (ph >= 1.0f) ph -= 1.0f;
    }
    bass.ph = ph; bass.amp = amp; bass.pluck = plk;
    bass.hp_sub = fm_flush(hps); bass.hp_mid = fm_flush(hpm); bass.lp_mid = fm_flush(lpm);
}

EN_RAM_CODE BM_STAGE static void render_bass(uint32_t n)
{
    const float tgt = (en_playing && par[P_BASS] > 0 && !bass.choked) ? arr_bass * lay_fade[LAY_BASS] : 0.0f;
    float inc;

    if (bass.amp < 1e-4f && tgt == 0.0f) {
        bass.amp = 0.0f; en_bass_level = 0.0f;
        return;
    }
    bass.note += (bass.target - bass.note) * fm_minf((float)n / (0.032f * EN_SR), 1.0f);
    inc = mtof(bass.note) * (1.0f / EN_SR);
    if (cur_sub == SUB_HELLENIC)
        bass_run(n, 1, tgt, inc);
    else
        bass_run(n, 0, tgt, inc);
    en_bass_level = fm_minf(bass.amp * (float)par[P_BASS] * 0.01f, 1.0f);
}

/* The wind's sample loop, its two filters' state and the noise generator's in locals; `cosmic` is a constant where
 * it is called */
static inline __attribute__((always_inline)) void wind_run(uint32_t n, const int cosmic, float g)
{
    uint32_t j, ns = nstate;
    const float lc0 = wind.lc[0], lc1 = wind.lc[1], lc2 = wind.lc[2], lc3 = wind.lc[3];
    const float rc0 = wind.rc[0], rc1 = wind.rc[1], rc2 = wind.rc[2], rc3 = wind.rc[3];
    const float gust_l = wind.gust, gust_r = 1.1f - 0.35f * wind.gust;
    float l0 = wind.l0, l1 = wind.l1, r0 = wind.r0, r1 = wind.r1;
    for (j = 0; j < n; j++) {
        float w1 = wnoise_of(&ns), w2 = wnoise_of(&ns), hl, hr;
        float v3 = w1 - l1, v1 = lc0 * l0 + lc1 * v3, v2 = l1 + lc1 * l0 + lc2 * v3;
        l0 = 2.0f * v1 - l0; l1 = 2.0f * v2 - l1;
        hl = v1 * lc3 * gust_l;
        v3 = w2 - r1; v1 = rc0 * r0 + rc1 * v3; v2 = r1 + rc1 * r0 + rc2 * v3;
        r0 = 2.0f * v1 - r0; r1 = 2.0f * v2 - r1;
        hr = v1 * rc3 * gust_r;
        mixl[j] += (hl * 0.85f + hr * 0.25f) * g;
        mixr[j] += (hr * 0.85f + hl * 0.25f) * g;
        rsend[j] += (hl + hr) * g * (cosmic ? 0.72f : 0.42f);
        if (cosmic)
            esend[j] += (hl + hr) * g * 0.28f;
    }
    nstate = ns;
    wind.l0 = fm_flush(l0); wind.l1 = fm_flush(l1);
    wind.r0 = fm_flush(r0); wind.r1 = fm_flush(r1);
}

BM_STAGE static void render_wind(uint32_t n)
{
    const int cosmic = (cur_sub == SUB_COSMIC);
    const float w_duck = (sec == SEC_DRIFT || sec == SEC_INTRO || sec == SEC_OUTRO || par[P_GUITAR] == 0)
                             ? 1.0f : (sec == SEC_BREAK ? 0.70f : 0.45f);
    const float g = wind_vol * (cosmic ? 0.26f : 0.22f) * arr_wind * lay_fade[LAY_WIND] * w_duck;
    en_wind_level = en_playing ? wind_vol * arr_wind * lay_fade[LAY_WIND] : 0.0f;
    if (g < 0.0005f || !en_playing) return;
    wind.lfo  += (float)n * ((cosmic ? 0.032f : 0.07f) / EN_SR); if (wind.lfo >= 1.0f) wind.lfo -= 1.0f;
    wind.lfo2 += (float)n * ((cosmic ? 0.078f : 0.17f) / EN_SR); if (wind.lfo2 >= 1.0f) wind.lfo2 -= 1.0f;
    wind.gust = 0.55f + 0.45f * sine(wind.lfo);
    if (cosmic) {
        /* L = deep interstellar black-hole hull sub-rumble; R = eerie resonant solar-wind sweep */
        svf_coefs(wind.lc, 115.0f + 165.0f * (0.5f + 0.5f * sine(wind.lfo2)), 0.24f);
        svf_coefs(wind.rc, 680.0f + 1650.0f * (0.5f + 0.5f * sine(wind.lfo + 0.33f)), 0.16f);
        wind_run(n, 1, g);
    } else {
        svf_coefs(wind.lc, 480.0f + 570.0f * (0.5f + 0.5f * sine(wind.lfo2)), 0.32f);
        svf_coefs(wind.rc, 1200.0f + 1400.0f * (0.5f + 0.5f * sine(wind.lfo + 0.33f)), 0.38f);
        wind_run(n, 0, g);
    }
}

/* One of the shriek's three resonators: the state `s` steps, and the band's output comes back */
static inline float shriek_band(float src, float *s, const float *c)
{
    const float v3 = src - s[1], v1 = c[0] * s[0] + c[1] * v3, v2 = s[1] + c[1] * s[0] + c[2] * v3;
    s[0] = 2.0f * v1 - s[0]; s[1] = 2.0f * v2 - s[1];
    return v1 * c[3];
}

/* DSBM's howl is heard and dirty (the first one could not be heard in the song, and was too clean):
 * alone it is about as loud as the band in a CHORUS at the recipe's Shriek, where the shriek
 * before it was some 45 dB under the band */
#define HOWL_LEVEL 110.0f
/* A singer's voice (the first was DSBM's howl): its sample loop, its state in locals */
static inline __attribute__((always_inline)) void shriek_run(uint32_t n, float g)
{
    uint32_t j, ns = nstate;
    const float inc = shriek.inc, bend = shriek.pitch_bend, dec = shriek.dec;
    const float of_peak = 1.0f / shriek.peak; /* the howl is at its pitch at the level it is held at */
    const float rasp_hz = shriek.rasp_hz, waver = shriek.waver, rise = shriek.rise;
    const float waver_inc = shriek.waver_hz * (1.0f / EN_SR), crack = shriek.crack;
    const float c1[4] = {shriek.f1c[0], shriek.f1c[1], shriek.f1c[2], shriek.f1c[3]};
    const float c2[4] = {shriek.f2c[0], shriek.f2c[1], shriek.f2c[2], shriek.f2c[3]};
    const float c3[4] = {shriek.f3c[0], shriek.f3c[1], shriek.f3c[2], shriek.f3c[3]};
    const float to_l = 0.05f, pan_l = shriek.pan_l, pan_r = shriek.pan_r;
    float p = shriek.ph, vib = shriek.vib, env = shriek.env, tgt = shriek.tgt, rasp = shriek.rasp, p2 = shriek.ph2;
    const float breath = shriek.breath, growl = shriek.growl, jitter = shriek.jitter;
    const float dirt = shriek.dirt, dirt_cut = shriek.rasp_cut * shriek.dirt, dull = shriek.dull, chest = shriek.chest;
    const float wet = SING_WET[shriek.singer];
    float jit = shriek.jit, lp0 = shriek.lp[0], lp1 = shriek.lp[1];
    float s1[2] = {shriek.f1s[0], shriek.f1s[1]}, s2[2] = {shriek.f2s[0], shriek.f2s[1]};
    float s3[2] = {shriek.f3s[0], shriek.f3s[1]};
    for (j = 0; j < n; j++) {
        float src, f1, f2, f3, y;
        /* a slow waver; the pitch swells up with the howl and falls as it dies away, with no step */
        const float nz = wnoise_of(&ns);
        vib += waver_inc; if (vib >= 1.0f) vib -= 1.0f;
        jit += (nz - jit) * 0.012f; /* the noise under 84 Hz: the pitch is never steady */
        p += inc * (1.0f + waver * sine_nonneg(vib) + bend * (1.0f - env * of_peak) + crack + jitter * jit);
        if (p >= 1.0f) p -= 1.0f;
        p2 += 0.5f * inc; /* the octave under the note: it does not waver or crack, so the two grind */
        if (p2 >= 1.0f) p2 -= 1.0f;
        /* the lower octave's saw only in a cry that has it: the same samples, and Cradle's voice is on for long */
        src = tanh_tab_at((blep_saw(p, inc) * 0.65f + (growl > 0.0f ? growl * blep_saw(p2, 0.5f * inc) : 0.0f) + nz * breath) * 3.2f);
        rasp += (rasp_hz + 44.0f * fm_fabsf(nz)) * (1.0f / EN_SR); /* the throat's rasp: 60 to 110 uneven breaks a second */
        if (rasp >= 1.0f) rasp -= 1.0f;
        f1 = shriek_band(src, s1, c1);
        f2 = shriek_band(src, s2, c2);
        f3 = shriek_band(src, s3, c3);
        if (tgt > 0.0f)
            env += (tgt - env) * rise; /* the howl is held: tick() ends it */
        else
            env *= dec;
        y = f1 * chest + f2 * 0.85f + f3 * 0.65f;
        y += growl * src; /* the throat itself beside its vowels */
        /* dirt: the voice broken up by its rasp and driven into a clipper; its top is taken off after */
        y = tanh_tab_at((y + 0.5f * fm_fabsf(y)) * (rasp < 0.55f ? dirt : dirt_cut));
        if (dull < 1.0f) {
            lp0 += (y - lp0) * dull; lp1 += (lp0 - lp1) * dull;
            y = lp1;
        }
        y = y * env * g * HOWL_LEVEL;
        mixl[j] += y * to_l * pan_l;
        mixr[j] += y * to_l * pan_r;
        rsend[j] += y * (0.86f * wet);
        esend[j] += y * (0.52f * wet);
    }
    nstate = ns;
    shriek.ph = p; shriek.vib = vib; shriek.env = env; shriek.tgt = tgt; shriek.rasp = rasp; shriek.ph2 = p2;
    shriek.jit = jit; shriek.lp[0] = fm_flush(lp0); shriek.lp[1] = fm_flush(lp1);
    shriek.f1s[0] = fm_flush(s1[0]); shriek.f1s[1] = fm_flush(s1[1]);
    shriek.f2s[0] = fm_flush(s2[0]); shriek.f2s[1] = fm_flush(s2[1]);
    shriek.f3s[0] = fm_flush(s3[0]); shriek.f3s[1] = fm_flush(s3[1]);
}

/* Gaze's clean voice is in front of the band as Deafheaven's is: with its reverb,
 * at the band's level or up to 5 dB over it between 300 and 800 Hz. This times a shriek's level */
#define CLEAN_LEVEL 270.0f
/* The clean voice's sample loop: each singer's recorded note (notes_pcm.h) at the line's pitch, one to the left
 * and one to the right. The level follows the breath: up in 10 ms (a note has its own start), down in 60 ms at
 * the breath's end, and a dip where a syllable starts */
static void clean_run(uint32_t n, float g)
{
    const pcm_note_t *const n0 = &VOICE_NOTE[0], *const n1 = &VOICE_NOTE[1];
    const uint8_t *const pcm0 = NOTES_PCM + n0->at, *const pcm1 = NOTES_PCM + n1->at;
    const uint32_t end0 = (n0->len - 1u) << 16, end1 = (n1->len - 1u) << 16;
    const float to = clean.breath ? (clean.dip ? 0.1f : 1.0f) * clean.level : 0.0f, rate = clean.breath ? 0.003f : 0.0004f;
    const float wet = SING_WET[SING_DEAFHEAVEN];
    uint32_t j, p0 = clean.pos[0], p1 = clean.pos[1], inc0, inc1;
    float amp = clean.amp, a0 = clean.lp[0][0], a1 = clean.lp[0][1], b0 = clean.lp[1][0], b1 = clean.lp[1][1];
    clean.hz += (clean.hz_to - clean.hz) * fm_minf((float)n / (0.06f * EN_SR), 1.0f); /* a glide to the note */
    inc0 = (uint32_t)(n0->step * clean.hz * 65536.0f);
    inc1 = (uint32_t)(n1->step * clean.hz * 65536.0f);
    clean.dip = (uint16_t)(clean.dip > n ? clean.dip - n : 0u);
    for (j = 0; j < n; j++) {
        float l = 0.0f, r = 0.0f;
        if (p0 < end0) { l = pcm_at(pcm0, p0); p0 += inc0; }
        if (p1 < end1) { r = pcm_at(pcm1, p1); p1 += inc1; }
        a0 += 0.45f * (l - a0); a1 += 0.45f * (a0 - a1);
        b0 += 0.45f * (r - b0); b1 += 0.45f * (b0 - b1);
        amp += (to - amp) * rate;
        l = a1 * amp * g;
        r = b1 * amp * g;
        mixl[j] += 0.05f * (0.7f * l + 0.3f * r);
        mixr[j] += 0.05f * (0.3f * l + 0.7f * r);
        rsend[j] += 0.86f * wet * (l + r);
        esend[j] += 0.52f * wet * (l + r);
    }
    clean.pos[0] = p0; clean.pos[1] = p1;
    clean.amp = amp;
    clean.lp[0][0] = fm_flush(a0); clean.lp[0][1] = fm_flush(a1);
    clean.lp[1][0] = fm_flush(b0); clean.lp[1][1] = fm_flush(b1);
    if (!clean.breath && amp < 0.001f)
        clean.on = 0;
}

EN_RAM_CODE BM_STAGE static void render_shriek(uint32_t n)
{
    const float g = shriek_vol * 0.18f * arr_shk * lay_fade[LAY_SHK];
    if (clean.on) /* at any level, so that it comes to its end with Shriek at 0 too */
        clean_run(n, CLEAN_LEVEL * g);
    if (!shriek.active || g < 0.0004f) return;
    /* a singer's voice to its end, whichever band has the layer by then */
    shriek.inc += (shriek.inc_to - shriek.inc) * fm_minf((float)n / (0.07f * EN_SR), 1.0f); /* a glide to the note */
    shriek.crack = fm_flush(shriek.crack * (1.0f - fm_minf((float)n / (0.10f * EN_SR), 1.0f))); /* a crack is short */
    shriek_run(n, SING_LEVEL[shriek.singer] * g);
    /* Cradle's voice stops 40 dB down, not 60: it ends a phrase or takes a breath some 35 times a minute, and the
     * last tenth of a second of each, which nobody hears under the band, was a tenth of its cost. Cosmic's and
     * Hellenic's too: their last 20 dB take a quarter and a sixth of a second */
    if (shriek.tgt == 0.0f &&
        shriek.env < (shriek.singer == SING_FILTH || shriek.singer == SING_COGNITUM || shriek.singer == SING_TOLIS ? 0.01f : 0.001f))
        shriek.active = 0;
}

static float droom_in[BLK];

/* The snare's or a fill tom's sample loop, its state in locals; `tom` is a constant where it is called */
static inline __attribute__((always_inline)) void snare_run(drum_t *v, uint32_t n, const int tom, float g)
{
    uint32_t j, ns = nstate;
    float ph = v->ph, inc = v->inc, amp = v->amp, att = v->att, wa = v->w_amp;
    float s0 = v->s0, s1 = v->s1, s2 = v->s2, s3 = v->s3;
    const float c0 = v->c[0], c1 = v->c[1], c2 = v->c[2], c3 = v->c[3];
    const float d0 = v->c2[0], d1 = v->c2[1], d2 = v->c2[2], d3 = v->c2[3];
    const float sub_g = v->sub_g, room_s = v->room_s, rev_s = v->rev_s, w_dec = v->w_dec, adec = v->adec;
    const float inc_end = v->inc_end, pitch_rate = v->pitch_rate;
    const float pl = (v->tom_mode == 1u) ? 1.12f : (v->tom_mode == 3u) ? 0.86f : 0.96f;
    const float pr = (v->tom_mode == 1u) ? 0.88f : (v->tom_mode == 3u) ? 1.14f : 1.04f;
    const float drive = tom ? 2.25f + 2.15f * kvlt_f : 2.85f + 2.75f * kvlt_f;
    const dirt_t clip = dirt_of(tom ? 0.76f : 0.84f);
    for (j = 0; j < n; j++) {
        float fund = sine_nonneg(ph), body, wire = 0.0f, chest, x;
        att += (1.0f - att) * 0.075f;
        if (tom) {
            body = (fund + 0.26f * sine_nonneg(ph * 1.52f) * amp + 0.16f * sine_nonneg(ph * 2.0f) * amp) * amp;
            if (wa > 0.0005f) {
                float w = wnoise_of(&ns), v3 = w - s1, v1 = c0 * s0 + c1 * v3, v2 = s1 + c1 * s0 + c2 * v3;
                s0 = 2.0f * v1 - s0; s1 = 2.0f * v2 - s1;
                wire = v1 * c3 * wa * 0.62f;
                wa *= w_dec;
            }
            chest = tanh_r(fund * amp * att * 1.85f) * sub_g;
            x = (dirt_clip((body * 0.92f + wire) * att * drive, &clip) * 0.76f + chest * 0.48f) * g * 0.76f;
        } else {
            body = (fund + 0.34f * sine_nonneg(ph * 1.54f) + 0.20f * sine_nonneg(ph * 2.13f) * amp) * amp;
            if (wa > 0.0005f) {
                float w = wnoise_of(&ns), rattle, v3, v1, v2, hp;
                rattle = w + 0.52f * sine_nonneg(ph * 2.41f) * w + 0.55f * w * wa * wa;
                v3 = rattle - s1; v1 = c0 * s0 + c1 * v3; v2 = s1 + c1 * s0 + c2 * v3;
                s0 = 2.0f * v1 - s0; s1 = 2.0f * v2 - s1;
                hp = rattle - c3 * v1 - v2;
                v3 = hp - s3; v1 = d0 * s2 + d1 * v3; v2 = s3 + d1 * s2 + d2 * v3;
                s2 = 2.0f * v1 - s2; s3 = 2.0f * v2 - s3;
                wire = (hp * 0.68f + v1 * d3 * 0.95f) * wa;
                wa *= w_dec;
            }
            chest = tanh_r(fund * amp * att * 2.05f) * sub_g;
            x = (dirt_clip((body * 1.02f + wire * 1.06f) * att * drive, &clip) * 0.80f + chest * 0.42f) * g * 0.72f;
        }
        mixl[j] += x * pl; mixr[j] += x * pr;
        droom_in[j] += x * room_s;
        rsend[j] += x * rev_s;
        ph += inc; if (ph >= 1.0f) ph -= 1.0f;
        inc += (inc_end - inc) * pitch_rate;
        amp *= adec;
    }
    nstate = ns;
    v->ph = ph; v->inc = inc; v->amp = amp; v->att = att; v->w_amp = wa;
    v->s0 = fm_flush(s0); v->s1 = fm_flush(s1); v->s2 = fm_flush(s2); v->s3 = fm_flush(s3);
}

/* 0.48 of the cymbal's six square partials, multiplied two and two and summed, by how many of the three pairs are
 * in opposite halves of their periods: the sum is 3, 1, -1 or -3 */
static const float CYM_METAL[4] = {0.48f * (0.33f * 3.0f), 0.48f * (0.33f * 1.0f), 0.48f * (0.33f * -1.0f),
                                   0.48f * (0.33f * -3.0f)};
/* a cymbal's six partials a sample on, and their share of its source */
static inline float cym_metal(uint32_t *m)
{
    m[0] += CYM_INC[0]; m[1] += CYM_INC[1]; m[2] += CYM_INC[2];
    m[3] += CYM_INC[3]; m[4] += CYM_INC[4]; m[5] += CYM_INC[5];
    return CYM_METAL[((m[0] ^ m[1]) >> 31) + ((m[2] ^ m[3]) >> 31) + ((m[4] ^ m[5]) >> 31)];
}

#ifdef EN_HOST
/* tests/host/bm_test.c holds the cymbal's partials to six squares at their pitches */
float en_test_cym(uint32_t *ph) { return cym_metal(ph); }
#endif

EN_RAM_CODE BM_STAGE static void render_drums(uint32_t n)
{
    uint32_t j;
    const float g = drm_vol * 0.78f * (arr_drm > 0.02f ? arr_drm : 1.0f) * lay_fade[LAY_DRM];
    const int struck = drum[0].on | drum[1].on | drum[2].on | drum[3].on; /* a drum sounds in this chunk */
    float lvl = 0.0f;
    drum_t *v;

    if (drm_vol < 0.0005f) {
        en_drm_level = 0.0f;
        return;
    }
    for (j = 0; j < n; j++)
        droom_in[j] = 0.0f;

    /* 0: Kick (deep 40-48 Hz chest-sub + woody punch + filthy asymmetric tape dirt) */
    v = &drum[0];
    if (v->on) {
        uint32_t ns = nstate;
        float ph = v->ph, inc = v->inc, amp = v->amp, att = v->att, wa = v->w_amp;
        float s0 = v->s0, s1 = v->s1;
        const float c0 = v->c[0], c1 = v->c[1], c2 = v->c[2], c3 = v->c[3];
        const float sub_g = v->sub_g, room_s = v->room_s, rev_s = v->rev_s, adec = v->adec, w_dec = v->w_dec;
        const float inc_end = v->inc_end, pitch_rate = v->pitch_rate;
        const float drive = 2.65f + 2.40f * kvlt_f, sub_drive = 1.75f + 0.65f * kvlt_f;
        const int deep = rev_s > 0.28f, to_rev = rev_s > 0.0f; /* deep: the ritual kit's kick */
        const dirt_t clip = dirt_of(0.80f);
        for (j = 0; j < n; j++) {
            float w = wnoise_of(&ns), v3 = w - s1, v1 = c0 * s0 + c1 * v3, v2 = s1 + c1 * s0 + c2 * v3;
            float fund, clk, kbody, slap, k_punch, k_sub, x;
            s0 = 2.0f * v1 - s0; s1 = 2.0f * v2 - s1;
            fund = sine_nonneg(ph);
            clk = (__builtin_expect(deep, 0) ? v2 : v1 * c3) * wa * 0.92f;
            kbody = (fund + 0.28f * sine_nonneg(ph * 2.0f) * amp) * amp;
            slap = clk + w * wa * wa * 0.38f;
            att += (1.0f - att) * 0.065f;
            k_punch = dirt_clip((kbody + slap) * att * drive, &clip);
            /* Warm tape-saturated chest fundamental preserved beneath the beater clip (balanced for guitar bite) */
            k_sub = tanh_r(fund * amp * att * sub_drive) * sub_g;
            x = (k_punch * 0.78f + k_sub * 0.40f) * g * 0.72f;
            mixl[j] += x; mixr[j] += x;
            droom_in[j] += x * room_s;
            if (__builtin_expect(to_rev, 1)) rsend[j] += x * rev_s;
            ph += inc; if (ph >= 1.0f) ph -= 1.0f;
            inc += (inc_end - inc) * pitch_rate;
            amp *= adec; wa *= w_dec;
        }
        nstate = ns;
        v->ph = ph; v->inc = inc; v->amp = amp; v->att = att; v->w_amp = wa;
        v->s0 = fm_flush(s0); v->s1 = fm_flush(s1);
        v->on = amp > 0.001f;
        lvl = fm_maxf(lvl, amp);
    }

    /* 1: Deep Cannon Snare (130-158 Hz fat shell + dark wire roar) OR Booming Stereo Fill Toms */
    v = &drum[1];
    if (v->on) {
        if (v->tom_mode)
            snare_run(v, n, 1, g);
        else
            snare_run(v, n, 0, g);
        v->on = (v->amp > 0.001f || v->w_amp > 0.001f);
        lvl = fm_maxf(lvl, fm_maxf(v->amp, v->w_amp));
    }

    /* 2 & 3: Dark Trashy Washed-Out Bronze Ride/Hat & Crash OR the Ritual kit's Deep Gong */
    {
        int d;
        const float cym_lp = 0.68f - 0.28f * kvlt_f;
        for (d = 2; d < 4; d++) {
            v = &drum[d];
            if (!v->on) continue;
            if (v->gong_mode) {
                float ph = v->ph, amp = v->amp, att = v->att;
                for (j = 0; j < n; j++) {
                    float x;
                    att += (1.0f - att) * 0.0008f;
                    x = (sine_nonneg(ph * 112.0f * (1.0f / EN_SR)) * 0.48f +
                         sine_nonneg(ph * 178.0f * (1.0f / EN_SR)) * 0.44f +
                         sine_nonneg(ph * 271.0f * (1.0f / EN_SR)) * 0.26f +
                         sine_nonneg(ph * 412.0f * (1.0f / EN_SR)) * 0.16f) * amp * att * g * 0.52f;
                    ph += 1.0f;
                    mixl[j] += x * 0.90f; mixr[j] += x * 1.10f;
                    droom_in[j] += x * v->room_s;
                    rsend[j] += x * v->rev_s;
                    amp *= v->adec;
                }
                v->ph = ph; v->amp = amp; v->att = att;
                v->on = amp > 0.0008f;
            } else {
                uint32_t ns = nstate;
                float amp = v->amp, s0 = v->s0, s1 = v->s1, lp = v->s2;
                uint32_t m[6] = {v->mph[0], v->mph[1], v->mph[2], v->mph[3], v->mph[4], v->mph[5]};
                const float c0 = v->c[0], c1 = v->c[1], c2 = v->c[2], c3 = v->c[3];
                const float gain_c = g * (d == 2 ? 0.30f : 0.44f);
                const float pl = (d == 2) ? 0.65f : 1.08f, pr = (d == 2) ? 1.08f : 0.68f;
                const float cdr = 2.65f + 2.85f * kvlt_f;
                const dirt_t clip = dirt_of(0.50f + 0.42f * kvlt_f);
                const float room_s = v->room_s, rev_s = v->rev_s, adec = v->adec;
                for (j = 0; j < n; j++) {
                    float v3, v1, v2, hp, wash, x;
                    const float w = cym_metal(m) + 0.56f * wnoise_of(&ns);
                    v3 = w - s1; v1 = c0 * s0 + c1 * v3; v2 = s1 + c1 * s0 + c2 * v3;
                    s0 = 2.0f * v1 - s0; s1 = 2.0f * v2 - s1;
                    hp = w - c3 * v1 - v2;
                    wash = hp * 0.72f + v1 * c3 * 0.42f;
                    lp += cym_lp * (wash - lp);
                    x = dirt_clip(lp * cdr, &clip) * amp * gain_c * 0.90f;
                    mixl[j] += x * pl; mixr[j] += x * pr;
                    droom_in[j] += x * room_s;
                    rsend[j] += x * rev_s;
                    amp *= adec;
                }
                nstate = ns;
                v->mph[0] = m[0]; v->mph[1] = m[1]; v->mph[2] = m[2]; v->mph[3] = m[3]; v->mph[4] = m[4]; v->mph[5] = m[5];
                v->amp = amp; v->s0 = fm_flush(s0); v->s1 = fm_flush(s1); v->s2 = fm_flush(lp);
                v->on = amp > 0.0008f;
                lvl = fm_maxf(lvl, amp * 0.6f);
            }
        }
    }

    /* Deep Forest / Stone-Cellar Drum Room Bus (93 ms, 5 prime taps, 95 Hz..2.8 kHz, pumping tape squash!) */
    if (!struck && droom_quiet >= DROOM_N && droom_lp_l == 0.0f && droom_lp_r == 0.0f && droom_hp_l == 0.0f &&
        droom_hp_r == 0.0f) {
        /* An empty room with no drum in it gives silence: only its squash lets go, as it would, and its write
         * position moves on */
        float env = droom_env;
        for (j = 0; j < n; j++)
            env += (0.0f - env) * 0.00045f;
        droom_env = fm_flush(env);
        droom_w = (droom_w + n) & DROOM_M;
    } else {
        uint32_t dw = droom_w;
        int heard = 0;
        float llp = droom_lp_l, rlp = droom_lp_r;
        float lhp = droom_hp_l, rhp = droom_hp_r;
        float env = droom_env;
        const float lp_c = 0.33f - 0.10f * kvlt_f;
        const float hp_c = 0.0134f;
        const float rfb  = 0.26f + 0.14f * kvlt_f;
        const float rdr  = 5.2f + 7.2f * kvlt_f;
        const float norm = 1.0f / (0.62f + 0.32f * fm_minf(rdr, 8.5f));
        const float rwet = (cur_sub == SUB_COSMIC) ? 0.22f : (0.40f + 0.28f * kvlt_f);
        const dirt_t clip = dirt_of(0.62f + 0.34f * kvlt_f);
        for (j = 0; j < n; j++) {
            float t1, t2, t3, t4, t5, rml, rmr, fl, fr, fb, pk, comp;
            t1 = (float)droom[(dw - 353u)  & DROOM_M]; /* the taps as the room holds them, 16000 to 1.0 */
            t2 = (float)droom[(dw - 829u)  & DROOM_M];
            t3 = (float)droom[(dw - 1481u) & DROOM_M];
            t4 = (float)droom[(dw - 2393u) & DROOM_M];
            t5 = (float)droom[(dw - 3541u) & DROOM_M];

            rml = (0.28f / 16000.0f) * (t1 + 0.92f * t2 - 0.85f * t3 + 0.78f * t4 - 0.70f * t5);
            rmr = (0.28f / 16000.0f) * (t1 - 0.92f * t2 + 0.85f * t3 - 0.78f * t4 + 0.70f * t5);

            llp += lp_c * (rml - llp); lhp += hp_c * (llp - lhp); fl = llp - lhp;
            rlp += lp_c * (rmr - rlp); rhp += hp_c * (rlp - rhp); fr = rlp - rhp;

            fb = tanh_r(0.5f * (fl + fr) * 1.15f) * rfb;
            droom[dw] = (int16_t)fm_clampf((droom_in[j] + fb) * 16000.0f, -32767.0f, 32767.0f);
            heard |= droom[dw];
            dw = (dw + 1u) & DROOM_M;

            pk = fm_maxf(fm_fabsf(fl), fm_fabsf(fr));
            env += (pk - env) * (pk > env ? 0.025f : 0.00045f);
            comp = 1.0f / (1.0f + (1.6f + 2.4f * kvlt_f) * env);

            fl = dirt_clip(fl * comp * rdr, &clip) * norm;
            fr = dirt_clip(fr * comp * rdr, &clip) * norm;
            mixl[j] += fl * rwet;
            mixr[j] += fr * rwet;
        }
        droom_w = dw;
        droom_quiet = heard ? 0u : droom_quiet < DROOM_N ? droom_quiet + n : droom_quiet;
        droom_lp_l = fm_flush(llp); droom_lp_r = fm_flush(rlp);
        droom_hp_l = fm_flush(lhp); droom_hp_r = fm_flush(rhp);
        droom_env = fm_flush(env);
    }

    en_drm_level = fm_minf(lvl * (float)par[P_DRUMS] * 0.01f, 1.0f);
}

static inline float soft_limit(float x)
{
    float ax = fm_fabsf(x);
    if (__builtin_expect(ax > 0.72f, 0)) /* most samples pass under it: theirs is the straight path */
        return (x < 0.0f ? -1.0f : 1.0f) * (0.72f + 0.26f * tanh_r((ax - 0.72f) * (1.0f / 0.26f)));
    return x;
}

static uint32_t scope_decim;
static uint8_t scope_idx;

/* The echoes of a chunk: the echo send onto the tape, the two heads' returns onto the mix, and their share of the
 * reverb's send, which leaves here as the reverb's input */
EN_RAM_CODE BM_STAGE static inline void echoes(uint32_t n)
{
    uint32_t j;
    const float rg = rev_send * rev_in_gain, eg = echo_send, to_rev = rev_send;
    int ph = tape_ph;
    float acc = tape_acc, p1 = tape_p1, p2 = tape_p2, c1 = tape_c1, c2 = tape_c2;
    for (j = 0; j < n; j++) {
        float f, el, er;
        acc += esend[j] * eg;
        if (++ph >= 4) {
            float d, h1, h2, fb;
            ph = 0;
            echo_len += (echo_len_t - echo_len) * 0.002f;
            d = fm_minf(echo_len, (float)(TAPE_N - 8));
            h1 = tape_read(d);
            h2 = tape_read(d * 0.6667f);
            tape_lp += 0.52f * (h1 - tape_lp);
            tape_hp += 0.05f * (tape_lp - tape_hp);
            fb = tape_lp - tape_hp;
            tape_w = (tape_w + 1) & (TAPE_N - 1);
            tape[tape_w] = s16(acc * 0.25f + echo_fb * fb);
            acc = 0.0f;
            p1 = c1; p2 = c2;
            c1 = h1; c2 = h2;
        }
        f = (float)ph * 0.25f;
        el = p1 + (c1 - p1) * f;
        er = p2 + (c2 - p2) * f;
        rsend[j] = (rsend[j] * rg + (el + er) * 0.16f * to_rev) * 0.62f;
        mixl[j] += 0.52f * el;
        mixr[j] += 0.52f * er;
    }
    tape_ph = ph; tape_acc = acc; tape_p1 = p1; tape_p2 = p2; tape_c1 = c1; tape_c2 = c2;
}

/* The reverb's way in and out for the `n` samples from `at`, whose first is written at `w`: its input filters
 * (Abbey Road reverb carve: 2-pole 340 Hz HPF + style LPF) into the predelay, the plate's two outputs, the subtle
 * darkened shimmer fed back to the input, and the return onto the mix. `shim` is a constant where it is called */
static inline __attribute__((always_inline)) void sends_run(uint32_t at, uint32_t w, uint32_t n, const int shim,
                                                            const int cosmic_fx, float rev_lpc)
{
    float hp1 = rev_hp1, hp2 = rev_hp2, in_lp = rev_in_lp, fb = shim_fb;
    const float *in = rsend + at;
    float *l = mixl + at, *r = mixr + at;
    for (; n; n--, w--) {
        float wl, wr, r_in = *in++;
        if (shim)
            r_in += fb * (cosmic_fx ? 0.15f : 0.10f);
        hp1 += 0.047f * (r_in - hp1); r_in -= hp1;
        hp2 += 0.047f * (r_in - hp2); r_in -= hp2;
        in_lp += rev_lpc * (r_in - in_lp);
        PL_S(w, S_PRE, 0) = in_lp;

        /* the taps as they are once the tank has run this sample: a delay less one behind each line's write */
        wl = 0.6f * (PL_B(w, B_D1R, DS(266) - 1) + PL_B(w, B_D1R, DS(2974) - 1) - PL_B(w, B_AP2R, DS(1913) - 1) +
                     PL_B(w, B_D2R, DS(1996) - 1) - PL_B(w, B_D1L, DS(1990) - 1) - PL_B(w, B_AP2L, DS(187) - 1) -
                     PL_B(w, B_D2L, DS(1066) - 1));
        wr = 0.6f * (PL_B(w, B_D1L, DS(353) - 1) + PL_B(w, B_D1L, DS(3627) - 1) - PL_B(w, B_AP2L, DS(1228) - 1) +
                     PL_B(w, B_D2L, DS(2673) - 1) - PL_B(w, B_D1R, DS(2111) - 1) - PL_B(w, B_AP2R, DS(335) - 1) -
                     PL_B(w, B_D2R, PL_TAP_MIN - 1));
        if (shim) {
            const float sh = shimmer_oct(0.5f * (wl + wr));
            fb = fm_clampf(sh, -0.45f, 0.45f);
            wl += sh * (cosmic_fx ? 0.24f : 0.14f);
            wr -= sh * (cosmic_fx ? 0.22f : 0.12f);
        }
        *l++ += 0.64f * wl;
        *r++ += 0.64f * wr;
    }
    rev_hp1 = hp1; rev_hp2 = hp2; rev_in_lp = in_lp; shim_fb = shim ? fb : 0.0f;
}

EN_RAM_CODE BM_STAGE static inline void render_sends(uint32_t at, uint32_t w, uint32_t n, int shim, int cosmic_fx,
                                                     float rev_lpc)
{
    if (shim)
        sends_run(at, w, n, 1, cosmic_fx, rev_lpc);
    else
        sends_run(at, w, n, 0, 0, rev_lpc);
}

/* The reverb of a chunk, from its input in rsend onto the mix, a run at a time */
static inline void plate_chunk(uint32_t n, int shim, int cosmic_fx, float rev_lpc, float damp_c, float bw_c)
{
    uint32_t at, run;
    for (at = 0; at < n; at += run) {
        run = n - at < (uint32_t)PL_RUN ? n - at : (uint32_t)PL_RUN;
        render_sends(at, pl_w - 1u, run, shim, cosmic_fx, rev_lpc);
        reverb(pl_w - 1u, run, damp_c, bw_c);
        pl_w -= run;
    }
}

#ifdef EN_HOST
/* tests/host/bm_test.c holds the plate to the reverb it replaced: n samples of the reverb's input in `l` (256 at
 * most), its two returns out in `l` and `r`; `restart` empties the plate first */
void en_test_plate(float *l, float *r, uint32_t n, int shim, int restart)
{
    uint32_t j;
    if (restart) {
        plate_init();
        pl_decay = 0.72f; pl_dd2 = 0.5f;
    }
    for (j = 0; j < n; j++) {
        rsend[j] = l[j];
        mixl[j] = mixr[j] = 0.0f;
    }
    plate_chunk(n, shim, 0, 0.62f, 0.5f, 0.7f);
    for (j = 0; j < n; j++) {
        l[j] = mixl[j];
        r[j] = mixr[j];
    }
}
#endif

/* The echo and the reverb of a chunk, onto the mix */
static inline void render_space(uint32_t n)
{
    const int cosmic_fx = (cur_sub == SUB_COSMIC);
    const float damp_c = cosmic_fx ? fm_clampf(0.76f - 0.22f * kvlt_f, 0.45f, 0.78f)
                                   : fm_clampf(0.68f - 0.36f * kvlt_f, 0.26f, 0.74f);
    echoes(n);
    plate_chunk(n, par[P_SCOL] == SC_SHIMMER && par[P_SYNTH] > 15, cosmic_fx,
                cosmic_fx ? 0.70f : (kvlt_f < 0.35f) ? 0.62f : 0.46f, damp_c,
                fm_clampf(0.84f - 0.38f * kvlt_f, 0.42f, 0.86f));
}

/* sample i of the mix onto the tape at w, and back from it dl and dr samples behind */
static inline void wf_step(uint32_t i, uint32_t w, float dl, float dr, int may_overrun)
{
    wf_buf[0][w] = fm_clampf(mixl[i], -DL_CLIP, DL_CLIP);
    wf_buf[1][w] = fm_clampf(mixr[i], -DL_CLIP, DL_CLIP);
    mixl[i] = wf_rd(0, w, dl, may_overrun);
    mixr[i] = wf_rd(1, w, dr, may_overrun);
}

/* One sample of the master stage out: DC block, Level and limiter, the output, and every 16th to the scope */
static inline __attribute__((always_inline)) void out_step(int32_t *out, float l, float r, float level, float *dc_l,
                                                           float *dc_r, uint32_t *decim, uint32_t *idx)
{
    *dc_l += 0.0025f * (l - *dc_l); l -= *dc_l;
    *dc_r += 0.0025f * (r - *dc_r); r -= *dc_r;

    l = soft_limit(l * level);
    r = soft_limit(r * level);
    out[0] = (int32_t)(l * 8300000.0f);
    out[1] = (int32_t)(r * 8300000.0f);

    if (__builtin_expect(++*decim >= 16u, 0)) {
        float m = 0.5f * (l + r);
        *decim = 0;
        en_scope[*idx] = (int8_t)fm_clampf(m * 126.0f, -126.0f, 126.0f);
        *idx = (*idx + 1u) & (EN_NSCOPE - 1u);
    }
}

/* The master stage: everything after the layers are mixed */
EN_RAM_CODE BM_STAGE static void master_stage(int32_t *out, uint32_t n, float gain)
{
    uint32_t j, e;
    const int kv_zone = (par[P_KVLT] <= 15) ? 0 : (par[P_KVLT] <= 60) ? 1 : 2;
    const int cosmic_fx = (cur_sub == SUB_COSMIC);
    /* Suppress pine-forest scatter on Cosmic so the master bus breathes cold outer-space vacuum! */
    const float for_k = fm_clampf((kvlt_f - 0.18f) * 1.22f, 0.0f, 1.0f);
    const float for_w = fm_clampf(((float)par[P_WIND] - 8.0f) * (1.0f / 92.0f), 0.0f, 1.0f);
    const float forest_amt = fm_clampf(0.76f * for_k + 0.56f * for_w, 0.0f, 1.0f) * (cosmic_fx ? 0.18f : 1.0f);
    float hp_c = 0.0040f, lp_c = 0.99f, lp2_c = 0.92f;
    float kv_dr = 1.0f, kv_hs = 0.0f, narrow = 0.0f, bp_amt = 0.0f, k2_val = 0.0f, k2_raw = 0.0f, sat_mix = 0.0f;
    float wow_a, flt_a, wand_a, azim_d, alc_amt, alc_mk, bump_g, crk_gain;
    uint32_t crk_thr = 0u;
    float air_gl, air_gr;

    if (kv_zone == 0) {
        float k0 = kvlt_f * (1.0f / 0.15f);
        wow_a  = 8.0f + 10.0f * k0;
        flt_a  = 0.45f + 0.55f * k0;
        wand_a = 2.5f + 3.5f * k0;
        azim_d = 0.6f + 0.8f * k0;
        alc_amt = 0.14f; alc_mk = 1.03f;
        bump_g  = 0.10f;
        crk_gain = 0.0f;
    } else if (kv_zone == 1) {
        float k = (kvlt_f - 0.15f) * (1.0f / 0.45f);
        hp_c   = 1.0f - fm_expf(-FM_TWO_PI * (34.0f + 22.0f * k) * (1.0f / EN_SR));
        lp_c   = 1.0f - fm_expf(-FM_TWO_PI * (14200.0f - 4600.0f * k) * (1.0f / EN_SR));
        lp2_c  = 1.0f - fm_expf(-FM_TWO_PI * (13200.0f - 4200.0f * k) * (1.0f / EN_SR));
        kv_dr  = 1.55f + 1.05f * k;
        kv_hs  = 0.0018f + 0.0034f * k;
        narrow = 0.05f * k; /* preserve wide stereo guitars! */
        k2_val = 0.48f + 0.34f * k;
        sat_mix = 0.44f + 0.18f * k;
        wow_a  = 22.0f + 58.0f * k;
        flt_a  = 1.2f + 2.8f * k;
        wand_a = 8.0f + 18.0f * k;
        azim_d = 1.6f + 2.4f * k;
        alc_amt = 0.16f + 0.18f * k; alc_mk = 1.0f + 0.12f * alc_amt;
        bump_g  = 0.08f + 0.04f * k;
        crk_thr = (uint32_t)(3.0f + 8.0f * k);
        crk_gain = 0.045f + 0.055f * k;
    } else {
        float k2 = (kvlt_f - 0.60f) * (1.0f / 0.40f);
        k2_raw = k2;
        hp_c   = 1.0f - fm_expf(-FM_TWO_PI * (54.0f + 30.0f * k2) * (1.0f / EN_SR));
        lp_c   = 1.0f - fm_expf(-FM_TWO_PI * (9600.0f - 3000.0f * k2) * (1.0f / EN_SR));
        lp2_c  = 1.0f - fm_expf(-FM_TWO_PI * (9000.0f - 2600.0f * k2) * (1.0f / EN_SR));
        kv_dr  = 2.60f + 1.35f * k2;
        kv_hs  = 0.0052f + 0.0058f * k2;
        narrow = 0.05f + 0.07f * k2; /* cap mono collapse at 0.12 so Bestial/Raw stay wide! */
        bp_amt = 0.52f * k2;
        k2_val = 0.82f + 0.18f * k2;
        sat_mix = 0.62f + 0.14f * k2;
        wow_a  = 80.0f + 75.0f * k2;
        flt_a  = 4.0f + 4.2f * k2;
        wand_a = 26.0f + 24.0f * k2;
        azim_d = 4.0f + 3.2f * k2;
        alc_amt = 0.34f + 0.20f * k2; alc_mk = 1.0f + 0.12f * alc_amt;
        bump_g  = 0.12f + 0.04f * k2;
        crk_thr = (uint32_t)(11.0f + 13.0f * k2);
        crk_gain = 0.100f + 0.070f * k2;
    }

    hiss_gate += ((en_playing ? 1.0f : 0.0f) - hiss_gate) * fm_minf((float)n / (0.5f * EN_SR), 1.0f);
    if (!en_playing && hiss_gate < 1e-5f)
        hiss_gate = 0.0f;

    tfx.air_lfo1 += (float)n * (0.13f / EN_SR); if (tfx.air_lfo1 >= 1.0f) tfx.air_lfo1 -= 1.0f;
    tfx.air_lfo2 += (float)n * (0.21f / EN_SR); if (tfx.air_lfo2 >= 1.0f) tfx.air_lfo2 -= 1.0f;
    air_gl = (0.62f + 0.38f * sine(tfx.air_lfo1)) * forest_amt * hiss_gate;
    air_gr = (0.62f + 0.38f * sine(tfx.air_lfo2 + 0.31f)) * forest_amt * hiss_gate;

    /* The master stage is loops over the chunk, in place in mixl and mixr. Each keeps its state in locals, and
     * what happens once in a while (a draw, a new line of wow, the end of a dropout) is between loops, not a
     * branch in every sample; a profile of the stage shows each part as a loop of its own */

    render_space(n);

    /* ---- 1. Outdoor Freezing Pine-Forest Distance, Tree-Trunk Scatter & Night-Air Bleed ---- */
    if (forest_amt > 0.005f) {
        const float f_wet = 0.04f + 0.22f * forest_amt;
        const float f_dry = 1.0f - 0.12f * forest_amt;
        {
            uint32_t fw = tfx.for_w;
            float lp_l = tfx.for_lp_l, hp_l = tfx.for_hp_l, lp_r = tfx.for_lp_r, hp_r = tfx.for_hp_r;
            for (j = 0; j < n; j++) {
                const float l = mixl[j], r = mixr[j];
                float sl, sr;

                sl = 0.42f * for_buf[0][(fw - 389u) & FOR_M] +
                     0.33f * for_buf[1][(fw - 641u) & FOR_M] -
                     0.25f * for_buf[0][(fw - 947u) & FOR_M];
                sr = 0.42f * for_buf[1][(fw - 431u) & FOR_M] +
                     0.33f * for_buf[0][(fw - 683u) & FOR_M] -
                     0.25f * for_buf[1][(fw - 997u) & FOR_M];
                for_buf[0][fw] = fm_clampf(l, -DL_CLIP, DL_CLIP);
                for_buf[1][fw] = fm_clampf(r, -DL_CLIP, DL_CLIP);
                fw = (fw + 1u) & FOR_M;

                lp_l += 0.27f * (sl - lp_l);
                hp_l += 0.020f * (lp_l - hp_l);
                lp_r += 0.27f * (sr - lp_r);
                hp_r += 0.020f * (lp_r - hp_r);

                mixl[j] = l * f_dry + (lp_l - hp_l) * f_wet;
                mixr[j] = r * f_dry + (lp_r - hp_r) * f_wet;
            }
            tfx.for_w = fw;
            tfx.for_lp_l = lp_l; tfx.for_hp_l = hp_l; tfx.for_lp_r = lp_r; tfx.for_hp_r = hp_r;
        }
        { /* the night air is the noise the cassette's hiss is made of: the generator runs from here again there */
            uint32_t ns = nstate;
            const float nd_l = 0.015f * air_gl, lo_l = 0.018f * air_gl, nd_r = 0.015f * air_gr, lo_r = 0.018f * air_gr;
            float lp_l = tfx.air_lp_l, hp_l = tfx.air_hp_l, low_l = tfx.air_low_l;
            float lp_r = tfx.air_lp_r, hp_r = tfx.air_hp_r, low_r = tfx.air_low_r;
            for (j = 0; j < n; j++) {
                const float wn1 = wnoise_of(&ns), wn2 = wnoise_of(&ns);

                lp_l += 0.46f * (wn1 - lp_l);
                hp_l += 0.19f * (lp_l - hp_l);
                low_l += 0.052f * (wn1 - low_l);

                lp_r += 0.46f * (wn2 - lp_r);
                hp_r += 0.19f * (lp_r - hp_r);
                low_r += 0.052f * (wn2 - low_r);

                mixl[j] += (lp_l - hp_l) * nd_l + low_l * lo_l;
                mixr[j] += (lp_r - hp_r) * nd_r + low_r * lo_r;
            }
            tfx.air_lp_l = lp_l; tfx.air_hp_l = hp_l; tfx.air_low_l = low_l;
            tfx.air_lp_r = lp_r; tfx.air_hp_r = hp_r; tfx.air_low_r = low_r;
        }
    }

    /* The tape's wander and the dropouts draw from the song's random numbers, each in a loop of its own. A
     * stretch of the chunk ends at the wander's next draw, and where the dropouts' hold or wait ends, so
     * that the draws keep the order they had in one loop */
    for (j = 0; j < n; j = e) {
        const int drops = kv_zone != 0 && en_playing && kvlt_f > 0.25f;
        const int32_t drop_left = tfx.drop_hold > 0 ? tfx.drop_hold : tfx.drop_cd; /* of the hold, or of the wait */
        int32_t len = (int32_t)(n - j);
        uint32_t i;
        if (tfx.wand_cd < len)
            len = tfx.wand_cd;
        if (drops && drop_left < len)
            len = drop_left;
        if (len < 1)
            len = 1;
        e = j + (uint32_t)len;

        { /* ---- 2. Real Analog Tape Wow & Flutter + Cold-Motor Wander + Head Azimuth Skew ---- */
            /* the sum stays within its depths (1.24 of the wow's, 1.38 of the flutter's, the wander's): past
             * 240 samples of 248 the tape's read is held inside the tape, below that it cannot leave it */
            const int may_overrun = 1.24f * wow_a + 1.38f * flt_a + wand_a > 240.0f;
            uint32_t ww = tfx.wf_w;
            int32_t wf_n = tfx.wf_n, wand_cd = tfx.wand_cd;
            float wow_ph = tfx.wow_ph, flt_ph = tfx.flt_ph, wf_l = tfx.wf_l, wf_r = tfx.wf_r;
            float wf_dl = tfx.wf_dl, wf_dr = tfx.wf_dr, wand = tfx.wand, wand_d = tfx.wand_d, wand_tgt = tfx.wand_tgt;
            for (i = j; i < e;) {
                /* One sample with all that happens once in a while: a phase wraps, the wander draws, a line
                 * starts. Then a run of samples up to the next of those, in a loop without them */
                int32_t run = (int32_t)(e - i) - 1, to_wrap;
                int jump = 0, turn = 0;
                wow_ph += WOW_INC; if (wow_ph >= 1.0f) wow_ph -= 1.0f;
                flt_ph += FLT_INC;
                if (flt_ph >= 1.0f) { /* the flutter's second sine jumps where its phase wraps */
                    flt_ph -= 1.0f;
                    jump = 1;
                }
                if (tfx.wf_amp != wow_a) { /* Kvlt moved, and the depths of all three with it: a jump too */
                    tfx.wf_amp = wow_a;
                    jump = 1;
                }
                if (--wand_cd <= 0) {
                    wand_cd = (int32_t)((0.18f + 0.38f * frand()) * EN_SR);
                    wand_tgt = frand() * 2.0f - 1.0f;
                    turn = 1;
                }
                if (jump || turn) { /* the line ends early where the wander turns to a new target, and where the sum
                                     * jumps: the next line starts from the jump */
                    wand -= (float)wf_n * wand_d;
                    if (jump) {
                        wf_l = wf_mod(wow_ph - WOW_INC, flt_ph - FLT_INC, wow_a, flt_a, 0) + wand_a * wand;
                        wf_r = wf_mod(wow_ph - WOW_INC, flt_ph - FLT_INC, wow_a, flt_a, 1) + wand_a * (wand * 0.94f);
                    }
                    wf_n = 0;
                }
                if (wf_n == 0) {
                    const float wp = wow_ph + (float)(WF_SEG - 1) * WOW_INC, fp = flt_ph + (float)(WF_SEG - 1) * FLT_INC;
                    const float w_end = wand_tgt + (wand - wand_tgt) * WAND_SEG;
                    wand_d = (w_end - wand) * (1.0f / WF_SEG);
                    wand = w_end;
                    wf_dl = (wf_mod(wp, fp, wow_a, flt_a, 0) + wand_a * w_end - wf_l) * (1.0f / WF_SEG);
                    wf_dr = (wf_mod(wp, fp, wow_a, flt_a, 1) + wand_a * (w_end * 0.94f) - wf_r) * (1.0f / WF_SEG);
                    wf_n = WF_SEG;
                }
                wf_n--;
                wf_l += wf_dl;
                wf_r += wf_dr;
                wf_step(i++, ww, 248.0f + wf_l, 248.0f + azim_d + wf_r, may_overrun);
                ww = (ww + 1u) & WF_M;

                /* a run is 31 samples at most, and a phase is a whole sample short of its wrap at its end: the
                 * rounding of 31 sums is a thousandth of a step of either phase */
                if (wf_n < run) run = wf_n;
                if (wand_cd - 1 < run) run = wand_cd - 1;
                to_wrap = (int32_t)((1.0f - flt_ph) * (1.0f / FLT_INC)) - 1;
                if (to_wrap < run) run = to_wrap;
                to_wrap = (int32_t)((1.0f - wow_ph) * (1.0f / WOW_INC)) - 1;
                if (to_wrap < run) run = to_wrap;
                if (run <= 0)
                    continue;
                wf_n -= run;
                wand_cd -= run;
                for (; run; run--) {
                    wow_ph += WOW_INC;
                    flt_ph += FLT_INC;
                    wf_l += wf_dl;
                    wf_r += wf_dr;
                    wf_step(i++, ww, 248.0f + wf_l, 248.0f + azim_d + wf_r, may_overrun);
                    ww = (ww + 1u) & WF_M;
                }
            }
            tfx.wf_w = ww; tfx.wf_n = wf_n; tfx.wand_cd = wand_cd;
            tfx.wow_ph = wow_ph; tfx.flt_ph = flt_ph; tfx.wf_l = wf_l; tfx.wf_r = wf_r;
            tfx.wf_dl = wf_dl; tfx.wf_dr = wf_dr; tfx.wand = wand; tfx.wand_d = wand_d; tfx.wand_tgt = wand_tgt;
        }

        /* ---- 3. 3-Zone Filthy Magnetic Cassette / 2-Inch Console Bus ---- */
        if (kv_zone == 0)
            continue; /* its loop below has no draw */
        { /* level control, dust crackle, hiss */
            const float hs_l = kv_hs * hiss_gate, hs_r = kv_hs * 0.88f * hiss_gate, hs_mod = 0.072f * k2_val;
            const float gate = hiss_gate;
            const uint32_t thr = gate > 0.02f ? crk_thr : 0u;
            uint32_t ns = nstate;
            float alc_env = tfx.alc_env, crk_l = tfx.crk_l, crk_r = tfx.crk_r, crk_lp = tfx.crk_lp;
            int crk_live = crk_l != 0.0f || crk_r != 0.0f || crk_lp != 0.0f;
            for (i = j; i < e; i++) {
                const float wn1 = wnoise_of(&ns), wn2 = wnoise_of(&ns);
                float l = mixl[i], r = mixr[i], pk, alc_g;

                pk = fm_maxf(fm_fabsf(l), fm_fabsf(r));
                alc_env += (pk - alc_env) * (pk > alc_env ? 0.008f : 0.00028f);
                alc_g = alc_mk / (1.0f + alc_amt * alc_env);
                l *= alc_g; r *= alc_g;

                if (__builtin_expect((ns >> 16) < thr, 0)) {
                    float p = wn1 * (0.40f + 0.60f * fm_fabsf(wn2)) * crk_gain;
                    if ((ns >> 15) & 1u) { crk_l += p; crk_r += p * 0.28f; }
                    else                 { crk_r += p; crk_l += p * 0.28f; }
                    crk_live = 1;
                }
                if (__builtin_expect(crk_live, 0)) { /* between two clicks the crackle rings out to nothing, and adds nothing */
                    crk_lp += 0.16f * ((crk_l + crk_r) * 0.5f - crk_lp);
                    l += (crk_l + crk_lp * 0.35f) * gate;
                    r += (crk_r + crk_lp * 0.35f) * gate;
                    crk_l *= 0.82f; crk_r *= 0.82f;
                }

                mixl[i] = l + wn1 * (hs_l + hs_mod * fm_fabsf(l));
                mixr[i] = r + wn2 * (hs_r + hs_mod * fm_fabsf(r));
            }
            nstate = ns;
            tfx.alc_env = alc_env; tfx.crk_l = crk_l; tfx.crk_r = crk_r; tfx.crk_lp = crk_lp;
        }
        { /* rumble filter, head bump, first low-pass, cold dropouts. The stretch is all hold or all wait */
            const int hold = drops && tfx.drop_hold > 0;
            const float tg_l = hold ? tfx.drop_tgt_l : 1.0f, tg_r = hold ? tfx.drop_tgt_r : 1.0f;
            const float rate = !drops ? 0.005f : hold ? 0.0045f : 0.0022f;
            float hp_l = kv_hp_l, hp_r = kv_hp_r, bump_l = tfx.bump_l, bump_r = tfx.bump_r;
            float lp1_l = kv_lp1_l, lp1_r = kv_lp1_r, env_l = tfx.drop_env_l, env_r = tfx.drop_env_r;
            /* between two dropouts the gains come back to 1 less 0.00001 and stop there, in single precision:
             * from then to the next hold they are left out, which is a change 97 dB down */
            const int back = !hold && env_l + (1.0f - env_l) * rate == env_l && env_r + (1.0f - env_r) * rate == env_r;
            for (i = j; i < e; i++) {
                float l = mixl[i], r = mixr[i];

                hp_l += hp_c * (l - hp_l); l -= hp_l;
                hp_r += hp_c * (r - hp_r); r -= hp_r;
                bump_l += 0.0150f * (l - bump_l); l += bump_l * bump_g;
                bump_r += 0.0150f * (r - bump_r); r += bump_r * bump_g;

                lp1_l += lp_c * (l - lp1_l); l = lp1_l;
                lp1_r += lp_c * (r - lp1_r); r = lp1_r;

                if (__builtin_expect(!back, 0)) {
                    env_l += (tg_l - env_l) * rate;
                    env_r += (tg_r - env_r) * rate;
                    if (drops) {
                        l = l * env_l + bump_l * (1.0f - env_l) * 0.42f;
                        r = r * env_r + bump_r * (1.0f - env_r) * 0.42f;
                    }
                }
                mixl[i] = l; mixr[i] = r;
            }
            kv_hp_l = hp_l; kv_hp_r = hp_r; tfx.bump_l = bump_l; tfx.bump_r = bump_r;
            kv_lp1_l = lp1_l; kv_lp1_r = lp1_r; tfx.drop_env_l = env_l; tfx.drop_env_r = env_r;

            if (!drops) {
                tfx.drop_hold = 0;
            } else if (hold) {
                tfx.drop_hold -= len;
            } else if ((tfx.drop_cd -= len) <= 0) {
                float sev = fm_clampf((kvlt_f - 0.25f) * 1.33f, 0.0f, 1.0f);
                float dip = (0.20f + 0.36f * frand()) * sev;
                tfx.drop_hold = (int32_t)((0.025f + 0.042f * frand()) * EN_SR);
                tfx.drop_cd = (int32_t)((1.75f - 1.10f * kvlt_f) * (0.45f + 1.55f * frand()) * EN_SR);
                if (irand(2)) {
                    tfx.drop_tgt_l = 1.0f - dip;
                    tfx.drop_tgt_r = 1.0f - dip * 0.52f;
                } else {
                    tfx.drop_tgt_r = 1.0f - dip;
                    tfx.drop_tgt_l = 1.0f - dip * 0.52f;
                }
            }
        }
    }

    { /* the last loop of either kind of bus ends in the output */
        const float level = 1.24f * gain;
        uint32_t decim = scope_decim, idx = scope_idx;
        float dc_l = tfx.dc_l, dc_r = tfx.dc_r;
        if (kv_zone == 0) {
            const float bias = 0.05f * hiss_gate, offs = 0.048f * hiss_gate;
            float hp_l = kv_hp_l, hp_r = kv_hp_r, bump_l = tfx.bump_l, bump_r = tfx.bump_r, alc_env = tfx.alc_env;
            for (j = 0; j < n; j++) {
                float l = mixl[j], r = mixr[j], pk, alc_g;
                hp_l += 0.0040f * (l - hp_l); l -= hp_l;
                hp_r += 0.0040f * (r - hp_r); r -= hp_r;
                bump_l += 0.0150f * (l - bump_l); l += bump_l * bump_g;
                bump_r += 0.0150f * (r - bump_r); r += bump_r * bump_g;
                pk = fm_maxf(fm_fabsf(l), fm_fabsf(r));
                alc_env += (pk - alc_env) * (pk > alc_env ? 0.008f : 0.00030f);
                alc_g = alc_mk / (1.0f + alc_amt * alc_env);
                l *= alc_g; r *= alc_g;
                l = (tanh_r(l * 1.44f + bias) - offs) * (1.0f / 1.32f);
                r = (tanh_r(r * 1.44f + bias) - offs) * (1.0f / 1.32f);
                (void)wnoise(); (void)wnoise(); /* no hiss this low on Kvlt: the generator runs on as it does above */
                out_step(out + 2 * j, l, r, level, &dc_l, &dc_r, &decim, &idx);
            }
            kv_hp_l = hp_l; kv_hp_r = hp_r; tfx.bump_l = bump_l; tfx.bump_r = bump_r; tfx.alc_env = alc_env;
        } else {
            if (kv_zone == 2) { /* the nasal band of the top of Kvlt */
                const float c0 = kv_bp_c[0], c1 = kv_bp_c[1], c2 = kv_bp_c[2], bp_g = kv_bp_c[3] * bp_amt;
                float s0l = kv_bp_s0l, s1l = kv_bp_s1l, s0r = kv_bp_s0r, s1r = kv_bp_s1r;
                for (j = 0; j < n; j++) {
                    const float l = mixl[j], r = mixr[j];
                    float v3, v1, v2;
                    v3 = l - s1l; v1 = c0 * s0l + c1 * v3; v2 = s1l + c1 * s0l + c2 * v3;
                    s0l = 2.0f * v1 - s0l; s1l = 2.0f * v2 - s1l;
                    mixl[j] = l + v1 * bp_g;
                    v3 = r - s1r; v1 = c0 * s0r + c1 * v3; v2 = s1r + c1 * s0r + c2 * v3;
                    s0r = 2.0f * v1 - s0r; s1r = 2.0f * v2 - s1r;
                    mixr[j] = r + v1 * bp_g;
                }
                kv_bp_s0l = s0l; kv_bp_s1l = s1l; kv_bp_s0r = s0r; kv_bp_s1r = s1r;
            }
            { /* narrower stereo, hysteresis, the oxide's saturation beside the clean signal */
                const float wide = 1.0f - narrow, hy_g = 0.55f * k2_val, clean = 1.0f - sat_mix;
                /* Parallel magnetic oxide blend: preserves punchy drum transients & intro->verse crest factor! */
                const float sat_g = (0.50f + 0.46f / (1.0f + 0.40f * (kv_dr - 1.0f))) * sat_mix;
                const dirt_t clip = dirt_of(k2_val);
                float hyst_l = tfx.hyst_l, hyst_r = tfx.hyst_r;
                for (j = 0; j < n; j++) {
                    const float l = mixl[j], r = mixr[j];
                    const float ml = l * wide + r * narrow, mr = r * wide + l * narrow;
                    float flux_l, flux_r;

                    hyst_l += 0.28f * (ml - hyst_l);
                    hyst_r += 0.28f * (mr - hyst_r);
                    flux_l = ml * kv_dr + hy_g * (ml - hyst_l) * (0.45f + fm_fabsf(hyst_l));
                    flux_r = mr * kv_dr + hy_g * (mr - hyst_r) * (0.45f + fm_fabsf(hyst_r));

                    mixl[j] = ml * clean + dirt_clip_ram(flux_l, &clip) * sat_g;
                    mixr[j] = mr * clean + dirt_clip_ram(flux_r, &clip) * sat_g;
                }
                tfx.hyst_l = hyst_l; tfx.hyst_r = hyst_r;
            }
            { /* the oxide's own curve, the coarse steps of the top of Kvlt, the last low-pass */
                const float ox_sq = 0.16f * k2_val, ox_dr = 1.05f + 0.24f * k2_val, ox_norm = 0.96f / (1.0f + 0.18f * k2_val);
                const int steps = kv_zone == 2 && k2_raw > 0.20f;
                const float gq = steps ? 0.22f * fm_clampf((k2_raw - 0.20f) * 1.25f, 0.0f, 1.0f) : 0.0f;
                float lp2_l = kv_lp2_l, lp2_r = kv_lp2_r;
                for (j = 0; j < n; j++) {
                    float l = mixl[j], r = mixr[j];

                    l = tanh_r((l + ox_sq * l * l) * ox_dr) * ox_norm;
                    r = tanh_r((r + ox_sq * r * r) * ox_dr) * ox_norm;

                    if (steps) {
                        float ql = (float)(int)(l * 38.0f) * (1.0f / 38.0f);
                        float qr = (float)(int)(r * 38.0f) * (1.0f / 38.0f);
                        l += (ql - l) * gq;
                        r += (qr - r) * gq;
                    }

                    lp2_l += lp2_c * (l - lp2_l);
                    lp2_r += lp2_c * (r - lp2_r);
                    out_step(out + 2 * j, lp2_l, lp2_r, level, &dc_l, &dc_r, &decim, &idx);
                }
                kv_lp2_l = lp2_l; kv_lp2_r = lp2_r;
            }
        }
        scope_decim = decim; scope_idx = (uint8_t)idx;
        tfx.dc_l = dc_l; tfx.dc_r = dc_r;
    }
    rev_hp1 = fm_flush(rev_hp1); rev_hp2 = fm_flush(rev_hp2); rev_in_lp = fm_flush(rev_in_lp); shim_hp = fm_flush(shim_hp);
    kv_hp_l = fm_flush(kv_hp_l); kv_hp_r = fm_flush(kv_hp_r);
    kv_lp1_l = fm_flush(kv_lp1_l); kv_lp1_r = fm_flush(kv_lp1_r);
    kv_lp2_l = fm_flush(kv_lp2_l); kv_lp2_r = fm_flush(kv_lp2_r);
    kv_bp_s0l = fm_flush(kv_bp_s0l); kv_bp_s1l = fm_flush(kv_bp_s1l);
    kv_bp_s0r = fm_flush(kv_bp_s0r); kv_bp_s1r = fm_flush(kv_bp_s1r);
    kv_air_l = fm_flush(kv_air_l); kv_air_r = fm_flush(kv_air_r);
    tfx.wand = fm_flush(tfx.wand);
    tfx.air_lp_l = fm_flush(tfx.air_lp_l); tfx.air_lp_r = fm_flush(tfx.air_lp_r);
    tfx.air_hp_l = fm_flush(tfx.air_hp_l); tfx.air_hp_r = fm_flush(tfx.air_hp_r);
    tfx.air_low_l = fm_flush(tfx.air_low_l); tfx.air_low_r = fm_flush(tfx.air_low_r);
    tfx.for_lp_l = fm_flush(tfx.for_lp_l); tfx.for_lp_r = fm_flush(tfx.for_lp_r);
    tfx.for_hp_l = fm_flush(tfx.for_hp_l); tfx.for_hp_r = fm_flush(tfx.for_hp_r);
    tfx.alc_env = fm_flush(tfx.alc_env);
    tfx.bump_l = fm_flush(tfx.bump_l); tfx.bump_r = fm_flush(tfx.bump_r);
    tfx.hyst_l = fm_flush(tfx.hyst_l); tfx.hyst_r = fm_flush(tfx.hyst_r);
    tfx.dc_l = fm_flush(tfx.dc_l); tfx.dc_r = fm_flush(tfx.dc_r);
    tfx.crk_l = fm_flush(tfx.crk_l); tfx.crk_r = fm_flush(tfx.crk_r); tfx.crk_lp = fm_flush(tfx.crk_lp);
}

static void render_chunk(int32_t *out, uint32_t n, float gain)
{
    uint32_t j;
    for (j = 0; j < n; j++)
        mixl[j] = mixr[j] = rsend[j] = esend[j] = 0.0f;

    /* Each layer as the band that plays it. The bass, the voice and the drums run from RAM, as the master stage
     * does: the layers' code is larger than the flash cache, and a block reads again from the flash the lines of
     * it that it runs (in Cosmic with the six singers 328 lines of 64 bytes a block, 4.7 points of a block on
     * fm1-emu). Those three are what fits beside the master stage; the guitars, the synth and the wind stay in
     * the flash */
    {
        const int was = lay_on(LAY_GTR);
        render_guitars(n);
        lay_on(LAY_SYN);
        render_synth(n);
        lay_on(LAY_BASS);
        EN_FAR(render_bass)(n);
        lay_on(LAY_WIND);
        render_wind(n);
        lay_on(LAY_SHK);
        EN_FAR(render_shriek)(n);
        lay_on(LAY_DRM);
        EN_FAR(render_drums)(n);
        lay_to(was);
    }
    EN_FAR(master_stage)(out, n, gain);
}

static void control(uint32_t n)
{
    int i;
    float t[LAY_N];
    float r_in = fm_minf((float)n / (0.04f * EN_SR), 1.0f);
    float r_out = fm_minf((float)n / (0.18f * EN_SR), 1.0f);

    arr_levels(t);
    if (pas.bars && pas.by_alt) { /* a layer that is the passage's other band's has that band's arrangement */
        float alt[LAY_N];
        alt_levels(alt);
        for (i = 0; i < LAY_N; i++)
            if (pas.by_alt >> i & 1u)
                t[i] = alt[i];
    }

    {
        const float heard[LAY_N] = {arr_gtr, arr_syn, arr_bass, arr_drm, arr_wind, arr_shk};
        float r_gtr_in = (sec == SEC_INTRO && (intro_spec()->flags & IF_GTR_SWELL))
                             ? fm_minf((float)n / (0.85f * EN_SR), 1.0f)
                             : r_in;
        float r_syn_in = (sec == SEC_INTRO && (intro_spec()->flags & IF_SYN_SWELL))
                             ? fm_minf((float)n / (1.10f * EN_SR), 1.0f)
                             : fm_minf((float)n / (0.35f * EN_SR), 1.0f);
        /* A passage's fade is apart from the arrangement: arr_gtr is the guitars' gain into the amp, and would
         * thin them, not fade them. A layer not heard takes its fade at once, so it comes in where the fade
         * is. One the section has just dropped keeps it, and rings out no louder than it was */
        for (i = 0; i < LAY_N; i++) {
            const float f = pas.bars ? pas.fade[i] : 1.0f;
            if (heard[i] < 0.001f)
                lay_fade[i] = f;
            else if (t[i] > 0.0f)
                lay_fade[i] += (f - lay_fade[i]) * (f > lay_fade[i] ? r_in : r_out);
        }
        arr_gtr  += (t[LAY_GTR] - arr_gtr)   * (t[LAY_GTR] > arr_gtr ? r_gtr_in : r_out);
        arr_syn  += (t[LAY_SYN] - arr_syn)   * (t[LAY_SYN] > arr_syn ? r_syn_in : r_out);
        arr_bass += (t[LAY_BASS] - arr_bass) * (t[LAY_BASS] > arr_bass ? r_in : r_out);
        arr_drm  += (t[LAY_DRM] - arr_drm)   * (t[LAY_DRM] > arr_drm  ? r_in : r_out);
        arr_wind += (t[LAY_WIND] - arr_wind) * r_out;
        arr_shk  += (t[LAY_SHK] - arr_shk)   * r_out;
    }

    kick_duck_env *= fm_expf(-(float)n / (0.065f * EN_SR));
    pl_decay += ((en_frozen ? 0.9995f : pl_decay_t) - pl_decay) * 0.002f;
    pl_dd2 = fm_clampf(pl_decay + 0.15f, 0.25f, 0.5f);
    rev_in_gain += ((en_frozen ? 0.0f : 1.0f) - rev_in_gain) * 0.01f;
    for (i = 0; i < EN_NDRUM; i++)
        en_drum_glow[i] *= 0.92f;
}

void en_render(int32_t *out, uint32_t n, uint32_t gain_q12)
{
    const float gain = (float)gain_q12 * (1.0f / 4096.0f) * 1.32f;
    drain();
    if (en_ext && ++ext_age > 100u)
        en_ext = 0;
    while (n) {
        uint32_t k = n > BLK ? BLK : n;
        int timed = en_playing && !en_ext;
        if (timed) {
            if (pulse_left <= 0.0f) {
                clock_pulse();
                pulse_left += step_len * (1.0f / 6.0f);
            }
            if ((float)k > pulse_left)
                k = (uint32_t)pulse_left + 1u;
        }
        if (k > n) k = n;
        if (timed) pulse_left -= (float)k;
        control(k);
        render_chunk(out, k, gain);
        out += 2 * k;
        n -= k;
    }
}
