/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* fx.c's DISTORTION against the author's gen~ export (tests/dist_ref.h, tools/gen_dist_ref.sh): the signal and cases of
 * tests/dist_sig.h through dist_run (float, fast log2 / exp2) and compared sample by sample with the export (double,
 * libm): the error's peak against the output's peak, in dB. Then the inserts: OFF leaves the sound alone, PRE and POST
 * change it, a moved insert starts from silence (no state carried over).
 *   cc -O1 -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/dist_test tests/dist_test.c -lm */
#include "host_platform.h"
#include <math.h>
#include "dist_sig.h"
#include "dist_ref.h"

static int failed;
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    failed += !ok;
}

static float x[DSIG_N];

int main(void)
{
    uint32_t c, i;
    char m[160];
    host_boot();
    for (c = 0; c < DSIG_NCASES; c++) {
        dist_st_t st = {0, 0};
        dist_set_t s;
        double err = 0, pk = 0, db;
        prm[P_DDRIVE] = (uint8_t)DSIG_CASES[c].drive;
        prm[P_DSQUISH] = (uint8_t)DSIG_CASES[c].squish;
        prm[P_DTONE] = (uint8_t)DSIG_CASES[c].tone;
        prm[P_DOUT] = (uint8_t)DSIG_CASES[c].out;
        dist_settings(&s);
        for (i = 0; i < DSIG_N; i++)
            x[i] = (float)dsig((int)i);
        for (i = 0; i < DSIG_N; i += CTL)
            dist_run(&st, &x[i], CTL, &s);
        for (i = 0; i < DSIG_N; i++) {
            double e = fabs((double)x[i] - DREF[c][i]);
            err = e > err ? e : err;
            pk = fabs(DREF[c][i]) > pk ? fabs(DREF[c][i]) : pk;
        }
        db = 20.0 * log10(err / pk + 1e-12);
        snprintf(m, sizeof m, "%s: the gen~ export's output, sample by sample (error %.1f dB below its peak %.3f)",
                 DSIG_CASES[c].name, -db, pk);
        check(m, pk > 0.001 && db < -60.0);
    }
    {   /* the inserts: OFF changes nothing; PRE the flute; POST the output; a move resets the states */
        float a[CTL], b[CTL], l[CTL], r[CTL];
        for (i = 0; i < CTL; i++)
            a[i] = b[i] = l[i] = r[i] = 0.5f * (float)sin(0.1 * i);
        prm[P_DPOS] = 0;
        prm[P_DDRIVE] = 80;
        fx_pre(a, CTL);
        fx_post(l, r, CTL);
        check("INSERT OFF: the flute and the output untouched", !memcmp(a, b, sizeof a) && !memcmp(l, b, sizeof l));
        prm[P_DPOS] = 1;
        fx_pre(a, CTL);
        fx_post(l, r, CTL);
        check("INSERT PRE: the flute distorted, the output untouched", memcmp(a, b, sizeof a) && !memcmp(l, b, sizeof l));
        prm[P_DPOS] = 2;
        memcpy(a, b, sizeof a);
        fx_pre(a, CTL);                          /* (sound.c calls fx_pre first every block: it notes the move) */
        fx_post(l, r, CTL);
        check("INSERT POST: the output distorted (both sides alike), the flute untouched",
              !memcmp(a, b, sizeof a) && memcmp(l, b, sizeof l) && !memcmp(l, r, sizeof l));
        check("a moved insert starts from silence (the PRE state cleared)", fx.pre.d1 == 0.0f && fx.pre.d2 == 0.0f);
    }
    puts(failed ? "DIST TEST FAILED" : "dist test passed");
    return failed ? 1 : 0;
}
