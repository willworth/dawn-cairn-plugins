# Spool

Four loops of tape to play into. They are different lengths, so they never line up twice the same way, and every pass wears them a little.

![Spool](screenshots/spool.png)

Plug in a guitar, viola, voice or synth and play. Each reel is one loop: a full turn of the ring is one pass, and the picture around it is what is on the tape. Fresh recording is red, then it yellows, then it fogs over. The white strip is the splice.

- **Length** is in seconds, or inches at 7.5 inches a second, from 1.2 seconds to 24. It never locks to a tempo.
- **Feedback** is how much survives each pass. **Wear** saturates the tape and rubs off its top end. **Flutter**, **Dropouts** and **Bleed** are the faults of an old machine.
- **Varispeed** moves pitch and speed together, for what is already on the tape. Record a phrase, then pull the lever down an octave and play over it. Anything new goes on at its own pitch.
- **Reverse** works the same way: the old tape runs backwards while you play forwards over it.
- **Motor** is a tape stop.
- **Hold** seals the loops, so nothing new goes on and nothing wears away. A sustain pedal (MIDI CC64) does the same with your hands full.
- **REC** on each loop chooses which ones take new playing. **Clear** fades them out.
- In the standalone app, the spacebar turns Record on and off. In recording software the spacebar stays with your transport.

Your own presets are saved in `~/Library/Audio/Presets/Will Worth/Spool/`. A preset, or a saved session, keeps the settings and not the recording on the tape.

The standalone app starts with its input muted, to avoid feedback through speakers. Use headphones and unmute it in the audio settings.

## Tests

After building from the top folder:

```sh
./build/spool/spool_render --out demos
./build/spool/spool_snapshot demos
```

The first checks the tape and writes four demos. The second draws the window.
