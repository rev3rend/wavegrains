/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois
 * The grains follow Mutable Instruments' Beads (Emilie Gillet, https://github.com/pichenettes/eurorack, beads/dsp:
 * granular_player.h, delay_grain.h, grain_envelope.h, voice_stealing_envelope.h, randomized_parameter.h,
 * trigger_generator.cc, granular_processor.h, processor.cc, limiter.h; MIT licence: LICENSING.md), reimplemented in
 * C for the FM-1: the same envelopes, scheduler, randomization, density and feedback, on a mono 16-bit buffer. */
/* The recorder and the grains (audio ISR; docs/SPEC.md "The grains"). The flute's mix is written into a circular
 * buffer of 16-bit samples, always, unless FREEZE; grains read it back:
 *   a grain   a read head TIME behind the write head (+ TIME RND), moving at PITCH (+- PITCH RND, semitones; backwards
 *             in SIZE's lower third), for SIZE's duration (+ SIZE RND: 8 ms .. ~4 s, Beads' curve), under SHAPE's
 *             envelope (+ SHAPE RND: square, decay, bell, reverse), at 1 / sqrt(the grains sounding + 1), panned by
 *             STEREO; Hermite interpolation; faded near the write head and stopped where it would cross it
 *   steal     up to NG (32) grains; a new one takes the one with the least left, and the next few are faded quickly
 *             (Beads' crossfades: 5 ms, the gap between grains, 100 ms) so the texture does not break
 *   chord     the grain chord (CHORD page): PITCH RND picks one of its intervals instead of a random detune
 *   triggers  DENSITY: below the centre a regular pulse (slow at the centre, 130 Hz fully left), above it random
 *             (Poisson-like, up to 65 Hz), none at the centre. SEED FREE: always; KEYS: each note-on seeds a grain
 *             (transposed by KEY PITCH x the note - C4) and the density runs only while a note is held (Beads' gate
 *             input); CLOCK: each DIVISION of the clock seeds one (seq.c) and the density runs always
 *   delay     SIZE fully clockwise (> 99): a delay TIME behind the write head instead of grains (frozen: a loop of
 *             TIME's length), crossfaded over 1.5 s as Beads does
 *   feedback  Beads' 16-bit path: the wet output, DC-blocked (40 Hz) and smoothed, back into the input at FEEDBACK^2 x
 *             3 (grains) or x 1.5 (delay), then the input limiter (peaks above 0.95 held down): it rings, never
 *             explodes. One block late (32 samples: grains never read that close to the write head)
 *   INPUT     the recording gain, 1.0 at 70 %
 * Float on the FPU; the buffer in the pool (192 KB, zero at boot: silence). The quality modes come in milestone 4. */
#define REC_COLS 240u
#define REC_PER_COL 410u
#define REC_N (REC_COLS * REC_PER_COL)   /* 98 400 samples: 2.23 s at 44.1 kHz (HI, mono) */
#define REC_MIN_D 32u                    /* the shortest delay (delay mode, TIME 0): a block */
#define NG 32u                           /* grains at once, as Beads (16 measured on the unit: CPU 35 % with eight
                                          * voices, 2026-12-05; the grains ~5 % of it) */
#define SAFE_ZONE 256                    /* Beads' head-crossing safety zone: grains fade within it */
#define MAX_GRAIN_S 4.0f
#define MAX_PULSE_HZ 130.81278f          /* Beads' kMaxGrainFrequency */
#define XFADE_N 220                      /* 5 ms: Beads' instant crossfade */
#define PREEMPT_N 4410                   /* 100 ms: Beads' preemptive crossfade */
#define SIMPLE_N 1102                    /* 25 ms: below this gap between grains, the first is simply stolen */
#define DELAY_TRANS_S 1.5f               /* Beads' delay mode transition, its wet fade over 0.75 s */
#define R_FS 44100.0f

static int16_t rec_buf[REC_N] __attribute__((section(".pool")));

static const float INV_SQRT[NG + 1] = {     /* 1 / sqrt(k + 1), k = 0 .. NG (python, rounded) */
    1.0f, 0.70710678f, 0.57735027f, 0.5f, 0.4472136f, 0.40824829f, 0.37796447f, 0.35355339f, 0.33333333f, 0.31622777f,
    0.30151134f, 0.28867513f, 0.2773501f, 0.26726124f, 0.25819889f, 0.25f, 0.24253563f, 0.23570226f, 0.22941573f,
    0.2236068f, 0.21821789f, 0.21320072f, 0.20851441f, 0.20412415f, 0.2f, 0.19611614f, 0.19245009f, 0.18898224f,
    0.18569534f, 0.18257419f, 0.1796053f, 0.1767767f, 0.17407766f};

enum { GE_ATK, GE_SUS, GE_REL, GE_DONE };

typedef struct {
    int32_t delay;               /* behind the write head, x 1024 (Beads' DelayGrain) */
    int32_t speed;               /* x 1024, negative: backwards */
    int32_t remaining;           /* samples left (the scheduler's criterion) */
    float gl, gr;                /* the pan's gains (mono buffer: Beads' mono case) */
    float ph, inc[3], smooth;    /* the envelope: phase in its stage, the stages' increments, smoothness */
    float steal, steal_dec;      /* the voice-stealing envelope */
    uint8_t stage;
} grain_t;

static struct {
    uint32_t w;                  /* the write head */
    uint32_t loop;               /* delay mode, frozen: the read head's place in its loop */
    grain_t g[NG];
    uint8_t prio[NG];            /* the grains in stealing order (Beads' grain_priority_list_) */
    int32_t interval;            /* samples since the last grain started */
    float ph, ratio;             /* the density's pulse train: phase, the random ratio of the current interval */
    float trans;                 /* the delay mode's transition, -1.5 .. +1.5 s (> 0: delay mode) */
    float fb_prev, fb_hp_x, fb_hp_y;   /* the feedback: smoothed, DC-blocked wet output */
    float lim_pk, lim_lp;        /* the input limiter's peak followers */
    float fbk[CTL];              /* the feedback for the next block */
    uint32_t rnd;
    uint8_t seed_notes[8], n_seed;   /* SEED KEYS: notes seeded since the last block */
    volatile uint8_t freeze;     /* REC (ui.c), CC 80 (flute.c) */
    volatile uint32_t w_pub;     /* the write head (the screen's strip) */
    volatile uint32_t r_pub;     /* delay mode: the read head; grains: unused (g_pub) */
    volatile uint32_t win_pub;   /* delay mode, frozen: the loop's length (0: none) */
    volatile uint32_t g_pub[NG]; /* each grain's read position (0xFFFFFFFF: none): the strip's markers */
    volatile uint8_t active;     /* grains sounding (the screen) */
    volatile uint8_t delay_mode; /* SIZE fully clockwise */
    volatile uint32_t seeds;     /* seeds since boot: SEED KEYS note-ons, SEED CLOCK ticks (the screen, the tests) */
    volatile uint32_t grains;    /* grains started since boot (the tests) */
} rec = {.rnd = 0x6C8E9CF5u, .trans = -DELAY_TRANS_S};

static __attribute__((always_inline)) inline uint32_t rec_wrap(int32_t i) { return (uint32_t)(i < 0 ? i + (int32_t)REC_N : i >= (int32_t)REC_N ? i - (int32_t)REC_N : i); }

static void rec_seed_note(uint32_t note)         /* a note-on (keys, MIDI, the arp): SEED KEYS seeds a grain */
{
    if (prm[P_SMODE] == 1u && rec.n_seed < sizeof rec.seed_notes)
        rec.seed_notes[rec.n_seed++] = (uint8_t)note;
}

static FM1_FPU float r_uni(void)                 /* 0 .. 1 (xorshift) */
{
    rec.rnd ^= rec.rnd << 13;
    rec.rnd ^= rec.rnd >> 17;
    rec.rnd ^= rec.rnd << 5;
    return (float)(rec.rnd >> 8) * (1.0f / 16777216.0f);
}

static FM1_FPU float r_exp2(float x)             /* 2^x, -30 < x < 30: no libm */
{
    int32_t n = (int32_t)(x < 0.0f ? x - 1.0f : x);
    float f = x - (float)n, p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    for (; n > 0; n--)
        p *= 2.0f;
    for (; n < 0; n++)
        p *= 0.5f;
    return p;
}

static FM1_FPU float r_smooth(float t) { return t * t * (3.0f - 2.0f * t); }

/* Beads' RandomizedParameter, no CV: the base and a random amount (0..1) */
static FM1_FPU float r_param01(float base, float amt)   /* clamped to 0..1: uniform over the range, blended */
{
    float v = base + (r_uni() - base) * amt;
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

/* Beads' GrainEnvelope::Start: duration in samples, shape 0..1 */
static FM1_FPU void genv_start(grain_t *g, float duration, float shape)
{
    float sustain = 1.0f - 3.0f * shape, attack, release, ad, sd, rd;
    sustain = sustain < 0.0f ? 0.0f : sustain;
    shape = (shape - 0.33333333f) * 1.5f;
    if (shape < 0.0f)
        shape = 0.0f;
    else if (shape < 0.5f)
        shape = shape * shape * shape * 4.0f;
    attack = shape;
    release = (1.0f - attack) * (1.0f - sustain);
    ad = duration * attack;
    sd = duration * sustain;
    rd = duration * release;
    ad = ad > 0.0005f * R_FS * (1.0f + 3.0f * sustain) ? ad : 0.0005f * R_FS * (1.0f + 3.0f * sustain);
    sd = sd > 2.0f ? sd : 2.0f;
    rd = rd > 0.010f * R_FS ? rd : 0.010f * R_FS;
    g->inc[GE_ATK] = 1.0f / ad;
    g->inc[GE_SUS] = 1.0f / sd;
    g->inc[GE_REL] = 1.0f / rd;
    g->smooth = attack < 0.5f ? 2.0f * attack : 2.0f - 2.0f * attack;
    g->stage = GE_ATK;
    g->ph = 0.0f;
}

static FM1_FPU int grain_done(const grain_t *g) { return g->stage >= GE_DONE || g->steal <= 0.0f; }

static FM1_FPU void grain_fade(grain_t *g, int32_t n)    /* Beads' Grain::FadeOut: end within n samples */
{
    if (g->remaining > n) {
        g->steal_dec = 1.0f / (float)n;
        g->remaining = (int32_t)(g->steal * (float)n);
    }
}

/* Beads' SortGrainList (polyphonic): the grain to start is prio[0]; afterwards it goes to the back, or the list is
 * partly sorted by what is left, and the first four are faded so a stolen grain does not click */
static FM1_FPU __attribute__((noinline)) void grain_sort(void)
{
    int32_t fade[4], k, j;
    uint8_t first = rec.prio[0];
    if (rec.interval < SIMPLE_N) {               /* grains arriving fast: steal the first, it is nearly done */
        for (k = 0; k < (int32_t)NG - 1; k++)
            rec.prio[k] = rec.prio[k + 1];
        rec.prio[NG - 1u] = first;
        fade[0] = rec.interval + 1;
        fade[1] = XFADE_N;
        fade[2] = XFADE_N;
        fade[3] = PREEMPT_N;
        if (rec.interval > XFADE_N) {
            fade[0] = XFADE_N;
            fade[2] = rec.interval + 1;
        }
    } else {                                     /* the four with the least left first (a partial selection sort) */
        for (k = 0; k < 4; k++) {
            int32_t best = k;
            for (j = k + 1; j < (int32_t)NG; j++)
                if (rec.g[rec.prio[j]].remaining < rec.g[rec.prio[best]].remaining)
                    best = j;
            if (best != k) {
                uint8_t t = rec.prio[k];
                rec.prio[k] = rec.prio[best];
                rec.prio[best] = t;
            }
        }
        fade[0] = XFADE_N;
        fade[1] = XFADE_N;
        fade[2] = rec.interval;
        fade[3] = PREEMPT_N;
        if (rec.interval > PREEMPT_N) {
            fade[2] = PREEMPT_N;
            fade[3] = rec.interval;
        }
    }
    for (k = 0; k < 4; k++)
        grain_fade(&rec.g[rec.prio[k]], fade[k] > 1 ? fade[k] : 1);
    rec.interval = 0;
}

/* PITCH RND for one grain: Beads' (+- 24 semitones x the amount, uniform); with the grain chord on (CHORD page) a
 * grain instead leaves the root for one of the chord's intervals, picked at random, with the amount's probability
 * (0 %: every grain at PITCH; 100 %: every grain on a chord interval) */
static FM1_FPU float rec_pitch_rnd(void)
{
    float amt = 0.01f * (float)prm[P_PRND];
    int32_t n = 0, i, k;
    if (!prm[P_CHORD])
        return (2.0f * r_uni() - 1.0f) * 24.0f * amt;
    for (i = 0; i < CH_N; i++)
        n += chord_has(i + CH_LO);
    if (!n || r_uni() >= amt)
        return 0.0f;
    k = (int32_t)(r_uni() * (float)n);
    k = k >= n ? n - 1 : k;
    for (i = 0; i < CH_N; i++)
        if (chord_has(i + CH_LO) && k-- == 0)
            return (float)(i + CH_LO);
    return 0.0f;
}

/* a new grain (Beads' DelayGranularPlayer::Render on a trigger): the knobs, randomized, into prio[0] */
static FM1_FPU __attribute__((noinline)) void grain_start(float transpose, float regularity, float frac)
{
    grain_t *g = &rec.g[rec.prio[0]];
    float size = r_param01(0.01f * (float)prm[P_SIZE], 0.01f * (float)prm[P_SRND]);
    float time = r_param01(0.01f * (float)prm[P_TIME], 0.01f * (float)prm[P_TRND]);
    float shape = r_param01(0.01f * (float)prm[P_SHAPE], 0.01f * (float)prm[P_HRND]);
    float semis = ((float)prm[P_PITCH] - 24.0f) + transpose + rec_pitch_rnd();
    int reverse = size < 0.3333333f, n = 0;
    float shortness, dur, speed, cons, delay, amp, spread, pan, u;
    uint32_t k;
    /* the duration: Beads' ComputeGrainDuration (8 ms .. 4 s, the lower third backwards) */
    shortness = reverse ? size * 3.0f * (2.0f - size * 3.0f) : 1.0f - 1.5f * (size - 0.3333333f);
    shortness = 1.025f * shortness;
    shortness = shortness > 1.0f ? 1.0f : shortness;
    dur = r_exp2(shortness * -9.0f) * MAX_GRAIN_S * R_FS;
    speed = (reverse ? -1.0f : 1.0f) * r_exp2(semis * (1.0f / 12.0f));
    /* the start: TIME of the buffer (inside the safety zones), so the grain stays clear of the write head */
    delay = time * (float)(REC_N - 2u * (SAFE_ZONE + 1)) + (float)(SAFE_ZONE + 1);
    cons = speed - (rec.freeze ? 0.0f : 1.0f);   /* how fast it closes on the write head */
    delay -= frac * cons;
    if (cons != 0.0f) {
        float lim = (float)REC_N / (cons < 0.0f ? -cons : cons);
        dur = dur < lim ? dur : lim;
    }
    if (cons > 0.0f)
        delay = delay > dur * cons ? delay : dur * cons;
    else if (cons < 0.0f)
        delay = delay < (float)REC_N + dur * cons ? delay : (float)REC_N + dur * cons;
    /* the level and the pan: 1 / sqrt(grains + 1); the pan's spread grows with the grains and STEREO */
    for (k = 0; k < NG; k++)
        n += !grain_done(&rec.g[k]);
    amp = INV_SQRT[n];                           /* 1 / sqrt(n + 1) */
    (void)regularity;
    spread = 0.01f * (float)prm[P_STEREO] * 0.5f * (float)(n + 1);
    u = r_uni();
    pan = 0.5f + (u - 0.5f) * (spread * r_uni() < 1.0f ? spread * r_uni() : 1.0f);
    pan = pan < 0.0f ? 0.0f : pan > 1.0f ? 1.0f : pan;
    g->gl = (1.0f - pan) * (1.0f + pan) * amp;   /* Beads' mono pan law */
    g->gr = pan * (2.0f - pan) * amp;
    g->delay = (int32_t)(delay * 1024.0f);
    g->speed = (int32_t)(speed * 1024.0f);
    genv_start(g, dur, shape);
    g->ph += g->inc[GE_ATK] * frac;
    g->remaining = (int32_t)dur;
    g->steal = 1.0f;
    g->steal_dec = 0.0f;
    rec.grains++;
    grain_sort();
}

/* one grain over [a, b) of the block: w0 the write head at the block's start */
static FM1_FPU void grain_render(grain_t *g, uint32_t w0, uint32_t a, uint32_t b, float *ol, float *or_, int frozen)
{
    const int32_t tail = (int32_t)REC_N << 10, zone = SAFE_ZONE << 10;
    uint32_t i;
    int32_t adv = (frozen ? 0 : 1024) - g->speed;
    for (i = a; i < b && !grain_done(g); i++) {
        int32_t d, di, idx;
        float f, x0, x1, x2, x3, c, v, w, aa, bn, s, e, t, base, ramp;
        g->delay += adv;
        if (g->delay < 0 || g->delay >= tail) {  /* Beads' STOP policy: it would cross the write head */
            g->delay = 0;
            g->stage = GE_DONE;
            break;
        }
        d = g->delay >= tail / 2 ? tail - g->delay : g->delay;
        ramp = d < zone ? (float)d * (1.0f / (float)zone) : 1.0f;
        di = g->delay >> 10;
        f = (float)(g->delay & 1023) * (1.0f / 1024.0f);
        /* the sample di (+ f) behind the newest one: Hermite between the older (di + 1) and the newer (di) */
        idx = (frozen ? (int32_t)w0 - 1 : (int32_t)(w0 + i)) - di;   /* (the newest sample: w0 + i, written this
                                                                       * sample; frozen, the last before the stop) */
        idx = idx < 0 ? idx + (int32_t)REC_N : idx >= (int32_t)REC_N ? idx - (int32_t)REC_N : idx;
        idx = idx < 0 ? idx + (int32_t)REC_N : idx;
        x1 = (float)rec_buf[idx];
        x0 = (float)rec_buf[idx + 1 < (int32_t)REC_N ? idx + 1 : idx + 1 - (int32_t)REC_N];
        x2 = (float)rec_buf[idx > 0 ? idx - 1 : (int32_t)REC_N - 1];
        x3 = (float)rec_buf[idx > 1 ? idx - 2 : idx - 2 + (int32_t)REC_N];
        c = (x2 - x0) * 0.5f;                    /* (x0 newer .. x3 older; t from x1 towards x2) */
        v = x1 - x2;
        w = c + v;
        aa = w + v + (x3 - x1) * 0.5f;
        bn = w + aa;
        s = ((aa * f - bn) * f + c) * f + x1;
        s *= (1.0f / 32768.0f) * r_smooth(ramp);
        /* the envelope (Beads' GrainEnvelope::Render), the stealing envelope */
        if (g->stage == GE_SUS)
            e = 1.0f;
        else {
            t = g->stage == GE_ATK ? g->ph : 1.0f - g->ph;
            base = g->stage == GE_ATK ? t : (t * t) * (t * t);
            e = base + (r_smooth(t) - base) * g->smooth;
        }
        g->ph += g->inc[g->stage];
        if (g->ph >= 1.0f) {
            float over = (g->ph - 1.0f) / g->inc[g->stage];
            g->stage++;
            g->ph = g->stage < GE_DONE ? over * g->inc[g->stage] : 0.0f;
        }
        g->steal -= g->steal_dec;
        s *= e * (g->steal > 0.0f ? g->steal : 0.0f);
        ol[i] += s * g->gl;
        or_[i] += s * g->gr;
        g->remaining--;
    }
    if (grain_done(g))
        g->remaining = 0;
}

/* the density's triggers over the block: Beads' RenderPulseTrain. Returns how many, their samples and fractions */
static FM1_FPU uint32_t rec_pulses(uint32_t n, int gate, uint8_t *at, float *frac, float *regular)
{
    float d = 0.01f * (float)prm[P_DENS], f;
    uint32_t i, k = 0;
    int random = d > 0.52f;
    *regular = random ? 0.0f : 1.0f;
    if (!gate || (d >= 0.48f && d <= 0.52f))
        return 0;
    f = random ? 0.5f * MAX_PULSE_HZ / R_FS * r_exp2(-(1.0f - d) * 16.0f) : MAX_PULSE_HZ / R_FS * r_exp2(-d * 16.0f);
    if (!random)
        rec.ratio = 1.0f;
    for (i = 0; i < n; i++) {
        float fr = f * rec.ratio;
        fr = fr < 0.000001f ? 0.000001f : fr > 0.25f ? 0.25f : fr;
        rec.ph += fr;
        if (rec.ph >= 1.0f) {
            rec.ph -= 1.0f;
            if (k < 4u) {
                at[k] = (uint8_t)i;
                frac[k] = rec.ph / fr;
                k++;
            }
            if (random) {                        /* the next interval: -1 / log(1 - x), x in 0.1 .. 1 */
                float x = 0.1f + 0.9f * r_uni();
                float l = -x * (1.0f + x * (0.5f + x * (0.3333f + x * 0.25f)));
                rec.ratio = -1.0f / l;
            }
        }
    }
    return k;
}

/* delay mode (SIZE fully clockwise): the buffer TIME behind the write head; frozen, a loop of TIME's length */
static FM1_FPU void rec_delay(uint32_t w0, uint32_t n, float *ol, float *or_, float gain, int frozen)
{
    uint32_t i, d = REC_MIN_D + prm[P_TIME] * (REC_N - 2u * REC_MIN_D) / 100u, loop = rec.loop, start = 0;
    if (frozen) {                                /* the loop: the last d samples before the (stopped) write head */
        start = rec_wrap((int32_t)w0 - (int32_t)d);
        loop = loop >= d ? 0u : loop;
    }
    for (i = 0; i < n; i++) {
        uint32_t r;
        float y;
        if (frozen) {
            r = start + loop;
            r = r >= REC_N ? r - REC_N : r;
            if (++loop >= d)
                loop = 0;
        } else
            r = rec_wrap((int32_t)(w0 + i) - (int32_t)d);
        y = (float)rec_buf[r] * (1.0f / 32768.0f) * gain;
        ol[i] += y;
        or_[i] += y;
        if (i == n - 1u)
            rec.r_pub = r;
    }
    rec.loop = loop;
    rec.win_pub = frozen ? d : 0u;
}

/* n frames: dry[] (the flute) recorded; the wet signal (grains, or the delay) into wl[], wr[]. gate: a note is held
 * (SEED KEYS' density gate) */
static FM1_FPU __attribute__((noinline)) void rec_block(const float *dry, float *wl, float *wr, uint32_t n, int gate)
{
    uint32_t i, k, w0 = rec.w, frozen = rec.freeze, np, a, active = 0, nseed = 0;
    uint8_t at[12];
    float frac[12], tr[12], regular, gin = (float)prm[P_INPUT] * (1.0f / 70.0f);
    float fb = 0.01f * (float)prm[P_FDBK], fade, dmode;
    uint32_t clock = seq_seeds();
    int smode = prm[P_SMODE];
    /* the delay mode's transition (SIZE fully clockwise), Beads' hysteresis */
    dmode = rec.trans > 0.0f;
    rec.trans += ((float)prm[P_SIZE] > (dmode ? 98.0f : 99.0f) ? 1.0f : -1.0f) * (float)n * (1.0f / R_FS);
    rec.trans = rec.trans < -DELAY_TRANS_S ? -DELAY_TRANS_S : rec.trans > DELAY_TRANS_S ? DELAY_TRANS_S : rec.trans;
    dmode = rec.trans > 0.0f;
    rec.delay_mode = (uint8_t)dmode;
    fade = (rec.trans < 0.0f ? -rec.trans : rec.trans) * (1.0f / 0.75f);
    fade = r_smooth(fade > 1.0f ? 1.0f : fade);
    /* write the block: the flute + the feedback (one block late), the input limiter (Beads' Limiter, 0.95) */
    for (i = 0; i < n; i++) {
        float s = dry[i] * gin + rec.fbk[i] * fb * fb * (dmode ? 1.5f : 3.0f), pk = s < 0.0f ? -s : s, gain;
        pk = pk > 40.0f ? 40.0f : pk;
        rec.lim_pk += (pk - rec.lim_pk) * (pk > rec.lim_pk ? 0.1f : 1.0f / R_FS);
        rec.lim_lp += (rec.lim_pk - rec.lim_lp) * (rec.lim_pk > rec.lim_lp ? 0.5f : 1.0f / R_FS);
        gain = rec.lim_lp <= 0.95f ? 1.0f : 0.95f / rec.lim_lp;
        s *= gain;
        s = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
        if (!frozen) {
            rec_buf[rec.w] = (int16_t)(s * 32767.0f);
            if (++rec.w >= REC_N)
                rec.w = 0;
        }
        wl[i] = wr[i] = 0.0f;
    }
    if (dmode) {
        rec_delay(w0, n, wl, wr, fade, frozen);
        rec.n_seed = 0;
    } else {
        /* the triggers: the density (gated: KEYS only while a note is held), the seeds at the block's start */
        np = rec_pulses(n, smode != 1 || gate, at, frac, &regular);
        for (k = 0; k < np; k++)
            tr[k] = 0.0f;
        if (smode == 1)                          /* KEYS: the notes seeded, transposed by KEY PITCH */
            for (k = 0; k < rec.n_seed && np < 12u; k++, np++, nseed++) {
                at[np] = 0;
                frac[np] = 0.0f;
                tr[np] = 0.01f * (float)prm[P_KPITCH] * ((float)rec.seed_notes[k] - 60.0f);
            }
        else if (smode == 2)                     /* CLOCK: the divisions' ticks */
            for (k = 0; k < clock && np < 12u; k++, np++, nseed++) {
                at[np] = 0;
                frac[np] = 0.0f;
                tr[np] = 0.0f;
            }
        rec.n_seed = 0;
        rec.seeds += nseed;
        /* render in segments between the triggers (in order of their sample), a grain started at each */
        a = 0;
        for (;;) {
            uint32_t next = n, nk = 0xFFu, gi;
            for (k = 0; k < np; k++)
                if (at[k] != 0xFFu && at[k] < next)
                    next = at[k], nk = k;
            for (gi = 0; gi < NG; gi++)
                if (!grain_done(&rec.g[gi]))
                    grain_render(&rec.g[gi], w0, a, next, wl, wr, frozen);
            rec.interval += (int32_t)(next - a);
            if (nk == 0xFFu)
                break;
            grain_start(tr[nk], regular, frac[nk]);
            at[nk] = 0xFFu;
            a = next;
        }
        if (fade < 1.0f)                         /* (leaving delay mode: the grains fade in) */
            for (i = 0; i < n; i++)
                wl[i] *= fade, wr[i] *= fade;
        rec.win_pub = 0;
    }
    /* the feedback for the next block: the wet output, DC-blocked (40 Hz one-pole high-pass), smoothed (0.999) */
    for (i = 0; i < n; i++) {
        float x = 0.5f * (wl[i] + wr[i]), y = x - rec.fb_hp_x + 0.9943f * rec.fb_hp_y;
        rec.fb_hp_x = x;
        rec.fb_hp_y = y;
        rec.fb_prev += (y - rec.fb_prev) * 0.999f;
        rec.fbk[i] = rec.fb_prev;
    }
    for (k = 0; k < NG; k++) {                   /* the screen: where each grain reads */
        grain_t *g = &rec.g[k];
        if (grain_done(g) || dmode)
            rec.g_pub[k] = 0xFFFFFFFFu;
        else {
            rec.g_pub[k] = rec_wrap((int32_t)rec.w - 1 - (g->delay >> 10));
            active++;
        }
    }
    rec.active = (uint8_t)active;
    rec.w_pub = rec.w;
}

static void rec_init(void)                       /* (zero state is silence; the priority list must be a permutation,
                                                  * the random generator non-zero: xorshift stays at 0 forever) */
{
    uint32_t k;
    rec.rnd = rec.rnd ? rec.rnd : 0x6C8E9CF5u;
    rec.trans = -DELAY_TRANS_S;
    for (k = 0; k < NG; k++) {
        rec.prio[k] = (uint8_t)k;
        rec.g[k].stage = GE_DONE;
        rec.g_pub[k] = 0xFFFFFFFFu;
    }
}
