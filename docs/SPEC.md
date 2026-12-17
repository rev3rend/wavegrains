# Wavegrains: specification

Version 1.0 (released 2026-12-07) · R. Luke DuBois

## What it is

Wavegrains is a polyphonic physical-model flute feeding a granular sampler, for the M-VAVE FM-1. Two systems in
series:

1. **The flute:** 8 voices of the CCRMA STK `Flute` model (Perry Cook's jet / bore waveguide), played by the keys and
   by MIDI. Every parameter of the model is on a knob: breath pressure, embouchure (jet delay), breath noise, the jet
   and end reflections, the loop filter, vibrato, and a per-note breath envelope. Velocity and aftertouch add
   pressure, so overblowing into higher registers can be played.
2. **The grains:** the 8 voices are mixed and recorded continuously into a buffer, as with the audio input of Mutable
   Instruments' Beads. Grains read from that buffer with Beads' controls: TIME, SIZE, PITCH, SHAPE, DENSITY, their
   randomization, FEEDBACK, DRY/WET and stereo spread. FREEZE stops the recording. Four quality modes trade
   fidelity for buffer length. With SIZE fully clockwise it becomes a delay / looper. Grains can also be
   seeded by the keys or by the clock.

The output is stereo, through three effects: a distortion (the author's gen~ patch) on the flute before the grains
or on the output, then a phaser (the author's gen~ Phaser2), then a stereo delay that can ping-pong. It has an
arpeggiator and hold, 16 factory presets and 16 user presets, a full MIDI implementation (a CC for every parameter, in
and out; program change; pitch bend; aftertouch; clock and transport), and accessibility in the manner of the
author's other FM-1 firmwares: the FM-1 Screen Reader protocol and a SynthAccess MIDItoSpeech JSON sidecar. The
project ends with a GitHub Pages site carrying the browser emulator and the web installer.

The FM-1 has no audio input: the flute is the only source the grains hear.

Sources (reimplemented in C for the FM-1, not vendored; both MIT-style licensed, credited in LICENSING.md):

- STK: https://github.com/thestk/stk, `Flute` (https://ccrma.stanford.edu/software/stk/classstk_1_1Flute.html) and
  what it uses (`DelayL`, `OnePole`, `PoleZero`, `JetTable`, `Noise`, `SineWave`, `ADSR`).
- Beads: https://github.com/pichenettes/eurorack/tree/master/beads, its manual
  https://pichenettes.github.io/mutable-instruments-documentation/modules/beads/.

## Controls

The keys play the flute in every mode (except on the SAVE screen's name field). Pages open with their printed
buttons; KNOB 1..4 always edit the four parameters of the page on screen.

| Control | Action | What it does |
| --- | --- | --- |
| 27 keys (F3..G5) | press / release | Flute note on / off at the octave shift, velocity 100 (the arp's input with ARP on). In SEED KEYS mode a note-on also seeds a grain |
| OCT− / OCT+ | press | Octave shift −2..+2 |
| OCT− + OCT+ | hold 5 s | Reserved by the platform (recovery) |
| HOME | press | GRAINS page; pressed again: GRAINS 2, then RANDOM, then GRAINS |
| HOME | hold ≥ 0.5 s | Revert: the stored preset again (`*` on screen shows the sound differs from it) |
| EDIT | press; again | FLUTE page; again: BORE page |
| ENV | press | BREATH page (the per-note breath envelope) |
| LFO | press | VIBRATO page |
| SCL | press; again | SEED page (what triggers grains); again: CHORD page (the grain chord) |
| 27 keys on the CHORD page | hold | Set the grain chord instead of playing: a chord pressed after every key was up replaces it, keys added while held join it; C4 = 0, G4 = +7 (OCT− / OCT+ there move the keys by octaves, ±2, for higher or lower chord notes, instead of the
flute's octave); turns the chord on. The flute's keys are silent there (MIDI notes still play) |
| FX | press; again | DISTORTION, then PHASER, DELAY, FX SETUP (the inserts and modes), round |
| GLO | press; again | GLOBAL page; again: MIDI page; again: AUDIO page |
| ARP | tap | Arpeggiator on / off |
| ARP | hold ≥ 0.5 s | ARP page; with ARP held, PRESETS sets the tempo |
| SEQ | press | Hold (latch) on / off: released keys keep sounding until hold is off or a new chord is played |
| REC | press | FREEZE on / off: the recorder stops writing; grains keep reading the frozen buffer. REC's LED lit while frozen |
| PLAY | press | Transport run / stop: MIDI Start / Stop and clock out (CLOCK OUT on); the arp and CLOCK seeding step on its ticks. While following an incoming clock: stops / continues them, sends nothing, LED blinks |
| SAVE | tap | SAVE screen (below) |
| SAVE | hold ≥ 0.5 s | INIT: a plain sound (as the defaults below), shown as NEW |
| SAVE screen | PRESETS / KNOB 1..3 / SAVE | PRESETS: the user slot U01..U16. KNOB 1: the name's cursor, KNOB 2: its letter, KNOB 3: clear. SAVE stores; any other button cancels |
| SELECT | turn | Next / previous page: GRAINS, GRAINS 2, RANDOM, SEED, CHORD, FLUTE, BORE, BREATH, VIBRATO, ARP, FX, GLOBAL, MIDI, AUDIO |
| ALGORITHM | turn | Recorder quality: HI, MID, LO-FI, TAPE (below) |
| PRESETS | turn | Browse presets F1..F16, U01..U16; loads on turn. With ARP held: the tempo 40..240 BPM |
| KNOB 1..4 | turn | The four parameters of the page on screen |
| MASTER pot | turn | Output level (read by the app, smoothed) |

### Pages

| Page | KNOB 1 | KNOB 2 | KNOB 3 | KNOB 4 |
| --- | --- | --- | --- | --- |
| GRAINS (home) | TIME | SIZE | PITCH | DENSITY |
| GRAINS 2 | SHAPE | FEEDBACK | DRY/WET | STEREO |
| RANDOM | TIME (random amount) | SIZE | PITCH | SHAPE |
| SEED | MODE (FREE / KEYS / CLOCK) | DIVISION | KEY PITCH | INPUT |
| CHORD | CHORD (OFF / ON) | TRANSPOSE: the chord by semitones (while every note stays within ±24) | CLEAR (any turn) | — |
| FLUTE | PRESSURE | EMBOUCHURE | NOISE | VELOCITY |
| BORE | JET REFL | END REFL | DAMP | AT DEPTH |
| BREATH | ATTACK | DECAY | SUSTAIN | RELEASE |
| VIBRATO | RATE | DEPTH | DELAY | — |
| ARP | MODE | RATE | OCTAVES | GATE |
| DISTORTION | DRIVE | SQUISH | TONE | OUTPUT |
| PHASER | DEPTH | RATE | FEEDBACK | DIFFUSION |
| DELAY | TIME | FEEDBACK | MIX | TONE |
| FX SETUP | DIST INSERT (OFF / PRE GRAINS / POST) | PHASER (OFF / ON / UNIVIBE) | DELAY MODE (STEREO / PING-PONG) | DELAY SYNC (FREE, 1/32 .. 1/4.) |
| GLOBAL | TUNE | BEND RANGE | VOLUME | VOICES (1..8) |
| MIDI | CHANNEL (OMNI, 1..16) | CLOCK (INT / EXT / AUTO) | CLOCK OUT | MIDI OUT |
| AUDIO | OUTPUT (INTERNAL / USB / BOTH) | SCREEN OUT (OFF / ON) | | |

## Screens

240 × 240, dark: near-black background, teal / sea-green text and bars, a pale aqua accent for what is live (the
write head, active grains, FREEZE), dim green-grey for inactive parts. Every screen is drawn lazily (a signature per
screen, redrawn only on change; the buffer strip by columns).

### GRAINS (home), GRAINS 2, RANDOM

- Top bar: WAVEGRAINS (medium font: the large one would leave no room), the preset (`F1 BREATHY` / `U03 NAME`,
  `*` if changed; `NEW` after INIT). A page bar below: the page and its number (`GRAINS 1/12`), FROZEN, the quality.
- **The buffer strip** (full width, 78 px high): the recorder's buffer as one column per 410 samples, its peak on a
  square-root scale (the shape of the notes), the write head as a vertical ACCENT line (still while frozen), the read
  head as ticks, a frozen loop's window shaded. Drawn by columns: only those that changed (~2 a frame). Every live
  grain as a marker at its read position (milestone 3).
- The page's four values as labelled bars (KNOB 1..4).
- Status row: FREEZE, HOLD, ARP, the voices (`V 3/8`: sounding / VOICES), the octave. Load row: CPU (the audio
  ISR's share, red over 80 %), `SEED FREE / KEYS / CLOCK` (lit a moment per seed), the clock (INT / RUN / EXT), the
  output's meter. Parameters not audible yet are drawn DIM, and the page's hint says `DIM: SOON`.
- At power-on the footer shows `WAVEGRAINS v1.0` for 3 s; then hints, or for 2 s what just happened.

### The other pages

The page bar, a small buffer strip (28 px) so the recorder stays visible, the four values as labelled bars with their
units ("EMBOUCHURE 0.37", "ATTACK 120 MS", "DIVISION 1/16T"; centred bars for PITCH, DENSITY, TUNE), the status and
load rows.

### SAVE

The target slot (`INTO U03 EMPTY` / `REPLACES U03 NAME`), the name (12 characters: space A..Z 0..9 - .; drawn in the
medium font, which has Z) in cells with its cursor, the hints. It starts from the current preset's name.

## Sound

Sample rate: the FM-1's (~44.1 kHz). Single-precision float on the FPU. Stereo out.

### The flute (8 voices)

A port of STK 5.0.1's `Flute::tick`, per voice (checked against STK itself: `tests/flute_test.c`, below):

- breath = the breath envelope × PRESSURE × (1 + velocity and aftertouch terms) × (1 + NOISE × white noise) +
  vibrato;
- the bore's output through the loop filter (`OnePole`, DAMP), pressure difference = breath − JET REFL × that,
  through the jet delay (length = EMBOUCHURE × the bore delay), `JetTable` (x³ − x, clipped to ±1), DC-blocked
  (`PoleZero`; after the jet as STK has had it since 2020: the skeleton blocked the reflection, as older STK did),
  + END REFL × the filtered bore output, into the bore delay (`DelayL`, linear interpolation, its length from the
  note's frequency and the bend, minus the loop filter's phase delay, computed accurately: a 2 % error there moves a
  note's onset away from STK's);
- out: the bore delay's output × 0.3 (STK's scaling), × velocity / 127 (STK's output gain).
- **Release** (found in the build): with JET REFL + END REFL = 1 STK's loop gain stays ~1 once the breath stops (the
  jet table's slope is −1 at 0), so a low note rang on for seconds. While released, the bore loses 0.99896 a sample
  (applied once a pass round the loop): every note dies −80 dB ~0.2 s after its breath.
- **Against STK** (milestone 2, 2026-12-05): `tools/gen_flute_ref.sh` builds STK 5.0.1's own `Flute` (double
  precision) and writes `tests/flute_ref.h` for five cases (`tests/flute_cases.h`: notes F3..E5, other pressures,
  jets, reflections, attacks); `tests/flute_test.c` plays them through `flute.c` (float, the tuning correction off):
  the onsets agree within 5 % of the peak (A4, C4: 1e-4; correlation ≥ 0.9999), the sustained tones in pitch (within
  0.8 cents), level (0.00 dB) and shape (correlation ≥ 0.9998). Breaking the jet table, moving the DC blocker or a 2 %
  error in the phase delay each fail it.
- **Register:** EMBOUCHURE decides it, as on a real flute. With STK 5.0.1's model 0.37 (the default, knob 59; STK's
  own 0.32 overblows many low notes to the twelfth) keeps every note from C3 to G#6 on its fundamental; A#2 and below
  may overblow, A6 and above leave the model's range. A note takes ~0.2..0.4 s to speak (the jet's oscillation
  builds up).
- **Tuning** (measured on the host): the bare model runs up to ~20 cents flat around C5, less towards both ends, and
  ~4 cents flatter per EMBOUCHURE step; a fitted correction (−20 + 0.052 (note − 72)² cents, plus the EMBOUCHURE term)
  keeps F#3..E6 within ±2 cents and C3..G#6 within ~10, at any EMBOUCHURE: it changes the timbre and the register,
  not the pitch. DAMP moves the pitch a little (TUNE corrects).
- **Level:** the voices' sum × 0.6 before VOLUME: one voice peaks ~−14.5 dBFS (velocity 100, VOLUME 80 %), a
  four-note chord reaches the soft clip's knee (−6 dBFS), eight go into it gently. (At 1.0 a four-note chord spent
  25 % of its time in the knee.)

Parameters (knob 0..1 mapped onto the range; defaults are STK's where it has them):

| Parameter | Range | Default | STK |
| --- | --- | --- | --- |
| PRESSURE | 0..2 (the breath envelope's peak) | 1.62 | `maxPressure_` (STK: 1.3 / 0.8 at full amplitude) |
| EMBOUCHURE | jet delay 0.05..0.60 of the bore | 0.37 (register, above) | `setJetDelay` (control 2) |
| NOISE | 0..0.4 | 0.15 | `noiseGain` (control 4) |
| VELOCITY | velocity's share of the pressure: × (1 + 0.5 × VELOCITY × (vel − 100) / 100) | 50 % | — |
| JET REFL | 0..1 | 0.5 | `setJetReflection` |
| END REFL | 0..1 | 0.5 | `setEndReflection` |
| DAMP | loop filter pole 0..0.95 | 0.65 | `filter_.setPole(0.7 − 0.1 × 22050 / FS)` |
| AT DEPTH | aftertouch → pressure 0..+0.5 | 0.25 | — |
| ATTACK / DECAY | 1 ms..5 s (linear, STK's ADSR) | 5 ms / 10 ms | `adsr_` |
| SUSTAIN | 0..1 of the peak | 0.8 | |
| RELEASE | 1 ms..8 s | 10 ms | |
| VIB RATE | 0.1..12 Hz (exponential) | 5.9 Hz | control 11 |
| VIB DEPTH | 0..0.4 of the breath (+ 0.2 with the mod wheel) | 0.05 | control 1 (`vibratoGain_`) |
| VIB DELAY | 0..2 s fade-in | 0 | — |
| TUNE | ±100 cents | 0 | |
| BEND RANGE | 0..12 semitones | 2 | |
| VOICES | 1..8 | 8 | |

- Voice allocation: a free voice, or the oldest. A voice ends (and costs nothing) when its breath has released and
  its output has stayed below −80 dB for 50 ms. A stolen voice fades out over 2 ms first. Only a note new this block
  takes a voice: a held note that lost its voice to a newer one stays silent (found in the build: with VOICES 1 and
  two notes held they stole the voice from each other every block and neither spoke).
- Delay lines: the bore 1024, the jet 512 samples a voice (C2, MIDI 36, the lowest; halved 2026-12-07 for the delay), 48 KB of pool.
- The 8 voices are summed (with the GLOBAL VOLUME, a soft clip above −6 dBFS) into the recorder and the dry path
  (mono; the grains make the stereo).

### The grains (after Beads)

- **Recorder:** the flute's mix into a circular buffer, always writing unless FREEZE. INPUT is the recording gain
  (Beads' input level).
- **Quality** (ALGORITHM; milestone 4, built 2026-12-06), Beads' four media in the same 192 KB of pool:

  | Mode | Rate | Stored as | Length | Beads | Feedback (smoothing, soft limit) |
  | --- | --- | --- | --- | --- | --- |
  | HI | 44.1 kHz | 16-bit | 2.23 s | clean digital | 0.999, none |
  | MID | 22.05 kHz | 12-bit (in 16) | 4.46 s | vintage digital | 0.9, 1.3 |
  | LO-FI | 22.05 kHz | 8-bit µ-law (G.711) | 8.93 s | clean tape | 0.75, 1.75 |
  | TAPE | 22.05 kHz | 8-bit µ-law; the input saturated; wow & flutter on the wet signal | 8.93 s | dirty tape | 0.75, 1.75 |

  At 22.05 kHz the whole engine (writing, grains, delay, feedback, the density's and envelopes' timing) runs at half
  the rate between a 4-pole Butterworth low-pass at 9 kHz before taking every other sample and the same after (zeros
  between, × 2): MID's top is softened (a 15 kHz tone 31 dB under HI's). TAPE's wow & flutter: a short delay moving
  0.55 Hz ± 60 samples, 6.3 Hz ± 3, and a slow random drift (~20 cents of wander, measured). A change of mode clears
  the buffer (µ-law's silence is 0xFF) and ends every grain. The page bar shows the mode and its length ("LO-FI
  8.9S"); TIME's milliseconds follow the mode. Tested: each mode's storage and rate, the grains reading A4 back at
  440 Hz (within 3 cents) in each, MID's softened top, µ-law's round trip, TAPE's wander (LO-FI 0.1 cents); three
  mutations (MID at full rate, no wow, no rate filter) each fail.
- **Grains** (milestone 3, 2026-12-05: ported from Beads' source, MIT; `firmware/app/rec.c`): up to 32 at once (as Beads; measured on the unit: 16 grains and eight voices peak at CPU 35 %, 32 grains the same, ~35 %),
  each a read head with its own position, speed, envelope and pan; Hermite interpolation; level 1 / √(grains + 1);
  faded within 256 samples of the write head and stopped where it would cross it (Beads' STOP policy). A new grain
  takes the one with the least left, and the next few are faded quickly (5 ms, the gap between grains, 100 ms:
  Beads' scheduler), so stealing does not break the texture. The knobs, each randomized per grain by the RANDOM page
  (Beads' attenuverters with nothing patched: a uniform random value blended in by the amount):
  - TIME: how far behind the write head a grain starts (0..the whole buffer).
  - SIZE: Beads' curve: the lower third plays grains **backwards** (long at 0, shortest at a third), then forwards
    from ~8 ms to ~4 s (clamped by the buffer); fully clockwise (100) is the **delay mode** (below). The screen shows
    "REV 120 MS", "95 MS", "DELAY".
  - PITCH: −24..+24 semitones (PITCH RND: ± 24 × the amount).
  - SHAPE: Beads' grain envelope: square, decay, bell, reverse ramp (attack / sustain / release with smoothness).
  - DENSITY: Beads' trigger generator: **counter-clockwise from the centre regular** grains (0.6 Hz near the centre,
    130 Hz fully left), **clockwise random** ones (Poisson-like, up to 65 Hz), none in the middle (48..52). The screen
    shows "REG 14.2" / "RND 7.11" (grains a second).
  - STEREO: each grain's random pan, its spread × the grains sounding (Beads' pan spread, scaled by the knob; 0: all
    in the middle).
- **Delay mode** (SIZE fully clockwise, entered and left over 1.5 s with Beads' hysteresis and wet fade): the
  buffer TIME behind the write head (32 samples .. the buffer); frozen, a loop of TIME's length. (Beads' delay mode
  is a multi-tap delay tied to DENSITY and its clock; the FM-1's is a single tap for now.)
- **FEEDBACK:** Beads' 16-bit path: the wet output, DC-blocked (40 Hz) and smoothed, back into the input at
  FEEDBACK² × 3 (grains) or × 1.5 (delay), then Beads' input limiter (peaks above 0.95 held down): it rings and
  self-oscillates, the buffer hardly clips (tested driven hard: 61 samples of 98 400; without the limiter 84 000).
  One block late (32 samples; grains never read that close to the write head).
- **DRY/WET** (GRAINS 2, KNOB 3; CC 28): the raw flute against the grains, Beads' curves: dry (1 − m)(1 + m) × 0.75,
  wet m (2 − m) × 1.5 (the grains' 1 / √n levels made up).
- Output: stereo (the flute in the middle, the grains panned), soft-clipped, × MASTER.
- **Tested** (`tests/app_test.c`): no grains at the centre; 14.1 grains a second at DENSITY 20, ~7 at 80; never
  more than 32; a recorded note read back after it ended; PITCH +12 an octave up (879.7 Hz from A4); backwards in
  SIZE's lower third; STEREO 0 left = right, 100 spread; FREEZE keeps the grains; the seeds; FEEDBACK bounded; the
  delay mode. Seven mutations of rec.c (PITCH, reverse, DENSITY's sides, the pan, the KEYS gate, KEY PITCH, the
  limiter) each fail it.

### The grain chord (CHORD page; added 2026-12-05, asked for by the author)

"Imagine a screen where I could play a chord on the keyboard and those would be the pitch intervals of the grains,
with the middle C as 0 transposition, the G above as 7 semitones." With CHORD on, PITCH RND no longer detunes a grain
by a random amount: a grain leaves the root (PITCH) for one of the chord's intervals, picked at random, with PITCH
RND's probability (0 %: every grain at PITCH; 100 %: every grain on a chord interval; the root is in the chord only if
C4 was held). The chord: up to 49 intervals, −24..+24 semitones, set by holding keys on the CHORD page (above;
OCT− / OCT+ there move the keys by octaves to enter higher or lower notes); KNOB 2 transposes the chord by semitones,
a detent each, as long as every note stays within ±24 (refused, and said, beyond). (History, 2026-12-05: KNOB 2
first moved only the keys' grid, which changed nothing heard; then it transposed by octaves; the author asked for
semitones, with the octave buttons for the keys' range.) KNOB 3 clears it. Stored with the preset (seven hidden parameters at the end of
the list); CHORD on / off is CC 112 (≥ 64 on). Seeded grains (SEED KEYS, KEY PITCH) keep their own transposition: the
chord's interval comes on top. The page: the 27 keys as a keyboard, the chord's lit, the held outlined, C4 marked;
the intervals listed ("0 +4 +7"); the keys' LEDs show the chord. Tested: C4 E4 G4 give 0 +4 +7 and no flute; a new
chord replaces, an added key joins; the grid; clear; PITCH RND 100 % puts every grain on 0 / +4 / +7 (all three),
0 % at the root, CHORD off detunes freely again; kept with the preset.

### Seeding (SEED page)

- MODE FREE: DENSITY only, always running. KEYS: each note-on (keys, MIDI, the arp) seeds a grain, and DENSITY runs
  only while a note is held (hold and the sustain pedal count): Beads' gate input. CLOCK: a grain every DIVISION of
  the tempo (the internal or MIDI clock): 1/4, 1/8, 1/16, 1/32, with dotted and triplet values; DENSITY runs too.
- KEY PITCH (KEYS mode): 0 = grains at PITCH; 1 = a seeded grain is transposed by its note relative to C4.

## Effects

### DISTORTION (FX 1; added 2026-12-06, asked for by the author)

The author's gen~ distortion (Max: `../sources/lukedistortion`, `Distortion2.cpp` exported by gen~; not in this
repository), reimplemented in `firmware/app/fx.c`:

- a state-variable filter (Chamberlin, damping 0.2) at TONE splits the input into low, band and high;
- each band, sample by sample, above a threshold T = 6 − 76 × DRIVE dB is brought down at the ratio SQUISH (its gain
  10^((T − level) (1 − 1 / SQUISH) / 20)): a three-band waveshaper;
- the three summed × (1 + 6 × DRIVE) × OUTPUT.

| Knob | Range | Default |
| --- | --- | --- |
| DRIVE | 0..1 | 0.50 |
| SQUISH | 1.0:1 .. 5.0:1 | 3.0:1 |
| TONE | MIDI 20..80: 26 .. 831 Hz | 147 Hz (50) |
| OUTPUT | −70 .. +15 dB | −3 dB (about the dry flute's loudness at the other defaults, measured) |

FX 2's INSERT: OFF (default), PRE GRAINS (the flute, mono, after its voices: the recorder and the dry path both get
the distorted flute), POST (the whole output, left and right after DRY/WET, before any later effect; the soft clip
after it). A moved insert starts from silence. CCs 113..117 (DRIVE, SQUISH, TONE, OUTPUT, INSERT); stored with the
preset. The dB conversions are fast log2 / exp2 (no divides in the sample loop); the block's settings (TONE's Hz,
OUTPUT's gain) an accurate 2^x. Checked against the author's export compiled on the computer
(`tools/gen_dist_ref.sh` → `tests/dist_ref.h`, `tests/dist_test.c`): four cases (the defaults, clean, the hardest,
warm) within 66 dB of the export's peak (clean: 109 dB); a wrong ratio, threshold, damping or insert each fail it.
Note: at DRIVE 1 the −70 dB threshold squashes hard and the × 7 make-up does not make up for it: OUTPUT goes to +15 dB.

### The chain (2026-12-07)

flute → (DISTORTION PRE GRAINS) → grains and the recorder → DRY/WET → (DISTORTION POST) → PHASER → DELAY → the soft
clip → MASTER. FX steps through DISTORTION, PHASER, DELAY and FX SETUP (the switches: the distortion's insert, the
phaser's mode, the delay's mode and sync). The defaults: every effect off (the phaser OFF, the delay's MIX 0), so the
presets made before them sound as they did.

### PHASER (FX 2; added 2026-12-07, asked for by the author)

The author's gen~ Phaser2 (Max: `../sources/fxbank/Phaser2.cpp`; not in this repository), reimplemented in `fx.c`:

- four 2nd-order allpass stages (Q 3), two a side in parallel; each one's centre moves between MIDI 20 and 135 by DEPTH
  x (1 + cos(2 pi (LFO + DIFFUSION x k / 8))) / 2, k = 3, 1 (right), 2, 0 (left);
- each side's stages, halved and DC-blocked, fed back into the other side's input x FEEDBACK;
- UNIVIBE (FX SETUP's PHASER): DEPTH follows the input's level x 30 (up in 10 ms, down in 100 ms);
- out: a side's stages + its input, x (0.25 − 0.15 (FEEDBACK − 0.5) / 0.49) / 2 (the patch's), then x 2 (make-up:
  measured, ON within ~1 dB of OFF).

| Knob | Range | Default | CC |
| --- | --- | --- | --- |
| DEPTH | 0..1 | 1.00 | 95 ("effects 5 depth": General MIDI's phaser) |
| RATE | 0..5 Hz (5 x (1 − (1 − v)^(1/8))) | 0.07 Hz (10) | 12 |
| FEEDBACK | 0.50..0.99 | 0.50 | 13 |
| DIFFUSION | 0..2 | 1.00 | 30 |
| PHASER (FX SETUP) | OFF / ON / UNIVIBE | OFF | 31 |

Stereo: the patch takes one input; here the left stages take the left and the right the right (the same signal on
both: exactly the patch). The controls smoothed sample by sample (three one-poles, gen's fastersinfull coefficient);
the stages' coefficients every 8 samples, interpolated, targeting 4 samples back (the lag of the patch's 5-sample
slide on them: without it the comparison at FEEDBACK 0.99 was 32 dB, with it 54). Checked against the export compiled
on the computer (`tools/gen_phaser_ref.sh` → `tests/phaser_ref.h`, `tests/phaser_test.c`): four cases (slow, fast,
UNIVIBE, deep at FEEDBACK 0.99), both sides within 45..56 dB of the export, correlation ≥ 0.99999. Found on the way:
gen's `cycle` reads a cosine table.

### DELAY (FX 3; added 2026-12-07, Solinaesque's)

A stereo echo: TIME 10..750 ms (exponential; a change glides, like tape, no click), or SYNC (FX SETUP: 1/32, 1/16T,
1/16, 1/8T, 1/16., 1/8, 1/4T, 1/8., 1/4, 1/4. of the tempo: the internal one or the incoming MIDI clock's; limited to
0.75 s), FEEDBACK 0..95 %, a one-pole low-pass in the loop (TONE: 0 % dark .. 100 % open), MIX added to the signal
(0: off; the lines kept current). STEREO: each side its own line; PING-PONG: the input into the left line, each
repeat crossing sides. It runs at 22.05 kHz between the recorder's 4-pole low-passes at 9 kHz (the author's choice,
2026-12-07: ~0.75 s at half the rate rather than a shorter full-band delay or a smaller grain buffer), its lines int16
in the pool (2 x 16 640 samples, 65 KB): every tail ends in exact silence. (1.1 had it at 0.65 s to make room for the
4-bit screen copy; back to 0.75 s in 1.2, 2026-12-17, with the smaller 1-bit copy.) CCs: TIME 81, FEEDBACK 82, MIX 83, TONE 84,
MODE 118, SYNC 119. Tested: the echo at TIME (within 2 samples), FEEDBACK's second echo at half, PING-PONG
alternating, STEREO keeping sides, TONE darkening (−38 dB at 5 kHz after four repeats), SYNC 1/8 at 120 BPM = 250 ms,
a tail ending in silence.

**Memory** (2026-12-07): to make room for the delay the flute's lines were halved (its lowest note C2: below A#2 the
model overblows anyway) and TAPE's wow line moved from the pool to RAM; the pool now 380 of 391 KB.

## Timing and sequencing

- **Arpeggiator** (Solinaesque's / Blue Vocoder's): ARP tap on / off, ARP held its page; modes up, down, up-down,
  random, as played; rate 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32; octaves 1..4; gate 10..100 %; tempo 40..240 BPM
  (ARP held + PRESETS). Its notes go out over USB-MIDI.
- **Hold:** SEQ (and MIDI CC 64, the sustain pedal, while it is down).
- **Clock:** a sample-counting clock in the audio ISR. CLOCK INT (incoming ignored), EXT (only an incoming clock),
  AUTO (default: an incoming clock followed while it comes, the internal one 0.5 s after it stops). PLAY as above.
- No step sequencer in v1.

## What is stored

- **Settings record:** GLOBAL, MIDI and AUDIO pages, the last preset, the quality mode, a version byte (AUDIO's two
  values appended in 1.1: an older record leaves them at BOTH and OFF).
- **Presets:** every sound parameter (the flute, breath, vibrato, grains, random, seed, chord, arp, quality, the
  effects) and a 12-char name. 16 factory presets in flash, 16 user presets U01..U16 (~150 B each: several per 4 KB
  record, a version byte per record, damaged or older values clamped to their ranges; until 2026-12-07 8 + 32, and an
  older bank's first 16 user slots are read). The factory sounds, each showing something:

  | # | Name | What it shows |
  | --- | --- | --- |
  | F1 | PURE FLUTE | the flute itself: a little vibrato, a light grain halo, a faint echo |
  | F2 | BREATH CLOUD | breath noise, a soft random cloud spread wide, ping-pong echoes |
  | F3 | OVERBLOWN | high pressure, a shorter jet, aftertouch, DISTORTION PRE (before the grains) |
  | F4 | FREEZE ME | a thick slow-phased choir cloud, made to be frozen (REC) |
  | F5 | SHIMMER | grains an octave up with feedback, wide, a long bright delay |
  | F6 | CHORD CLOUD | the grain chord 0 7 12 16 as a cloud, ping-pong synced to 1/8 |
  | F7 | MINOR SWARM | the chord 0 3 7 10 in regular 25 Hz grains, MID quality, the phaser |
  | F8 | REVERSE | long backwards grains with feedback and echo |
  | F9 | TAPE LOOP | TAPE quality, the grains' delay mode (LOOP) with feedback |
  | F10 | LO-FI GRIT | LO-FI quality, DISTORTION POST, fast regular grains |
  | F11 | UNIVIBE | the phaser's UNIVIBE mode, deep and diffused, a synced echo |
  | F12 | DUB ECHO | a dark synced ping-pong with high feedback, a little drive |
  | F13 | CLOCK GRAINS | grains seeded on the clock through the chord 0 7 12 19 |
  | F14 | KEY SEEDS | each key seeds grains, transposed by the key |
  | F15 | SCATTER | everything randomized, a fast phaser |
  | F16 | DRONE WASH | slow breath, 1.5 s grains an octave down, feedback, a long dark delay |

  FREEZE, the arpeggiator and hold are not part of a preset.
- The buffer's audio is not stored.
- SAVE stores the preset and the settings together (two records: slot 0 the settings, slot 1 the 16 user presets
  with the parameter count they were written with, so an older bank reads with the newer parameters at their
  defaults). An empty user slot is shown while browsing but not loaded.

## MIDI

- **Notes:** the keys (and the arp) send note-on / off on CHANNEL (OMNI: channel 1) over USB (MIDI OUT on). Notes in
  over USB and TRS on CHANNEL (OMNI: any) play the flute with their velocity. Not echoed.
- **Pitch bend:** ± BEND RANGE on all voices.
- **Aftertouch:** channel pressure on all sounding voices, poly pressure per note: + AT DEPTH × pressure.
- **Program change:** 0..15 F1..F16, 16..31 U01..U16.
- **CCs, in and out** (a knob turned sends its CC with MIDI OUT on; a CC received sets the value, not sent back):

  | Page | CCs |
  | --- | --- |
  | GRAINS | TIME 22, SIZE 23, PITCH 24, DENSITY 25 |
  | GRAINS 2 | SHAPE 26, FEEDBACK 27, DRY/WET 28, STEREO 29 |
  | RANDOM | TIME RND 85, SIZE RND 86, PITCH RND 87, SHAPE RND 88 |
  | SEED | MODE 89, DIVISION 90, KEY PITCH 110, INPUT 111 |
  | FLUTE | PRESSURE 14, EMBOUCHURE 15, NOISE 16, VELOCITY 17 |
  | BORE | JET REFL 18, END REFL 19, DAMP 20, AT DEPTH 21 |
  | BREATH | ATTACK 73, DECAY 75, SUSTAIN 70, RELEASE 72 |
  | VIBRATO | RATE 76, DEPTH 77, DELAY 78 |
  | ARP | MODE 102, RATE 103, OCTAVES 104, GATE 105, TEMPO 106 |
  | Quality | 9 |
  | CHORD (on / off, ≥ 64) | 112 |
  | DISTORTION: DRIVE, SQUISH, TONE, OUTPUT; INSERT | 113, 114, 115, 116; 117 |
  | PHASER: DEPTH, RATE, FEEDBACK, DIFFUSION; MODE | 95, 12, 13, 30; 31 |
  | DELAY: TIME, FEEDBACK, MIX, TONE; MODE, SYNC | 81, 82, 83, 84; 118, 119 |
  | Switches (≥ 64 on) | FREEZE 80, ARP 107, HOLD 108 |
  | Standard | 1 mod wheel: + vibrato depth; 64 sustain: hold; 120 / 123: all notes off |

  GLOBAL and MIDI settings have no CCs.
- **Clock and transport:** in over USB and TRS (start / stop / continue / clock), out over USB with CLOCK OUT.
- TRS MIDI IN on by default.
- **The USB name** (added 2026-12-07, as the author's other firmwares): the FM-1 identifies itself as **"Wavegrains
  FM-1"** (the USB product string: the MIDI port's name on the computer). It keeps "FM-1": the installers
  (`tools/fm1_install.py`, the web installer) find the unit by "FM-1" or "Felucca" in its name. The update loader keeps
  "Felucca Update". macOS may show a name it saw before for the same USB device until it forgets it. Tested
  (`tests/usb_desc_test.c`): the string as a host reads it, and the installers' filter matching it.

## USB audio (1.1, 2026-12-17)

The FM-1 is also a class-compliant USB audio input (Felucca's, `firmware/src/usb.c`): 4 channels, 16-bit, 44.1 kHz.

- **Channels 1–2:** the mix at VOLUME, through the same soft clip, but before the MASTER pot (the pot sets the speaker
  only). AUDIO's OUTPUT: INTERNAL (the speaker only; the stream sends silence), USB (the stream only; the speaker
  silent), BOTH (the default).
- **Channels 3–4:** with AUDIO's SCREEN OUT on, a copy of the screen (`firmware/src/scrout.c`,
  [docs/SCREEN_STREAM.md](SCREEN_STREAM.md)) in the 1-bit form (2026-12-17, `FELUCCA_SCROUT_BITS 1`): ~24 frames a
  second, each one instant (a snapshot as each block starts: the write head's line arrives straight), in the theme's
  background and teal; a pixel is lit when it is a fifth of the way from the background to white. 7.2 KB copy + 7.2 KB
  snapshot (was 28.8 KB in 4-bit). Off (the default): zeros. Never to
  a speaker: it is full-scale data. In Max, [fm1screen](https://github.com/rev3rend/fm1screen)'s `fm1.screen~` shows
  it. The RAM / pool boundary moved for it in 1.1 (`firmware/app.ld`: RAM 50 -> 33 KiB).
- AUDIO's footer shows `USB: RECORDING` while a computer records, `USB: RECORDING !n` after n glitches, `USB: NOT
  RECORDING`, or `USB: MIDI ONLY` in the safe mode.
- **MIDI ONLY:** HOME held 0.5 s within 3 s of power-on: the plain MIDI device (Felucca 1.0's descriptors) until
  power-off, for a computer that does not get on with the audio function. (Later, HOME held reverts the preset, as
  before.)
- A flash write (a SAVE) stalls the chip and the stream for a moment.
- Tested (`tests/app_test.c` usb_audio, `tests/usb_desc_test.c`, `tools/scrout_decode.py`): the stream sample for
  sample against the codec, the MASTER pot, OUTPUT's three settings, glitch counts, the settings record old and new,
  the safe mode, the descriptors at 4 and 2 channels, and the screen decoded from a capture.

## Accessibility (milestone 7, built 2026-12-06)

- **FM-1 Screen Reader** (Charles Vestal's fm1-reader protocol, version 1, https://charlesvestal.github.io/fm1-reader/):
  `firmware/app/sr.c` (Percolator's and Blue Vocoder's, unchanged but for the name) answers HELLO over USB-MIDI SysEx
  with "WAVEGRAINS v0.1" and sends nothing until one comes (a DAW on the port sees no bytes); a reader silent for 5 s
  is gone. `firmware/app/speak.c` says what changes, in full words:
  - a page and its values: "flute page. pressure 1.62, embouchure 0.37, noise 0.28, velocity 50 percent"; DENSITY with
    its unit ("random 7.11 grains per second"); SIZE ("reverse 95 milliseconds", "delay"); the CHORD page with its
    intervals and the keys' octave ("intervals 0 plus 4 plus 7, keys octave 0");
  - the footer's messages once they settle: a knob ("grains pitch plus 7 semitones"), a button ("freeze on, the
    buffer held"), a chord ("chord 0 plus 4 plus 7"), a preset ("factory 2 overblown", "user 3 mine"); a failure as a
    warning (KEEP: "save failed");
  - the SAVE screen when it opens (the slot, the name, the cursor, what each knob does), then its slot and name as
    they change;
  - on the first HELLO and on WHERE the whole screen, in parts of at most 160 characters: the page, the preset (and
    "changed"), the quality and its length, frozen, the grains sounding or the delay mode, the seed mode, the chord,
    the distortion's insert, hold, the arpeggiator, the voices, the octave, the CPU.
  The platform hook (as in Percolator and Blue Vocoder): `app_sysex()` in `firmware/src/main.c`'s loop, before the
  update entry (`ota_service`), declared in `app.h`; the app takes only the reader's frames (`F0 7D 53 52 ...`) and
  leaves every other frame to the update protocol. The host tests' SysEx stand-ins in `tests/host_platform.h`.
  Tested (`tests/app_test.c`, "reader"): silence before a HELLO, the answer, the whole screen, a page, a knob, DENSITY,
  a button, a chord, WHERE on the CHORD page, the SAVE screen and its slot, a cancel, a failure (KEEP), no
  abbreviation left on any page, the reader gone after 5 s.
- **MIDItoSpeech** (IDM NYU synthaccess): `docs/synthaccess/Wavegrains.json` and its README: every CC the FM-1 sends
  (46), each labelled by its page ("grains pitch", "bore jet reflection", "distortion insert") and each value in the
  screen reader's words, generated from the firmware's tables (`tools/gen_synthaccess.c`), kept current and spot-checked
  by `tests/synthaccess_check.py` (in the suite). TIME's milliseconds are HI's (the sidecar cannot know the mode).

## Open questions

- The CC numbers above are a proposal (siblings' numbers where shared); to confirm before v1.0.
- The level (above): to confirm by ear on the unit, through the speaker and headphones.
- The `fl_` prefix of flute.c shares its first letters with the platform's flash driver (`fl_write`, `fl_far`): no
  clash, but a rename (`flu_`) would read better.
- The grain count (16) and the voice count (8) at full load: measured in the emulator, then CPU on the unit; if too
  heavy, fewer grains first, then fewer voices.
- A manual SEED trigger (Beads' button): no button is free; KEYS mode covers it. Perhaps a key combination later.
- Whether CC 2 (breath controller) should also set PRESSURE live.
- The factory presets' sounds: tuned by ear once the engine runs.
- Grains per voice (each flute voice with its own grain cloud): a later exploration, not v1.

## Out of scope for v1

- Effects beyond the distortion, phaser and delay (a reverb, ...: to be specified).
- MPE; a step sequencer; per-voice grains; storing the buffer's audio; audio input (the FM-1 has none).

## Milestones

Each can be tested on the host and heard in the emulator.

1. **Skeleton** (built 2026-12-05; first run on an FM-1 with milestone 2's flute, below): every control and page
   wired (values on screen, CCs in / out, DIM / SOON where not built), the buffer strip drawn from the live recorder,
   the recorder with Beads' delay mode, FREEZE, FEEDBACK, INPUT and DRY/WET, the settings and preset records (8
   factory sounds as first sketches, 32 user slots, the SAVE screen), `app_audio_stop`. More than planned, since the
   code was at hand: the flute already runs 8 voices with the breath envelope, vibrato, velocity, aftertouch, bend
   and stealing; the arpeggiator, hold, the transport, MIDI clock and both seed modes (counted, not yet sounding)
   came from Blue Vocoder's seq.c.
2. **The flute** (host part done 2026-12-05): compared against STK 5.0.1's own `Flute` (the DC blocker moved to
   STK's place, the phase delay made accurate), the register (EMBOUCHURE 0.37: C3..G#6), the tuning (±2 cents in the
   middle, independent of EMBOUCHURE), the level. **Installed and working (2026-12-05):** the first install on an
   FM-1 (over Blue Vocoder) started cleanly; an eight-note chord peaks at **CPU 30 %** (the whole audio ISR: eight
   voices, the recorder, the screen's scan), so ~70 % is left for the grains and the effects; "sounds really good"
   (the author).
3. **The grains** (host part done 2026-12-05): Beads' engine ported (above), the randomization, stereo, FREEZE with
   grains, the seeds sounding, the delay mode at SIZE fully clockwise, the strip's grain marks and the grain count.
   **On the unit (2026-12-05):** 16 grains and eight voices peak at CPU ~35 %, 32 (the cap since) the same;
   "sounds great" (the author). Milestone 3 done; the grain chord (CHORD page) added on the way.
4. **Beads' rest** (host part done 2026-12-06): FEEDBACK with its limiter, DRY/WET and the delay mode came with
   milestone 3; the quality modes (HI, MID, LO-FI, TAPE) now; and, asked for on the way, the author's gen~
   DISTORTION (FX 1) with its insert (FX 2: PRE GRAINS / POST). Left: heard and measured on the unit.
5. **Time** (done on the host 2026-12-06; the code came with the skeleton, from Blue Vocoder): tested now: hold (SEQ, a
   new chord replacing the held one, CC 64), the arpeggiator (one note at a time, UP, DOWN, OCTAVES, 1/16 at 120 BPM =
   5512.5 samples a step within a block, its notes out over USB-MIDI), the transport (PLAY: Start, 48 clocks a second
   at 120 BPM, Stop; CLOCK OUT off), a start restarting the vibrato's cycle, the clock's source (INTERNAL ignores an
   incoming clock, AUTO follows it and lets go 0.5 s after, EXTERNAL waits for it: 24 ticks step the 1/16 arp 4 times,
   MIDI Stop halts it), SEED CLOCK and SEED KEYS (milestone 3). Three mutations (the arp's tick table, the clock out,
   AUTO's timeout) each fail.
6. **Presets:** 16 factory sounds showing every part (the effects, the chord, the qualities, the seeds), 16 user slots, the SAVE screen, program change, revert, INIT. (2026-12-07: written, to be tuned by ear.)
7. **MIDI and accessibility** (done on the host 2026-12-06): every CC (from milestone 1, checked), the screen reader
   (`sr.c`, `speak.c`, the `app_sysex` hook), the SynthAccess JSON and its check (above). Left: tried with fm1-reader
   and MIDItoSpeech on the computer.
8. **Release:** v1.0, the GitHub Pages site (`web/make_site.py`, `pages.yml`): the browser emulator and the web
   installer with the released `.fwsc`, linked from the README.
9. **Later:** more effects, as specified then (the distortion came with milestone 4: "Effects").

## Before the first install

No milestone has run on an FM-1 before it is installed. The way back: `python3 tools/fm1_install.py --stock` (or the
web installer's "Return to official V15"); if it does not start, the boot guard or OCT− + OCT+ held 5 s, and the
FM-1-transporter as the last resort.

## References

The author's earlier FM-1 firmwares: `../bluevocoder`, `../looching2026`, `../percolator`, `../solinaesque`. Felucca
(the platform) by Leo Kuroshita, Hügelton Instruments. STK by Perry R. Cook and Gary P. Scavone. Beads by Émilie
Gillet (Mutable Instruments).
