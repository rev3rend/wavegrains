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
 * sample loop. FX SETUP's DIST INSERT: OFF, PRE (the flute, mono, before the recorder and the dry path: the grains get
 * the distorted flute) or POST (the whole output, left and right, after DRY/WET: before the phaser and the delay).
 * The chain: flute -> (DISTORTION PRE) -> grains, DRY/WET -> (DISTORTION POST) -> PHASER -> DELAY -> the soft clip.
 * Float on the FPU. */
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

/* ======================================================================== PHASER (the author's gen~ Phaser2) ===
 * ../sources/fxbank/Phaser2.cpp, exported by gen~, reimplemented for the FM-1 and checked against the export
 * (tests/phaser_test.c, tests/phaser_ref.h from tools/gen_phaser_ref.sh):
 *   controls  DEPTH 0..1, RATE 0..1 (the LFO: 5 Hz x (1 - (1 - RATE)^(1/8)): 0 .. 5 Hz), FEEDBACK 0.5..0.99,
 *             DIFFUSION 0..2, each smoothed by three one-poles (~30 Hz) as the patch does
 *   stages    four 2nd-order allpasses (Q 3), two a side, in parallel; each one's centre moves between MIDI 20 and
 *             135 by DEPTH x (1 + cos(2 pi (LFO + DIFFUSION x k / 8))) / 2, k = 3, 1 (right), 2, 0 (left)
 *   feedback  each side's two stages, halved and DC-blocked, back into the other side's input x FEEDBACK
 *   univibe   (PHASER UNIVIBE) DEPTH follows the input's level x 30 (up in 10 ms, down in 100 ms), not 1
 *   out       a side's stages + its input, x (0.25 - 0.15 (FEEDBACK - 0.5) / 0.49) / 2 (the patch's level)
 * Stereo: the patch takes one input and makes two; here the left stages take the left input and the right the
 * right (with the same signal on both, exactly the patch). The stages' coefficients (an exponential, a sine, a cosine,
 * two divides each) every 8 samples, interpolated across (the patch: every sample, then a 5-sample slide); the LFO
 * moves at most 5 Hz. PH_MAKEUP after it (outside the comparison with the export). */
#define PH_C 0.0042258f          /* the controls' smoothing: gen's fastersinfull(188.5 / FS) (its approximation: the
                                  * true sine is 0.0042743) */
#define PH_MAKEUP 2.0f           /* the patch's output is ~-9 dB under its input at FEEDBACK 0.5: made up here */

typedef struct {
    float a1, a2;                /* the coefficients now (interpolated from the last block's end) */
    float x1, x2, y1, y2;
} ph_ap_t;

static struct {
    ph_ap_t st[4];               /* 0, 1: the right side (k 3, 1); 2, 3: the left (k 2, 0) */
    float sm[4][3];              /* FEEDBACK, DEPTH, RATE, DIFFUSION: three one-poles each */
    float ph;                    /* the LFO's phase, 0..1 */
    float env;                   /* UNIVIBE's level follower (and 1 when off) */
    float fb_r, fb_l;            /* the feedback each side gets: the other side's stages, halved, DC-blocked */
    float dc[2][2];              /* the DC blockers' x1, y1 (0: the left side's, 1: the right's) */
    uint8_t primed;              /* the coefficients have a value to interpolate from */
} ph;

static uint8_t ph_mode;                          /* the phaser's mode the state was last used for */

static FM1_FPU float fx_sqrt(float x)            /* sqrt, x >= 0: Newton from the float bits (3 steps: < 1e-6) */
{
    fx_bits_t b;
    float y;
    uint32_t k;
    if (x <= 0.0f)
        return 0.0f;
    b.f = x;
    b.u = (b.u >> 1) + 0x1FC00000u;
    y = b.f;
    for (k = 0; k < 3u; k++)
        y = 0.5f * (y + x / y);
    return y;
}

static FM1_FPU float ph_sin2pi(float p)          /* sin(2 pi p), p 0..1 (fl_sincos, accurate) */
{
    float s, c;
    if (p < 0.5f) {
        fl_sincos(6.2831853f * p, &s, &c);
        return s;
    }
    fl_sincos(6.2831853f * (p - 0.5f), &s, &c);
    return -s;
}

static FM1_FPU void ph_coef(float lfo01, float *a1, float *a2)   /* a stage's allpass at the LFO's place (0..1) */
{
    float note = 20.0f + 115.0f * lfo01, f = 440.0f * fx_exp2_acc((note - 69.0f) * (1.0f / 12.0f)), w, s, c, al;
    w = 6.2831853f * f * (1.0f / FL_FS);
    w = w > 3.1415f ? 3.1415f : w;
    fl_sincos(w, &s, &c);
    al = s * 0.5f * (1.0f / 3.0f);
    *a1 = -2.0f * c / (1.0f + al);
    *a2 = (1.0f - al) / (1.0f + al);
}

static FM1_FPU void ph_reset(void)
{
    memset(&ph, 0, sizeof ph);                   /* (the patch's: every smoother and the follower from 0) */
}

/* the phaser core on n samples of l[], r[] in place: depth 0..1, rate 0..1, fb 0.5..0.99, diff 0..2, univibe 0/1
 * (the controls in the patch's units: the test drives it as the export). The controls, the LFO and UNIVIBE's follower
 * move sample by sample; the stages' coefficients are set at the end of every PH_SUB samples and interpolated across
 * (every 32 was 23 dB off the export at FEEDBACK 0.99, near self-oscillation; every 8: see tests/phaser_test.c) */
#define PH_SUB 8u
#define PH_LAG 4u                /* (1 - 0.2) / 0.2: the lag of gen's slide 5 */
static FM1_FPU void ph_run(float *l, float *r, uint32_t n, float depth, float rate, float fb, float diff, int univibe)
{
    float fbs[CTL], g[CTL], dpt[CTL], dif[CTL], phs[CTL], env[CTL], inc0, inc1, dinc;
    uint32_t i, k, j;
    static const float OFF[4] = {3.0f / 8.0f, 1.0f / 8.0f, 2.0f / 8.0f, 0.0f};
    const float target[4] = {fb, depth, rate, diff};
    /* the controls, sample by sample (the patch's three one-poles); the LFO's speed, 5 Hz x (1 - (1 - RATE)^(1/8)),
     * every PH_SUB samples, interpolated between (the eighth root is steep near 1: once a block drifted the LFO's
     * phase while RATE was still gliding) */
    inc0 = (1.0f - fx_sqrt(fx_sqrt(fx_sqrt(1.0f - ph.sm[2][2])))) * 5.0f * (1.0f / FL_FS);
    for (i = 0; i < n; i++) {
        float in = 0.5f * (l[i] + r[i]), sw;
        for (k = 0; k < 4u; k++) {
            ph.sm[k][0] += PH_C * (target[k] - ph.sm[k][0]);
            ph.sm[k][1] += PH_C * (ph.sm[k][0] - ph.sm[k][1]);
            ph.sm[k][2] += PH_C * (ph.sm[k][1] - ph.sm[k][2]);
        }
        fbs[i] = ph.sm[0][2];
        dpt[i] = ph.sm[1][2];
        dif[i] = ph.sm[3][2];
        g[i] = ((fbs[i] - 0.5f) * 2.0408163f * -0.15f + 0.25f) * 0.5f;
        sw = univibe ? (in < 0.0f ? -in : in) * 30.0f : 1.0f;      /* UNIVIBE: the level follower */
        ph.env += (sw > ph.env ? 1.0f / 441.0f : 1.0f / 4410.0f) * (sw - ph.env);
        env[i] = ph.env;
        phs[i] = ph.sm[2][2];                    /* (the smoothed RATE for now: the phases below) */
    }
    for (j = 0; j < n; j += PH_SUB) {            /* the speed at every PH_SUB-th sample, interpolated between */
        inc1 = (1.0f - fx_sqrt(fx_sqrt(fx_sqrt(1.0f - phs[j + PH_SUB - 1u])))) * 5.0f * (1.0f / FL_FS);
        dinc = (inc1 - inc0) * (1.0f / (float)PH_SUB);
        for (i = j; i < j + PH_SUB; i++) {
            inc0 += dinc;
            ph.ph += inc0;
            ph.ph -= ph.ph >= 1.0f ? 1.0f : 0.0f;
            phs[i] = ph.ph;
        }
    }
    for (j = 0; j < n; j += PH_SUB) {
        uint32_t e = j + PH_SUB - 1u, t = e - PH_LAG;   /* the coefficients' target: the sub-block's last sample, PH_LAG
                                                  * back (the patch's 5-sample slide lags a moving coefficient by 4:
                                                  * at FEEDBACK 0.99 that lag is audible to the comparison, 32 dB
                                                  * without, 54 with) */
        float dcl = dpt[t] * env[t], da1[4], da2[4], a1e[4], a2e[4];
        dcl = dcl < 0.0f ? 0.0f : dcl > 1.0f ? 1.0f : dcl;
        for (k = 0; k < 4u; k++) {
            float p = phs[t] + dif[t] * OFF[k] + 0.25f;   /* (+ 0.25: gen's cycle reads a cosine table) */
            p -= (float)(int32_t)p;
            ph_coef(0.5f * (ph_sin2pi(p) + 1.0f) * dcl, &a1e[k], &a2e[k]);
            if (!ph.primed)
                ph.st[k].a1 = a1e[k], ph.st[k].a2 = a2e[k];
            da1[k] = (a1e[k] - ph.st[k].a1) * (1.0f / (float)PH_SUB);
            da2[k] = (a2e[k] - ph.st[k].a2) * (1.0f / (float)PH_SUB);
        }
        ph.primed = 1;
        for (i = j; i <= e; i++) {
            float xr = r[i] + ph.fb_r * fbs[i], xl = l[i] + ph.fb_l * fbs[i], y[4], sr, sl, h;
            for (k = 0; k < 4u; k++) {
                ph_ap_t *s = &ph.st[k];
                float x = k < 2u ? xr : xl;
                s->a1 += da1[k];
                s->a2 += da2[k];
                y[k] = s->x2 + s->a1 * s->x1 + s->a2 * x - s->a1 * s->y1 - s->a2 * s->y2;
                s->x2 = s->x1;
                s->x1 = x;
                s->y2 = s->y1;
                s->y1 = y[k];
            }
            sr = y[0] + y[1];
            sl = y[2] + y[3];
            h = 0.5f * sl;                       /* the left side's, DC-blocked, into the right next (the patch's) */
            ph.dc[0][1] = h - ph.dc[0][0] + 0.9997f * ph.dc[0][1];
            ph.dc[0][0] = h;
            h = 0.5f * sr;                       /* and the right's into the left */
            ph.dc[1][1] = h - ph.dc[1][0] + 0.9997f * ph.dc[1][1];
            ph.dc[1][0] = h;
            ph.fb_r = ph.dc[0][1];
            ph.fb_l = ph.dc[1][1];
            l[i] = (sl + l[i]) * g[i];
            r[i] = (sr + r[i]) * g[i];
        }
        for (k = 0; k < 4u; k++)                 /* (exactly the sub-block's end values: no drift from the steps) */
            ph.st[k].a1 = a1e[k], ph.st[k].a2 = a2e[k];
    }
}

/* ======================================================================== DELAY (Solinaesque's) ===
 * A stereo echo, at 22.05 kHz between the recorder's 4-pole low-passes at 9 kHz (down, then up: the delay's echoes
 * reach ~9 kHz; its TONE darkens them further): TIME 10..650 ms (a change glides, like tape, no click), or SYNC: a
 * share of the tempo (the internal one, or the incoming MIDI clock's), FEEDBACK 0..95 %, a one-pole low-pass in the
 * loop (TONE: 0 % dark .. 100 % open), MIX added to the signal. STEREO: each side its own line; PING-PONG: the input
 * (left + right) into the left line, each repeat crossing to the other side. Its lines are int16 in the pool
 * (2 x 14 336 samples at 22.05 kHz, 56 KB): a store truncates towards 0, so every tail ends in exact silence. MIX 0:
 * the lines kept current (no feedback), so turning it on starts clean. (1.1: 0.755 -> 0.65 s, the 9 KB the screen
 * stream's copy needed, scrout.c; TIME's curve kept, its top 4 steps at 650 ms, no factory preset there) */
#define DLY_N 14336u             /* 0.650 s at 22.05 kHz */
#define DLY_MAX_X10 6500u        /* the longest TIME, ms x 10: DLY_N - 4 samples */
#define DLY_FS 22050.0f
static int16_t dly_buf[2][DLY_N] __attribute__((section(".pool")));

static struct {
    uint32_t w;
    float cur;                   /* the time now (samples at 22.05 kHz), gliding to the set one */
    float lp[2];                 /* the tone filter in each loop */
    uint8_t on;
    float dn[2][2][2], up[2][2][2];   /* the rate filters' states, a side each */
} dly;

static uint32_t dly_ms_x10(uint32_t v)           /* DELAY TIME: 10 ms x 75^(v / 100), x 10, at most 650 ms (integers: the
                                                  * screen's too) */
{
    uint32_t t = exp2_q(v * 623u / 100u, 100u);  /* (log2 75 = 6.229) */
    return t > DLY_MAX_X10 ? DLY_MAX_X10 : t;
}

static uint32_t dly_len(void)                    /* the set time in samples at 22.05 kHz (SYNC: from the tempo) */
{
    uint32_t f24 = ESYNC_F24[prm[P_ESYNC] % 11u], len;
    if (f24) {                                   /* a tick (24 a quarter) at 44.1 kHz x 256 -> 22.05 kHz */
        uint32_t tick = arp.ext && arp.tick_q8 ? arp.tick_q8 : arp_tick_q8();
        len = (tick >> 9) * f24;
    } else
        len = (uint32_t)(dly_ms_x10(prm[P_ETIME]) * 2205u / 1000u);   /* (ms x 10 -> samples at 22.05 kHz) */
    return len < 8u ? 8u : len > DLY_N - 4u ? DLY_N - 4u : len;
}

static FM1_FPU void dly_run(float *l, float *r, uint32_t n)   /* n (32) samples at 44.1 kHz, in place */
{
    float dl[CTL / 2u], dr[CTL / 2u], wl[CTL / 2u], wr[CTL / 2u];
    const float fb = 0.01f * (float)prm[P_EFB], mix = 0.01f * (float)prm[P_EMIX];
    const float t = 0.01f * (float)prm[P_ETONE], c = (0.05f + 0.95f * t * t) * 1.6f;   /* (x 1.6: the same corner at
                                                                                       * half the rate) */
    const float target = (float)dly_len();
    const int pp = prm[P_EMODE] == 1u, on = prm[P_EMIX] > 0u;
    uint32_t i, m = n / 2u, w = dly.w;
    float cur = dly.cur, lpl = dly.lp[0], lpr = dly.lp[1];
    for (i = 0; i < n; i++) {                    /* down to 22.05 kHz */
        float yl = src_4p(l[i], dly.dn[0]), yr = src_4p(r[i], dly.dn[1]);
        if (i & 1u)
            dl[i >> 1] = yl, dr[i >> 1] = yr;
    }
    if (!on || !dly.on)                          /* off, or just turned on: no glide from an old time */
        cur = target;
    for (i = 0; i < m; i++) {
        float fr, yl, yr, v;
        int32_t di;
        uint32_t a, b;
        cur += (target - cur) * 0.0004f;         /* the glide: ~110 ms */
        di = (int32_t)cur;
        fr = cur - (float)di;
        a = w >= (uint32_t)di ? w - (uint32_t)di : w + DLY_N - (uint32_t)di;
        b = a ? a - 1u : DLY_N - 1u;
        yl = (float)dly_buf[0][a] * (1.0f - fr) + (float)dly_buf[0][b] * fr;
        yr = (float)dly_buf[1][a] * (1.0f - fr) + (float)dly_buf[1][b] * fr;
        if (on) {
            lpl += (yl - lpl) * (c > 1.0f ? 1.0f : c);
            lpr += (yr - lpr) * (c > 1.0f ? 1.0f : c);
            v = 32767.0f * (pp ? 0.5f * (dl[i] + dr[i]) : dl[i]) + fb * (pp ? lpr : lpl);
            dly_buf[0][w] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
            v = (pp ? 0.0f : 32767.0f * dr[i]) + fb * (pp ? lpl : lpr);
            dly_buf[1][w] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
            wl[i] = mix * lpl * (1.0f / 32767.0f);
            wr[i] = mix * lpr * (1.0f / 32767.0f);
        } else {                                 /* off: the lines kept current, nothing added */
            v = 32767.0f * dl[i];
            dly_buf[0][w] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
            v = 32767.0f * dr[i];
            dly_buf[1][w] = (int16_t)(v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v);
            wl[i] = wr[i] = 0.0f;
        }
        if (++w >= DLY_N)
            w = 0;
    }
    dly.w = w;
    dly.cur = cur;
    dly.on = (uint8_t)on;
    dly.lp[0] = on && (lpl < -0.5f || lpl > 0.5f) ? lpl : 0.0f;   /* (a tail far below one LSB: exact 0) */
    dly.lp[1] = on && (lpr < -0.5f || lpr > 0.5f) ? lpr : 0.0f;
    for (i = 0; i < n; i++) {                    /* the echoes up to 44.1 kHz, added */
        float xl = (i & 1u) ? 0.0f : 2.0f * wl[i >> 1], xr = (i & 1u) ? 0.0f : 2.0f * wr[i >> 1];
        l[i] += src_4p(xl, dly.up[0]);
        r[i] += src_4p(xr, dly.up[1]);
    }
}

/* the rest of the chain, from sound.c after DRY/WET and the POST distortion: PHASER, then DELAY (sound.c times each:
 * fx_phaser, dly_run) */
static FM1_FPU __attribute__((noinline)) void fx_phaser(float *l, float *r, uint32_t n)
{
    uint32_t mode = prm[P_PMODE], i;
    if (mode != ph_mode) {                       /* the phaser switched on, off or over: from silence */
        ph_mode = (uint8_t)mode;
        ph_reset();
    }
    if (mode) {
        ph_run(l, r, n, 0.01f * (float)prm[P_PDEPTH], 0.01f * (float)prm[P_PRATE], 0.5f + 0.0049f * (float)prm[P_PFB],
               0.02f * (float)prm[P_PDIFF], mode == 2u);
        for (i = 0; i < n; i++)
            l[i] *= PH_MAKEUP, r[i] *= PH_MAKEUP;
    }
}

static FM1_FPU __attribute__((noinline)) void fx_delay(float *l, float *r, uint32_t n) { dly_run(l, r, n); }

static void fx_tail(float *l, float *r, uint32_t n)   /* both (the tests) */
{
    fx_phaser(l, r, n);
    fx_delay(l, r, n);
}
