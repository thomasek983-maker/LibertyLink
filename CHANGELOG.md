# Changelog

## 0.4.0 RC5 — tested native relay milestones (prerelease)

- Refined remote motion with bounded planar prediction and task cadence; Windows player-tasks mode isolates locomotion from weapon/health/fire calls. Safe mode remains the default.
- Superseded the earlier multi-peer ambient-ped adoption path: optional host-authoritative free-roam visual pedestrians only, no takeover of existing local NPCs; bounded lifetime, noncolliding replicas, automatic cleanup.
- Added optional Mac-host LLS6 GPS route hints for audited early Roman scripts; Windows receives cosmetic markers. No mission script execution, progression, save transfer or outcome synchronization.
- The Mac route hook requires a fresh local engine build. Both native translation units, Go race tests and real C++↔Go UDP fixtures passed locally; only an isolated Mac gameplay smoke test of the movement/pedestrian branch has been performed. Cross-platform mission gameplay remains unverified.
- Added CI coverage for the native pedestrian and route integration fixtures, building both current-platform artifacts.


## 0.4.0 — original-world sync foundation

- Kept the original GTA IV Liberty City instance and ambient/mission systems; no second map or story-save changes.
- Added LLW1 world-entity packet encoding, ownership validation, lifecycle records, chunked snapshots, interest filtering and stale-entity expiry to the relay.
- Added LLW1 encode/decode and lifecycle tests.
- Added player metadata replication: actual remote ped model, velocity-derived movement, aim/shoot/ragdoll flags, weapon and health.
- Remote player peds now use the sender's model and GTA IV movement/aim/fire tasks instead of a hard-coded frozen civilian ped.
- Added a first bounded ambient-ped path: sample non-mission peds near each player, assign stable local IDs, publish lifecycle/state, adopt a nearby matching ambient ped or create a normal GTA ped, and apply movement/health/weapon updates on the game thread.
- Ambient vehicle/traffic capture and apply, shared vehicle physics, police/wanted, weather/time and mission entity synchronization remain incomplete and are not gameplay-verified.

## 0.4.0 — automatic preflight and story-world join

- Added nonce-based LLN3 round-trip diagnostics for UDP 27890 and discovery verification for UDP 27891.
- PLAY now checks the supported game/mod build and both UDP paths before launching.
- The Windows and macOS launchers report latency, protocol mismatch, likely causes and repair suggestions.
- Added automatic native join after 120 stable playable-world frames; F10 is no longer required to arm multiplayer.
- Host LAN interface selection excludes loopback and link-local addresses and the launcher verifies the local relay after starting it.
- Preserved the native Liberty Pro Max trainer frame during multiplayer; F4 remains the trainer shortcut.
- Added protocol/version manifests to development packages.
- Added opt-in Mac diagnostic issue uploads, with a private-repository check, redaction and no token persistence.

### Not yet verified

- No actual Apple Silicon macOS ↔ Windows Steam game session has been tested by this release.
- Full story campaign, NPC/world-state replication, all animations, persistent shared saves and a unified trainer are not complete.
