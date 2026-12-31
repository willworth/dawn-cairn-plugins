# Pair a tutor with Whittle

## Try one round

In the app or plug-in, choose **Learn** and any stage in the lesson pane. If **Studio** is lit, click it to return to the lesson controls. Switch to **YOURS**. Click **Tutor** at the bottom right and leave the editor open. Release the keys and pedal, and let the tails die away.

In T3 Code, try this prompt.

> Coach me in Whittle for five minutes. Use the local whittle command. Choose a mystery sound for my current stage. Let me play it first. Ask what I hear, give one listening cue and let me make one change. Never show the target, its settings or a percentage. Use my description as well as the comparison. When I have a match, ask me to predict what will happen on a different note.

A good tutor leaves room for the player to think. If a cue points to the end of a note, ask for a short stab followed by a held note. If the two agree on one key, try the same gesture an octave higher. When two different recipes pass, explore the difference on a fresh exercise.

## The tutor's side

The command is installed at `~/.local/bin/whittle` on this Mac. Commands return one JSON object. Errors use standard error and a non-zero exit code. This is a local exchange with a visible Whittle editor. There is no background service.

```sh
whittle sessions
whittle status
whittle mystery
whittle check
```

- **sessions** lists active, anonymous pairings. If more than one is present, give every command `--session ID` using the ID on the panel. Never guess which is the learner's.
- **status** returns stage, instance, revision, time remaining, readiness and YOURS in physical units. It suppresses output trim and covered controls. `whittle controls --stage 3` explains IDs, units, labels, choices and ranges.
- **mystery** selects a different hand-authored target from the current stage. A more specific call is `whittle mystery --session ID --revision R --stage 3 --focus ampA` using the revision from status. Focus picks an exercise written around that control. If none is available, choose a broader listening question.
- **mystery --patch FILE** supplies a target of your own at the current stage. Use neutral output and only open controls. A target typed in a chat or a tool command can be seen. Use the built-in mystery selection for a blind exercise.
- A request only changes Slot B. If playback is busy it may return `pending`. Return to YOURS, lift the pedal and wait for silence. A fresh request will never replace one in flight. A change to the attempt or stage cancels an outstanding request. A pending request expires after a minute.
- **check** uses the actual synthesiser and returns one listening cue, a match decision, a validity flag and the revision checked. If the revision has moved, listen again. `--metrics` adds separate settings and sound similarities, tone, shape, movement, space, relative level in dB and uncertainty. These are engineering scores, not calibrated probabilities. Do not read them to the learner.
- **yours** exports the current effective attempt as a JSON patch. The tutor cannot move the knobs, switch the paddle, grant a solved mark, read a song, capture live audio or write automation through the bridge. Only the player can use **Reveal**.

Click Tutor again to end the pairing. It also ends on leaving Learn, opening Studio, closing the editor or after an hour. Reopening starts disconnected. All forty exercises work with pairing off.

## Compare or render without opening Whittle

The following example works in a new directory. It uses two factory sounds, independent of any pairing.

```sh
whittle bank
whittle init --sound 2 > a.json
whittle init --sound 3 > b.json
whittle compare --a a.json --b b.json --metrics
whittle performance > key.json
whittle render --patch a.json --performance key.json --out a.wav
whittle render --sound 3 --performance key.json --out b.wav
```

Render and compare also accept `.whittlepreset` files saved in the instrument. Compare two sounds at the same stage. The recogniser uses its own fixed test performance with different registers, velocities, durations and a chord. Later stages add an overlap, controller movement and longer tails. Noisy sounds are checked with three seeds. Inactive controls and output trim are ignored. A single level correction over the performance preserves the velocity contrast. Silence, clipping, insufficient listening time or an unstable decision can make a result inconclusive.

A small patch file has this shape.

```json
{"format":"whittle.patch.v1","stage":1,"values":{"wave1":0,"cutoff":1250}}
```

IDs are case-sensitive. Omitted controls use their initial settings. Choices are numbered from zero. Times are in milliseconds, cutoff is in Hz and percentages are fractions. Continuous values snap to a position on the real dial. The stage limits resonance and the controls that may be supplied.

`whittle.performance.v1` uses frames from the beginning of the render. Each MIDI row is `[frame,status,data1,data2]`, with status in decimal. Tempo rows are `[frame,bpm]` and begin at frame zero. The first example holds one note for three quarters of a second.

```json
{"format":"whittle.performance.v1","sample_rate":48000,"seed":1,
 "frames":48000,"tail_frames":48000,"tempo":[[0,120]],
 "events":[[0,144,60,96],[36000,128,60,0]]}
```

The renderer accepts 8–192 kHz, up to 60 seconds of events, up to 30 additional seconds for tails, and a non-zero 32-bit seed. It refuses to overwrite a file. The result is a stereo 32-bit float WAV with the original level and latency. The receipt includes peak, RMS, duration, seed and latency. If `active_at_end` is true, allow a longer tail. Keep the patch, performance and receipt with your render to make it reproducible.

## Privacy and trust

The file exchange is restricted to this Mac. No socket is opened. An editor creates a random folder below `~/Library/Caches/music.willworth.whittle.tutor/` with owner-only permissions. State and request files are written atomically. The command checks session identity and freshness and the editor checks stage, revision, bounds, the operation and idle state. Pairing data is absent from plug-in state and presets.

The local process needs both sounds for comparison. The private cache therefore contains the answer while paired. It protects against accidental spoilers in the UI and normal command output. Other software running as the same macOS user can inspect it. Do not open or paste the cache or the lesson source into a coaching conversation. Explicitly paired commands give a hosted tutor the text returned to T3. The plug-in itself sends nothing off the Mac.
