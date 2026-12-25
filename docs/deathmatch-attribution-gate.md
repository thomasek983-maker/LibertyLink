# Deathmatch: evidence gate (unimplemented)

Deathmatch FFA and team are **not implemented and not advertised as supported**. F3 exposes an explicitly unavailable informational row; selecting it sends no command, changes no score, starts no arena, and does not change trainer permissions. LLM1 v7 capabilities and command allocations are unchanged.

## Why the existing transport cannot validate player kills

- LLN3 carries peer identity and accepted position/heading/vehicle-seat state, not a damage event or attacker identity.
- LLW1 WorldPlayer self records carry a health sample, movement/aim/fire/death flags, a weapon/model observation and generic 32-bit target field. Relay ownership only validates which peer sent its own metadata. A health drop or death could be caused by an NPC, vehicle, world, player themselves, or multiple sources. A generic target field is not an authenticated 64-bit attacker, target generation, hit sequence or story epoch. Two peers can have the same lower 32 bits. Nearby firing and a death are not proof of causal attribution.
- Remote peer avatars are local visual replicas (not synced real players or independently authoritative damageable actors). Both native adapters set player replicas invincible. Windows safe mode intentionally disables remote replica weapon firing/health mutation and collision; full-mode display tasks and Mac aim/fire visuals are not verified hit attribution. Making replicas vulnerable or enabling unsafe replica damage would be a different change and is expressly excluded.
- The separately developed LLS8/LLS9 guest mission NPC hit path is active-story, hostile host actor serial only and explicitly excludes player/peer avatars. It cannot substitute for free-roam PvP victim/attacker proof.

## Required before enabling a real mode

1. A verified native player-victim event on both pinned adapters, with real local player ownership, exact attacker identity mapped to a current peer, target generation, unique hit/death sequence and epoch; prove stale/reused native handles, NPC/environment/suicide and disabled safe mode cannot award a kill.
2. A relay protocol that authenticates endpoint and current accepted player state, validates the same event/epoch/roster and target generation without relying on raw client-supplied scores, rejects duplicates, conflicting attribution, replay and stale actors, and handles disconnect/respawn/mission/arena teardown. A trusted-LAN observation is not cryptographic proof.
3. Actual supported Mac↔Windows end-to-end gameplay validation without weakening safe-mode protections or touching story saves. Then, and only then, expose explicit rules/roster/team selection, bounded scoring and trainer lock.

The current regression fixtures verify the real wire boundary: a player cannot upload another owner's death; two full peer IDs can be indistinguishable as generic 32-bit target; self-reported firing/death is still accepted as non-authoritative visual metadata; unknown mode commands/capabilities are refused. The two-client local UDP fixture exercises real world snapshots and confirms that firing/death observations do not start Deathmatch or manufacture a score in the existing genuine Cops & Robbers mode. This is a fail-closed regression against false scoring, not a playable Deathmatch, not even a simulated kill round.
