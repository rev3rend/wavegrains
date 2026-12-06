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
 *   quality   ALGORITHM (P_QUAL), as Beads' four media, in the same 192 KB of pool:
 *               HI     44.1 kHz, 16-bit                   98 400 samples, 2.23 s
 *               MID    22.05 kHz, 12-bit (16 stored)      98 400, 4.46 s     Beads' vintage digital
 *               LO-FI  22.05 kHz, 8-bit mu-law            196 800, 8.93 s    Beads' clean tape
 *               TAPE   as LO-FI, the input saturated, wow & flutter on the grains' output: Beads' dirty tape
 *             At 22.05 kHz the whole engine (writing, grains, the delay, the feedback) runs at half the rate between a
 *             4-pole Butterworth low-pass at 9 kHz (before taking every other sample) and the same after (zeros
 *             stuffed between, x 2), as Beads runs its slower media. The feedback's smoothing and soft limit follow
 *             Beads' resolution (16-bit: 0.999, none; 12-bit: 0.9, 1.3; 8-bit: 0.75, 1.75). A change of mode clears
 *             the buffer and ends every grain (rec_reconfig)
 * Float on the FPU; the buffer in the pool (zero at boot: silence in HI, the mode at boot). */
#define REC_COLS 240u
#define REC_N16 98400u                   /* 16-bit entries (240 columns x 410) */
#define REC_N8 (2u * REC_N16)            /* mu-law bytes in the same memory */
#define REC_N (rec.n)                    /* the current mode's length (entries) */
#define REC_PER_COL (rec.n / REC_COLS)
#define REC_MIN_D 32u                    /* the shortest delay (delay mode, TIME 0): a block */
#define WF_N 1024u                       /* TAPE's wow & flutter line (samples at 44.1 kHz, a side) */
enum { Q_HI, Q_MID, Q_LOFI, Q_TAPE };
#define NG 32u                           /* grains at once, as Beads (16 measured on the unit: CPU 35 % with eight
                                          * voices, 2026-12-05; the grains ~5 % of it) */
#define SAFE_ZONE 256                    /* Beads' head-crossing safety zone: grains fade within it */
#define MAX_GRAIN_S 4.0f
#define MAX_PULSE_HZ 130.81278f          /* Beads' kMaxGrainFrequency */
#define XFADE_N rec.xfade                 /* 5 ms: Beads' instant crossfade (samples at the mode's rate) */
#define PREEMPT_N rec.preempt            /* 100 ms: Beads' preemptive crossfade */
#define SIMPLE_N rec.simple              /* 25 ms: below this gap between grains, the first is simply stolen */
#define DELAY_TRANS_S 1.5f               /* Beads' delay mode transition, its wet fade over 0.75 s */
#define R_FS rec.fs                      /* the engine's rate: 44 100 or 22 050 */

static int16_t rec_mem[REC_N16] __attribute__((section(".pool")));   /* 192 KB: int16 (HI, MID) or mu-law bytes */
#define REC_U8 ((uint8_t *)rec_mem)
static float rec_wf[2][WF_N];                    /* 8 KB: TAPE's wow & flutter (RAM: the pool is the delay's) */
static float mu_tab[256];                        /* mu-law byte -> -1..1 (rec_init) */

/* 4-pole Butterworth low-pass at 9 kHz (44.1 kHz): two biquads (python, RBJ cookbook, Q 0.5412 and 1.3066) */
static const float SRC_C[2][5] = {{0.189710675f, 0.379421349f, 0.189710675f, -0.301774992f, 0.060617691f},
                                  {0.261719969f, 0.523439937f, 0.261719969f, -0.416321019f, 0.463200893f}};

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
    uint32_t n;                  /* the buffer's length in entries (REC_N16 or REC_N8) */
    float fs;                    /* the engine's rate */
    int32_t xfade, preempt, simple;   /* Beads' crossfade times at that rate */
    uint8_t mode, mu, half;      /* the quality mode the buffer holds; mu-law bytes; at half the rate */
    float fb_lp, fb_soft, hp_r;  /* Beads' feedback smoothing and soft limit for the resolution; the DC blocker's pole */
    float src_dn[2][2], src_up[2][2][2];   /* the rate filters' states (biquad DF-II transposed) */
    float wf_ph1, wf_ph2, wf_drift, wf_target;   /* TAPE: the wow's and the flutter's phases, a slow random drift */
    uint32_t wf_w;
    volatile uint32_t mode_pub;  /* bumped by every reconfiguration (the screen redraws the strip) */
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
    volatile uint8_t cap;        /* grains allowed at once now: NG, lowered while the audio ISR is near its limit
                                  * (rec_load); 0 at boot means NG */
    uint8_t cap_t;               /* halves since the cap last moved */
} rec = {.n = REC_N16, .fs = 44100.0f, .xfade = 220, .preempt = 4410, .simple = 1102, .fb_lp = 0.999f,
           .hp_r = 0.9943f, .rnd = 0x6C8E9CF5u, .trans = -1.5f};

static __attribute__((always_inline)) inline uint32_t rec_wrap(int32_t i) { return (uint32_t)(i < 0 ? i + (int32_t)REC_N : i >= (int32_t)REC_N ? i - (int32_t)REC_N : i); }

/* the buffer's samples, -1..1, by mode (the grains read four a sample: Hermite) */
static FM1_FPU __attribute__((always_inline)) inline float rec_get(uint32_t i)
{
    return rec.mu ? mu_tab[REC_U8[i]] : (float)rec_mem[i] * (1.0f / 32768.0f);
}

static __attribute__((always_inline)) inline uint8_t mu_enc(int32_t pcm)               /* G.711 mu-law (16-bit in) */
{
    uint32_t sign = 0, exp = 7u, mask = 0x4000u, mant;
    if (pcm < 0) {
        pcm = -pcm;
        sign = 0x80u;
    }
    pcm = pcm > 32635 ? 32635 : pcm;
    pcm += 0x84;
    while (exp && !((uint32_t)pcm & mask))
        exp--, mask >>= 1;
    mant = ((uint32_t)pcm >> (exp + 3u)) & 0x0Fu;
    return (uint8_t)~(sign | exp << 4 | mant);
}

static int32_t mu_dec(uint8_t u)
{
    int32_t e, m, v;
    u = (uint8_t)~u;
    e = (u >> 4) & 7;
    m = u & 15;
    v = ((m << 3) + 0x84) << e;
    v -= 0x84;
    return (u & 0x80u) ? -v : v;
}

static FM1_FPU __attribute__((always_inline)) inline void rec_put(uint32_t i, float s)   /* s -1..1 */
{
    int32_t v = (int32_t)(s * 32767.0f);
    if (rec.mu)
        REC_U8[i] = mu_enc(v);
    else
        rec_mem[i] = (int16_t)(rec.mode == Q_MID ? v & ~15 : v);   /* (MID: 12 bits) */
}

static int32_t rec_peek(uint32_t i)               /* main loop (the strip): the sample, 16-bit scale */
{
    return rec.mu ? mu_dec(REC_U8[i]) : rec_mem[i];
}

/* the grain cap (once a half buffer, sound.c): the audio ISR's load (audio.c audio_cpu_q8, /256 of a half, averaged
 * over ~93 ms) above 85 %: one grain fewer every 4 halves (~12 ms); below 70 %: one more every 32 (~93 ms, the
 * average's own time); never under 8. Found on the unit (2026-12-07): 32 long grains at 130 a second in HI with every
 * effect on asked for 151 % of the time there is; capped, the texture thins a little instead of the sound breaking */
#define CAP_MIN 8u
static void rec_load(uint32_t cpu_q8)
{
    uint32_t cap = rec.cap ? rec.cap : NG;
    rec.cap_t++;
    if (cpu_q8 > 218u && cap > CAP_MIN && rec.cap_t >= 4u)
        cap--, rec.cap_t = 0;
    else if (cpu_q8 < 179u && cap < NG && rec.cap_t >= 32u)
        cap++, rec.cap_t = 0;
    rec.cap = (uint8_t)cap;
}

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
    {   /* the cap (rec_load): above it, the active grains with the least left (not already fading) fade in 5 ms,
         * as many as it takes to leave room for this one */
        uint32_t cap = rec.cap ? rec.cap : NG, live = 0;
        for (k = 0; k < NG; k++)
            live += &rec.g[k] != g && !grain_done(&rec.g[k]) && rec.g[k].steal_dec == 0.0f;
        while (live >= cap) {
            int32_t best = -1, br = 0x7FFFFFFF;
            for (k = 0; k < NG; k++)
                if (&rec.g[k] != g && !grain_done(&rec.g[k]) && rec.g[k].steal_dec == 0.0f && rec.g[k].remaining < br)
                    br = rec.g[k].remaining, best = (int32_t)k;
            if (best < 0)
                break;
            grain_fade(&rec.g[best], XFADE_N);
            if (rec.g[best].steal_dec == 0.0f)   /* (a grain with less left than the fade: it ends by itself) */
                rec.g[best].steal_dec = 1.0f / (float)XFADE_N;
            live--;
        }
    }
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

/* one grain over [a, b) of the block: w0 the write head at the block's start. The hot loop of the instrument (32
 * grains x 44 100 samples a second in HI): the grain's fields in locals (a store to ol / or_ could alias them, which
 * reloads every field every sample), the storage's branch taken once (mu: a template parameter, the two cases
 * compiled apart), Hermite's four reads direct when they do not wrap, the head-crossing fade only near the head, the
 * envelope's curve skipped while it sustains (measured on the unit 2026-12-07: 32 long grains in HI were over 100 %
 * of the audio ISR's time with the effects) */
static FM1_FPU __attribute__((always_inline)) inline void grain_render_t(grain_t *g, uint32_t w0, uint32_t a,
                                                                          uint32_t b, float *ol, float *or_, int frozen,
                                                                          const int mu)
{
    const int32_t n = (int32_t)REC_N, tail = n << 10, zone = SAFE_ZONE << 10;
    const int16_t *b16 = rec_mem;
    const uint8_t *b8 = REC_U8;
    int32_t delay = g->delay, rem = g->remaining;
    const int32_t adv = (frozen ? 0 : 1024) - g->speed;
    float ph = g->ph, steal = g->steal;
    const float steal_dec = g->steal_dec, gl = g->gl, gr = g->gr, smooth = g->smooth;
    uint32_t stage = g->stage, i;
    int32_t head = frozen ? (int32_t)w0 - 1 : (int32_t)w0;   /* the newest sample: w0 + i (frozen: the last one) */
    float inc = g->inc[stage < GE_DONE ? stage : 0];
#define RG(k) (mu ? mu_tab[b8[k]] : (float)b16[k] * (1.0f / 32768.0f))
    for (i = a; i < b; i++) {
        int32_t di, idx;
        float f, x0, x1, x2, x3, c, v, w, aa, bn, s, e;
        delay += adv;
        if (delay < 0 || delay >= tail) {        /* Beads' STOP policy: it would cross the write head */
            delay = 0;
            stage = GE_DONE;
            break;
        }
        di = delay >> 10;
        f = (float)(delay & 1023) * (1.0f / 1024.0f);
        /* the sample di (+ f) behind the newest one: Hermite between the older (di + 1) and the newer (di) */
        idx = (frozen ? head : head + (int32_t)i) - di;
        idx = idx < 0 ? idx + n : idx >= n ? idx - n : idx;
        idx = idx < 0 ? idx + n : idx;
        if (idx >= 2 && idx + 1 < n) {           /* (the common case: no wrap) */
            x0 = RG(idx + 1);
            x1 = RG(idx);
            x2 = RG(idx - 1);
            x3 = RG(idx - 2);
        } else {
            x1 = RG(idx);
            x0 = RG(idx + 1 < n ? idx + 1 : idx + 1 - n);
            x2 = RG(idx > 0 ? idx - 1 : n - 1);
            x3 = RG(idx > 1 ? idx - 2 : idx - 2 + n);
        }
        c = (x2 - x0) * 0.5f;                    /* (x0 newer .. x3 older; t from x1 towards x2) */
        v = x1 - x2;
        w = c + v;
        aa = w + v + (x3 - x1) * 0.5f;
        bn = w + aa;
        s = ((aa * f - bn) * f + c) * f + x1;
        if (delay < zone || delay > tail - zone) {   /* near the write head: the fade */
            int32_t d = delay >= tail / 2 ? tail - delay : delay;
            s *= r_smooth((float)d * (1.0f / (float)zone));
        }
        /* the envelope (Beads' GrainEnvelope::Render), the stealing envelope */
        if (stage == GE_SUS)
            e = 1.0f;
        else {
            float t = stage == GE_ATK ? ph : 1.0f - ph, base = stage == GE_ATK ? t : (t * t) * (t * t);
            e = base + (r_smooth(t) - base) * smooth;
        }
        ph += inc;
        if (ph >= 1.0f) {                        /* the next stage */
            float over = (ph - 1.0f) / inc;
            stage++;
            inc = g->inc[stage < GE_DONE ? stage : 0];
            ph = stage < GE_DONE ? over * inc : 0.0f;
        }
        steal -= steal_dec;
        s *= e * (steal > 0.0f ? steal : 0.0f);
        ol[i] += s * gl;
        or_[i] += s * gr;
        rem--;
        if (stage >= GE_DONE || steal <= 0.0f)
            break;
    }
#undef RG
    g->delay = delay;
    g->ph = ph;
    g->steal = steal;
    g->stage = (uint8_t)stage;
    g->remaining = stage >= GE_DONE || steal <= 0.0f ? 0 : rem;
}

static FM1_FPU void grain_render(grain_t *g, uint32_t w0, uint32_t a, uint32_t b, float *ol, float *or_, int frozen)
{
    if (rec.mu)
        grain_render_t(g, w0, a, b, ol, or_, frozen, 1);
    else
        grain_render_t(g, w0, a, b, ol, or_, frozen, 0);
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
        y = rec_get(r) * gain;
        ol[i] += y;
        or_[i] += y;
        if (i == n - 1u)
            rec.r_pub = r;
    }
    rec.loop = loop;
    rec.win_pub = frozen ? d : 0u;
}

static FM1_FPU __attribute__((always_inline)) inline float r_softclip(float x)         /* stmlib's SoftClip */
{
    return x < -3.0f ? -1.0f : x > 3.0f ? 1.0f : x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

/* the engine at its rate: n frames of dry[] (the flute) recorded; the wet signal (grains, or the delay) into wl[],
 * wr[]. gate: a note is held (SEED KEYS' density gate); clock: SEED CLOCK's ticks this block */
static FM1_FPU void rec_core(const float *dry, float *wl, float *wr, uint32_t n, int gate, uint32_t clock)
{
    uint32_t i, k, w0 = rec.w, frozen = rec.freeze, np, a, active = 0, nseed = 0;
    uint8_t at[12];
    float frac[12], tr[12], regular, gin = (float)prm[P_INPUT] * (1.0f / 70.0f);
    float fb = 0.01f * (float)prm[P_FDBK], fade, dmode, maxg;
    int smode = prm[P_SMODE];
    /* the delay mode's transition (SIZE fully clockwise), Beads' hysteresis */
    dmode = rec.trans > 0.0f;
    rec.trans += ((float)prm[P_SIZE] > (dmode ? 98.0f : 99.0f) ? 1.0f : -1.0f) * (float)n * (1.0f / R_FS);
    rec.trans = rec.trans < -DELAY_TRANS_S ? -DELAY_TRANS_S : rec.trans > DELAY_TRANS_S ? DELAY_TRANS_S : rec.trans;
    dmode = rec.trans > 0.0f;
    rec.delay_mode = (uint8_t)dmode;
    fade = (rec.trans < 0.0f ? -rec.trans : rec.trans) * (1.0f / 0.75f);
    fade = r_smooth(fade > 1.0f ? 1.0f : fade);
    /* write the block: the flute + the feedback (one block late), the input limiter (Beads' Limiter, 0.95); at 12
     * and 8 bits Beads' soft limit around it (GranularProcessor::ProcessInternal) */
    maxg = dmode ? 1.5f : 3.0f;
    for (i = 0; i < n; i++) {
        float in = dry[i] * gin, s, pk, gain;
        if (rec.mode == Q_TAPE)                  /* TAPE: the input saturated */
            in = 0.85f * r_softclip(1.4f * in);
        s = in + (rec.fb_soft != 0.0f ? rec.fbk[i] * fb * (maxg / rec.fb_soft) : rec.fbk[i] * fb * fb * maxg);
        pk = s < 0.0f ? -s : s;
        pk = pk > 40.0f ? 40.0f : pk;
        rec.lim_pk += (pk - rec.lim_pk) * (pk > rec.lim_pk ? 0.1f : 1.0f / R_FS);
        rec.lim_lp += (rec.lim_pk - rec.lim_lp) * (rec.lim_pk > rec.lim_lp ? 0.5f : 1.0f / R_FS);
        gain = rec.lim_lp <= 0.95f ? 1.0f : 0.95f / rec.lim_lp;
        s *= gain;
        if (rec.fb_soft != 0.0f)
            s = in + fb * (r_softclip(s * rec.fb_soft) - in);
        s = s > 1.0f ? 1.0f : s < -1.0f ? -1.0f : s;
        if (!frozen) {
            rec_put(rec.w, s);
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
    /* the feedback for the next block: the wet output, DC-blocked (40 Hz one-pole high-pass), smoothed (Beads' ONE_POLE
     * at the resolution's coefficient) */
    for (i = 0; i < n; i++) {
        float x = 0.5f * (wl[i] + wr[i]), y = x - rec.fb_hp_x + rec.hp_r * rec.fb_hp_y;
        rec.fb_hp_x = x;
        rec.fb_hp_y = y;
        rec.fb_prev += (y - rec.fb_prev) * rec.fb_lp;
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

/* a change of quality: the mode's storage, rate and constants; the buffer silent, every grain ended */
static FM1_FPU __attribute__((noinline)) void rec_reconfig(uint32_t mode)
{
    uint32_t k;
    rec.mode = (uint8_t)mode;
    rec.mu = mode >= Q_LOFI;
    rec.half = mode != Q_HI;
    rec.n = rec.mu ? REC_N8 : REC_N16;
    rec.fs = rec.half ? 22050.0f : 44100.0f;
    rec.xfade = (int32_t)(0.005f * rec.fs);
    rec.preempt = (int32_t)(0.100f * rec.fs);
    rec.simple = (int32_t)(0.025f * rec.fs);
    rec.fb_lp = mode == Q_HI ? 0.999f : mode == Q_MID ? 0.9f : 0.75f;
    rec.fb_soft = mode == Q_HI ? 0.0f : mode == Q_MID ? 1.3f : 1.75f;
    rec.hp_r = 1.0f - 6.2831853f * 40.0f / rec.fs;
    memset(rec_mem, rec.mu ? 0xFF : 0x00, sizeof rec_mem);   /* (mu-law's silence is 0xFF) */
    memset(rec_wf, 0, sizeof rec_wf);
    memset(rec.src_dn, 0, sizeof rec.src_dn);
    memset(rec.src_up, 0, sizeof rec.src_up);
    memset(rec.fbk, 0, sizeof rec.fbk);
    rec.w = rec.loop = rec.wf_w = 0;
    rec.fb_prev = rec.fb_hp_x = rec.fb_hp_y = 0.0f;
    for (k = 0; k < NG; k++) {
        rec.g[k].stage = GE_DONE;
        rec.g[k].remaining = 0;
        rec.g_pub[k] = 0xFFFFFFFFu;
    }
    rec.w_pub = 0;
    rec.mode_pub++;
}

static FM1_FPU __attribute__((always_inline)) inline float src_4p(float x, float st[2][2])   /* the 4-pole low-pass: both biquads */
{
    uint32_t b;
    for (b = 0; b < 2u; b++) {
        const float *c = SRC_C[b];
        float y = c[0] * x + st[b][0];
        st[b][0] = c[1] * x - c[3] * y + st[b][1];
        st[b][1] = c[2] * x - c[4] * y;
        x = y;
    }
    return x;
}

static FM1_FPU __attribute__((always_inline)) inline float r_sin1(float ph)            /* sin(2 pi ph), ph 0..1 (a parabola per half, refined) */
{
    float x = ph < 0.5f ? 16.0f * ph * (0.5f - ph) : -16.0f * (ph - 0.5f) * (1.0f - ph);
    return x * (0.775f + 0.225f * (x < 0.0f ? -x : x));
}

/* TAPE's wow & flutter on the wet signal (44.1 kHz): a short delay whose length moves, 0.55 Hz +- 60 samples (~9
 * cents), 6.3 Hz +- 3 (~5 cents), and a slow random drift of +- 40 (Beads' dirty tape, in spirit) */
static FM1_FPU void rec_wowflutter(float *l, float *r, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        float d, f, yl, yr;
        uint32_t di, a, b;
        rec.wf_ph1 += 0.55f / 44100.0f;         /* (constants: no divide at run time) */
        rec.wf_ph1 -= rec.wf_ph1 >= 1.0f ? 1.0f : 0.0f;
        rec.wf_ph2 += 6.3f / 44100.0f;
        rec.wf_ph2 -= rec.wf_ph2 >= 1.0f ? 1.0f : 0.0f;
        rec.wf_drift += (rec.wf_target - rec.wf_drift) * 0.00002f;
        d = 400.0f + 60.0f * r_sin1(rec.wf_ph1) + 3.0f * r_sin1(rec.wf_ph2) + 40.0f * rec.wf_drift;
        rec_wf[0][rec.wf_w] = l[i];
        rec_wf[1][rec.wf_w] = r[i];
        di = (uint32_t)d;
        f = d - (float)di;
        a = (rec.wf_w + WF_N - di) & (WF_N - 1u);
        b = (a + WF_N - 1u) & (WF_N - 1u);
        yl = rec_wf[0][a] + f * (rec_wf[0][b] - rec_wf[0][a]);
        yr = rec_wf[1][a] + f * (rec_wf[1][b] - rec_wf[1][a]);
        l[i] = yl;
        r[i] = yr;
        rec.wf_w = (rec.wf_w + 1u) & (WF_N - 1u);
    }
    if (r_uni() < 0.002f)                        /* (a new drift target now and then) */
        rec.wf_target = 2.0f * r_uni() - 1.0f;
}

/* n frames (44.1 kHz) of the flute in, the wet signal out: the mode's rate around the engine (rec_core) */
static FM1_FPU __attribute__((noinline)) void rec_block(const float *dry, float *wl, float *wr, uint32_t n, int gate)
{
    uint32_t clock = seq_seeds(), i;
    if (prm[P_QUAL] != rec.mode && prm[P_QUAL] <= Q_TAPE)
        rec_reconfig(prm[P_QUAL]);
    if (!rec.half) {
        rec_core(dry, wl, wr, n, gate, clock);
    } else {
        float d[CTL / 2u] = {0}, l[CTL / 2u], r[CTL / 2u];
        uint32_t m = n / 2u;
        for (i = 0; i < n; i++) {                /* down: the low-pass, every other sample */
            float y = src_4p(dry[i], rec.src_dn);
            if (i & 1u)
                d[i >> 1] = y;
        }
        rec_core(d, l, r, m, gate, clock);
        for (i = 0; i < n; i++) {                /* up: zeros between, x 2, the low-pass */
            float xl = (i & 1u) ? 0.0f : 2.0f * l[i >> 1], xr = (i & 1u) ? 0.0f : 2.0f * r[i >> 1];
            wl[i] = src_4p(xl, rec.src_up[0]);
            wr[i] = src_4p(xr, rec.src_up[1]);
        }
        if (rec.mode == Q_TAPE)
            rec_wowflutter(wl, wr, n);
    }
}

static FM1_FPU void rec_mu_init(void)           /* mu_tab: every mu-law byte as a float */
{
    uint32_t k;
    for (k = 0; k < 256u; k++)
        mu_tab[k] = (float)mu_dec((uint8_t)k) * (1.0f / 32768.0f);
}

static void rec_init(void)                       /* (zero state is silence; the priority list must be a permutation,
                                                  * the random generator non-zero: xorshift stays at 0 forever) */
{
    uint32_t k;
    rec_mu_init();
    if (!rec.n)                                  /* (a test's power cycle cleared the struct: HI's) */
        rec.n = REC_N16, rec.fs = 44100.0f, rec.xfade = 220, rec.preempt = 4410, rec.simple = 1102,
        rec.fb_lp = 0.999f, rec.hp_r = 0.9943f;
    rec.rnd = rec.rnd ? rec.rnd : 0x6C8E9CF5u;
    rec.trans = -DELAY_TRANS_S;
    for (k = 0; k < NG; k++) {
        rec.prio[k] = (uint8_t)k;
        rec.g[k].stage = GE_DONE;
        rec.g_pub[k] = 0xFFFFFFFFu;
    }
}
