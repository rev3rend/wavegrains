# Wavegrains for MIDItoSpeech

`Wavegrains.json` is a device file for **MIDItoSpeech**, part of [synthaccess](https://github.com/IDMNYU/synthaccess)
(IDM NYU): software on a computer that speaks what a synthesizer sends over MIDI. With it, MIDItoSpeech says what
you change on the FM-1, in the same words as the FM-1's screen reader, e.g. "grains pitch plus 7 semitones",
"grains density random 7.11 grains per second", "distortion squish 3.0 to 1", "freeze on".

## Using it

1. Connect the FM-1 by USB. On the MIDI page (press GLO twice), keep **MIDI OUT** on: that is what sends your
   changes.
2. Copy `Wavegrains.json` into MIDItoSpeech's `devices` folder.
   - Web version: also add the file name to `WebMIDI/devlist.txt` (or run `makedevlist.sh`), or load it with the
     page's file control.
   - Max version: open it from the patch.
3. Choose the FM-1's MIDI port as MIDItoSpeech's input (macOS may keep showing a name it saw before for the same USB
   device). Choose the FM-1's MIDI channel (MIDI page, CHANNEL); OMNI, the default, sends on **channel 1**.

## What it covers

Every control the FM-1 sends as a CC when you change it (the full table: [docs/SPEC.md](../SPEC.md), "MIDI"):

| Page | Controls (CC) |
| --- | --- |
| GRAINS, GRAINS 2 | time 22, size 23, pitch 24, density 25; shape 26, feedback 27, dry wet 28, stereo 29; freeze 80 (on / off) |
| RANDOM | time 85, size 86, pitch 87, shape 88 |
| SEED | mode 89, division 90, key pitch 110, input 111 |
| CHORD | chord 112 (on / off) |
| FLUTE, BORE | pressure 14, embouchure 15, noise 16, velocity 17; jet reflection 18, end reflection 19, damp 20, aftertouch depth 21 |
| BREATH, VIBRATO | attack 73, decay 75, sustain 70, release 72; rate 76, depth 77, delay 78 |
| ARP | mode 102, rate 103, octaves 104, gate 105, tempo 106; arpeggiator 107, hold 108 (on / off) |
| DISTORTION, FX 2 | drive 113, squish 114, tone 115, output 116; insert 117 |
| (ALGORITHM) | quality 9 |

- Each value is spoken as the screen shows it: MIDItoSpeech reads the CC's value through the same table the FM-1
  uses (0..127 onto the control's range). One exception: TIME's milliseconds are those of the HI quality (2.2 s); in
  MID, LO-FI and TAPE the buffer is longer, and the screen shows the longer time.
- A CC that came in over MIDI is not sent back, so changes made from a DAW are not spoken twice.
- Not spoken: the notes (the keys and the arpeggiator), the MIDI clock, the chord's intervals (set by the keys). The
  FM-1's screen reader ([fm1-reader](https://charlesvestal.github.io/fm1-reader/)) says the rest: pages, the chord,
  the SAVE screen, messages, the whole screen on request, in full words.
