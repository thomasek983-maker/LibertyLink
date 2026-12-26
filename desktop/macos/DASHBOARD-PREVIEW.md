# macOS server-first dashboard acceptance

The actual `LibertyLinkDashboard` uses the same charcoal, green action and gold
brand colors as the Windows classic launcher, with a responsive two-column
server browser and explicit Quick Connect. A narrower window stacks the cards.
Server selection never launches the game. Disabled actions are visibly disabled;
the readiness reason is presented in text rather than color alone. System
reduce-motion and the existing launcher motion preference are honored for page
transitions.

## Real UI behavior

- Discovery is limited to private LAN/VPN; invalid manual fields do not stop
  broadcast discovery. The list rejects malformed/duplicate rows, omits stale
  rows during refresh, labels discovery latency, and keeps unavailable/full
  rows from becoming selected. Selecting a row only fills the endpoint.
  After refresh of a selected row, the user must select again or explicitly
  confirm the direct address. Editing IP/port clears stale row selection.
- Quick Connect displays the actual reason joining is blocked (game setup,
  matching build, valid private endpoint, nickname, interface, stale selection,
  active game, or local host verification). It uses an explicit Join action,
  captures the chosen endpoint/game/interface at launch, and retains existing
  LLN3 + two-port preflight and local save protection before starting the game.
  The launcher reports a started **game process**, never claims in-game join
  confirmation.
- Hosting has its own port; it never overwrites the remote address/port.
  Host verification is tied to the exact running process and cannot overwrite
  a later host attempt. A stopped/failed relay loses its advertised address;
  invite copy and use-address are enabled only after both UDP checks pass.
  The discovery port 27891 is reserved. Starting a server and launching a
  game remain distinct actions.
- The Community card distinguishes unconfigured, unverified, checking,
  unavailable, offline, online with entry closed, and unsupported client.
  Counts are shown only from a verified listing. Login/registration and
  password/account security retain the existing native control-plane checks.
  An account does not enable Community gameplay.
- The unused alternate legacy ContentView (automatic launch on tapping
  a server) is removed. No native F10, game adapter, actual Community transport,
  profile gate, story/save protection algorithm, CI, public hosting or release
  configuration was changed by this UI candidate.

## Portable checks

From repository root, with Swift installed:

```sh
python3 tests/macos_dashboard_contract.py
python3 tests/macos_dashboard_policy_test.py
swiftc -frontend -parse desktop/macos/LibertyLink.swift desktop/macos/LauncherDashboard.swift
swiftc -frontend -parse -D LL_DASHBOARD_PREVIEW \
  desktop/macos/LibertyLink.swift desktop/macos/LauncherDashboard.swift tests/macos_dashboard_preview.swift
```

The policy test compiles the exact Foundation-only source used by the model
and exercises private IP/port rules, discovery row bounds, all join blockers
and independent local host states. Source contract checks connect that policy
to the real SwiftUI actions. Verified on Linux with Swift 6.2.3. These are
not AppKit/SwiftUI typechecking, native game execution or a live LAN check.

## Actual-view preview on isolated Apple Silicon

In a separately approved isolated macOS ARM64 runner workspace:

```sh
set -eu
tmp=$(mktemp -d)
xcrun swiftc -disable-sandbox -swift-version 5 -D LL_DASHBOARD_PREVIEW \
  -parse-as-library -target arm64-apple-macos15.0 \
  desktop/macos/LibertyLink.swift desktop/macos/MacSaveProtection.swift \
  desktop/macos/LauncherDashboard.swift desktop/macos/StructuredDiagnostics.swift \
  desktop/macos/MacCommunityProfile.swift tests/macos_dashboard_preview.swift \
  -o "$tmp/dashboard-preview"
"$tmp/dashboard-preview" "$tmp/previews"
python3 tests/verify-macos-dashboard-preview.py "$tmp/previews"
python3 tests/macos_community_account_test.py
```

The preview renders the same real view via SwiftUI ImageRenderer (not a drawn
mockup). Because macOS ImageRenderer omits AppKit-backed ScrollView subtrees,
the compile-only preview uses the exact same page cards in a static clipped
viewport at the proposed window width and height. AppKit TextField editing
surfaces also appear as a saturated yellow forbidden-view marker in ImageRenderer;
only the preview displays matching read-only field values from the same
Binding<String> and existing field labels. Shipped TextField, Picker bindings,
input behavior and interactive ScrollView remain unchanged. The screenshot
banner explicitly says SYNTHETIC PREVIEW · STATIC FIELDS: these are not actual
AppKit input-surface captures or evidence of working native interaction. It renders four labeled **SYNTHETIC PREVIEW** PNGs: normal English
server layout, Czech setup-required layout, compact empty state, and Czech host
state. The compile-only injection uses disposable data, no live discovery,
no account network, no actual game/profile/save access, no diagnostic timer or
sender, and no real account credentials. The fixture's temporary diagnostics
sink is blocked. The shipped package does not define this build flag.

Before writing any artifact the executable verifies central-content pixel
variation, bright details and coverage across at least three of five vertical
bands, excluding the sidebar, top bar and footer. The independent standard-
library Python verifier checks the same threshold and can inspect downloaded
artifacts without Swift or AppKit. Its self-test rejects a uniform blank and
a lone heading; it also rejected every actual blank PNG from the earlier
ARM64 run 51959716334 (uniform RGB 28,30,34 in the central rectangle).
The checker also refuses broad saturated #FFCC00 placeholder blocks, distinct
from the launcher’s muted gold. Three actual previous captures from ARM64 run
51960901527 contained such blocks (the compact empty viewport contained none);
the updated checker rejects those three and accepts the compact capture.
Both checks must pass; visual review still matters.

Review the PNGs for text clipping, responsive layout, contrast, correct
blocked/verified states and right-column availability. ImageRenderer may not
render every AppKit-backed control identically to a live window; a runner
without an AppKit/WindowServer session can compile the preview but may not
produce valid images. Actual macOS SwiftUI compile/render and real-game
acceptance remain separate until executed on the approved runner.
