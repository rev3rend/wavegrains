/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The test signal and cases for the distortion (fx.c) against the author's gen~ export (tools/dist_ref.cpp writes
 * tests/dist_ref.h; tests/dist_test.c compares): two tones and a little noise, swelling from -60 dB to +3.5 dB so every
 * threshold is crossed. The cases are on params.c's grid (DRIVE v / 100, SQUISH 1 + 0.04 v, TONE the note, OUTPUT
 * v - 70 dB), so both sides get the same values. */
#define DSIG_N 6144
#define DSIG_SR 44100.0
#define DSIG_NCASES 4

typedef struct {
    const char *name;
    int drive, squish, tone, out;                /* P_DDRIVE P_DSQUISH P_DTONE P_DOUT */
} dsig_case_t;

static const dsig_case_t DSIG_CASES[DSIG_NCASES] = {
    {"MID", 50, 50, 50, 70},                     /* the defaults' neighbourhood: 0.5, 3:1, 147 Hz, 0 dB */
    {"CLEAN", 0, 0, 20, 70},                     /* drive 0, 1:1: the filter's sum only */
    {"HARD", 100, 100, 80, 50},                  /* -70 dB threshold, 5:1, 831 Hz, -20 dB */
    {"WARM", 80, 25, 35, 76},                    /* 0.8, 2:1, 61.7 Hz, +6 dB */
};

static double dsig(int i)                        /* the input, sample i */
{
    static unsigned rng = 22222u;
    double t = i / DSIG_SR, env = pow(10.0, (-60.0 + 63.5 * i / (double)DSIG_N) / 20.0);
    if (i == 0)
        rng = 22222u;
    rng = rng * 1664525u + 1013904223u;
    return env * (0.6 * sin(2.0 * 3.141592653589793 * 110.0 * t) + 0.3 * sin(2.0 * 3.141592653589793 * 1234.0 * t) +
                  0.1 * ((double)(rng >> 8) / 8388608.0 - 1.0));
}
