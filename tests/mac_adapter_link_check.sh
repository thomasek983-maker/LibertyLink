#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# After `build-native-mac.sh <repo> <pin> --runtime-only`: the patched sources
# must compile with the game's real flags and link against the freshly built
# runtime. Only symbols that upstream's own unpatched sources already leave to
# the game, and lifted game functions, may stay open. No game data needed.
set -euo pipefail
repo=$(cd "$1" && pwd -P); release="$repo/out/build/release"
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
mkdir "$work/up"; git -C "$repo" archive HEAD src | tar -xf - -C "$work/up"
flags=(-std=gnu++20 -O2 -g -arch arm64 -ftls-model=initial-exec -I "$repo/vendor/x86recomp/src")
for f in trainer main crt_math; do
  clang++ "${flags[@]}" -I "$repo/src" -I "$repo/generated" -c "$repo/src/$f.cpp" -o "$work/$f.o"
  clang++ "${flags[@]}" -I "$work/up/src" -I "$repo/generated" -c "$work/up/src/$f.cpp" -o "$work/$f.up.o"
done
nm -u "$work"/*.up.o | grep '^_' | sort -u > "$work/open"
nm -u "$work/trainer.o" "$work/main.o" "$work/crt_math.o" | grep -E '^__ZN6recomp3gen10f_[0-9A-F]{8}(_lifted)?|^__ZN6recomp3gen.*_lifted' | sort -u >> "$work/open"
allow=(); while read -r symbol; do allow+=("-Wl,-U,$symbol"); done < <(sort -u "$work/open")
clang++ -arch arm64 -dynamiclib "$work/trainer.o" "$work/main.o" "$work/crt_math.o" "$release"/x86recomp/*.dylib "${allow[@]}" -framework CoreFoundation -o "$work/check.dylib"
echo "Mac adapter links against the freshly built runtime ($(wc -l < "$work/open" | tr -d ' ') symbols left to the game itself) PASS"
