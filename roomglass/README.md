# Roomglass

A reverb you can see through. The floorplan is the reverb: where the source, the microphones and the walls are decides what you hear, and each part of the sound can be heard alone.

![Roomglass with the floorplan, the arrivals and the decay graph](screenshots/roomglass.png)

## First two minutes

1. Put it on a track with something dry looping. Choose **Start Here**.
2. Set **Listen** to **Direct**, then **Early**, then **Late**. Direct is the sound itself. Early is the first bounces off the walls. Late is the tail after the bounces have blurred together.
3. Back on **All**, drag the microphones away from the source. Past the dotted ring the room is louder than the direct sound.
4. Click a wall and choose **Velvet** or **Stone**. Watch the rays and the decay graph change, and listen.

## What is on the glass

- **The floorplan** is drawn to scale. Drag the source, the pair of microphones and any wall. The pale line is the direct path. The gold rays are the bounces, fainter when a wall has soaked them up.
- **Arrivals** shows the same thing against time: the direct sound at zero, each bounce as a gold stick, and the tail as a green wedge. Pre-delay shows as a gap.
- **Decay** shows how long each part of the spectrum rings. The bars are the tail as it sounds now, so you can watch bass and treble die at different rates.
- **Abbey Road** sets the send filter to 600 Hz and 10 kHz, so the reverb hears neither the mud nor the sibilance. Drag the two corners to move them. The direct sound is never filtered.

Direct is always ivory, Early gold and Late green.

## Four types

| Type | What it is |
|---|---|
| Room | Bounces from the floorplan and a tail that starts quickly. |
| Hall | The same floorplan with a tail that builds slowly and arrives late. |
| Plate | A steel sheet with a driver and two pickups. Dense at once, bright, no early bounces. |
| Spring | A spring tank. Band-limited, with the drip of a guitar amplifier. |

![The plate, which has no walls](screenshots/roomglass-plate.png)

## Guided Ears

With **Learn** on, the drawer has nine short exercises, from hearing the three layers to using Roomglass on a send for several tracks.

![A lesson open in the drawer](screenshots/roomglass-lesson.png)

## Details

- With the three layer knobs at 0 dB the layers are in the proportion the geometry gives. Turn **Late** down for a mix. On a send, turn **Direct** fully down.
- **Decay** stretches or shortens the tail the room would have. Decay time comes from the room's size and surfaces, to a limit of eight seconds.
- No latency. Mono, mono-to-stereo and stereo tracks are supported. At zero **Spread** the reverb is mono.
- Factory sounds leave Listen and Learn as they are.

## Offline check

From the repository root, after [building](../README.md), run `./build/roomglass/roomglass_render --out roomglass/demos`. It measures the impulse response against the floorplan: when each bounce arrives and how loud, decay time per octave, the level of the tail, the send filter and the stereo image. It then writes listening examples.
