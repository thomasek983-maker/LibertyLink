#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Local installation from user-owned GTA IV, never redistributes translated code.
set -euo pipefail
export PATH="/opt/homebrew/bin:/opt/homebrew/sbin:/usr/bin:/bin:/usr/sbin:/sbin:$PATH"
# Python must never write __pycache__ into the signed application bundle.
export PYTHONDONTWRITEBYTECODE=1
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[[ $(uname -s) == Darwin && $(uname -m) == arm64 ]] || { echo "Apple Silicon macOS required"; exit 1; }
[[ $# == 1 || ( $# == 3 && $2 == --build-root ) ]] || { echo "Usage: install-native-mac.sh <GTA IV folder> [--build-root <existing external APFS folder>]"; exit 2; }
game=$(cd "$1" && pwd -P)
[[ -f "$game/GTAIV.exe" && -d "$game/pc" && -d "$game/common" ]] || { echo "Incomplete game directory."; exit 1; }
actual=$(shasum -a 256 "$game/GTAIV.exe" | cut -d' ' -f1)
[[ "$actual" == 3d90e7c516fa450ca002e5031e62c0f66b404590f33e6cc9793b0da4fffbfd0f ]] || { echo "This build requires the original GTA IV 1.0.8.0 executable (upstream Liberty Pro Max requirement)."; exit 1; }
base="$HOME/Library/Application Support/LibertyLink"
# Keep the last complete build log; the launcher window alone loses it.
logs="$HOME/Library/Logs/LibertyLink"
if mkdir -p "$logs" 2>/dev/null && [[ ! -L "$logs" ]]; then
  [[ ! -f "$logs/native-build.log" ]] || mv -f "$logs/native-build.log" "$logs/native-build.previous.log"
  exec > >(tee "$logs/native-build.log") 2>&1
  echo "Build log: $logs/native-build.log"
fi
build_root="$base/builds"
external_root=""
external_uuid=""
external_inode=""
if [[ $# == 3 ]]; then
  approved=$(python3 "$ROOT/tools/macos-coremath-cache.py" external-root "$3" "$game")
  IFS=$'\t' read -r external_root external_uuid external_inode <<< "$approved"
  [[ -n "$external_root" && -n "$external_uuid" && -n "$external_inode" ]] || { echo "External build folder was not verified."; exit 1; }
  build_root="$external_root"
else
  python3 "$ROOT/tools/macos-coremath-cache.py" check-space "$(cd "$HOME" && pwd -P)"
  mkdir -p "$base/builds"
fi
mkdir -p "$base"
[[ "$base" == "$(cd "$base" && pwd -P)" && ! -L "$base" ]] || { echo "LibertyLink registration directory is redirected; refusing install."; exit 1; }
if ! xcode-select -p >/dev/null 2>&1; then
  xcode-select --install || true
  echo "Finish Apple's Command Line Tools installation and click Install again."
  exit 3
fi
if ! command -v brew >/dev/null; then
  echo "Homebrew is required for this local build. Install from https://brew.sh/ and click Install again."
  exit 4
fi
# Explicitly invoked by the install button. Homebrew is run as the user, never sudo.
brew install cmake ninja sdl3 ffmpeg llvm@22 glslang spirv-cross python
python3 "$ROOT/tools/verify_upstream.py" game "$game/GTAIV.exe"
lock="$base/install.lock"
# A lock left behind by a killed run is removed once its process is gone.
if [[ -d "$lock" && -f "$lock.pid" ]] && ! kill -0 "$(cat "$lock.pid")" 2>/dev/null; then rmdir "$lock" 2>/dev/null || true; fi
mkdir "$lock" || { echo "Another install is active, or previous install was interrupted. Check $lock."; exit 1; }
echo $$ > "$lock.pid"
manifest_before=""
manifest_after=""
repo=""
# Runs on success and on every failure: this run's own temporary files must not
# eat the space the next attempt needs. Older builds are never touched.
finish() {
  code=$?
  [[ -z "$manifest_before" ]] || rm -f -- "$manifest_before"
  [[ -z "$manifest_after" ]] || rm -f -- "$manifest_after"
  if [[ -n "$repo" && -d "$repo" ]]; then python3 "$ROOT/tools/macos-coremath-cache.py" prune "$repo" || true; fi
  rm -f -- "$lock.pid"; rmdir "$lock"
  if [[ $code != 0 ]]; then echo "BUILD FAILED (exit $code). The previous native game stays installed."; fi
}
trap finish EXIT
manifest_before=$(mktemp "$base/native-manifest.XXXXXXXX")
manifest_after=$(mktemp "$base/native-manifest.XXXXXXXX")
python3 "$ROOT/tools/macos-native-manifest.py" "$ROOT" > "$manifest_before"
if [[ -f "$ROOT/NATIVE-MANIFEST" ]]; then
  cmp -s "$ROOT/NATIVE-MANIFEST" "$manifest_before" || { echo "Bundled adapter source changed; reinstall LibertyLink."; exit 1; }
fi
if [[ -n "$external_root" ]]; then
  rechecked=$(python3 "$ROOT/tools/macos-coremath-cache.py" external-root "$external_root" "$game")
  [[ "$rechecked" == "$approved" ]] || { echo "External build volume changed; retry."; exit 1; }
else
  python3 "$ROOT/tools/macos-coremath-cache.py" check-space "$build_root"
fi
repo=$(mktemp -d "$build_root/native.XXXXXXXX")
pin=9bc800e54577fe1d6b11d122e1e016a362473b6e
git init "$repo"
git -C "$repo" remote add origin https://github.com/Awis13/liberty-pro-max.git
git -C "$repo" fetch --depth 1 origin "$pin"
git -C "$repo" checkout --detach FETCH_HEAD
bash "$ROOT/tools/build-native-mac.sh" "$repo" "$pin" "$game"
if [[ -n "$external_root" ]]; then
  python3 "$ROOT/tools/macos-coremath-cache.py" external-root-verify "$external_root" "$game" "$external_uuid" "$external_inode"
fi
app="$repo/out/build/release/Liberty Pro Max.app"
[[ "$app" == "$(cd "$app" && pwd -P)" && ! -L "$app/Contents/MacOS/gtaiv" ]] || { echo "Built native app was redirected; refusing registration."; exit 1; }
test -x "$app/Contents/MacOS/gtaiv"
mkdir -p "$app/Contents/Resources"
python3 "$ROOT/tools/macos-native-manifest.py" "$ROOT" > "$manifest_after"
cmp -s "$manifest_before" "$manifest_after" || { echo "Adapter source changed during build; old build retained."; exit 1; }
cp "$manifest_before" "$app/Contents/Resources/LibertyLink-Version.txt"
codesign --force --sign - "$app"
codesign --verify --strict "$app"
file "$app/Contents/MacOS/gtaiv" | grep -i arm64
# Record the final signed executable digest outside the sealed app bundle.
# Local consistency witness only; no authenticity claim against a local writer.
binary_sha=$(shasum -a 256 "$app/Contents/MacOS/gtaiv" | cut -d' ' -f1)
receipt="$(dirname "$app")/LibertyLink-Native-Receipt.txt"
{ cat "$manifest_before"; printf 'MacBinarySHA256=%s\n' "$binary_sha"; } > "$receipt"
# Pointer publication occurs only after both source and signed binary witnesses exist.
# Transactional pointer update: retain older build and never overwrite original LPM app.
if [[ -n "$external_root" ]]; then
  python3 "$ROOT/tools/macos-coremath-cache.py" external-root-verify "$external_root" "$game" "$external_uuid" "$external_inode"
fi
tmp=$(mktemp "$base/native-app.XXXXXXXX")
if [[ -n "$external_root" ]]; then
  printf 'external-root=%s\t%s\t%s\n%s\n' "$external_root" "$external_uuid" "$external_inode" "$app" > "$tmp"
else
  printf '%s\n' "$app" > "$tmp"
fi
mv -f "$tmp" "$base/native-app"
echo "Local application ready: $app"
