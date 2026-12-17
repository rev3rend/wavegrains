/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 M-Vave-OP1 contributors
 * Copyright (C) 2026 R. Luke DuBois */
/* Host test of Wavegrains (firmware/app/, docs/SPEC.md) on the host platform (tests/host_platform.h):
 *   screen   every page and the SAVE screen drawn, lazy, redrawn after app_redraw; the layout lint and no label running
 *            into its value at every parameter's widest values; the buffer strip (drawn from the recorder, still while
 *            frozen); PNGs in build/shots/
 *   controls the controls table's rows (docs/SPEC.md "Controls"): the page buttons, HOME / ARP / SAVE taps and holds,
 *            REC, SEQ, PLAY, OCT, SELECT, ALGORITHM, PRESETS (and with ARP held), KNOB 1..4; the LEDs
 *   stored   a user preset saved with its name, a power cycle, the settings, another app's records, damaged values, an
 *            older (shorter) preset bank, no flash
 *   sound    the flute's pitch (keys, MIDI, the octave, the bend), its level, no click, silence after the release,
 *            note-offs (off, velocity 0, another channel, a lost stream, CC 123, app_audio_stop), the voices (8, VOICES
 *            1, stealing), the recorder (the delay, FREEZE, FEEDBACK), DRY/WET
 *   MIDI     notes and CCs out, CCs in, program change, the seeds (KEYS, CLOCK)
 * Prove a new check can fail: break the code once, watch it go red.
 *   cc -O1 -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/app_test tests/app_test.c -lm
 *   build/host/app_test */
#include "host_platform.h"
#include <math.h>

static int failed;
static void check(const char *what, int ok)
{
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    failed += !ok;
}

static int reader_alive;                         /* the reader test: a HELLO every 2 s, as a real reader sends */
static void sr_hello(void);

static void frames(uint32_t n)
{
    while (n--) {
        if (reader_alive && fm1_ms % 2000u < 16u && !host_sx_ready)   /* (not over a frame still waiting) */
            sr_hello();
        host_frame();
    }
}

static void tap(uint32_t b)
{
    host_press(b, 1);
    host_frame();
    host_press(b, 0);
    host_frame();
}

static void hold(uint32_t b, uint32_t ms)
{
    host_press(b, 1);
    frames(ms / 16u + 2u);
    host_press(b, 0);
    host_frame();
}

#define SECS 2u
static int32_t buf[2u * (FS * SECS + CTL)];   /* (+ a block: render rounds up) */

static void render(uint32_t frames_n) { host_render(buf, (frames_n + CTL - 1u) / CTL * CTL); }   /* (rounded up: every
                                                                                * frame asked for is fresh) */
#define FR(f) (buf + 2u * (f))           /* frame f of the last render (stereo: two samples a frame) */

/* ---------------------------------------------------------------- screen --- */
static uint32_t ink_rows(uint32_t y0, uint32_t y1)   /* rows in y0..y1 with anything but the background */
{
    uint32_t x, y, n = 0;
    for (y = y0; y < y1; y++)
        for (x = 0; x < 240u; x++)
            if (host_fb[y * 240u + x] != T_BG) {
                n++;
                break;
            }
    return n;
}

static uint32_t count_colour(uint32_t y0, uint32_t y1, uint16_t c)
{
    uint32_t i, n = 0;
    for (i = y0 * 240u; i < y1 * 240u; i++)
        n += host_fb[i] == c;
    return n;
}

static int32_t head_x(void)                      /* the write head's column in the strip (ACCENT down its middle) */
{
    uint32_t x;
    for (x = 0; x < 240u; x++)
        if (host_fb[(STRIP_Y + 30u) * 240u + x] == T_ACCENT)
            return (int32_t)x;
    return -1;
}

static void goto_page(uint32_t p)                /* SELECT until the page is p */
{
    int guard = 20;
    while (ui.page != p && guard--) {
        host_turn(EN_SELECT, 1);
        host_frame();
    }
}

static void screen(void)
{
    uint32_t p, id, pass;
    char path[64];
    host_boot();
    host_frame();
    check("boot: the top bar, the strip and the cells drawn",
          ink_rows(0, TOP_H) > 8u && ink_rows(CELL_Y, STAT_Y) > 20u && ui.page == PG_GRAINS);
    {   /* the large face is sparse (tools/gen_aa_font.py L_CHARS): a character it lacks draws as a space */
        const char *c = APP_NAME;
        int all = 1;
        for (; *c; c++)
            all &= glyph_at(&AF_L, (uint8_t)*c) >= 0;
        check("boot: every character of APP_NAME is in the large font", all);
    }
    check("boot: the preset F1 shown, not changed", dat.cur == 0 && !sound_changed());
    host_png("build/shots/boot.png");
    host_frame();
    check("lazy: nothing changed, nothing sent to the panel", host_blits == 0u);

    for (p = 0; p < NPAGES; p++) {               /* every page through SELECT, a PNG each */
        goto_page(p);
        frames(2);
        snprintf(path, sizeof path, "build/shots/page_%02u_%s.png", p, PAGE_NAME[p]);
        for (char *c = path + 12; *c; c++)       /* ("GRAINS 2": no space in the file's name) */
            if (*c == ' ')
                *c = '_';
        host_png(path);
        check(PAGE_NAME[p], ui.page == p && ink_rows(ROW_Y, STAT_Y) > 10u && host_clipped == 0u);
    }
    host_turn(EN_SELECT, 1);
    host_frame();
    check("SELECT past AUDIO: back to GRAINS", ui.page == PG_GRAINS);

    host_clipped = 0;
    ui.overlaps = 0;
    for (pass = 0; pass < 3u; pass++) {          /* every parameter at its min, max and default, on its page */
        for (id = 0; id < NPRM; id++)
            prm[id] = pass == 0u ? PRM[id].min : pass == 1u ? PRM[id].max : PRM[id].def;
        rec.freeze = pass == 1u;
        arp.on = arp.hold = pass == 1u;
        fl.sounding = pass == 1u ? 8u : 0u;
        for (p = 0; p < NPAGES; p++) {
            goto_page(p);
            host_frame();
        }
    }
    {
        char m[80];
        snprintf(m, sizeof m, "layout: nothing cut at the widest values (%u, %s)", host_clipped,
                 host_clip_what ? host_clip_what : "-");
        check(m, host_clipped == 0u);
    }
    {
        char m[80];
        snprintf(m, sizeof m, "layout: no label runs into its value (%u, %s)", ui.overlaps,
                 ui.overlap_what ? ui.overlap_what : "-");
        check(m, ui.overlaps == 0u);
    }
    prm_defaults();
    rec.freeze = 0;
    arp.on = arp.hold = 0;
    fl.sounding = 0;
    goto_page(PG_GRAINS);
    host_png("build/shots/widest_reset.png");

    {
        uint32_t before = ink_rows(0, 240);
        memset(host_fb, 0, sizeof host_fb);      /* the platform drew over the screen (UBOOT countdown) */
        app_redraw = 1;
        host_frame();
        check("app_redraw: the whole screen drawn again", ink_rows(0, 240) == before && before > 100u && !app_redraw);
    }
}

/* the strip after some sound: the waveform where it was written, the write head moving, still while frozen */
static void strip(void)
{
    int32_t x0, x1, x2;
    goto_page(PG_GRAINS);
    prm[P_WET] = 50;
    fm1_in.notes = 1u << 12;                     /* F4 */
    render(FS / 2u);
    fm1_in.notes = 0;
    render(FS / 4u);
    host_frame();
    x0 = head_x();
    check("strip: the waveform drawn where the flute was recorded", count_colour(STRIP_Y, STRIP_Y + STRIP_BIG, T_THEME) > 400u);
    check("strip: the write head drawn", x0 >= 0);
    render(FS / 4u);
    host_frame();
    x1 = head_x();
    check("strip: the write head moves with the recording (~27 columns in 0.25 s)", x1 - x0 >= 20 && x1 - x0 <= 34);
    host_png("build/shots/strip.png");
    tap(B_REC);
    render(FS / 4u);
    host_frame();
    x2 = head_x();
    check("strip: frozen, the write head stays", rec.freeze && x2 == x1);
    host_png("build/shots/frozen.png");
    tap(B_REC);
    check("REC again: FREEZE off", !rec.freeze);
    goto_page(PG_FLUTE);
    host_frame();
    check("small strip on the other pages", count_colour(STRIP_Y, STRIP_Y + STRIP_SMALL, T_THEME) > 50u);
    goto_page(PG_GRAINS);
}

/* ---------------------------------------------------------------- controls --- */
static void controls(void)
{
    uint32_t pkt, got;
    uint8_t t0;
    goto_page(PG_GRAINS);
    tap(B_HOME);
    check("HOME on GRAINS: GRAINS 2", ui.page == PG_GRAINS2);
    tap(B_HOME);
    check("HOME again: RANDOM", ui.page == PG_RANDOM);
    tap(B_HOME);
    check("HOME again: GRAINS", ui.page == PG_GRAINS);
    tap(B_EDIT);
    check("EDIT: FLUTE", ui.page == PG_FLUTE);
    tap(B_EDIT);
    check("EDIT again: BORE", ui.page == PG_BORE);
    tap(B_ENV);
    check("ENV: BREATH", ui.page == PG_BREATH);
    tap(B_LFO);
    check("LFO: VIBRATO", ui.page == PG_VIB);
    tap(B_SCL);
    check("SCL: SEED", ui.page == PG_SEED);
    tap(B_FX);
    check("FX: DISTORTION (DRIVE, SQUISH, TONE, OUTPUT)", ui.page == PG_FX && ink_rows(ROW_Y, ROW_Y + 4u * ROW_H) > 60u);
    host_png("build/shots/fx_distortion.png");
    tap(B_FX);
    check("FX again: PHASER", ui.page == PG_PHASER);
    tap(B_FX);
    check("FX again: DELAY", ui.page == PG_DELAY);
    tap(B_FX);
    check("FX again: FX SETUP (the inserts and modes)", ui.page == PG_FXS);
    tap(B_FX);
    check("FX again: DISTORTION", ui.page == PG_FX);
    tap(B_GLO);
    check("GLO: GLOBAL", ui.page == PG_GLO);
    tap(B_GLO);
    check("GLO again: MIDI", ui.page == PG_MIDI);
    tap(B_GLO);
    check("GLO a third time: AUDIO", ui.page == PG_AUDIO);
    tap(B_HOME);
    check("HOME from elsewhere: GRAINS", ui.page == PG_GRAINS);

    tap(B_ARP);
    check("ARP tap: the arp on", arp.on);
    tap(B_ARP);
    check("ARP tap again: off", !arp.on);
    hold(B_ARP, 600);
    check("ARP held: the ARP page, the arp not toggled", ui.page == PG_ARP && !arp.on);
    host_press(B_ARP, 1);
    host_frame();
    t0 = prm[P_TEMPO];
    host_turn(EN_PRESET, 5);
    host_frame();
    host_press(B_ARP, 0);
    host_frame();
    check("ARP held + PRESETS: the tempo, no toggle, the preset kept",
          prm[P_TEMPO] == t0 + 5 && !arp.on && dat.cur == 0);
    tap(B_SEQ);
    check("SEQ: hold on", arp.hold);
    tap(B_SEQ);
    check("SEQ again: hold off", !arp.hold);
    tap(B_OCTUP);
    check("OCT+: the octave up", prm[P_OCT] == 3u);
    tap(B_OCTDN);
    tap(B_OCTDN);
    check("OCT- twice: the octave down", prm[P_OCT] == 1u);
    tap(B_OCTUP);

    goto_page(PG_GRAINS);
    render(CTL * 8u);                            /* (the switches' CCs queued above go out first) */
    while (host_midi_out(&pkt))
        ;
    host_turn(EN_K1, 5);
    host_frame();
    render(CTL);
    got = host_midi_out(&pkt) ? pkt : 0;
    check("KNOB 1 on GRAINS: TIME +5, out as CC 22", prm[P_TIME] == 35u && ((got >> 8) & 0xF0u) == 0xB0u &&
                                                         ((got >> 16) & 0x7Fu) == 22u && ((got >> 24) & 0x7Fu) == prm_to_cc(P_TIME));
    check("a knob turned: the footer says it", msg_on() && strstr(ui.msg, "TIME") != 0);
    check("a knob turned: the preset marked changed", sound_changed());
    host_turn(EN_K4, -200);
    host_frame();
    check("KNOB 4 clamps at the range", prm[P_DENS] == 0u);
    host_turn(EN_ALGO, 1);
    host_frame();
    check("ALGORITHM: the quality (MID)", prm[P_QUAL] == 1u && strstr(ui.msg, "QUALITY MID") != 0);
    host_turn(EN_ALGO, -1);
    host_frame();

    hold(B_HOME, 600);
    check("HOME held: revert to the preset (F1 PURE FLUTE: TIME 15)", !sound_changed() && prm[P_TIME] == 15u);
    host_turn(EN_PRESET, 1);
    host_frame();
    check("PRESETS: F2 BREATH CLOUD loaded on the turn", dat.cur == 1u && prm[P_NOISE] == 70u && !sound_changed());
    host_png("build/shots/preset_f2.png");
    host_turn(EN_PRESET, 15);                    /* F2 + 15: U01, empty */
    host_frame();
    check("PRESETS onto an empty user slot: shown, not loaded", dat.cur == 16u && prm[P_NOISE] == 70u &&
                                                                     strstr(ui.msg, "U01 EMPTY") != 0);
    host_turn(EN_PRESET, -40);
    host_frame();
    check("PRESETS back to F1", dat.cur == 0u && prm[P_WET] == 20u && prm[P_VDEPTH] == 15u);

    hold(B_SAVE, 600);
    check("SAVE held: INIT (NEW), the screen not opened", dat.is_new && !ui.save_on && prm[P_NOISE] == PRM[P_NOISE].def);
    host_frame();
    host_png("build/shots/init_new.png");
    host_clipped = 0;
    tap(B_SAVE);
    check("SAVE tap: the SAVE screen", ui.save_on);
    frames(200);                                 /* (the footer's message gone: its own hint drawn) */
    host_png("build/shots/save_screen.png");
    {
        char m[96];
        snprintf(m, sizeof m, "SAVE screen: drawn, nothing cut, its footer too (%u, %s)", host_clipped,
                 host_clip_what ? host_clip_what : "-");
        check(m, ink_rows(40, 160) > 60u && host_clipped == 0u);
    }
    tap(B_PLAY);
    check("SAVE screen: another button cancels", !ui.save_on && strstr(ui.msg, "CANCEL") != 0);
    render(CTL);
    tap(B_PLAY);                                 /* (the cancelling press was not a transport press) */
    render(CTL * 4u);
    host_frame();
    check("PLAY: the transport runs", arp.run_pub);
    tap(B_PLAY);
    render(CTL * 4u);
    host_frame();
    check("PLAY again: stopped", !arp.run_pub);
    preset_load(0);

    fm1_in.notes = 1u;                           /* a key held: its LED lit once it sounds */
    render(CTL * 4u);
    host_frame();
    check("a key held: its LED lit (id 14), the others dark", host_led[14] && !host_led[15]);
    host_press(B_REC, 1);
    host_frame();
    check("a button held: its LED lit", host_led[panel.btn[B_REC]]);
    host_press(B_REC, 0);
    host_frame();
    check("REC: FREEZE on, its LED stays lit", rec.freeze && host_led[panel.btn[B_REC]]);
    tap(B_REC);
    fm1_in.notes = 0;
    render(FS / 2u);
    host_frame();
    check("released: the key's LED dark", !host_led[14]);
}

/* ---------------------------------------------------------------- stored --- */
static void power_cycle(void)                    /* the app's RAM gone (and the pool: zero at boot), the flash kept */
{
    uint32_t pkt;
    memset((void *)prm, 0, sizeof prm);
    memset(&dat, 0, sizeof dat);
    memset(&fl, 0, sizeof fl);
    memset(&rec, 0, sizeof rec);
    memset(&arp, 0, sizeof arp);
    arp.note = arp.note_pub = -1;
    memset(&ccq, 0, sizeof ccq);
    memset((void *)&snd, 0, sizeof snd);
    snd.master_q8 = 256;
    memset(&ui, 0, sizeof ui);
    ui.drawn_page = 0xFF;
    memset(rec_mem, rec.mu ? 0xFF : 0, sizeof rec_mem);
    memset(fl_bore, 0, sizeof fl_bore);
    memset(fl_jet, 0, sizeof fl_jet);
    memset(&fx, 0, sizeof fx);                   /* (the effects' state and the delay's memory, as at power-up) */
    memset(&ph, 0, sizeof ph);
    ph_mode = 0;
    memset(&dly, 0, sizeof dly);
    memset(dly_buf, 0, sizeof dly_buf);
    fm1_in.notes = 0;
    while (midi_in_take(&pkt, 0))
        ;
    while (host_midi_out(&pkt))
        ;
    host_boot();
    host_frame();
}

static void stored(void)
{
    uint32_t k;
    char m[96];
    host_nor_erase();
    power_cycle();
    check("a fresh unit: F1, defaults", dat.cur == 0u && prm[P_WET] == 20u && prm[P_VOICES] == 8u);
    {   /* the 16 factory sounds: every value in range, names "F1 PURE FLUTE" .. "F16 DRONE WASH" fitting the screen,
         * each one plays (8 notes for 2 s): finite, not silent, not clipping hard; the chords where they belong */
        uint32_t p, j, bad = 0, silent = 0, wild = 0, longest = 0;
        char nm[24];
        for (p = 0; p < NFACT; p++) {
            for (j = 0; j < FACT[p].n; j++)
                bad += FACT[p].set[j][0] >= NPRM || !prm_ok(FACT[p].set[j][0], FACT[p].set[j][1]);
            preset_name(nm, p);
            longest = strlen(nm) > longest ? (uint32_t)strlen(nm) : longest;
        }
        preset_name(nm, 9);
        check("factory: every value in range, F10 named F10", bad == 0u && !strncmp(nm, "F10 ", 4) && longest <= 17u);
        preset_name(nm, NFACT + 15u);
        check("U16 is the last user slot", !strncmp(nm, "U16 ", 4) && NPRESETS == 32u);
        for (p = 0; p < NFACT; p++) {
            static const int notes[4] = {57, 60, 64, 69};
            double e = 0, mx = 0;
            uint32_t i;
            preset_load(p);
            for (i = 0; i < 4u; i++)
                host_midi(0x90, notes[i], 100);
            render(2u * FS);
            for (i = 0; i < 2u * FS; i++) {
                double v = fabs((double)buf[i]);
                e += v;
                mx = v > mx ? v : mx;
                wild += !isfinite((double)buf[i]);
            }
            silent += e / (2.0 * FS) < 50.0;
            wild += mx >= 32767.0 && p != 9u;    /* (LO-FI GRIT may touch the limiter) */
            for (i = 0; i < 4u; i++)
                host_midi(0x80, notes[i], 0);
            render(FS);
        }
        snprintf(m, sizeof m, "factory: all 16 play, none silent (%u), none wild (%u)", silent, wild);
        check(m, silent == 0u && wild == 0u);
        preset_load(5);
        check("F6 CHORD CLOUD: the chord 0 7 12 16", prm[P_CHORD] && chord_has(0) && chord_has(7) && chord_has(12) &&
                                                     chord_has(16) && !chord_has(3));
        preset_load(6);
        check("F7 MINOR SWARM: the chord 0 3 7 10", chord_has(0) && chord_has(3) && chord_has(7) && chord_has(10));
        preset_load(12);
        check("F13 CLOCK GRAINS: the chord 0 7 12 19", chord_has(0) && chord_has(7) && chord_has(12) && chord_has(19));
        preset_load(0);
    }
    prm[P_TIME] = 77;
    prm[P_PRESS] = 66;
    prm[P_VOICES] = 5;                           /* a setting */
    tap(B_SAVE);
    host_turn(EN_PRESET, 2);                     /* U03 */
    host_turn(EN_K3, 1);                         /* clear the name */
    host_frame();
    for (k = 0; k < 4u; k++) {                   /* "MINE": M I N E */
        static const char W[] = "MINE";
        host_turn(EN_K2, (int32_t)name_idx(W[k]));
        host_frame();
        host_turn(EN_K1, 1);                     /* (the cursor is read before the letter: a frame each) */
        host_frame();
    }
    host_png("build/shots/save_named.png");
    tap(B_SAVE);
    if (!(ui.saved == 1 && dat.cur == NFACT + 2u && strstr(ui.msg, "U03 MINE")))
        printf("  (saved %d, preset %u, \"%s\")\n", ui.saved, dat.cur, ui.msg);
    check("SAVE: stored into U03, SAVED shown", ui.saved == 1 && dat.cur == NFACT + 2u && strstr(ui.msg, "U03 MINE") != 0);
    host_png("build/shots/saved.png");
    power_cycle();
    {
        char b[24];
        preset_name(b, dat.cur);
        check("power-on: U03 MINE back, its sound and the settings", dat.cur == NFACT + 2u && prm[P_TIME] == 77u &&
                                                                          prm[P_PRESS] == 66u && prm[P_VOICES] == 5u &&
                                                                          !strcmp(b, "U03 MINE"));
    }
    {   /* another firmware's records in the same slots: read as empty */
        uint8_t other[64];
        memset(other, 7, sizeof other);
        host_nor_erase();
        store_save(0, 0x12345678u, other, sizeof other);
        store_save(1, 0x12345678u, other, sizeof other);
        power_cycle();
        check("another app's records: ignored (F1, defaults)", dat.cur == 0u && prm[P_VOICES] == 8u && !user_used(0));
    }
    {   /* ours, damaged: every value out of range, a preset beyond the last */
        set_rec_t r;
        memset(&r, 0xEE, sizeof r);
        r.ver = DATA_VER;
        store_save(0, APP_ID, &r, sizeof r);
        memset(dat.bank, 0, sizeof dat.bank);
        dat.bank[0] = DATA_VER;
        dat.bank[1] = NPRM;
        bank_entry(0)[0] = 1;
        memset(bank_entry(0) + 1, 0x01, NAME_N); /* an unprintable name */
        memset(bank_entry(0) + 1 + NAME_N, 0xEE, NPRM);
        store_save(1, APP_ID, dat.bank, sizeof dat.bank);
        power_cycle();
        check("damaged settings: defaults, F1", dat.cur == 0u && prm[P_VOICES] == 8u && prm[P_MCHAN] == 0u);
        preset_load(NFACT);
        check("damaged preset: its values at their defaults, its name spaces", prm[P_TIME] == PRM[P_TIME].def &&
                                                                                 bank_entry(0)[1] == ' ');
    }
    {   /* an older bank, written with fewer parameters: those it lacks at their defaults */
        uint8_t old[2u + NUSER * (1u + NAME_N + 10u)];
        memset(old, 0, sizeof old);
        old[0] = DATA_VER;
        old[1] = 10;
        old[2] = 1;
        memcpy(&old[3], "OLD ONE     ", NAME_N);
        old[3 + NAME_N + P_TIME] = 12;
        old[3 + NAME_N + P_INPUT] = 99;           /* (beyond 10: never read) */
        store_save(1, APP_ID, old, sizeof old);
        host_nor_erase();
        store_save(1, APP_ID, old, sizeof old);
        power_cycle();
        check("an older bank: U01 loads, the newer parameters at their defaults",
              preset_load(NFACT) == 0 && prm[P_TIME] == 12u && prm[P_PRESS] == PRM[P_PRESS].def);
    }
    flash_ok = 0;
    tap(B_SAVE);
    tap(B_SAVE);
    check("no flash: SAVE fails visibly", ui.saved == -1 && strstr(ui.msg, "FAILED") != 0);
    flash_ok = 1;
    host_nor_erase();
    power_cycle();
}

/* ---------------------------------------------------------------- sound --- */
static double pitch(const int32_t *b, uint32_t frames_n)   /* the period by autocorrelation (left), Hz */
{
    static double x[FS];
    uint32_t i, lag, best = 0, n = frames_n > FS ? FS : frames_n;
    double bv = 0, prev = 0, r0 = 0;
    int dipped = 0;
    for (i = 0; i < n; i++)
        x[i] = b[2u * i];
    for (i = 0; i < n / 2u; i++)
        r0 += x[i] * x[i];
    for (lag = FS / 2000u; lag < FS / 40u; lag++) {   /* the first strong peak after the correlation dips */
        double r = 0;
        for (i = 0; i < n / 2u; i++)
            r += x[i] * x[i + lag];
        if (r < 0.3 * r0)                        /* (past the main lobe around lag 0) */
            dipped = 1;
        if (dipped && r > bv && r > 0.6 * r0 && prev < r) {
            bv = r;
            best = lag;
        } else if (best && r < bv)
            break;
        prev = r;
    }
    if (!best)
        return 0;
    {   /* parabolic interpolation around the peak */
        double rm = 0, rp = 0, d;
        for (i = 0; i < n / 2u; i++) {
            rm += x[i] * x[i + best - 1u];
            rp += x[i] * x[i + best + 1u];
        }
        d = (rm - rp) / (2.0 * (rm - 2.0 * bv + rp));
        return FS / ((double)best + d);
    }
}

static int32_t peak(const int32_t *b, uint32_t frames_n)
{
    int32_t m = 0;
    uint32_t i;
    for (i = 0; i < 2u * frames_n; i++)
        m = abs(b[i]) > m ? abs(b[i]) : m;
    return m;
}

static int32_t max_step(const int32_t *b, uint32_t frames_n)   /* the largest jump between two samples: a click */
{
    int32_t m = 0;
    uint32_t i;
    for (i = 1; i < frames_n; i++)
        m = abs(b[2u * i] - b[2u * (i - 1u)]) > m ? abs(b[2u * i] - b[2u * (i - 1u)]) : m;
    return m;
}

/* a hard cut: the largest sample followed by 8 exact zeros (a voice stopped mid-sound, or a stolen voice not faded:
 * the new one starts from silence, its bore empty, so a cut shows as a jump to exact zeros) */
static int32_t cut(const int32_t *b, uint32_t frames_n)
{
    int32_t m = 0;
    uint32_t i, k;
    for (i = 0; i + 9u < frames_n; i++) {
        int z = 1;
        for (k = 1; k <= 8u && z; k++)
            z = b[2u * (i + k)] == 0;
        if (z && abs(b[2u * i]) > m)
            m = abs(b[2u * i]);
    }
    return m;
}

static double cents(double f, double ref) { return 1200.0 * log2(f / ref); }

static void quiet(void)                          /* every note off and the recorder silent */
{
    fm1_in.notes = 0;
    host_midi(0xB0, 123, 0);
    render(FS);
    memset(rec_mem, rec.mu ? 0xFF : 0, sizeof rec_mem);
    render(CTL);
}

static int32_t steady_step;

static void sound(void)
{
    double f;
    char m[96];
    host_nor_erase();
    power_cycle();
    sound_defaults();                            /* (the plain sound, INIT's: no effect, no echo) */
    prm[P_WET] = 0;                              /* the flute alone (the recorder's echo tested below) */
    render(1024);
    check("silence with nothing held", peak(buf, 1024) == 0);

    fm1_in.notes = 1u;                           /* key 0: F3, 174.61 Hz */
    render(FS);
    f = pitch(FR(FS / 2u), FS / 2u);
    snprintf(m, sizeof m, "key F3: 174.6 Hz within 25 cents (%.2f Hz, %+.1f ct)", f, cents(f, 174.614));
    check(m, fabs(cents(f, 174.614)) < 25.0);
    snprintf(m, sizeof m, "key F3: a healthy level (peak %d)", peak(FR(FS / 2u), FS / 2u));
    check(m, peak(FR(FS / 2u), FS / 2u) > 2000 && peak(FR(FS / 2u), FS / 2u) < 32767);
    {   /* the jet table clips at +-1: a steady flute tone has steep edges of its own; a click is a step beyond them */
        int32_t steady = max_step(FR(FS / 2u), FS / 2u);
        snprintf(m, sizeof m, "key F3: the attack no steeper than the tone (%d, steady %d)", max_step(buf, 4096), steady);
        check(m, max_step(buf, 4096) <= steady + steady / 8);
        steady_step = steady;
    }
    {
        uint32_t i, same = 1;
        for (i = 0; i < FS; i++)
            same &= buf[2u * i] == buf[2u * i + 1u];
        check("mono until the grains' STEREO: left = right", same);
    }
    fm1_in.notes = 0;
    render(FS / 2u);
    check("released: silent within 0.5 s, the voice free", peak(FR(FS / 4u), FS / 4u) == 0 && fl.sounding == 0u);
    check("released: no click (no step beyond the tone's)", max_step(buf, 2048) <= steady_step + steady_step / 8);
    snprintf(m, sizeof m, "released: the tail fades to silence, not cut (%d)", cut(buf, FS / 2u));
    check(m, cut(buf, FS / 2u) < 300);

    host_midi(0x90, 69, 100);                    /* A4 over USB-MIDI */
    render(FS);
    f = pitch(FR(FS / 2u), FS / 2u);
    snprintf(m, sizeof m, "MIDI A4: 440 Hz within 25 cents (%.2f Hz, %+.1f ct)", f, cents(f, 440.0));
    check(m, fabs(cents(f, 440.0)) < 25.0);
    host_midi(0xE0, 0x7F, 0x7F);                 /* the bend fully up: + BEND RANGE (2) */
    render(FS / 2u);
    f = pitch(FR(FS / 4u), FS / 4u);
    snprintf(m, sizeof m, "pitch bend up: +2 semitones (%.2f Hz, %+.1f ct)", f, cents(f, 493.883));
    check(m, fabs(cents(f, 493.883)) < 30.0);
    host_midi(0xE0, 0x00, 0x40);
    host_midi(0x80, 60, 0);                      /* another note's off */
    render(FS / 4u);
    check("note-off of another note: A4 goes on", peak(FR(FS / 8u), FS / 8u) > 2000);
    host_midi(0x90, 69, 0);                      /* note-on velocity 0 = off */
    render(FS / 2u);
    check("note-on velocity 0: off", peak(FR(FS / 4u), FS / 4u) == 0);

    prm[P_MCHAN] = 3;                            /* channel 3 only */
    host_midi(0x91, 57, 100);
    render(FS / 4u);
    check("MIDI channel 3: channel 2 is ignored", peak(buf, FS / 4u) == 0);
    host_midi(0x92, 57, 100);
    render(FS / 4u);
    check("MIDI channel 3: channel 3 plays", peak(FR(FS / 8u), FS / 8u) > 2000);
    prm[P_MCHAN] = 0;
    midi_in_overflow = 1;                        /* a broken stream: events lost */
    render(FS / 2u);
    check("MIDI ring overflow: every note released", peak(FR(FS / 4u), FS / 4u) == 0 && !midi_in_overflow);
    host_midi(0x90, 60, 100);
    render(FS / 4u);
    host_midi(0xB0, 123, 0);
    render(FS / 2u);
    check("CC 123: every note off", peak(FR(FS / 4u), FS / 4u) == 0);

    tap(B_OCTUP);                                /* the octave: F3's key plays F4 */
    fm1_in.notes = 1u;
    render(FS);
    f = pitch(FR(FS / 2u), FS / 2u);
    snprintf(m, sizeof m, "OCT+: key 0 plays F4, 349.2 Hz (%.2f Hz)", f);
    check(m, fabs(cents(f, 349.228)) < 25.0);
    tap(B_OCTDN);
    check("the octave at the press: the held key keeps F4", fabs(cents(pitch((render(FS / 2u), buf), FS / 2u), 349.228)) < 25.0);
    fm1_in.notes = 0;
    render(FS / 2u);

    {   /* eight voices; a ninth note steals the oldest; VOICES 1 */
        uint32_t k;
        for (k = 0; k < 9u; k++)
            host_midi(0x90, 60 + 2 * k, 100);
        render(FS / 4u);
        check("nine notes: eight voices sound", fl.sounding == 8u);
        check("eight voices at once: no overflow (below the clip)", peak(buf, FS / 4u) <= 32767 && peak(buf, FS / 4u) > 3000);
        quiet();
        prm[P_VOICES] = 1;
        host_midi(0x90, 60, 100);
        host_midi(0x90, 64, 100);
        render(FS / 4u);
        check("VOICES 1: one voice", fl.sounding == 1u);
        quiet();
        {   /* a sounding voice stolen: faded over 2 ms, not cut (the old note's end and the new start, joined) */
            static int32_t joined[2u * (1024u + FS / 2u)];
            host_midi(0x90, 60, 100);
            render(FS / 2u);
            memcpy(joined, FR(FS / 2u - 1024u), sizeof(int32_t) * 2u * 1024u);
            host_midi(0x90, 67, 100);
            render(FS / 2u);
            memcpy(joined + 2u * 1024u, buf, sizeof(int32_t) * FS);
            snprintf(m, sizeof m, "VOICES 1, a steal: the old note faded out, not cut (%d)", cut(joined, 1024u + FS / 2u));
            check(m, cut(joined, 1024u + FS / 2u) < 300);
            check("VOICES 1, a steal: the new note speaks", peak(FR(FS / 4u), FS / 4u) > 2000);
        }
        quiet();
        prm[P_VOICES] = 8;
    }

    fm1_in.notes = 1u;
    render(1024);
    host_midi(0x90, 64, 100);
    app_audio_stop();
    render(1024);
    check("app_audio_stop: silent at once, the notes forgotten", peak(buf, 1024) == 0);
    fm1_in.notes = 0;
    snd.stopped = 0;
    render(FS / 4u);
    host_midi(0x90, 64, 100);
    render(FS / 4u);
    check("after the stop: plays again", peak(FR(FS / 8u), FS / 8u) > 2000);
    quiet();
}

static uint32_t grains_in(uint32_t frames_n)     /* grains started while rendering this long */
{
    uint32_t g0 = rec.grains;
    render(frames_n);
    return rec.grains - g0;
}

static void record_a4(uint32_t frames_n)         /* A4 into the buffer, then silence from the flute */
{
    host_midi(0x90, 69, 100);
    render(frames_n);
    host_midi(0x80, 69, 0);
}

/* the grains (rec.c, after Beads): density, pitch, reverse, stereo, the seeds, freeze, feedback; the delay mode */
static void recorder(void)
{
    uint32_t d, i, first = 0, n;
    char m[96];
    prm[P_WET] = 100;                            /* the wet side only */
    prm[P_FDBK] = 0;
    prm[P_SMODE] = 0;
    prm[P_TIME] = 20;
    prm[P_SIZE] = 60;
    prm[P_DENS] = 50;                            /* the centre: no grains */
    quiet();
    n = grains_in(FS);
    check("DENSITY at the centre: no grains, the wet side silent", n == 0u && peak(buf, FS) == 0);

    prm[P_DENS] = 20;                            /* regular: 130.8 Hz x 2^(-3.2) = 14.1 grains a second */
    n = grains_in(2u * FS);
    snprintf(m, sizeof m, "DENSITY 20 (regular): 14.1 grains a second (%u in 2 s)", n);
    check(m, n >= 27u && n <= 29u);
    prm[P_DENS] = 80;                            /* random: 65.4 Hz x 2^(-3.2) = 7.1 a second on average */
    n = grains_in(2u * FS);
    n += grains_in(2u * FS);
    snprintf(m, sizeof m, "DENSITY 80 (random): ~7 grains a second (%u in 4 s)", n);
    check(m, n >= 14u && n <= 50u);
    prm[P_DENS] = 0;                             /* the fastest: 130 a second, long grains: never more than NG */
    prm[P_SIZE] = 90;
    render(FS / 2u);
    snprintf(m, sizeof m, "DENSITY 0, long grains: at most %u at once (%u)", NG, rec.active);
    check(m, rec.active <= NG && rec.active >= NG - 2u);
    {   /* the grain cap: a load above 85 % (audio_cpu_q8, the unit's measure, set here) lowers it to 8 and the grains
         * follow; below 70 % it comes back to NG */
        audio_cpu_q8 = 240u;                     /* 94 % */
        render(FS / 2u);
        snprintf(m, sizeof m, "the cap: at 94 %% load it falls to 8, the grains with it (cap %u, %u sounding)", rec.cap,
                 rec.active);
        check(m, rec.cap == 8u && rec.active <= 8u + 3u);
        audio_cpu_q8 = 100u;                     /* 39 % */
        render(2u * FS);
        render(2u * FS);
        snprintf(m, sizeof m, "the cap: at 39 %% it climbs back to %u (cap %u, %u sounding)", NG, rec.cap, rec.active);
        check(m, rec.cap == NG && rec.active >= NG - 4u);
        audio_cpu_q8 = 0;
    }

    quiet();                                     /* a note recorded, then the grains read it back after it ended */
    prm[P_DENS] = 20;
    prm[P_SIZE] = 60;
    prm[P_TIME] = 10;                            /* ~0.22 s behind the write head */
    record_a4(FS / 2u);
    render(FS / 4u);
    snprintf(m, sizeof m, "grains: the recorded note comes back after it ended (peak %d)", peak(buf, FS / 4u));
    check(m, peak(buf, FS / 4u) > 1000 && fl.sounding == 0u);
    host_frame();
    {   /* the strip: a mark where each grain reads (ACCENT at the top, away from the write head) */
        uint32_t x, marks = 0;
        int32_t hx = head_x();
        for (x = 0; x < 240u; x++)
            marks += host_fb[(STRIP_Y + 2u) * 240u + x] == T_ACCENT && (int32_t)x != hx;
        snprintf(m, sizeof m, "strip: the grains marked where they read (%u columns, %u grains)", marks, rec.active);
        check(m, marks > 0u && rec.active > 0u);
        host_png("build/shots/grains.png");
    }

    quiet();                                     /* PITCH +12: a frozen A4 read an octave up, one grain at a time */
    record_a4(FS);
    rec.freeze = 1;
    prm[P_DENS] = 30;                            /* regular, ~4.7 a second */
    prm[P_SIZE] = 85;                            /* ~0.8 s grains */
    prm[P_TIME] = 30;
    prm[P_SHAPE] = 0;                            /* square: a steady level inside the grain */
    prm[P_PITCH] = 36;
    render(FS);
    {
        double f = pitch(FR(FS / 2u), FS / 2u);
        snprintf(m, sizeof m, "PITCH +12: the grains an octave up (%.1f Hz, A5 880)", f);
        check(m, fabs(1200.0 * log2(f / 880.0)) < 30.0);
        prm[P_PITCH] = 24;
        render(FS);
        f = pitch(FR(FS / 2u), FS / 2u);
        snprintf(m, sizeof m, "PITCH 0: at the recorded pitch (%.1f Hz, A4 440)", f);
        check(m, fabs(1200.0 * log2(f / 440.0)) < 30.0);
    }
    prm[P_SIZE] = 20;                            /* the lower third: backwards (after the forward ones are over; dense
                                                  * enough that some sound at any moment: ~74 ms grains, 43 a second) */
    prm[P_DENS] = 10;
    render(FS);
    {
        uint32_t k, back = 0, fwd = 0;
        for (k = 0; k < NG; k++)
            if (!grain_done(&rec.g[k]))
                back += rec.g[k].speed < 0, fwd += rec.g[k].speed > 0;
        check("SIZE in its lower third: the grains play backwards", back > 0u && fwd == 0u);
    }
    prm[P_SIZE] = 60;
    prm[P_STEREO] = 0;                           /* STEREO 0: every grain in the middle; 100: spread */
    render(FS / 2u);                             /* (the grains started before are over) */
    render(FS);
    {
        uint32_t k, same = 1;
        for (k = 0; k < FS; k++)
            same &= abs(buf[2u * k] - buf[2u * k + 1u]) <= 1;
        check("STEREO 0: left = right", same);
        prm[P_STEREO] = 100;
        prm[P_DENS] = 10;
        render(FS);
        same = 0;
        for (k = 0; k < FS; k++)
            same += abs(buf[2u * k] - buf[2u * k + 1u]) > 200;
        check("STEREO 100: the grains spread across left and right", same > FS / 10u);
    }
    {
        uint32_t w0 = rec.w;
        render(FS / 4u);
        check("FREEZE with grains: nothing written, the grains go on", rec.w == w0 && rec.active > 0u &&
                                                                         peak(buf, FS / 4u) > 1000);
    }
    rec.freeze = 0;
    prm[P_SHAPE] = 50;
    prm[P_STEREO] = 50;

    quiet();                                     /* SEED KEYS: a note-on seeds; the density only while held */
    prm[P_SMODE] = 1;
    prm[P_DENS] = 50;                            /* (no density grains: only the seeds) */
    prm[P_KPITCH] = 100;
    n = rec.grains;
    host_midi(0x90, 72, 100);                    /* C5: a seeded grain an octave up (KEY PITCH 100 %) */
    render(CTL);
    {
        uint32_t k, oct = 0;
        for (k = 0; k < NG; k++)
            oct |= !grain_done(&rec.g[k]) && abs(rec.g[k].speed - 2048) < 4;
        check("SEED KEYS: a note-on seeds a grain, transposed by KEY PITCH (C5: x2)", rec.grains == n + 1u && oct);
    }
    prm[P_DENS] = 20;
    n = grains_in(FS / 2u);
    check("SEED KEYS: the density runs while the note is held", n >= 5u);
    host_midi(0x80, 72, 0);
    n = grains_in(FS / 2u);
    check("SEED KEYS: and stops when it is let go", n == 0u);
    prm[P_SMODE] = 2;                            /* CLOCK: 1/16 at 120 BPM, the density at the centre */
    prm[P_DENS] = 50;
    prm[P_SDIV] = 2;
    prm[P_TEMPO] = 120;
    n = grains_in(FS);
    snprintf(m, sizeof m, "SEED CLOCK: a grain every 1/16 at 120 BPM (%u a second)", n);
    check(m, n >= 7u && n <= 9u);
    prm[P_SMODE] = 0;
    prm[P_KPITCH] = 0;

    quiet();                                     /* FEEDBACK 100 with dense grains: rings, bounded by the limiter */
    prm[P_FDBK] = 100;
    prm[P_DENS] = 10;
    record_a4(FS / 2u);
    render(2u * FS);
    {
        uint32_t k, finite = 1;
        for (k = 0; k < 4u * FS; k++)
            finite &= abs(buf[k]) <= 32767;
        check("FEEDBACK 100: it rings, bounded (no clip, no NaN)", peak(buf, 2u * FS) < 32767 && finite &&
                                                                     peak(FR(FS), FS) > 500);
        /* the input limiter, driven hard (INPUT 100, a loud chord, dense long grains): the buffer holds the
         * ringing, hardly clipped (measured: 33 samples of 98 400; without the limiter 92 016) */
        prm[P_INPUT] = 100;
        prm[P_DENS] = 0;
        prm[P_SIZE] = 90;
        host_midi(0x90, 60, 127);
        host_midi(0x90, 64, 127);
        host_midi(0x90, 67, 127);
        host_midi(0x90, 72, 127);
        render(2u * FS);
        render(FS);
        for (k = 0, finite = 0; k < REC_N; k++)
            finite += rec_peek(k) >= 32700 || rec_peek(k) <= -32700;
        snprintf(m, sizeof m, "FEEDBACK 100 driven hard: the input limiter keeps the buffer from clipping (%u)", finite);
        check(m, finite < REC_N / 100u);
        prm[P_INPUT] = PRM[P_INPUT].def;
        prm[P_SIZE] = 60;
    }
    prm[P_FDBK] = 0;

    /* the delay mode: SIZE fully clockwise, entered over 1.5 s (Beads' transition) */
    quiet();
    prm[P_SIZE] = 100;
    prm[P_TIME] = 20;
    d = REC_MIN_D + 20u * (REC_N - 2u * REC_MIN_D) / 100u;   /* 19 680 samples */
    render(2u * FS);
    check("SIZE fully clockwise: the delay mode, no grains", rec.delay_mode && rec.active == 0u);
    goto_page(PG_GRAINS);
    host_frame();
    {
        uint32_t lp = ink_rows(LOAD_Y, LOAD_Y + 17u);
        char t[16];
        str_cpy(t, rec.delay_mode ? "LOOP" : "?", sizeof t);
        check("the load row says LOOP in the delay mode (not DLY: the DELAY effect)", lp > 5u && !strcmp(t, "LOOP"));
    }
    record_a4(4096);
    render(FS);
    for (i = 0; i < FS; i++)
        if (abs(buf[2u * i]) > 200) {
            first = i;
            break;
        }
    snprintf(m, sizeof m, "delay: the note comes back TIME later (%u, expected ~%u)", first + 4096u, d);
    check(m, first + 4096u >= d && first + 4096u < d + 2000u);
    check("delay: nothing dry before it", peak(buf, first ? first - 1u : 1u) <= 200);
    render(FS);
    check("delay, FEEDBACK 0: one echo, then silence", peak(FR(FS / 2u), FS / 2u) == 0);
    prm[P_FDBK] = 60;
    quiet();
    record_a4(4096);
    render(2u * d + 4096u);
    check("delay, FEEDBACK 60: a second repeat at 2 x TIME", peak(FR(2u * d - 4096u), 4096) > 300);
    prm[P_FDBK] = 0;
    quiet();
    record_a4(FS / 2u);
    rec.freeze = 1;
    render(FS);
    check("delay, FREEZE: the loop of TIME's length goes on after the release", peak(FR(FS / 2u), FS / 2u) > 2000 &&
                                                                                 rec.win_pub == d);
    host_frame();
    check("strip: the frozen loop's window on SURF", count_colour(STRIP_Y, STRIP_Y + STRIP_BIG, T_SURF) > 100u);
    host_png("build/shots/delay_frozen.png");
    rec.freeze = 0;
    prm[P_SIZE] = 60;
    render(2u * FS);
    check("SIZE back: the grains again", !rec.delay_mode);
    quiet();

    prm[P_WET] = 50;                             /* DRY/WET: Beads' curves (0: the dry at 0.75; 100: the wet) */
    prm[P_DENS] = 50;
    host_midi(0x90, 69, 100);
    render(FS / 4u);
    {
        int32_t mid = peak(FR(FS / 8u), FS / 8u), full;
        quiet();
        prm[P_WET] = 0;
        host_midi(0x90, 69, 100);
        render(FS / 4u);
        full = peak(FR(FS / 8u), FS / 8u);
        snprintf(m, sizeof m, "DRY/WET 50 (no grains): the dry at (1 - 0.25) x 0.75 / 0.75 = 0.75 (%.3f)",
                 full ? (double)mid / full : 0.0);
        check(m, full > 0 && fabs((double)mid / full - 0.75) < 0.05);
    }
    prm[P_DENS] = PRM[P_DENS].def;
    prm[P_SIZE] = PRM[P_SIZE].def;
    quiet();
}

/* the grain chord (CHORD page): the keys set the intervals; PITCH RND picks from them */
static void chord(void)
{
    uint32_t k, pkt, sent = 0, seen[3] = {0, 0, 0}, other = 0, root = 0, n;
    char m[96];
    quiet();
    goto_page(PG_SEED);
    host_clipped = 0;                            /* (the lint counts from here: this page's own) */
    tap(B_SCL);
    check("SCL on SEED: the CHORD page", ui.page == PG_CHORD);
    while (host_midi_out(&pkt))
        ;
    fm1_in.notes = 1u << 7 | 1u << 11 | 1u << 14;   /* C4 E4 G4 */
    host_frame();
    render(FS / 2u);
    host_frame();
    while (host_midi_out(&pkt))
        sent |= ((pkt >> 8) & 0xF0u) == 0x90u;
    check("CHORD page: C4 E4 G4 held set the chord 0 +4 +7, and turn it on",
          prm[P_CHORD] == 1u && chord_has(0) && chord_has(4) && chord_has(7) && !chord_has(2) && !chord_has(12));
    check("CHORD page: the keys play no flute and send no notes", fl.sounding == 0u && peak(buf, FS / 2u) == 0 && !sent);
    check("CHORD page: the chord's keys lit", host_led[14 + 7] && host_led[14 + 11] && host_led[14 + 14] && !host_led[14 + 9]);
    host_png("build/shots/chord.png");
    snprintf(m, sizeof m, "CHORD page: drawn, nothing cut (%u, %s)", host_clipped, host_clip_what ? host_clip_what : "-");
    check(m, host_clipped == 0u && strstr(ui.msg, "0 +4 +7") != 0);
    fm1_in.notes = 0;
    host_frame();
    fm1_in.notes = 1u << 7 | 1u << 12;           /* a new chord after every key was up: C4 F4 replaces it */
    host_frame();
    check("a new chord (keys up between) replaces the old: 0 +5", chord_has(0) && chord_has(5) && !chord_has(4));
    fm1_in.notes |= 1u << 16;                    /* A4 added while held: joins */
    host_frame();
    check("a key added while the chord is held joins it: 0 +5 +9", chord_has(9) && chord_has(5));
    fm1_in.notes = 0;
    host_frame();
    host_turn(EN_K2, 2);                         /* the chord up two semitones: 0 +5 +9 -> +2 +7 +11 */
    host_frame();
    check("KNOB 2: the chord itself up 2 semitones (+2 +7 +11)",
          chord_has(2) && chord_has(7) && chord_has(11) && !chord_has(0) && !chord_has(9) && strstr(ui.msg, "+2 +7 +11"));
    host_turn(EN_K2, 20);                        /* +11 + 13 = +24 is the top: 13 of the 20 steps go */
    host_frame();
    check("KNOB 2: up to +24 and no further (the chord kept in range)", chord_has(24) && chord_has(15) && chord_has(20) &&
                                                                         !chord_has(2));
    host_turn(EN_K2, 1);
    host_frame();
    check("KNOB 2 beyond +24: refused, said", chord_has(24) && strstr(ui.msg, "LIMIT") != 0);
    host_turn(EN_K2, -15);                       /* back: +24 - 15 = +9: 0 +5 +9 again */
    host_frame();
    check("KNOB 2 down again: 0 +5 +9", chord_has(0) && chord_has(5) && chord_has(9) && !chord_has(24));
    {   /* OCT+ on the CHORD page: the keys an octave up for entering (C4's key = +12); the flute's octave untouched */
        uint8_t oct = prm[P_OCT];
        tap(B_OCTUP);
        fm1_in.notes = 1u << 7;
        host_frame();
        check("OCT+ on the CHORD page: the keys an octave up (C4's key = +12), the flute's octave kept",
              chord_has(12) && !chord_has(0) && ui.cgrid == 1 && prm[P_OCT] == oct);
        fm1_in.notes = 0;
        host_frame();
        tap(B_OCTDN);
        check("OCT- on the CHORD page: back", ui.cgrid == 0 && prm[P_OCT] == oct);
    }
    host_turn(EN_K3, 1);
    host_frame();
    check("KNOB 3: the chord cleared", !chord_has(0) && !chord_has(5));
    fm1_in.notes = 1u << 7 | 1u << 11 | 1u << 14;
    host_frame();
    fm1_in.notes = 0;
    host_frame();

    /* the grains on the chord: a frozen A4, PITCH RND 100 %: every grain on 0, +4 or +7, all three heard */
    tap(B_HOME);                                 /* (leaving the page: the keys play again) */
    record_a4(FS / 2u);
    rec.freeze = 1;
    prm[P_WET] = 100;
    prm[P_DENS] = 10;
    prm[P_SIZE] = 60;
    prm[P_PRND] = 100;
    for (n = 0; n < 40u; n++) {
        render(FS / 20u);
        for (k = 0; k < NG; k++)
            if (!grain_done(&rec.g[k])) {
                int32_t sp = rec.g[k].speed;
                if (abs(sp - 1024) <= 2)
                    seen[0]++;
                else if (abs(sp - 1290) <= 2)    /* 2^(4/12) x 1024 */
                    seen[1]++;
                else if (abs(sp - 1534) <= 2)    /* 2^(7/12) x 1024 */
                    seen[2]++;
                else
                    other++;
            }
    }
    snprintf(m, sizeof m, "PITCH RND 100 %% on the chord: every grain on 0 / +4 / +7 (%u %u %u, other %u)", seen[0],
             seen[1], seen[2], other);
    check(m, seen[0] && seen[1] && seen[2] && !other);
    {   /* KNOB 2 on the CHORD page: the chord an octave up, and the grains with it (x 2: 2048 / 2580 / 3069) */
        uint32_t up = 0, off = 0;
        ui.page = PG_CHORD;
        host_turn(EN_K2, 12);                    /* (twelve semitones: an octave) */
        host_frame();
        ui.page = PG_GRAINS;
        host_frame();
        render(FS);                              /* (the grains started before are over) */
        for (n = 0; n < 20u; n++) {
            render(FS / 20u);
            for (k = 0; k < NG; k++)
                if (!grain_done(&rec.g[k])) {
                    int32_t sp = rec.g[k].speed;
                    if (abs(sp - 2048) <= 3 || abs(sp - 2580) <= 3 || abs(sp - 3069) <= 3)
                        up++;
                    else
                        off++;
                }
        }
        snprintf(m, sizeof m, "KNOB 2 up 12 semitones: the grains on +12 / +16 / +19 (%u, other %u)", up, off);
        check(m, up > 0u && off == 0u);
        ui.page = PG_CHORD;
        host_turn(EN_K2, -12);
        host_frame();
        ui.page = PG_GRAINS;
        host_frame();
    }
    prm[P_PRND] = 0;
    render(FS);
    for (k = 0; k < NG; k++)
        if (!grain_done(&rec.g[k]))
            root += abs(rec.g[k].speed - 1024) > 2;
    check("PITCH RND 0 on the chord: every grain at the root", root == 0u);
    prm[P_CHORD] = 0;                            /* off: PITCH RND detunes freely again */
    prm[P_PRND] = 100;
    render(FS);
    for (k = 0, other = 0; k < NG; k++)
        if (!grain_done(&rec.g[k])) {
            int32_t sp = rec.g[k].speed;
            other += abs(sp - 1024) > 2 && abs(sp - 1290) > 2 && abs(sp - 1534) > 2;
        }
    check("CHORD off: PITCH RND detunes freely again", other > 0u);
    rec.freeze = 0;
    prm[P_PRND] = 0;
    prm[P_CHORD] = 1;
    {   /* stored with the preset: saved into U02, a power cycle, back */
        tap(B_SAVE);
        host_turn(EN_PRESET, 1);
        host_frame();
        tap(B_SAVE);
        power_cycle();
        check("the chord is kept with its preset (U02: on, 0 +4 +7)", dat.cur == NFACT + 1u && prm[P_CHORD] == 1u &&
                                                                      chord_has(0) && chord_has(4) && chord_has(7));
        host_nor_erase();
        power_cycle();
        check("a fresh unit: no chord", prm[P_CHORD] == 0u && !chord_has(0));
    }
    quiet();
}

/* the quality modes (ALGORITHM): storage, rate, the buffer cleared; the grains at the right pitch in each; MID's top
 * softened; mu-law's round trip; TAPE's wow */
static double pitch_spread(uint32_t windows)     /* max - min of the pitch over windows of 0.1 s (cents) */
{
    uint32_t k;
    double lo = 1e9, hi = 0;
    for (k = 0; k < windows; k++) {
        double f;
        render(FS / 10u);
        f = pitch(buf, FS / 10u);
        if (f > 0) {
            lo = f < lo ? f : lo;
            hi = f > hi ? f : hi;
        }
    }
    return hi > 0 ? 1200.0 * log2(hi / lo) : 0.0;
}

static void quality(void)
{
    static const char *const NAME[4] = {"HI", "MID", "LO-FI", "TAPE"};
    static const uint32_t LEN[4] = {98400u, 98400u, 196800u, 196800u};
    uint32_t q, k;
    char m[120];
    sound_defaults();                            /* (the plain sound: no vibrato, no effect from the preset) */
    for (q = 0; q < 4u; q++) {                   /* each mode: its storage, the grains at the recorded pitch */
        double f;
        quiet();
        prm[P_QUAL] = (uint8_t)q;
        render(CTL);
        snprintf(m, sizeof m, "%s: %u entries at %.0f Hz, the buffer silent", NAME[q], rec.n, rec.fs);
        check(m, rec.mode == q && rec.n == LEN[q] && rec.fs == (q ? 22050.0f : 44100.0f) && rec_peek(1000) == 0 &&
                 rec_peek(rec.n - 1u) == 0);
        record_a4(FS);                           /* (1 s: TIME 10 % reads 447 ms back at MID, past the flute's attack,
                                                  * which can start in the upper register for a moment) */
        rec.freeze = 1;
        prm[P_WET] = 100;
        prm[P_DENS] = 30;
        prm[P_SIZE] = 85;
        prm[P_TIME] = 10;
        prm[P_SHAPE] = 0;
        prm[P_PITCH] = 24;
        render(FS);
        f = pitch(FR(FS / 2u), FS / 2u);
        snprintf(m, sizeof m, "%s: the grains read A4 back at 440 Hz (%.1f)", NAME[q], f);
        check(m, fabs(1200.0 * log2(f / 440.0)) < (q == 3u ? 40.0 : 15.0));
        host_frame();
        {   /* TIME 10 %: 223 ms at HI, 447 at MID, 893 at LO-FI and TAPE (the cell redrawn with the mode) */
            static const char *const T10[4] = {"223 MS", "447 MS", "893 MS", "893 MS"};
            char t[24];
            goto_page(PG_GRAINS);
            host_frame();
            prm_text(t, P_TIME);
            snprintf(m, sizeof m, "%s: TIME at 10 %% is %s (%s), drawn", NAME[q], T10[q], t);
            check(m, !strcmp(t, T10[q]) && ui.sig[2] == sig_param_k(0));
        }
        if (q == 2u)
            host_png("build/shots/quality_lofi.png");
        rec.freeze = 0;
        prm[P_SHAPE] = 50;
    }
    {   /* MID's top softened: a 15 kHz tone through the delay, MID against HI */
        static float tone[CTL], wl[CTL], wr[CTL];
        double out[2] = {0, 0};
        for (q = 0; q < 2u; q++) {
            quiet();
            prm[P_QUAL] = (uint8_t)q;
            prm[P_SIZE] = 100;
            prm[P_TIME] = 0;
            prm[P_INPUT] = 70;
            prm[P_FDBK] = 0;
            render(2u * FS);                     /* (into the delay mode) */
            for (k = 0; k < 2000u; k++) {
                uint32_t i;
                for (i = 0; i < CTL; i++)
                    tone[i] = 0.5f * (float)sin(2.0 * M_PI * 15000.0 * (k * CTL + i) / FS);
                rec_block(tone, wl, wr, CTL, 0);
                if (k > 1000u)
                    for (i = 0; i < CTL; i++)
                        out[q] = fabs(wl[i]) > out[q] ? fabs(wl[i]) : out[q];
            }
        }
        snprintf(m, sizeof m, "MID: 15 kHz softened (%.1f dB under HI's)", 20.0 * log10(out[1] / out[0] + 1e-9));
        check(m, out[0] > 0.3 && out[1] < out[0] * 0.1);
        prm[P_SIZE] = 60;
    }
    {   /* mu-law: the round trip within its step (~3 % of the value, a few units near 0) */
        int32_t v, worst = 0;
        for (v = -32000; v <= 32000; v += 7) {
            int32_t e = abs(mu_dec(mu_enc(v)) - v), lim = abs(v) / 30 + 4;
            worst = e > lim ? (e > worst ? e : worst) : worst;
        }
        check("mu-law: the round trip within its step everywhere", worst == 0);
    }
    {   /* TAPE's wow: a frozen A4 through the delay wanders in pitch; LO-FI's does not */
        double sp[2];
        for (q = 2u; q < 4u; q++) {
            quiet();
            prm[P_QUAL] = (uint8_t)q;
            prm[P_SIZE] = 100;
            prm[P_TIME] = 20;                    /* a loop of ~1.8 s (20 % of 8.9 s): the windows inside it */
            prm[P_VDEPTH] = 0;                   /* (a steady A4: the flute's own vibrato and noise off) */
            prm[P_NOISE] = 0;
            render(2u * FS);
            record_a4(2u * FS);                  /* (the test's buffer holds 2 s) */
            rec.freeze = 1;
            render(FS / 10u);
            sp[q - 2u] = pitch_spread(15);
            rec.freeze = 0;
        }
        snprintf(m, sizeof m, "TAPE: the pitch wanders (wow: %.1f cents over 1.5 s; LO-FI %.1f)", sp[1], sp[0]);
        check(m, sp[1] > 4.0 && sp[0] < 2.0);
    }
    prm[P_QUAL] = 0;
    prm[P_SIZE] = PRM[P_SIZE].def;
    prm[P_TIME] = PRM[P_TIME].def;
    prm[P_DENS] = PRM[P_DENS].def;
    prm[P_VDEPTH] = PRM[P_VDEPTH].def;
    prm[P_NOISE] = PRM[P_NOISE].def;
    quiet();
}

/* timing (milestone 5): hold, the arpeggiator, the transport, MIDI clock in and out */
static uint32_t voices_gated(void)
{
    uint32_t k, n = 0;
    for (k = 0; k < NV; k++)
        n += fl_gate(&fl.v[k]) && !fl.v[k].next;
    return n;
}

static uint32_t count_out(uint32_t status)       /* messages of a status MIDI out sent (drains the queue) */
{
    uint32_t pkt, n = 0;
    while (host_midi_out(&pkt))
        n += ((pkt >> 8) & 0xFFu) == status;
    return n;
}

static uint32_t arp_steps(uint32_t blocks, int32_t *notes, uint32_t max, uint32_t *first, uint32_t *last, uint32_t *maxv)
{
    uint32_t i, steps = 0;
    int32_t prev = -1;
    for (i = 0; i < blocks; i++) {
        host_render(buf, CTL);
        if (arp.note_pub >= 0 && arp.note_pub != prev) {
            if (steps < max)
                notes[steps] = arp.note_pub;
            if (!steps && first)
                *first = i;
            if (last)
                *last = i;
            steps++;
        }
        prev = arp.note_pub;
        if (maxv)
            *maxv = voices_gated() > *maxv ? voices_gated() : *maxv;
    }
    return steps;
}

static void timing(void)
{
    uint32_t i, steps, first = 0, last = 0, maxv = 0, pkt, ons;
    int32_t notes[12] = {0};
    char m[120];
    host_nor_erase();
    power_cycle();
    prm[P_WET] = 0;
    goto_page(PG_GRAINS);
    tap(B_SEQ);                                  /* hold */
    check("SEQ: hold on, its LED lit", arp.hold && host_led[panel.btn[B_SEQ]]);
    fm1_in.notes = 1u | 1u << 4;
    render(4096);
    fm1_in.notes = 0;
    render(FS / 2u);
    check("hold: the keys let go, the chord still gated", voices_gated() == 2u);
    fm1_in.notes = 1u << 7;                      /* a new chord after every key was up: replaces */
    render(4096);
    fm1_in.notes = 0;
    render(4096);
    {
        uint32_t k, c4 = 0;
        for (k = 0; k < NV; k++)
            c4 |= fl_gate(&fl.v[k]) && fl.v[k].note == 60u;
        check("hold: a new chord replaces the held one (C4 alone)", voices_gated() == 1u && c4);
    }
    tap(B_SEQ);
    render(FS);
    check("SEQ again: hold off, the notes released", !arp.hold && voices_gated() == 0u);
    host_midi(0xB0, 64, 127);                    /* the sustain pedal */
    fm1_in.notes = 1u;
    render(4096);
    fm1_in.notes = 0;
    render(FS / 4u);
    check("CC 64 down: the note let go keeps sounding", voices_gated() == 1u);
    host_midi(0xB0, 64, 0);
    render(FS / 2u);
    check("CC 64 up: released", voices_gated() == 0u);

    prm[P_TEMPO] = 120;                          /* 1/16 at 120 BPM: 5512.5 samples a step */
    prm[P_ARPRATE] = 3;
    prm[P_ARPMODE] = 0;
    prm[P_ARPOCT] = 0;
    tap(B_ARP);
    check("ARP tapped: the arp on, its LED lit", arp.on && host_led[panel.btn[B_ARP]]);
    while (host_midi_out(&pkt))
        ;
    fm1_in.notes = 1u | 1u << 4 | 1u << 7;       /* F3, A3, C4 */
    steps = arp_steps(2u * FS / CTL, notes, 12, &first, &last, &maxv);
    check("arp: one note at a time", maxv == 1u);
    check("arp UP: F3, A3, C4, F3 ...", steps >= 4u && notes[0] == 53 && notes[1] == 57 && notes[2] == 60 && notes[3] == 53);
    {
        double per = steps > 1u ? (double)(last - first) * CTL / (steps - 1u) : 0;
        snprintf(m, sizeof m, "arp at 120 BPM, 1/16: a step every ~5512 samples (%.1f, +-1 block)", per);
        check(m, fabs(per - 5512.5) < CTL);
    }
    ons = count_out(0x90);
    snprintf(m, sizeof m, "arp: its notes out over USB-MIDI (%u note-ons for %u steps)", ons, steps);
    check(m, ons >= steps - 1u && ons <= steps + 1u);
    prm[P_ARPMODE] = 1;                          /* DOWN */
    fm1_in.notes = 0;
    render(8192);
    fm1_in.notes = 1u | 1u << 4 | 1u << 7;
    steps = arp_steps(FS / CTL, notes, 12, 0, 0, 0);
    check("arp DOWN: C4, A3, F3", steps >= 3u && notes[0] == 60 && notes[1] == 57 && notes[2] == 53);
    prm[P_ARPMODE] = 0;                          /* UP over 2 octaves: F3 A3 C4 F4 A4 C5 */
    prm[P_ARPOCT] = 1;
    fm1_in.notes = 0;
    render(8192);
    fm1_in.notes = 1u | 1u << 4 | 1u << 7;
    steps = arp_steps(FS / CTL + FS / CTL / 2u, notes, 12, 0, 0, 0);
    check("arp OCTAVES 2: F3 A3 C4 F4 A4 C5", steps >= 6u && notes[3] == 65 && notes[4] == 69 && notes[5] == 72);
    prm[P_ARPOCT] = 0;
    fm1_in.notes = 0;
    tap(B_ARP);
    render(FS);
    check("ARP again: off, nothing gated", !arp.on && voices_gated() == 0u);

    /* the transport: PLAY, MIDI Start, clock (24 a quarter: 48 a second at 120 BPM), Stop */
    while (host_midi_out(&pkt))
        ;
    tap(B_PLAY);
    render(FS);
    {
        uint32_t starts = 0, ticks = 0;
        while (host_midi_out(&pkt)) {
            starts += ((pkt >> 8) & 0xFFu) == 0xFAu;
            ticks += ((pkt >> 8) & 0xFFu) == 0xF8u;
        }
        snprintf(m, sizeof m, "PLAY: MIDI Start, then 48 clocks a second at 120 BPM (%u, %u)", starts, ticks);
        check(m, starts == 1u && ticks >= 47u && ticks <= 49u);
    }
    host_frame();
    check("PLAY: its LED lit while it runs", host_led[panel.btn[B_PLAY]] && arp.run_pub);
    tap(B_PLAY);
    render(CTL);
    check("PLAY again: MIDI Stop", count_out(0xFC) == 1u && !arp.run);
    {   /* the GLOBAL page's profile at its widest (every part at 99 %): drawn, nothing cut */
        uint32_t k;
        for (k = 0; k < NPROF; k++)
            snd.prof_q8[k] = 254u;
        goto_page(PG_GLO);
        host_clipped = 0;
        frames(200);
        host_png("build/shots/global_profile.png");
        snprintf(m, sizeof m, "GLOBAL: the profile in the footer at its widest, nothing cut (%u)", host_clipped);
        check(m, host_clipped == 0u && ink_rows(FOOT_Y, 240u) > 5u);
        for (k = 0; k < NPROF; k++)
            snd.prof_q8[k] = 0;
        goto_page(PG_GRAINS);
    }
    prm[P_CLKOUT] = 0;
    tap(B_PLAY);
    render(FS / 4u);
    check("CLOCK OUT off: the transport runs, nothing sent", arp.run && count_out(0xF8) == 0u);
    tap(B_PLAY);
    render(CTL);
    prm[P_CLKOUT] = 1;
    while (host_midi_out(&pkt))
        ;
    {   /* a start puts the vibrato's cycle at its top */
        fm1_in.notes = 1u;
        render(4096);
        tap(B_PLAY);
        render(CTL);
        check("PLAY (a start): the vibrato's cycle from its top", fl.vib_ph < 0.01f);
        tap(B_PLAY);
        fm1_in.notes = 0;
        render(FS / 2u);
    }

    /* the clock's source */
    prm[P_CLKSRC] = 0;                           /* INTERNAL */
    for (i = 0; i < 4u; i++) {
        host_midi(0xF8, 0, 0);
        render(512);
    }
    check("CLOCK INTERNAL: an incoming clock ignored", !arp.ext);
    prm[P_CLKSRC] = 2;                           /* AUTO */
    for (i = 0; i < 4u; i++) {
        host_midi(0xF8, 0, 0);
        render(512);
    }
    check("CLOCK AUTO: an incoming clock followed", arp.ext);
    render(FS);
    check("CLOCK AUTO: let go 0.5 s after it stops", !arp.ext);
    prm[P_CLKSRC] = 1;                           /* EXTERNAL: the arp steps on the incoming ticks only */
    tap(B_ARP);
    fm1_in.notes = 1u | 1u << 4 | 1u << 7;
    render(FS / 2u);
    check("CLOCK EXTERNAL, no clock: the arp waits", arp.note_pub < 0);
    host_midi(0xFA, 0, 0);                       /* Start, then 24 ticks (6 a 1/16): 4 steps */
    steps = 0;
    {
        int32_t prev = -1;
        for (i = 0; i < 24u; i++) {
            uint32_t b;
            host_midi(0xF8, 0, 0);
            for (b = 0; b < 16u; b++) {
                host_render(buf, CTL);
                if (arp.note_pub >= 0 && arp.note_pub != prev)
                    notes[steps < 12u ? steps : 11u] = arp.note_pub, steps++;
                prev = arp.note_pub;
            }
        }
    }
    snprintf(m, sizeof m, "CLOCK EXTERNAL: 24 ticks of MIDI clock step the 1/16 arp 4 times (%u: %d %d %d %d)", steps,
             notes[0], notes[1], notes[2], notes[3]);
    check(m, steps == 4u && notes[0] == 53 && notes[1] == 57 && notes[2] == 60 && notes[3] == 53);
    host_midi(0xFC, 0, 0);                       /* Stop: the arp halts */
    render(FS / 4u);
    check("CLOCK EXTERNAL: MIDI Stop halts the arp", arp.note_pub < 0);
    fm1_in.notes = 0;
    tap(B_ARP);
    prm[P_CLKSRC] = 2;
    render(FS);
    quiet();
}

/* the PHASER and the DELAY in the chain (fx.c fx_tail; the phaser's own sound: tests/phaser_test.c) */
static float ef_l[4u * FS], ef_r[4u * FS];

static void ef_run(uint32_t frames_n)            /* fx_tail over ef_l / ef_r, a block at a time */
{
    uint32_t i;
    for (i = 0; i + CTL <= frames_n; i += CTL)
        fx_tail(&ef_l[i], &ef_r[i], CTL);
}

static uint32_t ef_peak_at(const float *x, uint32_t from, uint32_t to, float *pk)   /* where the largest |x| is */
{
    uint32_t i, at = from;
    float m = 0;
    for (i = from; i < to; i++)
        if (fabsf(x[i]) > m)
            m = fabsf(x[i]), at = i;
    if (pk)
        *pk = m;
    return at;
}

static void ef_clear(void)                       /* the delay's lines and filters silent (as at boot), the controls */
{
    memset(dly_buf, 0, sizeof dly_buf);
    memset(&dly, 0, sizeof dly);
    memset(ef_l, 0, sizeof ef_l);
    memset(ef_r, 0, sizeof ef_r);
    prm[P_PMODE] = 0;
    prm[P_ESYNC] = 0;
    prm[P_EMODE] = 0;
    prm[P_ETONE] = 100;
    prm[P_EFB] = 0;
    prm[P_EMIX] = 100;
}

static void effects(void)
{
    uint32_t at, d;
    float p1, p2, p3;
    char m[120];
    ef_clear();                                  /* TIME 50 %: 10 ms x 75^0.5 = 86.6 ms = 3820 samples */
    prm[P_ETIME] = 50;
    ef_l[100] = ef_r[100] = 0.8f;                /* an impulse */
    ef_run(FS / 2u);
    d = (dly_ms_x10(50) * 441u + 50u) / 100u * 1u;   /* (ms x 10 -> samples at 44.1 kHz) */
    at = ef_peak_at(ef_l, 400, FS / 2u, &p1);
    snprintf(m, sizeof m, "DELAY 86.6 ms: the echo where TIME says (%u samples after, expected ~%u)", at - 100u, d);
    check(m, at - 100u + 12u >= d && at - 100u <= d + 12u && p1 > 0.05f);   /* (an impulse through the 9 kHz filters: ~0.14) */
    ef_clear();                                  /* FEEDBACK 50 %: a second echo at 2 x TIME, half as loud */
    prm[P_ETIME] = 50;
    prm[P_EFB] = 50;
    ef_l[100] = ef_r[100] = 0.8f;
    ef_run(FS / 2u);
    ef_peak_at(ef_l, 400, 100u + d + d / 2u, &p1);
    ef_peak_at(ef_l, 100u + d + d / 2u, 100u + 2u * d + d / 2u, &p2);
    snprintf(m, sizeof m, "DELAY FEEDBACK 50 %%: the second echo at half the first (%.2f)", p2 / p1);
    check(m, fabsf(p2 / p1 - 0.5f) < 0.08f);
    ef_clear();                                  /* PING-PONG: the echoes alternate sides, starting left */
    prm[P_ETIME] = 50;
    prm[P_EFB] = 80;
    prm[P_EMODE] = 1;
    ef_l[100] = 0.8f;
    ef_run(FS / 2u);
    {
        float l1, r1, l2, r2;
        ef_peak_at(ef_l, 100u + d / 2u, 100u + d + d / 2u, &l1);
        ef_peak_at(ef_r, 100u + d / 2u, 100u + d + d / 2u, &r1);
        ef_peak_at(ef_l, 100u + d + d / 2u, 100u + 2u * d + d / 2u, &l2);
        ef_peak_at(ef_r, 100u + d + d / 2u, 100u + 2u * d + d / 2u, &r2);
        snprintf(m, sizeof m, "DELAY PING-PONG: left, then right (%.2f %.2f | %.2f %.2f)", l1, r1, l2, r2);
        check(m, l1 > 0.1f && r1 < 0.01f && r2 > 0.1f && l2 < 0.01f);
    }
    ef_clear();                                  /* STEREO: a left impulse echoes on the left only */
    prm[P_ETIME] = 50;
    prm[P_EFB] = 80;
    ef_l[100] = 0.8f;
    ef_run(FS / 2u);
    ef_peak_at(ef_r, 400, FS / 2u, &p3);
    check("DELAY STEREO: each side its own (a left impulse, nothing right)", p3 < 0.001f);
    {   /* TONE: 0 % darkens the repeats: a burst of 5 kHz, its fourth echo much quieter than at 100 % */
        float lvl[2];
        uint32_t t, i;
        for (t = 0; t < 2u; t++) {
            ef_clear();
            prm[P_ETIME] = 50;
            prm[P_EFB] = 90;
            prm[P_ETONE] = t ? 0 : 100;
            for (i = 100; i < 300u; i++)
                ef_l[i] = ef_r[i] = 0.5f * sinf(2.0f * 3.14159265f * 5000.0f * (float)i / FS);
            ef_run(5u * d + 1000u);
            ef_peak_at(ef_l, 100u + 4u * d - d / 2u, 100u + 4u * d + d / 2u, &lvl[t]);
        }
        snprintf(m, sizeof m, "DELAY TONE 0 %%: 5 kHz repeats darker than at 100 %% (%.1f dB)", 20.0 * log10(lvl[1] / lvl[0] + 1e-9));
        check(m, lvl[1] < 0.3f * lvl[0]);
    }
    ef_clear();                                  /* SYNC 1/8 at 120 BPM: 250 ms = 11025 samples */
    prm[P_ESYNC] = 6;
    prm[P_TEMPO] = 120;
    ef_l[100] = ef_r[100] = 0.8f;
    ef_run(FS / 2u);
    at = ef_peak_at(ef_l, 400, FS / 2u, 0);
    snprintf(m, sizeof m, "DELAY SYNC 1/8 at 120 BPM: 250 ms (%u samples, expected ~11025)", at - 100u);
    check(m, at - 100u + 12u >= 11025u && at - 100u <= 11025u + 12u);
    ef_clear();                                  /* a tail ends in exact silence (int16 lines: stores truncate) */
    prm[P_ETIME] = 20;
    prm[P_EFB] = 60;
    ef_l[100] = ef_r[100] = 0.8f;
    ef_run(4u * FS);
    {
        uint32_t i, nz = 0;
        for (i = 3u * FS; i < 4u * FS; i++)
            nz += ef_l[i] != 0.0f || ef_r[i] != 0.0f;
        check("DELAY: a tail ends in exact silence", nz == 0u);
    }
    {   /* the chain: the phaser before the delay (an echo of a phased signal), its makeup level */
        double on = 0, off = 0;
        uint32_t i, t;
        for (t = 0; t < 2u; t++) {
            ef_clear();
            prm[P_EMIX] = 0;
            prm[P_PMODE] = (uint8_t)t;
            prm[P_PDEPTH] = 100;
            prm[P_PRATE] = 10;
            prm[P_PFB] = 0;
            prm[P_PDIFF] = 50;
            for (i = 0; i < 2u * FS; i++)
                ef_l[i] = ef_r[i] = 0.3f * sinf(2.0f * 3.14159265f * 220.0f * (float)i / FS) +
                                    0.1f * sinf(2.0f * 3.14159265f * 1650.0f * (float)i / FS);
            ef_run(2u * FS);
            for (i = FS; i < 2u * FS; i++) {
                if (t)
                    on += (double)ef_l[i] * ef_l[i];
                else
                    off += (double)ef_l[i] * ef_l[i];
            }
        }
        snprintf(m, sizeof m, "PHASER ON: about the level it had off (%+.1f dB, x %.1f make-up)",
                 10.0 * log10(on / off), (double)PH_MAKEUP);
        check(m, fabs(10.0 * log10(on / off)) < 4.0);
    }
    ef_clear();
    prm[P_EMIX] = PRM[P_EMIX].def;
    prm[P_ETONE] = PRM[P_ETONE].def;
    prm[P_EFB] = PRM[P_EFB].def;
    prm[P_ETIME] = PRM[P_ETIME].def;
    prm[P_PMODE] = 0;
    memset(&ph, 0, sizeof ph);
}

/* ------------------------------------------------------------ the screen reader (fm1-reader) --- */
static void sr_hello(void)
{
    static const uint8_t HELLO[5] = {0x7D, 0x53, 0x52, 1, 1};   /* (between F0 and F7) */
    host_sysex_in(HELLO, sizeof HELLO);
}

/* the SAYs sent since the last call, joined with " | " into out; the flags of the last one */
static uint32_t sr_heard(char *out, uint32_t max, uint32_t *flags)
{
    static uint32_t pos;
    uint32_t i = pos, n = 0, says = 0;
    out[0] = 0;
    if (pos > host_sx_out_len)
        pos = i = 0;
    while (i + 6u < host_sx_out_len) {
        if (host_sx_out[i] == 0xF0 && host_sx_out[i + 1u] == 0x7D && host_sx_out[i + 4u] == 16u) {
            uint32_t j = i + 6u;
            if (flags)
                *flags = host_sx_out[i + 5u];
            if (says++ && n + 3u < max)
                out[n++] = ' ', out[n++] = '|', out[n++] = ' ';
            while (j < host_sx_out_len && host_sx_out[j] != 0xF7 && n + 1u < max)
                out[n++] = (char)host_sx_out[j++];
            out[n] = 0;
            i = j;
        }
        i++;
    }
    pos = host_sx_out_len;
    return says;
}

static void reader(void)
{
    char said[2048];
    uint32_t fl = 0;
    host_nor_erase();
    power_cycle();
    host_sx_out_len = 0;
    frames(10);
    check("no reader: nothing sent (a DAW on the port sees no bytes)", host_sx_out_len == 0u);
    sr_hello();
    frames(2);
    check("HELLO: answered with the name and version", host_sx_out_len > 10u && host_sx_out[4] == 1u &&
          !memcmp(host_sx_out + 6, APP_NAME " " APP_VERSION, sizeof(APP_NAME " " APP_VERSION) - 1u));
    reader_alive = 1;
    frames(30);
    sr_heard(said, sizeof said, &fl);
    printf("  (on HELLO: \"%s\")\n", said);
    check("then the whole screen (SAYs of 160 at most): the page, its values, the preset, the recorder, the status",
          strstr(said, "grains page.") && strstr(said, "density random") && strstr(said, "grains per second") &&
          strstr(said, "preset factory 1 pure flute") && strstr(said, "quality high, 2.2 seconds") &&
          strstr(said, "distortion off") && strstr(said, "0 of 8 voices") && !strstr(said, "  "));
    set_page(PG_FLUTE);
    frames(20);
    sr_heard(said, sizeof said, &fl);
    printf("  (a page: \"%s\")\n", said);
    check("a page: its name and values in full words",
          !strcmp(said, "flute page. pressure 1.62, embouchure 0.37, noise 0.15, velocity 50 percent"));
    set_page(PG_GRAINS);
    frames(20);
    sr_heard(said, sizeof said, 0);
    host_turn(EN_K3, 7);
    frames(20);
    sr_heard(said, sizeof said, &fl);
    printf("  (a knob: \"%s\")\n", said);
    check("a knob: its value, spelled out (grains pitch plus 7 semitones)",
          !strcmp(said, "grains pitch plus 7 semitones") && fl == SR_NOW);
    host_turn(EN_K4, -80);
    frames(20);
    sr_heard(said, sizeof said, 0);
    printf("  (density: \"%s\")\n", said);
    check("density: regular 130 grains per second", !strcmp(said, "grains density regular 130 grains per second"));
    tap(B_REC);
    frames(20);
    sr_heard(said, sizeof said, 0);
    check("a button: \"freeze on, the buffer held\"", !strcmp(said, "freeze on, the buffer held"));
    tap(B_REC);
    frames(20);
    sr_heard(said, sizeof said, 0);
    set_page(PG_CHORD);
    frames(20);
    sr_heard(said, sizeof said, 0);
    fm1_in.notes = 1u << 7 | 1u << 11 | 1u << 14;
    frames(20);
    fm1_in.notes = 0;
    frames(20);
    sr_heard(said, sizeof said, 0);
    printf("  (the chord: \"%s\")\n", said);
    check("the CHORD page, a chord held: its intervals said", strstr(said, "chord 0 plus 4 plus 7") != 0);
    {
        static const uint8_t WHERE[4] = {0x7D, 0x53, 0x52, 3};
        host_sysex_in(WHERE, sizeof WHERE);
        frames(30);
        sr_heard(said, sizeof said, 0);
        printf("  (WHERE on CHORD: \"%s\")\n", said);
        check("WHERE: the whole screen again (the CHORD page with its intervals)",
              strstr(said, "chord page.") && strstr(said, "intervals 0 plus 4 plus 7") && strstr(said, "keys octave 0") &&
              strstr(said, "chord on"));
    }
    set_page(PG_GRAINS);
    frames(20);
    sr_heard(said, sizeof said, 0);
    tap(B_SAVE);
    frames(30);
    sr_heard(said, sizeof said, 0);
    printf("  (SAVE: \"%s\")\n", said);
    check("SAVE: the screen said (the slot, the name, the knobs)",
          strstr(said, "save preset. into user 1 empty, name pure flute") && strstr(said, "knob 2: the letter"));
    host_turn(EN_PRESET, 2);
    frames(30);
    sr_heard(said, sizeof said, 0);
    check("SAVE: the slot as it changes (into user 3 empty)", strstr(said, "into user 3 empty") != 0);
    tap(B_PLAY);
    frames(20);
    sr_heard(said, sizeof said, 0);
    check("SAVE cancelled: said", strstr(said, "save cancelled") != 0);
    flash_ok = 0;
    tap(B_SAVE);
    tap(B_SAVE);
    frames(4);
    sr_heard(said, sizeof said, &fl);   /* (said at once, KEEP: a warning is not debounced) */
    flash_ok = 1;
    check("a failure: said as a warning (KEEP)", strstr(said, "save failed") && fl == SR_KEEP);
    {   /* no abbreviation left in any page's readout (the rules: full words; spelled: C P U, U S B, MIDI) */
        uint32_t p2, bad = 0, i;
        for (p2 = 0; p2 < NPAGES; p2++) {
            char d[SR_MAX * 3u];
            set_page(p2);
            d[0] = 0;
            spk_page(d, sizeof d);
            for (i = 0; d[i]; i++)
                if (d[i] >= 'A' && d[i] <= 'Z' && !strchr("MIDCPUSB", d[i]))
                    bad++, printf("  (page %u: \"%s\")\n", p2, d);
        }
        check("every page's readout: no abbreviation left (only spelled letters: C P U, U S B, MIDI)", bad == 0u);
    }
    host_sx_out_len = 0;
    sr_heard(said, sizeof said, 0);
    reader_alive = 0;
    frames(400);                                 /* 6.4 s without a HELLO: the reader is gone */
    {
        uint32_t before = host_sx_out_len;
        tap(B_REC);
        frames(20);
        check("no HELLO for 5 s: the reader gone, nothing more sent", !sr_on() && host_sx_out_len == before);
        tap(B_REC);
    }
    set_page(PG_GRAINS);
    quiet();
}

/* ---------------------------------------------------------------- MIDI --- */
static void midi(void)
{
    uint32_t pkt, n, on = 0, s0;
    while (host_midi_out(&pkt))
        ;
    fm1_in.notes = 1u << 7;                      /* C4 at octave 0 */
    render(CTL);
    for (n = 0; host_midi_out(&pkt); n++)
        on |= pkt == (0x09u | 0x90u << 8 | 60u << 16 | 100u << 24);
    check("a key: note-on C4 out over USB, velocity 100, channel 1", on);
    fm1_in.notes = 0;
    render(CTL);
    on = 0;
    while (host_midi_out(&pkt))
        on |= ((pkt >> 8) & 0xF0u) == 0x80u && ((pkt >> 16) & 0x7Fu) == 60u;
    check("released: its note-off", on);
    host_midi(0x90, 62, 100);
    render(CTL);
    on = 0;
    while (host_midi_out(&pkt))
        on |= ((pkt >> 8) & 0xF0u) == 0x90u;
    check("a note received is not echoed", !on);
    quiet();

    host_midi(0xB0, 22, 127);                    /* CC 22: TIME */
    host_midi(0xB0, 80, 127);                    /* FREEZE */
    host_midi(0xB0, 15, 0);                      /* EMBOUCHURE */
    render(CTL);
    check("CC in: TIME, FREEZE, EMBOUCHURE set", prm[P_TIME] == 100u && rec.freeze && prm[P_EMB] == 0u);
    host_midi(0xB0, 80, 0);
    render(CTL);
    {
        int sent = 0;
        while (host_midi_out(&pkt))
            sent |= ((pkt >> 8) & 0xF0u) == 0xB0u;
        check("a CC received is not sent back", !sent);
    }
    host_midi(0xC0, 4, 0);                       /* program change 4: F5 SHIMMER */
    render(CTL);
    host_frame();
    check("program change 4: F5 SHIMMER", dat.cur == 4u && prm[P_PITCH] == 36u);
    host_midi(0xC0, 20, 0);                      /* an empty user slot */
    render(CTL);
    host_frame();
    check("program change to an empty slot: not loaded", prm[P_PITCH] == 36u && strstr(ui.msg, "EMPTY") != 0);
    host_midi(0xD0, 127, 0);                     /* channel aftertouch: more pressure, louder */
    prm[P_WET] = 0;
    host_midi(0x90, 67, 60);
    render(FS / 2u);
    {
        int32_t p1 = peak(FR(FS / 4u), FS / 4u), p0;
        quiet();
        host_midi(0xD0, 0, 0);
        host_midi(0x90, 67, 60);
        render(FS / 2u);
        p0 = peak(FR(FS / 4u), FS / 4u);
        check("channel aftertouch: the breath stronger (the level changes)", p1 != p0 && p0 > 0);
    }
    quiet();

    prm[P_SMODE] = 1;                            /* SEED KEYS: a note-on seeds */
    s0 = rec.seeds;
    host_midi(0x90, 60, 100);
    render(CTL);
    check("SEED KEYS: a note-on seeds a grain", rec.seeds == s0 + 1u);
    quiet();
    prm[P_SMODE] = 2;                            /* SEED CLOCK: 1/16 at 120 BPM: 8 a second */
    prm[P_SDIV] = 2;
    prm[P_TEMPO] = 120;
    s0 = rec.seeds;
    render(FS);
    check("SEED CLOCK: 1/16 at 120 BPM, 8 seeds a second", rec.seeds - s0 >= 7u && rec.seeds - s0 <= 9u);
    prm[P_SMODE] = 0;
    s0 = rec.seeds;
    render(FS / 2u);
    check("SEED FREE: no seeds from the clock", rec.seeds == s0);
}

/* ---------------------------------------------------------------- USB audio --- */
/* the USB audio input (usb.c, Felucca's) fed by the app (sound.c snd_usb_tap): a simulated host takes a packet a ms
 * (44 / 45 frames, +-1 to hold the ring) while the renders run in halves, as audio.c and TIMER5 do on the unit */
#define UH_MAX (2u * 44100u)
static uint32_t uh_got[UH_MAX];                          /* the frames the host received (L | R << 16) */
static uint32_t uh_34[UH_MAX];                           /* ... their channels 3 | 4 << 16 */
static uint32_t uh_n;
static int32_t uh_out[2u * UH_MAX];                     /* what the codec got, in the same time */
static uint32_t uh_out_n;
static void usb_run(uint32_t halves)
{
    static uint64_t rendered, taken_ms;
    uint32_t h, k;
    for (h = 0; h < halves; h++) {
        uac_render_start();
        host_render(uh_out + 2u * uh_out_n, HALF_FRAMES);
        uh_out_n += HALF_FRAMES;
        rendered += HALF_FRAMES;
        while (taken_ms < rendered * 1000u / 44100u) {  /* the host's 1 ms frames in that time */
            uint32_t d[64 * UA_W], n = uac_packet(d);
            for (k = 0; k < n && uh_n < UH_MAX; k++) {
                uh_got[uh_n] = d[k * UA_W];
                uh_34[uh_n++] = UA_W > 1u ? d[k * UA_W + 1u] : 0u;
            }
            taken_ms++;
        }
    }
}
static void uh_start(void)                              /* a host selects alt 1 and reads */
{
    usb.up = 1;
    usb.config = 1;
    uac_stream(1);
    uac.flowing = 1;
    uh_n = uh_out_n = 0;
}
static int16_t uh_l(uint32_t i) { return (int16_t)(uh_got[i] & 0xFFFFu); }
static int16_t uh_r(uint32_t i) { return (int16_t)(uh_got[i] >> 16); }
static int32_t uh_peak(uint32_t from)                   /* the stream's left peak from frame from on */
{
    int32_t pk = 0;
    uint32_t i;
    for (i = from; i < uh_n; i++)
        if (abs(uh_l(i)) > pk)
            pk = abs(uh_l(i));
    return pk;
}
static void master(uint32_t v)                          /* the MASTER pot, read and settled */
{
    host_adc[FM1_ADC_MASTER] = v;
    frames(400);
}
static int32_t cpeak(uint32_t from)                     /* the codec's peak (both channels) from frame from on */
{
    return uh_out_n > from ? peak(uh_out + 2u * from, uh_out_n - from) : 0;
}

/* a decoder as a computer's would be (docs/SCREEN_STREAM.md), from the host's words alone: find a block's sync, check
 * the header and the Fletcher-32 (plain mod 65535 here, not the firmware's folds), draw its half from the palette */
static uint16_t dec_img[240 * 240];
static uint16_t dec_w[2][UH_MAX];
/* 1-bit (FELUCCA_SCROUT_BITS 1, version 2): a block of 1838 words a half, the colours of 0 and 1, 16 pixels a word */
static int dec_half(const uint16_t *w, uint32_t n, uint32_t from, uint32_t want_half, uint32_t *frame, uint32_t *at)
{
    uint32_t p, i;
    for (p = from; p + SO_BLOCK <= n; p++) {
        uint32_t s1 = 0, s2 = 0;
        if (w[p] != 0x464Du || w[p + 1] != 0x3120u || w[p + 2] != 0x5343u || w[p + 3] != 0x524Eu)
            continue;
        if (w[p + 4] != (2u << 8 | want_half) || w[p + 6] != 120u * want_half || w[p + 7] != 120u)
            continue;
        for (i = 4; i < 1810u; i++) {
            s1 = (s1 + w[p + i]) % 65535u;
            s2 = (s2 + s1) % 65535u;
        }
        if (w[p + 1810] != s1 || w[p + 1811] != s2)
            continue;
        for (i = 0; i < 1800u; i++) {
            uint32_t word = w[p + 10 + i], k;
            for (k = 0; k < 16u; k++)
                dec_img[(120u * want_half + i / 15u) * 240u + (i % 15u) * 16u + k] = w[p + 8 + ((word >> (15 - k)) & 1u)];
        }
        *frame = w[p + 5];
        *at = p;
        return 1;
    }
    return 0;
}

static uint16_t ss_expect(uint16_t c)                  /* the rule: a fifth of the way from the background to white */
{
    uint32_t lb = so_lum(so_token(0));
    return so_lum(c) > lb + (255u - lb) / 5u ? (uint16_t)FELUCCA_SCROUT_FG : so_token(0);
}

static void ss_words(void)                             /* the capture's channels 3 and 4 as words */
{
    uint32_t i;
    for (i = 0; i < uh_n; i++) {
        dec_w[0][i] = (uint16_t)(uh_34[i] & 0xFFFFu);
        dec_w[1][i] = (uint16_t)(uh_34[i] >> 16);
    }
}

static void ss_capture(uint32_t halves)
{
    uh_n = uh_out_n = 0;
    usb_run(halves);
    ss_words();
}

static void ss_mid_block(void)                         /* a fresh capture, run on to the middle of a block begun in it */
{
    uint32_t f = so.frame;
    uh_n = uh_out_n = 0;
    while (so.frame == f)
        usb_run(1);
    while (so.pos < 600u)
        usb_run(1);
}

static int ss_frame(uint32_t want, uint16_t *img)      /* frame want (both halves) from the capture into img */
{
    uint32_t a = 0, f = 0, got = 0, h;
    for (h = 0; h < 2u; h++)
        for (a = 0; dec_half(dec_w[h], uh_n, a, h, &f, &a); a++)
            if (f == (want & 0xFFFFu)) {
                memcpy(img + 120u * 240u * h, dec_img + 120u * 240u * h, 120u * 240u * sizeof *img);
                got++;
                break;
            }
    return got == 2u;
}

static void screen_stream(void)
{
    static uint16_t before[240 * 240], img[240 * 240];
    uint32_t i, f0 = 0, f1 = 0, a0 = 0, a1 = 0, f0b = 0, a0b = 0, same = 0, ones = 0, ok0, ok1, fr;
    prm[P_SCROUT] = 1;                                 /* SCREEN OUT (off by default) */
    frames(4);                                          /* the page drawn into the copy */
    ss_capture(60);                                     /* 7 680 frames: four blocks and more */
    {   /* the capture as a 4-channel WAV, for tools/scrout_decode.py (run_tests.sh decodes it) */
        FILE *f = fopen("build/screen_stream.wav", "wb");
        uint32_t bytes = uh_n * 8u, v;
        if (f) {
            fwrite("RIFF", 1, 4, f);
            v = 36u + bytes; fwrite(&v, 4, 1, f);
            fwrite("WAVEfmt ", 1, 8, f);
            v = 16; fwrite(&v, 4, 1, f);
            v = 1u | 4u << 16; fwrite(&v, 4, 1, f);                 /* PCM, 4 channels */
            v = 44100; fwrite(&v, 4, 1, f);
            v = 44100u * 8u; fwrite(&v, 4, 1, f);
            v = 8u | 16u << 16; fwrite(&v, 4, 1, f);                /* block 8 bytes, 16-bit */
            fwrite("data", 1, 4, f);
            fwrite(&bytes, 4, 1, f);
            for (i = 0; i < uh_n; i++) {
                fwrite(&uh_got[i], 4, 1, f);
                fwrite(&uh_34[i], 4, 1, f);
            }
            fclose(f);
        }
    }
    ok0 = (uint32_t)dec_half(dec_w[0], uh_n, 0, 0, &f0, &a0);
    ok1 = (uint32_t)dec_half(dec_w[1], uh_n, 0, 1, &f1, &a1);
    check("screen stream (1-bit): both halves found by sync, version 2 header and checksum", ok0 && ok1);
    check("screen stream: a frame's halves side by side (same sample, frame)", a0 == a1 && f0 == f1);
    check("screen stream: the next block 1838 samples on (24 a second), frame + 1",
          dec_half(dec_w[0], uh_n, a0 + 1u, 0, &f0b, &a0b) && a0b == a0 + 1838u && f0b == ((f0 + 1u) & 0xFFFFu));
    for (i = 0; i < 240u * 240u; i++) {
        same += dec_img[i] == ss_expect(host_fb[i]);
        ones += dec_img[i] != so_token(0);
    }
    printf("   (screen: %u of 57600 pixels as the rule says, %u lit)\n", same, ones);
    check("screen stream: every pixel 1 or 0 as its colour's brightness says (a fifth of the way to white)",
          same == 240u * 240u && ones > 2000u && ones < 30000u);
    check("screen stream: the colours sent: 0 the background, 1 FELUCCA_SCROUT_FG",
          dec_w[1][a1 + 8u] == so_token(0) && dec_w[1][a1 + 9u] == (uint16_t)FELUCCA_SCROUT_FG &&
          so_token(0) == T_BG && dec_w[1][a1 + 9u] != dec_w[1][a1 + 8u]);
    host_png("build/shots/screen_stream_panel.png");
    memcpy(before, host_fb, sizeof before);
    memcpy(host_fb, dec_img, sizeof host_fb);
    host_png("build/shots/screen_stream_decoded.png");
    memcpy(host_fb, before, sizeof host_fb);
    dec_w[0][a0 + 500u] ^= 0x0100u;                     /* one pixel changed in transit: the checksum says so */
    check("screen stream: one damaged word fails the checksum", !dec_half(dec_w[0], a0 + 1838u, a0, 0, &f0b, &a0b));

    /* tear-free: the frame being sent when the screen changes is the screen before it, whole; the next one after */
    ss_mid_block();
    fr = so.frame;
    lcd_fill(0, 0, 240, 240, 0xFFFFu);                  /* (the copy all 1, as the panel will be white) */
    usb_run(40);
    ss_words();
    for (i = 0, same = 1; ss_frame(fr, img) && i < 240u * 240u; i++)
        same &= img[i] == ss_expect(before[i]);
    check("tear-free: the frame sent while the screen changed is the screen before it, whole",
          i == 240u * 240u && same);
    for (i = 0, same = 1; ss_frame(fr + 1u, img) && i < 240u * 240u; i++)
        same &= img[i] == (uint16_t)FELUCCA_SCROUT_FG;
    check("  and the next frame the screen after it", i == 240u * 240u && same);
    ss_mid_block();
    fr = so.frame;
    lcd_fill(0, 0, 240, 240, so_token(0));              /* (the copy all 0 ...) */
    so_busy = 1;                                        /* (... and still being written when the next block starts) */
    usb_run(40);
    so_busy = 0;
    ss_words();
    for (i = 0, same = 1; ss_frame(fr + 1u, img) && i < 240u * 240u; i++)
        same &= img[i] == (uint16_t)FELUCCA_SCROUT_FG;
    check("tear-free: a block starting mid-write sends the last snapshot again (never a half-written one)",
          i == 240u * 240u && same);
    app_redraw = 1;                                     /* (the panel again) */
    frames(2);

    prm[P_SCROUT] = 0;
    frames(1);
    uh_n = uh_out_n = 0;
    usb_run(20);
    for (i = 1024u; i < uh_n && !uh_34[i]; i++)      /* (after what the ring held at the switch, ~3 ms) */
        ;
    check("screen stream off: channels 3-4 send 0", i == uh_n && uh_n > 2000u);
    prm[P_SCROUT] = 1;
    app_redraw = 0;
    frames(1);
    check("screen stream on again: a full redraw asked for", so_on);
    prm[P_SCROUT] = 0;
    frames(1);
}

static void usb_audio(void)
{
    uint32_t i, j, first = 0, same = 1, w0;
    int32_t pk;
    char b[32];
    host_nor_erase();
    power_cycle();
    check("USB: OUTPUT BOTH, SCREEN OUT off by default", prm[P_OUTPUT] == OUT_BOTH && prm[P_SCROUT] == 0u && !so_on);
    master(1023);
    check("USB: no host, no stream", !uac.feed);
    sound_defaults();
    prm[P_WET] = 0;
    fm1_in.notes = 1u;                                  /* a held flute note: sound all through */
    w0 = ua_w;                                          /* no host: nothing written, nothing computed */
    uac_render_start();
    host_render(buf, HALF_FRAMES);
    check("USB: the ring untouched while no host records", ua_w == w0 && !uac.feed);

    uh_start();
    usb_run(400);                                       /* ~1.16 s */
    usb_text(b, sizeof b);
    check("USB: AUDIO's footer says RECORDING while a host records", str_eq(b, "USB: RECORDING"));
    for (i = 0; i < uh_n && !uh_got[i]; i++)
        ;
    first = i;
    for (j = 0; j < uh_out_n && uh_out[2u * j] == 0 && uh_out[2u * j + 1u] == 0; j++)
        ;
    for (i = first; i < uh_n && j < uh_out_n; i++, j++)
        if (uh_l(i) != uh_out[2u * j] || uh_r(i) != uh_out[2u * j + 1u])
            same = 0;
    check("USB: full MASTER pot: the codec's samples, frame for frame", same && uh_n - first > 30000u);
    check("USB: no glitch (no underrun, overrun or empty frame)", !uac.underruns && !uac.overruns && !uac.missed);
    check("USB: the ring's fill stays in its band", uac.fill_lo >= UA_LO - 45u && uac.fill_hi <= UA_HI + HALF_FRAMES);
    tap(B_GLO);                                         /* (the AUDIO page on screen for the stream) */
    tap(B_GLO);
    tap(B_GLO);
    screen_stream();
    uh_n = uh_out_n = 0;
    usb_run(100);
    {
        int32_t lvl = uh_peak(uh_n / 2u);
        master(0);                                      /* the pot down: the speaker silent, the host still gets it */
        uh_n = uh_out_n = 0;
        usb_run(100);
        pk = uh_peak(uh_n / 2u);
        check("USB: MASTER pot at 0 silences the codec", cpeak(2048u) == 0);
        check("USB: ... not the stream: the same level (+-3 %)", lvl > 1000 && abs(pk - lvl) * 33 < lvl);
    }
    master(1023);

    prm[P_OUTPUT] = OUT_INTERNAL;                       /* OUTPUT INTERNAL: the host gets silence (the stream runs) */
    uh_n = uh_out_n = 0;
    usb_run(100);
    for (i = 1024u, pk = 0; i < uh_n; i++)              /* (after what the ring held at the switch, ~3 ms) */
        pk |= (int32_t)uh_got[i];
    check("OUTPUT INTERNAL: the stream silent, the codec plays", pk == 0 && uh_n > 4000u && cpeak(2048u) > 1000);
    prm[P_OUTPUT] = OUT_USB;                            /* OUTPUT USB: the speaker silent at full MASTER */
    uh_n = uh_out_n = 0;
    usb_run(100);
    check("OUTPUT USB: the codec silent at full MASTER, the stream plays", cpeak(2048u) == 0 && uh_peak(1024u) > 1000);
    prm[P_OUTPUT] = OUT_BOTH;
    fm1_in.notes = 0;

    uac.underruns += 3;                                 /* a glitch shows as a count */
    usb_text(b, sizeof b);
    check("USB: glitches show as RECORDING !n", str_eq(b, "USB: RECORDING !3"));
    frames(200);                                        /* (past the splash: the footer is the state) */
    host_png("build/shots/audio_usb.png");
    check("layout: " "AUDIO with USB: RECORDING !3" ", nothing cut", host_clipped == 0u);
    uac_stream(0);                                      /* the host stops */
    uac.flowing = 0;
    usb_run(4);
    usb_text(b, sizeof b);
    check("USB: NOT RECORDING when the host stops", str_eq(b, "USB: NOT RECORDING") && !uac.feed);
    uac.underruns = 0;

    /* the AUDIO page: GLO three times; K1 OUTPUT, K2 SCREEN OUT; SAVE keeps them (with the sound) */
    host_nor_erase();
    power_cycle();
    tap(B_GLO);
    tap(B_GLO);
    tap(B_GLO);
    check("GLO three times: AUDIO", ui.page == PG_AUDIO);
    tap(B_GLO);
    check("GLO again: GLOBAL", ui.page == PG_GLO);
    tap(B_GLO);
    tap(B_GLO);
    host_turn(EN_K1, -1);
    host_turn(EN_K2, 1);
    frames(2);
    check("AUDIO: K1 BOTH -> USB, K2 SCREEN OUT on", prm[P_OUTPUT] == OUT_USB && prm[P_SCROUT] == 1u && so_on);
    frames(200);
    host_png("build/shots/audio.png");
    check("layout: " "AUDIO: OUTPUT, SCREEN OUT" ", nothing cut", host_clipped == 0u);
    host_turn(EN_K1, -9);
    frames(1);
    check("OUTPUT: clamped at INTERNAL", prm[P_OUTPUT] == OUT_INTERNAL);
    host_turn(EN_K1, 9);
    frames(1);
    check("OUTPUT: clamped at BOTH", prm[P_OUTPUT] == OUT_BOTH);
    host_turn(EN_K1, -1);
    frames(1);
    {
        uint8_t keep_out = prm[P_OUTPUT], keep_scr = prm[P_SCROUT];
        int r = settings_save();
        power_cycle();
        check("OUTPUT, SCREEN OUT: stored with the settings, back at power-on",
              r == 0 && prm[P_OUTPUT] == keep_out && prm[P_SCROUT] == keep_scr && so_on);
    }
    {   /* an older settings record (before OUTPUT and SCREEN OUT): BOTH and off */
        uint8_t r[2u + P_OUTPUT];
        memset(r, 0, sizeof r);
        r[0] = DATA_VER;
        for (i = 0; i < P_OUTPUT; i++)
            r[2u + i] = prm[i];
        store_save(0, APP_ID, r, sizeof r);
        power_cycle();
        check("an older settings record: OUTPUT BOTH, SCREEN OUT off", prm[P_OUTPUT] == OUT_BOTH && prm[P_SCROUT] == 0u);
    }
    so_set_on(0);

    /* the safe mode: HOME held 0.5 s within 3 s of power-on -> the plain MIDI device until power-off; later, a revert */
    host_nor_erase();
    power_cycle();
    usb.up = 0;                                         /* (detached: the switch has no SIE to turn off here) */
    usb.config = 1;
    hold(B_HOME, 600);
    frames(2);
    usb_text(b, sizeof b);
    check("safe mode: HOME held at power-on: the plain MIDI device", !usb_uac_on && !usb.config && !uac.alt);
    check("safe mode: said, and shown (USB: MIDI ONLY)", str_eq(b, "USB: MIDI ONLY") && str_eq(ui.msg, "USB: MIDI ONLY (AUDIO OFF)"));
    usb_uac_switch(1);
    power_cycle();
    frames(220);                                        /* past the window */
    hold(B_HOME, 600);
    frames(2);
    check("safe mode: HOME held later: a revert, the audio stays", usb_uac_on && !str_eq(ui.msg, "USB: MIDI ONLY (AUDIO OFF)"));
    host_nor_erase();
    power_cycle();
}

static void delay_max(void)                     /* the delay line 0.755 s (1.1 had 0.65 s; 1.2: back, the 1-bit screen
                                                 * copy is smaller) */
{
    char b[24];
    prm[P_ETIME] = 100;
    prm_text(b, P_ETIME);
    printf("   (DELAY TIME 100: \"%s\")\n", b);
    check("DELAY TIME at 100: 749 ms on the screen (as 1.0)", strstr(b, "749") != NULL);
    prm[P_ESYNC] = 0;
    check("DELAY TIME 100: within the line (0.755 s)", DLY_N == 16640u && dly_len() <= DLY_N - 4u &&
          dly_len() >= 16500u);
    prm[P_ESYNC] = 10;                           /* 1/4. at the slowest tempo: clamped to the line */
    prm[P_TEMPO] = 40;
    check("DELAY SYNC 1/4. at 40 BPM: clamped to the line", dly_len() == DLY_N - 4u);
    prm_defaults();
}

int main(void)
{
    if (system("mkdir -p build/shots"))
        return 1;
    screen();
    strip();
    controls();
    stored();
    sound();
    recorder();
    chord();
    quality();
    timing();
    effects();
    reader();
    midi();
    delay_max();
    usb_audio();
    puts(failed ? "APP TEST FAILED" : "app test passed");
    return failed ? 1 : 0;
}
