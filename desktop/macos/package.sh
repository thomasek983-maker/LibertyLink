#!/bin/bash
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
[[ $(uname -m) == arm64 ]]
mkdir -p dist-mac
app="$ROOT/dist-mac/LibertyLink.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources/project/bin"
cp desktop/macos/Info.plist "$app/Contents/Info.plist"
test_stage=$(mktemp -d)
trap 'rm -rf "$test_stage"' EXIT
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
trap - EXIT
xcrun swiftc -disable-sandbox -swift-version 5 -parse-as-library -O -target arm64-apple-macos15.0 desktop/macos/LibertyLink.swift desktop/macos/MacSaveProtection.swift desktop/macos/LauncherDashboard.swift desktop/macos/StructuredDiagnostics.swift desktop/macos/MacCommunityProfile.swift -o "$app/Contents/MacOS/LibertyLink"
(cd dedicated-server && go build -trimpath -o "$app/Contents/Resources/project/bin/LibertyLink-Server" .)
cp -R tools game-adapters "$app/Contents/Resources/project/"
cp LICENSE VERSION "$app/Contents/Resources/project/"
python3 "$app/Contents/Resources/project/tools/macos-native-manifest.py" "$app/Contents/Resources/project" > "$app/Contents/Resources/project/NATIVE-MANIFEST"
release_version=$(sed -n 's/^LibertyLink=//p' "$ROOT/VERSION")
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $release_version" "$app/Contents/Info.plist"
codesign --force --sign - "$app/Contents/Resources/project/bin/LibertyLink-Server"
codesign --force --sign - "$app"
codesign --verify --strict "$app"
# The isolated self-hosted runner cannot mount disk images under /Volumes.
# Preserve the complete .app bundle (resource forks, metadata and symlinks) in a ZIP instead.
ditto -c -k --sequesterRsrc --keepParent "$app" "$ROOT/dist-mac/LibertyLink-macOS-arm64.zip"
(cd dist-mac && shasum -a 256 LibertyLink-macOS-arm64.zip > SHA256SUMS.txt)

