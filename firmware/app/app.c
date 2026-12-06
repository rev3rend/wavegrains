/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 M-Vave-OP1 contributors
 * Copyright (C) 2026 R. Luke DuBois */
/* Wavegrains (docs/SPEC.md): an 8-voice physical-model flute (STK's Flute) feeding a granular sampler after Mutable
 * Instruments' Beads. v0.1 is the skeleton (milestone 1): every control and page wired, the flute playing, the
 * recorder running with Beads' delay mode as its read side, the presets and settings kept; the grains' engine, the
 * quality modes and the effects come in the next milestones. The app contract's five hooks (app.h) and the parts, in
 * dependency order:
 *   params.c  every setting: ranges, defaults, pages, CCs, the units shown
 *   seq.c     hold, the arpeggiator, the transport and MIDI clock, the seeding clock, MIDI out (Blue Vocoder's)
 *   rec.c     the recorder (a circular buffer in the pool) and the grains (after Beads); the seeds
 *   flute.c   the flute: STK's jet / bore waveguide x 8 voices, the notes, MIDI in (float on the FPU)
 *   fx.c      the effects: DISTORTION (the author's gen~ distortion), its insert (PRE / POST)
 *   sound.c   the audio ISR: MIDI, the flute, the recorder, DRY/WET, the output
 *   data.c    the settings record, the factory and user presets
 *   ui.c      the panel: pages, the buffer strip, the SAVE screen, controls, LEDs, lazy drawing
 *   sr.c      the screen reader link (the fm1-reader protocol): SysEx in and out, never blocking
 *   speak.c   what the screen reader says: what changed on the screen, in full words */
#ifndef APP_NAME
#define APP_NAME "WAVEGRAINS"
#endif
#ifndef APP_VERSION
#define APP_VERSION "v0.1"       /* build.py --release X.Y */
#endif
#define APP_ID 0x62879383u       /* this app's records in the store (store.c): every app its own (setup/new_project.py
                                  * drew it), so another firmware's data in the same flash reads as empty */
#ifndef FM1_HOST
#define FM1_HOST 0               /* 1 on the host platform (tests/host_platform.h): the host tests, the emulator */
#endif

#include "params.c"
#include "seq.c"
#include "rec.c"
#include "flute.c"
#include "fx.c"
#include "sound.c"
#include "data.c"
#include "ui.c"
#include "sr.c"
#include "speak.c"

static void app_init(void)
{
    rec_init();
    data_load();
    ui_init();
    ui_draw();
}

static void app_frame(void)
{
    ui_frame();
    speak_frame();                               /* (speak.c: what changed, to a listening screen reader) */
}

static void app_sysex(void)                      /* the screen reader's frames; the rest stays for the update entry */
{
    const uint8_t *p;
    uint32_t n;
    if (ota_frame_get(&p, &n) && sr_frame(p, n, fm1_ms))
        ota_frame_done();
}

static void app_audio(int32_t *out, uint32_t n) { snd_block(out, n); }

static void app_audio_stop(void)
{
    fl.stop_req = 1;
    snd.stopped = 1;
}

static const char *app_fault_name(void) { return APP_NAME " CRASH"; }
