# LibertyLink Desktop Launcher

The new cross-platform Tauri + Rust + React desktop application is being introduced alongside the existing Windows Forms and SwiftUI launchers. The legacy launchers remain available as a fallback while feature parity is completed.

## Development

Requirements: Node.js 22+, Rust stable, and the platform prerequisites documented by Tauri.

    npm install
    npm run tauri:dev

Build:

    npm run tauri:build

The CI job builds the Go relay for the current platform and places it in \`src-tauri/resources\` before bundling the desktop app.

## Current implementation boundary

Implemented in this milestone:

- New charcoal / amber dashboard with a dedicated Community page.
- Persistent nickname, game path, connection defaults, keybind profile and host-rule preset.
- LAN interface enumeration and LLN3 discovery through the existing Go relay.
- UDP 27890 / 27891 diagnostics.
- Start / stop of the bundled local LAN relay.
- Windows launch-path source using the existing receipt-verified 0.4.0 ASI installation and native config (not enabled in this preview).
- macOS launch-path source using the existing managed Liberty Pro Max native app and verified 1.0.8.0 source fingerprint (not enabled in this preview).
- Czech / English preference storage and reduced-motion preference.
- Host wizard with cheat permissions and session rule presets.

Not yet complete:

- The current LLN3 relay does not enforce the host wizard's gameplay rule presets. The UI reports this explicitly.
- The player roster endpoint is not yet available.
- Full in-game F4 Control Center, in-game key remapping and custom HUD editor still require native game-hook work.
- The new launcher does not replace the original GTA IV singleplayer interface.
- A successful launcher build is not proof of live Windows-to-native-Mac gameplay.

Do not publish this development application as LibertyLink 1.0.0 until the project-wide acceptance tests pass.

## Release gate — 0.4.0 RC2

The Tauri launcher is a development preview and is **not included** in the 0.4.0 RC2 Windows/macOS release packages. Its historical `connect_server` launch implementation does not yet call the verified Windows/Mac save-protection flow used by the platform-native launchers and is no longer registered as Tauri IPC. Game launch is disabled in this preview. LAN relay hosting, discovery, server selection and diagnostics remain independent. The RC2 packages use the Windows Forms and SwiftUI launchers instead.


## Community directory (development)

Set the operator environment variable **LL_COMMUNITY_ORIGIN** to the canonical, trusted HTTPS origin of a configured Community API before starting the desktop client. An origin is only a scheme and host, optional non-default port, and an optional trailing slash. No production address is built into the app. Without this configuration the page reports that the directory is unavailable; it never invents servers or player numbers.

The no-argument Tauri command `community_directory` calls the small independent Rust crate `libertylink-community-directory`. It uses native platform certificate verification, a bounded HTTPS request, no redirect, no proxy, and the two fixed public GET paths `/health` and `/v1/servers`. The app confirms the Community service and strict Freeroam/no-campaign/equal-access/no-player-operator/no-privileged-trainer directory policy before showing the response. It returns an allowlisted object to the React page, not credentials, connection addresses, arbitrary links or game commands. The WebView keeps its existing IPC-only connect CSP. No account data is requested or persisted.

The UI distinguishes **HTTPS API response** from **directory-reported gameplay status**. Null player count means unknown. A failed refresh discards prior server state; server selection is session-local and does not change LAN settings. Jobs, apartments, garages, racing and minigames are explicitly planned, not asserted playable. Even an online/joinable directory response does not enable game launch: the frontend action is locked and the pre-existing unsafe launch command is not registered. Native authenticated game entry, save/profile isolation, actual activity integration and platform acceptance remain separate work.

### Validation

With Node 24, Rust stable and OpenSSL:

    npm ci
    npm test
    cargo test --manifest-path src-tauri/community-directory/Cargo.toml --locked
    cargo build --manifest-path src-tauri/community-directory/Cargo.toml --locked --example directory_probe

On Linux, use the built probe to exercise the actual Node Community API under a temporary loopback HTTPS fixture:

    python tests/community-https-smoke.py src-tauri/community-directory/target/debug/examples/directory_probe

The Python fixture uses a fresh in-memory Node server, temporary self-signed certificate and per-child OpenSSL trust environment only; it tests secure directory retrieval and rejection of an untrusted cert, redirect and oversized response. It does not modify user trust stores or contact production. The JavaScript tests include an interaction smoke test of the actual production React bundle in a DOM with stubbed Tauri IPC; it covers offline/unknown, online-but-locked, failure clearing and LAN selection without game launch. Real Windows/macOS Tauri packaging and live GTA gameplay are not established by these tests.
