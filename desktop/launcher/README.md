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


## Community directory and shared account (development)

Set the operator environment variable **LL_COMMUNITY_ORIGIN** to the canonical, trusted HTTPS origin of a configured Community API before starting the desktop client. An origin is only a scheme and host, optional non-default port, and an optional trailing slash. The default official HTTPS origin is the operator-owned `https://144.24.204.196`, whose valid TLS health and directory were confirmed from the authorized Windows runner on 2026-12-26. An explicit empty or invalid override disables the client; it never silently falls back. If the VPS IP changes, rotate the official configuration before accepting credentials on a new endpoint. Registration and actual gameplay remain separate.

The no-argument Tauri command `community_directory` and the account commands share one fixed native HTTPS endpoint captured at launcher startup. The independent Rust crate `libertylink-community-directory` uses native platform certificate verification, TLS 1.2+, bounded JSON response bodies, no redirect, no proxy, and fixed public GET paths `/health` and `/v1/servers`. It confirms the Community service and strict Freeroam/no-campaign/equal-access/no-player-operator/no-privileged-trainer policy before display or authenticated operations. The WebView keeps its IPC-only connect CSP; it cannot supply an origin, URL, method, or arbitrary route.

Choose **Account & details** in the official Community row. The same account works when the website and launcher use the same operator-configured Community API: login, registration (only if open), verified account status, preferred activity, sign out, explicit sign out all devices, and password change. The native account client uses only the seven fixed account operations on `/v1/accounts`, `/v1/login`, `/v1/me`, `/v1/logout`, `/v1/logout-all`, and `/v1/password`. It verifies the public health/directory before sensitive operations, confirms the account identity via `/v1/me`, and keeps the bearer solely in native process memory. Only the public account ID, username and preference are returned to the WebView. The launcher does not save passwords/tokens or put them in URLs or settings. A local sign-out clears the bearer even when server revocation cannot be confirmed. Password-change uncertainty clears the local session without claiming success. No operator key, transport key or credential is included.

The UI distinguishes **HTTPS API response** from **directory-reported gameplay status**. Null player count means unknown. A failed refresh discards prior server state; server selection is session-local and does not change LAN settings. Jobs, apartments, garages, racing and minigames are explicitly planned, not asserted playable. Even an online/joinable directory response does not enable game launch: the frontend action is locked and the pre-existing unsafe launch command is not registered. Native authenticated game entry, save/profile isolation, actual activity integration and platform acceptance remain separate work.

### Validation

With Node 24, Rust stable and OpenSSL:

    npm ci
    npm test
    cargo test --manifest-path src-tauri/community-directory/Cargo.toml --locked
    cargo build --manifest-path src-tauri/community-directory/Cargo.toml --locked --example directory_probe --example account_probe

On Linux, use the built probe to exercise the actual Node Community API under a temporary loopback HTTPS fixture:

    python3 tests/community-https-smoke.py src-tauri/community-directory/target/debug/examples/directory_probe
    python3 tests/community-account-https-smoke.py src-tauri/community-directory/target/debug/examples/account_probe

The Python fixtures use fresh in-memory Node servers, temporary self-signed certificates and per-child OpenSSL trust environments only. The account fixture creates an account through a browser-like HTTPS request, then logs in via the actual native Rust account client, confirms shared identity/preferences, revocation on one or all devices, password rotation, external revocation, closed registration, unconfirmed local logout, mismatched identity, HTTPS certificate validation, redirect/proxy refusal and bounded responses. It also registers through the native client and confirms browser login to the same identity. The directory fixture tests secure directory retrieval and rejection of an untrusted certificate, redirect and oversized response. It does not modify user trust stores or contact production. The JavaScript tests include an interaction smoke test of the actual production React bundle in a DOM with stubbed Tauri IPC; it covers offline/unknown, online-but-locked, failure clearing and LAN selection without game launch. Real Windows/macOS Tauri packaging and live GTA gameplay are not established by these tests.

### Launcher-owned private relay lifetime

The bundled desktop relay uses an explicit stdin lifetime pipe. Starting a relay waits for its real game/discovery port binds; closing the launcher or explicitly stopping the relay closes the pipe and releases both ports. Manual dedicated-server use without `--parent-pipe` is unaffected. The game process is not shut down by this mechanism. Local invite addresses come from the running relay, not the selected remote server.

Private LAN hosts may choose a 1–32 ASCII-character display label. New relays
advertise the name through optional nonce-paired discovery; old relays still
appear with their verified addresses and generic labels. The name is not an
account identity, public listing, or host permission. Avoid personal details
in LAN discovery labels. See the [discovery compatibility contract](../../dedicated-server/NAMED-DISCOVERY.md).
