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
rm -rf "$test_stage"
trap - EXIT
xcrun swiftc -disable-sandbox -swift-version 5 -parse-as-library -O -target arm64-apple-macos15.0 desktop/macos/LibertyLink.swift desktop/macos/MacSaveProtection.swift desktop/macos/LauncherDashboard.swift -o "$app/Contents/MacOS/LibertyLink"
(cd dedicated-server && go build -trimpath -o "$app/Contents/Resources/project/bin/LibertyLink-Server" .)
cp -R tools game-adapters "$app/Contents/Resources/project/"
cp LICENSE VERSION "$app/Contents/Resources/project/"
codesign --force --sign - "$app/Contents/Resources/project/bin/LibertyLink-Server"
codesign --force --sign - "$app"
codesign --verify --strict "$app"
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
ditto "$app" "$stage/LibertyLink.app"
ln -s /Applications "$stage/Applications"
hdiutil create -volname LibertyLink -srcfolder "$stage" -ov -format UDZO "$ROOT/dist-mac/LibertyLink-arm64.dmg"
(cd dist-mac && shasum -a 256 LibertyLink-arm64.dmg > SHA256SUMS.txt)
