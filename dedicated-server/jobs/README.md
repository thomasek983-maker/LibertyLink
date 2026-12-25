# LibertyLink LAN jobs (protocol-neutral server prototype)

Original Go state machine and tests contributed by Muse; independently reviewed
and hardened for LibertyLink integration. Taxi and cargo share a two-checkpoint
route (pickup, then destination) and differ in accepted vehicle classification
and temporary point multiplier. No game API, packet assignments, socket,
persistence, NPC/passenger spawn, actual cargo, economy, or save mutation.
This package is **not wired to LLM1 or playable in-game yet**.

## Adapter contract (required before use)

Create a fresh `Engine` per authenticated session epoch. It starts disabled.
The relay owns host authority, mission state, membership, accepted positions,
clock, and controls mutually exclusive game modes. The adapter MUST:

1. Verify the gameplay packet's session generation, registered player,
   source endpoint and freshness using existing accepted native peer state.
   Never trust a client-supplied Actor, endpoint, vehicle ID/class, timestamp,
   mode/mission state or host flag in a job command.
2. Register/rebind via trusted relay lifecycle events. IDs and endpoint
   pairs must be unique among connected peers. Registration of up to four
   IDs is bounded over the lifetime of the session (reconnect with the same
   verified identity retains its temporary points). Always reject stale
   session/epoch packets before calling the package.
3. Enable via `SetModeActive(true, serverNow)` only when the authenticated
   host explicitly chooses work mode, all participants are in the negotiated
   compatible session and the relay verifies free roam and no incompatible
   activity. Disable **before** any mission, interior/mode transition, host
   change, or teardown. Host migration/disconnection also cancels all offers
   and aborts active jobs; a new host must opt in again. There is no autojoin.
4. Only use an accepted current owning driver (seat 0) pose with nonzero
   vehicle identity. Classify that vehicle with verified model/category
   data from the native/gameplay state (Taxi or Cargo), not from the job
   selection. If unavailable, suppress participation. Each job is bound to
   the same verified vehicle ID and category. Use the existing accepted pose
   sequence and server receive timestamp, never a repeated command's arrival
   to refresh an old pose. On stale/expired peer pose, vehicle loss/change,
   dismount, identity reset or unsupported/interior state, call
   `InvalidateDriver` immediately. Never turn a replica into a driver.
5. A host may `CreateJob` or `CancelJob`. A driver must explicitly
   `AcceptJob` (with accepted driver pose) for their assigned/open offer;
   one active job per driver. Feed only the actual fresh accepted pose stream
   via `ReportPosition`; `CompleteJob` requires the exact latest accepted
   driver sample, still at the destination and not stale/future. Explicit
   abort is available. Use trusted adapter time for `Tick` and all calls,
   dispatch lifecycle events even when another simultaneous operation errors.
6. Only expose events, HUD state and score to verified session participants.
   All score is ephemeral. Do not write, alter or spawn game data. Add a
   bounded, rate-limited versioned adapter with authoritative recipient checks,
   tested real network/launcher/native UI and game lifecycle before enabling.

The existing LLM1 pose reader already checks the accepted nonzero car ID,
player ownership and driver seat. Vehicle category/continuity, epoch/mode
bridging, state replication and menu/launcher integration still need actual
native/server implementation and real integration testing. No packet or
capability IDs allocated here.

## State and validation

- Terminal states are immutable. Repeated create with identical ID/request,
  exact pose retry, completion, abort and cancellation do not duplicate score
  or events. IDs aren't recycled in a session. A job history cap (256 default,
  1024 hard maximum) rejects new IDs when full rather than risking replay.
- Assigned jobs and role checks are explicit; only a verified connected host
  can create/cancel. Endpoint mismatch, duplicate endpoint or disconnected
  actor is rejected. Mode loss or host migration retires jobs in ID order.
- Route points finite and within 10,000m per axis; routes do not overlap
  checkpoint radii. Default 8m radius, 50–6000m route, 30s–30m budget;
  offer expires after 60s. Position is current within 2s, mild configured
  clock skew <= 500ms; completion cannot use future state. Sequence uses
  serial uint32 arithmetic; timestamps strictly advance, exact retry does
  not refresh position. Relative speed limited to 90m/s and a replenishing
  maximum 15m movement-slack budget, not 15m additional per packet.
  No claim of anti-cheat: trusted adapter must verify driver role, pose
  freshness, vehicle model and session, invalidate on pose loss, and refuse
  client-provided proof; plausible movement alone cannot prove game truth.
- Driver must enter pickup before destination, then explicitly complete;
  leaving destination radius demotes state to outbound. Timeout, disconnect,
  abort, mode end, host migration and invalidated driver supply no points.
  Retired IDs can't resume after re-enabling.
- Temporary points default: base 100, 0.5/m straight-line route distance,
  bonus max 200 scaled by remaining budget, taxi x1 and cargo x1.25. A
  1000m job finished in 30s from 300s earns 780/975 points. Config rejects
  non-finite/out-of-bounds inputs and caps raw/final points at one million
  per job, including for 32-bit integer safety.

## Verification

Go 1.23.12, standard library only: `go vet ./...`, `go test -race -count=1
-v ./...` passed 24 tests including taxi/cargo scores, role and spoof
rejection, driver disconnect/migration, expiry, retry/idempotency and
concurrent use; audit tests add mode gate/mission exit, exact vehicle
sample, bounded capacity/config and cumulative movement-slack rejection.
No game launch, save access, real gameplay, or network transport validation
is implied. Future adapter must verify real two-platform gameplay before
feature acceptance.
