# Dawn Cairn Studio

[Explore the tools online](https://dawncairn.studio/tools/) · [Guided practice](https://dawncairn.studio/practice/) · [Listen to the plug-ins](https://dawncairn.studio/plugins/)

## Studio for Mac

**[Download the full Mac app](https://github.com/willworth/dawn-cairn-plugins/releases/download/studio-v0.3.1/studio-0.3.1-macos-arm64.zip)** · [Release notes and checksum](https://github.com/willworth/dawn-cairn-plugins/releases/tag/studio-v0.3.1)

All 68 tools and 25 guided practice sessions work offline in one free app. No account or recording software needed. Unzip the download, read the first-launch guide and drag Dawn Cairn Studio to Applications. Requires an Apple silicon Mac and macOS 13 or later.

This repository contains the plug-in sources and hosts the separate Studio download. Choose the app ZIP above for Studio. GitHub’s automatic source archives contain the plug-in project.

## Plug-ins

Each download includes VST3, Audio Unit and standalone versions. Click a name for its guide or a version for the release with its Mac download.

| Plugin | What it is | Download |
|---|---|---|
| [Skein](skein/) | An instrument. Bowed, struck and plucked strings, with twelve more ringing behind them. | [0.3.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/skein-v0.3.0) |
| [Skein Resonator](skein/) | An effect. Play into it and a harp in your key rings behind you. | [0.3.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/skein-resonator-v0.3.0) |
| [Footboard](footboard/) | An instrument. Boots, brushes, boxes and tins, kept in time by a swinging pendulum. | [0.2.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/footboard-v0.2.0) |
| [Spool](spool/) | An effect. Four loops of tape that drift apart, print through onto each other and slowly wear out. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/spool-v0.1.0) |
| [Tintype](tintype/) | An instrument. Turn the ring of a cup, a voice or a guitar harmonic into a keyboard. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/tintype-v0.1.0) |
| [Afterword](afterword/) | An effect. The end of a phrase answers backwards in the gap before you play again. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/afterword-v0.1.0) |
| [Patter](patter/) | An effect. Tap the rhythm first, try different metres afterwards and drag the result out as MIDI. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/patter-v0.1.0) |
| [Pressglass](pressglass/) | An effect. A compressor you can see through, with ten listening exercises. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/pressglass-v0.1.0) |
| [Roomglass](roomglass/) | An effect. A reverb built from a floorplan you can drag, with nine listening exercises. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/roomglass-v0.1.0) |
| [Bandglass](bandglass/) | An effect. An equaliser you can see through, with eleven listening exercises and a blind frequency round. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/bandglass-v0.1.0) |
| [Spyglass](spyglass/) | An effect for the master. A finished record beside your mix at matched loudness, a region at a time, with ten listening exercises. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/spyglass-v0.1.0) |
| [Burnglass](burnglass/) | An effect. Saturation you can see through: four ways to bend a sound, with ten listening exercises. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/burnglass-v0.1.0) |
| [Sandglass](sandglass/) | An effect. A de-esser you can see through, with nine listening exercises. | [0.1.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/sandglass-v0.1.0) |
| [Whittle](whittle/) | A polyphonic subtractive synth with forty ear-training exercises in seven stages and a full Studio mode. | [0.2.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/whittle-v0.2.0) |

## Installing

These are early releases for Apple silicon Macs running macOS 13 or later. Each ZIP has a **Read me first** guide. Install only the formats you use.

The downloads are signed locally and have no Apple notarisation. Check the file against its SHA-256 on the release or [download page](https://dawncairn.studio/plugins/). If macOS cannot verify the developer, read [Apple’s first-launch guidance](https://support.apple.com/en-gb/102445). Stop if macOS reports damage or malware.

## Building

You need macOS, Xcode's command line tools, CMake and Ninja. CMake fetches the pinned version of JUCE.

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Add `-DINSTALL_AFTER_BUILD=ON` to copy the plugins into `~/Library/Audio/Plug-Ins`. `scripts/package.sh dist footboard` builds and zips one plugin for download.

Each plugin has its own releases, tagged with its name and version, such as `skein-v0.3.0`.

## Hearing and testing Tintype, Afterword and Patter

These commands run offline from the project root. They use the Release build above and leave the system plugin folders alone.

```sh
ctest --test-dir build --output-on-failure
./build/common/tests/dawn_lab --listen build/listen --out build/screenshots \
  --vst3 build/tintype/Tintype_artefacts/Release/VST3/Tintype.vst3 \
  --vst3 build/afterword/Afterword_artefacts/Release/VST3/Afterword.vst3 \
  --vst3 build/patter/Patter_artefacts/Release/VST3/Patter.vst3
./build/common/tests/dawn_au \
  build/tintype/Tintype_artefacts/Release/AU/Tintype.component \
  build/afterword/Afterword_artefacts/Release/AU/Afterword.component \
  build/patter/Patter_artefacts/Release/AU/Patter.component
```

In `build/listen`, play **First listen.wav**. A pen tap from Patter becomes a Tintype keyboard. Afterword picks up the end of those keys. The folder also contains the separate examples, all three presets, the original tap and the same performance as two MIDI files. Use the three dots beside the preset name to open a preset.

The lab checks editor gestures, imported sounds, preset recall and MIDI files. It also opens each supplied VST3 by path. The AU test registers the supplied factories only inside the test process. Both exercise mono and stereo routing without an audio device.

## Testing Pressglass, Roomglass and Bandglass

```sh
ctest --test-dir build -R glass --output-on-failure
./build/common/tests/glass_lab --out build/screenshots \
  --vst3 build/pressglass/Pressglass_artefacts/Release/VST3/Pressglass.vst3 \
  --vst3 build/roomglass/Roomglass_artefacts/Release/VST3/Roomglass.vst3 \
  --vst3 build/bandglass/Bandglass_artefacts/Release/VST3/Bandglass.vst3
```

The lab drives the three panels without a screen, saves pictures of them and opens the built VST3s in mono and stereo.

## Testing Spyglass, Burnglass and Sandglass

Each has its own sound check and its own panel lab.

```sh
ctest --test-dir build -R "spyglass|burnglass|sandglass" --output-on-failure
./build/spyglass/spyglass_lab --out build/screenshots \
  --vst3 build/spyglass/Spyglass_artefacts/Release/VST3/Spyglass.vst3
./build/burnglass/burnglass_render --out burnglass/demos
```

The sound checks also write listening demos when given `--out`. The other two labs and sound checks take the same arguments.

## Licence

Copyright 2026 Will Worth. [GNU AGPL v3](LICENSE). Built with [JUCE](https://juce.com). VST is a registered trademark of Steinberg Media Technologies GmbH.
