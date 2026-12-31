# Whittle

A polyphonic subtractive synthesiser you can take from a listening exercise into a song. Built for Apple Silicon Macs on macOS 13 or later. Available as an instrument in VST3 and AU, and as a standalone app. All sound comes from the same C++20 engine. No samples, accounts, microphone, licence server or tutor required.

## Your first match

1. **Open Learn.** The app starts on Blue Door in Stage 1, Source. Later it picks up where you left off. In a DAW put Whittle on a MIDI instrument track and choose **Learn**.
2. **Hold a note.** Use your MIDI keyboard or hold **Space** in the standalone app. Tap **Return** in the app, or click the **TARGET / YOURS** switch, to hear the same note on both sounds. In a DAW the computer keyboard stays with the host.
3. **Change one thing on YOURS.** Flip back and forth while the note rings. To compare how the sounds begin, play the note again.
4. **Press Check.** If the sounds differ, try the listening cue and check again. A match earns a tick and an explanation. Different settings can produce a match.
5. **Follow the orange button.** After a match, read the explanation. The button names the next unfinished exercise or stage. On a first run through Blue Door it offers **Next exercise · Empty Bottle**. **Keep Yours** takes your version into Play as the song sound.

If the room is quiet, check the app's audio and MIDI settings, your output device and whether the controller input is enabled. In a DAW, arm the instrument track or enable input monitoring. Start with a low monitoring level, particularly before exploring self-oscillation.

## Finding your place

**On the left, work down the list.** The highlighted row is where you are. A tick means you matched the sound by ear. So **Exercise 3 of 5** on Paper Boat and **1 of 5 matched** can both be true. If Blue Door has the only tick, click **Empty Bottle** to fill the gap. Clicking the highlighted row leaves your attempt alone.

**To skip or revisit, choose a name or stage.** The arrows move one exercise at a time. The menu takes you anywhere in the course. Changing exercise starts a new attempt. At a stage boundary **Still to match** points back to an unfinished exercise. After the last exercise Whittle can take you back to earlier gaps.

**On the right, play the synth.** Each stage adds controls. Stage 4 opens **Layers** with **New in Stage 4** beside the second oscillator. Try **Brightness** to shape the filter, then return to **Layers**. Changing a synth tab keeps the same exercise, target and settings.

There are **40 exercises in seven stages**. The eighth setting, **Studio · all controls**, is a switch at the top. Press it to try every control on this sound. Press it again to return to the lesson's controls.

## How to read the panel

The scope shows two cycles referenced to the most recent note. The spectrum compares the audio entering the filter with what comes out. The fine line is a small-signal guide to the last voice. In a chord each voice has its own cutoff. Drive, resonance and moving envelopes can make the measured bars depart from the line. Drag the glass sideways to move cutoff and vertically from Stage 2 to change resonance.

**Try this with the scope.** In Stage 1, choose Saw and open the filter. Listen for the octave above your note. Select Pulse. At its starting width it is a square. Watch the second, fourth and sixth harmonics fall away. Change back to Saw and close the filter. Can you make it as soft and still hear the octave?

**TARGET** hides both traces and the meters. The knobs still belong to YOURS. Editing the sound brings you back to it. **Peek** puts the two sounds on the glass. **Reveal** gives you the settings and a short explanation. Choose **Again, by ear** to hide the answer, then match it from a fresh start to earn the tick.

Right-click a control to teach it a MIDI knob or fader. Turn through its current value before it takes over. Right-click the paddle to teach it a pad. Use a spare note or momentary button. Your mappings and lesson history live on this Mac, outside the DAW song.

## What each stage adds

| Stage | What to listen for | New controls | Targets |
|---|---|---|---:|
| 1 · Source | Hollow or simply darker? | Wave and cutoff | 5 |
| 2 · Brightness | Where does brightness settle? How fast does it get there? | Resonance, filter envelope amount and ADSR | 6 |
| 3 · Shape | Did the note get darker or quieter? | Amp ADSR and pulse width | 6 |
| 4 · Layers | Count the pitches, then listen below and above them. | Oscillator 2, both levels, octave intervals and fine tuning, sub and noise | 6 |
| 5 · Motion | Is pitch, brightness, pulse width or level moving? | Two LFOs and velocity response | 6 |
| 6 · Touch | Strike two notes separately, then overlap them. | Unison, detune, stereo spread, poly/mono/legato, glide and drive | 5 |
| 7 · Routes and space | What moves what? What continues after you lift your hand? | Four modulation rows, chorus and delay | 6 |
| 8 · Studio | Play across the keyboard and make the part fit the song. | Ladder and SVF, slope, response, tracking, self-oscillation, sync, ring, extra source and timing controls, four more routes | — |

In **Play**, lowering the stage parks controls under their plates. Lift those plates again to recover the settings. Output trim is always available and excluded from scoring.

## Put it in a song

- **Play** opens at Stage 8 in a new plug-in instance. Start from Fresh Block or one of the playing sounds. Play is the only mode in which sound edits write DAW automation.
- **Learn** parks the song patch. The DAW saves the song, including its Play stage and settings behind plates. The exercise, Target switch, pairing and answer stay out of the song. Closing the plug-in editor, reloading the session or beginning an offline bounce returns you to the song. The instrument also responds to the host's recording flag.
- A live audition still reaches the track output. A recorder downstream can capture it. Use a separate practice track if a session is rolling. **Keep Yours** deliberately writes a patch to Play, so turn off automation recording before using it.
- **Presets** save the effective sound at the chosen stage. Use the **…** menu to save your attempt as a portable `.whittlepreset` or to go back one sound in Play. A covered control comes back at its neutral value. Songs preserve the parked positions. Presets normally live in `~/Library/Audio/Presets/Will Worth/Whittle/`.
- **The app** starts in Learn at Stage 1, then resumes. Progress and MIDI assignments live in `~/Library/Application Support/Dawn Cairn/Whittle/`. The standalone host keeps audio settings and song state separately.

## Working with a tutor

Read [Pair a tutor](TUTOR.md) for a one-minute session, a coaching prompt, the private file interface, independent rendering and comparison. Leave Tutor off and the instrument, exercises and scoring all work offline.

## Build and verification

From the repository root with CMake, Ninja, Apple's command line tools and the pinned JUCE checkout available:

```sh
cmake -S . -B build-whittle -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DINSTALL_AFTER_BUILD=OFF \
  -DCMAKE_JOB_POOLS=linking=1 -DCMAKE_JOB_POOL_LINK=linking
cmake --build build-whittle --parallel 2 --target Whittle_All whittle_cli \
  whittle_render whittle_match whittle_session whittle_stress whittle_listen dawn_lab dawn_au
ctest --test-dir build-whittle -R '^whittle_' --output-on-failure
build-whittle/whittle/whittle_session --cli "$PWD/build-whittle/whittle/bin/whittle" --out "$PWD/build-whittle/screens"
build-whittle/whittle/whittle_stress --seconds 600 --rate 48000
build-whittle/whittle/whittle_stress --seconds 600 --rate 96000
```

The app, AU and VST3 are under `build-whittle/whittle/Whittle_artefacts/Release`. These checks need no sound hardware. The editor tests use a private temporary data directory. They exercise session recall, real file exchange and CLI commands without touching a song or the learner's progress. The two stress trials render ten minutes of audio as fast as possible and print block timings. For a useful measurement, let other builds finish first.

## Check an installation on a Mac

The optional test host loads the installed VST3 and registered AU. It sets the playing sounds through the actual automation controls, saves the native wrapper states, then reopens them in a separate process at a different block size. It compares both channels of every render to the same MIDI performance through the offline engine. It leaves the small session fixtures in a new temporary directory for inspection.

The separate Cocoa test embeds the installed AU in an offscreen view. It clicks through all 25 playing sounds and all 40 lessons in both directions, then tries the lesson list, Layers, the other tabs and Studio. It locates the buttons through macOS accessibility, sends native mouse clicks and checks the sound the host would save. Events stay inside the test view.

```sh
cmake --build build-whittle --parallel 2 --target whittle_host whittle_cocoa
build-whittle/whittle/whittle_cocoa
scratch=$(mktemp -d)
build-whittle/whittle/whittle_host --save "$scratch/sessions"
build-whittle/whittle/whittle_host --recall "$scratch/sessions"
auval -v aumu Whtl WWrt
pluginval --strictness-level 10 --validate "$HOME/Library/Audio/Plug-Ins/VST3/Whittle.vst3"
pluginval --strictness-level 10 --validate "AudioUnit:Synths/aumu,Whtl,WWrt"
```

For a separate **silent hardware run**, `build-whittle/whittle/whittle_session --silent-device 600` uses the clock of the current Core Audio output device for ten minutes. It matches the test stream to the device rate and checks both rates again at the end. It plays 16 keys with four unison voices on each side, switches the paddle and checks callback timing. It keeps the synth signal in memory and sends zeros to the device. It opens no input and leaves the device rate, buffer size and volume alone.
