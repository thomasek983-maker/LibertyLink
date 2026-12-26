#!/usr/bin/env bash
# Build only from user's legitimate game and selected clean upstream checkout.
set -euo pipefail
export PYTHONDONTWRITEBYTECODE=1
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[[ $(uname -s) == Darwin && $(uname -m) == arm64 ]] || { echo 'Requires Apple Silicon macOS'; exit 1; }
[[ $# == 3 ]] || { echo 'Usage: build-native-mac.sh <clean LPM checkout> <audited commit SHA> <legitimate GTA IV folder | --runtime-only>'; exit 2; }
repo=$(cd "$1" && pwd -P)
# --runtime-only: every step that needs no game (used by the clean-install test).
runtime_only=0
if [[ $3 == --runtime-only ]]; then runtime_only=1; else
  export GTAIV_GAME_DIR=$(cd "$3" && pwd)
  [[ -f "$GTAIV_GAME_DIR/GTAIV.exe" ]] || { echo 'GTAIV.exe missing'; exit 1; }
fi
# The pinned renderer needs the macOS 26 SDK. Say so now, not after minutes of
# compiling with an error about an unknown Metal type.
if ! printf '#import <MetalFX/MetalFX.h>\nid<MTLFXTemporalDenoisedScaler> probe;\n' | clang -x objective-c -fsyntax-only - >/dev/null 2>&1; then
  echo "Not usable: Apple developer tools are too old (SDK $(xcrun --show-sdk-version 2>/dev/null || echo unknown), needed 26 or newer)."
  echo "Prilis stare nastroje Applu: nainstaluj aktualni Command Line Tools / Xcode (Nastaveni > Obecne > Aktualizace softwaru) a spust sestaveni znovu."
  exit 5
fi
for cmd in git cmake ninja python3; do command -v "$cmd" >/dev/null || { echo "Missing $cmd; install upstream prerequisites first"; exit 1; }; done
python3 "$ROOT/tools/macos-coremath-cache.py" check-space "$repo"
[[ $runtime_only == 1 ]] || python3 "$ROOT/tools/verify_upstream.py" game "$GTAIV_GAME_DIR/GTAIV.exe"
python3 "$ROOT/tools/verify_upstream.py" macos "$repo"
cd "$repo"
[[ ! -e vendor/x86recomp ]] || { echo 'Existing x86recomp checkout: inspect before continuing manually'; exit 1; }
python3 "$ROOT/tools/patch_liberty_pro_max.py" "$repo" "$2"
bash "$ROOT/tools/fetch-mac-runtime.sh" "$repo"
coremath=$(python3 "$ROOT/tools/macos-coremath-cache.py" prepare "$repo")
[[ -d "$coremath" ]] || { echo "CORE-MATH source missing"; exit 1; }
configure_release() {
  cmake --preset release "-DFETCHCONTENT_SOURCE_DIR_COREMATH=$coremath"
}
configure_release
cmake --build --preset release
[[ -x out/build/release/x86recomp/tools/lifter/recomp_lift ]] || { echo 'Lifter not built'; exit 1; }
if [[ $runtime_only == 1 ]]; then echo 'Runtime and lifter built; game step skipped.'; exit 0; fi
tools/lift.sh
configure_release
cmake --build --preset release
[[ -x out/build/release/gtaiv ]] || { echo 'Game binary not built'; exit 1; }
shasum -a 256 out/build/release/gtaiv
printf 'Build finished, NOT verified in game. Keep local; no recompiled game code may be redistributed.\n'
