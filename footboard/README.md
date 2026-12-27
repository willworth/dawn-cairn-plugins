# Footboard

A percussion instrument that keeps a groove going while you play something else. No samples: the sound is calculated as it plays.

![Footboard](screenshots/footboard.png)

Six voices: a boot on floorboards, a wire brush, a suitcase, a wood block, a pocket tambourine and a tin shaker. Let the pattern play them, click the pads, or use MIDI.

| Voice | Main note | MIDI number |
|---|---|---|
| Stomp | C1 | 36 |
| Block | C#1 | 37 |
| Brush | D1 | 38 |
| Box | E1 | 40 |
| Jingle | F#1 or F#2 | 42 or 54 |
| Shaker | G#1 or A#3 | 44 or 70 |

- Six metres: 4/4 straight, 4/4 shuffle, 3/4, 6/8, 12/8 and 5/4.
- Swing, Pocket and Humanize loosen the timing. Density moves from a sparse verse to a full chorus.
- Follow your recording software's tempo with Sync, or tap your own. In the standalone app, the spacebar plays and pauses.
- Click or drag in the grid to change a pattern. Each step goes from off to normal, accent and ghost. Right-click clears it.
- 32 grooves to start from. Your own are saved in `~/Library/Audio/Presets/Will Worth/Footboard/`.

## Tests

After building from the top folder:

```sh
./build/footboard/footboard_render --out demos
```

This checks the sound and timing and writes the demos heard on the site.
