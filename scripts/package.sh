#!/bin/bash
# Build, sign, check and zip plugins for download. Publishes and installs nothing.
#   scripts/package.sh <new output folder> [plugin file name ...]
# Name the plugins being released, such as footboard. With none named, all are packaged.
# JUCE_DIR   use an existing JUCE checkout instead of fetching the pinned one
# BUILD_DIR  build folder (default: build)
# SIGN_ID    a "Developer ID Application: ..." identity. Without it, bundles are signed ad hoc.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${1:?Give a new output folder}"
[ ! -e "$out" ] || { echo "$out already exists. Choose a new folder." >&2; exit 1; }
shift
wanted=" $* "
sign="${SIGN_ID:--}"
build="${BUILD_DIR:-build}"

options=(-DCMAKE_BUILD_TYPE=Release -DINSTALL_AFTER_BUILD=OFF -DCMAKE_OSX_ARCHITECTURES=arm64)
[ -z "${JUCE_DIR:-}" ] || options+=("-DFETCHCONTENT_SOURCE_DIR_JUCE=$JUCE_DIR")
cmake -S . -B "$build" -G Ninja "${options[@]}"

juce=$(sed -n 's/^JUCE_SOURCE_DIR:STATIC=//p' "$build/CMakeCache.txt")
mkdir -p "$out"

notices() { # licence texts for the code compiled into each plugin
  local m="$juce/modules" file
  echo "These plugins are built with the software below. Source: https://github.com/willworth/dawn-cairn-plugins"
  for file in "$juce/LICENSE.md" \
    "$(find "$m" -path '*VST3_SDK/LICENSE.txt')" \
    "$m/juce_audio_plugin_client/AU/AudioUnitSDK/LICENSE.txt" \
    "$m/juce_graphics/fonts/harfbuzz/COPYING" \
    "$m/juce_graphics/unicode/sheenbidi/LICENSE" \
    "$m/juce_graphics/image_formats/pnglib/LICENSE" \
    "$m/juce_graphics/image_formats/jpglib/README" \
    "$m/juce_core/zip/zlib/README" \
    "$m/juce_audio_formats/codecs/flac/Flac Licence.txt" \
    "$m/juce_audio_formats/codecs/oggvorbis/Ogg Vorbis Licence.txt"; do
    [ -f "$file" ] || { echo "Missing licence file: $file" >&2; return 1; }
    printf '\n\n======== %s ========\n\n' "${file#"$juce"/}"
    cat "$file"
  done
}

package() { # source folder, CMake target, product name, file name
  [[ "$wanted" =~ ^\ *$ || "$wanted" == *" $4 "* ]] || return 0
  # Building one product should not compile every other plugin and test host.
  cmake --build "$build" --target "${2}_All" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
  local built="$build/$1/$2_artefacts/Release" name="$3" version bundle got
  version=$(sed -n 's/^project([A-Za-z]* VERSION \([0-9.]*\).*/\1/p' "$1/CMakeLists.txt")
  local folder="$out/$name $version" zip="$4-$version-macos-arm64.zip"
  mkdir "$folder"
  ditto "$built/VST3/$name.vst3" "$folder/$name.vst3"
  ditto "$built/AU/$name.component" "$folder/$name.component"
  ditto "$built/Standalone/$name.app" "$folder/$name.app"
  local how=(--force --sign "$sign")
  [ "$sign" = - ] || how+=(--timestamp --options runtime --entitlements scripts/release.entitlements)
  for bundle in "$folder/$name".{vst3,component,app}; do
    xattr -cr "$bundle"
    codesign "${how[@]}" "$bundle"
    codesign --verify --strict "$bundle"
    got=$(plutil -extract CFBundleShortVersionString raw "$bundle/Contents/Info.plist")
    [ "$got" = "$version" ] || { echo "$bundle says version $got, expected $version" >&2; exit 1; }
    got=$(vtool -show-build "$bundle/Contents/MacOS/$name" | awk '/minos/{print $2}')
    [ "$got" = 13.0 ] || { echo "$bundle needs macOS $got, expected 13.0" >&2; exit 1; }
  done
  sed -e "s/@NAME@/$name/g" -e "s/@VERSION@/$version/g" scripts/install-notes.txt > "$folder/Read me first.txt"
  cp LICENSE "$folder/LICENSE.txt"
  notices > "$folder/Third-party licences.txt"
  ditto -c -k --keepParent "$folder" "$out/$zip"
  (cd "$out" && shasum -a 256 "$zip" >> SHA256SUMS)
}

package skein Skein "Skein" skein
package skein SkeinResonator "Skein Resonator" skein-resonator
package footboard Footboard "Footboard" footboard
package spool Spool "Spool" spool
package tintype Tintype "Tintype" tintype
package afterword Afterword "Afterword" afterword
package patter Patter "Patter" patter
package pressglass Pressglass "Pressglass" pressglass
package roomglass Roomglass "Roomglass" roomglass
package bandglass Bandglass "Bandglass" bandglass
package spyglass Spyglass "Spyglass" spyglass
package burnglass Burnglass "Burnglass" burnglass
package sandglass Sandglass "Sandglass" sandglass
package whittle Whittle "Whittle" whittle
[ -f "$out/SHA256SUMS" ] || { echo "No plugin matched:$wanted" >&2; exit 1; }
cat "$out/SHA256SUMS"
