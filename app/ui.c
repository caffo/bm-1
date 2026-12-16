/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* BM-1 UI: Gothic / Kvlt Dark 240x240 display, hybrid keyboard controls, and screen reader.
 *
 *   keys           a white key moves the band's chord to its degree, a black key held changes its type; hold SEL + key to toggle note in scale
 *   PLAY           start / stop ritual (reverb tails ring out)
 *   REC            FREEZE: infinite cavern reverb drone + locked harmony
 *   EDIT           next song section on next bar; with SEL: new song
 *   SEL            tapped alone: a buildup on next bar, then a breakdown, then the song's next VERSE
 *   HOME..GLO      7 pages: Ritual, Guitars, Synth, Atmos, Drums, Necro, Setup
 *   SELECT         step pages; with HOME held, tempo (55..220 BPM)
 *   ALGORITHM      8 dark modes (Aeolian, Phrygian, Harm min, Locrian, PhrygDom, Dorian, Lydian, Dim)
 *   PRESETS        6 Black Metal subgenres (Raw, Cosmic, Cradle, Gaze, Hellenic, Lover)
 *   OCT- / OCT+    synth octave (-2..+2)
 *   SAVE           save all 6 presets; held 1.5 s: reset active preset to its recipe */
#include "fastmath.h"

enum { V_RITUAL, V_GUITARS, V_SYNTH, V_ATMOS, V_DRUMS, V_NECRO, V_SETUP, NVIEWS };
static const char *const VIEW_NAME[NVIEWS] = {"Ritual", "Guitars", "Synth", "Atmos", "Drums", "Necro", "Setup"};
static const uint8_t VIEW_BTN[NVIEWS] = {B_HOME, B_ENV, B_ARP, B_LFO, B_SEQ, B_FX, B_GLO};

enum { K_LEDS = 100, K_CPU, K_NONE };
static const uint8_t VIEW_KNOB[NVIEWS][4] = {
    {P_TEMPO, P_CHAOS, P_FORM, P_INTENS},
    {P_GUITAR, P_GAIN, P_TREM, P_GVOIC},
    {P_SYNTH, P_SDENS, P_SCOL, P_SOCT},
    {P_BASS, P_BFUZZ, P_WIND, P_SHRIEK},
    {P_DRUMS, P_DSTYLE, P_DFILL, P_CYM},
    {P_KVLT, P_REVERB, P_SIZE, P_ECHO},
    {P_ROOT, P_TUNE, P_MIDI, K_LEDS},
};
static const char *const KNOB_LABEL[NVIEWS][4] = {
    {"Tempo", "Chaos", "Form", "Intens"},
    {"Level", "Gain", "Trem", "Voice"},
    {"Level", "Dens", "Colour", "Octave"},
    {"Bass", "Fuzz", "Wind", "Shriek"},
    {"Level", "Style", "Fills", "Cym"},
    {"Kvlt", "Reverb", "Size", "Echo"},
    {"Root", "Tune", "MIDI", "Lights"},
};

/* Gothic / Kvlt Dark RGB565 palette: pitch black, dark charcoal, weathered bone, crimson blood (ZERO blue!) */
#define K_BG      RGB(10, 10, 10)
#define K_PANEL   RGB(26, 24, 24)
#define K_LINE    RGB(56, 52, 52)
#define K_DIM     RGB(134, 128, 126)
#define K_TEXT    RGB(234, 228, 216)
#define K_BLOOD   RGB(212, 28, 40)
#define K_BLOOD_D RGB(84, 16, 22)
#define K_FROST   RGB(204, 196, 186)
#define K_FROST_D RGB(78, 72, 68)
#define K_BONE    RGB(186, 178, 162)
#define K_BONE_D  RGB(62, 58, 52)
#define K_EMBER   RGB(212, 68, 44)
#define K_EMBER_D RGB(84, 26, 20)
#define K_ACC     K_BLOOD
#define K_LOW     RGB(224, 58, 46)

static struct {
    uint8_t view;
    uint32_t btn, keys, btn_used;
    uint32_t enc_t[NE];
    uint8_t enc_run[NE];
    uint32_t down_t[NB];
    uint32_t turn_t;
    uint8_t help;
    uint8_t reset_done;
    uint8_t dirty;
    uint32_t act_t, saved_t;
    char msg[2][24];
    uint32_t msg_until;
    uint32_t piece_t;                    /* when the preset last changed, */
    uint8_t piece_new;                   /* and that its name still has its SHOWN_MS in the chord's place to show */
    uint8_t centre_is_name, centre_fits; /* what the centre last drew: the name; no wider than the chord's place */
    int8_t touched;
    uint32_t touch_until;
    uint32_t frame;
    uint32_t sig[3];
    uint32_t lit_k, mid_k; /* the keys leds() last lit bright and at the middle level (the simulator's checks) */
} ui;

static uint8_t sp_said;
static struct {
    uint8_t playing;
    uint32_t play_t;
} sp_tp;
static void sp_piece(void);

#define SHOWN_MS 1300u /* how long a message stays at the top, and a new preset's name in the centre */
static void msg_text(const char *a, const char *b, char *t)
{
    uint32_t i, k = 0;
    for (i = 0; i < 23u && a && a[i]; i++)
        t[k++] = a[i];
    if (b && b[0])
        t[k++] = ' ';
    for (i = 0; i < 23u && b && b[i]; i++)
        t[k++] = b[i];
    while (k && t[k - 1] == '.')
        k--;
    t[k] = 0;
}

static void say_as(const char *a, const char *b, uint32_t flags)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + SHOWN_MS;
    if (flags && ann_on()) {
        msg_text(a, b, t);
        ann_say(t, 0, flags);
        sp_said = 1;
    }
}
static void say(const char *a, const char *b) { say_as(a, b, ANN_NOW); }
static void warn(const char *a, const char *b) { say_as(a, b, ANN_NOW | ANN_KEEP); }
void ui_say(const char *a, const char *b) { say(a, b); }

static void itoa_u(uint32_t v, char *b)
{
    char t[12];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void mark_dirty(void) { ui.dirty = 1; }
int ui_dirty(void) { return ui.dirty != 0; }

static int pool_count(uint32_t p)
{
    int n = 0, i;
    for (i = 0; i < 12; i++)
        n += (int)(p >> i & 1u);
    return n;
}
static uint32_t pool_abs(void)
{
    uint32_t p = proj.pool, r = (uint32_t)proj.par[P_ROOT];
    return ((p << r) | (p >> (12u - r))) & 0xFFFu;
}
static const char *mode_name(void)
{
    return proj.pool == EN_MODE_POOL[proj.par[P_MODE]] ? EN_MODE_NAME[proj.par[P_MODE]] : "Custom";
}

/* ----------------------------------------------------------- values --- */
static int knob_get(int k)
{
    if (k < P_NPARAMS)
        return proj.par[k];
    if (k == K_LEDS)
        return proj.leds;
    if (k == K_CPU)
        return (int)plat_cpu_pct();
    return 0;
}
static void knob_range(int k, int *lo, int *hi)
{
    if (k < P_NPARAMS) {
        *lo = en_param_info(k)->lo;
        *hi = en_param_info(k)->hi;
    } else {
        *lo = 0;
        *hi = k == K_LEDS ? 2 : k == K_CPU ? 100 : 0;
    }
}
static void knob_text(int k, char *b)
{
    int v = knob_get(k);
    if (k < P_NPARAMS) {
        en_param_text(k, v, b);
    } else if (k == K_LEDS) {
        const char *n = v == 2 ? "Keys" : v ? "On" : "Off";
        while ((*b++ = *n++))
            ;
    } else if (k == K_CPU) {
        itoa_u((uint32_t)v, b);
        while (*b)
            b++;
        *b++ = '%';
        *b = 0;
    } else {
        b[0] = 0;
    }
}

static void knob_set(int k, int v)
{
    int lo, hi;
    if (k == K_CPU || k == K_NONE)
        return;
    knob_range(k, &lo, &hi);
    v = v < lo ? lo : v > hi ? hi : v;
    if (v == knob_get(k))
        return;
    if (k < P_NPARAMS) {
        proj.par[k] = (int16_t)v;
        en_set(k, v);
    } else if (k == K_LEDS) {
        proj.leds = (uint8_t)v;
    }
    mark_dirty();
}

static uint8_t accel_off;
static int32_t accel(int role, int32_t s, int range)
{
    uint32_t now = plat_ms(), dt = now - ui.enc_t[role], a = (uint32_t)(s < 0 ? -s : s), m;
    ui.enc_t[role] = now;
    if (!a)
        return s;
    if (a > 1)
        dt /= a;
    ui.enc_run[role] = (uint8_t)(dt < 60u ? (ui.enc_run[role] + a > 255u ? 255u : ui.enc_run[role] + a) : a);
    if (range <= 24 || accel_off || ui.enc_run[role] < 4u)
        return s;
    m = dt < 12u ? 8u : dt < 25u ? 5u : dt < 45u ? 3u : 1u;
    if (range < 100 && m > 3u)
        m = 3u;
    return s * (int32_t)m;
}

static void turn(int role, int k, int32_t e)
{
    int lo, hi;
    if (!e || k == K_NONE || k == K_CPU)
        return;
    knob_range(k, &lo, &hi);
    knob_set(k, knob_get(k) + accel(role, e, hi - lo));
}

/* ------------------------------------------------------------- scale --- */
static void toggle_note(int pc)
{
    int rel = (pc - proj.par[P_ROOT] + 12) % 12;
    uint32_t p = proj.pool ^ (1u << rel);
    if (rel == 0) {
        warn("THE ROOT STAYS", "(SETUP)");
        return;
    }
    if (pool_count(p) < 3) {
        warn("3 NOTES", "AT LEAST");
        return;
    }
    proj.pool = (uint16_t)p;
    en_pool(p);
    say(p >> rel & 1u ? "ADDED" : "REMOVED", EN_NOTE_NAME[pc % 12]);
    mark_dirty();
}

static uint32_t ui_nonce;
static uint32_t live_entropy(void)
{
    ui_nonce += 0x9E3779B9u;
    return plat_ms() ^ (ui.frame * 2654435761u) ^ ui_nonce;
}

static void set_mode(int m)
{
    m = (m % EN_NMODES + EN_NMODES) % EN_NMODES;
    proj.par[P_MODE] = (int16_t)m;
    proj.pool = EN_MODE_POOL[m];
    en_mode(m, proj.pool); /* while the song plays it goes on, and its notes move into the mode over eight bars */
    if (!en_playing) {     /* stopped: a new song in the mode, for the next PLAY */
        en_seed(live_entropy());
        en_regrow();
    }
    say("MODE", EN_MODE_NAME[m]);
    mark_dirty();
}

/* does the centre show the preset's name? For SHOWN_MS from the change of preset (a clock that wraps does not
 * bring it back: it is over once it has been seen to be) */
static int piece_named(void)
{
    if (ui.piece_new && plat_ms() - ui.piece_t >= SHOWN_MS)
        ui.piece_new = 0;
    return ui.piece_new;
}

static void set_piece(int i)
{
    project_piece(i);
    project_apply();
    en_seed(live_entropy());
    en_regrow();
    ui.msg_until = 0; /* no message over the preset's name at the top: the centre says the change */
    ui.piece_t = plat_ms();
    ui.piece_new = 1;
    sp_piece();
    mark_dirty();
}

/* ------------------------------------------------------------ buttons --- */
#define HELP_HOLD 900u
static void set_view(int v)
{
    ui.view = (uint8_t)v;
    ui.touched = -1;
}

static void button(int b)
{
    int v;
    for (v = 0; v < NVIEWS; v++)
        if (VIEW_BTN[v] == b) {
            set_view(v);
            return;
        }
    switch (b) {
    case B_EDIT:
        if (ui.btn >> B_SEL & 1u) {
            ui.btn_used |= 1u << B_SEL;
            en_seed(live_entropy());
            en_regrow();
            say("NEW SONG", piece_name(proj.piece));
        } else {
            en_next();
            say("NEXT SECTION", en_playing ? "ON THE BAR" : 0);
        }
        break;
    case B_SEL: /* a tap: nothing else is held, SEL + key, SEL + EDIT and the help card have marked theirs used, and
                   SEL was let go before the hold that opens the card, which a knob turned meanwhile keeps shut */
        if (!ui.btn && !ui.keys && plat_ms() - ui.down_t[B_SEL] < HELP_HOLD && (v = en_detour()) != 0)
            say(EN_SEC_NAME[v], "ON THE BAR");
        break;
    case B_PLAY:
        sp_tp.playing = !en_playing;
        sp_tp.play_t = plat_ms();
        if (en_playing) {
            en_play(0);
            say("SILENCED", 0);
        } else {
            en_seed(live_entropy());
            en_play(1);
            say("UNLEASHED", 0);
        }
        break;
    case B_REC:
        say("FREEZE", en_frozen ? "OFF" : "ON");
        en_freeze(!en_frozen);
        break;
    case B_OCTDN: case B_OCTUP:
        knob_set(P_SOCT, proj.par[P_SOCT] + (b == B_OCTUP ? 1 : -1));
        {
            char t[8];
            en_param_text(P_SOCT, proj.par[P_SOCT], t);
            say("SYNTH OCT", t);
        }
        break;
    case B_SAVE:
        if (project_save() == 0) {
            ui.dirty = 0;
            say("SAVED", 0);
        } else {
            warn("NOT SAVED", "FLASH ERROR");
        }
        break;
    default: break;
    }
}

/* MIDI in: ch 1 notes play as the keys do, each to its note-off; ch 2 notes toggle scale pool; clock syncs grid */
static void midi_in(void)
{
    uint32_t pkt;
    while (plat_midi_in(&pkt, 0)) {
        uint32_t st = (pkt >> 8) & 0xFFu, n = (pkt >> 16) & 0x7Fu, v = pkt >> 24;
        if (st == 0xF8u || st == 0xFAu || st == 0xFBu || st == 0xFCu)
            en_clock(st == 0xF8u ? EN_CLK_TICK : st == 0xFAu ? EN_CLK_START : st == 0xFBu ? EN_CLK_CONTINUE : EN_CLK_STOP);
        else if ((st == 0x90u || st == 0x80u) && n) /* no key plays note 0, and let go it is every key let go */
            en_key((int)n, st == 0x90u && v); /* a note-on with velocity 0 is a note-off */
        else if (st == 0xB0u && (n == 123u || n == 120u))
            en_key(0, 0); /* all notes off, all sound off: the note-off that never came, or the note would sound for good */
        else if (st == 0x91u && v)
            toggle_note((int)(n % 12u));
    }
}

#define RESET_HOLD 1500u
static void help_tick(uint32_t btn, uint32_t keys)
{
    uint32_t now = plat_ms();
    int i;
    if (ui.help) {
        uint32_t m = 1u << (ui.help - 1);
        if (btn != m || keys || (int32_t)(ui.turn_t - ui.down_t[ui.help - 1]) > 0)
            ui.help = 0;
        return;
    }
    if (!btn || (btn & (btn - 1u)) || keys)
        return;
    for (i = 0; i < NB; i++)
        if (btn == 1u << i && i != B_PLAY && !(ui.btn_used & btn) && now - ui.down_t[i] >= HELP_HOLD &&
            (int32_t)(ui.turn_t - ui.down_t[i]) <= 0) {
            ui.help = (uint8_t)(i + 1);
            ui.btn_used |= btn;
        }
}

static void input(void)
{
    uint32_t btn = plat_buttons(), keys = plat_keys(), ch, i;
    int32_t e;
    ch = btn ^ ui.btn;
    ui.btn = btn;
    for (i = 0; i < NB; i++) {
        uint32_t m = 1u << i;
        if (!(ch & m))
            continue;
        if (btn & m) {
            ui.btn_used &= ~m;
            ui.down_t[i] = plat_ms();
            if (i == B_SAVE)
                ui.reset_done = 0;
            if (i == B_PLAY)
                button((int)i);
        } else if (!(ui.btn_used & m) && i != B_PLAY) {
            button((int)i);
        }
    }
    if ((btn >> B_SEL & 1u) && (btn & ~(1u << B_SEL))) /* another button with SEL held: SEL let go is no tap */
        ui.btn_used |= 1u << B_SEL;
    ch = keys ^ ui.keys;
    ui.keys = keys;
    for (i = 0; i < NKEYS; i++)
        if (ch >> i & 1u) {
            const int note = 53 + (int)i;   /* key 0 is F3 */
            if (!(keys >> i & 1u)) {        /* let go (a key that edited the scale holds no chord) */
                en_key(note, 0);
            } else if (btn >> B_SEL & 1u) { /* SEL + key: edit scale pool */
                ui.btn_used |= 1u << B_SEL;
                toggle_note(note % 12);
            } else {                        /* a white key alone moves the band's chord to its degree */
                en_key(note, 1);
            }
        }
    if (btn || keys || ch)
        ui.act_t = plat_ms();
    midi_in();
    if ((e = plat_enc(EN_SELECT)) != 0) {
        if (btn >> B_HOME & 1u) {
            turn(EN_SELECT, P_TEMPO, e);
            ui.btn_used |= 1u << B_HOME;
            if (ui.view == V_RITUAL) {
                ui.touched = 0;
                ui.touch_until = plat_ms() + 1200u;
            } else {
                char t[8];
                itoa_u((uint32_t)proj.par[P_TEMPO], t);
                say("TEMPO", t);
            }
        } else {
            int v = (int)ui.view + (e > 0 ? 1 : -1);
            if (v >= 0 && v < NVIEWS)
                set_view(v);
        }
        ui.turn_t = plat_ms();
    }
    if ((e = plat_enc(EN_ALGO)) != 0) {
        set_mode(proj.par[P_MODE] + (e > 0 ? 1 : -1));
        ui.turn_t = plat_ms();
    }
    if ((e = plat_enc(EN_PRESET)) != 0) {
        set_piece(proj.piece + (e > 0 ? 1 : -1));
        ui.turn_t = plat_ms();
    }
    if ((btn >> B_SAVE & 1u) && !ui.reset_done && plat_ms() - ui.down_t[B_SAVE] > RESET_HOLD) {
        ui.reset_done = 1;
        ui.btn_used |= 1u << B_SAVE;
        ui.help = 0;
        project_piece_reset();
        project_apply();
        en_seed(live_entropy());
        en_regrow();
        say("RESET", piece_name(proj.piece));
        mark_dirty();
    }
    for (i = 0; i < 4; i++)
        if ((e = plat_enc(EN_K1 + (int)i)) != 0) {
            turn(EN_K1 + (int)i, VIEW_KNOB[ui.view][i], e);
            ui.touched = (int8_t)i;
            ui.touch_until = plat_ms() + 1200u;
            ui.act_t = ui.turn_t = plat_ms();
        }
    help_tick(btn, keys);
}

/* --------------------------------------------------- Gothic 240x240 UI --- */
#define HDR_H 28
#define MAIN_Y 28
#define MAIN_H 144
#define KNB_Y 172
#define KNB_H 68

static uint32_t hash(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

static void cv_round(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t c)
{
    static const uint8_t IN[7][6] = {{0}, {1}, {1, 0}, {2, 1, 0}, {2, 1, 0, 0}, {3, 2, 1, 0, 0}, {4, 2, 1, 1, 0, 0}};
    int32_t j;
    if (r > 6)
        r = 6;
    if (r > h / 2)
        r = h / 2;
    cv_rect(x, y + r, w, h - 2 * r, c);
    for (j = 0; j < r; j++) {
        int32_t d = IN[r][j];
        cv_rect(x + d, y + j, w - 2 * d, 1, c);
        cv_rect(x + d, y + h - 1 - j, w - 2 * d, 1, c);
    }
}

static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    static const uint8_t HW[7][7] = {{0}, {1, 0}, {2, 1, 0}, {3, 2, 2, 0}, {4, 4, 3, 2, 0}, {5, 5, 4, 4, 3, 0},
                                     {6, 6, 5, 5, 4, 3, 0}};
    int32_t j;
    if (r <= 0) {
        cv_rect(cx, cy, 1, 1, c);
        return;
    }
    if (r > 6)
        r = 6;
    for (j = -r + 1; j < r; j++) {
        int32_t w = HW[r][j < 0 ? -j : j];
        cv_rect(cx - w, cy + j, 2 * w + 1, 1, c);
    }
}

static void text_c(int32_t cx, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text(cx - text_w(f, s) / 2, y, f, s, c);
}

static void px_blend(int32_t x, int32_t y, uint16_t c, uint32_t a)
{
    uint16_t *q;
    uint32_t bg;
    y += cv_oy;
    if ((uint32_t)x >= cv_w || y < cv_y0 || y >= cv_y1 || !a)
        return;
    q = &cv_px[(uint32_t)y * cv_w + (uint32_t)x];
    if (a >= 16u) {
        *q = swap16(c);
        return;
    }
    bg = swap16(*q);
    *q = swap16((uint32_t)(((((c >> 11) * a + (bg >> 11) * (16u - a)) >> 4) << 11) |
                           (((((c >> 5) & 63u) * a + ((bg >> 5) & 63u) * (16u - a)) >> 4) << 5) |
                           (((c & 31u) * a + (bg & 31u) * (16u - a)) >> 4)));
}

static void disc(float cx, float cy, float r, uint16_t c)
{
    int32_t x0 = (int32_t)fm_floorf(cx - r - 1.0f), x1 = (int32_t)(cx + r + 1.0f);
    int32_t y0 = (int32_t)fm_floorf(cy - r - 1.0f), y1 = (int32_t)(cy + r + 1.0f), x, y;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = fm_sqrtf(dx * dx + dy * dy);
            px_blend(x, y, c, (uint32_t)(fm_clampf(r - d + 0.5f, 0.0f, 1.0f) * 16.0f + 0.5f));
        }
}

static float turns(float y, float x)
{
    float ax = fm_fabsf(x), ay = fm_fabsf(y), a = ax < ay ? ax / (ay + 1e-9f) : ay / (ax + 1e-9f), s = a * a, r;
    r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax)
        r = 1.57079637f - r;
    if (x < 0.0f)
        r = FM_PI - r;
    if (y < 0.0f)
        r = FM_TWO_PI - r;
    return r * (1.0f / FM_TWO_PI);
}

static void arc(int32_t cx, int32_t cy, int32_t r, float v, uint16_t track, uint16_t fill, uint16_t bg, int bipolar)
{
    const float th = 3.4f, a0 = 0.375f, sweep = 0.75f;
    float ro = (float)r, ri = ro - th, rm = ro - th * 0.5f, fx = (float)cx + 0.5f, fy = (float)cy + 0.5f, lo, hi;
    int32_t x, y;
    v = fm_clampf(v, 0.0f, 1.0f);
    lo = bipolar ? (v < 0.5f ? v : 0.5f) : 0.0f;
    hi = bipolar ? (v < 0.5f ? 0.5f : v) : v;
    for (y = -r - 1; y <= r + 1; y++)
        for (x = -r - 1; x <= r + 1; x++) {
            float dx = (float)x, dy = (float)y, d = fm_sqrtf(dx * dx + dy * dy), t, a;
            a = fm_clampf(ro + 0.5f - d, 0.0f, 1.0f) * fm_clampf(d - ri + 0.5f, 0.0f, 1.0f);
            if (a <= 0.0f)
                continue;
            t = turns(dy, dx) - a0;
            if (t < 0.0f)
                t += 1.0f;
            t /= sweep;
            if (t > 1.0f)
                continue;
            px_blend(cx + x, cy + y, (t >= lo && t <= hi) ? fill : track, (uint32_t)(a * 16.0f + 0.5f));
        }
    {
        float e0 = a0 * FM_TWO_PI, e1 = (a0 + sweep) * FM_TWO_PI, ev = (a0 + sweep * v) * FM_TWO_PI;
        float el = (a0 + sweep * lo) * FM_TWO_PI;
        disc(fx + fm_cosf(e0) * rm - 0.5f, fy + fm_sinf(e0) * rm - 0.5f, th * 0.5f, lo <= 0.0f && hi > 0.0f ? fill : track);
        disc(fx + fm_cosf(e1) * rm - 0.5f, fy + fm_sinf(e1) * rm - 0.5f, th * 0.5f, hi >= 1.0f ? fill : track);
        if (hi > lo)
            disc(fx + fm_cosf(el) * rm - 0.5f, fy + fm_sinf(el) * rm - 0.5f, th * 0.5f, fill);
        disc(fx + fm_cosf(ev) * rm - 0.5f, fy + fm_sinf(ev) * rm - 0.5f, th * 0.5f + 1.3f, bg);
        disc(fx + fm_cosf(ev) * rm - 0.5f, fy + fm_sinf(ev) * rm - 0.5f, th * 0.5f + 0.6f, fill);
    }
}

static void caps(char *d, const char *s, int n)
{
    int i;
    for (i = 0; i < n - 1 && s[i]; i++)
        d[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
    d[i] = 0;
}

/* A word as the screen draws it: in capitals, every one, a note's name too (nothing on the screen is in
 * lowercase). The chord has chord_drawn(). What the screen reader says does not come through here */
static const char *as_drawn(const char *s, char *t, int n)
{
    caps(t, s, n);
    return t;
}

#ifdef PLAT_HOST
static int8_t batt_host = -2;
static int batt(void) { return batt_host > -2 ? batt_host : plat_battery(); }
#else
#define batt() plat_battery()
#endif
#define BATT_W 20
static void draw_batt(int32_t x, int b)
{
    static const int8_t BOLT[7][2] = {{10, 2}, {9, 2}, {8, 2}, {7, 5}, {9, 2}, {8, 2}, {7, 2}};
    uint16_t c = b <= 1 ? K_LOW : K_DIM;
    int i;
    cv_round(x, 9, 18, 10, 2, c);
    cv_rect(x + 1, 10, 16, 8, K_BG);
    cv_rect(x + 18, 12, 2, 4, c);
    if (b == 4) {
        for (i = 0; i < 7; i++)
            cv_rect(x + BOLT[i][0], 10 + i, BOLT[i][1], 1, K_TEXT);
        return;
    }
    for (i = 0; i < b && i < 3; i++)
        cv_rect(x + 2 + i * 5, 11, 4, 6, b <= 1 ? K_LOW : K_BLOOD);
}
static const char *batt_words(int b)
{
    static const char *const W[5] = {"Battery low", "Battery one third", "Battery two thirds", "Battery full",
                                     "On USB power"};
    return b >= 0 && b <= 4 ? W[b] : 0;
}

static void draw_header(void)
{
    char t[24];
    int msg = plat_ms() < ui.msg_until;
    uint32_t h = hash(hash(hash(2166136261u, proj.piece | (uint32_t)proj.par[P_ROOT] << 8 | (uint32_t)proj.pool << 12),
                           en_playing | ui.dirty << 4 | (uint32_t)msg << 5 | (uint32_t)en_ext << 6 | (uint32_t)proj.par[P_MODE] << 8),
                      (uint32_t)proj.par[P_TEMPO] | (ui.view == V_SETUP ? plat_cpu_pct() << 8 : 0u) |
                      (uint32_t)(batt() + 1) << 24);
    if (msg)
        h = hash(hash(h, (uint32_t)ui.msg[0][0] << 8 | ui.msg[0][1]), ui.msg_until);
    if (en_playing)
        h = hash(h, (en_bars / 4u) & 1u);
    if (h == ui.sig[0])
        return;
    ui.sig[0] = h;
    cv_begin(240, HDR_H, K_BG);
    cv_rect(0, HDR_H - 1, 240, 1, K_LINE);
    if (msg) {
        int32_t x = cv_text(10, 6, &FONT_B, ui.msg[0], K_TEXT);
        cv_text(x + 8, 6, &FONT_B, as_drawn(ui.msg[1], t, sizeof t), K_BLOOD);
    } else {
        int32_t x = 232, w;
        if (batt() >= 0) {
            x -= BATT_W;
            draw_batt(x, batt());
            x -= 6;
        }
        if (ui.dirty) {
            cv_round(x - 5, 12, 5, 5, 2, K_BLOOD);
            x -= 11;
        }
        if (en_ext) {
            t[0] = 'E';
            t[1] = 'X';
            t[2] = 'T';
            t[3] = 0;
        } else {
            itoa_u((uint32_t)proj.par[P_TEMPO], t);
        }
        if (ui.view == V_SETUP) {
            char c[12] = "CPU ";
            itoa_u(plat_cpu_pct(), c + 4);
            x -= text_w(&FONT_XS, c);
            cv_text(x, 8, &FONT_XS, c, K_DIM);
            x -= 8;
        }
        x -= text_w(&FONT_S, t);
        cv_text(x, 6, &FONT_S, t, en_playing ? K_TEXT : K_DIM);
        x -= 15;
        if (en_playing) {
            int on = ((en_bars / 4u) & 1u) == 0u;
            cv_disc(x + 4, 13, on ? 4 : 3, on ? K_BLOOD : K_BLOOD_D);
        } else {
            int32_t j;
            for (j = 0; j < 5; j++)
                cv_rect(x + 2 + j, 9 + j, 1, 11 - 2 * j, K_DIM);
        }
        {
            const char *name = as_drawn(piece_name(proj.piece), t, sizeof t);
            w = text_w(&FONT_B, name) + 12;
            cv_round(4, 4, w, 19, 3, K_BLOOD);
            cv_text(10, 6, &FONT_B, name, K_TEXT);
        }
        w += 9;
        if (w + text_w(&FONT_XS, as_drawn(EN_NOTE_NAME[proj.par[P_ROOT]], t, sizeof t)) + 4 <= x) {
            w = cv_text(w, 8, &FONT_XS, t, K_TEXT);
            as_drawn(mode_name(), t, sizeof t);
            if (w + 3 + text_w(&FONT_XS, t) + 4 <= x)
                cv_text(w + 3, 8, &FONT_XS, t, K_DIM);
        }
    }
    cv_blit(0, 0);
}

#define CX 120
#define CY 74

static void polar(int32_t cx, int32_t cy, float r, int i, int n, int32_t *x, int32_t *y)
{
    float a = (float)i * (FM_TWO_PI / (float)n);
    float sx = fm_sinf(a) * r, sy = fm_cosf(a) * r;
    *x = cx + (int32_t)(sx + (sx < 0.0f ? -0.5f : 0.5f));
    *y = cy - (int32_t)(sy + (sy < 0.0f ? -0.5f : 0.5f));
}

static const char *chord_now(char *nm)
{
    int pcs[EN_NSYN + 1], k;
    pcs[0] = en_chord_root;
    for (k = 0; k < EN_NSYN; k++)
        pcs[k + 1] = en_chord[k] % 12;
    return en_chord_name(pcs, EN_NSYN + 1, nm);
}

/* The chord as the screen draws it, in capitals. A major seventh's M is MAJ there: a minor chord's m is M in
 * capitals, and Cm7 and CM7 would be one name */
static const char *chord_drawn(char *t, int n)
{
    char nm[16];
    const char *s = chord_now(nm);
    int k = 0;
    for (; *s && k < n - 3; s++) {
        if (*s == 'M') {
            t[k++] = 'M';
            t[k++] = 'A';
            t[k++] = 'J';
        } else {
            t[k++] = (char)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
        }
    }
    t[k] = 0;
    return t;
}

static uint16_t sec_color(int s)
{
    if (s == SEC_BLAST || s == SEC_CHORUS || s == SEC_BREAKDOWN)
        return K_BLOOD;
    if (s == SEC_BREAK || s == SEC_BRIDGE || s == SEC_BUILDUP)
        return K_EMBER;
    if (s == SEC_DRIFT || s == SEC_INTRO || s == SEC_OUTRO)
        return K_FROST;
    return K_BONE;
}

/* Organic crimson blood drips (or frozen icicles) trickling from the top edge */
static void draw_blood_drips(int frozen)
{
    static const struct {
        int16_t x;
        uint8_t len, w, drop;
    } DRIPS[] = {
        {10, 9, 2, 0},   {19, 16, 2, 1},  {27, 6, 1, 0},   {36, 12, 2, 0},
        {49, 7, 1, 0},   {59, 15, 2, 1},  {70, 5, 1, 0},   {79, 10, 2, 0},
        {161, 13, 2, 1}, {171, 6, 1, 0},  {179, 10, 2, 0}, {235, 9, 2, 0},
    };
    uint16_t hi = frozen ? K_FROST : K_BLOOD;
    uint16_t lo = frozen ? K_FROST_D : K_BLOOD_D;
    uint32_t i;

    cv_rect(0, 0, 240, 1, lo);
    for (i = 0; i < sizeof(DRIPS) / sizeof(DRIPS[0]); i++) {
        int32_t x = DRIPS[i].x, len = DRIPS[i].len;
        if (DRIPS[i].w >= 2u) {
            cv_rect(x - 1, 0, 4, 1, lo);
            cv_rect(x, 1, 2, len - 1, lo);
            if (len > 4)
                cv_rect(x, 2, 1, len - 3, hi);
            cv_rect(x, len - 2, 2, 2, hi);
            cv_pset(x, len, lo);
            if (DRIPS[i].drop)
                cv_rect(x, len + 3, 1, 2, hi);
        } else {
            cv_rect(x - 1, 0, 3, 1, lo);
            cv_rect(x, 1, 1, len - 1, lo);
            cv_pset(x, len - 1, hi);
        }
    }
}

/* Inverted (downward-pointing) 5-pointed pentagram inside the scale ring */
static void draw_pentagram(int32_t cx, int32_t cy, float r, uint16_t c)
{
    static const uint8_t ORD[6] = {0, 2, 4, 1, 3, 0};
    int32_t vx[5], vy[5];
    int i;
    for (i = 0; i < 5; i++) {
        float a = FM_PI + (float)i * (FM_TWO_PI * 0.2f);
        float sx = fm_sinf(a) * r, sy = fm_cosf(a) * r;
        vx[i] = cx + (int32_t)(sx + (sx < 0.0f ? -0.5f : 0.5f));
        vy[i] = cy - (int32_t)(sy + (sy < 0.0f ? -0.5f : 0.5f));
    }
    for (i = 0; i < 5; i++)
        cv_line(vx[ORD[i]], vy[ORD[i]], vx[ORD[i + 1]], vy[ORD[i + 1]], c);
}

/* Stark Gothic inverted cross flanking the center band */
static void draw_inv_cross(int32_t cx, int32_t cy, int pulse, int frozen)
{
    uint16_t main_c = frozen ? K_FROST : pulse ? K_BLOOD : K_BLOOD_D;
    uint16_t rim_c = frozen ? K_FROST_D : pulse ? K_BLOOD_D : K_DIM;
    uint16_t drop_c = frozen ? K_FROST : K_BLOOD;

    /* Gothic serif collars, tips, and forged junction bevels */
    cv_rect(cx - 1, cy - 18, 2, 1, rim_c);
    cv_rect(cx - 2, cy - 15, 4, 1, rim_c);
    cv_rect(cx - 2, cy + 14, 4, 1, rim_c);
    cv_rect(cx - 1, cy + 17, 2, 1, rim_c);
    cv_rect(cx - 10, cy + 5, 1, 4, rim_c);
    cv_rect(cx + 9, cy + 5, 1, 4, rim_c);
    cv_pset(cx - 9, cy + 5, rim_c);
    cv_pset(cx - 9, cy + 8, rim_c);
    cv_pset(cx + 8, cy + 5, rim_c);
    cv_pset(cx + 8, cy + 8, rim_c);
    cv_pset(cx - 2, cy + 5, rim_c);
    cv_pset(cx + 1, cy + 5, rim_c);
    cv_pset(cx - 2, cy + 8, rim_c);
    cv_pset(cx + 1, cy + 8, rim_c);

    /* Vertical shaft (34 px tall) & lower-third crossbar (18 px wide at cy + 6..7) */
    cv_rect(cx - 1, cy - 17, 2, 34, main_c);
    cv_rect(cx - 9, cy + 6, 18, 2, main_c);

    /* Small blood drop beneath the inverted tip */
    cv_pset(cx, cy + 19, drop_c);
    cv_rect(cx - 1, cy + 20, 2, 2, drop_c);
}

#define CHORD_W 76 /* the chord's place in the centre, in pixels, */
#define NAME_W 150 /* and what a preset's name may take: the room between the two crosses */
/* Clean Gothic centre: large current chord (or the preset's name, just after a change of preset), active section
 * badge, occult sigils, and scale & beat ring */
static void draw_center(void)
{
    uint32_t abs_pool = pool_abs(), chord = 0;
    int i;
    int beat = (int)((en_drum_step >> 2) & 3u);
    int pulse = en_playing && (en_section == SEC_BLAST || beat == 0);
    char nm[16];
    const char *sn = EN_SEC_NAME[en_section < EN_NSECTIONS ? en_section : 0];
    uint16_t sc = en_frozen ? K_FROST : sec_color(en_section);
    uint16_t pent_c = en_frozen ? K_FROST_D : pulse ? K_BLOOD : K_BLOOD_D;

    for (i = 0; i < EN_NSYN; i++)
        chord |= 1u << (en_chord[i] % 12u);

    /* Organic crimson blood drips (or frozen icicles) under the header rule */
    draw_blood_drips(en_frozen);

    /* Flanking Gothic inverted crosses */
    draw_inv_cross(28, CY, pulse, en_frozen);
    draw_inv_cross(212, CY, pulse, en_frozen);

    /* Inverted pentagram inside the 12-note scale ring */
    draw_pentagram(CX, CY, 38.0f, pent_c);

    /* Discreet 12-note scale ring (radius 44) */
    for (i = 0; i < 12; i++) {
        int32_t x, y;
        int in = (int)(abs_pool >> i & 1u), ch = (int)(chord >> i & 1u);
        polar(CX, CY, 44.0f, i, 12, &x, &y);
        if (i == proj.par[P_ROOT])
            cv_disc(x, y, 5, K_TEXT);
        if (ch)
            cv_disc(x, y, 4, en_frozen ? K_FROST : K_BLOOD);
        else if (in)
            cv_disc(x, y, 2, K_DIM);
        else
            cv_rect(x, y, 2, 2, K_LINE);
    }

    /* Subtle 4-beat tempo dots at the bottom of the ring */
    for (i = 0; i < 4; i++) {
        int32_t bx = CX - 18 + i * 12;
        int on = en_playing && (i == beat);
        cv_disc(bx, 134, on ? 3 : 2, on ? K_BLOOD : K_LINE);
    }

    /* Section pill above the chord, cleanly centered inside/top */
    {
        int32_t sw = text_w(&FONT_XS, sn) + 12;
        cv_round(CX - sw / 2, 7, sw, 15, 3, K_PANEL);
        cv_text(CX - text_w(&FONT_XS, sn) / 2, 8, &FONT_XS, sn, sc);
    }

    /* Thin section progress bar on top right (or FROZEN / KEY badge) */
    if (en_frozen) {
        cv_text(230 - text_w(&FONT_XS, "FROZEN"), 8, &FONT_XS, "FROZEN", K_FROST);
    } else if (en_live_pc < 12u) {
        char pl[12] = "KEY ";
        caps(pl + 4, EN_NOTE_NAME[en_live_pc], sizeof pl - 4);
        cv_text(230 - text_w(&FONT_XS, pl), 8, &FONT_XS, pl, K_BLOOD);
    } else {
        int32_t pw = 34, fill = (int32_t)(en_sec_prog * (float)pw + 0.5f);
        cv_round(230 - pw, 12, pw, 5, 2, K_LINE);
        if (fill > 0)
            cv_round(230 - pw, 12, fill < 4 ? 4 : fill, 5, 2, sc);
    }

    /* Big, unmistakable current chord dead centre over an obsidian backing pill; for 1.3 s after a change of
     * preset, the preset's name in its place, in the largest of the chord's three sizes it fits in */
    {
        /* Barlow's capitals sit under the middle of their line, by 2, 1 and 0 px in L, M and B; Dosage's
         * (gen_dosage.py, an L line of 45 px) sit in the middle */
        const int32_t barlow = FONT_L.h == 32;
        const felucca_font_t *cf;
        const char *shown;
        int32_t ty, tw, pw, ph;
        ui.centre_is_name = (uint8_t)piece_named();
        int size = 0; /* 0 L, 1 M, 2 B */
        if (ui.centre_is_name) {
            /* Every preset's name in one size, and it may pass the chord's place: the largest of the chord's
             * three sizes in which the widest of the names fits between the two crosses */
            static const felucca_font_t *const SIZE[2] = {&FONT_L, &FONT_M};
            for (size = 0; size < 2; size++) {
                int32_t widest = 0, w;
                for (i = 0; i < NPIECES; i++)
                    if ((w = text_w(SIZE[size], as_drawn(piece_name(i), nm, sizeof nm))) > widest)
                        widest = w;
                if (widest <= NAME_W)
                    break;
            }
            shown = as_drawn(piece_name(proj.piece), nm, sizeof nm);
        } else {
            shown = chord_drawn(nm, sizeof nm);
            size = text_w(&FONT_L, shown) <= CHORD_W ? 0 : text_w(&FONT_M, shown) <= CHORD_W ? 1 : 2;
        }
        cf = size == 0 ? &FONT_L : size == 1 ? &FONT_M : &FONT_B;
        ty = CY - (int32_t)cf->h / 2 + (2 - size) * barlow;
        tw = text_w(cf, shown);
        ui.centre_fits = tw <= (ui.centre_is_name ? NAME_W : CHORD_W);
        pw = tw + 10;
        ph = (int32_t)cf->h - 4;
        if (ph < 16)
            ph = 16;
        cv_round(CX - pw / 2, ty + 2, pw, ph, 4, K_BG);
        text_c(CX, ty, cf, shown, en_frozen ? K_FROST : K_TEXT);
    }
}

#define HELP_LINES 6
static const char *const BTN_LABEL[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                          "PLAY", "REC", "OCT-", "OCT+"};
static int help_lines(int b, const char *l[HELP_LINES])
{
    int n = 0;
#define L(t) (l[n++] = (t))
    switch (b) {
    case B_HOME: L("RITUAL"); L("TEMPO, CHAOS, FORM, INTENS"); L("+ SELECT: TEMPO"); break;
    case B_ENV:  L("DUAL GUITARS"); L("LEVEL, GAIN, TREM, VOICING"); break;
    case B_ARP:  L("DARK SYNTH"); L("LEVEL, DENS, COLOUR, OCT"); break;
    case B_LFO:  L("ATMOS & BASS"); L("BASS, FUZZ, WIND, SHRIEK"); break;
    case B_SEQ:  L("BM DRUMS"); L("LEVEL, STYLE, FILLS, CYM"); break;
    case B_FX:   L("NECRO & SPACE"); L("KVLT, REVERB, SIZE, ECHO"); break;
    case B_GLO:  L("SETUP"); L("ROOT, TUNE, MIDI, LIGHTS"); break;
    case B_SEL:  L("TAP: BUILDUP, THEN BREAKDOWN"); L("+ KEY: ADD/REMOVE SCALE NOTE"); L("WHITE KEY: SETS BAND'S CHORD"); L("DEGREE I TO VII FROM LEFT"); L("BLACK KEY: CHANGES ITS TYPE"); L("A# AT LEFT: SONG'S CHORDS"); break;
    case B_EDIT: L("NEXT SECTION,"); L("ON THE NEXT BAR"); L("WITH SEL: NEW SONG"); break;
    case B_REC:  L("FREEZE: LOCK HARMONY"); L(" AND INFINITE CAVERN DRONE"); L("AGAIN: THAW"); break;
    case B_OCTDN: L("SYNTH OCTAVE DOWN"); break;
    case B_OCTUP: L("SYNTH OCTAVE UP"); break;
    case B_SAVE: L("SAVES ALL 6 STYLES"); L("HOLD 1.5 S: RESET STYLE"); L(" BACK TO ITS RECIPE"); break;
    default: break;
    }
#undef L
    return n;
}

static void draw_help(void)
{
    const char *l[HELP_LINES];
    int n = help_lines(ui.help - 1, l), k;
    cv_round(14, 14, 212, 122, 4, K_PANEL);
    cv_round(14, 14, 212, 26, 4, K_BLOOD);
    cv_rect(14, 34, 212, 6, K_BLOOD);
    text_c(120, 18, &FONT_B, BTN_LABEL[ui.help - 1], K_TEXT);
    for (k = 0; k < n; k++)
        text_c(120, 54 + k * (n > 5 ? 14 : n > 4 ? 16 : 20), &FONT_S, l[k] + (l[k][0] == ' '), K_TEXT); /* more lines fit the panel closer */
}

static void draw_main(void)
{
    uint32_t h = hash(2166136261u, pool_abs() | (uint32_t)proj.par[P_ROOT] << 12 | (uint32_t)en_frozen << 16 |
                                   (uint32_t)en_playing << 17 | (uint32_t)en_section << 18 | (uint32_t)en_live_pc << 24),
             i;
    if (ui.frame % 3u)
        return;
    if (ui.help) {
        h = hash(0x48454C50u, ui.help);
        if (h != ui.sig[1]) {
            ui.sig[1] = h;
            cv_begin(240, MAIN_H, K_BG);
            draw_help();
            cv_blit(0, MAIN_Y);
        }
        return;
    }
    for (i = 0; i < EN_NSYN; i++)
        h = hash(h, en_chord[i]);
    h = hash(h, (uint32_t)(en_sec_prog * 34.0f) | ((uint32_t)(en_drum_step >> 2) << 8));
    h = hash(h, proj.piece | (uint32_t)piece_named() << 8);
    if (h == ui.sig[1])
        return;
    ui.sig[1] = h;

    cv_begin(240, MAIN_H, K_BG);
    draw_center();
    cv_blit(0, MAIN_Y);
}

static void draw_knobs(void)
{
    uint32_t h = hash(2166136261u, ui.view | (uint32_t)ui.touched << 8), i;
    int now_touch = plat_ms() < ui.touch_until;
    for (i = 0; i < 4; i++)
        h = hash(h, (uint32_t)knob_get(VIEW_KNOB[ui.view][i]));
    h = hash(h, (uint32_t)now_touch);
    if (h == ui.sig[2])
        return;
    ui.sig[2] = h;
    cv_begin(240, KNB_H, K_BG);
    {
        char t[12];
        int k;
        int32_t xd = 237 - NVIEWS * 6, xt;
        caps(t, VIEW_NAME[ui.view], sizeof t);
        xt = xd - 5 - text_w(&FONT_XS, t);
        cv_rect(4, 5, xt - 9, 1, K_LINE);
        cv_text(xt, -1, &FONT_XS, t, K_BLOOD);
        for (k = 0; k < NVIEWS; k++)
            cv_round(xd + k * 6, 3, 4, 4, 2, k == ui.view ? K_BLOOD : K_LINE);
    }
    for (i = 0; i < 4; i++) {
        int k = VIEW_KNOB[ui.view][i], lo, hi, v, hot = now_touch && ui.touched == (int)i;
        int32_t x = (int32_t)i * 60, cx = x + 30;
        char t[16];
        uint16_t bg = hot ? K_PANEL : K_BG, fill = hot ? K_BLOOD : K_BONE;
        if (k == K_NONE)
            continue;
        if (i)
            cv_rect(x, 16, 1, 46, K_LINE);
        if (hot)
            cv_round(x + 3, 11, 54, 57, 4, K_PANEL);
        knob_range(k, &lo, &hi);
        v = knob_get(k);
        caps(t, KNOB_LABEL[ui.view][i], sizeof t);
        text_c(cx, 12, &FONT_XS, t, hot ? K_TEXT : K_DIM);
        if (k != K_CPU && hi - lo <= 6) {
            int n = hi - lo + 1, j, pw = n > 5 ? 5 : n > 4 ? 6 : 9, gap = 2, w0 = n * (pw + gap) - gap;
            for (j = 0; j < n; j++)
                cv_round(cx - w0 / 2 + j * (pw + gap), 33, pw, 8, 2, j == v - lo ? fill : K_LINE);
        } else if (k != K_CPU) {
            arc(cx, 37, 12, hi > lo ? (float)(v - lo) / (float)(hi - lo) : 0.0f, K_LINE, fill, bg, lo < 0);
        }
        knob_text(k, t);
        as_drawn(t, t, sizeof t);
        text_c(cx, 50, &FONT_B, t, hot ? K_BLOOD : K_TEXT);
    }
    cv_blit(0, KNB_Y);
}

static void leds(void)
{
    uint32_t b = 0, k = 0, db = 0, mk = 0, i, ap = pool_abs(), lk = en_live_key, play = 1u << B_PLAY;
    b |= 1u << VIEW_BTN[ui.view];
    if (en_playing)
        b |= play;
    if (en_frozen)
        b |= 1u << B_REC;
    if (proj.leds == 1)
        db = ((1u << NB) - 1u) & ~b;
    if (proj.leds && (ui.btn >> B_SEL & 1u)) { /* SEL held: the scale's notes, so SEL + key's edit is seen */
        for (i = 0; i < NKEYS; i++)
            if (ap >> ((5u + i) % 12u) & 1u)
                k |= 1u << i;
    } else if (proj.leds && en_playing) { /* the keys that do something now at the middle level: the white keys set
                                           * the chord; while the keys hold one, the type keys and A#3.
                                           * A key down and the key whose chord the band is on bright */
        mk = 0x5ad5ad5u; /* the sixteen white keys, F3 bit 0 */
        k = ui.keys;
        if (lk) { /* a chord is held, by a MIDI note outside the keys too, which has no key to light */
            mk |= 0x252a520u; /* the black keys C#4 to F#5, and A#3 */
            if (lk >= 53u && lk < 53u + NKEYS)
                k |= 1u << (lk - 53u);
        }
    }
    /* PLAY's green LED, as plat_leds lights it; plat_leds has no dim keys */
    b = (b & ~play) | (b & play ? LED_PLAY_GREEN : 0u);
    db = (db & ~play) | (db & play ? LED_PLAY_GREEN : 0u);
    plat_lights(b, k, db, 0, db ? 2 : 0);
    plat_lights_mid(0, mk);
    ui.lit_k = k, ui.mid_k = mk & ~k;
}

#define AUTOSAVE_QUIET 4000u
static void autosave(void)
{
    uint32_t now = plat_ms();
    if (!ui.dirty || en_playing || ui.btn || ui.keys || now - ui.act_t < AUTOSAVE_QUIET || en_gtr_level > 0.02f)
        return;
    if (project_save() == 0) {
        ui.dirty = 0;
        ui.saved_t = now;
    }
}

/* ----------------------------------------------------- screen reader --- */
static struct {
    uint8_t view, help, ext, started, sec;
    int16_t val[4];
} sp;
static char sp_buf[ANN_MAX + 1];
static uint32_t sp_n;

static void sp_cat(const char *s)
{
    while (*s && sp_n < ANN_MAX)
        sp_buf[sp_n++] = *s++;
    sp_buf[sp_n] = 0;
}
static void sp_int(uint32_t v)
{
    char t[12];
    itoa_u(v, t);
    sp_cat(t);
}
static void sp_knob(int view, int i)
{
    char t[16];
    sp_cat(KNOB_LABEL[view][i]);
    sp_cat(" ");
    knob_text(VIEW_KNOB[view][i], t);
    sp_cat(t);
}
static void sp_page(int all)
{
    int i;
    sp_n = 0;
    sp_buf[0] = 0;
    sp_cat(VIEW_NAME[ui.view]);
    sp_cat(" page");
    for (i = 0; i < 4; i++) {
        sp_cat(i ? ", " : ": ");
        sp_knob(ui.view, i);
    }
    if (!all)
        return;
    sp_cat(". Style ");
    sp_cat(piece_name(proj.piece));
    sp_cat(", ");
    sp_cat(EN_NOTE_NAME[proj.par[P_ROOT]]);
    sp_cat(" ");
    sp_cat(mode_name());
    if (en_ext) {
        sp_cat(", tempo EXT");
    } else if (ui.view != V_RITUAL) {
        sp_cat(", tempo ");
        sp_int((uint32_t)proj.par[P_TEMPO]);
    }
    sp_cat(sp_tp.playing ? ", unleashed" : ", silenced");
    if (batt_words(batt())) {
        sp_cat(". ");
        sp_cat(batt_words(batt()));
    }
}
static void sp_ritual(void)
{
    char nm[16];
    sp_n = 0;
    sp_buf[0] = 0;
    sp_cat("Section ");
    sp_cat(EN_SEC_NAME[en_section < EN_NSECTIONS ? en_section : 0]);
    sp_cat(", chord ");
    sp_cat(chord_now(nm));
    if (en_frozen)
        sp_cat(", frozen");
}
static void sp_help(void)
{
    const char *l[HELP_LINES];
    int n = help_lines(ui.help - 1, l), k;
    sp_n = 0;
    sp_buf[0] = 0;
    sp_cat(BTN_LABEL[ui.help - 1]);
    sp_cat(" button");
    for (k = 0; k < n; k++) {
        sp_cat(". ");
        sp_cat(l[k] + (l[k][0] == ' '));
    }
}
static void sp_piece(void)
{
    if (!ann_on())
        return;
    sp_n = 0;
    sp_buf[0] = 0;
    sp_cat("STYLE ");
    sp_cat(piece_name(proj.piece));
    sp_cat(", ");
    sp_cat(EN_NOTE_NAME[proj.par[P_ROOT]]);
    sp_cat(" ");
    sp_cat(mode_name());
    sp_cat(", tempo ");
    sp_int((uint32_t)proj.par[P_TEMPO]);
    ann_say(sp_buf, 0, ANN_NOW);
    sp_said = 1;
}
static void sp_snap(void)
{
    int i;
    for (i = 0; i < 4; i++)
        sp.val[i] = (int16_t)knob_get(VIEW_KNOB[ui.view][i]);
    sp.view = ui.view;
    sp.help = ui.help;
    sp.ext = en_ext;
    sp.sec = en_section;
}
static void speak(void)
{
    uint32_t now = plat_ms();
    int where = ann_where(), i, changed = -1;
    if (!ann_on()) {
        sp.started = 0;
        sp_said = 0;
        return;
    }
    if (!sp.started || where) {
        sp.started = 1;
        sp_snap();
        sp_page(1);
        ann_say(sp_buf, 0, ANN_NOW);
        sp_ritual();
        ann_say(sp_buf, 0, 0);
        sp_said = 0;
        return;
    }
    if (sp_said) {
        sp_said = 0;
        sp_snap();
        return;
    }
    if (ui.help != sp.help) {
        sp.help = ui.help;
        if (ui.help) {
            sp_help();
            ann_say(sp_buf, 0, ANN_NOW);
            return;
        }
    }
    if (ui.view != sp.view) {
        sp_snap();
        sp_page(0);
        ann_later(sp_buf, ANN_NOW, 200u, now);
        return;
    }
    for (i = 0; i < 4; i++) {
        int v = knob_get(VIEW_KNOB[ui.view][i]);
        if (v != sp.val[i]) {
            sp.val[i] = (int16_t)v;
            if (changed < 0)
                changed = i;
        }
    }
    if (changed >= 0) {
        sp_n = 0;
        sp_buf[0] = 0;
        sp_knob(ui.view, changed);
        ann_later(sp_buf, ANN_NOW, 120u, now);
    }
    if (en_section != sp.sec) {
        sp.sec = en_section;
        sp_n = 0;
        sp_buf[0] = 0;
        sp_cat("Section ");
        sp_cat(EN_SEC_NAME[en_section < EN_NSECTIONS ? en_section : 0]);
        ann_say(sp_buf, 0, 0);
    }
}

#ifdef PLAT_HOST
static void speak_dump(void)
{
    int v;
    uint8_t kv = ui.view;
    for (v = 0; v < NVIEWS; v++) {
        ui.view = (uint8_t)v;
        sp_page(0);
        printf("SCREEN\t%s\n", sp_buf);
    }
    ui.view = kv;
}
#endif

/* The boot screen (APP_SPLASH), in place of fm1-base's name on cream paper: the name in blood red on the black
 * ground, where fm1-base draws it. Device only: the host and the emulator have no boot screen. */
void app_splash(void)
{
    lcd_fill(0, 0, 240, 240, K_BG);
    cv_begin(240, 64, K_BG);
    text_c(120, 0, &FONT_L, APP_NAME, K_BLOOD);
    cv_blit(0, 92);
}

void ui_init(void)
{
    memset(&ui, 0, sizeof ui);
    ui.touched = -1;
    lcd_fill(0, 0, 240, 240, K_BG);
    en_seed(plat_ms() ^ 0xA53C19u);
    en_regrow();
    if (!en_playing)
        en_play(1);
    sp_tp.playing = 1;
    sp_tp.play_t = plat_ms();
}

void ui_frame(void)
{
    input();
    autosave();
    draw_header();
    draw_main();
    draw_knobs();
    leds();
    speak();
    ann_tick(plat_ms());
    ui.frame++;
}

void ui_input_only(void) { input(); }
