/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Rodrigo Caffo */
/* A chosen detour of a preset on the host: its sound, its level and
 * its cost. A tap of SEL draws its patterns at random; here en_test_detour() chooses them, among the preset's four
 * of each kind or its twelve.
 *
 *   cc -O2 -ffp-contract=off -std=c99 -DEN_HOST -Iapp/dsp -Ibase/include -o app/build/tests/bm_detour \
 *       tests/host/bm_detour.c app/dsp/bm.c -lm
 *   bm_detour PRESET K [ROOT]
 *                        two bars of the VERSE of song 0 of preset PRESET (0 Raw to 5 DSBM), its K-th buildup
 *                        and K-th breakdown, the eight bars after it, from the song's next VERSE on: the audio on stdout (stereo, 44100 Hz,
 *                        24-bit samples in 32-bit words; ffmpeg -f s32le -ar 44100 -ac 2 -i - -af volume=256),
 *                        each bar's level in dBFS on stderr. With ROOT (0 C to 11 B) in that key, not the
 *                        preset's own: a guitar folds a note into its octave and a half, so a line that climbs
 *                        in one key can fall an octave in another
 *   bm_detour cost       CPU seconds for 60 s of audio, the least of nine runs: each preset's BLAST, and each
 *                        of its buildups and breakdowns. A busy machine doubles the figures */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "bm.h"

void en_midi_out(uint32_t st, uint32_t d1, uint32_t d2)
{
    (void)st;
    (void)d1;
    (void)d2;
}

#define PAIRS_MAX 12 /* the buildups, and the breakdowns, a preset has at the most */
static int32_t buf[2 * 256];

/* song 0 of a preset, playing, in the first bar of its INTRO; root 0 to 11, or -1 for the preset's own */
static void start(int piece, int root)
{
    int16_t par[P_NPARAMS];
    uint16_t pool;
    int p;
    en_init();
    en_seed(0);
    en_subgenre(piece);
    en_piece(piece, par, &pool);
    for (p = 0; p < P_NPARAMS; p++)
        en_set(p, p == P_ROOT && root >= 0 ? root : par[p]);
    en_pool(pool);
    en_regrow();
    en_play(1);
    en_render(buf, 16, 2048);
}

/* audio up to the next bar line: its level in dBFS, and the section it was in; with `out`, written there */
static double bar(FILE *out, int *section)
{
    double sq = 0.0;
    long n = 0;
    uint32_t b0;
    int j;
    do {
        b0 = en_bars;
        *section = en_section;
        en_render(buf, 16, 2048);
        if (out)
            fwrite(buf, sizeof buf[0], 32, out);
        for (j = 0; j < 32; j++)
            sq += (double)buf[j] / 8388608.0 * ((double)buf[j] / 8388608.0);
        n += 32;
    } while ((en_bars - 1u) / 16u == (b0 - 1u) / 16u);
    return 10.0 * log10(sq / (double)n + 1e-18);
}

/* the song, in 256-frame blocks, until it is in `section`, EDIT pressed in each section on the way: 0 when it
 * never gets there (one of DSBM's two orders has no BLAST) */
static int reach(int section)
{
    long blocks = 0;
    int was = -1;
    while (en_section != section && blocks++ < 44100L * 600 / 256) {
        if (section < SEC_BUILDUP && en_section != was) {
            was = en_section;
            en_next();
        }
        en_render(buf, 256, 2048);
    }
    return en_section == section;
}

/* CPU seconds for 60 s of audio while the song stays in the section it is in */
static double cost(void)
{
    const int section = en_section;
    const clock_t t0 = clock();
    long frames = 0;
    while (en_section == section && frames < 44100L * 40) {
        en_render(buf, 256, 2048);
        frames += 256;
    }
    return (double)(clock() - t0) / CLOCKS_PER_SEC * 60.0 * 44100.0 / (double)(frames ? frames : 1);
}

int main(int argc, char **argv)
{
    int a, k, rep, section;
    if (argc >= 3) {
        start(atoi(argv[1]), argc > 3 ? atoi(argv[3]) : -1);
        bar(0, &section);
        en_next();
        bar(0, &section);
        en_test_detour(atoi(argv[2]));
        for (k = 0; k < 22; k++) {
            double db;
            if (k == 1)
                en_detour();
            db = bar(stdout, &section);
            fprintf(stderr, "%-8s %d bar %2d %-9s %.1f dB\n", en_piece_name(atoi(argv[1])), atoi(argv[2]), k + 1, EN_SEC_NAME[section], db);
        }
        return 0;
    }
    for (a = 0; a < EN_NPIECES; a++) {
        const int pairs = en_test_arr_count(a, SEC_BUILDUP);
        double blast = 0.0, pat[PAIRS_MAX][2] = {{0.0}};
        for (rep = 0; rep < 9; rep++) {
            double c;
            start(a, -1);
            c = reach(SEC_BLAST) ? cost() : 0.0;
            if (rep == 0 || c < blast)
                blast = c;
            for (k = 0; k < pairs && k < PAIRS_MAX; k++) {
                int kind;
                start(a, -1);
                reach(SEC_VERSE);
                en_test_detour(k + 1);
                en_detour();
                for (kind = 0; kind < 2; kind++) {
                    reach(SEC_BUILDUP + kind);
                    c = cost();
                    if (rep == 0 || c < pat[k][kind])
                        pat[k][kind] = c;
                }
            }
        }
        printf("%-8s BLAST %.3f", en_piece_name(a), blast);
        for (k = 0; k < pairs && k < PAIRS_MAX; k++)
            printf(" | %d: buildup %.3f, breakdown %.3f", k + 1, pat[k][0], pat[k][1]);
        printf("\n");
    }
    return 0;
}
