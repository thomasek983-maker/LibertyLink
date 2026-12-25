# LibertyLink 0.4.0 — integration status

## Implemented in this source milestone

- The relay answers a nonce-based LLN3 request on UDP 27890. This is a real request/response handshake, not ICMP ping.
- The launcher separately tests the nonce-bound discovery response on UDP 27891 and checks that it advertises the selected game port and LLN3 discovery format.
- PLAY is gated on the platform's supported game/mod build and both UDP handshakes. A failed check prevents the game from being launched and displays the failing port plus repair guidance.
- After launch, the native adapters wait for a stable playable player for 120 game frames before joining. The player does not need to press F10 or F11 to start the session. F10 remains the multiplayer menu; F11 remains a manual Windows join shortcut.
- Host LAN interface lists no longer offer loopback or link-local addresses. The launcher requires a selected non-loopback interface and verifies the local server with the same two UDP handshakes.
- The Mac patch keeps Liberty Pro Max's existing trainer frame running during native crossplay. F4 remains the upstream trainer menu shortcut.
- Added the LLW1 world-entity overlay codec to the relay and both native adapters: bounded entity records, stable session IDs, owner validation, spawn/update/despawn lifecycle, 220 m interest filtering and three-second stale-entity expiry.
- Player metadata is now sent separately from the LLN3 pose: each remote avatar uses the sender's actual GTA IV ped model, movement/aim/shoot/ragdoll flags, current weapon and health. Remote peds are no longer hard-coded to one civilian model or frozen in place; movement uses GTA IV tasks on the original game thread.
- The multiplayer menu now has a native-HUD animated panel and uses F10 on both platforms. F4 remains dedicated to the trainer (Windows trainer is being ported separately; macOS keeps the original Liberty Pro Max trainer). The active multiplayer session requests the original radar to remain visible, creates friendly radar blips for remote player peds, and draws projected `PLAYER xxxx` overhead labels. The label uses the peer-ID suffix because LLN3 has no display-name field. Blip removal is tied to remote-avatar cleanup.
- These player-HUD and menu changes have source-level compile/test coverage only; they are not yet verified in a live GTA IV session.

## Build and verification scope

The repository CI can compile the server, run synthetic UDP handshake/relay tests, compile the patched Windows integration, and compile the Mac adapter against the pinned Liberty Pro Max/x86recomp source. These are source/build checks only.

**No real macOS Liberty Pro Max ↔ Windows Steam GTA IV gameplay session has been run by this change.** The current environment does not contain either user's installed game. The two-player cross-platform test must still be performed on the actual machines before calling automatic join or player replication gameplay-verified.

## Known limitations — not implemented by this milestone

- The LLN3/LLW1 relay is still a trusted-LAN session coordinator, not an authenticated public server. Do not expose it directly to the internet.
- **The original GTA IV Liberty City remains the only game world.** This milestone adds an overlay protocol; it does not create, copy, reset or stream a separate map. It adds no area-clearing or ambient-population suppression calls, and does not modify story saves.
- A first ambient-pedestrian path is now wired on both adapters: bounded nearby sampling of random (non-mission) peds, stable local-handle IDs, duplicate-candidate filtering, three-scan despawn, owner-side state publication, nearby ambient-ped adoption or native ped creation, task-driven movement and health/weapon updates. This is source-level implementation only and has not been validated in live gameplay.
- Ambient traffic/vehicle capture and application, driver/seat links, police, wanted stars, weather, time, explosions, damage and mission-specific entities are not synchronized by this milestone.
- Player-model and basic task-driven movement metadata are now replicated, but full animation state (melee/reload/ragdoll), clothing components, weapon effects, ambient NPCs/pedestrians, traffic, vehicle physics ownership, damage, police/wanted level, weather/time and persistent world entities are not complete.
- The original game continues to use each player's own story save; no save files are copied or overwritten. The full GTA IV campaign is not synchronized. Mission starts/objectives/checkpoints/cutscenes/failures/restarts and shared campaign-save persistence are not implemented. Existing single-player saves are not modified by the relay. LLS1 shares only the host’s script-thread mission-active flag. The relay versions host expiration, and clients discard older epochs and start a fresh transport after an acknowledgment timeout. The legacy uplink carries no sample order. If a relay restart is shorter than the acknowledgment timeout, explicitly leave and rejoin to reset the client epoch. The flag does not identify a mission or distinguish completion, failure or cancellation. LLS2 remains a shared map waypoint.
- The existing Mac trainer is retained, but a unified host-permission-aware trainer across both platforms is not complete. Windows trainer integration and mission-safe permission controls remain open.
- Mac diagnostic upload is optional and off by default. When enabled, LibertyLink obtains a short-lived GitHub CLI token from the user's existing `gh auth token` session, verifies through the API that the destination repository is private, then creates a diagnostic issue. The payload contains only platform/build/protocol, per-port pass/fail/latency and redacted error guidance. IP addresses, file paths, usernames, credentials, game files and saves are excluded; the token is not stored. If `gh` is missing, unauthenticated or the repository is not private, upload is skipped.
- Full Czech/English localization of the launcher, in-game menus, diagnostics and trainer is not complete.
- Global internet matchmaking and NAT traversal/relay service are not connected. LAN or a private virtual LAN is required; no port forwarding is configured by this milestone.

## Release policy

This is a development build, not a 1.0 release. A successful CI run or one successful network handshake does not prove a mission, full campaign, or cross-platform gameplay works. Publish platform installers only as development artifacts until real two-machine gameplay and mission coverage are recorded.
