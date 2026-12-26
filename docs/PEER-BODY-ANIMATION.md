# Peer body animation recovery (private source regression)

The LAN visual must not fight the actual engine's ragdoll/get-up or seat transitions.
Normal new, observed on-foot replicas retain the existing immediate locomotion path.
An unknown or downed local visual state suspends native on-foot tasks, clear-task,
position/heading corrections, health and weapon mutations until standing is
observed over 400 ms with no sample gap over 200 ms. A fresh ragdoll, missing
native, identity loss, actual seat occupancy or new pause restarts recovery.
The observed owner LLN3/LLW1 state must still be fresh, spatially matched and
belong to the same peer for task motion, aim and weapon/health observations.
Stale metadata can at most permit the pre-existing transform fallback from a
fresh LLN3 pose, and only on a recovered, actually on-foot visual.

The common cadence resets on suspension, so the first freshly confirmed
walk/run/sprint resumes promptly. No new movement compensation or vehicle
seat transition is introduced. Windows safe mode remains transform-only;
its on-foot transform also waits for recovery and respects a fresh inactive
owner. Its unsupported-car fallback remains available as before, after recovery.

The existing optional weapon appearance mirror reads the actual current weapon
before its one attempt for a changed owner advertisement. Missing native,
unwritten sentinel output or changed identity cannot authorize that attempt;
the getter is reread afterward. Only current, matching actual weapon
readback permits existing aim/shoot visual callbacks. This is not a claim that
every native visual task succeeded or that the original game has no side effects.

Native basis: pinned Windows `src/game/natives.h` already defines
`IsPedRagdoll` (0x3E251ADE), `IsCharGettingUp` (0x4A906237),
`IsCharDead` (0x6A6B4F18), on-foot/seat predicates, weapon observation,
`TaskGoStraightToCoord` (0x19591255) and `TaskAimGunAtCoord` (0x0AA202B0).
Its pinned puppet driver explicitly pauses movement tasks during actual ragdoll.
The Mac adapter uses checked existing registry calls, including the actual
ragdoll/dead/seat predicates; the getting-up getter is only used if available.
There is no forced ragdoll switch, forced recovery, new animation hash or
player/vehicle warp in this change. Forced mirroring of the remote owner's actual
ragdoll and exact animation playback remain unverified and are not implemented
by this correction.

`tests/peer_body_animation_frame_fixture.py` extracts and runs the actual
macOS and Windows frame branches with deterministic synthetic native readbacks.
It checks normal spawn, walk/run/sprint/aim dispatch, stale and wrong-peer
metadata, unknown native/weapon observations, unsuccessful equip, inactive
owner, death, occupied vehicle, renewed/paused standing observation, and
recovery from the actual body transition. The existing peer appearance and
replica retirement fixtures must still pass. No GTA installation, user save,
runner, live network, or game process is used by this fixture.
