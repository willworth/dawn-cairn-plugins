# Spyglass

A finished record beside your mix. It goes last on the master, plays a record you admire as loud as your own mix, and lets you compare the two a region at a time. It fixes nothing. It shows where your mix differs, and you close the gap with your own tools.

![Spyglass with a mix and a reference on one picture](screenshots/spyglass.png)

You supply your own recordings. None are included.

## First five minutes

1. Put it last on the master and play your song. Press **Load**, or drop a finished record from Finder onto the picture.
2. On the waveform, drag the two brass ends round the loudest chorus. Loop the loudest part of your own song in the host.
3. Switch between **Mix** and **Reference**. **Match** keeps them equally loud, so you compare the sound and not the volume.
4. After a few seconds, read the row under the picture. *Presence: your mix has 3 dB less* means what it says.
5. Click a region to hear only that part of both. Click it again to hear everything.

When you have finished, press **Back to my mix**.

## What is on the glass

- Your **mix** is always sea green and the **reference** is always brass, in the picture, the numbers and the waveform.
- Each has a thin line for this moment and a wide, faint one for its average. Both are drawn as loud as you would hear them, before Window and Image.
- The line across the top says what you are hearing. When it is anything but your untouched mix, the line lights up, says why, and offers **Back to my mix**.
- The two upright edges are the **window**. What lies outside it is dark, and silent.
- The row underneath compares the averages at equal loudness, whatever Match and Reference level are doing. It waits for five seconds of both. **Start again** forgets what it has measured.

| On the picture | |
|---|---|
| Drag an edge | Hear less of the bottom or the top |
| Drag between the edges | Slide the window |
| Shift-drag | Fine movement |
| Double-click | Window off, or on again as it was |

| On the waveform | |
|---|---|
| Click | Play from there |
| Drag an end | Change the loop |
| Drag across | Make a new loop |
| Double-click | The whole record |

## Controls

- **Mix / Reference** is the switch that matters. It crosses over in a hundredth of a second.
- **Match** makes the reference as loud as your mix. The figure beside it is what it is doing.
- **Reference**, the knob, nudges the reference up or down after Match. With Match off it is the whole of its level.
- **Image** plays both in stereo, folded to mono, or as **Side**, which is only what differs between left and right.
- **Run** decides whether the reference plays and stops with the host, or keeps playing.
- **1 to 4** hold four records. A cross clears a slot and leaves the file alone.
- **Learn** shows the exercises and the words on the picture.

**Numbers** sets the loop of the reference beside your mix since you started measuring.

| | |
|---|---|
| Loudness | In LUFS. Nearer to zero is louder. The reference is as released, before Match. |
| Peaks | How far the highest peak stands above the loudness, in dB. Smaller is more squashed. |
| Width | What differs between left and right, against what they share, in dB. Nearer to zero is wider. |
| Low width | The same, below 150 Hz. |
| In mono | 1 is mono and 0 is unrelated. Below zero, sounds cancel when both speakers become one. |

## Ways of listening

The menu at the top has ten. They set Window and Image and leave everything else alone.

| | |
|---|---|
| Whole Mix | Everything, in stereo |
| Bottom Octave | Below 80 Hz |
| Bass | 60 to 250 Hz |
| Low Mids | 200 to 500 Hz |
| Middle | 500 Hz to 2 kHz |
| Presence | 2 to 6 kHz |
| Air | Above 6 kHz |
| Mono Check | Both speakers as one |
| Sides Only | Only what differs between left and right |
| Small Speaker | 150 Hz to 6 kHz, in mono |

## How Match works

Louder nearly always sounds better, and a finished record is nearly always louder than a mix. So Match measures the loudness of about the last half-minute of your mix, compares it with the loudness of the loop you chose, and turns the reference up or down by the difference. Your mix is never touched.

It settles in about half a second, and then moves by no more than half a decibel in a second. The reference therefore does not swell and sink as your verse turns into your chorus. The fairest comparison is chorus with chorus. If you loop their chorus against your verse, Match will make them equally loud, which they were never meant to be.

## Safety on the master

- With Mix selected, Window off and Image on Stereo, what leaves is what came in, bit for bit.
- During an **offline bounce** it always passes your mix untouched, whatever is selected, and says so.
- A **real-time bounce cannot be told from playing**. It records whatever you are hearing, the reference included. Bypass Spyglass or take it off before you print in real time.
- A session always opens on your untouched mix, whatever you were listening to when you saved it. The edges of the window are kept, so one double-click brings it back.
- Closing the window goes back to your mix, so the record never plays on unseen. Mono, Side and the window stay as they are, so you can keep one on while you put another track right. Open Spyglass again to see what is on.

## Choosing a reference

Choose a finished record like the one you are making: similar instruments, a similar tempo, a similar mood. One you know well is worth more than one that is famous. Two or three are better than one, because each has its own habits. Loop the fullest part. Then remember that it is a direction and not a target: a voice and one guitar should not measure like a band.

## Guided Ears

With **Learn** on, the drawer on the right has ten short exercises. Each needs a reference, and offers to load one if there is none.

1. Choose a reference
2. Loud is not better
3. The bottom octave
4. Low mids: warmth or mud
5. Where the voice stands
6. Air
7. How squashed is it
8. Mono and the small speaker
9. Sides only
10. Write down three, fix one

![A lesson open in the drawer](screenshots/spyglass-lesson.png)

**Set it up** starts each lesson from your whole mix, in stereo, with only that lesson's controls moved. **My settings back**, above the picture, undoes it. It lasts until the plugin is removed or the session is reopened.

![Listening to one region of the reference](screenshots/spyglass-window.png)

## Demos

`spyglass/demos/` holds pairs made for these exercises, each a mix and its reference, from sounds this project made itself. `Listen in this order.txt` in that folder gives the settings and what to listen for. The folder is not kept in the repository. From the repository root, after [building](../README.md), `./build/spyglass/spyglass_render --out spyglass/demos` checks the engine and makes them.

## Honest limits

- Records are held in memory. Four of four minutes each take about 370 MB at 48 kHz, and twice that at 96 kHz.
- Only the first ten minutes of a file are kept.
- WAV, AIFF, FLAC and Ogg can be read, and on a Mac also MP3 and M4A. Songs from a streaming service are usually locked and cannot.
- MP3 and M4A are fine for level and balance. They may be missing the very top, so do not judge Air by them.
- Nothing is uploaded. A session holds only where each file is, its name and its loop. If you move a file, its slot says so and lets you find it again. Personal presets hold no records.
- When the session's sample rate changes, the records are loaded again. That takes a moment each.
- The bars show balance over time. They cannot show whether a part is in tune, in time or worth hearing.
- The regions share some edges, so a big difference near 70 Hz or 220 Hz shows in two of them.
- No latency. Mono, mono-to-stereo and stereo tracks are supported.
