# Wavegrains

![Overview Page](./docs/images/overview.png)

An 8-voice physical-model flute feeding a granular sampler, for the **M-VAVE FM-1** pocket synthesizer. Version 1.3.

- **Try it in your browser:** [the emulator](https://rev3rend.github.io/wavegrains/webapp/emu/)
- **Install it on an FM-1:** [the web installer](https://rev3rend.github.io/wavegrains/webapp/installer/) (Chrome or
  Edge, over USB), or download the package from [Releases](https://github.com/rev3rend/wavegrains/releases)
- **How it plays:** [docs/SPEC.md](docs/SPEC.md)

## What it is

- **The flute:** a port of the [Synthesis ToolKit](https://github.com/thestk/stk)'s `Flute` (Perry Cook and Gary
  Scavone, CCRMA), 8 voices, checked against STK itself: pressure, embouchure (it overblows into the upper registers
  as a real flute does), breath noise, jet and end reflections, damping, a breath envelope, vibrato, velocity and
  aftertouch
- **The grains:** after Mutable Instruments' [Beads](https://github.com/pichenettes/eurorack) (Émilie Gillet): up to
  32 grains over the flute's recording, TIME / SIZE / PITCH / DENSITY / SHAPE, randomization, feedback, DRY/WET,
  stereo spread, reverse grains, FREEZE, a delay/looper mode (LOOP), four quality modes (HI, MID, LO-FI, TAPE with
  wow and flutter), grains seeded freely, from the keys or from the clock
- **The grain chord:** play a chord on the CHORD page and the grains pick their pitches from it
- **Effects:** a distortion before or after the grains, a phaser with a univibe mode (both from the author's gen~
  patches), a stereo or ping-pong delay that can follow the tempo
- Arpeggiator, hold, a PLAY transport with MIDI clock in and out
- **16 factory sounds and 16 user presets**, named and saved on the unit, chosen by Program Change
- **Full MIDI:** a CC for every parameter, in and out, pitch bend, aftertouch, clock and transport
- **Accessibility:** speaks through the [fm1-reader](https://github.com/charlesvestal/fm1-reader) screen reader, and
  ships a MIDItoSpeech device file (`docs/synthaccess/Wavegrains.json`) for
  [synthaccess](https://github.com/IDMNYU/synthaccess)
- **USB audio:** a 4-channel USB audio input: the sound on 1–2 (AUDIO page: OUTPUT INTERNAL / USB / BOTH), and with
  SCREEN OUT on the screen itself on 3–4, for [fm1screen](https://github.com/rev3rend/fm1screen)'s `fm1.screen~` in
  Max (docs/SCREEN_STREAM.md). HOME held at power-on: MIDI only
- Shows up over USB as "Wavegrains FM-1"; the CPU load and a per-part profile on the GLOBAL page, and a grain cap
  that follows the load so the sound never breaks up

## Install

With the [web installer](https://rev3rend.github.io/wavegrains/webapp/installer/), or from a checkout:
`python3 tools/fm1_install.py wavegrains-1.3.fwsc` (needs `mido` and `python-rtmidi`). The package identity is
`FM-1_6464`. Back to the official firmware: the installer's "Return to official V15", or
`python3 tools/fm1_install.py --stock`. Read "Safety" below first.

## Development

Built on the **FM-1 Firmware Kit**: the platform of [Felucca](https://github.com/hugelton/Felucca) (Leo Kuroshita,
Hügelton Instruments) as [M-Vave-OP1](https://github.com/janschulten/m-vave-op1) runs it.

```
firmware/
  hal/        header-only HAL: every register access lives here          (platform, from Felucca)
  loader/     the update loader that writes a new app                     (platform, from Felucca; do not touch)
  src/        boot, main loop, audio ISR, USB-MIDI, update entry, flash,  (platform)
              display and drawing, panel map, MIDI helpers, record store
  app/        app.h: the contract; app.c and its files: this firmware
docs/         SPEC.md (what the firmware does), PROJECT.json (how the repository was set up)
tests/        host tests: the platform's update path, input, USB, store; the app on a simulated FM-1
web/          the web installer (with "Return to official V15") and the browser emulator
tools/        build, package, install, font generators
.claude/      Claude Code skills: fm1-platform (rules, budgets, tests, safety), graphify (code graph)
```

## Screens

Simulated screenshots, drawn by the host tests from the firmware's own drawing code (`tests/run_tests.sh`, at 2x the display's 240 x 240).

![GRAINS: the buffer and the grains, FREEZE: the buffer held, CHORD, FLUTE, DELAY, Factory preset F2 BREATH CLOUD](docs/images/overview.png)

<p>
<img src="docs/images/grains2.png" width="240" alt="GRAINS 2" title="GRAINS 2">
<img src="docs/images/random.png" width="240" alt="RANDOM" title="RANDOM">
<img src="docs/images/seed.png" width="240" alt="SEED" title="SEED">
<img src="docs/images/bore.png" width="240" alt="BORE" title="BORE">
<img src="docs/images/breath.png" width="240" alt="BREATH" title="BREATH">
<img src="docs/images/vibrato.png" width="240" alt="VIBRATO" title="VIBRATO">
<img src="docs/images/arp.png" width="240" alt="ARP" title="ARP">
<img src="docs/images/distortion.png" width="240" alt="DISTORTION" title="DISTORTION">
<img src="docs/images/phaser.png" width="240" alt="PHASER" title="PHASER">
<img src="docs/images/fx_setup.png" width="240" alt="FX SETUP" title="FX SETUP">
<img src="docs/images/global.png" width="240" alt="GLOBAL" title="GLOBAL">
<img src="docs/images/midi.png" width="240" alt="MIDI" title="MIDI">
<img src="docs/images/audio.png" width="240" alt="AUDIO: OUTPUT and SCREEN OUT" title="AUDIO: OUTPUT and SCREEN OUT">
<img src="docs/images/lofi.png" width="240" alt="Lo-fi quality" title="Lo-fi quality">
<img src="docs/images/saved.png" width="240" alt="A preset saved" title="A preset saved">
</p>

## Build, test, try

```sh
sh .claude/skills/fm1-platform/scripts/setup_env.sh --emsdk   # once: toolchain, SDK files, Emscripten
./build.sh                                                     # build/firmware.fwsc
tests/run_tests.sh                                             # host tests, screenshots in build/shots/
sh web/emu/build.sh && python3 -m http.server -d build/emu 8000   # the emulator: http://localhost:8000/
```

Details: [BUILDING.md](BUILDING.md). With Claude Code, the `fm1-platform` skill holds the rules for every change.

## Saving, and other firmwares on the same FM-1

The FM-1 keeps saved data in a store of 36 flash slots that stays when another firmware is installed. This firmware keeps its settings in slot 0 and the user presets in slot 1. Each of its records carries this firmware's own tag, so it never reads another firmware's data as its own (it starts from its defaults instead). But saving here **overwrites** whatever another firmware kept in the same slots: Solinaesque, Attractors, Blue Vocoder, Wavegrains and Percolator all use slot 0, and most of them slot 1. Other firmwares may use these slots too. Keep the presets of one firmware before saving in another.

## Safety

The FM-1 has **one firmware bank and no recovery button**. A firmware that does not start needs extra hardware to
recover. So the working order is always **host tests → browser emulator → careful install**, never the reverse.

- The platform keeps the ways back: the boot guard sends the unit to the chip's boot mode (`WL80UBOOT`) after two
  failed boots; OCT− and OCT+ held 5 s does the same on purpose; the update entry accepts a new package over USB
  while the firmware runs. Do not remove or bypass them, and do not change `firmware/loader/`, the boot guard, the
  package identity (`FM-1_6464`) or the update path.
- Until this firmware has run on a real FM-1, have the recovery hardware at hand for an install:
  [FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter) (a Seeed XIAO RP2040 on the FM-1's USB lines,
  which reads and writes the flash from the boot mode). Back up the flash first.
- Way back while a firmware still starts: `python3 tools/fm1_install.py --stock`, the web installer's "Return to
  official V15", or M-VAVE's own updater.

## Licence

GPL-3.0-only, as Felucca. Copyright (C) 2026 R. Luke DuBois; the platform: Leo Kuroshita (Hügelton Instruments) and
the M-Vave-OP1 contributors. Keep the licence headers, credit Felucca (and M-Vave-OP1) wherever you publish, and give
your users the source. Details and third-party parts: [LICENSING.md](LICENSING.md).

M-VAVE and FM-1 are trademarks of their respective owners. This firmware is not affiliated with or endorsed by them,
nor by Hügelton Instruments.
