/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The audio ISR's part (docs/SPEC.md "Sound"): MIDI in (flute.c fl_midi), the transport and clocks (seq.c), the
 * flute's 8 voices (x VOLUME) into the recorder and the dry path, the grains (rec.c: stereo) as the wet path, DRY/WET
 * with Beads' curves (dry (1 - m)(1 + m) x 0.75, wet m (2 - m) x 1.5: the grains' 1 / sqrt(n) levels made up), a soft
 * clip, the MASTER pot. DISTORTION (fx.c) on the flute before the grains (INSERT PRE) or on the output (POST), then the
 * PHASER and the DELAY. */
#define IABS(x) ((x) < 0 ? -(x) : (x))

static struct {
    float dry[CTL], wl[CTL], wr[CTL];
    int32_t pk_acc;
    volatile int32_t pk_pub;     /* the output's peak since the last take (the main loop asks with pk_req) */
    volatile uint8_t pk_req;
    volatile uint8_t stopped;    /* app_audio_stop (an update is coming): silence from here on */
    volatile int32_t master_q8;  /* the MASTER pot, 0 .. 256 (ui.c) */
} snd = {.master_q8 = 256};

static int32_t sat16(int32_t s) { return s > 32767 ? 32767 : s < -32767 ? -32767 : s; }

static FM1_FPU float snd_soft(float z)           /* a soft clip: straight to 0.5, tanh-like to 1 (rational fit) */
{
    float a = z < 0.0f ? -z : z, y;
    if (a <= 0.5f)
        return z;
    a = 2.0f * (a - 0.5f);
    y = a > 3.0f ? 1.0f : a * (27.0f + a * a) / (27.0f + 9.0f * a * a);
    y = 0.5f + 0.5f * y;
    return z < 0.0f ? -y : y;
}

static int snd_gate(void)                        /* a note is held (SEED KEYS' density gate): keys, MIDI, hold */
{
    uint32_t w, any = 0;
    for (w = 0; w < 4u; w++)
        any |= fl.keyset[w] | fl.midiset[w] | arp.latched[w];
    return any != 0u;
}

/* the flute, the grains, the mix: n stereo frames of Q15 into q[] (q[2i] left) */
static FM1_FPU __attribute__((noinline)) void snd_mix(int32_t *q, uint32_t n)
{
    uint32_t i;
    float m = 0.01f * (float)prm[P_WET], gd = (1.0f - m) * (1.0f + m) * 0.75f, gw = m * (2.0f - m) * 1.5f;
    fl_block(snd.dry, n);
    fx_pre(snd.dry, n);                          /* DISTORTION, INSERT PRE: the flute before the grains (fx.c) */
    rec_block(snd.dry, snd.wl, snd.wr, n, snd_gate());
    for (i = 0; i < n; i++) {
        float d = gd * snd.dry[i];
        snd.wl[i] = d + gw * snd.wl[i];
        snd.wr[i] = d + gw * snd.wr[i];
    }
    fx_post(snd.wl, snd.wr, n);                  /* DIST INSERT POST: the whole output */
    fx_tail(snd.wl, snd.wr, n);                  /* then the PHASER and the DELAY (fx.c) */
    for (i = 0; i < n; i++) {
        q[2u * i] = (int32_t)(snd_soft(snd.wl[i]) * 32767.0f);
        q[2u * i + 1u] = (int32_t)(snd_soft(snd.wr[i]) * 32767.0f);
    }
}

static void snd_block(int32_t *out, uint32_t n)
{
    uint32_t pkt, i;
    int32_t q[2u * CTL], master = snd.master_q8, pk = snd.pk_acc;
    while (midi_in_take(&pkt, 0))
        fl_midi(pkt);
    if (snd.pk_req) {
        snd.pk_req = 0;
        snd.pk_pub = pk;
        pk = 0;
    }
    if (snd.stopped == 1u) {                     /* app_audio_stop: the voices end (fl.stop_req), silence */
        snd.stopped = 2;
        fl.stop_req = 1;
    }
    seq_clock(n);
    snd_mix(q, n);
    for (i = 0; i < 2u * n; i++) {
        int32_t s = snd.stopped ? 0 : sat16(q[i] * master >> 8);
        out[i] = s;
        pk = IABS(s) > pk ? IABS(s) : pk;
    }
    snd.pk_acc = pk;
}
