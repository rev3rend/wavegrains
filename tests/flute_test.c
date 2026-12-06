/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* flute.c against STK's own Flute (docs/SPEC.md milestone 2): the cases of tests/flute_cases.h played through the app's
 * flute (one voice, fl_block, the tuning correction off: FL_TUNE_FIX 0) and compared with tests/flute_ref.h
 * (tools/gen_flute_ref.sh: STK 5.0.1 in double precision):
 *   onset    the first FR_W samples: the waveform itself, sample by sample (the same arithmetic, float against double:
 *            the build-up from silence amplifies the difference a little, so within 5 % of the peak, correlation
 *            0.999)
 *   sustain  FR_W samples from FR_T1 (0.37 s): the pitch, the level, the waveform's shape (the best match within a
 *            period: float and double may drift apart in phase by then, not in shape)
 * Then what STK has not: the tuning correction on (pitch within cents of the note), the release (the voice ends).
 *   cc -O1 -DFL_TUNE_FIX=0.0f -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/flute_test tests/flute_test.c -lm */
#include "host_platform.h"
#include <math.h>
#include "flute_cases.h"
#include "flute_ref.h"

static int failed;
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    failed += !ok;
}

static float out[FR_T1 + FR_W];

static void play(const fr_case_t *c)             /* one voice of flute.c, from silence, the case's knobs */
{
    uint32_t i;
    memset(&fl, 0, sizeof fl);
    memset(fl_bore, 0, sizeof fl_bore);
    memset(fl_jet, 0, sizeof fl_jet);
    prm_defaults();
    prm[P_NOISE] = 0;
    prm[P_VDEPTH] = 0;
    prm[P_VELS] = 0;
    prm[P_VOL] = 100;
    prm[P_PRESS] = (uint8_t)c->press;
    prm[P_EMB] = (uint8_t)c->emb;
    prm[P_JREFL] = (uint8_t)c->jr;
    prm[P_EREFL] = (uint8_t)c->er;
    prm[P_DAMP] = (uint8_t)c->damp;
    prm[P_ATK] = (uint8_t)c->atk;
    prm[P_DEC] = (uint8_t)c->dec;
    prm[P_SUS] = (uint8_t)c->sus;
    fl.vel[c->note] = 127;
    seq_bit(fl.midiset, (uint32_t)c->note);
    fl.keys = fm1_in.notes = 0;
    for (i = 0; i < FR_T1 + FR_W; i += CTL)
        fl_block(&out[i], CTL);
    for (i = 0; i < FR_T1 + FR_W; i++)
        out[i] /= FL_MIX;                        /* (the voices' sum's gain: STK's level is one voice's) */
}

static double pitch(const float *x, uint32_t n)  /* autocorrelation, the first strong peak (Hz) */
{
    uint32_t i, lag, best = 0;
    double r0 = 0, bv = 0, prev = 0;
    int dipped = 0;
    for (i = 0; i < n / 2u; i++)
        r0 += (double)x[i] * x[i];
    for (lag = 10; lag < n / 2u; lag++) {
        double r = 0;
        for (i = 0; i < n / 2u; i++)
            r += (double)x[i] * x[i + lag];
        if (r < 0.3 * r0)
            dipped = 1;
        if (dipped && r > bv && r > 0.6 * r0 && prev < r) {
            bv = r;
            best = lag;
        } else if (best && r < bv)
            break;
        prev = r;
    }
    if (!best)
        return 0;
    {
        double rm = 0, rp = 0, d;
        for (i = 0; i < n / 2u; i++) {
            rm += (double)x[i] * x[i + best - 1u];
            rp += (double)x[i] * x[i + best + 1u];
        }
        d = (rm - rp) / (2.0 * (rm - 2.0 * bv + rp));
        return 44100.0 / (best + d);
    }
}

static double rms(const float *x, uint32_t n)
{
    double s = 0;
    uint32_t i;
    for (i = 0; i < n; i++)
        s += (double)x[i] * x[i];
    return sqrt(s / n);
}

static double best_corr(const float *a, const float *b, uint32_t n, uint32_t maxlag)   /* the best normalised match */
{
    double best = -1;
    uint32_t lag;
    int sgn;
    for (sgn = -1; sgn <= 1; sgn += 2)
        for (lag = 0; lag <= maxlag; lag++) {
            double ab = 0, aa = 0, bb = 0;
            uint32_t i, m = n - maxlag;
            for (i = 0; i < m; i++) {
                double x = a[i + (sgn > 0 ? lag : 0u)], y = b[i + (sgn > 0 ? 0u : lag)];
                ab += x * y, aa += x * x, bb += y * y;
            }
            if (aa > 0 && bb > 0 && ab / sqrt(aa * bb) > best)
                best = ab / sqrt(aa * bb);
        }
    return best;
}

int main(void)
{
    uint32_t k, i;
    char m[160];
    host_boot();
    for (k = 0; k < FR_N; k++) {
        const fr_case_t *c = &FR_CASES[k];
        const float *ref0 = FR_REF[k], *ref1 = FR_REF[k] + FR_W;
        double err = 0, pk = 0, fo, fr, lo, lr, sh, c0;
        play(c);
        for (i = 0; i < FR_W; i++) {
            double e = fabs((double)out[i] - ref0[i]);
            err = e > err ? e : err;
            pk = fabs(ref0[i]) > pk ? fabs(ref0[i]) : pk;
        }
        c0 = best_corr(out, ref0, FR_W, 0);
        fo = pitch(&out[FR_T1], FR_W);
        fr = pitch(ref1, FR_W);
        lo = rms(&out[FR_T1], FR_W);
        lr = rms(ref1, FR_W);
        sh = best_corr(&out[FR_T1], ref1, FR_W, (uint32_t)(44100.0 / (fr > 0 ? fr : 100.0)) + 2u);
        printf("case %u: note %d  onset: max error %.2e (peak %.3f)  sustain: %.2f / %.2f Hz (%+.2f ct), level %.4f / %.4f (%+.2f dB), shape %.5f\n",
               k, c->note, err, pk, fo, fr, fo > 0 && fr > 0 ? 1200.0 * log2(fo / fr) : 0.0, lo, lr,
               lo > 0 && lr > 0 ? 20.0 * log10(lo / lr) : 0.0, sh);
        snprintf(m, sizeof m, "note %d: the onset follows STK sample by sample (error %.1e of %.3f, corr %.5f)", c->note,
                 err, pk, c0);
        check(m, pk > 0.005 && err < 0.05 * pk && c0 > 0.999);
        snprintf(m, sizeof m, "note %d: the sustained pitch = STK's (%+.2f cents)", c->note, 1200.0 * log2(fo / fr));
        check(m, fo > 0 && fr > 0 && fabs(1200.0 * log2(fo / fr)) < 2.0);
        snprintf(m, sizeof m, "note %d: the level = STK's (%+.2f dB)", c->note, 20.0 * log10(lo / lr));
        check(m, lo > 0 && lr > 0 && fabs(20.0 * log10(lo / lr)) < 0.2);
        snprintf(m, sizeof m, "note %d: the waveform's shape = STK's (correlation %.4f)", c->note, sh);
        check(m, sh > 0.995);
    }
    puts(failed ? "FLUTE TEST FAILED" : "flute test passed");
    return failed ? 1 : 0;
}
