# Windows launcher controls: version 1.0 readiness

RC5.1 had independent UI gates and a request timer which was wired but never started. Single mouse-up on a server immediately invoked Play; normal list selection looked like a broken button. Host state was not bound to relay process lifetime, and a delayed verification could report ONLINE after Stop. Launch and save-copy paths could leave other actions enabled or change inputs during preparation. The former owner-painted button visuals also obscured WinForms' built-in states.

This change uses standard WinForms flat buttons (native Windows accessibility, mouse and keyboard handling) with the existing charcoal/green Modrinth-inspired design, separate icon rail, original LL branding, responsive scrollable cards and game/relay status. It uses PerMonitorV2 DPI awareness and clamps the initial window to the working area. Buttons remain reachable at small resolutions via page scroll, rather than overlaying rows. Home Play and explicit server Join show the Multiplayer page with its Cancel action. One click selects a server; Join, double-click or Enter starts Play. Refresh never selects or launches automatically. Refresh also reloads eligible local interfaces, preserving a still-present selected interface.

One availability model determines enabled state for every action and alias. The launcher captures the selected folder, endpoint, player name, interface and port before async launch preflight. It retains all current hash checks, save snapshots and installed-module safeguards. A starting/running GTA IV disables relaunch and mod/save mutations. A bounded startup hold closes the gap between process launch and GTA IV detection. The request timer now starts when the launcher is shown and services host/stop/copy through the existing token-checked file. Closing while a launch/maintenance operation is pending cancels launch preparation or asks the player to wait for the bounded operation; it never terminates GTA IV itself. Relay exit and verification callbacks check process identity and do not resurrect a stopped session. Release labels and manifest comparison derive from assembly version; final packaging must set matching project/manifest versions.

## Verification

Portable policy and exact-version tests (no network/game operations):
```sh
dotnet run --project tests/launcher_controls_fixture/Fixture.csproj -c Release
```

Actual Windows Forms dashboard, actual policy and layout, with inert fake operation callbacks:
```powershell
dotnet run --project tests/windows_dashboard_fixture/Fixture.csproj -c Release
```
Run in a disposable Windows GUI test session (not while the player is using their actual launcher). This fixture never launches GTA IV or a real relay, never reads or alters actual saves, performs no uploads or real settings writes, and tests both English and Czech navigation, Start/Stop, Play/Cancel/Join (button/Enter/double-click), no single-click or refresh launch, interface recovery, setup and diagnostics routing, nickname profile, language picker mirroring, exit and minimum-size button geometry. The fixture prints actual desktop DPI; run at 100%, 125% and 150% display scaling and visually inspect enabled/disabled states and no clipped text in the production launcher. This Windows runtime check and a real multiplayer preflight/game launch on both platforms are indispensable before 1.0. Cross-compiling the two Windows binaries from macOS is not runtime verification. No public prerelease is created.
