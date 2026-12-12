# KALI SMASH

Alternative firmware for the dsp.coffee **Kali** Eurorack module (Electrosmith Daisy Patch SM inside). It turns Kali into a stereo end-of-chain mix-buss destroyer that runs from transparent to completely wrecked:

```
IN L/R
 └ MS-20 style HPF
    ├ dry branch (latency-matched, filtered too when FILTERS = ALL)
    └ [MOTION, RESO when set to PRE]
       └ DRIVE A ─ DRIVE B   (4x oversampled, 15 types each)
          └ LPF
             └ [MOTION, RESO when set to POST]
 MIX dry/wet ──┘
    └ SQUASH: gain in > compressor > master clipper
       └ OUT L/R
```

Plus: six CV outs that follow the music (envelopes, transients, LFOs, chaos), two clock outs that work as LED level meters or gates, SMASH and BYPASS on the two buttons, autosave, and 8 preset slots.

**Web page:** [thisisbribery.com/kali](https://www.thisisbribery.com/kali/), with a ready-to-flash download.

**Support:** find it useful? [Buy me a coffee on Ko-fi](https://ko-fi.com/thisisbribery).

**Status:** phase 4 test12 (MOTION HAVOC, SHIFT that never sticks, no level dip or blink of silence after SMASH, output held to -4 dBFS so SMASH with SHIFT up can no longer flip one channel, and no more 1 kHz whine). Every block is in and has been played on hardware. Phase 5 (KNOB MAP, polish) is next.

## Contents

- [Installing](#installing)
- [The panel](#the-panel)
- [Encoders and screen](#encoders-and-screen)
- [Pages and settings](#pages-and-settings)
  - [HOME](#home)
  - [HPF](#hpf)
  - [DRIVE A / DRIVE B](#drive-a--drive-b)
  - [LPF](#lpf)
  - [MOTION](#motion)
  - [RESO](#reso)
  - [MIX](#mix)
  - [SQUASH](#squash)
  - [CV OUTS](#cv-outs)
  - [OUT SETUP](#out-setup)
  - [BUTTONS](#buttons)
  - [PRESETS](#presets)
  - [SYSTEM](#system)
- [How CV in works](#how-cv-in-works)
- [Saving](#saving)
- [Building](#building)
- [Offline harness](#offline-harness)
- [Repo layout](#repo-layout)
- [Design notes](#design-notes)
- [Credits and licences](#credits-and-licences)
  - [Licence](#licence)

## Installing

KALI SMASH runs from RAM under the **Daisy bootloader** (v6.4, built-in USB, 2000 ms), the same arrangement as Kali's own 2.23 beta. `tools/flash-kali.sh` does the fiddly part: it watches USB and flashes inside the bootloader's 2-second window, so you never have to time a button press.

Needs macOS with `dfu-util` (`brew install dfu-util`) and a USB **data** cable. Plug Kali straight into the computer: a hub dropped a write once.

**First install** (from stock Kali or anything older):

```bash
tools/flash-kali.sh --first release/KaliSmash-phase4-test6.bin
```

When it asks: hold **BOOT**, press and release **RESET**, release BOOT. It installs the bootloader, catches it as it starts and installs KALI SMASH.

**Updates:**

```bash
tools/flash-kali.sh release/KaliSmash-phase4-test6.bin
```

While it waits, press **RESET** on the Daisy board (no BOOT). SYSTEM → UPDATE → GO on the module is the button-free route.

**Without the script:** flash.daisy.audio, File Upload, choose the `.bin`, pick the **Daisy Bootloader** device (not "DFU in FS Mode").

**Back to stock:** flash Kali's v2.22 image the factory way (hold BOOT, tap RESET, File Upload, "DFU in FS Mode"). That also removes the Daisy bootloader.

## The panel

| Control | KALI SMASH | Fully CCW | Fully CW |
|---|---|---|---|
| Knob 1 | **HPF** cutoff | off (10 Hz) | 16 kHz, then closed (silent) in the last 3% |
| Knob 2 | **DRV A** amount | clean bypass | +36 dB into the curve (+48 dB on FUZZ, DIST, METAL) |
| Knob 3 | **SHP A**, Drive A's character | see each type | |
| Knob 4 | **DRV B** amount | clean bypass | as DRV A |
| Knob 5 | **SHP B** | | |
| Knob 6 (CUTOFF) | **LPF** cutoff | closed (silent) | off (22 kHz) |
| Knob 7 (FEEDBACK) | **MOTION** | off | first half: depth and wet to full. Second half: feedback to max |
| Knob 8 | **MIX** | dry | wet |
| Mini left (LFO ADJ) | **RESO** | off | first half: fades in. Second half: decay up; the top self-oscillates |
| Mini right (DELAY ADJ) | **SQUASH** | transparent | +24 dB into the compressor and clipper |
| FREEZE button + gate | **SMASH** (default, while held) | | |
| SYNC button + gate | **BYPASS** (default, press to toggle) | | |
| CV outs 1-6 | music-following CV, see [CV OUTS](#cv-outs) | | |
| Clock L / R | LED level meters, or gates | | |

Turning any knob switches the screen to that knob's page, and it stays there.

## Encoders and screen

| | Turn | Click | Hold |
|---|---|---|---|
| **Left** | change page | jump to the page's first setting (TYPE) | back to HOME |
| **Right** | change the selected setting (marked `>`) | next setting | reset that setting to its default |

Each page shows its title and type, a live line (knob values, cutoff in Hz, volts on the CV outs...), then the selected setting and the one after it. Settings that do something once (UPDATE, LOAD, SAVE, INIT ALL) step `-` `>` `>>` `GO`: three turns, so they can't fire by accident.

## Pages and settings

### HOME

```
A TANH  42 B FOLD   0      drive types and DRV amounts
HP OFF     LP 8.2k         filter cutoffs
M FLANG 35 R COMB  20      MOTION and RESO types and amounts
MIX100 SQ 30 ##... 41      mix, SQUASH, BITE bar, CPU %
```

While a button action is on, the last line shows it instead (`>> SMASH`, `>> BYPASS`...).

**BITE** is how hard the drives are bending the signal right now.

### HPF

An MS-20 style high-pass. The resonance feeds back through an asymmetric diode-style clipper, so it howls, and driving it squashes and dirties the resonance the way a pushed MS-20 does. The input audio can also modulate its own cutoff at audio rate (AUDIO FM), for gritty, unstable filtering of a whole mix.

| Setting | Range | What it does |
|---|---|---|
| RES | 0-100% | Resonance. Self-oscillates from about 80% (pitch follows the cutoff); full RES howls at about 0.9 of full scale. It fades in over the bottom 3% of the knob and glides, so the HPF comes in and out without a click |
| DRIVE | 0-100% | 0 to +24 dB into the filter; the output soft-clips as it rises |
| AUDIO FM | 0-100% | the input audio into the cutoff, at audio rate: up to ±6 octaves per full-scale swing (capped at ±5). Gritty sidebands, and the cutoff jumps with every hit. The output soft-clip comes in with it |
| FM SRC | SELF / CROSS / MONO | SELF: L audio moves the L cutoff, R moves R, so any imbalance in the mix pushes the two filters apart and the stereo field wobbles. CROSS: L moves R and R moves L, wilder. MONO: the sum moves both, stays centred |
| SPREAD | -100..+100 | L cutoff down and R up (or the reverse), up to 2 octaves each way, QPAS style |
| SPREAD FM | 0-100% | the input audio into SPREAD: L and R cutoffs pushed in opposite directions at audio rate, up to ±4 octaves each way. Chaotic stereo wildness, even from a mono mix (Dual Dagger style: audio into the peak spread rather than the cutoff) |
| SPR SRC | MONO / SIDE | what drives SPREAD FM. MONO: the sum, works on anything. SIDE: the stereo difference, so only the wide parts throw it around |
| SLOPE | 12 / 24 dB | 24 adds a clean 2-pole section in front |
| FILTERS | ALL / WET | ALL: the dry path is filtered too (works like a DJ filter at any MIX). WET: only the effected signal |
| CV BASE | 0-100% | added to the knob, see [CV in](#how-cv-in-works) |

### DRIVE A / DRIVE B

Two drive stages in series, inside 4x linear-phase oversampling (37 samples of latency, matched on the dry path so blends never comb). DRV always gets louder as it goes up; nothing auto-compensates the level, and SQUASH catches the top.

| Setting | Range | What it does |
|---|---|---|
| TYPE | 16 choices | OFF plus the 15 below |
| OUTPUT | -12 to +24 dB | the stage's output level |
| TONE | -100..+100 | tilt after the curve: dark to bright (±4.5 dB around 800 Hz) |
| BIAS | 0-100% | extra asymmetry (even harmonics) |
| STEREO | LINK / MID / SIDE | drive both channels, only the centre, or only the sides (kick and bass stay clean, the width gets dirty) |
| STAGE MIX | 0-100% | parallel blend inside the stage |
| DRV BASE / SHP BASE | 0-100% | CV base for the two knobs |

| Type | Sound | SHP knob |
|---|---|---|
| TAPE | soft, compressing tape | wear: clean deck → worn cassette (pushed harder, head bump, top end down to ~3 kHz, wow and flutter) |
| TANH | classic smooth saturation | focus: CCW drives the lows (fat, darker), noon flat, CW drives the highs (fizzy, brighter) |
| TUBE | warm, even harmonics | bias and push: clean → one-sided → starved and spitting |
| SEAL | the Bribes v1.5 drive | push: up to +18 dB more into an ever harder knee |
| HARD | digital clip | asymmetry and push: symmetric → bottom half clipped nearly flat |
| FOLD | wavefolder | density: 1x to 6x more folding |
| FUZZ | transistor fuzz, +48 dB | starve: full fuzz → quiet parts gate out → sputtering |
| DIST | op-amp distortion pedal, +48 dB | filter: CCW tight and cutting, CW thick and dark |
| METAL | two high-gain stages, +48 dB | scoop: flat → -30 dB mids (180 Hz-3 kHz) |
| RECT | rectifier | plain clip → half-wave → full-wave (octave up) |
| WRAP | digital overflow: loud parts tear and flip | wrap point: full scale down to a quarter |
| XOR | bitwise against a delayed copy of itself | delay: 1 sample (fizz) to 5 ms (garbled) |
| VINT | old sampler: soft input, always 12-bit, DRV down to 3 bits | rate: ~26 kHz down to ~600 Hz, one soft pole after the hold |
| ULAW | companded like a phone line, quiet tails grainy; DRV smooth → 8-bit → one level per octave | rate: 48 kHz down to ~190 Hz |
| JITR | unstable clock and dithered levels, crackly; DRV 12 bits → 1 | rate, with the clock wobbling ±50% |

VINT, ULAW and JITR are the Bribes v1.27 crushers: zero-order hold, so low rates alias like a real low sample rate instead of sounding filtered.

### LPF

| Setting | Range | What it does |
|---|---|---|
| RES | 0-100% | resonance (clean SVF) |
| SLOPE | 12 / 24 dB | |
| CV BASE | 0-100% | |

Cutoff runs 20 Hz to 20 kHz; fully CW is off, and the last 3% at the bottom closes to silence.

### MOTION

| Setting | Range | What it does |
|---|---|---|
| TYPE | FLANGER, CHAOS, ENSEMBLE, PHASER, WARP, SHIFT, HAVOC | |
| RATE | 0.02-20 Hz | LFO speed (SHIFT: glide time, 30 ms-2.4 s) |
| FEEDBACK | -100..+100 | base feedback; the knob's second half pushes it to ±0.97 (not on SHIFT or HAVOC) |
| SPREAD | 0-180° | L/R phase offset |
| CHAOS | 0-100% | randomness (meaning per type, below) |
| CRUSH | OFF, 48k-1.0k | HAVOC only: the engine's clock (shows HAVOC ONLY on the other types) |
| POSITION | POST / PRE | after the LPF, or before Drive A (so the drives distort it) |
| CV BASE | 0-100% | |

| Type | Sound | CHAOS |
|---|---|---|
| FLANGER | wide stereo flanger, triangle sweep, 0.15-7 ms | random wander on the sweep |
| CHAOS | three chorus voices per side moved by a Lorenz attractor, never repeats | steady sines → full chaos |
| ENSEMBLE | string-machine ensemble: three taps, slow and fast wobble 120° apart | jitter on the wobble |
| PHASER | 6-stage stereo phaser, 150 Hz-3.4 kHz | |
| WARP | worn tape: wow, flutter, drift; fully wet it's the warped signal alone | how often it drops out and dulls |
| SHIFT | three-band frequency shifter (below) | morphs the offsets from set A to set B |
| HAVOC | a chorus with the limits off: huge sweeps, feedback that rings on its own, its own CRUSH clock (below) | drift on the sweep; above 60% random jumps |

**SHIFT** splits the signal at 250 Hz and 2.5 kHz and moves every frequency in each band up or down by a fixed number of Hz. Unlike pitch shifting, the harmonics stop lining up, so it goes metallic, clangy and inside-out; bands moving in opposite directions tear the spectrum apart, and anything pushed below 0 Hz folds back up. It's after the Self-Care lever in Freakshow MISHBY.

- The knob is the lever: 0 to the full offsets over the travel, gliding at the RATE time. The bottom 3% is off, and turned off SHIFT forgets everything, so it always comes back in clean. The first quarter also blends the dry signal in, so small amounts swirl and beat against the dry sound; past a quarter it's the shifted signal alone.
- CHAOS 0% is set A (low +90, mid -300, high -1500 Hz), 100% is set B (low -190, mid +900, high +2500 Hz), in between morphs. 50% gives low -50, mid +300, high +500.
- SPREAD turns the right side's shifter oscillators by 0-180°, for width without changing the pitches. A band that's barely moving (under 3 Hz) is left as it is on both sides, so the stereo image never sits twisted.
- FEEDBACK runs the output back in through 30 ms, so every pass shifts again: a rising or falling spiral. It comes in with the knob and isn't pushed to maximum by the knob's second half, unlike the other types. The level is compensated so high feedback doesn't jump in volume.

**HAVOC** is an FV-1 style chorus (one delay line per side, read by a sine LFO) with every limit a normal chorus keeps taken off. It's after the Havoc Chorus on Erica Synths' Black Hole DSP2, rebuilt from how that one behaves; no code from it.

- The knob is WIDTH. The first 10% fades the effect in, then the sweep widens from 0.2 ms to 680 ms (exponential, so the chorus range is in the lower third). Small widths are a chorus; up the knob it turns into tape-warp swoops, and with RATE up too the read point outruns the audio and runs backwards. CV on the knob is the move: the sweep jumps with it.
- FEEDBACK goes past unity: the top 13% of the setting (above about ±87) rings on its own, and the sweep bends the ring, which is where the metallic sounds come from. Negative feedback rings hollow, an octave down. A soft clip in the loop holds the ring, and the swept copy is turned down about 5 dB at the top so it doesn't jump in level. Unlike the other types the knob doesn't push the feedback.
- CRUSH slows the whole engine's clock from 48 kHz down to 1 kHz, like lowering the DSP2's DSP clock: the delays stretch, the LFO slows, the ring drops in pitch, and it goes dark and grainy. The dry signal stays clean.
- CHAOS adds a random drift to the sweep (gentle at 50%); above 60% the read point also jumps to random spots, up to about twice an LFO cycle.
- SPREAD offsets the right side's LFO; 90° is the classic FV-1 sine/cosine stereo.
- A fully wet HAVOC is the dry signal plus the swept copy, the way a chorus sums.

### RESO

| Setting | Range | What it does |
|---|---|---|
| TYPE | COMB, CHORD, MODAL, FORMANT, KARPLUS | |
| PITCH | E0-D#8 (20 Hz-5 kHz) | shown as note and Hz |
| COLOR | 0-100% | per type, below |
| DAMP | 0-100% | the top end dies faster |
| DETUNE | 0-100% | 0-50 cents, L down and R up |
| POSITION | POST / PRE | |
| FREEZE | OFF / ON | cuts the input and holds whatever is ringing |

| Type | Sound | COLOR |
|---|---|---|
| COMB | one tuned feedback comb | below 50% HOLLOW (negative feedback, an octave down), above FULL |
| CHORD | three combs at chord intervals | OCT+5, MAJ, MIN, SUS4, MIN7, 5+9 |
| MODAL | ten tuned resonators, odd partials left, even right | STRING → stiff string → BAR → BELL |
| FORMANT | vowel filter; the knob's second half narrows it to a whistle | VOWEL A, E, I, O, U (PITCH shifts it) |
| KARPLUS | hits in the mix pluck a string under it | pluck brightness |

The top of the RESO knob goes past unity feedback: COMB, CHORD and KARPLUS sing on their own and MODAL rings for up to two minutes, while the input keeps coming through. Every loop runs through a soft clipper, so it sings instead of exploding.

### MIX

| Setting | Range | What it does |
|---|---|---|
| LAW | LINEAR / EQ POWER | linear has no level bump when the drives are clean |
| IN TRIM | ±12 dB | input level into everything |
| CV BASE | 0-100% | |

### SQUASH

The master section after MIX, so it acts on the blended signal, dry included. The knob pushes 0 to +24 dB into the compressor and then the clipper; the compressor's ratio ramps in over the first third. Near-silence is left alone (no gain pushed into the noise floor).

| Setting | Range | What it does |
|---|---|---|
| COMP | OFF / GLUE / SLAM | GLUE: -10 dB, 2.5:1, 10/150 ms. SLAM: -18 dB, 20:1, 0.5/60 ms. Both with static make-up |
| CLIP | SOFT / TANH / HARD / TAPE / FOLD | the master clipper's curve |
| CEILING | -12 to -4 dB | where the clipper tops out. -4 dB is the most the output is allowed to reach, whatever OUT is set to: any hotter and SMASH with SHIFT up could tip one channel of the output path into a flipped, distorted state until it saw silence |
| OUT | -24 to +6 dB | final level |

### CV OUTS

Each of the six outs picks a source, a polarity and an offset. The live line shows the volts at each jack.

| Setting | Range | What it does |
|---|---|---|
| OUT n | source, below | |
| n POLARITY | POS / NEG / BIPOLAR | POS 0..+5 V, NEG 0..-5 V, BIPOLAR -5..+5 V |
| n OFFSET | -5.0 to +5.0 V | added after the polarity (clipped to ±5 V). With OUT set to OFF the jack just puts out the offset |

Defaults: 1 ENV LOW, 2 ENV FULL, 3 ENV HIGH, 4 BITE (all POS), 5 MOT LFO, 6 CHAOS X (BIPOLAR).

| Source | What it follows |
|---|---|
| ENV FULL / LOW / MID / HIGH / SIDE | envelope of the input: whole mix, below ~150 Hz (kick), 300 Hz-2 kHz, above ~4 kHz (hats, air), stereo difference. In dB over ENV RANGE, so quiet parts still move it |
| TRANSNT | a 150 ms decay fired by each hit |
| BITE | how hard the drives are clipping |
| SQ GR | SQUASH gain reduction (0-18 dB) |
| S&H | a new random value on each hit |
| MOT LFO | the MOTION LFO |
| FREE LFO | a sine at LFO RATE |
| CHAOS X / Y | a Lorenz attractor at LFO RATE |

Unipolar sources (envelopes, TRANSNT, BITE, SQ GR) use their 0..1 as is; bipolar ones are folded onto 0..1 for POS and NEG.

### OUT SETUP

| Setting | Range | What it does |
|---|---|---|
| CLOCK L / R | METER / TRANSNT / BITE / OFF | METER: the LED is a level meter (the jack carries the dimming pulses). TRANSNT: 10 ms pulse per hit. BITE: high while the drives clip hard |
| ENV REL | 10-500 ms | envelope release |
| ENV RANGE | 24 / 36 / 48 dB | how much level range the envelopes cover |
| HIT SENS | LOW / MED / HIGH | transient detector sensitivity |
| LFO RATE | 0.02-20 Hz | FREE LFO and chaos speed |
| METER | FAST / MED / SLOW | LED meter fall (15 / 40 / 120 ms) |
| METER SRC | INPUT / OUTPUT | what the meters follow |

### BUTTONS

Each button and its gate jack share one input, so a gate does exactly what the button does.

| Setting | Range | What it does |
|---|---|---|
| FREEZE DO | SMASH / BYPASS / KILL LOWS / MUTE | default SMASH |
| FREEZE | MOMENT / LATCH | on while held, or each press toggles. Default MOMENT |
| SYNC DO | as above | default BYPASS |
| SYNC | MOMENT / LATCH | default LATCH |

- **SMASH:** +18 dB into Drive A (and at least 35% DRV), Drive B to full, SQUASH to full. On release SQUASH's compressor rides the level back down with the drives, so there's no dip afterwards, also when a gate fires SMASH in time with the music. The drives and the DC blocker also let go ten times faster for the first 12 ms, so an offset built up while SMASH was held (a crusher on Drive B after a stage with its OUTPUT up) can't leave the output stuck at the ceiling: that was a 50 ms blink of silence after every SMASH.
- **BYPASS:** crossfades to the untouched input (latency-matched, still through SQUASH so levels compare).
- **KILL LOWS:** HPF up to at least ~250 Hz.
- **MUTE:** output off (smoothed).

### PRESETS

| Setting | What it does |
|---|---|
| SLOT | 1-8, shows SAVED or EMPTY |
| LOAD | turn to GO: loads the slot |
| SAVE | turn to GO: stores the current settings in the slot |

Presets store every page setting (types, page values, CV BASEs, output map, button actions). Knobs are live, so knob positions aren't stored.

### SYSTEM

| Setting | What it does |
|---|---|
| OVERSAMPLE | 4x (default), or OFF for aliasing grit and less CPU |
| KNOB POP | ON: turning a knob switches to its page |
| BLOCK | audio block size. **4 QUIET** (default): no whine. 16 and 48 MAX CPU leave more CPU for very heavy patches, but the whine comes back (3 kHz, 1 kHz). Kept when presets load |
| UPDATE | turn to GO: reboots into the Daisy bootloader and waits for a firmware upload |
| INIT ALL | turn to GO: every setting back to default |

The live line shows CPU load now and peak. The peak resets when BLOCK changes; right after power-up it includes the start-up spike.

**About the whine.** The processor's power draw rises while it works on a block of audio and drops while it waits, and that pulse leaks into the outputs as a tone at the block rate. Earlier builds worked in 48-sample blocks, a 1 kHz whine with harmonics; 4-sample blocks put it at 12 kHz. Small blocks are affordable because the audio code runs from the H750's ITCM (zero-wait instruction memory, `firmware/kali_sram.lds`) instead of being pulled through the 16 KB instruction cache every block, knobs, gates and CV outs run on their own 1 kHz timer below the audio, and the six effect reconfigurations are spread one per block.

## How CV in works

On Kali each big knob is a passive attenuator on its CV jack, and the jack is normalled to +5 V. With nothing plugged in the knob works normally. With a cable in, the knob sets how much of the CV gets through; the knob and the CV can't simply add, because that's how the hardware is wired. The **CV BASE** setting on each page adds an offset, so a patched knob can move around a centre other than zero. A knob that keeps moving for more than 2 s (CV, not a hand) stops switching pages until it settles.

The two mini knobs (RESO, SQUASH) have no CV.

## Saving

Settings save themselves 3 seconds after your last change and come back at power-up. The current settings and the 8 preset slots live in the last 64 KB of the Patch SM's 8 MB QSPI flash (offset 0x7F0000), outside both regions the bootloader writes. A firmware with a different settings layout starts from defaults rather than loading mismatched data.

## Building

Needs [libDaisy](https://github.com/electro-smith/libDaisy) (built against commit `0808720`, Sept 2026) and the Arm GNU toolchain 14.2.

```bash
cd firmware
make LIBDAISY_DIR=/path/to/libDaisy GCC_PATH=/path/to/arm-none-eabi/bin
```

The output is `firmware/build/KaliSmash.bin`, a `BOOT_SRAM` app (runs from SRAM, stored in QSPI by the Daisy bootloader). `firmware/kali_sram.lds` is libDaisy's SRAM linker script plus an `.itcm_text` section: the DSP (`ks::`), the audio callback and libDaisy's audio interrupt path run from ITCM, copied in by `main.cpp` from `.preinit_array` before any constructor runs. Delay lines live in SDRAM. `hwtest/` is the hardware bring-up firmware used to confirm the pin map (a plain internal-flash app).

## Offline harness

`harness/render.cpp` runs the exact DSP code on a Mac, so sounds can be judged before flashing:

```bash
clang++ -std=c++17 -O2 -o harness/render harness/render.cpp
harness/render test                       # the test suite
harness/render make-loop loop.wav         # a stereo test loop
harness/render in.wav out.wav a.type=FUZZ a.amt=0.7 re=0.6 re.type=MODAL mo=0.5 mo.type=CHAOS
```

The tests cover the oversampler null (wet and dry line up to the sample), drive loudness never dropping as DRV rises, SHAPE making a clear difference on every type, HPF self-oscillation level and pitch, every MOTION and RESO type staying finite and bounded, HAVOC ringing on past unity feedback and its CRUSH darkening the sweep, SHIFT leaving nothing behind when it's turned down, no level dip after SMASH (held, or fired by a gate in time with the music), no silence after SMASH with crushers and OUTPUT up, the output never passing -4 dBFS (SMASH held, SHIFT up, any clip type, CEILING and OUT asked for more), 4-sample audio blocks sounding the same as 48 (bit-exact on steady settings for every type but SHIFT, every 50 ms within 0.5 dB with knobs moving, SMASH on a rhythm and SHIFT on), the RESO freeze, BYPASS nulling against the clean input (-97 dB) and the output sources staying in range. The keys accepted on the command line are listed at the top of the file.

## Repo layout

| Path | What's there |
|---|---|
| `dsp/` | all the audio code, plain C++ with no platform dependencies: `chain.h` (the whole chain), `drive.h`, `oversampler.h` (+ `halfband_coefs.h`), `svf.h` (SVF + MS-20 HPF), `motion.h`, `reso.h`, `squash.h`, `outs.h`, `util.h` |
| `firmware/` | Kali app: `main.cpp` (UI, pages, 1 kHz control timer, audio callback, saving), `kali_hw.h` (OLED and DAC7554 drivers, pin names), `kali_sram.lds` (linker script with the ITCM section) |
| `harness/` | offline renderer and tests |
| `hwtest/` | hardware bring-up firmware |
| `tools/` | `flash-kali.sh`, `halfband.py` (generates the oversampling filters), `boot_emu.py` (Unicorn emulator used to boot-check builds and count CPU) |
| `release/` | the current firmware, the Daisy bootloader and its licence, and the libDaisy, ST and Arm licences for the firmware image (`LICENSE-libDaisy.txt`) |
| `docs/` | `DESIGN.md` (full design and build history), `PINMAP.md` (confirmed hardware map) |

## Design notes

- **CPU:** in 4-sample blocks a heavy patch (both drives up, MOTION and RESO on) peaks at about 75% on hardware; in 48-sample blocks it was about 35% plus the whine. Small blocks only cost that little with the audio code in ITCM: from SRAM through the instruction cache the same patch peaked past 100% at 4 and the dropped blocks sounded like crush. The drives and oversampler work a block at a time with one type decision per block; SQUASH uses fast log and exp.
- **Levels:** the Bribes rule. Every drive gets louder as DRV rises, never quieter; only SQUASH catches the top.
- **HPF audio FM:** each channel already has its own filter, so per-channel FM is all the stereo movement needs; SPREAD is a fixed L/R offset on top, and SPREAD FM moves that offset with the audio (the two cutoffs go opposite ways), which is what turns a mono mix into stereo chaos. The cutoff glides on the knob only (5 ms), so the FM isn't smoothed away, and it runs through a per-sample Pade tan instead of `tanf`.
- **Output stages:** Kali's CV out stages invert (higher DAC code = lower voltage); the firmware flips it, so POS really is positive.

`docs/DESIGN.md` has the full design, the reasoning behind each block and the hardware feedback that shaped each test build.

## Credits and licences

KALI SMASH's DSP and firmware are original code. Ideas and our own earlier code come from the Bribes Deluge firmware (the drive curves, the v1.27 crushers). The G.711 mu-law segment idea follows Mutable Instruments Clouds/Beads (MIT). The platform is Electrosmith's libDaisy (MIT), which brings in STMicroelectronics' HAL and USB library and Arm's CMSIS; their licences are in `release/LICENSE-libDaisy.txt` and go with every copy of the firmware. `release/dsy_bootloader_v6_4-intdfu-2000ms.bin` is Electrosmith's Daisy bootloader, MIT licensed (`release/LICENSE-DaisyBootloader.txt`). Stock Kali firmware was only examined to confirm the hardware pin map; none of its code is used.

### Licence

Required Notice: Copyright 2026 Bribery (https://thisisbribery.com)

KALI SMASH is licensed under the [PolyForm Noncommercial License 1.0.0](LICENSE.md), plus two additional permissions. Full terms are in [LICENSE.md](LICENSE.md).

- **Free for noncommercial use.** Use it, study it, change it and share it.
- **Forks are welcome** on the same noncommercial terms. Keep the `Required Notice:` line, include or link the licence, and credit Bribery's KALI SMASH.
- **Make and sell music with it**, including paid gigs, sessions and releases.
- **Don't sell it.** No selling the firmware, the code, changed versions, pre-flashed modules or paid packs that include it without written permission.
- **dsp.coffee**, the maker of the Kali, may use it commercially for free with visible credit to Bribery, for example as official Kali firmware. Anything beyond that needs a written agreement with Bribery.

The licence covers Bribery's own work only. libDaisy, the ST and Arm parts and the Daisy bootloader stay under their own licences. For any other commercial use, contact Bribery through [thisisbribery.com](https://thisisbribery.com).
