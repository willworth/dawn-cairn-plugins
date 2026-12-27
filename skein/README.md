# Skein and Skein Resonator

Two plugins that share one set of twelve sympathetic strings. No samples: the sound is calculated as you play.

![Skein](screenshots/skein.png)

**Skein** is a 12-voice instrument. Blend a bow, a felt hammer and a pick, and turn one dial from wood through wire and glass to stone.

![Skein Resonator](screenshots/skein-resonator.png)

**Skein Resonator** is an effect that puts the strings behind a guitar, viola, harmonica or voice. Freeze holds a chord and Catch crossfades to the next. A sustain pedal (CC64) works both.

Both have 16 presets, and you can save your own. The strings tune to any of 12 keys, in 3 octaves, with 10 tunings: diatonic major, natural minor, Dorian, Mixolydian, Lydian, minor pentatonic, open chord, DADGAD, fifths, and Shadow, which follows what you play.

Your presets are saved in `~/Library/Audio/Presets/Will Worth/`.

## Tests

After building from the top folder:

```sh
./build/skein/skein_render --out demos
./build/skein/resonator_render --out demos
```

These check the sound engines and write the demos heard on the site. The Resonator demos use generated test tones, not real instruments.
