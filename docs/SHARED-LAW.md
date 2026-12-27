# Shared wanted level

Off by default. Both players set `LLMP_SYNC_LAW=1`; it also shows the host's
observed level to the guest (`HOST-WANTED-OBSERVATION.md`).

Only the host's police are part of the shared world, so a guest within 150 m of
the host hands its stars over:

1. guest `LLPCUP00` (id, epoch, incident, level 1–6), repeated every 250 ms for at most 3 seconds;
2. relay checks both current endpoints, epoch, order and distance, sends `LLPCDN00` to the host;
3. host raises its own level once to at least that, reads it back, answers `LLPCAK00`;
4. relay rechecks current endpoints, distance, epoch and report freshness, then passes it on as `LLPCRC00` only for the guest's newest open incident and never for fewer stars than reported;
5. only then may the guest clear its own stars, after rechecking current local player/control, scene, menu, fresh unique host pose, distance and current wanted level. The receipt must be within the original 3-second transfer window and accepted less than 1.5 seconds ago; duplicate receipts cannot refresh it. The wire has no trusted source timestamp, so an expired or unverifiable attempt leaves the guest's stars intact.

If any step is missing (old build, option off, mission, menu, interior, too far,
a host set to "never wanted") the guest keeps its own stars and police. An accepted host raise is attempted once; only a later current readback while the host is still eligible may be confirmed. A busy host can accept a fresh retry before the transfer deadline; an expired or uncertain incident is not automatically rotated to raise the host again. Nothing
persistent is set, so there is nothing to restore after a crash.

Wanted natives `0x12AA6D71`, `0x60C80EC9`, `0x705A6ED9`, `0x205622AC` are the ones
the trainers already call on both pinned game versions; every one is looked up
before use. The idea that the host owns the chase follows GrandCoopIV; this
implementation and protocol are LibertyLink's own.

Not solved: replicated officers do not aim at or arrest the guest, guest hits on
them do not reach the host, and the host's level is not copied back to the guest.
None of this has been tried in a running game yet.
