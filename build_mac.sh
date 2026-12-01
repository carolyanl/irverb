#!/bin/bash
# Builds IRVerb (VST3 + AU + Standalone, universal) and installs it to
# ~/Library/Audio/Plug-Ins. Usage:  ./build_mac.sh [path/to/JUCE]
#
# JUCE's build helpers break on paths containing an apostrophe (e.g. "Carol's document"),
# so this script builds through apostrophe-free symlinks in /tmp.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
JUCE="${1:-$HERE/../../Procedural Sound Design Models/sound-designer/external/JUCE}"

LINKS=/tmp/irverb-build-links
mkdir -p "$LINKS"
ln -sfn "$HERE" "$LINKS/src"
ln -sfn "$(cd "$JUCE" && pwd)" "$LINKS/juce"

cd "$LINKS/src"
cmake -B build -DCMAKE_BUILD_TYPE=Release -DJUCE_DIR="$LINKS/juce"
cmake --build build --target IRVerb_VST3 IRVerb_AU IRVerb_Standalone IRVerbTests -j8

./build/IRVerbTests_artefacts/Release/IRVerbTests
echo "Installed to ~/Library/Audio/Plug-Ins/{VST3,Components}"
