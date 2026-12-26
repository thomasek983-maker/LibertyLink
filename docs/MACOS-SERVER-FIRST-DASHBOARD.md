# macOS server-first launcher

The native SwiftUI dashboard opens directly to one server browser, with Quick Connect next to it and only Servers, Host LAN, and Settings in the main navigation. Account, game installation, diagnostics, controls and saved-game preferences remain available from Settings.

- Official Community displays only the existing HTTPS directory response or an unknown/unconfigured state. It is not a playable endpoint or a LAN fallback. Account opens the existing account screen; signing in does not start gameplay.
- LAN discovery clears prior rows and selection while scanning and on failure. Counts and measured latency are the last successful scan only. A row selects the address, never starts GTA IV; full rows cannot be selected. Quick Connect uses the existing native game, network and save preflight. The existing offline diagnostic remains in Game setup.
- Host LAN retains the original local network interface, port, start/stop and verification behavior. The process status does not claim public reachability. No protocol, save policy or account/IPC code changed.

## Validation

`python3 tests/macos_dashboard_contract.py` is a source contract only (no game or network). The isolated Mac runner should additionally build the full native launcher with the existing SwiftUI ARM64 compile command in quality validation. Once actual Mac access is available, exercise the three navigation entries, successful and failed discovery, selecting an available row (no launch), explicit Quick Connect with already supported game and LAN endpoint, Host/Stop, account refresh/sign-in and cancellation. Check keyboard navigation and a 980×650 window. A compiled launcher is not live GTA acceptance.
