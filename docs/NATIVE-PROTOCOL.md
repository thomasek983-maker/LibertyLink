# LibertyLink native protocol

LibertyLink uses two cooperating UDP payloads on the selected game port. They are an overlay on the **original GTA IV Liberty City running in each game process**. There is no second map, world copy, or standalone multiplayer simulation.

## LLN3 — player pose

LLN3 uses 52-byte position/vehicle-seat snapshots. Bytes 36–39 are the canonical vehicle model, 40–47 are the driver/owner peer ID, and 48–51 are the seat (0 driver, 1–8 passenger, zero model on foot). All fields are big-endian. The server validates driver identity and passenger seat claims and echoes accepted player pose state.

## LLW1 — original-world entity overlay

LLW1 carries bounded entity records alongside LLN3. It does not replace GTA IV's ambient population, physics, traffic or story systems.

- Client datagram magic: `LLW1ENT0`; relay snapshot magic: `LLW1SNAP`.
- Header: 28 bytes — magic (8), target/peer ID (8), sequence (4), record count (2), chunk index (2), chunk count (2), reserved (2).
- Record: 64 bytes — stable session entity ID (8), owner peer ID (8), kind (1), lifecycle operation (1), flags (2), model hash (4), position/heading (16), velocity (12), health (2), state flags (2), animation/weapon value (4), related entity value (4).
- At most 14 records per UDP datagram. Larger batches are chunked.
- The relay accepts spawn/update/despawn only from the entity's registered owner. Player records must use the peer ID as both entity ID and owner ID.
- The relay distributes nearby records within a 220 m interest radius, keeps stale state for up to three seconds, and expires disconnected owners' entities.
- IDs are stable for the lifetime of a connected peer session; reconnecting creates a new peer identity.

### Current integration boundary

The LLW1 codec, ownership checks, lifecycle validation and interest-filtered snapshots are implemented and covered by source-level tests. The native adapters publish local player model/movement metadata and consume remote player metadata. A first nearby ambient-ped path now scans non-mission random peds, assigns stable IDs, publishes state, adopts matching local ambient peds or creates normal GTA peds, and applies task/health/weapon updates. This path is not yet gameplay-verified. Ambient traffic/vehicle enumeration, vehicle physics and seat/driver links remain work in progress. Vehicle ownership/physics, occupant links, police, wanted level, weather/time, explosions, mission entities and full animation replication are not claimed as working.

All GTA native calls must execute on the original game/script thread. Socket packet parsing and relay validation do not call game natives. Original game saves remain local and are not changed by LLW1.

Gameplay must be verified in an actual Windows Steam ↔ native Apple Silicon session. A successful codec test or CI build is not gameplay verification.
