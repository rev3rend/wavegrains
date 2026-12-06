/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois
 * The flute model follows STK's Flute (Perry R. Cook and Gary P. Scavone, The Synthesis ToolKit in C++,
 * https://github.com/thestk/stk, src/Flute.cpp, include/Flute.h: the STK licence, MIT-style; LICENSING.md),
 * reimplemented in C for the FM-1. */
/* The flute (docs/SPEC.md "The flute"): up to 8 voices of STK's jet / bore waveguide, played by the keys (the octave
 * at the press), MIDI notes in (on the MIDI page's channel), hold and the arpeggiator (seq.c). Per voice and sample,
 * as STK's Flute::tick:
 *   breath = the breath envelope x the pressure, + breath x (NOISE x white noise + vibrato)
 *   temp   = -(the bore's last output through the loop filter (a one-pole, pole DAMP))
 *   jet    = DC-blocked (pole 0.99) jettable(the jet delay of (breath - JET REFL x temp)) + END REFL x temp;
 *            jettable x (x^2 - 1), +-1 (STK 5.0.1: the DC blocker after the jet's non-linearity, GPS 2020)
 *   bore   = the bore delay of jet; out = 0.3 x bore x the note's gain
 * The bore delay is FS / (0.66666 f) - the loop filter's phase delay - 1 (STK overblows the 1.5-period bore to the
 * note), the jet delay EMBOUCHURE x the bore's; both fractional (linear interpolation, STK's DelayL), set per block
 * (the bend, TUNE, DAMP move them). The pressure: PRESSURE (0..2) x velocity's share (VELOCITY) + AT DEPTH x
 * aftertouch (channel or the note's own). The breath envelope: linear segments (STK's ADSR), ATTACK / DECAY to
 * SUSTAIN / RELEASE in their times. Vibrato: one sine (RATE), DEPTH (+ the mod wheel), each voice's faded in over
 * DELAY from its note-on. Released, the bore loses REL_LOG2 (STK's loop would ring on for seconds); a voice
 * ends when its breath is released and its output has stayed below -80 dB for 50 ms;
 * a stolen voice fades out over 2 ms first. Float on the FPU; the delay lines in the pool (48 KB, zero at boot). */
#define NV 8u
#define BORE_N 1024u             /* the bore's line: FS / (0.667 x 64.6 Hz): C2 (MIDI 36) is the lowest note (lower
                                  * ones stay at C2's length); halved 2026-12-07 for the delay's memory: below A#2 the
                                  * model overblows to the twelfth anyway */
#define JET_N 512u               /* (EMBOUCHURE x the bore: 0.6 x 1011 at C2 would want 607: clamped) */
#define NOTE_KEY0 53u            /* note key 0 is F3 (hal/fm1_input.h fm1_in.notes) */
#define KEY_VEL 100u             /* the keys have no velocity: they play (and send) this */
#define FL_FS 44100.0f
#define QUIET_N 2205u            /* 50 ms below FL_QUIET after the release: the voice is free */
#define FL_QUIET 0.0001f
#define STEAL_N 88u              /* a stolen voice's fade (2 ms) */
#define OUT_SCALE 0.3f           /* STK's output scaling */
#define FL_MIX 0.6f              /* the voices' sum before VOLUME (measured at VOLUME 80 %, velocity 100, 2026-12-05):
                                  * one voice peaks ~-14.5 dBFS, a four-note chord reaches the soft clip's knee
                                  * (-6 dBFS), eight go into it gently. At 1.0 a four-note chord spent 25 % of its time
                                  * in the knee (audible) */
#ifndef FL_TUNE_FIX
#define FL_TUNE_FIX 1.0f         /* the tuning correction (fl_render); tests/flute_test.c builds with 0 to compare the
                                  * bare model with STK's at the same frequency */
#endif
#define REL_LOG2 (-0.0015f)      /* the bore's loss while the breath is released, log2 a sample of the loop: STK's
                                  * loop has a gain of ~1 at JET REFL + END REFL = 1 once the breath stops (the jet
                                  * table's slope is -1 at 0), so a low note rang for seconds. Applied once a pass
                                  * round the loop as 2^(REL_LOG2 x the bore's length): every note dies alike, -80 dB
                                  * ~0.2 s after its breath (0.99896 a sample), as a flute does when the player stops */
enum { VS_IDLE, VS_ATK, VS_DEC, VS_SUS, VS_REL };

static float fl_bore[NV][BORE_N] __attribute__((section(".pool")));
static float fl_jet[NV][JET_N] __attribute__((section(".pool")));

typedef struct {
    uint32_t bw, jw;             /* the lines' write heads */
    float last;                  /* the bore's last output (STK's boreDelay_.lastOut()) */
    float lp, dcx, dcy;          /* the loop filter's state, the DC blocker's */
    float env;                   /* the breath envelope, 0..1 */
    float fade;                  /* 1, or a stolen voice's fade to 0 */
    float vib_t;                 /* seconds since its note-on (the vibrato's DELAY) */
    uint32_t quiet;              /* samples below FL_QUIET since its release ended */
    uint32_t rng;                /* its breath noise */
    uint32_t age;
    uint8_t note, vel, stage, next;   /* next: a stolen voice's new note (0: none) */
    uint8_t next_vel;
} fvoice_t;

static struct {
    fvoice_t v[NV];
    uint32_t age;
    uint32_t keys;               /* the keys as the last block saw them */
    uint8_t key_note[27];        /* the note each held key sounds (the octave at its press: its off matches) */
    uint32_t keyset[4], midiset[4];   /* the notes held: by the keys, by MIDI in */
    uint32_t prev_want[4];       /* the notes wanted last block (only new ones take a voice) */
    uint8_t vel[128];            /* each note's velocity, as its note-on set it (the keys: KEY_VEL) */
    uint8_t pat[128];            /* poly aftertouch per note */
    uint8_t chat;                /* channel aftertouch */
    uint8_t mod;                 /* the mod wheel (CC 1) */
    uint8_t sustain;             /* the sustain pedal (CC 64): hold while down */
    int16_t bend;                /* -8192..8191 */
    float vib_ph;                /* the vibrato's phase, 0..1 */
    volatile uint8_t stop_req;   /* app_audio_stop: every voice silent and forgotten */
    volatile uint8_t pc_req;     /* ISR -> main loop: a program change received, + 1 (data.c loads it) */
    volatile uint8_t keys_mute;  /* main loop -> ISR: the keys set the grain chord (CHORD page), not notes */
    volatile uint8_t sounding;   /* voices sounding (the screen) */
    volatile uint32_t lit;       /* the note keys that sound (their LEDs) */
} fl;

/* ------------------------------------------------------------ float helpers (FPU) --- */
static FM1_FPU float fl_exp2(float x)            /* 2^x, -24 < x < 24: no libm */
{
    int32_t n = (int32_t)(x < 0.0f ? x - 1.0f : x);
    float f = x - (float)n, p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    for (; n > 0; n--)
        p *= 2.0f;
    for (; n < 0; n++)
        p *= 0.5f;
    return p;
}

static FM1_FPU float fl_sin1(float ph)           /* sin(2 pi ph), ph 0..1: a parabola per half, refined (< 0.1 %) */
{
    float x = ph < 0.5f ? 16.0f * ph * (0.5f - ph) : -16.0f * (ph - 0.5f) * (1.0f - ph);
    return x * (0.775f + 0.225f * (x < 0.0f ? -x : x));
}

static FM1_FPU float fl_atan(float z)            /* atan(z), z >= 0 (|error| < 2e-6 rad: a minimax polynomial) */
{
    int inv = z > 1.0f;
    float z2, a;
    if (inv)
        z = 1.0f / z;
    z2 = z * z;
    a = z * (0.99997726f + z2 * (-0.33262347f + z2 * (0.19354346f + z2 * (-0.11643287f + z2 * (0.05265332f +
                                                                                           z2 * -0.01172120f)))));
    return inv ? 1.5707963f - a : a;
}

static FM1_FPU void fl_sincos(float w, float *s, float *c)   /* sin, cos of 0 <= w <= pi (Taylor to w^11 / w^12) */
{
    int back = w > 1.5707963f;
    float x = back ? 3.1415927f - w : w, x2 = x * x;
    *s = x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f * (1.0f - x2 / 110.0f)))));
    *c = 1.0f - x2 / 2.0f * (1.0f - x2 / 12.0f * (1.0f - x2 / 30.0f * (1.0f - x2 / 56.0f * (1.0f - x2 / 90.0f *
                                                                                         (1.0f - x2 / 132.0f)))));
    if (back)
        *c = -*c;
}

/* the one-pole's phase delay at w (radians a sample), pole p: atan(p sin w / (1 - p cos w)) / w (STK's
 * filter_.phaseDelay(), the tuning of the bore). Accurate: an error of 0.005 rad was 0.08 samples of the bore at A4,
 * enough to move a note's onset away from STK's (tests/flute_test.c) */
static FM1_FPU float fl_pdelay(float p, float w)
{
    float s, c, den;
    fl_sincos(w, &s, &c);
    den = 1.0f - p * c;
    return den > 1e-6f ? fl_atan(p * s / den) / w : 0.0f;
}

/* ------------------------------------------------------------ notes --- */
static __attribute__((noinline)) void fl_clear(uint32_t i)   /* a voice from silence: its lines and states zero */
{
    uint32_t k;
    for (k = 0; k < BORE_N; k++)
        fl_bore[i][k] = 0.0f;
    for (k = 0; k < JET_N; k++)
        fl_jet[i][k] = 0.0f;
    fl.v[i].bw = fl.v[i].jw = 0;
    fl.v[i].last = fl.v[i].lp = fl.v[i].dcx = fl.v[i].dcy = 0.0f;
}

static void fl_start(uint32_t i, uint32_t note, uint32_t vel)
{
    fvoice_t *v = &fl.v[i];
    if (v->stage == VS_IDLE)
        fl_clear(i);
    v->note = (uint8_t)note;
    v->vel = (uint8_t)vel;
    v->stage = VS_ATK;
    v->fade = 1.0f;
    v->next = 0;
    v->vib_t = 0.0f;
    v->quiet = 0;
    v->rng = v->rng ? v->rng : 0x2545F491u + i * 0x9E3779B9u;
    v->age = ++fl.age;
    rec_seed_note(note);                         /* SEED KEYS (rec.c) */
}

static __attribute__((noinline)) void voice_on(uint32_t note)
{
    uint32_t i, best = 0, nv = prm[P_VOICES], vel = fl.vel[note] ? fl.vel[note] : KEY_VEL;
    nv = nv < 1u ? 1u : nv > NV ? NV : nv;
    for (i = 0; i < nv; i++)                     /* sounding already (a retrigger): its attack again */
        if (fl.v[i].stage != VS_IDLE && fl.v[i].note == note && !fl.v[i].next) {
            fl.v[i].stage = VS_ATK;
            fl.v[i].vel = (uint8_t)vel;
            fl.v[i].age = ++fl.age;
            rec_seed_note(note);
            return;
        }
    for (i = 0; i < nv; i++) {                   /* a free voice, else the oldest */
        if (fl.v[i].stage == VS_IDLE) {
            best = i;
            break;
        }
        if (fl.v[i].age < fl.v[best].age)
            best = i;
    }
    if (fl.v[best].stage == VS_IDLE)
        fl_start(best, note, vel);
    else {                                       /* stolen: fade out over 2 ms, then the new note (fl_render) */
        fl.v[best].next = (uint8_t)note;
        fl.v[best].next_vel = (uint8_t)vel;
        fl.v[best].age = ++fl.age;
    }
}

static __attribute__((noinline)) void voice_off(uint32_t note)
{
    uint32_t i;
    for (i = 0; i < NV; i++) {
        if (fl.v[i].next == note && fl.v[i].next)
            fl.v[i].next = 0, fl.v[i].stage = VS_REL;   /* (a stolen voice's new note let go before it started) */
        else if ((fl.v[i].stage == VS_ATK || fl.v[i].stage == VS_DEC || fl.v[i].stage == VS_SUS) && fl.v[i].note == note)
            fl.v[i].stage = VS_REL;
    }
}

static int fl_gate(const fvoice_t *v) { return v->stage == VS_ATK || v->stage == VS_DEC || v->stage == VS_SUS; }

/* a CC on the channel: a parameter (PRM_CC, 0..127 onto its range), a switch (>= 64 on), the standard ones */
static __attribute__((noinline)) void fl_cc(uint32_t d1, uint32_t d2)
{
    uint32_t id, w;
    if (d1 == 123u || d1 == 120u) {
        for (w = 0; w < 4u; w++)
            fl.midiset[w] = fl.keyset[w] = arp.latched[w] = 0;
        fl.sustain = 0;
        return;
    }
    switch (d1) {
    case CC_MOD: fl.mod = (uint8_t)d2; return;
    case CC_SUSTAIN: fl.sustain = d2 >= 64u; return;
    case CC_FREEZE: rec.freeze = d2 >= 64u; return;
    case CC_ARP: arp.on = d2 >= 64u; return;
    case CC_HOLD: arp.hold = d2 >= 64u; return;
    default: break;
    }
    for (id = 0; id < NPRM; id++)
        if (PRM_CC[id] == d1) {
            prm[id] = (uint8_t)prm_from_cc(id, d2);
            return;
        }
}

/* one message: real-time (any channel: clock, start, continue, stop); a channel message on the MIDI page's channel
 * (OMNI: any): notes with their velocity, CCs, pitch bend, aftertouch, program change */
static __attribute__((noinline)) void fl_midi(uint32_t pkt)
{
    uint32_t st = (pkt >> 8) & 0xF0u, ch = (pkt >> 8) & 0x0Fu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu, w;
    if (pkt == MIDI_LOST) {
        for (w = 0; w < 4u; w++)
            fl.midiset[w] = 0;
        fl.sustain = 0;
        return;
    }
    if ((pkt & 0xFu) == 0xFu && ((pkt >> 8) & 0xFFu) >= 0xF8u) {
        seq_rt((pkt >> 8) & 0xFFu);
        return;
    }
    if (prm[P_MCHAN] && ch != prm[P_MCHAN] - 1u)
        return;
    switch (st) {
    case 0x90u:
        if (d2) {
            fl.vel[d1] = (uint8_t)d2;
            seq_bit(fl.midiset, d1);
            break;
        }
        /* fall through: velocity 0 is a note-off */
    case 0x80u: fl.midiset[d1 >> 5] &= ~(1u << (d1 & 31u)); break;
    case 0xB0u: fl_cc(d1, d2); break;
    case 0xE0u: fl.bend = (int16_t)((int32_t)(d1 | d2 << 7) - 8192); break;
    case 0xD0u: fl.chat = (uint8_t)d1; break;
    case 0xA0u: fl.pat[d1] = (uint8_t)d2; break;
    case 0xC0u: fl.pc_req = (uint8_t)(d1 + 1u); break;
    default: break;
    }
}

static __attribute__((noinline)) void fl_keys(uint32_t keys)   /* the keys' edges -> keyset (the octave at the press) */
{
    uint32_t down = keys & ~fl.keys, up = fl.keys & ~keys, k;
    fl.keys = keys;
    while (up) {
        uint32_t n;
        k = (uint32_t)__builtin_ctz(up);
        up &= up - 1u;
        n = fl.key_note[k];
        fl.keyset[n >> 5] &= ~(1u << (n & 31u));
    }
    while (down) {
        int32_t note;
        k = (uint32_t)__builtin_ctz(down);
        down &= down - 1u;
        note = (int32_t)(NOTE_KEY0 + k) + 12 * ((int32_t)prm[P_OCT] - 2);
        note = note < 0 ? 0 : note > 127 ? 127 : note;
        fl.key_note[k] = (uint8_t)note;
        fl.vel[note] = KEY_VEL;
        fl.pat[note] = 0;
        seq_bit(fl.keyset, (uint32_t)note);
    }
}

static __attribute__((noinline)) void fl_stop(void)
{
    uint32_t i;
    fl.stop_req = 0;
    for (i = 0; i < NV; i++)
        fl.v[i].stage = VS_IDLE, fl.v[i].env = 0.0f, fl.v[i].next = 0;
    for (i = 0; i < 4u; i++)
        fl.midiset[i] = fl.keyset[i] = arp.latched[i] = fl.prev_want[i] = 0;
    fl.sustain = 0;
    fl.keys = fm1_in.notes;                      /* a key still held plays again only when pressed again */
    fl.sounding = 0;
    fl.lit = 0;
}

/* the notes: keys, MIDI, hold (SEQ or the sustain pedal), the arp -> the voices' gates, MIDI out */
static __attribute__((noinline)) void fl_notes(uint32_t n)
{
    uint32_t phys[4], in[4], want[4], out[4], w, i, hold = arp.hold, keys = fl.keys_mute ? 0u : fm1_in.notes;
    if (keys != fl.keys)
        fl_keys(keys);
    for (w = 0; w < 4u; w++)
        phys[w] = fl.keyset[w] | fl.midiset[w];
    arp.hold = (uint8_t)(hold || fl.sustain);    /* (the pedal holds as SEQ does, while down) */
    seq_hold(phys, in);
    arp.hold = (uint8_t)hold;
    if (arp.on)
        arp_block(in, want, n);
    else {
        for (w = 0; w < 4u; w++)
            want[w] = in[w];
        arp.note = -1;
        arp.note_pub = -1;
    }
    for (i = 0; i < NV; i++) {                   /* gates off for the notes no longer wanted */
        uint32_t nt = fl.v[i].next ? fl.v[i].next : fl.v[i].note;
        if ((fl_gate(&fl.v[i]) || fl.v[i].next) && !((want[nt >> 5] >> (nt & 31u)) & 1u))
            voice_off(nt);
    }
    for (w = 0; w < 4u; w++) {                   /* and on for the ones new this block (a held note that lost its
                                                  * voice to a newer one stays silent: no stealing back and forth) */
        uint32_t bits = want[w] & ~fl.prev_want[w];
        fl.prev_want[w] = want[w];
        while (bits) {
            uint32_t b = (uint32_t)__builtin_ctz(bits), nt = (w << 5) + b, on = 0;
            bits &= bits - 1u;
            for (i = 0; i < NV; i++)
                on |= (fl.v[i].next == nt && fl.v[i].next) || (!fl.v[i].next && fl_gate(&fl.v[i]) && fl.v[i].note == nt);
            if (!on)
                voice_on(nt);
        }
    }
    for (w = 0; w < 4u; w++)                     /* MIDI out: the panel's notes, or the arp's (MIDI's not echoed) */
        out[w] = arp.on ? want[w] : want[w] & ~(fl.midiset[w] & ~fl.keyset[w] & ~arp.latched[w]);
    seq_out(out);
}

/* ------------------------------------------------------------ the voices (FPU) --- */
typedef struct {                 /* a block's settings, mapped once from prm[] */
    float press, vels, atdep, noise, jr, er, pole, b0, jet, emb_ct, vdepth, vib, vdelay;
    float d_atk, d_dec, d_rel, sus;   /* the envelope's steps a sample */
    float semis;                 /* the bend and TUNE, semitones */
} fl_set_t;

static FM1_FPU float fl_step(uint32_t v, float log2_span)   /* a segment's step a sample: 1 / (1 ms x 2^(span v/100) x FS) */
{
    return 1.0f / (0.001f * fl_exp2(log2_span * 0.01f * (float)v) * FL_FS);
}

static FM1_FPU void fl_settings(fl_set_t *s, uint32_t n)
{
    float rate = 0.1f * fl_exp2(6.907f * 0.01f * (float)prm[P_VRATE]);   /* 0.1 .. 12 Hz */
    if (arp.lfo_restart) {
        arp.lfo_restart = 0;
        fl.vib_ph = 0.0f;
    }
    fl.vib_ph += rate * (float)n * (1.0f / FL_FS);
    if (fl.vib_ph >= 1.0f)
        fl.vib_ph -= 1.0f;
    s->vib = fl_sin1(fl.vib_ph);
    s->press = 0.02f * (float)prm[P_PRESS];                  /* 0 .. 2 */
    s->vels = 0.01f * (float)prm[P_VELS];
    s->atdep = 0.005f * (float)prm[P_ATDEP];                 /* 0 .. 0.5 */
    s->noise = 0.004f * (float)prm[P_NOISE];                 /* 0 .. 0.4 (STK's noiseGain_) */
    s->jr = 0.01f * (float)prm[P_JREFL];
    s->er = 0.01f * (float)prm[P_EREFL];
    s->pole = 0.0095f * (float)prm[P_DAMP];                  /* 0 .. 0.95 */
    s->b0 = 1.0f - s->pole;
    s->jet = 0.05f + 0.0055f * (float)prm[P_EMB];            /* 0.05 .. 0.6 of the bore */
    s->emb_ct = -4.0f * ((float)prm[P_EMB] - 59.0f);         /* (the tuning's EMBOUCHURE term, cents) */
    s->vdepth = 0.004f * (float)prm[P_VDEPTH] + 0.2f / 127.0f * (float)fl.mod;   /* 0 .. 0.4, + 0.2 the wheel */
    s->vdelay = 0.02f * (float)prm[P_VDELAY];                /* 0 .. 2 s */
    s->sus = 0.01f * (float)prm[P_SUS];
    s->d_atk = fl_step(prm[P_ATK], 12.288f);                 /* 1 ms .. 5 s */
    s->d_dec = fl_step(prm[P_DEC], 12.288f) * (1.0f - s->sus);   /* (1 to SUSTAIN in DECAY) */
    s->d_rel = fl_step(prm[P_REL], 12.966f);                 /* (1 to 0 in RELEASE: STK's rate) */
    s->semis = (float)fl.bend * (float)prm[P_BEND] * (1.0f / 8192.0f) + ((float)prm[P_TUNE] - 100.0f) * 0.01f;
}

/* one voice, n samples, added to o[] */
static FM1_FPU void fl_render(uint32_t vi, const fl_set_t *s, float *o, uint32_t n)
{
    fvoice_t *v = &fl.v[vi];
    float *bore = fl_bore[vi], *jet = fl_jet[vi];
    float f, w, D, Dj, fb, fj, press, gain, rel, env = v->env, vibg, last = v->last, lp = v->lp, dcx = v->dcx, dcy = v->dcy;
    uint32_t i, ib, ij, bw = v->bw, jw = v->jw, rng = v->rng, at;
    /* the delays: the bore FS / (0.66666 f) - the loop filter's phase delay - 1, the jet EMBOUCHURE x that */
    {   /* the tuning (measured on the host against the note, 2026-12-05: STK 5.0.1's model, DC blocker after the jet):
         * at EMBOUCHURE 0.37 the bare model runs ~20 cents flat around C5, less towards both ends (a parabola:
         * -20 + 0.052 (note - 72)^2, within ~6 cents from A#2 to G#6), and ~4 cents flatter per EMBOUCHURE step
         * (0.0055 of jet) above 59: both corrected here, so EMBOUCHURE changes the timbre and the register, not the
         * pitch. DAMP moves it a little (TUNE corrects) */
        float d = (float)v->note - 72.0f, cb;
        d = d < -26.0f ? -26.0f : d > 26.0f ? 26.0f : d;
        cb = -20.0f + 0.052f * d * d + s->emb_ct;
        f = 440.0f * fl_exp2(((float)v->note - 69.0f + s->semis - FL_TUNE_FIX * 0.01f * cb) * (1.0f / 12.0f)) *
            0.66666f;
    }
    w = 6.2831853f * f * (1.0f / FL_FS);
    w = w > 3.0f ? 3.0f : w;
    D = FL_FS / f - fl_pdelay(s->pole, w) - 1.0f;
    D = D < 2.0f ? 2.0f : D > (float)(BORE_N - 3u) ? (float)(BORE_N - 3u) : D;
    Dj = D * s->jet;
    Dj = Dj < 1.0f ? 1.0f : Dj > (float)(JET_N - 3u) ? (float)(JET_N - 3u) : Dj;
    rel = v->stage == VS_REL ? fl_exp2(REL_LOG2 * D) : 1.0f;   /* (released: the loss a pass) */
    ib = (uint32_t)D;
    fb = D - (float)ib;
    ij = (uint32_t)Dj;
    fj = Dj - (float)ij;
    /* the pressure: PRESSURE x velocity's share, + aftertouch (the note's own or the channel's, the larger) */
    at = fl.pat[v->note] > fl.chat ? fl.pat[v->note] : fl.chat;
    press = s->press * (1.0f + 0.5f * s->vels * ((float)v->vel - 100.0f) * 0.01f) + s->atdep * (float)at * (1.0f / 127.0f);
    gain = OUT_SCALE * (float)v->vel * (1.0f / 127.0f);     /* (STK: outputGain_ = amplitude) */
    vibg = s->vdepth * s->vib * (s->vdelay > 0.0f && v->vib_t < s->vdelay ? v->vib_t / s->vdelay : 1.0f);
    v->vib_t += (float)n * (1.0f / FL_FS);
    for (i = 0; i < n; i++) {
        float bp, temp, pd, x, y;
        uint32_t r;
        switch (v->stage) {                      /* the breath envelope (linear: STK's ADSR) */
        case VS_ATK:
            env += s->d_atk;
            if (env >= 1.0f)
                env = 1.0f, v->stage = VS_DEC;
            break;
        case VS_DEC:
            env -= s->d_dec;
            if (env <= s->sus)
                env = s->sus, v->stage = VS_SUS;
            break;
        case VS_SUS: env = s->sus; break;
        default:
            env -= s->d_rel;
            env = env < 0.0f ? 0.0f : env;
            break;
        }
        rng = rng * 1664525u + 1013904223u;
        bp = press * env;
        bp += bp * (s->noise * (float)(int32_t)rng * (1.0f / 2147483648.0f) + vibg);
        lp = s->b0 * last + s->pole * lp;        /* the loop filter: -(it) */
        temp = -lp;
        pd = bp - s->jr * temp;
        jet[jw] = pd;                            /* the jet delay: written, then read Dj back (DelayL) */
        r = (jw - ij) & (JET_N - 1u);
        pd = jet[r] + fj * (jet[(r - 1u) & (JET_N - 1u)] - jet[r]);
        jw = (jw + 1u) & (JET_N - 1u);
        x = pd * (pd * pd - 1.0f);               /* the jet table */
        x = x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x;
        y = x - dcx + 0.99f * dcy;               /* the DC blocker on the jet's output */
        dcx = x;
        dcy = y;
        x = y + s->er * temp;
        x *= rel;
        bore[bw] = x;                            /* the bore delay */
        r = (bw - ib) & (BORE_N - 1u);
        last = bore[r] + fb * (bore[(r - 1u) & (BORE_N - 1u)] - bore[r]);
        bw = (bw + 1u) & (BORE_N - 1u);
        if (v->next) {                           /* stolen: the fade to 0 over STEAL_N samples */
            v->fade -= 1.0f / (float)STEAL_N;
            if (v->fade < 0.0f)
                v->fade = 0.0f;
        }
        o[i] += last * gain * v->fade;
    }
    v->env = env;
    v->last = last;
    v->lp = lp;
    v->dcx = dcx;
    v->dcy = dcy;
    v->bw = bw;
    v->jw = jw;
    v->rng = rng;
    if (v->next && v->fade <= 0.0f) {            /* the stolen voice faded: the new note from silence */
        uint32_t nt = v->next, vel = v->next_vel;
        v->stage = VS_IDLE;
        fl_start(vi, nt, vel);
    } else if (v->stage == VS_REL && env <= 0.0f) {   /* released: free once quiet for 50 ms */
        float a = last < 0.0f ? -last : last;
        v->quiet = a < FL_QUIET ? v->quiet + n : 0u;
        if (v->quiet >= QUIET_N)
            v->stage = VS_IDLE;
    }
}

/* n frames of the flute (float, about -1..1, x VOLUME) into o[]: the notes, then the voices */
static FM1_FPU __attribute__((noinline)) void fl_block(float *o, uint32_t n)
{
    fl_set_t s;
    uint32_t i, on = 0, lit = 0;
    float vol;
    if (fl.stop_req)
        fl_stop();
    fl_notes(n);
    fl_settings(&s, n);
    for (i = 0; i < n; i++)
        o[i] = 0.0f;
    for (i = 0; i < NV; i++)
        if (fl.v[i].stage != VS_IDLE) {
            fl_render(i, &s, o, n);
            on++;
        }
    vol = FL_MIX * 0.01f * (float)prm[P_VOL];
    for (i = 0; i < n; i++)
        o[i] *= vol;
    for (i = 0; i < 27u; i++) {                  /* the held keys whose note sounds (their LEDs) */
        uint32_t nt = fl.key_note[i], k;
        if (!((fl.keys >> i) & 1u))
            continue;
        for (k = 0; k < NV; k++)
            if (fl_gate(&fl.v[k]) && !fl.v[k].next && fl.v[k].note == nt)
                lit |= 1u << i;
    }
    fl.sounding = (uint8_t)on;
    fl.lit = lit;
}
