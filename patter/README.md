# Patter

Catch the rhythm before you decide how to count it. Tap a desk through a mic, play a muted guitar, use a MIDI kit or click the three pads. Patter keeps the attacks and their strength. Try hearing the same six eighths as three pairs or two groups of three, then take the notes into your DAW.

![Patter playing a two-bar 6/8 take with the guide on](screenshots/patter.png)

## First minute

1. Run the standalone app with the input muted. Click **Record**. The first hit starts the clock, so there is no count-in to catch.
2. Tap **Felt**, **Nib** and **Paper**. The bottom of each pad plays louder. Press **Finish** where the next bar would start. A sustain pedal (CC64 down) also arms and finishes.
3. Choose the number of bars, turn on **Guide**, then press **Play**. Switch between **3/4** and **6/8**. The guide changes from three beats to two dotted beats while your taps stay put.
4. Drag **Drag MIDI** to a drum track. A single click opens a file chooser if your host won't take the drop. The guide stays behind.

## From a microphone or instrument

Use Patter as an audio effect on a mono or stereo track. In the standalone app, use headphones before unmuting the input. Raise **Floor** above steady room noise. Raise **Gap** if a single strum makes two hits. Auto measures brightness in the first 4.5 ms of an attack, so very soft or overlapping sounds can need a correction. For one reliable sound per strum choose a single surface under **Sort**.

**Dry** and **Kit** balance your input against the three synthesised sounds. **Colour** changes their size, **Tail** changes the ring and **Touch** changes how the kit responds to dynamics. The captured MIDI keeps the original velocities. Try **Muted Strings** for dead strums or **Carbon Paper** to hear the kit alone.

| Pad | MIDI input notes | MIDI file on channel 10 |
|---|---|---|
| Felt | 35, 36 | 36 · Kick |
| Nib | 37, 38, 40 | 38 · Snare |
| Paper | 42, 44, 46 | 42 · Closed hi-hat |

## Editing the take

- Drag a dot horizontally for time or vertically for a different drum. Shift-drag up or down for velocity. Right-click a hit to remove it. Double-click empty space in an existing take to add one. **Undo** swaps the last change back, including a cleared or replaced take.
- **Pull** moves the preview and MIDI export towards the nearest sixteenth. Lower it to get the original timing back. When two hits land together on the same drum, the stronger one wins.
- Choose 1, 2, 4 or 8 bars of 4/4, 3/4, 6/8, 5/4 or 12/8. Tempo is shown in quarter notes per minute. **Host** follows the DAW's tempo if it supplies one. Playback starts from the panel and runs as a local preview. To line it up with the transport, place the MIDI file on the timeline.
- A take holds up to 192 hits or 32 seconds. At the limit it finishes automatically. **Cancel** while recording keeps the previous take. Only completed takes travel with host sessions and personal `.patterpreset` files. Reopening one leaves playback stopped.

The three dots open and save presets. The nine factory sounds leave the take, metre, bars, Pull, Guide and Host settings alone. No input audio is stored. Export is a standard single-track MIDI file containing tempo, time signature, a full bar length for the chosen number of bars and the drum notes. There is no live MIDI output.

## Offline check

After [building](../README.md), run `./build/patter/patter_render --out build/patter/demos` from the repository root. The shared lab also reads back both versions of the MIDI file and checks the grouping, timing, note lengths, velocities and absence of guide clicks.
