# Virtual apartments relay adapter — production disabled

The audited `dedicated-server/apartments` package is now paired with a tested
relay-boundary adapter, not an enabled apartment feature. No new packet type,
capability bit, F10 control, native adapter hook, game save, native entity,
teleport or persistence was added. The production relay instantiates
`apartmentRelay` with a nil witness provider and has no command entry point
to enable it. There is deliberately no environment-variable override.

## Why native support is blocked

The pinned Mac port's own `src/bench.cpp` uses actual game native
`GET_INTERIOR_FROM_CHAR` (0x028227F7); `src/ff_shaders.cpp` uses
`IS_INTERIOR_SCENE` (0x01399789) for rendering. These establish local
interior observation, **not** a verified stable cross-platform
building/layout identity. A native handle may be process-specific.
Windows source material references `GET_INTERIOR_FROM_CHAR` and
`GET_INTERIOR_AT_COORDS` in original script-related documentation, but
that neither proves matching handle semantics nor a safe common map.
The regular LLN3 52-byte accepted pose includes identity, sequence,
coordinates/heading and vehicle/owner/seat only, not interior identity.
No source-only assumption about this handle or arbitrary coordinate
comparison should become a valid native witness.

## Meaningful implemented boundary

- `enable` (future trusted host dispatch) requires an actual stable witness
  provider, exact current story host endpoint/epoch, fresh valid local LLN3
  registered peer, inactive story and no other activity. Explicit join
  registers only current verified peers with monotonic relay generation;
  old disconnected identities are not implicitly restored.
- Every observation must bind exactly to current accepted pose's peer ID,
  sequence, server receive timestamp, valid native pose bytes and matching
  registered endpoint. Its identity must be a nonzero verified stable
  allowlisted location/layout or affirmative observed outside. Missing
  observations are not evidence of exit.
- Virtual claim derives descriptor solely from current verified witness
  rather than arbitrary client coordinates/location. Owner needs already
  observed presence. Invite and exact guest acceptance are explicit; only a
  **newer accepted pose** independently indicating the correct location and
  currently observed owner's presence can confirm voluntary guest arrival.
- Revocation/mission transition, loss of host authority or witness, or
  competing mode disables/retires logical access. Verified actual absence
  releases occupancy; absent/unknown witness does not. Prior unresolved
  holds block activation of a replacement epoch. A disconnected peer's
  unresolved occupancy is intentionally retained until verified cleanup or
  session teardown; do not pretend reconnection establishes identity.
- Relay lifecycle sync is wired after peer expiry/host sync, recognized story
  and activity changes, and accepted poses. The zero-value adapter is an
  inert fast return. Future versioned adapter must expose only authorized
  typed snapshots/events, no raw endpoint or local handle values, and
  independently enforce per-command sequence/rate limits. Tests use an
  explicitly injected fake provider, never actual native game state.

## Verification and release gate

Exact-base server vet, full Go race suite and Go relay build passed. Six
boundary regressions test default disable, actual accepted peer/epoch/
observation binding, consent and newer-pose confirmation, verified exit,
mission/host witness revocation, mapping rejection/rejoin. A real UDP
negative test proves an unallocated illustrative magic `LLAPUP00` receives
no reply and does not register a peer, while normal LLN3 still works.
Seven audited apartment-engine race tests also pass.

No native TUs changed; no C++ positive transport or actual live apartment
proof is possible yet. Before enabling, verify exact pinned Mac and Windows
interior native results against a small reviewed common allowlist and real
voluntary normal door/interior entry/exit observations on both, never force
movement. Demonstrate accepted-pose linkage and stale/malformed rejection,
mission/interior cleanup, correct endpoint/epoch authority and real LAN
guest/capacity/exit tests. Only then allocate a coordinated distinct wire
version, implement F10 UI and adapter, verify exact native compilation
and actual two-platform runtime. Do not list virtual apartment state as
playable ownership/visits.
