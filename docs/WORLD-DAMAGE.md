# Hurting the host's people

Off by default (`LLMP_SYNC_WORLD_DAMAGE=1` on both sides; the relay announces
`LLV2CAPS` bit 1). Free roam, pedestrians on foot, guest on foot within 60 m.

With it the guest's copies of the host's people stop being untouchable. A copy
has 1000 health that only measures: what the guest's own shot took is reported
(`LLWHUP00`, at most 200), the copy is restored, and the host's game hurts the
real person once with `DAMAGE_CHAR`, after proving the same pool member, model
and distance. The answer (`LLWHAK00` → `LLWHRC00`) says whether that person's
health really fell. Death, flight and everything after it are the host's and
arrive as its world.

A report is repeated for 1.5 s and then dropped; it is applied at most once and
never late. Falls, traffic and other people's shots are not reported.

Not covered: people in cars, vehicle damage, explosions and fire, wounds shown on
the copy, host NPCs shooting the guest. Damage natives and the 1000-health method
are those of the existing mission combat; none of this was tried in a running
game yet, in particular whether shots register on a copy that is being moved.
