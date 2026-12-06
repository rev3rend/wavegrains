/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The recorder and the grains' read side (audio ISR), after Mutable Instruments' Beads (docs/SPEC.md "The grains").
 * The skeleton (milestone 1): the flute's mix is written into a circular buffer of 16-bit samples, always, unless
 * FREEZE; the wet signal reads it back as Beads does at DENSITY's centre with no seeds, a delay / looper:
 *   not frozen  the buffer TIME behind the write head (32 samples .. the whole buffer): a delay
 *   frozen      the write head stops; a read head loops a window of SIZE (10 ms .. half the buffer) ending TIME
 *               behind it: a looper over the frozen audio
 *   FEEDBACK    the wet signal back into the recorder (x 0.95 at 100 %) through a soft limiter, so it rings and never
 *               blows up (Beads' behaviour)
 *   INPUT       the recording gain, 1.0 at 70 %
 * The grains themselves (TIME / SIZE / PITCH / SHAPE / DENSITY, the randomization, STEREO), the quality modes and the
 * seeded grains come in milestones 3..5; the seeds (SEED KEYS: a note-on; SEED CLOCK: seq.c's ticks) are counted
 * here already so the screen can show them.
 * The buffer is REC_COLS x REC_PER_COL samples, so the screen's strip (ui.c) is one column per REC_PER_COL samples
 * without a divide. 192 KB of pool (zero at boot: silence). */
#define REC_COLS 240u
#define REC_PER_COL 410u
#define REC_N (REC_COLS * REC_PER_COL)   /* 98 400 samples: 2.23 s at 44.1 kHz (HI, mono) */
#define REC_MIN_D 32u                    /* the shortest delay (TIME 0): a block */

static int16_t rec_buf[REC_N] __attribute__((section(".pool")));

static struct {
    uint32_t w;                  /* the write head */
    uint32_t loop;               /* frozen: the read head's place in its window */
    volatile uint8_t freeze;     /* REC (ui.c), CC 80 (flute.c) */
    volatile uint32_t w_pub;     /* the write head (the screen's strip) */
    volatile uint32_t r_pub;     /* the read head */
    volatile uint32_t win_pub;   /* frozen: the loop window's length (0: not frozen) */
    volatile uint32_t seeds;     /* seeds since boot: SEED KEYS note-ons, SEED CLOCK ticks (the screen, the tests) */
} rec;

static uint32_t rec_wrap(int32_t i) { return (uint32_t)(i < 0 ? i + (int32_t)REC_N : i >= (int32_t)REC_N ? i - (int32_t)REC_N : i); }

static void rec_seed_note(void)                  /* a note-on (keys, MIDI, the arp): SEED KEYS seeds a grain */
{
    if (prm[P_SMODE] == 1u)
        rec.seeds++;
}

static FM1_FPU float rec_soft(float z)           /* the limiter: straight to 0.5, then tanh-like towards 1 */
{
    float a = z < 0.0f ? -z : z, y;
    if (a <= 0.5f)
        return z;
    a = 2.0f * (a - 0.5f);
    y = a > 3.0f ? 1.0f : a * (27.0f + a * a) / (27.0f + 9.0f * a * a);
    y = 0.5f + 0.5f * y;
    return z < 0.0f ? -y : y;
}

/* n frames: dry[] (the flute, about -1..1) recorded, wet[] the buffer read back */
static FM1_FPU __attribute__((noinline)) void rec_block(const float *dry, float *wet, uint32_t n)
{
    uint32_t i, w = rec.w, d, win = 0, start = 0, loop = rec.loop, frozen = rec.freeze;
    float gin = (float)prm[P_INPUT] * (1.0f / 70.0f), gfb = (float)prm[P_FDBK] * 0.0095f;
    uint32_t s = seq_seeds();
    if (prm[P_SMODE] == 2u)                      /* SEED CLOCK (the ticks are counted whatever the mode: seq.c) */
        rec.seeds += s;
    d = REC_MIN_D + prm[P_TIME] * (REC_N - 2u * REC_MIN_D) / 100u;   /* (< 2^24: 32 bits, one divide a block) */
    if (frozen) {
        win = size_ms(prm[P_SIZE]) * (FS / 1000u);   /* (an integer: the main loop's table, no float) */
        win = win > REC_N / 2u ? REC_N / 2u : win < CTL ? CTL : win;
        start = rec_wrap((int32_t)w - (int32_t)d - (int32_t)win);
        if (loop >= win)
            loop = 0;
    }
    for (i = 0; i < n; i++) {
        uint32_t r;
        float y, x;
        if (frozen) {
            r = start + loop;
            r = r >= REC_N ? r - REC_N : r;
            if (++loop >= win)
                loop = 0;
        } else
            r = rec_wrap((int32_t)w - (int32_t)d);
        y = (float)rec_buf[r] * (1.0f / 32768.0f);
        wet[i] = y;
        if (!frozen) {
            x = rec_soft(dry[i] * gin + y * gfb);
            rec_buf[w] = (int16_t)(x * 32767.0f);
            if (++w >= REC_N)
                w = 0;
        }
        if (i == n - 1u)
            rec.r_pub = r;
    }
    rec.w = w;
    rec.loop = loop;
    rec.w_pub = w;
    rec.win_pub = win;
}
