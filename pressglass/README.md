# Pressglass

A compressor you can see through. It works as an ordinary insert on a voice, a guitar or a drum bus, and it shows and plays back exactly what it is doing.

![Pressglass with the scope scrolling and the law on the right](screenshots/pressglass.png)

## First two minutes

1. Put it on a track with something looping. Choose **Start Here**.
2. Pull **Threshold** down, or drag the white line on the scope, until the red curtain at the top starts to move. The curtain is how much the sound is being turned down.
3. Switch **Listen** to **Delta**. You now hear only what was taken away. Move **Attack** and **Release** and listen to that change.
4. Switch back to **Output**. **Match** keeps the result as loud as the original, so you compare the compression and not the volume.

## What is on the glass

- **In** is the level coming in and **After** is the level straight after the gain cell. The gap between them is as deep as the curtain.
- The gold line is the **detector**, the level the compressor is reacting to. In the slower types you can watch it lag behind the sound.
- The lane underneath shows the **shaved** signal, which is what Delta plays.
- Click the scope to freeze it and read off a single hit.
- **The law** draws level in against level out for the current settings. The table beside it shows what you asked for and what the chosen type gives.

## Four types

The knobs are requests. **VCA** does what they say. The others answer in the way their kind of hardware does:

| Type | In the manner of | How it answers |
|---|---|---|
| Opto | LA-2A | Never faster than about 10 ms. Lets go in two stages, the second slower after long loud passages. |
| FET | 1176 | Very fast, 0.02 to 0.8 ms. Firm, with some edge when pushed. |
| VCA | SSL bus, dbx | Exact ratio, knee and timing. Clean. |
| Vari-Mu | Fairchild, Manley | Slow and wide. Holds more firmly the harder it is pushed. |

These are models of behaviour, not copies of circuits, and they are not affiliated with or endorsed by the makers of that hardware.

## Guided Ears

With **Learn** on, the drawer on the right has ten short exercises. Each one says what to loop, has a **Set it up** button and ends with something specific to hear.

![A lesson open in the drawer](screenshots/pressglass-lesson.png)

Turn **Learn** off for a plain working compressor. Make-up then takes over the gain Match had found, so the level does not jump.

## Details

- **Low cut** filters only what the detector hears, so a kick stops pulling the whole bus down. The sound itself is not filtered.
- **Mix** under 100% blends the untouched sound back in.
- Dry equals Output plus Delta, sample for sample, when Make-up is at zero, Match is off and Mix is at 100%.
- No latency. Mono, mono-to-stereo and stereo tracks are supported. Stereo channels always get the same gain.
- Factory sounds leave Listen, Match and Learn as they are.

## Offline check

From the repository root, after [building](../README.md), run `./build/pressglass/pressglass_render --out pressglass/demos`. It checks the null, the static curve and the timing of each type, the loudness match against ITU-R BS.1770, the stereo link and the scope data. It then writes listening examples with a guide to the order.
