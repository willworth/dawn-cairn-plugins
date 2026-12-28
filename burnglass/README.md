# Burnglass

Saturation and soft clipping for a voice, a guitar, a bass or a drum bus. See where the loud notes bend, hear the change on its own and compare the result at the same loudness.

![The bend, a spectrum and the wave before and after saturation](screenshots/burnglass.png)

## First five minutes

1. Loop a picked guitar or a sung line. Choose **Start Here** with **Input**, **Output** and **Match** on.
2. Drag up on **The bend**. Watch the dots on a strong note, then as it dies away.
3. Press **Delta**. You hear what the bend added and took away. Double-click the bend to bring Drive to zero. Delta should go silent.
4. Bring Drive up to about 18 dB and go back to **Output**. Give Match a few seconds. Alternate **Output** and **Dry** while you listen to the ring after the pick.
5. Turn your monitors down and choose **Test tone**. On Tube, take Bias down to zero and watch bar 2. Try Clip at the same Drive. Press **Input** to return to the track.

## What is on the glass

- **The bend** plots signed input across and output up. The two sides show the negative and positive halves of a wave. The straight diagonal is clean. The two dots mark the same peak level on both halves of the bend. The softer lights show a typical level. Drag vertically for Drive, Shift-drag for a smaller move, double-click for zero.
- **Spectrum** has bass on the left and treble on the right. Grey is the original, ember the result after Mix. The scale is in dBFS, decibels relative to digital full scale. Delta has its own pink trace, measured from the difference signal.
- **The wave** catches about 18 milliseconds, two cycles of the test tone. A rising crossing of the centre line starts a fresh picture. The two traces share one scale. Look for a flattened top or for one half changing more than the other.
- The strip below compares **sample peaks** over the last second and **loudness** over the last three seconds, before Match and Output. LU stands for loudness unit. A gain of 1 dB adds 1 LU. The **In** and **Out** meters beside Match show the result *after* level adjustment in LUFS, loudness units relative to full scale. They keep measuring Output even while you listen to Dry or Delta.

## One note and its harmonics

![A pure A through Clip, with the third, fifth and seventh harmonics standing above it](screenshots/burnglass-tone.png)

**Test tone** is a sine at 110 Hz, the open A string of a guitar, at a quarter of full scale (−12.04 dBFS peak). It leaves room for the bend to lift the note. All the first eight harmonics fit below 1 kHz.

The original note is the fundamental. Bar 2 is 220 Hz, an octave above. Bar 3 is 330 Hz, and so on. Even numbers are amber and odd numbers pink. The numbers above the bars are dB relative to the fundamental after processing. A dash means more than 80 dB below it.

**THD** means total harmonic distortion. On this pure tone it tells you the combined size of the extra notes as a percentage of the fundamental, including notes above bar 8. The bars and THD describe the processed signal, even when you compare it with Dry. On music, extra frequencies can also come from notes interacting with one another, so the spectrum takes the place of the bars.

## Controls

| Control | What to listen for |
|---|---|
| Type | Compare the four bends with the other knobs left in place. |
| Drive | 0 to 30 dB. More brings quieter notes into the bend. Zero takes the stage out completely. |
| Focus | Up to 9 dB either way. Left pushes the bass harder, right the treble. An opposite tilt follows the bend. The two cancel on a clean signal. |
| Bias | Tube only. At zero the two halves bend alike. Turn it up for more of the octave. |
| Mix | How much of the changed sound to blend with the original. Try a hard Clip at 20 to 30%. |
| Output | Up to 24 dB of gain or cut after Mix. Match takes over this knob while it is on. |
| Listen | Output, untouched Dry or Delta. Delta is the blend minus Dry, before Output and Match. |
| Match | Brings Output towards the loudness of Dry. A click to switch it off hands the measured gain to Output. Automation leaves your manual setting alone. |
| Source | Input or Test tone. A saved session always reopens on Input. |
| Learn | Shows Guided Ears. Switch it off by hand to put away the drawer and Match, keeping the level. Turn it back on for both. Automating Learn only changes the view. |

Factory sounds leave Listen, Match, Source and Learn as you set them.

## Four types

These model what happens to a signal. There is no particular piece of hardware behind them.

| Type | What it does | On the 110 Hz tone at 18 dB Drive |
|---|---|---|
| Tube | A gentle lift before the tops round off. Bias makes the halves unequal. A filter removes the steady offset that introduces. | Second harmonic −17.4 dB, third −31.9 dB |
| Tape | A soft, even bend. More signal brings a small lift around the bottom and takes some edge off the top. | Third −25.6 dB |
| Transformer | A low-pass filter feeds the bend, leaving the upper part of the track largely alone. Listen above the bass note. | Third −23.7 dB |
| Clip | The steepest turn into a nearly flat top. Higher odd harmonics add a rasp and the loudest hits lose the most height. | Third −17.6 dB, fifth −39.9 dB |

Those readings use 48 kHz, Focus even, Bias 80% and Mix 100%. The picture on the left shows the bend itself, after the first tilt and any bass selection. The wave on the right includes the filters, the second tilt and Mix.

## Guided Ears

Open the spine on the right. **Set it up** sets every knob and listening switch for that page. **My settings back** returns to the sound you had before the first lesson, even if you have tried several pages. The bookmark survives reopening a session. The temporary return point lasts only for this session.

1. Hear what changed
2. Louder is not better
3. Even and odd
4. Quiet parts stay clean
5. Bass on a small speaker
6. Bring the voice forward
7. Round the drum peaks
8. Blend it in
9. Which end bends first
10. Where it starts to hurt

![Even and odd with the notebook open and Tube adding a strong octave](screenshots/burnglass-lesson.png)

## Listening examples

From the repository root, after [building](../README.md), run the offline verifier with an output folder.

```sh
./build/burnglass/burnglass_render --out burnglass/demos
```

Open **Listen in this order.txt** there. Each group starts with Dry. The Output and Delta files share its recording level. Leave your playback volume steady. Start with the four bends on the same steel-string guitar, then compare Match off and on. On the second example the tallest peak drops 1.9 dB while loudness rises 1.5 LU. The bass line repeats through a simulated small speaker, with everything below 200 Hz rolled away. The next groups are a drum groove, a sung phrase and a deliberately overdriven chord.

Add `--sources path/to/renders` for Footboard’s Folk Stomp and Skein’s Felt and Cedar. Missing recordings are skipped. The files are eight seconds each, stereo 24-bit at 48 kHz. The local demos folder is ignored by Git.

## Honest limits

- There is no lookahead or reported latency. Three pairs of two-times elliptic half-band filters run the bend at **8×** the session rate. They use parallel all-pass sections and shift the timing of different frequencies by different amounts. The clean signal goes straight through. A smoothed estimate of the gain change also takes that direct path, leaving the rest of the change to pass through the filters. Delta includes the phase shift in that change. With Match off and Output at 0 dB, Output minus Dry equals Delta sample for sample.
- A full-scale 5 kHz sine through Clip at 18 dB Drive left total alias and noise about 89 dB below the fundamental at 44.1 kHz. Oversampling reduces false tones. Harder settings and higher notes can still make them audible.
- Clip rounds peaks without guaranteeing a ceiling. Filters can overshoot, Tube can raise a peak and Match can add gain. Leave headroom.
- Match uses BS.1770 K-weighting at the session rate, a three-second reading and a gated comparison that leaves out quiet gaps. It waits for 400 ms of sound and moves by at most 3 dB a second. The meters average the two channels so duplicated mono reads as mono. A meter summing stereo power reads 3 LU higher.
- The spectrum has twelve points per octave. Close notes can share a peak. The wave shows one channel at a time. Both channels have the same controls. Mono, mono-to-stereo and stereo tracks are supported.

## Offline checks

```sh
ctest --test-dir build -R '^burnglass_' --output-on-failure
./build/burnglass/burnglass_lab --out build/screenshots \
  --vst3 build/burnglass/Burnglass_artefacts/Release/VST3/Burnglass.vst3
```

The lab opens the built VST3, plays through each channel layout and drives the panel without an audio device.
