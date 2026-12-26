#!/usr/bin/env bash
# Build only from user's legitimate game and selected clean upstream checkout.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[[ $(uname -s) == Darwin && $(uname -m) == arm64 ]] || { echo 'Requires Apple Silicon macOS'; exit 1; }
[[ $# == 3 ]] || { echo 'Usage: build-native-mac.sh <clean LPM checkout> <audited commit SHA> <legitimate GTA IV folder>'; exit 2; }
repo=$(cd "$1" && pwd -P); export GTAIV_GAME_DIR=$(cd "$3" && pwd)
[[ -f "$GTAIV_GAME_DIR/GTAIV.exe" ]] || { echo 'GTAIV.exe missing'; exit 1; }
for cmd in git cmake ninja python3; do command -v "$cmd" >/dev/null || { echo "Missing $cmd; install upstream prerequisites first"; exit 1; }; done
python3 "$ROOT/tools/macos-coremath-cache.py" check-space "$repo"
python3 "$ROOT/tools/verify_upstream.py" game "$GTAIV_GAME_DIR/GTAIV.exe"
python3 "$ROOT/tools/verify_upstream.py" macos "$repo"
cd "$repo"
[[ ! -e vendor/x86recomp ]] || { echo 'Existing x86recomp checkout: inspect before continuing manually'; exit 1; }
python3 "$ROOT/tools/patch_liberty_pro_max.py" "$repo" "$2"
bash "$ROOT/tools/fetch-mac-runtime.sh" "$repo"
coremath=$(python3 "$ROOT/tools/macos-coremath-cache.py" prepare "$repo")
configure_release() {
  if [[ -n "$coremath" ]]; then
    cmake --preset release "-DFETCHCONTENT_SOURCE_DIR_COREMATH=$coremath"
  else
    cmake --preset release
  fi
}
configure_release
cmake --build --preset release
tools/lift.sh
configure_release
cmake --build --preset release
[[ -x out/build/release/gtaiv ]] || { echo 'Game binary not built'; exit 1; }
shasum -a 256 out/build/release/gtaiv
printf 'Build finished, NOT verified in game. Keep local; no recompiled game code may be redistributed.\n'
