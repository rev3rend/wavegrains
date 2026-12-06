/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* What is kept (docs/SPEC.md "What is stored"), in the store under APP_ID:
 *   slot 0  the settings: a version byte, the current preset, then prm[] in id order (only the settings, the
 *           parameters without PF_SOUND, are taken from it: the sound comes from the preset)
 *   slot 1  the user presets U01..U32: a version byte, the parameter count it was written with (nprm), then 32 entries
 *           of {used, a 12-character name, prm[0..nprm)}; an older record (fewer parameters) leaves the newer ones at
 *           their defaults. Only the PF_SOUND parameters of an entry are used.
 * The factory presets F1..F8 are in flash: the defaults with a few values set. Every loaded value is checked (another
 * firmware's data, a damaged copy, a future version's values). SAVE stores both records (a preset and the settings).
 * Presets are numbered 0..39: F1..F8 then U01..U32. */
#define DATA_VER 1u
#define NFACT 8u
#define NUSER 32u
#define NPRESETS (NFACT + NUSER)
#define NAME_N 12u
#define ENTRY_N (1u + NAME_N + NPRM)
#define BANK_N (2u + NUSER * ENTRY_N)

typedef struct {
    const char *name;
    uint8_t n;
    uint8_t set[10][2];          /* {id, value} over the defaults */
} fact_t;

static const fact_t FACT[NFACT] = {             /* (SIZE, DENSITY: Beads' curves; SIZE 100: the delay) */
    {"BREATHY", 3, {{P_NOISE, 70}, {P_WET, 30}, {P_TIME, 20}}},
    {"OVERBLOWN", 4, {{P_PRESS, 95}, {P_EMB, 40}, {P_WET, 25}, {P_JREFL, 60}}},
    {"CLOUD", 7, {{P_DENS, 90}, {P_SIZE, 70}, {P_WET, 70}, {P_TRND, 50}, {P_FDBK, 30}, {P_STEREO, 80}, {P_SHAPE, 50}}},
    {"FROZEN CHOIR", 5, {{P_WET, 85}, {P_SIZE, 72}, {P_DENS, 85}, {P_VDEPTH, 25}, {P_TRND, 30}}},
    {"SHIMMER", 6, {{P_PITCH, 36}, {P_FDBK, 50}, {P_WET, 60}, {P_DENS, 85}, {P_STEREO, 90}, {P_SIZE, 65}}},
    {"TAPE LOOP", 5, {{P_QUAL, 3}, {P_TIME, 60}, {P_FDBK, 40}, {P_WET, 55}, {P_SIZE, 100}}},
    {"SCATTER", 6, {{P_SMODE, 1}, {P_TRND, 80}, {P_PRND, 40}, {P_WET, 60}, {P_DENS, 70}, {P_SRND, 40}}},
    {"DELAY", 4, {{P_TIME, 25}, {P_FDBK, 45}, {P_WET, 40}, {P_SIZE, 100}}},
};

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
    if (p < NFACT) {
        b[0] = 'F';
        b[1] = (char)('1' + p);
        b[2] = ' ';
        str_cpy(b + 3, FACT[p].name, NAME_N + 1u);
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
