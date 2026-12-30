# RESON8

![RESON8 on the FM-1](docs/card.png)

**A hybrid 8-track drum and synth computer for the M-VAVE FM-1.**
Created by r0dian / qu0ne. Open source, GPL-3.0.

RESON8 turns the FM-1 into an eight track groovebox. Each track has its own synthesized drum voice, its own steps and its own length. Template B swaps the last two tracks for a mono synth and a three voice poly synth. Two global envelopes can shape any set of tracks together. Patterns can be grown, mutated and evolved, and every track can go to the computer on its own USB audio channel.

## Features

- **8 tracks.** Template A: eight drum engines (exciter, body, character, filter, output). Template B: six drums, a mono synth on track 7 and a three voice poly synth on track 8 (two oscillators and a sub, a mixer, a filter, two envelopes).
- **Sequencer.** Up to 64 steps per track, each track with its own length, division and swing. Per-step note, velocity, chance, conditions, ratchets, micro timing, note length and chords. Parameter locks recorded live.
- **16 patterns per project.** Each pattern remembers its mutes. Mutes and solos wait for the next bar.
- **Song mode.** 64 rows, up to 16 repeats each, set to play once and stop (ON END) or loop (ON LOOP).
- **Arpeggiator.** Modes, time, range and scale, with hold. It can be recorded into the steps.
- **Two global envelopes.** They belong to the project, not to one sound. Each follows the tracks you choose and can gate their levels together, so a kick can make the bass and pads breathe. They also work as modulation sources.
- **Modulation.** Four LFOs, free or locked to the tempo. Two 16-slot matrices: TRACK slots move one track's sound or steps; GLOBAL slots move the effects, the envelopes and the arpeggiator.
- **Mutate.** Seed new patterns and kits, mutate what is there by an amount, or evolve a pattern into the next one. Undo is always one press away.
- **Effects.** Delay (tape, ping, dual), reverb, a four band EQ, a compressor with a tube simulator, a limiter, and nine mastering presets.
- **USB audio.** STEREO sends the full mix with effects. 1-8 DRY sends each track on its own channel with no effects, for mixing on the computer.
- **MIDI.** Channels 1 to 8 play tracks 1 to 8 (synth notes held until note off, the poly track plays three notes at once). Clock, start and stop in, or SYNC off to use it as a sound module. Over USB or the MIDI jack.
- **Sounds you keep.** 32 projects and 128 sound patches shared by every project. Track names. A starter project and default patches on a new unit.
- **Companion app.** `companion/RESON8 Companion.html` (Chrome or Edge) saves and restores whole projects and patches over USB.
- **Manual on the unit.** GLO > MANUAL, and the same text in [MANUAL.md](MANUAL.md).
- **Your look.** Themes, accent colours, shades and fonts.

The FM-1 shows up on the computer as **FM-1 RESON8**, for MIDI and for audio.

**[Play it in your browser](https://qu0ne.github.io/RESON8/play/)**: the firmware's own code, compiled to WebAssembly, with an on-screen FM-1 (Chrome, Edge, Firefox or Safari).

## Screens

| | | |
|---|---|---|
| ![HOME MIX](docs/screens/home-mix.png) | ![HOME MASTER](docs/screens/home-master.png) | ![a drum sound](docs/screens/sound-drum.png) |
| ![the poly synth](docs/screens/sound-poly.png) | ![the sequencer](docs/screens/seq-grid.png) | ![poly steps with chords](docs/screens/seq-poly-chords.png) |
| ![a global envelope](docs/screens/env-global.png) | ![the tracks an envelope follows](docs/screens/env-tracks.png) | ![an LFO](docs/screens/mod-lfo.png) |
| ![the delay](docs/screens/fx-delay.png) | ![the output and mastering](docs/screens/fx-output.png) | ![the splash](docs/screens/splash.png) |

All screens are captured from the firmware's own drawing code.

## Install

The easiest way is [The FM-1 Firmware Hub](https://thefirmwarehub.com/): find RESON8 and press Install. You can also download the `.fwsc` from this repository's Releases and install it with the hub or M-VAVE's updater.

RESON8 accepts both FM-1 flash chips (Puya P25Q80 and UC25HQ80) and includes the update loader, so you can always go back to another firmware.

## Build it yourself

You need Windows with WSL's Ubuntu (`wsl --install -d Ubuntu-24.04`), or any x86-64 Linux.

1. Download or clone this repository.
2. On Windows, double-click `BUILD FIRMWARE (Windows).bat`. On Linux, run `sudo bash build-inside-linux.sh`.
3. The firmware appears in `output/` as `reson8-fm1-v<version>.fwsc`.

The first build downloads the JieLi toolchain, the parts of the AC79 SDK it needs, and Kitten Rack at a pinned commit (about 1 GB, kept in a cache). Later builds take a minute or two.

### What is in here

- `reson8-files/` — RESON8's source: everything under `firmware/src/` (one translation unit, `modular.c`, which includes the `warp8/` engine, sequencer and UI files), the USB stack with 8-channel audio (`usb.c`), and `tools/` (build script, font and table generators, the desktop preview and storage tests).
- `build-inside-linux.sh` — resets Kitten Rack to the pinned commit, lays `reson8-files/` over it, and builds.
- `companion/` — the companion web app and its tests.
- `defaults/` — the starter project and default patches built into the firmware (`reson8-files/tools/mk_defaults.py` turns them into `w8_defaults.h`).
- `docs/` — the card picture, the screens, and `docs/play/`, the browser player (GitHub Pages). `sh reson8-files/tools/wasm/build.sh` rebuilds its `reson8.wasm` from the same source (needs clang and wasm-ld).

### Tests

From `reson8-files/`:

```
gcc -O1 -Ifirmware/src -o w8_preview tools/w8_preview.c -lm && ./w8_preview screens/
gcc -O1 -Ifirmware/src -o w8_flashtest tools/w8_flashtest.c -lm && ./w8_flashtest
```

The preview runs the firmware's UI and sound code on the desktop, checks behaviour and draws every screen. The storage test runs the flash store, projects, patches, power cuts and the companion link against a simulated flash.

## Credits and licence

RESON8 is by r0dian / qu0ne, released under the GNU General Public License v3.0 (see [LICENSE](LICENSE)).

It is built on [Kitten Rack](https://github.com/BlackKittenDevices/kitten-rack) by Black Kitten Devices (GPL-3.0), whose drivers, update loader and build script it uses at a pinned commit, and on the JieLi AC79 toolchain and SDK. See [CREDITS.md](CREDITS.md).

Installing firmware is at your own risk.
