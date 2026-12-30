# Changelog

## 1.0.2 (2026-12-29)

- New firmware identity, FM-1_658 plus the version (1.0.2 is FM-1_65810002), so it fits The FM-1 Firmware Hub's 3 to 8 digits. Nothing else changes on the unit.
- RESON8 in the browser: docs/play, the firmware compiled to WebAssembly with an on-screen FM-1.

## 1.0.1 (2026-12-29)

- **PREVIEW option** (GLO > OPTIONS), off by default. When on and stopped, a sound you turn on EDIT plays when the knob comes to rest, at the last note you played on that track, so you stay in your key. When off, nothing plays until you press a key. PRESET's new sound follows the same setting.
- GLO has a new OPTIONS section; MANUAL moves one place along.
- The manual describes the option.

## 1.0.0 (2026-12-28)

First release.

- Eight tracks: eight drum engines (template A), or six drums with a mono synth and a three voice poly synth (template B).
- Sequencer: 64 steps per track, own length, division and swing; note, velocity, chance, conditions, ratchets, micro timing, note length, chords; parameter locks recorded live.
- 16 patterns per project, each with its own mutes; mutes and solos change on the bar.
- Song mode: 64 rows, up to 16 repeats, OFF / ON END / ON LOOP; SEL + SAVE on the SONG page clears it.
- Arpeggiator with hold, recordable into the steps.
- Two global envelopes that follow chosen tracks, can gate their levels together and modulate anything.
- Four LFOs and two 16-slot modulation matrices (track and global).
- Mutate: seed pattern, seed kit, mutate pattern, mutate kit, evolve to next, random and clear modulation; undo.
- Effects: delay, reverb, four band EQ, compressor with a tube simulator, limiter, nine mastering presets.
- USB audio: STEREO (the mix with effects) or 1-8 DRY (each track on its own channel).
- MIDI: channels 1-8 play tracks 1-8 with held synth notes and a three voice poly track; channels 9-16 play tracks by note; clock, start and stop in, with a SYNC switch.
- 32 projects, 128 shared sound patches, track names, a starter project and default patches on a new unit.
- Companion web app to save and restore projects and patches over USB.
- The full manual on the unit (GLO > MANUAL).
- Shows up over USB as FM-1 RESON8.
