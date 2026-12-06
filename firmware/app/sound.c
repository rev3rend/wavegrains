/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The audio ISR's part (docs/SPEC.md "Sound"): MIDI in (flute.c fl_midi), the transport and clocks (seq.c), the
 * flute's 8 voices (x VOLUME) into the recorder and the dry path, the recorder's read side (rec.c) as the wet path,
 * DRY/WET (equal power), a soft clip, the MASTER pot. The output is mono on both sides until the grains' STEREO
 * (milestone 3). */
#define IABS(x) ((x) < 0 ? -(x) : (x))

static struct {
    float dry[CTL], wet[CTL];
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

/* the flute, the recorder, the mix: n frames of Q15 (mono) into q[] */
static FM1_FPU __attribute__((noinline)) void snd_mix(int32_t *q, uint32_t n)
{
    uint32_t i;
    float m = 0.01f * (float)prm[P_WET], gd, gw;
    fl_block(snd.dry, n);
    rec_block(snd.dry, snd.wet, n);
    gd = fl_sin1(0.25f * (1.0f - m) + 1e-6f);    /* equal power: cos / sin of the mix x 90 degrees */
    gw = fl_sin1(0.25f * m);
    for (i = 0; i < n; i++)
        q[i] = (int32_t)(snd_soft(gd * snd.dry[i] + gw * snd.wet[i]) * 32767.0f);
}

static void snd_block(int32_t *out, uint32_t n)
{
    uint32_t pkt, i;
    int32_t q[CTL], master = snd.master_q8, pk = snd.pk_acc;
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
    for (i = 0; i < n; i++) {
        int32_t s = snd.stopped ? 0 : sat16(q[i] * master >> 8);
        out[2u * i] = s;
        out[2u * i + 1u] = s;
        pk = IABS(s) > pk ? IABS(s) : pk;
    }
    snd.pk_acc = pk;
}
