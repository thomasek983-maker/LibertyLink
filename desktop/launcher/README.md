# LibertyLink Desktop Launcher

The new cross-platform Tauri + Rust + React desktop application is being introduced alongside the existing Windows Forms and SwiftUI launchers. The legacy launchers remain available as a fallback while feature parity is completed.

## Development

Requirements: Node.js 22+, Rust stable, and the platform prerequisites documented by Tauri.

    npm install
    npm run tauri:dev

Build:

    npm run tauri:build

The CI job builds the Go relay for the current platform and places it in \`src-tauri/resources\` before bundling the desktop app.

## Windows UI preview

The Windows Tauri view is a separate Modrinth-inspired shell rendered only when the runtime platform is Windows. It uses the existing React/Tauri backend and does not replace the legacy WinForms launcher or the macOS SwiftUI application.

Game launch stays disabled in this preview until the Tauri Windows path is connected to the verified save-snapshot and guest-safety flow. The host wizard starts a LAN relay only; LLN3 does not enforce the saved gameplay rule presets yet. A focused workflow builds only the Windows Tauri package on the self-hosted Windows runner.

## Current implementation boundary

Implemented in this milestone:

- New charcoal / amber dashboard and nine-page navigation.
- Persistent nickname, game path, connection defaults, keybind profile and host-rule preset.
- LAN interface enumeration and LLN3 discovery through the existing Go relay.
- UDP 27890 / 27891 diagnostics.
- Start / stop of the bundled local LAN relay.
- Windows launch path using the existing receipt-verified 0.4.0 ASI installation and native config.
- macOS launch path using the existing managed Liberty Pro Max native app and verified 1.0.8.0 source fingerprint.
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

The Tauri launcher is a development preview and is **not included** in the 0.4.0 RC2 Windows/macOS release packages. Its current `connect_server` launch path does not yet call the verified Windows/Mac save-protection flow used by the platform-native launchers. Do not use this preview to launch multiplayer sessions until save-protection parity and platform tests are complete. The RC2 packages use the Windows Forms and SwiftUI launchers instead.
