/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The panel (docs/SPEC.md "Controls", "Screens"): a top bar (the name, the preset, "*" when the sound differs from
 * it), a page bar (the page, the recorder's quality, FROZEN), the recorder's buffer as a strip (big on the GRAINS
 * pages, small on the others), the page's four parameters, a status row (FREEZE, HOLD, ARP, the seed mode, the
 * voices, the octave), a load row (CPU, seeds, the clock, the output's meter) and a footer (hints, or for 2 s what
 * just happened). The SAVE screen replaces the pages while it is open.
 *   the strip  one column per REC_PER_COL samples (rec.c): the column's peak (a square-root scale) in THEME, the write head
 *              in ACCENT, the read head as TEXT ticks, a frozen loop's window on SURF. Drawn by columns: only those
 *              whose content changed (the write head moves ~2 columns a frame), so it costs a few small transfers
 *   lazy rows  every other row has a signature of what it shows and is drawn when it changes; everything when the
 *              page changes or the platform drew over the screen (app_redraw)
 * Parameters whose sound is not built yet (the grains' engine, the quality modes, KEY PITCH: milestones 3..5) are
 * shown in DIM, and the page's hint says so: "DIM: SOON". */
#define PAL_TEAL 10u             /* tools/gen_ui_palettes.py PALETTES (ids are append-only) */
#define TOP_H 26
#define PBAR_Y 27
#define PBAR_H 18
#define STRIP_Y 46
#define STRIP_BIG 78
#define STRIP_SMALL 28
#define CELL_Y 126               /* the GRAINS pages' 2 x 2 cells: 120 x 26 each */
#define CELL_H 26
#define ROW_Y 76                 /* the other pages' four rows: 25 px each */
#define ROW_H 25
#define STAT_Y 180
#define LOAD_Y 199
#define FOOT_Y 218
#define FOOT_H 22
#define MSG_MS 2000u
#define HOLD_MS 500u             /* ARP, HOME, SAVE held this long: their held meaning */
#define SAFE_WINDOW_MS 3000u     /* HOME pressed within this long after power-on and held (HOLD_MS): the safe mode, the
                                  * plain USB MIDI device until power-off (usb.c usb_uac_switch; as Solinaesque) */
#define SPLASH_MS 3000u          /* the version in the footer after power-on */

typedef struct {
    uint8_t y, h;
    uint32_t (*sig)(uint32_t arg);
    void (*draw)(uint32_t arg);
    uint32_t arg;
} row_t;

static const char NAME_CH[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.";

static struct {
    uint32_t last_buttons, frames, t0;
    uint8_t page, drawn_page;    /* drawn_page 0xFF: draw everything */
    uint8_t drawn_save;
    uint32_t sig[12];
    char msg[44];
    uint32_t msg_until;
    uint8_t msg_warn;
    uint32_t arp_t0, home_t0, save_t0;
    uint32_t boot_ms;            /* fm1_ms at ui_init (the safe mode's window) */
    uint8_t arp_down, arp_long, home_down, home_long, save_down, save_long;
    uint8_t save_on, save_slot, save_cur;   /* the SAVE screen: open, its user slot (0..31), the name's cursor */
    char save_name[NAME_N + 1u];
    int8_t saved;
    int32_t px, hold;            /* the output's meter (pixels of 76), its peak hold */
    uint32_t hold_t;
    uint8_t hot;
    uint32_t overlaps;           /* labels that would run into their values (the tests: 0) */
    const char *overlap_what;    /* the last such label */
    /* the strip */
    uint8_t col_pk[REC_COLS];    /* each column's peak, 0..255 (a 48 dB scale) */
    uint8_t drawn_pk[REC_COLS];
    uint8_t gmark[REC_COLS], drawn_gm[REC_COLS];   /* the columns where a grain reads, as computed and as drawn */
    uint32_t last_w;             /* the write head when the columns were last brought up to date */
    uint8_t cols_ok;
    int16_t d_head, d_read, d_w0, d_w1;   /* the columns drawn: write head, read head, frozen window (-1: none) */
    uint8_t strip_full;          /* draw every column next frame */
    uint32_t mode_seen;          /* rec.mode_pub as last drawn (a new quality mode: the strip again) */
    uint32_t seeds_seen;         /* rec.seeds as of a few frames ago: the load row lights SEED while they come */
    int8_t cgrid;                /* the CHORD page's keys: their octave there, -2..+2 (C4 = 0 at 0; OCT- / OCT+) */
    uint32_t chord_keys;         /* the keys held on the CHORD page last frame */
    uint32_t seeds_t;
} ui = {.drawn_page = 0xFF};

/* ------------------------------------------------------------ helpers --- */
static uint32_t sig_mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

/* the USB audio stream's glitches since it started (usb.c: ring empty, ring full, a frame the host found empty): 0 is
 * a clean stream */
static uint32_t usb_glitches(void)
{
    static uint32_t starts = 0xFFFFFFFFu, base;
    uint32_t all = uac.underruns + uac.overruns + uac.missed;
    if (uac.starts != starts) {
        starts = uac.starts;
        base = all;
    }
    return all - base;
}

/* the USB state, AUDIO's footer: "USB: MIDI ONLY" (the safe mode), "USB: RECORDING" ("USB: RECORDING !n": n
 * glitches), "USB: NOT RECORDING" */
static void usb_text(char *b, unsigned max)
{
    if (!usb_uac_on)
        str_cpy(b, "USB: MIDI ONLY", max);
    else if (uac.alt && uac.flowing) {
        uint32_t g = usb_glitches();
        str_cpy(b, "USB: RECORDING", max);
        if (g) {
            str_cpy(b + str_len(b), " !", max - str_len(b));
            fmt_int(b + str_len(b), (int32_t)(g > 999u ? 999u : g));
        }
    } else
        str_cpy(b, "USB: NOT RECORDING", max);
}

static char *unum(char *b, uint32_t u)
{
    char t[12];
    uint32_t n = 0;
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < sizeof t);
    while (n)
        *b++ = t[--n];
    *b = 0;
    return b;
}

static char *snum(char *b, int32_t v)
{
    if (v > 0)
        *b++ = '+';
    else if (v < 0)
        *b++ = '-';
    return unum(b, v < 0 ? (uint32_t)-v : (uint32_t)v);
}

static char *cat(char *b, const char *s)
{
    while (*s)
        *b++ = *s++;
    *b = 0;
    return b;
}

static char *fix(char *b, uint32_t v, uint32_t div)   /* v / div, one or two decimals */
{
    b = unum(b, v / div);
    *b++ = '.';
    if (div == 100u)
        *b++ = (char)('0' + v % 100u / 10u);
    *b++ = (char)('0' + v % 10u);
    *b = 0;
    return b;
}

static char *ms_text(char *b, uint32_t ms)       /* "120 MS", "1.08 S" */
{
    return ms < 1000u ? cat(unum(b, ms), " MS") : cat(fix(b, ms / 10u, 100u), " S");
}

static void msg(const char *s, int warn)
{
    str_cpy(ui.msg, s, sizeof ui.msg);
    ui.msg_until = fm1_ms + MSG_MS;
    ui.msg_warn = (uint8_t)warn;
}

static int msg_on(void) { return ui.msg[0] && (int32_t)(ui.msg_until - fm1_ms) > 0; }

/* not audible yet: drawn in DIM (none since milestone 4) */
static int prm_soon(uint32_t id) { (void)id; return 0; }

static uint32_t exp2_neg(uint32_t y100, uint32_t base)   /* base x 2^(-y100 / 100) (integers) */
{
    uint32_t f = y100 % 100u, oct = y100 / 100u + (f ? 1u : 0u), v = f ? exp2_q(100u - f, base) : base;
    return oct < 32u ? v >> oct : 0u;
}

/* SIZE as Beads has it (rec.c grain_start): the lower third backwards, 8 ms .. 4 s, fully clockwise the delay */
static uint32_t grain_ms(uint32_t v)
{
    int32_t s1000 = v < 34u ? (int32_t)(3u * v * (200u - 3u * v) / 10u) : 1500 - 15 * (int32_t)v;
    s1000 = s1000 * 1025 / 1000;
    s1000 = s1000 > 1000 ? 1000 : s1000 < 0 ? 0 : s1000;
    return exp2_neg((uint32_t)s1000 * 9u / 10u, 4000u);
}

/* DENSITY as Beads has it (rec.c rec_pulses): the grains a second, milli-Hz; 0 at the centre */
static uint32_t dens_mhz(uint32_t v)
{
    return v < 48u ? exp2_neg(16u * v, 130813u) : v > 52u ? exp2_neg(16u * (100u - v), 65406u) : 0u;
}

/* a parameter's value as shown (its unit: params.c) */
static void prm_text(char *b, uint32_t id)
{
    uint32_t v = prm[id];
    char *p;
    switch (PRM[id].fmt) {
    case F_ENUM: str_cpy(b, PRM[id].names[v], 24); break;
    case F_SEMI: cat(snum(b, (int32_t)v - 24), " ST"); break;
    case F_CENT: cat(snum(b, (int32_t)v - 100), " CT"); break;
    case F_PCT: cat(unum(b, v), " %"); break;
    case F_BPM: cat(unum(b, v), " BPM"); break;
    case F_OCTN: snum(b, (int32_t)v - 2); break;
    case F_ST: cat(unum(b, v), " ST"); break;
    case F_INT: unum(b, v); break;
    case F_MCH:                                  /* MIDI channel: OMNI, 1..16 */
        if (v)
            unum(b, v);
        else
            str_cpy(b, "OMNI", 24);
        break;
    case F_HZ: {                                 /* the vibrato's rate, milli-Hz */
        uint32_t m = vrate_mhz(v);
        p = m < 10000u ? fix(b, m / 10u, 100u) : fix(b, m / 100u, 10u);
        cat(p, " HZ");
        break;
    }
    case F_MS: ms_text(b, env_ms(v, id == P_REL)); break;
    case F_SIZE:                                 /* "REV 120 MS", "95 MS", "DELAY" */
        if (v >= 100u)
            str_cpy(b, "DELAY", 24);
        else
            ms_text(v < 34u ? cat(b, "REV ") : b, grain_ms(v));
        break;
    case F_TIME: ms_text(b, (REC_MIN_D + v * (REC_N - 2u * REC_MIN_D) / 100u) * (rec.half ? 20u : 10u) / 441u); break;
    case F_SEC: cat(fix(b, 2u * v, 100u), " S"); break;
    case F_DENS: {                               /* the centre: none; counter-clockwise regular, clockwise random */
        uint32_t m = dens_mhz(v);
        if (!m) {
            str_cpy(b, "OFF", 24);
            break;
        }
        p = cat(b, v < 48u ? "REG " : "RND ");   /* (grains a second: the footer says "/S") */
        if (m < 10000u)
            fix(p, m / 10u, 100u);
        else if (m < 100000u)
            fix(p, m / 100u, 10u);
        else
            unum(p, m / 1000u);
        break;
    }
    case F_X2: fix(b, 2u * v, 100u); break;      /* 0 .. 2.00 */
    case F_SQ: cat(fix(b, 10u + (2u * v + 2u) / 5u, 10u), ":1"); break;   /* SQUISH 1.0 .. 5.0 : 1 */
    case F_PRATE: cat(fix(b, (PRATE_MHZ[v] + 5u) / 10u, 100u), " HZ"); break;   /* PHASER RATE 0 .. 5.00 Hz */
    case F_PFB: fix(b, 50u + (49u * v + 50u) / 100u, 100u); break;            /* PHASER FEEDBACK 0.50 .. 0.99 */
    case F_ETIME: ms_text(b, (dly_ms_x10(v) + 5u) / 10u); break;               /* DELAY TIME 10 .. 750 ms */
    case F_DB70: cat(snum(b, (int32_t)v - 70), " DB"); break;              /* OUTPUT -70 .. +15 dB */
    case F_MHZ: {                                /* TONE: the MIDI note as Hz (mtof) */
        uint32_t mhz = v >= 69u ? exp2_q((v - 69u) * 100u / 12u, 440000u) : exp2_neg((69u - v) * 100u / 12u, 440000u);
        p = mhz < 100000u ? fix(b, mhz / 100u, 10u) : unum(b, mhz / 1000u);
        cat(p, " HZ");
        break;
    }
    case F_JET: fix(b, 5u + (55u * v + 50u) / 100u, 100u); break;   /* 0.05 .. 0.60 */
    case F_NOISE:
    case F_VDEP: fix(b, (4u * v + 5u) / 10u, 100u); break;          /* 0 .. 0.40 */
    case F_POLE: fix(b, (95u * v + 50u) / 100u, 100u); break;       /* 0 .. 0.95 */
    case F_X05: fix(b, (v + 1u) / 2u, 100u); break;                 /* 0 .. 0.50 */
    default: fix(b, v, 100u); break;             /* F_N01: 0.00 .. 1.00 */
    }
}

static void lv_overlap(int32_t x0, int32_t x1, const char *label, const aafont_t *lf, const char *value,
                       const aafont_t *vf)
{
    if (x0 + text_w(lf, label) + 6 > x1 - text_w(vf, value)) {
        ui.overlaps++;
        ui.overlap_what = label;
    }
}

static int32_t peak_db10(int32_t p)              /* a Q15 peak in tenths of a dB (-999: silence) */
{
    int32_t n, f, l2;
    if (p <= 0)
        return -999;
    n = 31 - __builtin_clz((uint32_t)p);
    f = (int32_t)(((uint32_t)p << (31 - n)) >> 23) - 256;
    l2 = n * 256 + f + (f * (256 - f) * 87 >> 16);
    return (l2 - 3840) * 15413 >> 16;
}

static int32_t db10_px(int32_t db10, int32_t range10, int32_t w)   /* -range .. 0 dB onto 0 .. w */
{
    int32_t px = (db10 + range10) * w / range10;
    return px < 0 ? 0 : px > w ? w : px;
}

static uint32_t cpu_pct(void) { return audio_cpu_q8 * 100u / 256u; }

/* ------------------------------------------------------------ the strip --- */
static int strip_h(void) { return GRAIN_PAGE(ui.page) ? STRIP_BIG : STRIP_SMALL; }

static uint8_t isqrt_255(int32_t pk)             /* a Q15 peak on a square-root scale, 0..255 (shape, not loudness) */
{
    uint32_t x = (uint32_t)pk * 2u, r = 0, b = 1u << 16;   /* (x < 2^16: r < 256) */
    while (b > x)
        b >>= 2;
    while (b) {
        if (x >= r + b) {
            x -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
        b >>= 2;
    }
    return (uint8_t)(r > 255u ? 255u : r);
}

static void strip_cols(void)                     /* bring the columns' peaks up to date with what was written */
{
    uint32_t w = rec.w_pub, c, c0, c1, n;
    if (ui.mode_seen != rec.mode_pub) {          /* a new quality mode: a new buffer, every column again */
        ui.mode_seen = rec.mode_pub;
        ui.cols_ok = 0;
        ui.strip_full = 1;
        ui.d_head = ui.d_read = -1;
    }
    if (!ui.cols_ok) {
        c0 = 0;
        n = REC_COLS;
        ui.cols_ok = 1;
    } else {
        if (w == ui.last_w)
            return;
        c0 = ui.last_w / REC_PER_COL;
        c1 = (w == 0u ? REC_N - 1u : w - 1u) / REC_PER_COL;
        n = (c1 + REC_COLS - c0) % REC_COLS + 1u;
        if (n > REC_COLS)
            n = REC_COLS;
    }
    ui.last_w = w;
    for (; n; n--, c0 = (c0 + 1u) % REC_COLS) {
        uint32_t per = REC_PER_COL, base = c0 * per;
        int32_t pk = 0, a;
        for (c = 0; c < per; c++) {
            a = rec_peek(base + c);
            a = a < 0 ? -a : a;
            pk = a > pk ? a : pk;
        }
        ui.col_pk[c0] = isqrt_255(pk);
    }
}

static void strip_draw_run(uint32_t c0, uint32_t n, int32_t head, int32_t read, int32_t w0, int32_t w1)
{
    int32_t h = strip_h(), mid = h / 2, half = h / 2 - 2, k;
    cv_begin(n, h, T_BG);
    for (k = 0; k < (int32_t)n; k++) {
        int32_t c = (int32_t)c0 + k, ph = ui.col_pk[c] * half / 255;
        int inwin = w0 >= 0 && (w0 <= w1 ? (c >= w0 && c <= w1) : (c >= w0 || c <= w1));
        if (inwin)
            cv_rect(k, 0, 1, h, T_SURF);
        if (ph)
            cv_rect(k, mid - ph, 1, 2 * ph + 1, T_THEME);
        else
            cv_rect(k, mid, 1, 1, T_LINE);
        if (c == read) {
            cv_rect(k, 0, 1, 5, T_TEXT);
            cv_rect(k, h - 5, 1, 5, T_TEXT);
        }
        if (ui.gmark[c])                         /* a grain reads here: a mark at the top and the bottom */
            cv_rect(k, 0, 1, 7, T_ACCENT), cv_rect(k, h - 7, 1, 7, T_ACCENT);
        if (c == head)
            cv_rect(k, 0, 1, h, T_ACCENT);
        ui.drawn_pk[c] = ui.col_pk[c];
        ui.drawn_gm[c] = ui.gmark[c];
    }
    cv_blit(c0, STRIP_Y);
}

static void strip_frame(void)
{
    static uint8_t dirty[REC_COLS];
    int32_t head = (int32_t)(rec.w_pub / REC_PER_COL), read = -1, w0 = -1, w1 = -1;
    uint32_t c, k, win = rec.win_pub;
    int all = ui.strip_full;
    strip_cols();
    if (rec.delay_mode)                          /* the delay's read head */
        read = (int32_t)(rec.r_pub / REC_PER_COL);
    if (win && rec.freeze) {                     /* the frozen loop's window: its columns */
        uint32_t st = (rec.w_pub + REC_N - win) % REC_N;
        w0 = (int32_t)(st / REC_PER_COL);
        w1 = (int32_t)(((rec.w_pub + REC_N - 1u) % REC_N) / REC_PER_COL);
    }
    memset(ui.gmark, 0, sizeof ui.gmark);        /* the grains: a mark where each reads */
    for (k = 0; k < NG; k++)
        if (rec.g_pub[k] < REC_N)
            ui.gmark[rec.g_pub[k] / REC_PER_COL] = 1;
    for (c = 0; c < REC_COLS; c++)
        dirty[c] = (uint8_t)(all || ui.col_pk[c] != ui.drawn_pk[c] || ui.gmark[c] != ui.drawn_gm[c]);
    if (!all && (w0 != ui.d_w0 || w1 != ui.d_w1))   /* the window moved (or came, or went): every column */
        all = 1;
    if (all)
        for (c = 0; c < REC_COLS; c++)
            dirty[c] = 1;
    if (ui.d_head >= 0)
        dirty[ui.d_head] = 1;
    if (ui.d_read >= 0)
        dirty[ui.d_read] = 1;
    dirty[head] = 1;
    if (read >= 0)
        dirty[read] = 1;
    if (!all && head == ui.d_head && read == ui.d_read) {   /* nothing moved: only the changed peaks and marks */
        dirty[head] = ui.col_pk[head] != ui.drawn_pk[head] || ui.gmark[head] != ui.drawn_gm[head];
        if (read >= 0)
            dirty[read] = ui.col_pk[read] != ui.drawn_pk[read] || ui.gmark[read] != ui.drawn_gm[read];
    }
    for (c = 0; c < REC_COLS;) {                 /* the dirty columns in runs */
        uint32_t e;
        if (!dirty[c]) {
            c++;
            continue;
        }
        for (e = c; e < REC_COLS && dirty[e]; e++)
            ;
        strip_draw_run(c, e - c, head, read, w0, w1);
        c = e;
    }
    ui.d_head = (int16_t)head;
    ui.d_read = (int16_t)read;
    ui.d_w0 = (int16_t)w0;
    ui.d_w1 = (int16_t)w1;
    ui.strip_full = 0;
}

/* ------------------------------------------------------------ rows --- */
static uint32_t sig_top(uint32_t a)
{
    (void)a;
    return sig_mix(sig_mix(sig_mix(2166136261u, dat.cur), (uint32_t)sound_changed() << 1 | dat.is_new),
                   dat.bank[2u + (dat.cur >= NFACT ? dat.cur - NFACT : 0u) * ENTRY_N + 1u]);
}

static void draw_top(uint32_t a)
{
    char b[24];
    (void)a;
    if (dat.is_new)
        str_cpy(b, "NEW", sizeof b);
    else
        preset_name(b, dat.cur);
    if (!dat.is_new && sound_changed())
        cat(b + str_len(b), "*");
    cv_begin(240, TOP_H, T_BG);
    cv_text(8, CAP_IN(M, TOP_H - 1), &AF_M, APP_NAME, T_TEXT);
    cv_text_fit(116, CAP_IN(S, TOP_H - 1), &AF_S, b, T_THEME, T_BG, 116);
    cv_rect(0, TOP_H - 1, 240, 1, T_LINE);
    cv_blit(0, 0);
}

static uint32_t sig_pbar(uint32_t a)
{
    (void)a;
    return sig_mix(sig_mix(sig_mix(2166136261u, ui.page), prm[P_QUAL] << 8 | rec.mode), rec.freeze);
}

static void draw_pbar(uint32_t a)                /* "GRAINS 1/14", the quality and its length (FREEZE: the status row) */
{
    char b[24], *p;
    (void)a;
    p = unum(cat(cat(b, PAGE_NAME[ui.page]), " "), ui.page + 1u);
    unum(cat(p, "/"), NPAGES);
    cv_begin(240, PBAR_H, T_BG);
    cv_text(8, CAP_IN(S, PBAR_H), &AF_S, b, T_MID);
    {   /* the quality and its buffer's length: "HI 2.2S", "LO-FI 8.9S" */
        uint32_t ds = rec.n * 10u / (rec.half ? 22050u : 44100u);
        char q[16];
        fix(cat(cat(q, QUAL_N[rec.mode % 4u]), " "), ds, 10u);
        cat(q + str_len(q), "S");
        cv_text_r(232, CAP_IN(S, PBAR_H), &AF_S, q, T_THEME, T_BG);
    }
    cv_blit(0, PBAR_Y);
}

static uint32_t sig_param(uint32_t k)
{
    uint32_t id = PAGE_KNOB[ui.page][k];
    return sig_mix(sig_mix(sig_mix(2166136261u, ui.page), k),   /* (the mode too: TIME's milliseconds follow it) */
                   id == NONE ? 0xFFFFu : prm[id] | (uint32_t)prm_soon(id) << 8 | (uint32_t)rec.mode << 12);
}

static void draw_bar(int32_t x, int32_t y, int32_t w, uint32_t id, uint16_t c)
{
    int32_t span = PRM[id].max - PRM[id].min, v = span ? (int32_t)(prm[id] - PRM[id].min) * w / span : 0;
    cv_rect(x, y, w, 4, T_LINE);
    if (PRM[id].fmt == F_DENS || PRM[id].fmt == F_SEMI || PRM[id].fmt == F_CENT) {   /* centred: from the middle */
        int32_t m = x + w / 2, e = x + v;
        if (e != m)
            cv_rect(e < m ? e : m, y, e < m ? m - e : e - m, 4, c);
        cv_rect(m - 1, y - 2, 2, 8, T_TEXT);
    } else if (v)
        cv_rect(x, y, v, 4, c);
}

static void draw_cell(uint32_t k)                /* the GRAINS pages: a 120 x 26 cell, two to a row */
{
    int32_t x;
    char b[24];
    cv_begin(240, CELL_H, T_BG);                 /* (k and k + 1: one strip a row) */
    for (x = 0; x < 240; x += 120) {
        uint32_t id = PAGE_KNOB[ui.page][k + (uint32_t)(x / 120)];
        uint16_t c = prm_soon(id) ? T_DIM : T_THEME;
        const aafont_t *vf = &AF_M;
        prm_text(b, id);
        if (x + 6 + text_w(&AF_S, PRM[id].name) + 6 > x + 114 - text_w(&AF_M, b))
            vf = &AF_S;                          /* (a long value in a half-width cell: the small face) */
        lv_overlap(x + 6, x + 114, PRM[id].name, &AF_S, b, vf);
        cv_text(x + 6, 3, &AF_S, PRM[id].name, T_MID);
        cv_text_r(x + 114, vf == &AF_M ? 1 : 3, vf, b, c, T_BG);
        draw_bar(x + 6, 20, 108, id, c);
    }
    cv_blit(0, CELL_Y + (k >> 1) * CELL_H);
}

static void draw_prow(uint32_t k)                /* the other pages: a knob's parameter, name, value, a bar */
{
    uint32_t id = PAGE_KNOB[ui.page][k];
    char b[24];
    cv_begin(240, ROW_H, T_BG);
    if (id != NONE) {
        uint16_t c = prm_soon(id) ? T_DIM : T_THEME;
        prm_text(b, id);
        lv_overlap(8, 232, PRM[id].name, &AF_S, b, &AF_M);
        cv_text(8, 3, &AF_S, PRM[id].name, T_MID);
        cv_text_r(232, 1, &AF_M, b, c, T_BG);
        draw_bar(8, 19, 224, id, c);
    }
    cv_blit(0, ROW_Y + k * ROW_H);
}

static uint32_t sig_status(uint32_t a)
{
    (void)a;
    return sig_mix(sig_mix(sig_mix(sig_mix(sig_mix(sig_mix(2166136261u, rec.freeze), arp.hold), arp.on), fl.sounding),
                           prm[P_OCT]), prm[P_SMODE] << 4 | prm[P_VOICES]);
}

static void chip(int32_t x, int32_t w, const char *s, int on)
{
    if (on) {
        cv_rrect(x, 2, w, 15, 4, T_ACCENT, T_BG);
        cv_text_in(x, CAP_IN(S, 19), w, &AF_S, s, T_INK, T_ACCENT);
    } else
        cv_text_in(x, CAP_IN(S, 19), w, &AF_S, s, T_DIM, T_BG);
}

static void draw_status(uint32_t a)              /* FREEZE, HOLD, ARP, the voices, the octave */
{
    char b[16];
    (void)a;
    cv_begin(240, 19, T_BG);
    chip(2, 52, "FREEZE", rec.freeze);
    chip(56, 38, "HOLD", arp.hold);
    chip(96, 32, "ARP", arp.on);
    cat(unum(cat(unum(cat(b, "V "), fl.sounding), "/"), prm[P_VOICES]), "");
    cv_text_in(132, CAP_IN(S, 19), 46, &AF_S, b, fl.sounding ? T_TEXT : T_DIM, T_BG);
    snum(cat(b, "OCT "), (int32_t)prm[P_OCT] - 2);
    cv_text_in(182, CAP_IN(S, 19), 54, &AF_S, b, T_TEXT, T_BG);
    cv_blit(0, STAT_Y);
}

static uint32_t sig_load(uint32_t a)
{
    (void)a;
    return sig_mix(sig_mix(sig_mix(sig_mix(2166136261u, cpu_pct()), (uint32_t)ui.px << 8 | ui.hot),
                           (uint32_t)ui.hold), (rec.seeds != ui.seeds_seen) << 8 | prm[P_SMODE] << 4 |
                                               arp.ext_pub << 2 | arp.run_pub << 1 | rec.delay_mode << 9 |
                                               (uint32_t)rec.active << 12);
}

static void draw_load(uint32_t a)                /* CPU (the audio ISR), the seed mode (lit as seeds come), the clock,
                                                  * the output's meter */
{
    char b[16];
    int32_t x0 = 156, w = 76;
    (void)a;
    cv_begin(240, 17, T_BG);
    cat(unum(cat(b, "CPU "), cpu_pct()), "%");
    cv_text(8, CAP_IN(S, 17), &AF_S, b, cpu_pct() > 80u ? T_REC : T_MID);
    if (rec.delay_mode)                          /* the grains sounding, or LOOP in the grains' delay mode (not "DLY":
                                                  * that read as the DELAY effect) */
        str_cpy(b, "LOOP", sizeof b);
    else
        unum(cat(b, "G "), rec.active);
    cv_text(62, CAP_IN(S, 17), &AF_S, b, rec.active || rec.delay_mode ? T_THEME : T_DIM);
    cv_text(94, CAP_IN(S, 17), &AF_S, SMODE_N[prm[P_SMODE] % 3u],   /* the seed mode (ACCENT a moment per seed) */
            rec.seeds != ui.seeds_seen ? T_ACCENT : prm[P_SMODE] ? T_MID : T_DIM);
    cv_text_r(150, CAP_IN(S, 17), &AF_S, arp.ext_pub ? "EXT" : arp.run_pub ? "RUN" : "INT",
              arp.ext_pub || arp.run_pub ? T_THEME : T_DIM, T_BG);
    cv_rect(x0, 5, w, 7, T_LINE);
    if (ui.px)
        cv_rect(x0, 5, ui.px, 7, ui.hot ? T_REC : T_THEME);
    if (ui.hold > 1)
        cv_rect(x0 + ui.hold - 2, 3, 2, 11, ui.hot ? T_REC : T_TEXT);
    cv_blit(0, LOAD_Y);
}

#define HINT_NAV "SELECT: PAGES \xB7 HOME: GRAINS"
static const char *const HINT[NPAGES] = {
    "HOME AGAIN: GRAINS 2 \xB7 REC: FREEZE", "HOME AGAIN: RANDOM \xB7 SIZE MAX: DELAY",
    "RANDOM: EACH GRAIN'S OWN \xB7 HOME: GRAINS", "SCL AGAIN: CHORD \xB7 KEYS: A NOTE SEEDS",
    "HOLD KEYS: THE CHORD \xB7 OCT-/+: THE KEYS' OCTAVE", "EDIT AGAIN: BORE", "EDIT AGAIN: FLUTE", HINT_NAV, HINT_NAV,
    "ARP TAP: ON / OFF \xB7 ARP + PRESETS: TEMPO", "FX AGAIN: PHASER", "FX AGAIN: DELAY \xB7 ON: FX SETUP",
    "FX AGAIN: FX SETUP \xB7 MIX 0: OFF", "FX AGAIN: DISTORTION", "GLO AGAIN: MIDI",
    "PLAY: START / STOP \xB7 GLO AGAIN: AUDIO", "GLO AGAIN: GLOBAL"};   /* (AUDIO: the USB state, usb_text) */

static uint32_t sig_foot(uint32_t a)
{
    uint32_t h = sig_mix(sig_mix(2166136261u, ui.page), ui.save_on), i;
    int splash = fm1_ms - ui.t0 < SPLASH_MS;
    (void)a;
    if (msg_on())
        for (i = 0; ui.msg[i]; i++)
            h = sig_mix(h, (uint8_t)ui.msg[i]);
    if (ui.page == PG_GLO)                       /* (the profile: GLOBAL's footer) */
        for (i = 0; i < NPROF; i++)
            h = sig_mix(h, snd.prof_q8[i] * 100u / 256u);
    if (ui.page == PG_AUDIO) {                   /* (the USB state: AUDIO's footer) */
        char u[24];
        usb_text(u, sizeof u);
        for (i = 0; u[i]; i++)
            h = sig_mix(h, (uint8_t)u[i]);
    }
    return sig_mix(sig_mix(h, (uint32_t)msg_on() << 2 | ui.msg_warn << 1 | (uint32_t)splash), rec.cap);
}

/* the GLOBAL page's footer: the audio ISR's time by part, % of a half buffer (sound.c's profile, the unit only), and
 * the grain cap: "FL 30 GR 45 DI 8 PH 6 DL 3 \xB7 CAP 32" */
static void prof_text(char *b)
{
    static const char *const NM[NPROF] = {"FL ", " GR ", " DI ", " PH ", " DL "};
    uint32_t k;
    char *p = b;
    for (k = 0; k < NPROF; k++)
        p = unum(cat(p, NM[k]), snd.prof_q8[k] * 100u / 256u);
    unum(cat(p, " \xB7 CAP "), rec.cap ? rec.cap : NG);
}

static void draw_foot(uint32_t a)
{
    int on = msg_on();
    char pr[48];
    const char *s = on ? ui.msg : ui.save_on ? "SAVE: STORE \xB7 OTHER BUTTONS: CANCEL" :
                    fm1_ms - ui.t0 < SPLASH_MS ? APP_NAME " " APP_VERSION : HINT[ui.page];
    (void)a;
    if (!on && !ui.save_on && fm1_ms - ui.t0 >= SPLASH_MS && ui.page == PG_GLO) {
        prof_text(pr);
        s = pr;
    }
    if (!on && !ui.save_on && fm1_ms - ui.t0 >= SPLASH_MS && ui.page == PG_AUDIO) {
        usb_text(pr, sizeof pr);
        s = pr;
    }
    cv_begin(240, FOOT_H, T_BG);
    cv_rect(0, 0, 240, 1, T_LINE);
    cv_text_in(0, CAP_IN(S, FOOT_H) + 1, 240, &AF_S, s, on ? (ui.msg_warn ? T_REC : T_TEXT) : T_DIM, T_BG);
    cv_blit(0, FOOT_Y);
}

/* ------------------------------------------------------------ the SAVE screen --- */
static uint32_t sig_save(uint32_t a)
{
    uint32_t h = sig_mix(sig_mix(2166136261u, ui.save_slot), ui.save_cur), i;
    (void)a;
    for (i = 0; i < NAME_N; i++)
        h = sig_mix(h, (uint8_t)ui.save_name[i]);
    return sig_mix(h, (uint32_t)user_used(ui.save_slot));
}

static void draw_save(uint32_t a)                /* the slot, what it replaces, the name with its cursor */
{
    char b[32], old[24];
    uint32_t k;
    (void)a;
    cv_begin(240, 120, T_BG);
    cv_text_in(0, 4, 240, &AF_M, "SAVE PRESET", T_TEXT, T_BG);
    preset_name(old, NFACT + ui.save_slot);       /* "U05 EMPTY" or "U05 ITS NAME" */
    cat(cat(b, user_used(ui.save_slot) ? "REPLACES " : "INTO "), old);
    cv_text_fit(8, 28, &AF_S, b, T_THEME, T_BG, 224);
    for (k = 0; k < NAME_N; k++) {               /* 12 cells of 18 px, the cursor's underlined */
        char ch[2] = {ui.save_name[k] ? ui.save_name[k] : ' ', 0};
        int32_t x = 12 + (int32_t)k * 18;
        cv_rrect(x, 52, 16, 26, 3, k == ui.save_cur ? T_SEL : T_SURF, T_BG);
        cv_text_in(x, 57, 16, &AF_M, ch, T_TEXT, k == ui.save_cur ? T_SEL : T_SURF);
        if (k == ui.save_cur)
            cv_rect(x, 80, 16, 3, T_ACCENT);
    }
    cv_text_in(0, 92, 240, &AF_S, "PRESETS: SLOT \xB7 K1: CURSOR \xB7 K2: LETTER", T_MID, T_BG);
    cv_text_in(0, 106, 240, &AF_S, "K3: CLEAR THE NAME", T_MID, T_BG);
    cv_blit(0, 40);
}

/* ------------------------------------------------------------ the CHORD page --- */
static int32_t chord_key_iv(uint32_t k) { return (int32_t)(NOTE_KEY0 + k) - 60 + 12 * ui.cgrid; }   /* key -> interval */

static void chord_text(char *b, uint32_t n)      /* "0 +4 +7 +12", "NONE" */
{
    int32_t i;
    char *p = b, t[8];
    *b = 0;
    for (i = CH_LO; i < CH_LO + CH_N; i++)
        if (chord_has(i)) {
            snum(t, i);
            if ((uint32_t)(p - b) + str_len(t) + 2u >= n)
                break;
            if (p != b)
                *p++ = ' ';
            p = cat(p, t);
        }
    if (p == b)
        str_cpy(b, "NONE: HOLD KEYS", n);
}

static uint32_t sig_cgrid(uint32_t a)
{
    uint32_t h = sig_mix(2166136261u, (uint32_t)(ui.cgrid + 8)), k;
    (void)a;
    for (k = 0; k < 7u; k++)
        h = sig_mix(h, prm[P_CH0 + k]);
    return sig_mix(h, prm[P_CHORD]);
}

static void draw_cgrid(uint32_t a)               /* the grid's octave and the chord's intervals */
{
    char b[64], g[16];
    (void)a;
    cv_begin(240, ROW_H, T_BG);
    snum(cat(g, "OCT "), ui.cgrid);
    cv_text(8, 3, &AF_S, g, T_MID);
    chord_text(b, sizeof b);
    cv_text_fit(70, 3, &AF_S, b, prm[P_CHORD] ? T_THEME : T_DIM, T_BG, 162);
    cv_blit(0, ROW_Y + ROW_H);
}

static uint32_t sig_ckeys(uint32_t a)
{
    return sig_mix(sig_cgrid(a), fm1_in.notes);
}

static void draw_ckeys(uint32_t a)               /* the 27 keys F3..G5 as a keyboard: the chord's lit, held outlined */
{
    static const uint8_t BLACK[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    int32_t x[27], wx = 0, h = 2 * ROW_H - 2;
    uint32_t k, held = fm1_in.notes;
    (void)a;
    for (k = 0; k < 27u; k++) {                  /* white keys 15 px apart; a black one between its neighbours */
        if (BLACK[(NOTE_KEY0 + k) % 12u])
            x[k] = wx - 5;
        else
            x[k] = wx, wx += 15;
    }
    cv_begin(240, (uint32_t)h + 2u, T_BG);
    for (k = 0; k < 27u; k++)
        if (!BLACK[(NOTE_KEY0 + k) % 12u]) {
            int on = chord_has(chord_key_iv(k));
            cv_rect(x[k], 0, 14, h, on ? T_ACCENT : T_RAISE);
            if ((held >> k) & 1u)
                cv_frame(x[k], 0, 14, h, T_TEXT);
            if (chord_key_iv(k) == 0)            /* C4 (0) */
                cv_rect(x[k] + 5, h - 6, 4, 4, on ? T_INK : T_THEME);
        }
    for (k = 0; k < 27u; k++)
        if (BLACK[(NOTE_KEY0 + k) % 12u]) {
            int on = chord_has(chord_key_iv(k));
            cv_rect(x[k], 0, 10, h * 3 / 5, on ? T_ACCENT : T_SURF);
            if ((held >> k) & 1u)
                cv_frame(x[k], 0, 10, h * 3 / 5, T_TEXT);
        }
    cv_blit(0, ROW_Y + 2 * ROW_H);
}

/* the keys on the CHORD page: a chord pressed after every key was up replaces the chord, keys added to it join it;
 * setting a chord turns the grain chord on */
static void chord_capture(void)
{
    uint32_t now = fm1_in.notes, down = now & ~ui.chord_keys, k;
    char b[48], m[48];
    if (down) {
        if (!ui.chord_keys)
            chord_clear();
        for (k = 0; k < 27u; k++)
            if ((now >> k) & 1u)
                chord_set(chord_key_iv(k), 1);
        if (!prm[P_CHORD]) {
            prm[P_CHORD] = 1;
            ccq_push(PRM_CC[P_CHORD], 127u);
        }
        ui.saved = 0;
        chord_text(b, sizeof b);
        cat(cat(m, "CHORD "), b);
        msg(m, 0);
    }
    ui.chord_keys = now;
}

static const row_t ROWS_CHORD[] = {
    {0, TOP_H, sig_top, draw_top, 0},              {PBAR_Y, PBAR_H, sig_pbar, draw_pbar, 0},
    {ROW_Y, ROW_H, sig_param, draw_prow, 0},       {ROW_Y + ROW_H, ROW_H, sig_cgrid, draw_cgrid, 0},
    {ROW_Y + 2 * ROW_H, 2 * ROW_H, sig_ckeys, draw_ckeys, 0},
    {STAT_Y, 19, sig_status, draw_status, 0},      {LOAD_Y, 17, sig_load, draw_load, 0},
    {FOOT_Y, FOOT_H, sig_foot, draw_foot, 0}};

static const row_t ROWS_GRAIN[] = {
    {0, TOP_H, sig_top, draw_top, 0},              {PBAR_Y, PBAR_H, sig_pbar, draw_pbar, 0},
    {CELL_Y, CELL_H, sig_param, draw_cell, 0},     {CELL_Y + CELL_H, CELL_H, sig_param, draw_cell, 2},
    {STAT_Y, 19, sig_status, draw_status, 0},      {LOAD_Y, 17, sig_load, draw_load, 0},
    {FOOT_Y, FOOT_H, sig_foot, draw_foot, 0}};
static const row_t ROWS_PRM[] = {
    {0, TOP_H, sig_top, draw_top, 0},              {PBAR_Y, PBAR_H, sig_pbar, draw_pbar, 0},
    {ROW_Y, ROW_H, sig_param, draw_prow, 0},       {ROW_Y + ROW_H, ROW_H, sig_param, draw_prow, 1},
    {ROW_Y + 2 * ROW_H, ROW_H, sig_param, draw_prow, 2}, {ROW_Y + 3 * ROW_H, ROW_H, sig_param, draw_prow, 3},
    {STAT_Y, 19, sig_status, draw_status, 0},      {LOAD_Y, 17, sig_load, draw_load, 0},
    {FOOT_Y, FOOT_H, sig_foot, draw_foot, 0}};
static const row_t ROWS_SAVE[] = {
    {0, TOP_H, sig_top, draw_top, 0},              {40, 120, sig_save, draw_save, 0},
    {LOAD_Y, 17, sig_load, draw_load, 0},          {FOOT_Y, FOOT_H, sig_foot, draw_foot, 0}};

static uint32_t sig_param_k(uint32_t k)          /* a cell row's two parameters */
{
    return sig_mix(sig_param(k), sig_param(k + 1u));
}

static void ui_draw(void)
{
    const row_t *rows;
    uint32_t i, n, s, page = ui.save_on ? 0xFEu : ui.page;
    int all = ui.drawn_page != page;
    if (ui.save_on)
        rows = ROWS_SAVE, n = sizeof ROWS_SAVE / sizeof ROWS_SAVE[0];
    else if (GRAIN_PAGE(ui.page))
        rows = ROWS_GRAIN, n = sizeof ROWS_GRAIN / sizeof ROWS_GRAIN[0];
    else if (ui.page == PG_CHORD)
        rows = ROWS_CHORD, n = sizeof ROWS_CHORD / sizeof ROWS_CHORD[0];
    else
        rows = ROWS_PRM, n = sizeof ROWS_PRM / sizeof ROWS_PRM[0];
    if (all) {
        lcd_fill(0, 0, 240, 240, T_BG);
        ui.drawn_page = (uint8_t)page;
        ui.strip_full = 1;
    }
    for (i = 0; i < n; i++) {
        s = rows[i].draw == draw_cell ? sig_param_k(rows[i].arg) : rows[i].sig(rows[i].arg);
        if (!all && s == ui.sig[i])
            continue;
        ui.sig[i] = s;
        rows[i].draw(rows[i].arg);
    }
    if (!ui.save_on)
        strip_frame();
}

/* ------------------------------------------------------------ input --- */
static void ui_master(void)
{
    static int32_t avg = -1;
    int32_t v, q;
    if (ui.frames & 3u)
        return;
    v = fm1_adc_read(FM1_ADC_MASTER);
    if (v < 0)
        return;
    avg = avg < 0 ? v << 4 : avg + v - (avg >> 4);
    q = (avg >> 4) * 257 >> 10;
    if (q - snd.master_q8 > 2 || snd.master_q8 - q > 2 || q == 0 || q == 256)
        snd.master_q8 = q > 256 ? 256 : q;
}

static void set_page(uint32_t p) { ui.page = (uint8_t)(p % NPAGES); }

static void prm_turn(uint32_t id, int32_t s)     /* a knob turned on a parameter: its range, its CC, the message */
{
    char b[44], *p;
    int32_t v = (int32_t)prm[id] + s;
    v = v < PRM[id].min ? PRM[id].min : v > PRM[id].max ? PRM[id].max : v;
    if ((uint8_t)v == prm[id])
        return;
    prm[id] = (uint8_t)v;
    ui.saved = 0;
    if (PRM_CC[id])                              /* out as its CC (MIDI OUT on: seq_out) */
        ccq_push(PRM_CC[id], prm_to_cc(id));
    p = cat(cat(cat(cat(b, PAGE_NAME[ui.page]), " "), PRM[id].name), " ");   /* "GRAINS TIME 0.67 S" */
    if (id == P_QUAL)
        p = cat(b, "QUALITY ");
    prm_text(p, id);
    if (id == P_DENS && dens_mhz(prm[id]))
        cat(b + str_len(b), " /S");              /* (grains a second) */
    if (prm_soon(id))
        cat(b + str_len(b), " (SOON)");
    msg(b, 0);
}

static void preset_msg(uint32_t p, int ok)
{
    char b[32];
    preset_name(b, p);
    if (!ok)
        cat(b + str_len(b), ": NOT LOADED");
    msg(b, 0);
}

static void save_open(void)
{
    uint32_t k;
    char b[24];
    ui.save_on = 1;
    ui.save_slot = (uint8_t)(dat.cur >= NFACT ? dat.cur - NFACT : 0u);
    ui.save_cur = 0;
    if (dat.cur >= NFACT && user_used(dat.cur - NFACT))
        for (k = 0; k < NAME_N; k++)
            ui.save_name[k] = (char)bank_entry(dat.cur - NFACT)[1 + k];
    else {                                       /* a factory sound's name to start from */
        preset_name(b, dat.cur);
        for (k = 0; k < NAME_N; k++)
            ui.save_name[k] = ' ';
        {
            uint32_t o = 0;                      /* (after "F1 " or "F16 ") */
            while (b[o] && b[o] != ' ')
                o++;
            o += b[o] == ' ';
            for (k = 0; k < NAME_N && b[o + k]; k++)
                ui.save_name[k] = dat.is_new ? ' ' : b[o + k];
        }
    }
    ui.save_name[NAME_N] = 0;
}

static uint32_t name_idx(char c)
{
    uint32_t i;
    for (i = 0; NAME_CH[i]; i++)
        if (NAME_CH[i] == c)
            return i;
    return 0;
}

static void save_knobs(void)                     /* the SAVE screen: PRESETS the slot, K1 cursor, K2 letter, K3 clear */
{
    int32_t s;
    uint32_t n = sizeof NAME_CH - 1u, k;
    if ((s = panel_enc(EN_PRESET)) != 0)
        ui.save_slot = (uint8_t)(((int32_t)ui.save_slot + s % (int32_t)NUSER + (int32_t)NUSER) % (int32_t)NUSER);
    if ((s = panel_enc(EN_K1)) != 0) {
        int32_t c = (int32_t)ui.save_cur + s;
        ui.save_cur = (uint8_t)(c < 0 ? 0 : c >= (int32_t)NAME_N ? (int32_t)NAME_N - 1 : c);
    }
    if ((s = panel_enc(EN_K2)) != 0)
        ui.save_name[ui.save_cur] = NAME_CH[((int32_t)name_idx(ui.save_name[ui.save_cur]) + s % (int32_t)n +
                                             (int32_t)n) % (int32_t)n];
    if (panel_enc(EN_K3) != 0) {
        for (k = 0; k < NAME_N; k++)
            ui.save_name[k] = ' ';
        ui.save_cur = 0;
    }
    (void)panel_enc(EN_K4);
    (void)panel_enc(EN_SELECT);
    (void)panel_enc(EN_ALGO);
}

static void ui_knobs(void)
{
    static const uint8_t KNOB_ROLE[4] = {EN_K1, EN_K2, EN_K3, EN_K4};
    int32_t s;
    uint32_t k;
    if (ui.save_on) {
        save_knobs();
        return;
    }
    if ((s = panel_enc(EN_SELECT)) != 0)
        set_page((uint32_t)(((int32_t)ui.page + s % (int32_t)NPAGES + (int32_t)NPAGES) % (int32_t)NPAGES));
    for (k = 0; k < 4u; k++) {
        s = panel_enc(KNOB_ROLE[k]);
        if (s && PAGE_KNOB[ui.page][k] != NONE)
            prm_turn(PAGE_KNOB[ui.page][k], s);
        else if (s && ui.page == PG_CHORD && k == 1u) {   /* KNOB 2: the chord by semitones (OCT- / OCT+: the keys) */
            char b[48], t[40];
            int32_t dir = s > 0 ? 1 : -1, steps = s > 0 ? s : -s, moved = 0;
            while (steps-- && chord_shift(dir) == 0)
                moved = 1;
            if (moved) {
                ui.saved = 0;
                chord_text(t, sizeof t);
                cat(cat(b, "CHORD "), t);
                msg(b, 0);
            } else
                msg("CHORD AT ITS LIMIT (+-24)", 0);
        } else if (s && ui.page == PG_CHORD && k == 2u) {   /* KNOB 3: clear the chord */
            chord_clear();
            ui.saved = 0;
            msg("CHORD CLEARED", 0);
        }
    }
    if ((s = panel_enc(EN_ALGO)) != 0)           /* ALGORITHM: the recorder's quality */
        prm_turn(P_QUAL, s);
    if ((s = panel_enc(EN_PRESET)) != 0) {
        if (ui.arp_down) {                       /* ARP held + PRESETS: the tempo */
            char b[24];
            int32_t v = (int32_t)prm[P_TEMPO] + s;
            prm[P_TEMPO] = (uint8_t)(v < 40 ? 40 : v > 240 ? 240 : v);
            ccq_push(PRM_CC[P_TEMPO], prm_to_cc(P_TEMPO));
            ui.arp_long = 1;                     /* (this hold was for the tempo: no toggle on release) */
            cat(unum(cat(b, "TEMPO "), prm[P_TEMPO]), " BPM");
            msg(b, 0);
        } else {                                 /* browse: loads on turn (an empty user slot: shown, not loaded) */
            int32_t p = (int32_t)dat.cur + s;
            p = p < 0 ? 0 : p >= (int32_t)NPRESETS ? (int32_t)NPRESETS - 1 : p;
            if (preset_load((uint32_t)p) == 0)
                preset_msg((uint32_t)p, 1);
            else {
                dat.cur = (uint8_t)p;            /* (on the empty slot: the next turn goes on from here) */
                preset_msg((uint32_t)p, 0);
            }
        }
    }
}

static void ui_save_screen_buttons(uint32_t pressed)
{
    if (pressed & panel_mask(B_SAVE)) {          /* store: ~50 ms with the audio faded around the erase */
        char b[32];
        ui.saved = preset_save(ui.save_slot, ui.save_name) ? -1 : 1;
        ui.save_on = 0;
        ui.save_down = 0;
        if (ui.saved > 0) {
            char m[44];
            preset_name(b, dat.cur);
            cat(cat(m, "SAVED: "), b);
            msg(m, 0);
        } else
            msg("SAVE FAILED", 1);
    } else if (pressed) {
        ui.save_on = 0;
        msg("SAVE CANCELLED", 0);
    }
}

static void ui_buttons(void)
{
    char b[24];
    uint32_t now = fm1_in.buttons, pressed = now & ~ui.last_buttons;
    ui.last_buttons = now;
    if (ui.save_on) {
        ui_save_screen_buttons(pressed);
        return;
    }
    if (pressed & panel_mask(B_REC)) {
        rec.freeze = !rec.freeze;
        ccq_push(CC_FREEZE, rec.freeze ? 127u : 0u);
        msg(rec.freeze ? "FREEZE ON: THE BUFFER HELD" : "FREEZE OFF", 0);
    }
    if (pressed & panel_mask(B_SEQ)) {
        arp.hold = !arp.hold;
        ccq_push(CC_HOLD, arp.hold ? 127u : 0u);
        msg(arp.hold ? "HOLD ON" : "HOLD OFF", 0);
    }
    if (pressed & panel_mask(B_ARP)) {           /* a tap toggles the arp; held 0.5 s: its page */
        ui.arp_down = 1;
        ui.arp_long = 0;
        ui.arp_t0 = fm1_ms;
    }
    if (ui.arp_down && panel_held(B_ARP) && !ui.arp_long && fm1_ms - ui.arp_t0 >= HOLD_MS) {
        ui.arp_long = 1;
        set_page(PG_ARP);
    }
    if (ui.arp_down && !panel_held(B_ARP)) {
        if (!ui.arp_long) {
            arp.on = !arp.on;
            ccq_push(CC_ARP, arp.on ? 127u : 0u);
            msg(arp.on ? "ARP ON" : "ARP OFF", 0);
        }
        ui.arp_down = 0;
    }
    if (pressed & panel_mask(B_HOME)) {          /* GRAINS, then GRAINS 2, RANDOM; held: revert */
        set_page(ui.page == PG_GRAINS ? PG_GRAINS2 : ui.page == PG_GRAINS2 ? PG_RANDOM : PG_GRAINS);
        ui.home_down = 1;
        ui.home_long = 0;
        ui.home_t0 = fm1_ms;
    }
    if (ui.home_down && panel_held(B_HOME) && !ui.home_long && fm1_ms - ui.home_t0 >= HOLD_MS) {
        ui.home_long = 1;
        if (ui.home_t0 - ui.boot_ms < SAFE_WINDOW_MS && usb_uac_on) {
            usb_uac_switch(0);                   /* the safe mode: no audio function, MIDI (and updates) only */
            msg("USB: MIDI ONLY (AUDIO OFF)", 0);
        } else if (!dat.is_new && preset_load(dat.cur) == 0) {
            char m[44];
            preset_name(b, dat.cur);
            cat(cat(m, "REVERTED: "), b);
            msg(m, 0);
        } else
            msg("NOTHING TO REVERT TO", 0);
    }
    if (!panel_held(B_HOME))
        ui.home_down = 0;
    if (pressed & panel_mask(B_EDIT))
        set_page(ui.page == PG_FLUTE ? PG_BORE : PG_FLUTE);
    if (pressed & panel_mask(B_ENV))
        set_page(PG_BREATH);
    if (pressed & panel_mask(B_LFO))
        set_page(PG_VIB);
    if (pressed & panel_mask(B_SCL))             /* SEED, then CHORD on a second press */
        set_page(ui.page == PG_SEED ? PG_CHORD : PG_SEED);
    if (pressed & panel_mask(B_FX))              /* DISTORTION, PHASER, DELAY, FX SETUP, round */
        set_page(ui.page == PG_FX ? PG_PHASER : ui.page == PG_PHASER ? PG_DELAY : ui.page == PG_DELAY ? PG_FXS : PG_FX);
    if (pressed & panel_mask(B_GLO))
        set_page(ui.page == PG_GLO ? PG_MIDI : ui.page == PG_MIDI ? PG_AUDIO : PG_GLO);   /* GLOBAL, MIDI, AUDIO */
    if (pressed & panel_mask(B_PLAY)) {          /* the transport (seq.c seq_clock) */
        arp.play_req = 1;
        msg(arp.ext_pub ? (arp.halt_pub ? "CLOCK EXT: CONTINUE" : "CLOCK EXT: STOP") :
            arp.run_pub ? "STOP" : (prm[P_CLKOUT] ? "PLAY: MIDI CLOCK OUT" : "PLAY"), 0);
    }
    if (ui.page == PG_CHORD && (pressed & (panel_mask(B_OCTDN) | panel_mask(B_OCTUP)))) {
        int32_t g = ui.cgrid + ((pressed & panel_mask(B_OCTUP)) ? 1 : -1);   /* the CHORD page: the keys' octave there */
        ui.cgrid = (int8_t)(g < -2 ? -2 : g > 2 ? 2 : g);
        snum(cat(b, "CHORD KEYS OCTAVE "), ui.cgrid);
        msg(b, 0);
        pressed &= ~(panel_mask(B_OCTDN) | panel_mask(B_OCTUP));
    }
    if (pressed & panel_mask(B_OCTDN) && prm[P_OCT] > 0u) {
        prm[P_OCT]--;
        snum(cat(b, "OCTAVE "), (int32_t)prm[P_OCT] - 2);
        msg(b, 0);
    }
    if (pressed & panel_mask(B_OCTUP) && prm[P_OCT] < 4u) {
        prm[P_OCT]++;
        snum(cat(b, "OCTAVE "), (int32_t)prm[P_OCT] - 2);
        msg(b, 0);
    }
    if (pressed & panel_mask(B_SAVE)) {          /* a tap: the SAVE screen (on release); held 0.5 s: INIT */
        ui.save_down = 1;
        ui.save_long = 0;
        ui.save_t0 = fm1_ms;
    }
    if (ui.save_down && panel_held(B_SAVE) && !ui.save_long && fm1_ms - ui.save_t0 >= HOLD_MS) {
        ui.save_long = 1;
        sound_defaults();
        dat.is_new = 1;
        snap_base();
        msg("INIT: A PLAIN SOUND (NEW)", 0);
    }
    if (ui.save_down && !panel_held(B_SAVE)) {
        ui.save_down = 0;
        if (!ui.save_long) {
            save_open();
            ui.last_buttons = fm1_in.buttons;    /* (SAVE's release is not a cancel) */
        }
    }
}

static void ui_meters(void)
{
    int32_t p = snd.pk_pub, px = db10_px(peak_db10(p), 600, 76);
    ui.px = px;
    ui.hot = p >= 29204;
    if (px >= ui.hold) {
        ui.hold = px;
        ui.hold_t = fm1_ms;
    } else if (fm1_ms - ui.hold_t > 1000u)
        ui.hold = ui.hold > 3 ? ui.hold - 3 : 0;
    snd.pk_req = 1;
}

static void ui_leds(void)                        /* held buttons; REC frozen, SEQ hold, ARP on, PLAY running (blinking:
                                                  * following MIDI clock); the keys that sound */
{
    uint32_t b, k, blink = (fm1_ms / 250u) & 1u;
    for (b = 0; b < NB; b++)
        fm1_led_key(panel.btn[b], panel_held(b) || (b == B_REC && rec.freeze) || (b == B_SEQ && arp.hold) ||
                                      (b == B_ARP && arp.on) || (b == B_SAVE && ui.save_on) ||
                                      (b == B_PLAY && (arp.run_pub || (arp.ext_pub && !arp.halt_pub && blink))));
    for (k = 0; k < 27u; k++)                    /* (the CHORD page: the chord's keys) */
        fm1_led_key(14u + k, ui.page == PG_CHORD && !ui.save_on ? chord_has(chord_key_iv(k)) || ((fm1_in.notes >> k) & 1u)
                                                               : (int)((fl.lit >> k) & 1u));
}

static void ui_init(void)
{
    palette_set(PAL_TEAL);
    ui.drawn_page = 0xFF;
    ui.page = PG_GRAINS;
    ui.t0 = fm1_ms;
    ui.boot_ms = fm1_ms;
    ui.d_head = ui.d_read = ui.d_w0 = ui.d_w1 = -1;
    ui.cols_ok = 0;
}

static void ui_frame(void)
{
    uint32_t pc = fl.pc_req;
    ui.frames++;
    ui_master();
    so_set_on(prm[P_SCROUT]);                    /* AUDIO's SCREEN OUT: the screen on USB channels 3-4 */
    ui_buttons();
    ui_knobs();
    fl.keys_mute = (uint8_t)(ui.page == PG_CHORD && !ui.save_on);   /* (the keys set the chord there, no notes) */
    if (fl.keys_mute)
        chord_capture();
    else
        ui.chord_keys = fm1_in.notes;            /* (keys held when the page opens are not a chord) */
    if (pc) {                                    /* a program change (flute.c): 0..15 F1..F16, 16..31 U01..U16 */
        fl.pc_req = 0;
        preset_msg(pc - 1u, preset_load(pc - 1u) == 0);
    }
    ui_meters();
    if (rec.seeds != ui.seeds_seen && fm1_ms - ui.seeds_t > 80u) {   /* (a seed lights SEED for ~80 ms) */
        ui.seeds_seen = rec.seeds;
        ui.seeds_t = fm1_ms;
    }
    ui_leds();
    if (app_redraw) {
        app_redraw = 0;
        ui.drawn_page = 0xFF;
    }
    ui_draw();
}
