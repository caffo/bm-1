/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo (forked from AMB-1 by Charles Vestal) */
/* Render cost per preset on the host: CPU seconds per 60 s of audio, in the FM-1's 256-frame blocks.
 * The figure depends on the machine, so compare it with AMB-1's on the same machine: build this
 * file against AMB-1's engine with -DBENCH_HDR='"amb.h"' -DBENCH_NO_SUBGENRE.
 * With a preset's number as its argument it times nothing: that preset's 60 s go to stdout as they are
 * rendered (stereo, 24-bit samples in 32-bit words), for tools/bm_cost.py guard to compare two engines.
 * Built with -DBENCH_ARR (an engine that has en_test_arr): a second argument N chooses the N-th arrangement of
 * every block for those 60 s (0: the draw), after the INTRO the song draws among six, as at the pass mark: a count is
 * then what the rows cost, and the INTROs are counted apart (tools/bm_cost.py, INTRO_OF_SIX). Eight numbers with
 * commas between them choose one for each kind of
 * section from INTRO to OUTRO, as a song draws them and as -DBM_ARR takes them, for 120 s, in which a song plays
 * every kind (160 s for Cosmic, whose song has its OUTRO at 147 s and its DRIFT twice before it; 132 s for Gaze, whose
 * OUTRO is eight bars from 119 s; 136 s for Hellenic, whose OUTRO is from 128 s; 192 s for Lover, the slowest, whose
 * OUTRO is from 184 s), with the Shriek and the Fills at 0:
 * what a row costs, and not where the cries and the fills fall with it. `bm_bench counts`
 * prints the arrangements each preset has of each of those kinds, the same way. A third argument is another song's number:
 * what a preset's songs cost by what they draw. A fourth is the seconds to render: 8 are a song's INTRO and little
 * more, what tools/bm_cost.py counts an INTRO over; it takes 16 and 0 too: 16 s less 8 are 8 s of the VERSE, and
 * 0 s the engine's start. With a song's number under 0 that song is the bench's own, the one it plays with no third
 * argument.
 * A fifth argument taps SEL as the song's first VERSE begins, with or without -DBENCH_ARR: a buildup and a breakdown
 * are in the count, twelve bars from that VERSE's second, and the song goes on from its next VERSE. Over 0 it is the
 * number of the preset's pair of them (en_test_detour, which the engine of the pass mark has too: its four pairs are
 * what tools/bm_cost.py holds a tapped song to); 0 leaves the pair the second argument chose, or the one the tap
 * draws. */
#ifndef __APPLE__
#define _POSIX_C_SOURCE 199309L /* clock_gettime; on macOS it would hide CLOCK_MONOTONIC_RAW */
#endif
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef BENCH_HDR
#define BENCH_HDR "bm.h"
#endif
#include BENCH_HDR

void en_midi_out(uint32_t st, uint32_t d1, uint32_t d2)
{
    (void)st;
    (void)d1;
    (void)d2;
}

#ifndef BENCH_NO_SUBGENRE
#ifdef CLOCK_MONOTONIC_RAW /* macOS counts CLOCK_MONOTONIC in whole microseconds */
#define BENCH_CLOCK CLOCK_MONOTONIC_RAW
#else
#define BENCH_CLOCK CLOCK_MONOTONIC
#endif
/* The cost of one bar line in microseconds, the least of 200 tries: bar line `at` of Raw's song 0 by MIDI
 * clock, with Chaos at `chaos`, EDIT pressed in every bar (`edit`) and PRESETS turned to Cosmic in the
 * first bar (`turn`). A song writes riffs at two kinds of bar line: where it starts its next time round
 * (the thirteenth with EDIT in every bar), and where a preset passage ends (the eighteenth) */
static double bar_line_us(int at, int chaos, int edit, int turn)
{
    static int32_t buf[4];
    double best = 1e9;
    int16_t par[P_NPARAMS];
    uint16_t pool;
    int i, p, try;
    for (try = 0; try < 200; try++) {
        struct timespec t0, t1;
        double us;
        en_init();
        for (i = 0; i < at * 96; i++) { /* 96 clock pulses a bar, and the bar line is on the first */
            if (i == 0 || (turn && i == 1)) {
                const int piece = i ? SUB_COSMIC : SUB_RAW;
                en_subgenre(piece);
                en_piece(piece, par, &pool);
                for (p = 0; p < P_NPARAMS; p++)
                    en_set(p, p == P_CHAOS ? chaos : par[p]);
                en_pool(pool);
                en_regrow();
                en_play(1);
            }
            if (edit && i % 96 == 48)
                en_next();
            en_clock(EN_CLK_TICK);
            en_render(buf, 2, 2048);
        }
        clock_gettime(BENCH_CLOCK, &t0);
        en_clock(EN_CLK_TICK);
        en_render(buf, 2, 2048);
        clock_gettime(BENCH_CLOCK, &t1);
        us = (double)(t1.tv_sec - t0.tv_sec) * 1e6 + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-3;
        if (us < best)
            best = us;
    }
    return best;
}
#endif

int main(int argc, char **argv)
{
    static int32_t buf[2 * 256];
    const int only = argc > 1 ? atoi(argv[1]) : -1;
    double worst = 0.0;
    int i, p;
#ifdef BENCH_ARR
    const int by_kind = argc > 2 && strchr(argv[2], ','); /* an arrangement for each kind of section */
    /* tools/bm_cost.py has the same: DRAW_S_OF */
    const uint32_t secs = argc > 4 ? (uint32_t)atoi(argv[4]) : !by_kind ? 60u : only == SUB_COSMIC ? 160u :
                          only == SUB_GAZE ? 132u : only == SUB_HELLENIC ? 136u : only == SUB_DSBM ? 192u : 120u;
#else
    const uint32_t secs = 60u;
#endif
#ifdef BENCH_ARR
    if (argc > 1 && !strcmp(argv[1], "counts")) {
        for (i = 0; i < EN_NPIECES; i++)
            for (p = SEC_INTRO; p < SEC_BUILDUP; p++)
                printf("%d%c", en_test_arr_count(i, p), p + 1 < SEC_BUILDUP ? ',' : ' ');
        printf("\n");
        return 0;
    }
    if (by_kind) {
        char *row = argv[2];
        for (p = SEC_INTRO; p < SEC_BUILDUP && *row; p++) {
            en_test_arr_kind(p, (int)strtol(row, &row, 10));
            row += *row == ',';
        }
    } else if (argc > 2) {
        en_test_arr(atoi(argv[2]));
        if (atoi(argv[2]))
            en_test_arr_kind(SEC_INTRO, EN_INTRO_OF_SIX);
    }
#endif
#ifndef BENCH_NO_SUBGENRE
    if (argc > 5 && atoi(argv[5]) > 0)
        en_test_detour(atoi(argv[5]));
#endif
    for (i = 0; i < EN_NPIECES; i++) {
        if (only >= 0 && i != only)
            continue;
        int16_t par[P_NPARAMS];
        uint16_t pool;
        uint32_t n;
        clock_t t0;
        double dt;
#ifndef BENCH_NO_SUBGENRE
        int tap = argc > 5; /* SEL waits for this song's first VERSE */
#endif
        en_init();
        if (argc > 3 && atoi(argv[3]) >= 0)
            en_seed((uint32_t)atoi(argv[3]));
#ifndef BENCH_NO_SUBGENRE
        en_subgenre(i);
#endif
        en_piece(i, par, &pool);
        for (p = 0; p < P_NPARAMS; p++)
            en_set(p, par[p]);
        en_pool(pool);
#ifdef BENCH_ARR
        if (by_kind) {
            en_set(P_SHRIEK, 0);
            en_set(P_DFILL, 0);
        }
#endif
        en_play(1);
        t0 = clock();
        for (n = 0; n < 44100u * secs / 256u; n++) {
#ifndef BENCH_NO_SUBGENRE
            if (tap && en_section == SEC_VERSE) {
                en_detour();
                tap = 0;
            }
#endif
            en_render(buf, 256, 2048);
            if (only >= 0)
                fwrite(buf, sizeof buf, 1, stdout);
        }
        if (only >= 0)
            return 0; /* stdout holds the render: no figures go there */
        dt = (double)(clock() - t0) / CLOCKS_PER_SEC;
        if (dt > worst)
            worst = dt;
        printf("  %-10s %.3f s\n", en_piece_name(i), dt);
    }
    printf("  heaviest   %.3f s per 60 s of audio\n", worst);
#ifndef BENCH_NO_SUBGENRE
    printf("  bar line   %.2f us plain, %.2f us at a song's next time round (%.2f us with Chaos at 100), %.2f us at a passage's last\n",
           bar_line_us(11, 34, 1, 0), bar_line_us(12, 34, 1, 0), bar_line_us(12, 100, 1, 0), bar_line_us(17, 34, 0, 1));
#endif
    return 0;
}
