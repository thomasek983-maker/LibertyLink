# Hurting the host's people

Off by default (`LLMP_SYNC_WORLD_DAMAGE=1` on both sides; the relay announces
`LLV2CAPS` bit 1). Free roam, pedestrians on foot, guest on foot within 60 m.

With it the guest's copies of the host's people stop being untouchable. A copy
has 1000 health that only measures: what the guest's own shot took is reported
(`LLWHUP00`, at most 200), the copy is restored, and the host's game hurts the
real person with `DAMAGE_CHAR` only at a successful current host cut, after verifying the exact settled pool identity, target model and current pose, living on-foot participant, and current local scene and host authority. The answer (`LLWHAK00` → `LLWHRC00`) reports a lower health readback or a confirmed death on the same pool member; an uncertain result is not success. Death, flight and everything after it are the host's and
arrive as its world.

A guest repeats a report for up to 1.5 s. The relay permits unconfirmed forwarding only with current exact LLW2 membership and fresh on-foot pose/body in range; it caches the first matching host result for the original bounded 2 s lifetime. Retries of that exact result do not forward another game effect. The host processes reports at its next successful cut; a failed cut produces no result, and an uncertain effect is not retried blindly. These are protocol and extracted-callback guarantees, not proof of actual game physics. Falls, traffic and other people's shots are not reported.

Not covered: people in cars, vehicle damage, explosions and fire, wounds shown on
the copy, host NPCs shooting the guest. Damage natives and the 1000-health method
are those of the existing mission combat; none of this was tried in a running
game yet, in particular whether shots register on a copy that is being moved.
