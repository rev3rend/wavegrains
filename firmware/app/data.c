/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* What is kept (docs/SPEC.md "What is stored"), in the store under APP_ID:
 *   slot 0  the settings: a version byte, the current preset, then prm[] in id order (only the settings, the
 *           parameters without PF_SOUND, are taken from it: the sound comes from the preset)
 *   slot 1  the user presets U01..U16: a version byte, the parameter count it was written with (nprm), then 16 entries
 *           of {used, a 12-character name, prm[0..nprm)}; an older record (fewer parameters) leaves the newer ones at
 *           their defaults. Only the PF_SOUND parameters of an entry are used.
 * The factory presets F1..F16 are in flash: the defaults with a few values set. Every loaded value is checked (another
 * firmware's data, a damaged copy, a future version's values). SAVE stores both records (a preset and the settings).
 * Presets are numbered 0..31: F1..F16 then U01..U16 (16 + 16 since 2026-12-07, the author's choice: until then 8 + 32;
 * an older bank's first 16 slots are read). */
#define DATA_VER 1u
#define NFACT 16u
#define NUSER 16u
#define NPRESETS (NFACT + NUSER)
#define NAME_N 12u
#define ENTRY_N (1u + NAME_N + NPRM)
#define BANK_N (2u + NUSER * ENTRY_N)

typedef struct {
    const char *name;
    uint8_t n;
    uint8_t set[20][2];          /* {id, value} over the defaults */
} fact_t;

/* the factory sounds (2026-12-07: all new, each showing something: the flute, the grains, the chord, the qualities,
 * the seeds, the three effects). The knobs' units: SIZE 60 ~86 ms, 70 ~225 ms, 78 ~650 ms, 90 ~1.5 s, 100 the grains'
 * delay (LOOP), below 34 backwards (6 ~600 ms); DENSITY below 48 regular (15: 25 Hz, 20: 14 Hz, 30: 4.7 Hz), above 52
 * random (75: 4 Hz, 85: 12.7 Hz, 90: 23 Hz, 95: 37 Hz); PITCH 24 = 0; DELAY TIME 80 ~316 ms, 90 ~490 ms, 95 ~605 ms;
 * PHASER RATE 25 ~0.17 Hz, 60 ~0.54 Hz, 85 ~1.1 Hz. The chords: P_CH0..6, bit (semitones + 24) */
#define CH(b3, b4, b5, b6) {P_CHORD, 1}, {P_CH0 + 3, b3}, {P_CH0 + 4, b4}, {P_CH0 + 5, b5}, {P_CH0 + 6, b6}
static const fact_t FACT[NFACT] = {
    {"PURE FLUTE", 8, {{P_WET, 20}, {P_DENS, 75}, {P_SIZE, 65}, {P_TIME, 15}, {P_VDEPTH, 15}, {P_EMIX, 15},
                       {P_ETIME, 80}, {P_EFB, 25}}},
    {"BREATH CLOUD", 10, {{P_NOISE, 70}, {P_WET, 55}, {P_DENS, 88}, {P_SIZE, 70}, {P_TRND, 60}, {P_STEREO, 85},
                          {P_EMIX, 20}, {P_EMODE, 1}, {P_ETIME, 85}, {P_EFB, 35}}},
    {"OVERBLOWN", 9, {{P_PRESS, 95}, {P_EMB, 45}, {P_JREFL, 60}, {P_ATDEP, 80}, {P_WET, 30}, {P_DPOS, 1},
                      {P_DDRIVE, 40}, {P_DSQUISH, 30}, {P_DOUT, 70}}},
    {"FREEZE ME", 11, {{P_WET, 85}, {P_SIZE, 80}, {P_DENS, 85}, {P_TRND, 40}, {P_VDEPTH, 25}, {P_STEREO, 80},
                       {P_PMODE, 1}, {P_PRATE, 25}, {P_PDEPTH, 80}, {P_EMIX, 15}, {P_ETIME, 90}}},
    {"SHIMMER", 11, {{P_PITCH, 36}, {P_FDBK, 55}, {P_WET, 60}, {P_DENS, 88}, {P_STEREO, 95}, {P_SIZE, 72},
                     {P_EMIX, 30}, {P_ETIME, 85}, {P_EFB, 45}, {P_ETONE, 80}, {P_EMODE, 1}}},
    {"CHORD CLOUD", 14, {CH(8, 8, 34, 0), {P_PRND, 100}, {P_WET, 70}, {P_DENS, 90}, {P_SIZE, 70}, {P_STEREO, 80},
                         {P_EMIX, 25}, {P_EMODE, 1}, {P_ESYNC, 6}, {P_EFB, 40}}},
    {"MINOR SWARM", 14, {CH(72, 72, 0, 0), {P_PRND, 80}, {P_DENS, 15}, {P_SIZE, 65}, {P_WET, 65}, {P_QUAL, 1},
                         {P_PMODE, 1}, {P_PRATE, 60}, {P_PFB, 40}, {P_STEREO, 70}}},
    {"REVERSE", 9, {{P_SIZE, 6}, {P_DENS, 85}, {P_WET, 70}, {P_TIME, 40}, {P_FDBK, 30}, {P_STEREO, 75},
                    {P_EMIX, 25}, {P_ETIME, 88}, {P_EFB, 40}}},
    {"TAPE LOOP", 9, {{P_QUAL, 3}, {P_SIZE, 100}, {P_TIME, 50}, {P_FDBK, 40}, {P_WET, 55}, {P_NOISE, 50},
                      {P_EMIX, 15}, {P_ETIME, 75}, {P_ETONE, 40}}},
    {"LO-FI GRIT", 10, {{P_QUAL, 2}, {P_DPOS, 2}, {P_DDRIVE, 70}, {P_DSQUISH, 80}, {P_DTONE, 40}, {P_DOUT, 72},
                        {P_DENS, 15}, {P_SIZE, 55}, {P_WET, 60}, {P_STEREO, 60}}},
    {"UNIVIBE", 10, {{P_PMODE, 2}, {P_PDEPTH, 100}, {P_PRATE, 70}, {P_PFB, 60}, {P_PDIFF, 100}, {P_VDEPTH, 25},
                     {P_WET, 30}, {P_EMIX, 25}, {P_ESYNC, 9}, {P_EFB, 30}}},
    {"DUB ECHO", 10, {{P_EMIX, 45}, {P_EMODE, 1}, {P_ESYNC, 8}, {P_EFB, 70}, {P_ETONE, 30}, {P_WET, 25},
                      {P_DPOS, 1}, {P_DDRIVE, 25}, {P_DSQUISH, 20}, {P_DOUT, 69}}},
    {"CLOCK GRAINS", 13, {CH(8, 8, 2, 2), {P_PRND, 100}, {P_SMODE, 2}, {P_SDIV, 3}, {P_DENS, 50}, {P_SIZE, 55},
                          {P_WET, 75}, {P_STEREO, 90}}},
    {"KEY SEEDS", 9, {{P_SMODE, 1}, {P_KPITCH, 100}, {P_DENS, 30}, {P_SIZE, 65}, {P_WET, 75}, {P_STEREO, 90},
                      {P_EMIX, 20}, {P_ETIME, 80}, {P_EFB, 30}}},
    {"SCATTER", 12, {{P_TRND, 90}, {P_SRND, 70}, {P_PRND, 30}, {P_HRND, 60}, {P_DENS, 95}, {P_STEREO, 100},
                     {P_WET, 75}, {P_FDBK, 25}, {P_PMODE, 1}, {P_PRATE, 85}, {P_PFB, 40}, {P_SIZE, 62}}},
    {"DRONE WASH", 17, {{P_ATK, 70}, {P_REL, 70}, {P_SUS, 100}, {P_SIZE, 90}, {P_DENS, 80}, {P_WET, 85},
                        {P_FDBK, 45}, {P_PITCH, 12}, {P_QUAL, 1}, {P_EMIX, 30}, {P_ETIME, 95}, {P_EFB, 60},
                        {P_ETONE, 40}, {P_PMODE, 1}, {P_PRATE, 15}, {P_PDEPTH, 70}, {P_STEREO, 90}}},
};
#undef CH

static struct {
    uint8_t bank[BANK_N];        /* slot 1 as stored (RAM copy) */
    uint8_t cur;                 /* the preset loaded (0..39) */
    uint8_t base[NPRM];          /* its values as loaded: the screen's "*" when the sound differs */
    uint8_t is_new;              /* INIT: the sound is NEW (no preset) */
} dat;

static uint8_t *bank_entry(uint32_t u) { return &dat.bank[2u + u * ENTRY_N]; }
static int user_used(uint32_t u) { return u < NUSER && bank_entry(u)[0] == 1u; }

static void preset_name(char *b, uint32_t p)     /* "F1 BREATHY", "U03 MY FLUTE", "U05 EMPTY" (at least 20 bytes) */
{
    uint32_t k;
    if (p < NFACT) {                             /* "F1 ..", "F16 .." */
        uint32_t n = 0;
        b[n++] = 'F';
        if (p + 1u >= 10u)
            b[n++] = (char)('0' + (p + 1u) / 10u);
        b[n++] = (char)('0' + (p + 1u) % 10u);
        b[n++] = ' ';
        str_cpy(b + n, FACT[p].name, NAME_N + 1u);
        return;
    }
    p -= NFACT;
    b[0] = 'U';
    b[1] = (char)('0' + (p + 1u) / 10u);
    b[2] = (char)('0' + (p + 1u) % 10u);
    b[3] = ' ';
    if (!user_used(p)) {
        str_cpy(b + 4, "EMPTY", 8);
        return;
    }
    for (k = 0; k < NAME_N; k++)
        b[4 + k] = (char)bank_entry(p)[1 + k];
    b[4 + NAME_N] = 0;
    for (k = 4 + NAME_N; k > 4 && b[k - 1] == ' '; k--)   /* (trailing spaces dropped) */
        b[k - 1] = 0;
}

static int sound_changed(void)                   /* the sound differs from the preset loaded */
{
    uint32_t i;
    for (i = 0; i < NPRM; i++)
        if ((PRM[i].flags & PF_SOUND) && prm[i] != dat.base[i])
            return 1;
    return 0;
}

static void snap_base(void)
{
    uint32_t i;
    for (i = 0; i < NPRM; i++)
        dat.base[i] = prm[i];
}

static void sound_defaults(void)                 /* INIT: every sound parameter at its default */
{
    uint32_t i;
    for (i = 0; i < NPRM; i++)
        if (PRM[i].flags & PF_SOUND)
            prm[i] = PRM[i].def;
}

static int preset_load(uint32_t p)               /* 0 loaded; -1 an empty user slot (nothing changed) */
{
    uint32_t i;
    if (p >= NPRESETS)
        return -1;
    if (p < NFACT) {
        sound_defaults();
        for (i = 0; i < FACT[p].n; i++)
            if (FACT[p].set[i][0] < NPRM && prm_ok(FACT[p].set[i][0], FACT[p].set[i][1]))
                prm[FACT[p].set[i][0]] = FACT[p].set[i][1];
    } else {
        const uint8_t *e;
        if (!user_used(p - NFACT))
            return -1;
        e = bank_entry(p - NFACT);
        sound_defaults();
        for (i = 0; i < NPRM; i++)
            if ((PRM[i].flags & PF_SOUND) && prm_ok(i, e[1 + NAME_N + i]))
                prm[i] = e[1 + NAME_N + i];
    }
    dat.cur = (uint8_t)p;
    dat.is_new = 0;
    snap_base();
    return 0;
}

static void bank_load(void)                      /* slot 1 into dat.bank, re-laid at this version's stride */
{
    static uint8_t raw[BANK_N];
    int32_t got;
    uint32_t u, k, nprm, stride;
    memset(dat.bank, 0, sizeof dat.bank);
    dat.bank[0] = DATA_VER;
    dat.bank[1] = NPRM;
    memset(raw, 0, sizeof raw);
    got = store_load(1, APP_ID, raw, sizeof raw);
    if (got < 2 || raw[0] != DATA_VER || raw[1] == 0u || raw[1] > NPRM)
        return;
    nprm = raw[1];
    stride = 1u + NAME_N + nprm;
    for (u = 0; u < NUSER; u++) {
        const uint8_t *s = &raw[2u + u * stride];
        uint8_t *d = bank_entry(u);
        if ((int32_t)(2u + (u + 1u) * stride) > got || s[0] != 1u)
            continue;
        d[0] = 1;
        for (k = 0; k < NAME_N; k++) {           /* the name: printable ASCII, else a space */
            uint8_t c = s[1 + k];
            d[1 + k] = c >= 32u && c < 127u ? c : ' ';
        }
        for (k = 0; k < NPRM; k++)               /* (newer parameters: their defaults; bad values: theirs too) */
            d[1 + NAME_N + k] = k < nprm && prm_ok(k, s[1 + NAME_N + k]) ? s[1 + NAME_N + k] : PRM[k].def;
    }
}

typedef struct {
    uint8_t ver, cur;
    uint8_t p[NPRM];
} set_rec_t;

static void data_load(void)                      /* app_init: the defaults, the settings, the bank, the preset */
{
    set_rec_t r;
    int32_t got;
    uint32_t i, cur = 0;
    prm_defaults();
    memset(&r, 0, sizeof r);
    got = store_load(0, APP_ID, &r, sizeof r);
    if (got >= 2 && r.ver == DATA_VER) {
        for (i = 0; i < NPRM && 2 + (int32_t)i < got; i++)
            if (!(PRM[i].flags & PF_SOUND) && prm_ok(i, r.p[i]))
                prm[i] = r.p[i];
        cur = r.cur < NPRESETS ? r.cur : 0u;
    }
    bank_load();
    if (preset_load(cur))                        /* (an emptied user slot: F1) */
        preset_load(0);
    prm_check();
}

static int settings_save(void)
{
    set_rec_t r;
    uint32_t i;
    r.ver = DATA_VER;
    r.cur = dat.cur;
    for (i = 0; i < NPRM; i++)
        r.p[i] = prm[i];
    return store_save(0, APP_ID, &r, sizeof r);
}

/* the SAVE screen: the sound into user slot u (0..31) with its name; then it is the current preset. 0 = stored */
static int preset_save(uint32_t u, const char *name)
{
    uint8_t *e = bank_entry(u);
    uint32_t k, end = 0;
    if (u >= NUSER)
        return -1;
    e[0] = 1;
    for (k = 0; k < NAME_N; k++) {
        if (name[k] == 0)
            end = 1;
        e[1 + k] = end ? ' ' : (uint8_t)name[k];
    }
    for (k = 0; k < NPRM; k++)
        e[1 + NAME_N + k] = prm[k];
    dat.bank[0] = DATA_VER;
    dat.bank[1] = NPRM;
    if (store_save(1, APP_ID, dat.bank, sizeof dat.bank))
        return -1;
    dat.cur = (uint8_t)(NFACT + u);
    dat.is_new = 0;
    snap_base();
    return settings_save();
}
