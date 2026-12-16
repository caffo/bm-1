/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* BM-1 host simulator hooks (included by app.c under PLAT_HOST). */

int app_expect(const char *what, int *got)
{
    int g;
    if (!strcmp(what, "playing"))
        g = en_playing;
    else if (!strcmp(what, "frozen"))
        g = en_frozen;
    else if (!strcmp(what, "view"))
        g = ui.view;
    else if (!strcmp(what, "piece"))
        g = proj.piece;
    else if (!strcmp(what, "section"))
        g = en_section;
    else if (!strcmp(what, "form_pos"))
        g = en_form_pos;
    else if (!strcmp(what, "live_pc"))
        g = en_live_pc == 0xFFu ? -1 : (int)en_live_pc;
    else if (!strcmp(what, "pool"))
        g = proj.pool;
    else if (!strcmp(what, "battery"))
        g = batt();
    else if (!strcmp(what, "dirty"))
        g = ui.dirty;
    else if (!strcmp(what, "centre_name")) /* the centre last drew the preset's name, not the chord */
        g = ui.centre_is_name;
    else if (!strcmp(what, "centre_fits")) /* and what it drew is no wider than its place: the chord's, or a name's */
        g = ui.centre_fits;
    else if (!strcmp(what, "message")) /* the top of the screen shows a message */
        g = plat_ms() < ui.msg_until;
    else if (!strcmp(what, "sixteenths"))
        g = (int)en_bars;
    else if (!strcmp(what, "ext"))
        g = en_ext;
    else if (!strcmp(what, "gtr_level"))
        g = (int)(en_gtr_level * 100.0f);
    else if (!strcmp(what, "syn_level"))
        g = (int)(en_syn_level * 100.0f);
    else if (!strcmp(what, "bass_level"))
        g = (int)(en_bass_level * 100.0f);
    else if (!strcmp(what, "drm_level"))
        g = (int)(en_drm_level * 100.0f);
    else if (!strcmp(what, "keys_lit")) /* the keys lit bright, a bit each from F3 (bit 0) */
        g = (int)ui.lit_k;
    else if (!strcmp(what, "keys_mid")) /* the keys lit at the middle level (plat_lights_mid) */
        g = (int)ui.mid_k;
    else if (!strcmp(what, "chordroot"))
        g = en_chord_root;
    else if (!strcmp(what, "chord")) { /* the synth's chord, a bit each pitch class from C (bit 0) */
        int i;
        for (g = i = 0; i < EN_NSYN; i++)
            g |= 1 << en_chord[i] % 12;
    }
    else if (!strcmp(what, "root"))
        g = en_sounding(P_ROOT);
    else if (!strcmp(what, "scale"))
        g = (int)en_sounding_pool();
    else if (!strncmp(what, "par", 3))
        g = proj.par[atoi(what + 3)];
    else
        return 0;
    *got = g;
    return 1;
}

int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d)
{
    (void)b, (void)c, (void)d;
    if (!strcmp(cmd, "battery")) {
        batt_host = (int8_t)(strcmp(a, "off") ? atoi(a) : -2);
        return 1;
    }
    if (!strcmp(cmd, "project_format")) { /* the saved project becomes one a firmware of that format left */
        proj.format = (uint32_t)atoi(a);
        plat_store_save(OBJ_PROJ, &proj, sizeof proj);
        return 1;
    }
    return 0;
}

void app_host_reboot(void) { memset(&proj, 0, sizeof proj); }

void app_speak_dump(void) { speak_dump(); }
