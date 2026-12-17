/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* Every setting (docs/SPEC.md "Pages", "Sound", "MIDI"): one byte each in prm[], its range, its default, the page and
 * knob it sits on, its CC and how the screen shows it. The main loop writes prm[] (the knobs, a preset, a CC through
 * the ISR); the audio ISR reads it (a byte is never torn) and maps it onto the DSP's units in float there (the main
 * loop computes no floats). Sound parameters (PF_SOUND) belong to a preset; the rest are settings (data.c). The ids are
 * stored: append only, never reorder. */
enum {
    P_TIME, P_SIZE, P_PITCH, P_DENS,             /* GRAINS */
    P_SHAPE, P_FDBK, P_WET, P_STEREO,            /* GRAINS 2 */
    P_TRND, P_SRND, P_PRND, P_HRND,              /* RANDOM: TIME, SIZE, PITCH, SHAPE (named by the page: "RANDOM TIME") */
    P_SMODE, P_SDIV, P_KPITCH, P_INPUT,          /* SEED */
    P_PRESS, P_EMB, P_NOISE, P_VELS,             /* FLUTE */
    P_JREFL, P_EREFL, P_DAMP, P_ATDEP,           /* BORE */
    P_ATK, P_DEC, P_SUS, P_REL,                  /* BREATH */
    P_VRATE, P_VDEPTH, P_VDELAY,                 /* VIBRATO */
    P_ARPMODE, P_ARPRATE, P_ARPOCT, P_ARPGATE,   /* ARP */
    P_QUAL,                                      /* the recorder's quality (ALGORITHM) */
    P_TUNE, P_BEND, P_VOL, P_VOICES,             /* GLOBAL */
    P_MCHAN, P_CLKSRC, P_CLKOUT, P_MIDIOUT,      /* MIDI */
    P_TEMPO,                                     /* the internal tempo, BPM (ARP held + PRESETS) */
    P_OCT,                                       /* the keys' octave, 0..4 = -2..+2 */
    P_CHORD,                                     /* the grain chord: OFF / ON (CHORD page) */
    P_CH0, P_CH1, P_CH2, P_CH3, P_CH4, P_CH5, P_CH6,   /* its intervals, -24..+24 semitones: 49 bits, 7 a byte (no
                                                  * page, no CC: set by the keys on the CHORD page) */
    P_DDRIVE, P_DSQUISH, P_DTONE, P_DOUT,        /* DISTORTION (FX 1): the author's gen~ distortion */
    P_DPOS,                                      /* FX SETUP: its insert: OFF / PRE (the flute, before the grains) / POST */
    P_PDEPTH, P_PRATE, P_PFB, P_PDIFF,           /* PHASER: the author's gen~ Phaser2 */
    P_PMODE,                                     /* FX SETUP: OFF / ON / UNIVIBE */
    P_ETIME, P_EFB, P_EMIX, P_ETONE,             /* DELAY: Solinaesque's stereo echo */
    P_EMODE, P_ESYNC,                            /* FX SETUP: STEREO / PING-PONG; FREE or a share of the tempo */
    P_OUTPUT, P_SCROUT,                          /* AUDIO: where the sound goes; the screen on USB channels 3-4 */
    NPRM
};
/* how a value is shown (prm_text, ui.c) */
enum { F_N01, F_ENUM, F_SEMI, F_CENT, F_HZ, F_MS, F_PCT, F_OCTN, F_BPM, F_MCH, F_DENS, F_SIZE, F_TIME, F_X2, F_JET,
       F_NOISE, F_POLE, F_X05, F_VDEP, F_SEC, F_ST, F_INT, F_SQ, F_MHZ, F_DB70, F_PRATE, F_PFB, F_ETIME };
enum { PG_GRAINS, PG_GRAINS2, PG_RANDOM, PG_SEED, PG_CHORD, PG_FLUTE, PG_BORE, PG_BREATH, PG_VIB, PG_ARP, PG_FX,
       PG_PHASER, PG_DELAY, PG_FXS, PG_GLO, PG_MIDI, PG_AUDIO, NPAGES };
enum { OUT_INTERNAL, OUT_USB, OUT_BOTH };   /* P_OUTPUT: the speaker, the USB audio input, both */
#define PF_SOUND 1u              /* a preset's (the rest: the settings record) */

static volatile uint8_t prm[NPRM];

typedef struct {
    const char *name;            /* as on the screen (and spoken, lower case) */
    uint8_t min, max, def, fmt, flags;
    const char *const *names;    /* F_ENUM: the value's names */
} prm_t;

static const char *const SMODE_N[3] = {"FREE", "KEYS", "CLOCK"};
static const char *const SDIV_N[9] = {"1/4", "1/8", "1/16", "1/32", "1/4.", "1/8.", "1/16.", "1/8T", "1/16T"};
static const uint8_t SDIV_TPS[9] = {24, 12, 6, 3, 36, 18, 9, 8, 4};   /* MIDI clock ticks (24 a quarter) a seed */
static const char *const ARPM_N[5] = {"UP", "DOWN", "UP-DOWN", "RANDOM", "PLAYED"};
static const char *const ARPR_N[6] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const char *const ARPO_N[4] = {"1", "2", "3", "4"};
static const char *const QUAL_N[4] = {"HI", "MID", "LO-FI", "TAPE"};
static const char *const CLKSRC_N[3] = {"INTERNAL", "EXTERNAL", "AUTO"};
static const char *const ONOFF_N[2] = {"OFF", "ON"};
static const char *const DPOS_N[3] = {"OFF", "PRE GRAINS", "POST"};
static const char *const PMODE_N[3] = {"OFF", "ON", "UNIVIBE"};
static const char *const EMODE_N[2] = {"STEREO", "PING-PONG"};
static const char *const OUTPUT_N[3] = {"INTERNAL", "USB", "BOTH"};
static const char *const ESYNC_N[11] = {"FREE", "1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4",
                                        "1/4."};
static const uint8_t ESYNC_F24[11] = {0, 3, 4, 6, 8, 9, 12, 16, 18, 24, 36};   /* the time in 24ths of a quarter */
/* the phaser's RATE as Phaser2 has it, 5 Hz x (1 - (1 - v / 100)^(1/8)), milli-Hz (python, rounded): the screen's */
static const uint16_t PRATE_MHZ[101] = {
    0, 6, 13, 19, 25, 32, 39, 45, 52, 59, 65, 72, 79, 86, 93, 101, 108, 115, 123, 130, 138, 145, 153, 161, 169, 177,
    185, 193, 201, 210, 218, 227, 235, 244, 253, 262, 271, 281, 290, 300, 309, 319, 329, 339, 350, 360, 371, 381,
    392, 404, 415, 427, 438, 450, 463, 475, 488, 501, 514, 527, 541, 555, 570, 584, 599, 615, 631, 647, 664, 681,
    699, 717, 736, 755, 775, 796, 817, 839, 862, 886, 911, 937, 965, 993, 1024, 1056, 1089, 1126, 1164, 1206, 1251,
    1300, 1354, 1414, 1482, 1562, 1656, 1774, 1934, 2188, 5000};

#define S PF_SOUND
static const prm_t PRM[NPRM] = {
    [P_TIME] = {"TIME", 0, 100, 30, F_TIME, S, 0},       [P_SIZE] = {"SIZE", 0, 100, 60, F_SIZE, S, 0},
    [P_PITCH] = {"PITCH", 0, 48, 24, F_SEMI, S, 0},      [P_DENS] = {"DENSITY", 0, 100, 80, F_DENS, S, 0},
    [P_SHAPE] = {"SHAPE", 0, 100, 50, F_N01, S, 0},      [P_FDBK] = {"FEEDBACK", 0, 100, 0, F_PCT, S, 0},
    [P_WET] = {"DRY/WET", 0, 100, 50, F_PCT, S, 0},      [P_STEREO] = {"STEREO", 0, 100, 50, F_PCT, S, 0},
    [P_TRND] = {"TIME", 0, 100, 0, F_PCT, S, 0},     [P_SRND] = {"SIZE", 0, 100, 0, F_PCT, S, 0},
    [P_PRND] = {"PITCH", 0, 100, 0, F_PCT, S, 0},    [P_HRND] = {"SHAPE", 0, 100, 0, F_PCT, S, 0},
    [P_SMODE] = {"MODE", 0, 2, 0, F_ENUM, S, SMODE_N},   [P_SDIV] = {"DIVISION", 0, 8, 2, F_ENUM, S, SDIV_N},
    [P_KPITCH] = {"KEY PITCH", 0, 100, 0, F_PCT, S, 0},  [P_INPUT] = {"INPUT", 0, 100, 70, F_PCT, S, 0},
    [P_PRESS] = {"PRESSURE", 0, 100, 81, F_X2, S, 0},    [P_EMB] = {"EMBOUCHURE", 0, 100, 59, F_JET, S, 0},
    [P_NOISE] = {"NOISE", 0, 100, 38, F_NOISE, S, 0},    [P_VELS] = {"VELOCITY", 0, 100, 50, F_PCT, S, 0},
    [P_JREFL] = {"JET REFL", 0, 100, 50, F_N01, S, 0},   [P_EREFL] = {"END REFL", 0, 100, 50, F_N01, S, 0},
    [P_DAMP] = {"DAMP", 0, 100, 68, F_POLE, S, 0},       [P_ATDEP] = {"AT DEPTH", 0, 100, 50, F_X05, S, 0},
    [P_ATK] = {"ATTACK", 0, 100, 19, F_MS, S, 0},        [P_DEC] = {"DECAY", 0, 100, 27, F_MS, S, 0},
    [P_SUS] = {"SUSTAIN", 0, 100, 80, F_N01, S, 0},      [P_REL] = {"RELEASE", 0, 100, 26, F_MS, S, 0},
    [P_VRATE] = {"RATE", 0, 100, 85, F_HZ, S, 0},        [P_VDEPTH] = {"DEPTH", 0, 100, 13, F_VDEP, S, 0},
    [P_VDELAY] = {"DELAY", 0, 100, 0, F_SEC, S, 0},
    [P_ARPMODE] = {"MODE", 0, 4, 0, F_ENUM, S, ARPM_N},  [P_ARPRATE] = {"RATE", 0, 5, 3, F_ENUM, S, ARPR_N},
    [P_ARPOCT] = {"OCTAVES", 0, 3, 0, F_ENUM, S, ARPO_N}, [P_ARPGATE] = {"GATE", 10, 100, 50, F_PCT, S, 0},
    [P_QUAL] = {"QUALITY", 0, 3, 0, F_ENUM, S, QUAL_N},
    [P_TUNE] = {"TUNE", 0, 200, 100, F_CENT, 0, 0},      [P_BEND] = {"BEND RANGE", 0, 12, 2, F_ST, 0, 0},
    [P_VOL] = {"VOLUME", 0, 100, 80, F_PCT, 0, 0},       [P_VOICES] = {"VOICES", 1, 8, 8, F_INT, 0, 0},
    [P_MCHAN] = {"CHANNEL", 0, 16, 0, F_MCH, 0, 0},      [P_CLKSRC] = {"CLOCK", 0, 2, 2, F_ENUM, 0, CLKSRC_N},
    [P_CLKOUT] = {"CLOCK OUT", 0, 1, 1, F_ENUM, 0, ONOFF_N}, [P_MIDIOUT] = {"MIDI OUT", 0, 1, 1, F_ENUM, 0, ONOFF_N},
    [P_TEMPO] = {"TEMPO", 40, 240, 120, F_BPM, 0, 0},
    [P_OCT] = {"OCTAVE", 0, 4, 2, F_OCTN, 0, 0},
    [P_CHORD] = {"CHORD", 0, 1, 0, F_ENUM, S, ONOFF_N},
    [P_CH0] = {"CHORD BITS", 0, 127, 0, F_INT, S, 0}, [P_CH1] = {"CHORD BITS", 0, 127, 0, F_INT, S, 0},
    [P_CH2] = {"CHORD BITS", 0, 127, 0, F_INT, S, 0}, [P_CH3] = {"CHORD BITS", 0, 127, 0, F_INT, S, 0},
    [P_CH4] = {"CHORD BITS", 0, 127, 0, F_INT, S, 0}, [P_CH5] = {"CHORD BITS", 0, 127, 0, F_INT, S, 0},
    [P_CH6] = {"CHORD BITS", 0, 127, 0, F_INT, S, 0},
    [P_DDRIVE] = {"DRIVE", 0, 100, 50, F_N01, S, 0},  [P_DSQUISH] = {"SQUISH", 0, 100, 50, F_SQ, S, 0},
    [P_DTONE] = {"TONE", 20, 80, 50, F_MHZ, S, 0},    [P_DOUT] = {"OUTPUT", 0, 85, 67, F_DB70, S, 0},
    [P_DPOS] = {"DIST INSERT", 0, 2, 0, F_ENUM, S, DPOS_N},
    [P_PDEPTH] = {"DEPTH", 0, 100, 100, F_N01, S, 0},  [P_PRATE] = {"RATE", 0, 100, 10, F_PRATE, S, 0},
    [P_PFB] = {"FEEDBACK", 0, 100, 0, F_PFB, S, 0},    [P_PDIFF] = {"DIFFUSION", 0, 100, 50, F_X2, S, 0},
    [P_PMODE] = {"PHASER", 0, 2, 0, F_ENUM, S, PMODE_N},
    [P_ETIME] = {"TIME", 0, 100, 75, F_ETIME, S, 0},   [P_EFB] = {"FEEDBACK", 0, 95, 30, F_PCT, S, 0},
    [P_EMIX] = {"MIX", 0, 100, 0, F_PCT, S, 0},        [P_ETONE] = {"TONE", 0, 100, 60, F_PCT, S, 0},
    [P_EMODE] = {"DELAY MODE", 0, 1, 0, F_ENUM, S, EMODE_N}, [P_ESYNC] = {"DELAY SYNC", 0, 10, 0, F_ENUM, S, ESYNC_N},
    [P_OUTPUT] = {"OUTPUT", 0, 2, OUT_BOTH, F_ENUM, 0, OUTPUT_N},
    [P_SCROUT] = {"SCREEN OUT", 0, 1, 0, F_ENUM, 0, ONOFF_N},
};

/* the grain chord's intervals (P_CH0..P_CH6): bit i = the interval i - 24 semitones, 7 bits a byte */
#define CH_LO (-24)
#define CH_N 49
static int chord_has(int32_t semis)
{
    int32_t i = semis - CH_LO;
    return i >= 0 && i < CH_N && ((prm[P_CH0 + i / 7] >> (i % 7)) & 1u);
}

static void chord_set(int32_t semis, int on)
{
    int32_t i = semis - CH_LO;
    if (i < 0 || i >= CH_N)
        return;
    if (on)
        prm[P_CH0 + i / 7] = (uint8_t)(prm[P_CH0 + i / 7] | 1u << (i % 7));
    else
        prm[P_CH0 + i / 7] = (uint8_t)(prm[P_CH0 + i / 7] & ~(1u << (i % 7)));
}

static int chord_shift(int32_t semis)            /* the whole chord by semis; 0, or -1 if one would leave -24..+24 */
{
    uint8_t keep[7];
    int32_t i;
    for (i = 0; i < CH_N; i++)
        if (chord_has(i + CH_LO) && (i + semis < 0 || i + semis >= CH_N))
            return -1;
    for (i = 0; i < 7; i++)
        keep[i] = prm[P_CH0 + i];
    for (i = 0; i < 7; i++)
        prm[P_CH0 + i] = 0;
    for (i = 0; i < CH_N; i++)
        if ((keep[i / 7] >> (i % 7)) & 1u)
            chord_set(i + CH_LO + semis, 1);
    return 0;
}

static void chord_clear(void)
{
    uint32_t k;
    for (k = 0; k < 7u; k++)
        prm[P_CH0 + k] = 0;
}
#undef S

/* MIDI CC for each parameter (0: none), in and out: 0..127 onto the parameter's range (prm_from_cc / prm_to_cc).
 * docs/SPEC.md "MIDI": the ADSR 73 75 70 72, vibrato rate / depth 76 77 and the arp 102..106 as in the author's
 * other firmwares; the rest free numbers outside the 32..63 LSB block. GLOBAL, MIDI and AUDIO have none */
static const uint8_t PRM_CC[NPRM] = {
    [P_TIME] = 22, [P_SIZE] = 23, [P_PITCH] = 24, [P_DENS] = 25,
    [P_SHAPE] = 26, [P_FDBK] = 27, [P_WET] = 28, [P_STEREO] = 29,
    [P_TRND] = 85, [P_SRND] = 86, [P_PRND] = 87, [P_HRND] = 88,
    [P_SMODE] = 89, [P_SDIV] = 90, [P_KPITCH] = 110, [P_INPUT] = 111,
    [P_PRESS] = 14, [P_EMB] = 15, [P_NOISE] = 16, [P_VELS] = 17,
    [P_JREFL] = 18, [P_EREFL] = 19, [P_DAMP] = 20, [P_ATDEP] = 21,
    [P_ATK] = 73, [P_DEC] = 75, [P_SUS] = 70, [P_REL] = 72,
    [P_VRATE] = 76, [P_VDEPTH] = 77, [P_VDELAY] = 78,
    [P_ARPMODE] = 102, [P_ARPRATE] = 103, [P_ARPOCT] = 104, [P_ARPGATE] = 105, [P_TEMPO] = 106,
    [P_QUAL] = 9,
    [P_CHORD] = 112,
    [P_DDRIVE] = 113, [P_DSQUISH] = 114, [P_DTONE] = 115, [P_DOUT] = 116, [P_DPOS] = 117,
    [P_PDEPTH] = 95, [P_PRATE] = 12, [P_PFB] = 13, [P_PDIFF] = 30, [P_PMODE] = 31,   /* (95: "effects 5 depth", the
                                                                                     * phaser's in General MIDI) */
    [P_ETIME] = 81, [P_EFB] = 82, [P_EMIX] = 83, [P_ETONE] = 84, [P_EMODE] = 118, [P_ESYNC] = 119,
};
#define CC_MOD 1                 /* the mod wheel: + vibrato depth */
#define CC_SUSTAIN 64            /* the sustain pedal: hold while down */
#define CC_FREEZE 80             /* the switches (>= 64 on) */
#define CC_ARP 107
#define CC_HOLD 108

static uint32_t prm_from_cc(uint32_t id, uint32_t v)   /* 0..127 -> the parameter's range (rounded) */
{
    uint32_t span = (uint32_t)(PRM[id].max - PRM[id].min);
    return PRM[id].min + (v * span + 63u) / 127u;
}

static uint32_t prm_to_cc(uint32_t id)           /* the parameter -> 0..127 (rounded) */
{
    uint32_t span = (uint32_t)(PRM[id].max - PRM[id].min);
    return span ? ((uint32_t)(prm[id] - PRM[id].min) * 127u + span / 2u) / span : 0u;
}

#define NONE 0xFFu
static const char *const PAGE_NAME[NPAGES] = {"GRAINS", "GRAINS 2", "RANDOM", "SEED", "CHORD", "FLUTE", "BORE", "BREATH",
                                              "VIBRATO", "ARP", "DISTORTION", "PHASER", "DELAY", "FX SETUP", "GLOBAL",
                                              "MIDI", "AUDIO"};
static const uint8_t PAGE_KNOB[NPAGES][4] = {
    {P_TIME, P_SIZE, P_PITCH, P_DENS},      {P_SHAPE, P_FDBK, P_WET, P_STEREO},  {P_TRND, P_SRND, P_PRND, P_HRND},
    {P_SMODE, P_SDIV, P_KPITCH, P_INPUT},   {P_CHORD, NONE, NONE, NONE},        /* (CHORD: KNOB 2, 3 in ui.c) */         {P_PRESS, P_EMB, P_NOISE, P_VELS},   {P_JREFL, P_EREFL, P_DAMP, P_ATDEP},
    {P_ATK, P_DEC, P_SUS, P_REL},           {P_VRATE, P_VDEPTH, P_VDELAY, NONE},
    {P_ARPMODE, P_ARPRATE, P_ARPOCT, P_ARPGATE}, {P_DDRIVE, P_DSQUISH, P_DTONE, P_DOUT},
    {P_PDEPTH, P_PRATE, P_PFB, P_PDIFF},    {P_ETIME, P_EFB, P_EMIX, P_ETONE},   {P_DPOS, P_PMODE, P_EMODE, P_ESYNC},
    {P_TUNE, P_BEND, P_VOL, P_VOICES},      {P_MCHAN, P_CLKSRC, P_CLKOUT, P_MIDIOUT},
    {P_OUTPUT, P_SCROUT, NONE, NONE}};
#define GRAIN_PAGE(p) ((p) <= PG_RANDOM)   /* the pages with the big buffer strip */

static void prm_defaults(void)
{
    uint32_t i;
    for (i = 0; i < NPRM; i++)
        prm[i] = PRM[i].def;
}

static int prm_ok(uint32_t id, uint32_t v) { return v >= PRM[id].min && v <= PRM[id].max; }

static void prm_check(void)                      /* every value within its range (a loaded record, a bug) */
{
    uint32_t i;
    for (i = 0; i < NPRM; i++)
        if (!prm_ok(i, prm[i]))
            prm[i] = PRM[i].def;
}

/* ---- the values as the screen shows them (main loop, integers only) ---- */
/* the exponential ranges in integers: lo x (hi / lo)^(v / 100), from a 2^(k / 100) table (k 0..99) and shifts */
static const uint16_t EXP2_100[100] = {     /* 2^(k / 100) x 32768 (python, rounded) */
    32768, 32996, 33225, 33457, 33689, 33924, 34160, 34397, 34636, 34877, 35120, 35364, 35610, 35858, 36107, 36358,
    36611, 36866, 37122, 37381, 37641, 37902, 38166, 38431, 38699, 38968, 39239, 39512, 39787, 40063, 40342, 40623,
    40905, 41190, 41476, 41765, 42055, 42348, 42642, 42939, 43238, 43538, 43841, 44146, 44453, 44762, 45074, 45387,
    45703, 46021, 46341, 46663, 46988, 47315, 47644, 47975, 48309, 48645, 48983, 49324, 49667, 50012, 50360, 50711,
    51063, 51419, 51776, 52136, 52499, 52864, 53232, 53602, 53975, 54350, 54728, 55109, 55492, 55878, 56267, 56658,
    57052, 57449, 57849, 58251, 58656, 59064, 59475, 59889, 60305, 60725, 61147, 61573, 62001, 62432, 62866, 63304,
    63744, 64187, 64634, 65083};

static uint32_t exp2_q(uint32_t x100, uint32_t base)   /* base x 2^(x100 / 100) (integers) */
{
    uint32_t oct = x100 / 100u, v = base;
    v = (uint32_t)(((uint64_t)v * EXP2_100[x100 % 100u]) >> 15);
    while (oct--)
        v <<= 1;
    return v;
}

/* the units (the ISR's float maps in sound.c / flute.c follow the same formulas):
 *   ATTACK / DECAY 1 ms x 5000^(v/100) (log2 5000 = 12.288), RELEASE 1 ms x 8000^(v/100) (12.966)
 *   vibrato RATE 0.1 Hz x 120^(v/100) (log2 120 = 6.907)
 *   SIZE and DENSITY: Beads' curves (ui.c grain_ms, dens_mhz; rec.c)
 *   TIME 0..100 % of the buffer behind the write head */
static uint32_t env_ms(uint32_t v, int rel) { return exp2_q(v * (rel ? 12966u : 12288u) / 1000u, 1000u) / 1000u; }
static uint32_t vrate_mhz(uint32_t v) { return exp2_q(v * 6907u / 1000u, 100u); }   /* (milli-Hz) */
