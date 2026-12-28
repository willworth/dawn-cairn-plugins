# Tintype

A photographic keyboard. Drop in the ping of a cup, a single guitar harmonic or a long vowel. Play its colour across the keys, stretch the attack over several seconds or stay inside a single instant.

![Tintype playing four notes with the Porcelain Keys preset](screenshots/tintype.png)

## First minute

1. Open Tintype as an instrument or run the standalone app. **Porcelain Keys** is ready to play. Click a key, or play a MIDI keyboard. The lower part of an on-screen key plays louder.
2. Switch on **Latch** and play two or three keys. Drag up and down through the picture. The bright line follows the part of the sound you can hear. **Fix** takes you straight to the chosen frame. **Hush** silences everything.
3. Drop a WAV, AIFF or FLAC onto the panel, or click the aperture to browse. Start with one isolated sound. Try **Pocket Celesta** for metal or **Long Exposure** for a rough bow stroke.

The eight stock sounds are built in. There are twelve factory presets. Once a recording is loaded, **My print** switches between it and the stock sound. A factory preset changes the controls and leaves your print and Latch alone. Turn off **My print** to hear that preset's stock sound again.

## Reading the picture

Each ridge is a measurement of the sound at a different instant. The top holds the attack, the bottom the later ring. **Develop** is how long the trip takes. **Fade** lets the sound fall back as it travels. With Fade down, you can hold a fragment well beyond its natural length.

**Focus** brings the ringing frequencies towards whole multiples of the note you play. Leave it low to keep the peculiar tuning of an object. Raise it when a chord feels too clangorous. **Light** changes the balance of upper harmonics. **Grain** brings up the air between them. **Width** spreads the tones, **Halo** adds moving reflections. Attack and Release shape the key.

## Playing and saving

- Sixteen voices, key velocity, sustain pedal (CC64), expression (CC11), channel and polyphonic pressure, and two semitones of pitch bend either way. The mod wheel (CC1) winds back towards the attack.
- Tap a latched key again to release it, or turn Latch off. The octave buttons move the on-screen keyboard. MIDI pitch stays where it was.
- Use the three dots to save or open a `.tintypepreset`. Sessions and personal presets carry the print itself. You can move the original recording afterwards.

The importer takes mono or stereo files at 8–384 kHz. It looks in the first twelve seconds, skips leading quiet and measures up to four seconds of sound. Very short clicks, silence and damaged files can fail. The previous print stays in place. A single pitched sound gives the clearest root. With a chord, a scrape or a rattle, expect the keyboard to pick its own centre.

The print stores twelve spectra, up to 24 partials and a noise estimate. Playback is synthesised. No source samples, file paths or microphone audio are saved. The analyser runs off the audio thread.

## Offline check

From the repository root, after [building](../README.md), run `./build/tintype/tintype_render --out build/tintype/demos`. **Object to keyboard.wav** starts with a synthetic cup and then plays the resulting print. The shared lab also tests importing real files, the on-screen keys and opening a saved print after its source is gone.
