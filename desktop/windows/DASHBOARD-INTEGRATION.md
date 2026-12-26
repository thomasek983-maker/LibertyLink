# Windows primary dashboard integration candidate

The exact React/Tauri dashboard from Windows Launcher Preview 1 remains the
visible client: same dark/gold theme, navigation, cards and animated transitions.
The original native Windows launcher is retained as the engine and classic fallback.

## Packaging (Windows, same commit)

1. Build the ordinary Windows portable package using the existing native .NET
   launcher, verified payload manifest/ASI checksums and LAN relay.
2. Build the Tauri Windows release executable from the same commit, with the
   existing bundled LAN relay and locked frontend dependencies.
3. Before ZIP and Inno Setup packaging, integrate the two outputs:
   ```powershell
   .\desktop\windows\integrate-dashboard.ps1 -PortableDirectory dist-windows\portable -DashboardExecutable desktop\launcher\src-tauri\target\release\libertylink-launcher.exe
   ```
   The script checks required files, invokes the fixed read-only bridge probe,
   copies the dashboard with verified SHA-256, and writes the native bridge
   protocol/hash marker. Start **LibertyLink-Dashboard.exe** from the integrated
   portable package. The installer uses this as its primary shortcut when
   both integration files are in the build input, with a Classic shortcut
   for the original launcher. Standalone UI preview packages remain locked.
4. Run Windows acceptance of the integrated package before publication.

## Safety and verification boundary

LAN selection only changes the selected endpoint. The explicit Play action
invokes a fixed native bridge command and runs the existing WinForms Play
routine behind the dashboard, not the historical, unregistered Rust launch
path. That routine validates the LAN interface and module receipt/checksums,
runs the LLN3 network preflight, creates and verifies a local story-save
snapshot, configures the native adapter and only then requests actual GTA
launch. A per-user native operation lock excludes concurrent installation or
launch preparation, including between classic and dashboard clients. The
hidden launcher serves existing token-checked game menu requests; the
dashboard owns its local relay and handles host/stop requests. No credentials
or arbitrary executable names are accepted by the bridge. Community remains
locked and cannot invoke the LAN bridge automatically.

The native process returning success means only a launch request was accepted
after existing checks, not that multiplayer joined or gameplay worked.
Ordinary LAN uses current local story saves (with backup); this is not Community
profile isolation. Keep the existing Community fail-closed gates unchanged.

The frontend interaction fixtures cover unavailable-engine refusal, actual
production React bundle with stub native IPC, explicit LAN Play/Install routing,
no launch from selection and Community remaining unavailable even when the
directory claims joinability. A real Windows compile, native bridge probe,
module ownership and save-snapshot tests, and legitimate GTA IV LAN play
acceptance are still required before shipping this integrated package.
No production service or public release is changed here.

## Exact read-only game status (bridge v2)

The adjacent hashed native bridge handles the fixed `--tauri-lan-status <local GTA IV folder>` command without starting a UI or touching any game/save files. The v2 marker and exact native executable hash are required before the new command is sent. Status distinguishes unsupported or missing GTA IV, install required, intact older ASI (update), exact current ASI/receipt, damaged or foreign installation, and unavailable bridge/payload. Only exact current status enables the dashboard Play action; the native launch still independently verifies the installation, network and local story-save snapshot. Unverified or stale folder results never enable a new folder. The dashboard does not display raw native errors on status checks.

## Hosting readiness

The dashboard only reports LAN hosting success after the bundled Go process confirms the exact requested private game bind and discovery bind (UDP 27891). A failed bind is reaped, and no server-running state or success toast is set. The host dialog exposes only effective controls: local interface, game port, the current 4-slot limit and guidance for in-game F10 permissions and F3 activities. Saved-only rules are no longer presented as live gameplay switches. The standalone Rust fixture can be run with the actual built relay by compiling `rustc --edition=2021 --test desktop/launcher/src-tauri/src/lan_process.rs -o lan-process-test` and running `LL_TEST_RELAY=<built relay> ./lan-process-test --test-threads=1`; it proves both port binds, occupied-port refusal and cleanup.
