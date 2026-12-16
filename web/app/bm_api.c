/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* BM-1 WebAssembly engine exports (web/app/build.sh -> app/build/app/bm.wasm). */
#include <stdint.h>
#include "bm.h"

#define API __attribute__((used, visibility("default")))

void en_midi_out(uint32_t st, uint32_t d1, uint32_t d2)
{
    (void)st;
    (void)d1;
    (void)d2;
}

API void app_init(void) { en_init(); }
API void app_set(int p, int v) { en_set(p, v); }
API void app_pool(int pool) { en_pool((uint32_t)pool); }
API void app_play(int on) { en_play(on); }
API void app_next(void) { en_next(); }
API void app_freeze(int on) { en_freeze(on); }
API void app_key(int note, int down) { en_key(note, down); }
API void app_subgenre(int idx) { en_subgenre(idx); }
API void app_seed(int s) { en_seed((uint32_t)s); }
API void app_regrow(void) { en_regrow(); }
API void app_panic(void) { en_panic(); }

static int32_t buf[2 * 1024];
static float out_l[1024], out_r[1024];
API float *app_out_l(void) { return out_l; }
API float *app_out_r(void) { return out_r; }
API void app_render(int n, int gain_q12)
{
    int i;
    if (n > 1024)
        n = 1024;
    en_render(buf, (uint32_t)n, (uint32_t)gain_q12);
    for (i = 0; i < n; i++) {
        out_l[i] = (float)buf[2 * i] * (1.0f / 8388608.0f);
        out_r[i] = (float)buf[2 * i + 1] * (1.0f / 8388608.0f);
    }
}

#define ST_N (24 + EN_NSCOPE)
static float st[ST_N];
API float *app_state(void)
{
    int i;
    st[0] = en_playing;
    st[1] = en_frozen;
    st[2] = en_chord_root;
    st[3] = en_chord_n;
    st[4] = en_section;
    st[5] = en_sec_prog;
    st[6] = en_gtr_level;
    st[7] = en_syn_level;
    st[8] = en_bass_level;
    st[9] = en_drm_level;
    st[10] = en_riff_pos;
    st[11] = en_gtr_pc_l;
    st[12] = en_gtr_pc_r;
    st[13] = en_drum_step;
    st[14] = (float)en_bars;
    st[15] = en_live_pc == 0xFFu ? -1.0f : (float)en_live_pc;
    for (i = 0; i < EN_NSYN; i++)
        st[16 + i] = en_chord[i];
    for (i = 0; i < EN_NDRUM; i++)
        st[20 + i] = en_drum_glow[i];
    for (i = 0; i < EN_NSCOPE; i++)
        st[24 + i] = (float)en_scope[i] * (1.0f / 127.0f);
    return st;
}
API int app_state_len(void) { return ST_N; }
API int app_drum_pat(int d) { return (int)en_drum_pat[d % EN_NDRUM]; }

static char text[32];
API int app_nparams(void) { return P_NPARAMS; }
API const char *app_param_name(int p) { return en_param_info(p)->name; }
API int app_param_lo(int p) { return en_param_info(p)->lo; }
API int app_param_hi(int p) { return en_param_info(p)->hi; }
API int app_param_def(int p) { return en_param_info(p)->def; }
API const char *app_param_text(int p, int v)
{
    en_param_text(p, v, text);
    return text;
}
API int app_npieces(void) { return EN_NPIECES; }
API const char *app_piece_name(int i) { return en_piece_name(i); }
static int16_t rpar[P_NPARAMS];
static uint16_t rpool;
API int app_piece_par(int i, int p)
{
    en_piece(i, rpar, &rpool);
    return rpar[p % P_NPARAMS];
}
API int app_piece_pool(int i)
{
    en_piece(i, rpar, &rpool);
    return rpool;
}
API int app_mode_pool(int m) { return EN_MODE_POOL[(unsigned)m < EN_NMODES ? m : 0]; }
API int app_nmodes(void) { return EN_NMODES; }
API const char *app_note_name(int n) { return EN_NOTE_NAME[((n % 12) + 12) % 12]; }
API const char *app_sec_name(int s) { return EN_SEC_NAME[(unsigned)s < EN_NSECTIONS ? s : 0]; }
