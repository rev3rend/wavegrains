/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* What the screen reader says (main loop, after ui_frame, only while a reader listens: sr.c, the FM-1 Screen Reader
 * https://charlesvestal.github.io/fm1-reader/). Each frame compares what the screen shows with the last frame and
 * says what changed, in full words (fm1-reader's rules: no abbreviations or symbols, the important thing first, short):
 *   a page        its name and its values ("grains page. time 446 milliseconds, size 95 milliseconds, pitch 0
 *                 semitones, density random 7.11 grains per second"); the CHORD page with its intervals
 *   a message     the footer's line when it changes, said after it settles (a knob: "grains pitch plus 7 semitones"; a
 *                 button: "freeze on, the buffer held"); a failure as a warning (KEEP)
 *   SAVE          the screen when it opens (the slot, the name, the knobs), then its slot and name as they change
 *   WHERE         the whole screen: the page, then the preset, the recorder (its quality and length, frozen, the grains
 *                 or the delay), the seed mode, the chord, the distortion, hold, the arpeggiator, the voices, the
 *                 octave, the load
 * The words come from the screen's own texts through spk(), which spells out what the small screen abbreviates.
 * Modelled on Blue Vocoder's, Solinaesque's and Percolator's speak.c (the same author's FM-1 firmwares). */

static const char *const SPK_TOK[][2] = {        /* the screen's tokens and how they are said */
    {"HZ", "hertz"},               {"KHZ", "kilohertz"},          {"MS", "milliseconds"},
    {"S", "seconds"},              {"ST", "semitones"},           {"CT", "cents"},
    {"DB", "decibels"},            {"%", "percent"},              {"BPM", "beats per minute"},
    {"/S", "grains per second"},   {"REG", "regular"},            {"RND", "random"},
    {"REV", "reverse"},            {"DLY", "delay"},              {"DRY/WET", "dry wet"},
    {"REFL", "reflection"},        {"AT", "aftertouch"},          {"ARP", "arpeggiator"},
    {"FX", "effects"},             {"HI", "high"},                {"LO-FI", "lo fi"},
    {"USB", "U S B"},              {"MIDI", "MIDI"},              {"CPU", "C P U"},
    {"OCT", "octave"},             {"UP-DOWN", "up down"},        {"PLAYED", "as played"},
    {"OMNI", "omni"},              {"EXT", "external"},           {"INT", "internal"},
    {"1/4", "quarter notes"},      {"1/8", "eighth notes"},       {"1/16", "sixteenth notes"},
    {"1/32", "thirty second notes"}, {"1/4.", "dotted quarter notes"}, {"1/8.", "dotted eighth notes"},
    {"1/16.", "dotted sixteenth notes"}, {"1/8T", "eighth note triplets"}, {"1/16T", "sixteenth note triplets"},
    {"K1", "knob 1"},              {"K2", "knob 2"},              {"K3", "knob 3"},
    {"OCT-/+", "octave minus and plus"}, {"GLO", "global"},       {"SEQ", "sequence button"},
    {"REC", "record button"},      {"SCL", "scale button"},       {"PRE", "pre"},
    {"OFF", "off"},                {"ON", "on"},
    {"DIST", "distortion"},        {"PING-PONG", "ping pong"},    {"1/4T", "quarter note triplets"},
    {"1/16T", "sixteenth note triplets"},
};
#define NSPK (sizeof SPK_TOK / sizeof SPK_TOK[0])

static void sp_cat(char *d, unsigned max, const char *s)   /* append within max (with its 0) */
{
    unsigned n = str_len(d);
    while (*s && n + 1u < max)
        d[n++] = *s++;
    d[n] = 0;
}

static void sp_lower(char *d, unsigned max, const char *s)   /* append in small letters */
{
    char w[32];
    unsigned i;
    for (i = 0; s[i] && i + 1u < sizeof w; i++)
        w[i] = s[i] >= 'A' && s[i] <= 'Z' ? (char)(s[i] - 'A' + 'a') : s[i];
    w[i] = 0;
    sp_cat(d, max, w);
}

static void spk_tok(char *d, unsigned max, const char *t0)   /* one token of screen text, spoken */
{
    char t[32], w[32];
    unsigned i, n, k = 0;
    for (i = 0; t0[i] && k + 1u < sizeof t; i++)  /* (brackets dropped) */
        if (t0[i] != '(' && t0[i] != ')')
            t[k++] = t0[i];
    t[k] = 0;
    n = k;
    if (!n)
        return;
    if (str_len(d) && d[str_len(d) - 1u] != ' ')  /* (one space between words) */
        sp_cat(d, max, " ");
    for (i = 0; i < NSPK; i++)
        if (str_eq(t, SPK_TOK[i][0])) {
            sp_cat(d, max, SPK_TOK[i][1]);
            return;
        }
    if (t[n - 1u] == ':' && n > 1u) {            /* "PLAY:" -> "play," */
        t[n - 1u] = 0;
        spk_tok(d, max, t);
        sp_cat(d, max, ",");
        return;
    }
    if (n >= 3u && t[n - 2u] == ':' && t[n - 1u] == '1') {   /* SQUISH "3.0:1" -> "3.0 to 1" */
        t[n - 2u] = 0;
        sp_cat(d, max, t);
        sp_cat(d, max, " to 1");
        return;
    }
    if (t[0] == '+' && t[1] == '-') {            /* "+-24" -> "plus minus 24" */
        sp_cat(d, max, "plus minus ");
        sp_cat(d, max, t + 2);
        return;
    }
    if ((t[0] == '+' || t[0] == '-') && n > 1u && t[1] >= '0' && t[1] <= '9') {   /* "+7" "-4": plus, minus */
        sp_cat(d, max, t[0] == '+' ? "plus " : "minus ");
        sp_cat(d, max, t + 1);
        return;
    }
    if ((t[0] == 'F' || t[0] == 'U') && n >= 2u && t[1] >= '0' && t[1] <= '9') {   /* presets: "F2", "U03" */
        unsigned v = 0;
        for (i = 1; t[i] >= '0' && t[i] <= '9'; i++)
            v = v * 10u + (unsigned)(t[i] - '0');
        if (!t[i]) {
            sp_cat(d, max, t[0] == 'F' ? "factory " : "user ");
            unum(w, v);
            sp_cat(d, max, w);
            return;
        }
    }
    sp_lower(d, max, t);                         /* the rest as written, in small letters */
}

static void spk(char *d, unsigned max, const char *s)   /* screen text, spoken: by tokens; the middle dot a comma */
{
    char t[32];
    unsigned k = 0;
    for (;; s++) {
        int end = !*s || *s == ' ' || (uint8_t)*s == 0xB7u;
        if (!end && k + 1u < sizeof t) {
            t[k++] = *s;
            continue;
        }
        t[k] = 0;
        spk_tok(d, max, t);
        k = 0;
        if ((uint8_t)*s == 0xB7u)
            sp_cat(d, max, ",");
        if (!*s)
            break;
    }
}

static void spk_value(char *d, unsigned max, uint32_t id)   /* a parameter's value as shown, spoken */
{
    char v[32];
    prm_text(v, id);
    spk(d, max, v);
    if (id == P_DENS && dens_mhz(prm[id]))
        sp_cat(d, max, " grains per second");
}

static void spk_chord(char *d, unsigned max)     /* "intervals 0 plus 4 plus 7" / "no intervals" */
{
    char b[64];
    chord_text(b, sizeof b);
    if (b[0] == 'N') {                           /* ("NONE: HOLD KEYS") */
        sp_cat(d, max, "no intervals, hold keys to set them");
        return;
    }
    sp_cat(d, max, "intervals");
    spk(d, max, b);
}

static void spk_page(char *d, unsigned max)      /* "grains page. time 446 milliseconds, ..." */
{
    uint32_t k, first = 1;
    spk(d, max, PAGE_NAME[ui.page]);
    sp_cat(d, max, " page.");
    for (k = 0; k < 4u; k++) {
        uint32_t id = PAGE_KNOB[ui.page][k];
        if (id == NONE)
            continue;
        sp_cat(d, max, first ? " " : ", ");
        first = 0;
        spk(d, max, PRM[id].name);
        sp_cat(d, max, " ");
        spk_value(d, max, id);
    }
    if (ui.page == PG_CHORD) {                   /* the chord's intervals, the keys' octave */
        char b[8];
        sp_cat(d, max, ", ");
        spk_chord(d, max);
        sp_cat(d, max, ", keys octave ");
        snum(b, ui.cgrid);
        spk_tok(d, max, b);
    }
}

static void spk_status(char *d, unsigned max)    /* the preset, the recorder, the modes, the load */
{
    char b[24];
    sp_cat(d, max, "preset");
    if (dat.is_new)
        sp_cat(d, max, " new");
    else {
        preset_name(b, dat.cur);
        spk(d, max, b);
        if (sound_changed())
            sp_cat(d, max, ", changed");
    }
    sp_cat(d, max, ". quality ");
    spk_tok(d, max, QUAL_N[rec.mode % 4u]);
    fix(b, rec.n * 10u / (rec.half ? 22050u : 44100u), 10u);
    sp_cat(d, max, ", ");
    sp_cat(d, max, b);
    sp_cat(d, max, " seconds");
    sp_cat(d, max, rec.freeze ? ", frozen" : "");
    if (rec.delay_mode)
        sp_cat(d, max, ", delay mode");
    else {
        sp_cat(d, max, ", ");
        unum(b, rec.active);
        sp_cat(d, max, b);
        sp_cat(d, max, rec.active == 1u ? " grain" : " grains");
    }
    sp_cat(d, max, ", seed ");
    sp_lower(d, max, SMODE_N[prm[P_SMODE] % 3u]);
    sp_cat(d, max, prm[P_CHORD] ? ", chord on" : ", chord off");
    sp_cat(d, max, ", distortion ");
    sp_lower(d, max, DPOS_N[prm[P_DPOS] % 3u]);
    sp_cat(d, max, ". ");
    sp_cat(d, max, arp.hold ? "hold on" : "hold off");
    sp_cat(d, max, arp.on ? ", arpeggiator on, " : ", arpeggiator off, ");
    unum(b, fl.sounding);
    sp_cat(d, max, b);
    sp_cat(d, max, " of ");
    unum(b, prm[P_VOICES]);
    sp_cat(d, max, b);
    sp_cat(d, max, " voices, octave ");
    snum(b, (int32_t)prm[P_OCT] - 2);
    spk_tok(d, max, b);
    sp_cat(d, max, ", C P U ");
    unum(b, cpu_pct());
    sp_cat(d, max, b);
    sp_cat(d, max, " percent");
}

static void spk_save(char *d, unsigned max)      /* the SAVE screen's slot and name ("into user 3 empty, name mine") */
{
    char b[24], nm[NAME_N + 1u];
    uint32_t k;
    preset_name(b, NFACT + ui.save_slot);
    sp_cat(d, max, user_used(ui.save_slot) ? "replaces" : "into");
    spk(d, max, b);
    for (k = 0; k < NAME_N; k++)
        nm[k] = ui.save_name[k];
    nm[NAME_N] = 0;
    for (k = NAME_N; k && nm[k - 1u] == ' '; k--)
        nm[k - 1u] = 0;
    sp_cat(d, max, ", name ");
    if (nm[0])
        sp_lower(d, max, nm);
    else
        sp_cat(d, max, "empty");
    sp_cat(d, max, ", cursor at ");
    unum(b, ui.save_cur + 1u);
    sp_cat(d, max, b);
}

static uint32_t save_sig(void)
{
    uint32_t h = sig_mix(2166136261u, ui.save_slot << 8 | ui.save_cur), k;
    for (k = 0; k < NAME_N; k++)
        h = sig_mix(h, (uint8_t)ui.save_name[k]);
    return h;
}

static struct {
    uint8_t page, on, save;
    uint32_t chord, save_sig;
    char msg[44];                /* the footer's message last said ("" none) */
} sk = {.page = 0xFF};

static uint32_t chord_sig(void)
{
    uint32_t h = sig_mix(2166136261u, (uint32_t)(ui.cgrid + 8)), k;
    for (k = 0; k < 7u; k++)
        h = sig_mix(h, prm[P_CH0 + k]);
    return h;
}

static void speak_frame(void)
{
    char d[SR_MAX * 3u];
    sr_tick(fm1_ms);
    if (!sr_on()) {
        sk.on = 0;
        return;
    }
    if (sr_where() || !sk.on) {                  /* the whole screen: the first HELLO, or the reader asked */
        sk.on = 1;
        d[0] = 0;
        if (ui.save_on) {
            sp_cat(d, sizeof d, "save preset screen. ");
            spk_save(d, sizeof d);
        } else
            spk_page(d, sizeof d);
        sp_cat(d, sizeof d, ". ");
        spk_status(d, sizeof d);
        sr_say_long(d, SR_NOW);
        sk.page = ui.page;
        sk.save = ui.save_on;
        sk.save_sig = save_sig();
        sk.chord = chord_sig();
        str_cpy(sk.msg, msg_on() ? ui.msg : "", sizeof sk.msg);
        return;
    }
    if (ui.save_on != sk.save) {                 /* the SAVE screen opened (or closed: its message says how) */
        sk.save = ui.save_on;
        sk.save_sig = save_sig();
        if (ui.save_on) {
            d[0] = 0;
            sp_cat(d, sizeof d, "save preset. ");
            spk_save(d, sizeof d);
            sp_cat(d, sizeof d, ". presets knob: the slot, knob 1: the cursor, knob 2: the letter, knob 3: clear, "
                                "save: store, any other button: cancel");
            sr_say_long(d, SR_NOW);
            return;
        }
    }
    if (ui.save_on && save_sig() != sk.save_sig) {   /* its slot or name changed: said once it settles */
        sk.save_sig = save_sig();
        d[0] = 0;
        spk_save(d, sizeof d);
        sr_later(d, SR_NOW, 200u, fm1_ms);
        return;
    }
    if (!ui.save_on && ui.page != sk.page) {     /* a page: its name and values, after 200 ms on it */
        sk.page = ui.page;
        sk.chord = chord_sig();
        d[0] = 0;
        spk_page(d, sizeof d);
        sr_later(d, SR_NOW, 200u, fm1_ms);
        str_cpy(sk.msg, msg_on() ? ui.msg : "", sizeof sk.msg);   /* (the page's jump message: said with it) */
        return;
    }
    if (msg_on() && !str_eq(ui.msg, sk.msg)) {   /* a message: a knob or a button; said once it settles */
        str_cpy(sk.msg, ui.msg, sizeof sk.msg);
        sk.chord = chord_sig();                  /* (a chord change says itself: "CHORD 0 +4 +7") */
        d[0] = 0;
        spk(d, sizeof d, ui.msg);
        if (ui.msg_warn)                         /* a failure */
            sr_say(d, SR_KEEP);
        else
            sr_later(d, SR_NOW, 120u, fm1_ms);
    } else if (!msg_on())
        sk.msg[0] = 0;
}
