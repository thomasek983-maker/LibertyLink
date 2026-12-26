# LLW1 body lifetime and bounded private-world relay

This is a wire-compatible relay correction on d346, not a native renderer,
GTA IV AI synchronization, or a new default. LLN3 player pose/ACK traffic
and LLW1 body metadata are independent. Both shipped adapters require a live
WorldPlayer model/appearance observation to allocate the local peer avatar;
an LLN3 ACK alone cannot prove visible peers.

## Reproduced defect and correction

LLW1 body metadata and peer transport previously shared the generic
three-second entity retirement path. With the same LLN3 peer still registered,
a gap in body samples generated a terminal WorldPlayer tombstone. The relay
then refused a fresh WorldSpawn/WorldUpdate for that stable player ID for the
tombstone TTL. The d346 clients also refuse revival of a cached tombstone
until their own record expires. This is a distinct, reproducible visibility
outage, not proof that it caused the reported first connection failure.

The relay now retains a dormant **internal** body registry slot when only the
body sample expires and its exact LLN3 player is still registered. It does
not publish or refresh the dormant sample. A newer accepted same-owner
body Spawn/Update restores the sample without an identity tombstone or
invented metadata. A real owner timeout/removal or explicit owner despawn
still retires the identity with the existing terminal tombstone; stale LLW1
frames from an unregistered endpoint cannot resurrect it. The LLW1 wire
record layout, chunk sequencing, stale-motion/seat rules and authority checks
are unchanged. The client can retain a previous stale body for its existing
receipt TTL; no fresh appearance/seat/combat witness comes from dormancy.

Expiry/tombstone deletion and registered peer removal now mark the existing
coalesced snapshot clock dirty even when no additional pose/world packets
arrive. An owner removal preserves the last registered replica position
instead of trusting a zeroed or unrelated removal position, so clients near
the previous replica can actually receive its tombstone. This is only a
record operation; the relay cannot delete GTA objects. Ambient and object
admission cannot consume the final four global body slots or the owner's last
body slot; existing capacity remains bounded, no active records are evicted,
and non-player records cannot claim a currently registered player's body ID.
This reserve addresses ambient churn, not arbitrary unbounded retired-body
churn before tombstone expiry.

## Ambient-world architecture boundary

d346's observed host authority is restricted to an acknowledged endpoint on
the actual relay's bound private IPv4; guests do not become host merely by
sending LLW1 metadata. Flagged pedestrians and parked/moving vehicle visuals
are free-roam host-only and are tombstoned when host authority is lost or the
story becomes active; the older unflagged pedestrian protocol retains legacy
behavior. No broad ambient deletion, host election, gameplay port or wire
format change is introduced here. A fresh host epoch should also cause the
native publisher to retire prior local ambient serials; otherwise missed
authority transitions can temporarily reuse a retired ID.

Three external design references were reviewed for architecture only, not code:

- [DanOSG/iv-coop architecture](https://github.com/DanOSG/iv-coop/blob/main/docs/ARCHITECTURE.md)
  describes bounded shared nearby overlap, ownership migration and hysteresis
  rather than copying every local NPC across the city.
- [GrandCoopIV](https://github.com/BreadChaser/GrandCoopIV) (MIT) uses a single
  story host and a partner clean-world strategy on a different GTA build.
- [crmntt GTA IV co-op development](https://github.com/crmntt/gta-iv-coop/blob/main/docs/DEVELOPMENT.md)
  documents a bounded local overlap/ownership strategy and separate mission
  entities. Its deletion/engine implementation is not imported.

In the d346 distributed launcher, ambient pedestrian, ambient vehicle,
moving-traffic and environment synchronization are intentionally off unless
explicitly opted in (Windows needs its separate experimental full replica
mode, and moving-traffic display has another experimental guest flag).
Even these visuals do not establish deterministic NPC/traffic AI, driver
ownership, collisions, or removal of local ambient duplicates. The server
cannot make two independent engines share their ambient world merely by
claiming a host or turning up replica caps. Real native capture/ownership,
bounded overlap, scene safety and two legitimate game installations must
be verified before changing defaults.

## Regression evidence

The new actual loopback UDP tests fail on d346 before the correction (live
metadata expiry produces a terminal tombstone; quiet expiry never schedules
a recipient snapshot) and pass with the correction. Additional deterministic
tests exercise resumed same-owner update, true peer removal, no wire-field
change, protected player slots and previous-location removal. Existing
host-only ambient and mission cleanup tests remain applicable. Run
`go test ./...` and targeted `go test -race` in this directory. No GTA IV,
game asset, save, public-port deployment, or native gameplay assertion is
involved.
