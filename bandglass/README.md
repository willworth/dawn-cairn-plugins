# Bandglass

An equaliser you can see through. It works as an ordinary insert on a voice, a guitar or a mix, and it shows and plays back exactly what it is changing.

![Bandglass with a curve drawn over the spectrum before and after](screenshots/bandglass.png)

## First five minutes

1. Put it on a track with something looping. Choose **Start Here**. Dot 4 is lifting the middle by 6 dB.
2. Drag the dot. Sideways changes the frequency, up and down changes the gain.
3. Switch **Listen** to **Delta**. You now hear only what the equaliser changed. Drag the dot again and listen to that slice move through the music.
4. Go back to **Output** and press **Flip**. The boost becomes the same cut. Boost to find a problem, then flip to remove it.
5. Switch between **Output** and **Dry**. **Match** keeps the two as loud as each other, so you judge the tone and not the volume.

## What is on the glass

- **In** is the sound coming in and **After** is the sound once equalised, before Output and Match. Their level scale is on the right, in dBFS.
- The pale line is the **curve**, all seven bands together, on the scale at the left. The spectrum moves half as far as the curve for the same number of decibels.
- Each coloured fill is what one band contributes on its own.
- The line under the picture gives the chosen band's settings, and what the Type makes of them.
- The words along the bottom, from *rumble* to *air*, are rough guides. They shift with the instrument, and people disagree about them.

| On a dot | |
|---|---|
| Drag | Frequency and gain. The two cuts only move sideways. |
| Shift-drag | Fine movement |
| Wheel, or Option-drag | Q, on dots 3, 4 and 5. Up is narrower. |
| Double-click | Gain back to 0 dB, or a cut out of circuit |
| Cmd-click | Band in and out |

## Controls

- **1 to 7** choose a band, which is handy when two dots sit on top of each other. The knobs below belong to that band.
- **On** takes the band in and out. **Flip** turns a boost into the same cut and back.
- **Solo** plays only the region the band reaches, whatever its gain. It follows you from band to band. It ends when you press it again, use Listen, choose a cut or close the window.
- **Low cut** and **High cut** share one **Slope**, 12 or 24 dB an octave. At 20 Hz and 20 kHz they are out of circuit.
- **Match** makes Output as loud as the input. The figure beside it is the gain it is applying. Switch it off and **Output** takes over that gain, so the level does not jump.
- **Noise** plays steady pink noise in place of the track. The picture says so while it is on.

## Three types

The same knobs, answered in three ways. Q is how narrow a band is: 0.5 is wide, 6 is narrow.

| Type | Bells | Shelves |
|---|---|---|
| Clean | The Q you ask for. | Q 0.71 |
| Console | Q × (0.50 + 0.15 × gain in dB, boost or cut), up to 24. Wide in small moves, narrower as you turn it up. It passes the Q you asked for at about 3.3 dB. | Q 0.89 |
| Passive | Q ÷ (0.55 + Q), × 0.88 for a boost or × 1.2 for a cut. Always broad, never above about 1.2. | Q 1.08 |

These are models of behaviour, not copies of circuits, and they are not affiliated with or endorsed by any maker of hardware.

## Guided Ears

With **Learn** on, the drawer on the right has eleven short exercises. Each says what to loop and ends with something specific to hear.

1. Hear what a band does
2. Brighter is not better
3. Find it, then cut it
4. How far before it thins
5. Mud and box
6. Presence and air
7. Wide or narrow
8. Shelf or bell
9. Three types, one setting
10. Cut to make room
11. Name that frequency

![A lesson open in the drawer](screenshots/bandglass-lesson.png)

**Set it up** starts each lesson from a flat equaliser with only that lesson's band moved. **My settings back**, above the picture, returns every knob to where it was before the first lesson. It lasts until the plugin is removed or the session is reopened.

Turn **Learn** off for a plain working equaliser. Match goes off with it, and Output keeps the level.

## Name that frequency

A blind round. Your equaliser is set aside and one hidden band takes its place. Compare **Output** with **Dry**, then click the picture where you hear it. The answer is drawn beside your guess.

| Level | Hidden band | Counts as right |
|---|---|---|
| 1 | 12 dB up, at 125 Hz, 500 Hz, 2 kHz or 8 kHz | the right one of the four |
| 2 | 9 dB up, on an octave from 125 Hz to 8 kHz | within half an octave |
| 3 | 6 dB up, in third-octave steps from 100 Hz to 10 kHz | within a third of an octave |
| 4 | 6 dB up or 9 dB down, in the same steps | within a third of an octave |

Three right in a row moves you up. A wrong answer ends the run and nothing else. **Level** lets you choose, and starts the score again. With nothing playing, the round offers pink noise and puts the source back when you stop. **Stop**, a preset, Learn off or closing the window all end the round and bring your own equaliser back.

![The answer to a blind round](screenshots/bandglass-quiz.png)

## Honest limits

- Delta includes the way a filter shifts the timing of the sound, as well as the level. Dry equals Output minus Delta when Match is off and Output is at 0 dB.
- Match needs a few seconds of sound to settle. For the first moments of a blind round a small change of loudness can still give a hint.
- The spectrum has twelve points to the octave, so two notes a semitone apart may share a hump.
- Solo and Noise are never saved with a session, so it cannot reopen with either one on.
- Factory sounds leave Listen, Solo, Match, Source and Learn as they are.
- No latency. Mono, mono-to-stereo and stereo tracks are supported. Both channels always get the same curve.

## Offline check

From the repository root, after [building](../README.md), run `./build/bandglass/bandglass_render --out bandglass/demos`. It checks the engine and writes listening examples: a voice, a guitar and drums, each as Dry, Output and Delta. `Listen in this order.txt` in that folder gives the settings and what to listen for. The folder is not kept in the repository.
