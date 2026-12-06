/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The effects (docs/SPEC.md "Effects"). DISTORTION (FX 1): the author's gen~ distortion (Max: ../sources/lukedistortion,
 * Distortion2.cpp exported by gen~), reimplemented for the FM-1 (not the exported code) and checked against the export
 * (tests/dist_test.c, tests/dist_ref.h from tools/gen_dist_ref.sh):
 *   bands    a state-variable filter (Chamberlin, damping 0.2) at TONE (MIDI 20..80: 26 .. 831 Hz) splits the input
 *            into low, high and band
 *   squish   each band, sample by sample, above a threshold in dB is brought down at the ratio SQUISH (1..5): the gain
 *            10^((T - dB) (1 - 1 / SQUISH) / 20) where its level dB passes T = 6 - 76 DRIVE (+6 .. -70 dB)
 *   out      the three summed, x (1 + 6 DRIVE) (the make-up), x OUTPUT (-70 .. +15 dB)
 * The dB conversions as fast log2 / exp2 (float bits and polynomials: ~1e-4 in log2, 0.0006 dB), no divides in the
 * sample loop. FX 2's INSERT: OFF, PRE (the flute, mono, before the recorder and the dry path: the grains get the
 * distorted flute) or POST (the whole output, left and right, after DRY/WET: before any later effect). Float on the
 * FPU. */
#define LOG2_TO_DB 6.0205999f    /* 20 log10(2) */

typedef struct {
    float d1, d2;                /* the filter's states (gen's m_d1, m_d2: band, low) */
} dist_st_t;

typedef struct {
    float f1;                    /* the filter's coefficient: sin(2 pi f / FS) */
    float tl2;                   /* the threshold in log2 units (T / 6.02) */
    float k;                     /* 1 - 1 / SQUISH */
    float g;                     /* the make-up x OUTPUT */
} dist_set_t;

static struct {
    dist_st_t pre, post[2];
    uint8_t pos;                 /* the insert the states were last used for (a change resets them) */
} fx;

typedef union {
    float f;
    uint32_t u;
} fx_bits_t;

static FM1_FPU __attribute__((always_inline)) inline float fx_log2(float x)   /* x > 0: ~1e-4 */
{
    fx_bits_t b;
    float m, e;
    b.f = x;
    e = (float)(int32_t)((b.u >> 23) & 255u) - 127.0f;
    b.u = (b.u & 0x007FFFFFu) | 0x3F800000u;     /* the mantissa, 1 .. 2 */
    m = b.f;
    return e + 1.4426950f *                      /* (a fit of ln m on 1..2: x 1 / ln 2) */
               (-1.7417939f + (2.8212026f + (-1.4699568f + (0.44717955f - 0.056570851f * m) * m) * m) * m);
}

static FM1_FPU __attribute__((always_inline)) inline float fx_exp2(float x)   /* -126 < x < 0 here: ~1e-5 */
{
    fx_bits_t b;
    int32_t n = (int32_t)x - (x < (float)(int32_t)x);   /* floor */
    float f = x - (float)n;
    b.u = (uint32_t)(n + 127) << 23;
    return b.f * (1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f))));
}

static FM1_FPU float fx_exp2_acc(float x)        /* 2^x to ~1e-7 (the block's settings: TONE's Hz, OUTPUT's gain; the
                                                  * flute's quick 2^x was 0.05 % off, enough to move the filter) */
{
    int32_t n = (int32_t)x - (x < (float)(int32_t)x);
    float t = (x - (float)n) * 0.69314718f, p = 1.0f + t * (1.0f + t * (0.5f + t * (1.0f / 6.0f + t * (1.0f / 24.0f +
                                                    t * (1.0f / 120.0f + t * (1.0f / 720.0f + t * (1.0f / 5040.0f)))))));
    for (; n > 0; n--)
        p *= 2.0f;
    for (; n < 0; n++)
        p *= 0.5f;
    return p;
}

static FM1_FPU void dist_settings(dist_set_t *s)   /* the block's settings from prm[] (gen's parameter maths) */
{
    float drive = 0.01f * (float)prm[P_DDRIVE], squish = 1.0f + 0.04f * (float)prm[P_DSQUISH], sn, cs;
    float freq = 440.0f * fx_exp2_acc(((float)prm[P_DTONE] - 69.0f) * (1.0f / 12.0f));   /* (mtof) */
    fl_sincos(6.2831853f * freq * (1.0f / FL_FS), &sn, &cs);
    s->f1 = sn;
    s->tl2 = (6.0f - 76.0f * drive) * (1.0f / LOG2_TO_DB);
    s->k = 1.0f - 1.0f / squish;
    s->g = (1.0f + 6.0f * drive) * fx_exp2_acc(((float)prm[P_DOUT] - 70.0f) * (1.0f / LOG2_TO_DB));   /* (dbtoa) */
}

static FM1_FPU __attribute__((always_inline)) inline float dist_band(float x, const dist_set_t *s)   /* one band */
{
    float a = x < 0.0f ? -x : x, l2;
    if (a < 1e-30f)
        return x;
    l2 = fx_log2(a);
    return l2 > s->tl2 ? x * fx_exp2(s->k * (s->tl2 - l2)) : x;
}

static FM1_FPU void dist_run(dist_st_t *st, float *x, uint32_t n, const dist_set_t *s)   /* in place */
{
    uint32_t i;
    float d1 = st->d1, d2 = st->d2, f1 = s->f1;
    for (i = 0; i < n; i++) {
        float L = d2 + f1 * d1, H = x[i] - L - 0.2f * d1, B = f1 * H + d1;
        d1 = B;
        d2 = L;
        x[i] = (dist_band(B, s) + dist_band(H, s) + dist_band(L, s)) * s->g;
    }
    st->d1 = d1;
    st->d2 = d2;
}

static void fx_reset(void)
{
    memset(&fx.pre, 0, sizeof fx.pre);
    memset(fx.post, 0, sizeof fx.post);
}

/* the inserts, from sound.c: PRE on the flute (mono), POST on the output (stereo) */
static FM1_FPU __attribute__((noinline)) void fx_pre(float *x, uint32_t n)
{
    dist_set_t s;
    if (fx.pos != prm[P_DPOS]) {                 /* the insert moved: from silence */
        fx.pos = prm[P_DPOS];
        fx_reset();
    }
    if (fx.pos != 1u)
        return;
    dist_settings(&s);
    dist_run(&fx.pre, x, n, &s);
}

static FM1_FPU __attribute__((noinline)) void fx_post(float *l, float *r, uint32_t n)
{
    dist_set_t s;
    if (fx.pos != 2u)
        return;
    dist_settings(&s);
    dist_run(&fx.post[0], l, n, &s);
    dist_run(&fx.post[1], r, n, &s);
}
