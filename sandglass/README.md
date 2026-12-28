# Sandglass

A de-esser you can see through. It turns down a sharp S, Sh, Ch or T for the moment it sticks out. It can also catch the wash of a cymbal or fingers sliding up a wound string.

![Sandglass with four seconds of singing and a suggestion near 6 kHz](screenshots/sandglass.png)

## First five minutes

1. Loop a vocal with a quiet line, a loud line and an S that makes you wince. Choose **Start Here**.
2. Switch **Listen** to **Detector**. Drag the gold dot sideways until the hiss stands out. If a green mark appears, press **Use** to try that spot.
3. Switch to **Delta**. Drag the white **Threshold** line down until you hear the troublesome esses. If you can follow the words, bring it back up.
4. Go back to **Output**. Compare with **Dry** on a whole line. Try **Range** at 3 dB, then 6. Keep the smallest cut that does the job.
5. Turn Range up too far for one pass. Listen for S turning towards Th. Come back until the consonant is clear and the sting has gone.

## What is on the glass

The strip on the left runs for four seconds. The curtain at the top hangs down by the amount taken off. **Down** holds the deepest cut of the last half-second so there is time to read it. The meter below follows the cut as it happens.

**Band against voice** shows the strongest relative reading in each five milliseconds. When gold rises above white, the detector asks for a cut. **Levels** shows the sound coming in, the result in blue-grey and the band in gold. Click the strip to freeze it, then point at a syllable. **Over** tells you how far the band was above or below the threshold at the time. Click again to run.

On the right, **Max cut** is the shape you get at full Range. Below it, the two moving outlines show the sound before and after. Their scale is in dB below full scale, the recording's digital reference level. The gold arch shows what Detector lets through, strongest at the dot. The words *sh*, *s*, *t* and *air* are rough guides. They move with the singer and the microphone.

**Find** listens across the high frequencies independently of the dot. It looks for moments when much of the sound is concentrated there. The green mark is the average position of recent strong bursts, weighted towards the newer ones. It fades when the evidence runs out. **Use** moves Frequency alone. An S and a lower Sh can put the mark between them.

The count treats a cluster of cuts reaching half a decibel as one ess, allowing 35 ms for gaps. **Deepest** is the biggest cut and **typical** is the mean of the deepest cut in each cluster. **Reset** starts the count and Find again without changing the sound.

## Controls

| Control | What to listen for |
|---|---|
| Frequency | Centre of the band, 2 to 12 kHz. Drag across the right picture. Hold Shift for finer moves. |
| Width | Wheel up over the band to widen it. If the note comes through in Delta, try narrowing it. |
| Threshold | At −9 dB, a band within 9 dB of the whole voice starts a cut. Lower the line to catch more. |
| Range | The most it can take, from 0 to 18 dB. At zero you can still use Detector and Find. |
| Speed | Fast catches the tick. Slow leaves more of the front and takes longer to let go. Attack and release show the times to travel about two thirds of the way. |
| Listen | Output is the result. Dry is the original. Delta is Dry minus Output. Detector plays the band all the time, even between esses. |

![Delta with just the removed sound in the lower lane](screenshots/sandglass-delta.png)

## Split or Wide

**Split** turns down the band alone. The filter separates out the band and the rest is whatever adds back to the original. Sandglass subtracts only the amount it needs from the original, so at rest the samples pass through unchanged. A 5 dB cut at the centre takes less than 5 dB off an S spread across several frequencies.

**Wide** turns the entire signal down by the same amount for that instant. The tone stays the same, but you may hear the note dip with the hiss. Compare the two in Delta.

## How it decides

Sandglass follows the energy in the band and in the whole voice over the same short time. It compares the two. Sing the same sound 12 dB more quietly and both readings fall by 12 dB. The gap stays the same. Both stereo channels feed one decision, even if they have opposite polarity.

The cut starts gently over the first decibel above Threshold. After that, each extra decibel asks for one more off, up to Range. Speed sets how quickly the cut arrives and how it eases away. There is no look-ahead or delay. On a test burst following a vowel, Fast in Split took 1.4 dB off the first millisecond and 5.2 dB off the first five milliseconds together, with Range at 6 dB.

## Guided Ears

Open the drawer on the right with **Learn** on. **Set it up** sets all the sound controls for that exercise. **My settings back** returns to the settings from before the first exercise, even after several pages. They stay available until you use them, remove the plugin or reopen the session.

1. Hear the hiss on its own
2. Where does your S sit?
3. Hear only what you took
4. When S turns to Th
5. Split or Wide
6. Fast enough
7. Before the room
8. Strings and cymbals
9. De-ess or equalise?

![Finding the hiss by ear with Guided Ears open](screenshots/sandglass-lesson.png)

Turn Learn off to put the drawer and guides away. The sound stays the same.

## Honest limits

- Bright picks, breath and spill can also trigger a cut. The counter counts events. It cannot recognise words.
- The edges of the band taper off. A little of the sound either side can be heard in Delta. The highlighted gap on the spectrum shows level differences, while the lower strip measures the actual removed sound.
- The sound at the very front can get through before the detector reacts. Near silence the comparison has a floor at −100 dB. At low sample rates the centre stops at 45% of the sample rate.
- Factory sounds leave Listen and Learn alone. Sessions remember the notebook page and reopen on Output.
- Mono, mono to stereo and stereo tracks are supported. Both channels get the same treatment.

## Listening examples and offline checks

From the repository root, after [building](../README.md), run

```sh
ctest --test-dir build -R sandglass --output-on-failure
./build/sandglass/sandglass_render --out sandglass/demos
./build/sandglass/sandglass_lab --out build/screenshots \
  --vst3 build/sandglass/Sandglass_artefacts/Release/VST3/Sandglass.vst3
```

Open `demos/Listen in this order.txt` for the settings. The seven groups cover the voice, a Detector sweep in three steps, Split and Wide, too much, cymbals, wound strings and a voice going into reverb. The files in each group share one gain, so leave the volume alone. The singer is synthetic. The sounds have known starts and ends for measuring the cuts. Use your own vocal to judge how much is enough.

The verifier also checks timing, the filter curves, stereo, automation, the pictures' data, reset and recovery. The panel lab drives a real editor without an audio device. The demos stay out of the repository.
