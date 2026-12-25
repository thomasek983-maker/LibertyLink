# LibertyLink 0.4.0 — integration status

## Implemented in this source milestone

- The relay answers a nonce-based LLN3 request on UDP 27890. This is a real request/response handshake, not ICMP ping.
- The launcher separately tests the nonce-bound discovery response on UDP 27891 and checks that it advertises the selected game port and LLN3 discovery format.
- PLAY is gated on the platform's supported game/mod build and both UDP handshakes. A failed check prevents the game from being launched and displays the failing port plus repair guidance.
- After launch, the native adapters wait for a stable playable player for 120 game frames before joining. The player does not need to press F10 or F11 to start the session. F10 remains the multiplayer menu; F11 remains a manual Windows join shortcut.
- Host LAN interface lists no longer offer loopback or link-local addresses. The launcher requires a selected non-loopback interface and verifies the local server with the same two UDP handshakes.
- The Mac patch keeps Liberty Pro Max's existing trainer frame running during native crossplay. F4 remains the upstream trainer menu shortcut.

## Build and verification scope

The repository CI can compile the server, run synthetic UDP handshake/relay tests, compile the patched Windows integration, and compile the Mac adapter against the pinned Liberty Pro Max/x86recomp source. These are source/build checks only.

**No real macOS Liberty Pro Max ↔ Windows Steam GTA IV gameplay session has been run by this change.** The current environment does not contain either user's installed game. The two-player cross-platform test must still be performed on the actual machines before calling automatic join or player replication gameplay-verified.

## Known limitations — not implemented by this milestone

- The LLN3 relay is a trusted-LAN pose relay, not an authoritative world server or an authenticated public server. Do not expose it directly to the internet.
- Full locomotion/aim/fire/melee/ragdoll animation replication, arbitrary player skins, vehicle physics ownership, damage, weapons, health, NPCs, pedestrians, traffic, police/wanted level, weather/time and persistent world entities are not complete.
- The full GTA IV campaign is not synchronized. Mission starts/objectives/checkpoints/cutscenes/failures/restarts and shared campaign-save persistence are not implemented. Existing single-player saves are not modified by the relay.
- The existing Mac trainer is retained, but a unified host-permission-aware trainer across both platforms is not complete. Windows trainer integration and mission-safe permission controls remain open.
- Mac diagnostic upload is optional and off by default. When enabled, LibertyLink obtains a short-lived GitHub CLI token from the user's existing `gh auth token` session, verifies through the API that the destination repository is private, then creates a diagnostic issue. The payload contains only platform/build/protocol, per-port pass/fail/latency and redacted error guidance. IP addresses, file paths, usernames, credentials, game files and saves are excluded; the token is not stored. If `gh` is missing, unauthenticated or the repository is not private, upload is skipped.
- Full Czech/English localization of the launcher, in-game menus, diagnostics and trainer is not complete.
- Global internet matchmaking and NAT traversal/relay service are not connected. LAN or a private virtual LAN is required; no port forwarding is configured by this milestone.

## Release policy

This is a development build, not a 1.0 release. A successful CI run or one successful network handshake does not prove a mission, full campaign, or cross-platform gameplay works. Publish platform installers only as development artifacts until real two-machine gameplay and mission coverage are recorded.
