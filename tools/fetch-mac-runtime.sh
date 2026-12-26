#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# The audited upstream manifest pins a full commit, never a drifting branch.
set -euo pipefail
[[ $# == 1 ]] || { echo 'Usage: fetch-mac-runtime.sh <verified LPM checkout>'; exit 2; }
repo=$(cd "$1" && pwd -P)
manifest="$repo/X86RECOMP"
expected='liberty 81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3'
[[ -f "$manifest" && ! -L "$manifest" && $(cat "$manifest") == "$expected" ]] || { echo 'Unexpected x86recomp manifest; use the exact audited upstream checkout.'; exit 1; }
pin=${expected#liberty }
vendor="$repo/vendor"
[[ ! -L "$vendor" && ! -e "$vendor/x86recomp" && ! -L "$vendor/x86recomp" ]] || { echo 'Existing x86recomp checkout; do not overwrite it.'; exit 1; }
mkdir -p "$vendor"
# A detached shallow fetch saves time and does not consult the mutable liberty branch.
stage=$(mktemp -d "$vendor/.x86recomp.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
git init -q "$stage"
git -C "$stage" remote add origin https://github.com/Awis13/x86recomp.git
git -C "$stage" fetch --no-tags --depth=1 origin "$pin"
[[ $(git -C "$stage" rev-parse FETCH_HEAD) == "$pin" ]] || { echo 'Runtime commit mismatch'; exit 1; }
git -C "$stage" checkout --detach "$pin"
[[ $(git -C "$stage" rev-parse HEAD) == "$pin" && $(git -C "$stage" rev-parse --is-shallow-repository) == true ]] || { echo 'Runtime checkout mismatch'; exit 1; }
[[ ! -e "$vendor/x86recomp" && ! -L "$vendor/x86recomp" ]] || { echo 'Runtime destination appeared during fetch'; exit 1; }
mv "$stage" "$vendor/x86recomp"
trap - EXIT
