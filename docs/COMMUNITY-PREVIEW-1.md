# LibertyLink 0.5.0 Community Preview 1

**Experimental prerelease. Not LibertyLink 1.0, not an open or gameplay-ready Community server.** This package is suitable for development and controlled LAN testing only. Real Windows/macOS GTA IV gameplay, account-bound save isolation, native Community replication and gameplay activity hooks still require acceptance on legally installed games. Back up saves before testing LAN. Do not expose the LLN3 relay or loopback Community fixture to the Internet.

## Included
- Windows launcher (native WinForms 0.4.0), Win32 ASI overlay, pinned MIT ASI loader and local x64 LAN relay.
- Apple Silicon SwiftUI launcher (0.4.0), ARM64 LAN relay, pinned Liberty Pro Max adapter source and local installation/build tools. The game itself is not included.
- New Windows Tauri 0.5.0 dashboard with original LibertyLink icon, navigation, honest Community status and server selection over the read-only authenticated HTTPS directory bridge. It is an optional UI preview; it does not launch GTA while save-protection parity is incomplete.
- Community account lifecycle and Entry-v1 authentication; TLS transport, fail-closed account/origin switching, reconnect and cancellation; read-only native frame boundaries.
- Server-side development foundations for persistent taxi/cargo jobs, timed checkpoint races and minigames, virtual apartment/garage ownership and receipts. Tested against disposable authoritative fixture evidence; not yet playable in GTA.
- Server-owned actor registry with stable generations, strict freshness/sequence/movement and binding checks, and native evidence disabled by default.
- Windows separate-user read-only preflight and Mac one-use private profile probe; no campaign save copying or automatic cloud changes. These are preparation/probe checks, not proof of actual game isolation.

## Limits
Community registration and gameplay listener remain disabled on the official service. No real GTA IV public Community gameplay, jobs, physical apartments or garages, competitive minigames, synchronized story completion or cross-platform live acceptance is claimed. Tauri macOS bundle is not included; macOS package contains the SwiftUI launcher. No Rockstar executable, game assets or player saves in any download.

Use the included SHA256SUMS.txt to verify downloads. The macOS ZIP is ad-hoc signed, not notarized. Windows portable and installer packages are development builds.
