#!/bin/sh
# Builds the VST3 of one plug-in WITHOUT installing it: the copy step of JUCE is
# sent to <out>/plugins instead of ~/Library/Audio/Plug-Ins.
#   build_plugin.sh <project dir> <out dir> [<cmake target prefix>]
set -e
src=$(cd "$1" && pwd); out=$2; name=$(basename "$src")
mkdir -p "$out/home/Library/Audio/Plug-Ins/VST3" "$out/home/Library/Audio/Plug-Ins/Components" "$out/build/$name"
target=${3:-$(sed -nE 's/^ *juce_add_plugin\(([A-Za-z0-9_]+).*/\1/p' "$src/CMakeLists.txt" | head -1)}
HOME="$out/home" cmake -S "$src" -B "$out/build/$name" -DCMAKE_BUILD_TYPE=Release > "$out/build/$name.log" 2>&1
HOME="$out/home" cmake --build "$out/build/$name" --target "${target}_VST3" -j7 >> "$out/build/$name.log" 2>&1 || { grep -E "error" "$out/build/$name.log" | head; exit 1; }
# projects with COPY_PLUGIN_AFTER_BUILD FALSE leave the bundle in the build tree
find "$out/build/$name" -path "*_artefacts/Release/VST3/*.vst3" -prune -exec cp -R {} "$out/home/Library/Audio/Plug-Ins/VST3/" \;
ls -d "$out/home/Library/Audio/Plug-Ins/VST3/"*.vst3
