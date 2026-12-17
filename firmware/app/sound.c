/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The audio ISR's part (docs/SPEC.md "Sound"): MIDI in (flute.c fl_midi), the transport and clocks (seq.c), the
 * flute's 8 voices (x VOLUME) into the recorder and the dry path, the grains (rec.c: stereo) as the wet path, DRY/WET
 * with Beads' curves (dry (1 - m)(1 + m) x 0.75, wet m (2 - m) x 1.5: the grains' 1 / sqrt(n) levels made up), a soft
 * clip, the MASTER pot. DISTORTION (fx.c) on the flute before the grains (INSERT PRE) or on the output (POST), then the
 * PHASER and the DELAY. */
#define IABS(x) ((x) < 0 ? -(x) : (x))
enum { PR_FLUTE, PR_GRAINS, PR_DIST, PR_PHASER, PR_DELAY, NPROF };   /* the profile's parts (the GLOBAL page) */

static struct {
    float dry[CTL], wl[CTL], wr[CTL];
    int32_t pk_acc;
    volatile int32_t pk_pub;     /* the output's peak since the last take (the main loop asks with pk_req) */
    volatile uint8_t pk_req;
    volatile uint8_t stopped;    /* app_audio_stop (an update is coming): silence from here on */
    volatile int32_t master_q8;  /* the MASTER pot, 0 .. 256 (ui.c) */
    uint32_t blocks;             /* blocks since boot: every HALF_FRAMES / CTL-th starts a half buffer */
    uint32_t prof_t[NPROF];      /* TIMER4 ticks in each part this half buffer (24 MHz; the unit only) */
    uint32_t prof_rem[NPROF];
    volatile uint32_t prof_q8[NPROF];   /* each part's share of a half buffer, /256, averaged over ~93 ms (as audio.c's
                                         * audio_cpu_q8 for the whole render): the GLOBAL page's profile */
} snd = {.master_q8 = 256};

#define PROF_HALF_TICKS (HALF_FRAMES * 544u)   /* a half buffer in TIMER4 ticks (audio.c DAC_TICKS: 544 a frame) */
#define PROF_AVG 32u                            /* halves averaged (~93 ms) */
#if FM1_HOST
#define PROF(k, stmt) stmt                      /* (no TIMER4 on the host) */
#else
#define PROF(k, stmt) do { uint32_t t0_ = fm1_ticks(); stmt; snd.prof_t[k] += fm1_ticks() - t0_; } while (0)
#endif

static __attribute__((noinline)) void snd_prof_half(void)   /* a half's start: the last half's shares, averaged */
{
    uint32_t k;
    for (k = 0; k < NPROF; k++) {
        uint32_t load = snd.prof_q8[k] * (PROF_AVG - 1u) + snd.prof_t[k] * 256u / PROF_HALF_TICKS + snd.prof_rem[k];
        snd.prof_q8[k] = load / PROF_AVG;
        snd.prof_rem[k] = load % PROF_AVG;
        snd.prof_t[k] = 0;
    }
}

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
    PROF(PR_FLUTE, fl_block(snd.dry, n));
    PROF(PR_DIST, fx_pre(snd.dry, n));           /* DISTORTION, INSERT PRE: the flute before the grains (fx.c) */
    PROF(PR_GRAINS, rec_block(snd.dry, snd.wl, snd.wr, n, snd_gate()));
    for (i = 0; i < n; i++) {
        float d = gd * snd.dry[i];
        snd.wl[i] = d + gw * snd.wl[i];
        snd.wr[i] = d + gw * snd.wr[i];
    }
    PROF(PR_DIST, fx_post(snd.wl, snd.wr, n));   /* DIST INSERT POST: the whole output */
    PROF(PR_PHASER, fx_phaser(snd.wl, snd.wr, n));   /* then the PHASER and the DELAY (fx.c) */
    PROF(PR_DELAY, fx_delay(snd.wl, snd.wr, n));
    for (i = 0; i < n; i++) {
        q[2u * i] = (int32_t)(snd_soft(snd.wl[i]) * 32767.0f);
        q[2u * i + 1u] = (int32_t)(snd_soft(snd.wr[i]) * 32767.0f);
    }
}

#if FELUCCA_UAC
/* the USB audio stream (usb.c: Felucca's input, the FM-1 as a 16-bit source): the mix at VOLUME, before the MASTER
 * pot, so the computer gets it whatever the pot does to the speaker (as Solinaesque); AUDIO's OUTPUT INTERNAL: silence.
 * Channels 3-4 the screen (scrout.c), raw */
#define USB_C FELUCCA_UAC_CH
static int32_t snd_usb[USB_C * CTL];
static __attribute__((noinline)) void snd_usb_tap(const int32_t *q, uint32_t n)
{
    uint32_t i;
    int on = !snd.stopped && prm[P_OUTPUT] != OUT_INTERNAL;
    for (i = 0; i < n; i++) {
        snd_usb[USB_C * i] = on ? sat16(q[2u * i]) : 0;
        snd_usb[USB_C * i + 1u] = on ? sat16(q[2u * i + 1u]) : 0;
    }
#if USB_C == 4 && FELUCCA_SCROUT
    so_block(&snd_usb[2], USB_C, n);             /* channels 3-4: the screen, raw: not VOLUME, MASTER or OUTPUT; never
                                                  * to a speaker (full-scale data) */
#endif
    uac_tap(snd_usb, n);
}
#endif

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
    if (snd.blocks++ % (HALF_FRAMES / CTL) == 0u) {
#if !FM1_HOST
        snd_prof_half();
#endif
        rec_load(audio_cpu_q8);                  /* the grain cap follows the load (rec.c) */
    }
    if (prm[P_OUTPUT] == OUT_USB)                /* AUDIO's OUTPUT USB: the speaker silent */
        master = 0;
    seq_clock(n);
    snd_mix(q, n);
    for (i = 0; i < 2u * n; i++) {
        int32_t s = snd.stopped ? 0 : sat16(q[i] * master >> 8);
        out[i] = s;
        pk = IABS(s) > pk ? IABS(s) : pk;
    }
    snd.pk_acc = pk;
#if FELUCCA_UAC
    if (uac.feed)                                /* a host records (usb.c's ring): before the MASTER pot */
        snd_usb_tap(q, n);
#endif
}
