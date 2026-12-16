/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* BM-1 app: project storage, entry points and fm1-base platform contract. */
#pragma once
#include <stdint.h>
#include "plat.h"
#include "bm.h"

#define APP_NAME "BM-1"
#define APP_SPLASH                       /* the boot screen is BM-1's own: ui.c app_splash */
void app_splash(void);
#define APP_BLOCK 256u                   /* 5.8 ms at 44.1 kHz */
#ifdef APP_VERSION
#define EN_VERSION APP_VERSION
#else
#define EN_VERSION "DEV"
#endif

/* flash store: project at 0xFC000, panel calibration at 0xDC000 */
enum { OBJ_PROJ, OBJ_PANEL, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u}
#define PROJ_MAGIC 0x314D424Bu           /* "KBM1" */
#define PROJ_FORMAT 3u                   /* 2: six slots; 3: the sixth is DSBM's, which a format 2 project gets as its recipe */
#define NPIECES EN_NPIECES

typedef struct {
    int16_t par[P_NPARAMS];
    uint16_t pool;
} slot_t;

typedef struct {
    uint32_t magic, format;
    int16_t par[P_NPARAMS];              /* active subgenre preset parameters */
    uint16_t pool;                       /* active scale pool relative to root */
    uint8_t leds;                        /* 0 off, 1 keys+glow, 2 keys only */
    uint8_t piece;                       /* active subgenre 0..5 */
    uint8_t rsv0[2];
    slot_t slot[NPIECES];                /* all 6 subgenre slots saved as left */
    uint8_t rsv[16];
} project_t;

extern project_t proj;

void project_defaults(void);
int project_load(void);
int project_save(void);
void project_apply(void);
const char *piece_name(int i);
void project_piece(int i);
void project_piece_reset(void);

void ui_init(void);
void ui_frame(void);
void ui_input_only(void);
int ui_dirty(void);
void ui_say(const char *a, const char *b);

/* fm1-base platform contract */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t gain_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* host simulator hooks (app/host.c) */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_HOST_CMD
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d);
#define APP_HOST_SPEAKDUMP
void app_speak_dump(void);
#define APP_HOST_REBOOT
void app_host_reboot(void);
