#!/bin/bash
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
[[ $(uname -m) == arm64 ]]
# Full Xcode supplies SwiftUI's macro plugin on recent SDKs; the separate
# Command Line Tools may lack it. Select it only for this process.
if [[ -z "${DEVELOPER_DIR:-}" && "$(xcode-select -p)" == /Library/Developer/CommandLineTools && -d /Applications/Xcode.app/Contents/Developer ]]; then
  export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
fi
# Internal QA/release packages must use the exact committed inputs. A fresh
# staging directory cannot inherit stale app files or generated Python cache.
git rev-parse --verify HEAD >/dev/null
git diff --quiet HEAD -- desktop/macos tools game-adapters game-client/grandcoop third_party/grandcoopiv dedicated-server tests VERSION LICENSE docs/THIRD-PARTY-NOTICES.md || {
  echo "Commit the exact package inputs before building the macOS QA archive."; exit 1;
}
mkdir -p dist-mac
stage=$(mktemp -d "$ROOT/dist-mac/.package.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
app="$stage/LibertyLink.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources/project/bin"
cp desktop/macos/Info.plist "$app/Contents/Info.plist"
test_stage="$stage/tests"
mkdir "$test_stage"
python3 tests/macos_native_manifest_test.py
python3 tests/macos_coremath_cache_test.py
python3 tests/macos_dashboard_contract.py
python3 tests/macos_game_language_test.py
# The self-hosted Mac runner is already sandboxed; disable Swift's nested macro sandbox.
xcrun swiftc -disable-sandbox -parse-as-library desktop/macos/MacSaveProtection.swift tests/macos_save_protection_test.swift -o "$test_stage/save-protection-test"
"$test_stage/save-protection-test"
xcrun swiftc -disable-sandbox -swift-version 5 -parse-as-library desktop/macos/StructuredDiagnostics.swift tests/macos_structured_diagnostics_test.swift -o "$test_stage/structured-diagnostics-test"
"$test_stage/structured-diagnostics-test"
# The Community boundary stays probe-only. Test the launcher-created profile,
# the exact native startup guard and nonblocking frame mailbox without GTA IV.
xcrun clang++ -std=c++20 -Wall -Wextra -Werror tests/mac_community_profile_probe.cpp -o "$test_stage/community-profile-probe"
xcrun clang++ -std=c++20 -Wall -Wextra -Werror -pthread tests/mac_community_frame_test.cpp -o "$test_stage/community-frame-test"
python3 tests/mac_community_profile_probe.py "$test_stage/community-profile-probe"
"$test_stage/community-frame-test"
xcrun swiftc -disable-sandbox -swift-version 5 -parse-as-library desktop/macos/MacCommunityProfile.swift tests/macos_community_profile_test.swift -o "$test_stage/community-profile-test"
"$test_stage/community-profile-test" "$test_stage/community-profile-probe"
rm -rf "$test_stage"
xcrun swiftc -disable-sandbox -swift-version 5 -parse-as-library -O -target arm64-apple-macos15.0 -D LL_OFFICIAL_BETA desktop/macos/LibertyLink.swift desktop/macos/MacSaveProtection.swift desktop/macos/LauncherDashboard.swift desktop/macos/StructuredDiagnostics.swift desktop/macos/MacCommunityProfile.swift desktop/macos/CommunityFixtureWire.swift desktop/macos/CommunityFixtureTransport.swift desktop/macos/CommunityFixtureTLS.swift desktop/macos/CommunityOfficialBeta.swift -o "$app/Contents/MacOS/LibertyLink"
(cd dedicated-server && go build -trimpath -o "$app/Contents/Resources/project/bin/LibertyLink-Server" .)
# Archive only the audited tracked sources (no untracked cache, keys or old outputs).
git archive HEAD tools game-adapters game-client/grandcoop third_party/grandcoopiv LICENSE VERSION docs/THIRD-PARTY-NOTICES.md | tar -xf - -C "$app/Contents/Resources/project"
python3 "$app/Contents/Resources/project/tools/macos-native-manifest.py" "$app/Contents/Resources/project" > "$app/Contents/Resources/project/NATIVE-MANIFEST"
python3 "$ROOT/tools/macos-native-manifest.py" "$ROOT" | cmp -s "$app/Contents/Resources/project/NATIVE-MANIFEST" - || { echo "Packaged Mac adapter differs from source"; exit 1; }
release_version=$(sed -n 's/^LibertyLink=//p' "$ROOT/VERSION")
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $release_version" "$app/Contents/Info.plist"
codesign --force --sign - "$app/Contents/Resources/project/bin/LibertyLink-Server"
codesign --force --sign - "$app"
codesign --verify --deep --strict "$app"
# Maintenance must not alter the signed bundle: run the bundled Python tools the
# way the installer does (imports included), then prove the signature again.
PYTHONDONTWRITEBYTECODE=1 python3 "$app/Contents/Resources/project/tools/patch_liberty_pro_max.py" "$stage/missing" 0000000000000000000000000000000000000000 >/dev/null 2>&1 && exit 1
PYTHONDONTWRITEBYTECODE=1 python3 "$app/Contents/Resources/project/tools/macos-native-manifest.py" "$app/Contents/Resources/project" >/dev/null
[[ -z "$(find "$app" -name __pycache__)" ]]
codesign --verify --deep --strict "$app"
# The isolated self-hosted runner cannot mount disk images under /Volumes.
# Preserve the complete .app bundle (resource forks, metadata and symlinks) in a ZIP instead.
ditto -c -k --sequesterRsrc --keepParent "$app" "$stage/LibertyLink-macOS-arm64.zip"
(cd "$stage" && shasum -a 256 LibertyLink-macOS-arm64.zip > SHA256SUMS.txt)
# Keep an existing completed generated app rather than merge old bundle files.
if [[ -e "$ROOT/dist-mac/LibertyLink.app" ]]; then
  previous=$(mktemp -d "$ROOT/dist-mac/.previous-app.XXXXXXXX")
  mv "$ROOT/dist-mac/LibertyLink.app" "$previous/LibertyLink.app"
fi
mv "$app" "$ROOT/dist-mac/LibertyLink.app"
mv -f "$stage/LibertyLink-macOS-arm64.zip" "$stage/SHA256SUMS.txt" "$ROOT/dist-mac/"
(cd dist-mac && shasum -a 256 -c SHA256SUMS.txt)

