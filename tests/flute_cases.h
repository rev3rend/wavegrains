/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 R. Luke DuBois */
/* The cases flute.c is compared on with STK's own Flute (tools/flute_ref.cpp writes tests/flute_ref.h from them,
 * tests/flute_test.c plays them through flute.c): a note, the knobs (params.c's 0..100 values: the same mappings on
 * both sides), no noise, no vibrato, velocity 127 (STK's outputGain_ 1), the tuning correction off. Two windows of
 * each: the onset (FR_W samples from the note-on) and the sustained tone (FR_W from FR_T1). */
#define FR_W 2048
#define FR_T1 16384
#define FR_N 5

typedef struct {
    int note;
    int press, emb, jr, er, damp, atk, dec, sus;   /* P_PRESS P_EMB P_JREFL P_EREFL P_DAMP P_ATK P_DEC P_SUS */
} fr_case_t;

static const fr_case_t FR_CASES[FR_N] = {
    {69, 81, 59, 50, 50, 68, 19, 27, 80},        /* A4, the defaults */
    {60, 70, 40, 50, 50, 68, 19, 27, 80},        /* C4, less pressure, a shorter jet */
    {76, 81, 47, 60, 40, 50, 19, 27, 80},        /* E5, other reflections, a brighter loop */
    {53, 81, 59, 50, 50, 68, 19, 27, 80},        /* F3, the lowest key at the default octave */
    {72, 81, 47, 50, 50, 68, 50, 27, 80},        /* C5, a slower attack (~70 ms) */
};

/* the knobs' mappings (flute.c fl_settings / fl_step, in double here) */
#define FR_PRESS(v) (0.02 * (v))
#define FR_JET(v) (0.05 + 0.0055 * (v))
#define FR_REFL(v) (0.01 * (v))
#define FR_POLE(v) (0.0095 * (v))
#define FR_STEP(v, span) (1.0 / (0.001 * pow(2.0, (span) * 0.01 * (v)) * 44100.0))
