# Changelog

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
