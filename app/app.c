/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* BM-1 on fm1-base: unity build glue connecting platform contract to project, UI, and DSP. */
#include "project.c"
#include "ui.c"

void en_midi_out(uint32_t st, uint32_t d1, uint32_t d2) { plat_midi_out(st >> 4 | st << 8 | d1 << 16 | d2 << 24); }

void app_init(void)
{
    en_init();
    project_load();
    project_apply();
}
void app_render(int32_t *lr, uint32_t n, uint32_t gain_q12) { en_render(lr, n, gain_q12); }
void app_panic(void)
{
    en_play(0);
    en_panic();
}
void app_ui_init(void) { ui_init(); }
void app_frame(void) { ui_frame(); }
void app_input_only(void) { ui_input_only(); }
void app_say(const char *a, const char *b) { ui_say(a, b); }

#ifdef PLAT_WEB
__attribute__((used, visibility("default"))) void bm_web_seed(uint32_t s)
{
    en_seed(s);
    en_regrow();
    ui_say("NEW SONG", piece_name(proj.piece));
}
#endif

#ifdef PLAT_HOST
#include "host.c"
#endif
