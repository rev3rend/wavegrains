/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* fx.c's PHASER against the author's gen~ Phaser2 export (tests/phaser_ref.h, tools/gen_phaser_ref.sh): the signal and
 * cases of tests/phaser_sig.h through ph_run (float, coefficients once a block, interpolated) and compared with the
 * export (double, coefficients every sample): the error's RMS against the output's, in dB, and the correlation, both
 * sides. Then: the stereo generalization (a different signal on each side keeps its own side), OFF leaves the sound
 * alone, and a mode switch starts from silence.
 *   cc -O1 -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/phaser_test tests/phaser_test.c -lm */
#include "host_platform.h"
#include <math.h>
#include "phaser_sig.h"
#include "phaser_ref.h"

static int failed;
static void check(const char *what, int ok)
{
    printf("%-76s %s\n", what, ok ? "ok" : "FAIL");
    failed += !ok;
}

static float bl[PSIG_N], br[PSIG_N];

int main(void)
{
    uint32_t c, i, s;
    char m[160];
    host_boot();
    for (c = 0; c < PSIG_NCASES; c++) {
        const psig_case_t *k = &PSIG_CASES[c];
        ph_reset();
        for (i = 0; i < PSIG_N; i++)
            bl[i] = br[i] = (float)psig((int)i);
        for (i = 0; i < PSIG_N; i += CTL)
            ph_run(&bl[i], &br[i], CTL, 0.01f * (float)k->depth, 0.01f * (float)k->rate, 0.5f + 0.0049f * (float)k->fb,
                   0.02f * (float)k->diff, k->univibe);
        for (s = 0; s < 2u; s++) {
            const float *got = s ? br : bl, *ref = PREF[c][s];
            double e2 = 0, r2 = 0, g2 = 0, gr = 0, db, corr;
            for (i = 0; i < PSIG_W; i++) {
                double g = got[PSIG_A + i], r = ref[i];
                e2 += (g - r) * (g - r);
                r2 += r * r;
                g2 += g * g;
                gr += g * r;
            }
            db = 10.0 * log10(e2 / (r2 + 1e-30) + 1e-30);
            corr = gr / sqrt(g2 * r2 + 1e-30);
            snprintf(m, sizeof m, "%s %s: the gen~ export's output (error %.1f dB under it, correlation %.5f)", k->name,
                     s ? "right" : "left", -db, corr);
            check(m, db < -40.0 && corr > 0.9999);
        }
    }
    {   /* stereo: the left side's input stays on the left (no right input: the right gets only the cross feedback) */
        double el = 0, er = 0;
        ph_reset();
        for (i = 0; i < PSIG_N; i++) {
            bl[i] = (float)psig((int)i);
            br[i] = 0.0f;
        }
        for (i = 0; i < PSIG_N; i += CTL)
            ph_run(&bl[i], &br[i], CTL, 1.0f, 0.5f, 0.5f, 1.0f, 0);
        for (i = PSIG_A; i < PSIG_A + PSIG_W; i++)
            el += (double)bl[i] * bl[i], er += (double)br[i] * br[i];
        snprintf(m, sizeof m, "stereo: a left-only input stays mostly left (right %.1f dB under, the cross feedback)",
                 10.0 * log10(el / (er + 1e-30)));
        check(m, el > 4.0 * er && er > 0.0);
    }
    {   /* the inserts' switch: OFF leaves the signal alone (the delay at MIX 0 adds nothing either); a switch resets */
        float l[CTL], r[CTL], l0[CTL];
        uint32_t b;
        prm[P_PMODE] = 0;
        prm[P_EMIX] = 0;
        for (b = 0; b < 64u; b++) {              /* (the delay's rate filters settle on the signal) */
            for (i = 0; i < CTL; i++)
                l[i] = r[i] = l0[i] = (float)psig((int)(b * CTL + i));
            fx_tail(l, r, CTL);
        }
        check("PHASER OFF, DELAY MIX 0: the sound untouched", !memcmp(l, l0, sizeof l));
        prm[P_PMODE] = 1;
        fx_tail(l, r, CTL);
        check("PHASER ON: from silence (the state reset), and the sound changed", ph.primed && memcmp(l, l0, sizeof l));
    }
    puts(failed ? "PHASER TEST FAILED" : "phaser test passed");
    return failed ? 1 : 0;
}
