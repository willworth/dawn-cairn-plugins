# Afterword

An effect for the gap at the end of a phrase. The last little bit of sound turns round, swells into the silence and steps aside as soon as the next phrase begins.

![Afterword with the direct sound above the line and two replies below](screenshots/afterword.png)

## First minute

1. Open the standalone app and leave the input muted. Press **Test note**. A short synthesised string plays through the same circuit as a live signal. Listen past the end of the note.
2. Try **Carbon Copy** for an obvious reversal, then **Smoke Under Glass** for a low shadow. **Cut** fades the reply and cancels a pending one.
3. As an insert, start with **The Last Vowel** on a dry voice or a guitar with the strings stopped between phrases. Set the orange **Floor** line above the noise in the room and below your quietest note. The upper trace shows what came in, the lower one what came back.

For a live input in the standalone app, use headphones before unmuting the input. A room mic picking up the speakers can trigger another reply.

## Finding an ending

**Pause** is the gap Afterword waits for. Raise it if the effect barges in between syllables. Lower it if you have to leave too much space. **Reach** takes up to 2.4 seconds from the end of the current phrase. Shorter phrases stay short. Only the input goes into memory, so each gap gets one answer.

For a long ringing instrument or a noisy room, switch on **Hand**. Press **Reply** or step on a sustain pedal (CC64 down) when you want the answer. You can also do this in automatic mode. You still need signal above Floor. The button can recall the last ending for about 1.2 seconds after it stops.

## Shaping the reply

- **Stretch** sets the answer's duration from half to three times the length captured. **Register** moves it down an octave, leaves it at pitch or takes it up an octave.
- **Unison**, **1.00x** and zero **Scatter** give a straight reversal. **Swell** softens the entrance. **Scatter** breaks the sound into overlapping fragments spread across time and stereo. **Shade** darkens the return.
- **Answer** sets the return level against the original. **Wet only** removes the direct path for use on an auxiliary send. **Output** trims the whole signal. A new phrase fades out an automatic reply in progress.

The capture is temporary. Host sessions and personal `.afterwordpreset` files save controls only. Use the three dots to save or open a preset. Changing between the ten factory sounds preserves Hand and Wet only. Mono, mono-to-stereo and stereo tracks are supported. Pedal control needs a host that routes MIDI to the effect.

## Offline check

From the repository root, after [building](../README.md), run `./build/afterword/afterword_render --out build/afterword/demos`. The checks cover phrase boundaries, interruption, clean reversal, pitch, stretching, the pedal and the long end of the recording buffer.
