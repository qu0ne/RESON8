# RESON8 manual

The same text as GLO > MANUAL on the FM-1. Buttons and knobs are in `CODE`; topics in **bold**.

## RESON8

An eight track drum and synth computer. Every track has its own sound, its own steps and its own length.

**Template A:** eight drum tracks.

**Template B:** six drum tracks, a mono synth on track 7 and a three voice poly synth on track 8.

`GLO` > SETUP `K1` picks the template, and asks first.

Here: `K1` scrolls, `K2` jumps from chapter to chapter.

## GETTING AROUND

The buttons open the pages: `HOME`, `EDIT` (the sound), `SEQ`, `ARP` (patterns, song and arpeggiator), `FX`, `LFO` (modulation), `ENV` (the global envelopes) and `GLO`.

`SELECT` moves through a page's sections. The dots bottom right count them.

`ALGO` picks the track. `K1` to `K4` change what is written above them. `PRESET` browses.

`OCT-` and `OCT+` move the keys an octave. On `SEQ` they turn the page of sixteen steps. Hold `OCT` while you turn a knob for big steps.

Hold `SEL` to see its shortcuts.

While playing, every change you make is heard at once. Stopped, press a key to hear the sound, or switch on **PREVIEW** (`GLO` > OPTIONS): then the track plays each time a knob comes to rest, at the last note you played on it, so you stay in your key.

## PLAYING

`PLAY` starts and stops.

On `HOME` the bottom keys play tracks 1 to 8 and pick the track.

The top keys mute when pressed once, double press to solo. They are latched to the BAR, and will re-engage at the start of the next bar.

On the other pages every key plays the track in view, at its own pitch.

`SEL` and a top key mutes from any page.

## SEQUENCER

`SEQ` shows the track's steps. The bottom keys are the sixteen steps of the page: tap one to switch it on or off.

Hold a step and turn a knob to change only that step. Stopped, the step plays when the knob rests, so you hear what you set.

**GRID:** note, velocity, chance, condition.

**TIMING:** length (1 to 64), division, swing.

**STEP:** ratchet, its shape, micro timing, note length.

**LOCKS:** Locked Parameters for that step.

A new step takes the last note you played.

## RECORDING AND LOCKS

`REC` arms recording. While it runs, play the keys to write notes, and turn knobs to write locks: the sound changes on those steps only.

On LOCKS, hold `SEL` and turn a knob to take that lock off. `SEL` and `SEQ` there clears all of the track's locks.

## PATTERNS AND SONG

**ARP > PATTERNS:** sixteen patterns in each project. A bottom key picks one; while playing it changes at the next bar. Hold one key and press another to copy it there.

Each pattern remembers its own mutes.

**ARP > SONG:** 64 rows. Bottom keys write patterns into the rows, `K3` sets how many times each one plays (up to 16). `PLAY` on this page starts from the row in hand.

**SONG** (`K4`): **OFF** plays the pattern in hand; **ON END** plays the rows once and stops after the last; **ON LOOP** goes round and round.

Tap `SEL` twice to take a row out. `SEL` and `SAVE` on this page clears the whole song.

## ARPEGGIATOR

**ARP > ARP:** mode, time, range and scale. Hold keys and it plays them. `PRESET` switches HOLD. With `REC` on, what it plays is written into the steps.

## SOUND

`EDIT` opens the track's sound shaping parameters. A drum runs exciter, body, character, filter, output. The synths have two oscillators and a sub, a mixer, a filter and two envelopes.

Playing, every knob here is heard at once. Stopped, with **PREVIEW** on, the track plays when the knob rests, at the last note you played on it.

`PRESET` makes a new sound for the track.

`SAVE` on this page opens the patches: 128 sounds shared by every project. SAVE, LOAD (turn `K1` to hear them), RENAME, DELETE, and TRACK to rename the track itself.

## MIX AND EFFECTS

**HOME > MIX:** level, pan, send A to the delay, send B to the reverb.

**FX:** delay, reverb, a four band EQ, a compressor with a tube simulator, and the output. `PRESET` picks the delay and reverb modes.

**HOME > MASTER** shows the tempo, the meters, the DSP load and what USB costs.

## MASTERING PRESETS

**FX > OUTPUT** `K4` sets the EQ, the compressor, the tube and the limiter in one turn. Change anything after it as you like.

**RESET:** as a new project has it.

**GLUE:** a slow attack and medium release hold the mix together and let the hits through.

**PUNCH:** the slowest attack and a fast release, part parallel: the transients jump out.

**CLUB:** the low end up, a gentle smile, pushed harder into the limiter: loud.

**WARM:** more tube, the top rolled off a little.

**AIR:** the low mids cleared, the top lifted.

**NY PARA:** squashed hard and blended in under the dry mix, New York style.

**GENTLE:** barely there, for a mix that is nearly done.

**BYPASS:** nothing on the master at all.

## MODULATION

`LFO`: four LFOs, free or locked to the tempo.

Two matrices of sixteen slots. **TRACK** slots move one track's sound or the steps it plays. **GLOBAL** slots move the shared effects, the two envelopes and the arpeggiator.

A slot is a source, a destination, a track and an amount. `PRESET` steps through the slots.

**Sources:** LFO 1 to 4, ENV 1 and 2, velocity, random.

## GLOBAL ENVELOPES

`ENV` holds two envelopes, EG 1 and EG 2. They belong to the whole project, not to one sound, and that is what makes them special.

Each one follows the tracks you choose: on the EG TRACKS page, `ALGO` picks a track and `K2` switches it in or out. A hit on any of them starts the envelope again.

With **GATES** on it shapes all their levels at once, like one hand on every fader: the kick can make the bass and the pads breathe, or the whole kit can pump together.

As ENV 1 and ENV 2 in the matrix it moves anything else: a filter, the reverb, the arpeggiator, even the other envelope's stages. Their own attack, hold and decay are destinations too.

## MUTATE

**HOME > MUTATE:** choose an action, how much it changes (AMOUNT) and which tracks it touches (SCOPE: all, the drums, the melody or this track). `SEL` twice executes the action. **FREEZE** keeps a track out of it.

**SEED PATTERN:** a brand new pattern, written from scratch. A seed is the number a pattern grows from; each new seed grows a different one, in its own style.

**SEED KIT:** brand new sounds for the tracks, grown the same way.

**MUTATE PATTERN:** changes some of the steps that are there. AMOUNT says how many.

**MUTATE KIT:** nudges the sounds that are there, by the AMOUNT.

**EVOLVE TO NEXT:** copies this pattern into the next empty one and lets the copy drift. This one stays as it was. Press it again for a chain.

**RANDOM MODULATION:** fills the matrices with new connections.

**CLEAR MODULATION:** empties both matrices.

Tap `SEL` on any page and it offers to randomize that page; tap again to do it. `SEL` and `HOME` undoes.

## SEL SHORTCUTS

Hold `SEL` and press `EDIT`: a new sound for the track. `SEQ`: clear the track. `SAVE`: clear the pattern (on SONG: the song). `HOME`: undo. `ARP`: mutate the pattern. `FX`: mutate the kit. `GLO`: evolve to the next pattern. A top key: mute.

## SAVING

`SAVE` opens the projects: 32 places. SAVE, LOAD, DELETE, NEW. Projects are kept only when you save them, so save before you switch off. The settings keep themselves.

## SYNC AND USB

MIDI in, over USB or the MIDI jack.

**Channels 1 to 8** play tracks 1 to 8. A synth note holds until its note off: the poly track plays three notes at once, the mono track the newest. A drum track plays at C3 as it was made, higher and lower around it.

**Channels 9 to 16:** notes 36 to 43 play tracks 1 to 8; other notes play the track in view, or the arpeggiator.

**SYNC** (`GLO` > SETUP `K3`): ON, clock, start and stop from outside run RESON8 and the tempo reads SYNC. OFF, it ignores them and plays as a sound module on its own clock.

USB audio is set in `GLO` > SETUP `K2`.

**STEREO:** the mix with its effects.

**1-8 DRY:** each track on its own channel with no effects, for mixing on the computer.

The companion app, RESON8 Companion.html in Chrome or Edge, saves and brings back projects and patches over USB.

## GLO

**TEMPO:** BPM, global swing, key and scale.

**DESIGN:** theme, accent, shade and font. `PRESET` tries the next theme.

**SETUP:** template, USB out, MIDI sync, button lights.

**OPTIONS:** PREVIEW, off from new: stopped, a sound you turn plays when the knob rests, at the last note you played on that track.

**MANUAL:** this.

created by r0dian / qu0ne
