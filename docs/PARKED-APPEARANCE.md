# Optional host-authoritative parked vehicle appearance

This extends existing opt-in host-only LAN parked ambient visuals. It does
not change moving traffic (flag 2), player-driven vehicles, story actors,
Community, vehicle damage or saved ownership.

## Compatibility and proof

LLW1SNAP keeps its existing 28-byte header and 64-byte records. The previously
unused big-endian header word at bytes 26–27 is set to exact value 1 by the
new relay, not copied from the upload. Existing clients ignore that word
and the parked fields below. A new client requires a complete accepted
snapshot batch with every chunk reporting exact capability 1. Unknown or
inconsistent capability strips any optional appearance and ordinary parked
pose remains as before. Relay support expires after 600 ms. Old relays emit
zero, so a new client does not send/apply optional appearance with them.

Only WorldVehicle records with Flags=0, supported civilian model, spawn/
update and Health=0 use the optional extension:

- State 0x4c50 = host source; 0x4c51 = verified relay snapshot, never valid
  as a client upload.
- Animation high 16 bits 0x5041; bytes 2 and 3 primary/secondary palette
  indices 0..133.
- Target high 16 bits 0x4452; byte 2 observation age rounded **up** to four-ms
  units (0..150); byte 3 native dirt rounded to tenths (0..150).

Source age is computed from last actual host scan readback, not last packet
send. Relay adds residence time, rounds upward and strips the extension at
600 ms. Receiver additionally checks elapsed time since accepted snapshot.
Malformed optional fields, forged relay stamp, stale or despawned sample are
stripped without discarding ordinary parked position. Existing host-only
WorldVehicle authority and scene teardown are unchanged. This is bounded
trusted-LAN observation freshness, not cryptographic authentication or proof
of unobservable in-flight network delay.

## Native effect

The host reads only an actually empty nonlocal, nonreplica supported parked
vehicle, rechecking live model/seat observation and exclusion after reading.
The same previously verified trainer ABI is used for paint
(GET_CAR_COLOURS 0x6CAC3D62, CHANGE_CAR_COLOUR 0x06441EAF) and dirt
(GET_VEHICLE_DIRT_LEVEL 0x571152F5, SET_VEHICLE_DIRT_LEVEL 0x02A57428).
All getters/setters must be available; out-readback sentinels detect failed
or unwritten results. No game-side mutation of the host vehicle.

A guest accepts a nonzero CreateCar result only if this is a unique newly
allocated visual, not a local, peer, mission or existing parked handle, with
actual exact model, completely observed empty supported seat capacity and
position matching the requested spawn. Uncertain nonzero allocations are
abandoned, not repeatedly spawned or deleted. Subsequent visual updates
require the same owned handle/model and readback close to the last verified
position; lost continuity is permanently abandoned for appearance. Unknown
occupancy/native state or other ownership suppresses updates. Ordinary
existing restore of a verified owned visual when it becomes occupied is
kept, but no paint/dirt/native appearance changes target an occupied or
human-owned vehicle.

The optional appearance follower uses one bounded attempt per changed fresh
sample, no writes while state is unobserved, rechecks actual readback and
ownership before each setter, and confirms only matching post-readback.
Failed effects are not repeatedly retried by duplicate snapshots. Pure and
extracted fixtures validate the guard and dispatch, not actual GTA playback
or same-number/same-model/same-position native allocation ABA that cannot
be observed through the supported APIs.

## Test evidence

- `parked_appearance_test.cpp`: tagged encoding, source age, complete
  capability batch, old/unknown relay, malformed, moving isolation, one-shot
  visual readback and lost ownership.
- `parked_appearance_frame_fixture.py`: actual Mac/Windows host and guest
  frame source slices with deterministic native readbacks; genuine allocation
  guard, old capability, exact paint/dirt calls, unknown/failed getter/setter,
  human/other alias, stale data and recycled position.
- `parked_appearance_test.go`: actual relay source validation, optional
  stamp/age, legacy pose, moving independence, authority and mission cleanup.
- `relay_parked_appearance_integration.cpp`: actual C++ clients against
  rebuilt implementation and unchanged legacy relay on isolated ephemeral
  loopback with discovery disabled; supported appearance/stale/no-capability
  cases and normal pose/mission teardown.

No engine damage, live visual proof, GTA install/game assets, user save,
VM, runner or release is included in this source-only correction.
