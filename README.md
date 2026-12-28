# Dawn Cairn plugins

Free instruments and effects from [Dawn Cairn Studio](https://dawncairn.studio/plugins/). Listen to them there first.

| Plugin | What it is | Download |
|---|---|---|
| [Skein](skein/) | An instrument. Bowed, struck and plucked strings, with twelve more ringing behind them. | [0.3.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/skein-v0.3.0) |
| [Skein Resonator](skein/) | An effect. Play into it and a harp in your key rings behind you. | [0.3.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/skein-resonator-v0.3.0) |
| [Footboard](footboard/) | An instrument. Boots, brushes, boxes and tins, kept in time by a swinging pendulum. | [0.2.0](https://github.com/willworth/dawn-cairn-plugins/releases/tag/footboard-v0.2.0) |
| [Spool](spool/) | An effect. Four loops of tape that drift apart, print through onto each other and slowly wear out. | 0.1.0, not released yet |

These are early versions for Apple Silicon Macs on macOS 13 or later, as VST3, AU and standalone apps. There is no Windows or Intel build yet.

## Installing

Each download has a `Read me first.txt`. The builds aren't notarised by Apple, so macOS blocks them until you clear the download mark on the files you installed. The [plugin pages](https://dawncairn.studio/plugins/) show how.

## Building

You need macOS, Xcode's command line tools, CMake and Ninja. CMake fetches the pinned version of JUCE.

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Add `-DINSTALL_AFTER_BUILD=ON` to copy the plugins into `~/Library/Audio/Plug-Ins`. `scripts/package.sh dist footboard` builds and zips one plugin for download.

Each plugin has its own releases, tagged with its name and version, such as `skein-v0.3.0`.

## Licence

Copyright 2026 Will Worth. [GNU AGPL v3](LICENSE). Built with [JUCE](https://juce.com). VST is a registered trademark of Steinberg Media Technologies GmbH.
