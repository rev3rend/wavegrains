/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The test signal and cases for the PHASER (fx.c ph_run) against the author's gen~ Phaser2 export (tools/phaser_ref.cpp
 * writes tests/phaser_ref.h; tests/phaser_test.c compares): two tones and noise at a steady level, swelling for the
 * UNIVIBE case so its level follower moves; samples PSIG_A .. PSIG_A + PSIG_W of both outputs are compared (after the
 * patch's ~30 Hz control smoothers have settled). The cases' controls are on params.c's grid. */
#define PSIG_N 8192
#define PSIG_A 2048
#define PSIG_W 3072
#define PSIG_SR 44100.0
#define PSIG_NCASES 4

typedef struct {
    const char *name;
    int depth, rate, fb, diff, univibe;          /* P_PDEPTH P_PRATE P_PFB P_PDIFF (0..100), UNIVIBE */
} psig_case_t;

static const psig_case_t PSIG_CASES[PSIG_NCASES] = {
    {"SLOW", 100, 10, 0, 50, 0},                 /* the defaults: 0.04 Hz, feedback 0.5, diffusion 1 */
    {"FAST", 70, 90, 80, 100, 0},                /* 2.2 Hz, feedback 0.89, diffusion 2 */
    {"VIBE", 100, 60, 40, 25, 1},                /* UNIVIBE: the depth follows the level */
    {"DEEP", 50, 98, 100, 0, 0},                 /* 2.2 Hz, feedback 0.99, no diffusion */
};

static double psig(int i)                        /* the input, sample i */
{
    static unsigned rng = 33333u;
    double t = i / PSIG_SR, env = 0.3 + 0.2 * sin(2.0 * 3.141592653589793 * 3.0 * t);
    if (i == 0)
        rng = 33333u;
    rng = rng * 1664525u + 1013904223u;
    return env * (0.5 * sin(2.0 * 3.141592653589793 * 220.0 * t) + 0.3 * sin(2.0 * 3.141592653589793 * 1650.0 * t) +
                  0.2 * ((double)(rng >> 8) / 8388608.0 - 1.0));
}
