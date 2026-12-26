# Community authoritative peer/actor registry

**Status:** registry package wired into the loopback transport, server-side lifecycle and validation only.
The LCT1 transport now imports this package; the package does not itself open a listener or change LAN/story gameplay, game/save files, CI or public services. Its accepted positions are bounded, **untrusted observations**, not
proof of actual game state. No activity reward is enabled.

## Admission and server identity

One registry per official issuer (`actorregistry.New(Config{Verifier: check, PassiveVerifier: inspect})`),
capacity 1–4, default 4. The trusted relay adapter must decode the full strict
Entry v1 grant (reject duplicate/missing/extra JSON fields) before constructing
`Grant`. `Verifier` must check the actual issuer with the specified deadline,
returning the exact full current grant. Every privilege must be false, and
server/context/mode/version, account/profile IDs, canonical binding, logical
saveKey and lease must match. A client never supplies these values. No role
may inherit LAN host, admin, operator, trainer or campaign rights.

- `Admit(ctx,freshlyRedeemedGrant)` uses a newly redeemed issuer challenge on
  that socket. No cached grant, duplicate active account/profile or previously
  used binding. The same account/profile pairing is fixed for this process.
- `Replace(ctx,oldHandle,newlyRedeemedRGrant)` requires the explicit newly
  redeemed Entry R grant with the same account/profile and a different binding.
  The old actor and observation are immediately retired. If already retired,
  use only a newly redeemed grant after successful explicit reconnect; no
  cached/uncertain old binding or automatic J/LAN fallback. If admission fails
  after redemption, close the unused issuer binding or await bounded expiry.
- `Handle` is a private server-owned exact-pointer capability; never derive
  it from a client message, replica ID or slot. `Handle.Peer()` is the only
  public identity: 128-bit random boot epoch and nonzero monotonically
  increasing 64-bit generation. Compare both. Every replacement gets a new
  replica identity even if a transport reuses its array slot.
- Process-local SHA-256 used-binding history defaults to 4096; bounded and
  never forgotten/recycled while running. At cap fail closed; coordinate
  issuer restart and fresh ticket redemption, never restore admits from disk.
- `BoundActor` returns the currently verified **internal** Entry/domain scope
  for the binding; never serialize it, a handle or grant to a game client.
- `Disconnect` and trusted `Revoke` retire exact handles; `DrainRetired`
  supplies their public refs for exact socket closure and replica removal.
  Transport must close deliberate departures at the issuer; transient
  reconnect always rotates binding. Stale handles cannot cancel replacements.

`Sweep(ctx)` periodically rechecks live grants even without activity. Verifier
runs outside the registry mutex (unrelated actors not blocked); exact actor
incarnation and prior local lease are rechecked after verification. Local
90s lease measured from verification attempt start, no resurrection of expired
incarnation. Verify timeout default 1s, max 5s; callback must obey context.
Snapshot/observation/domain binding independently verify. `Config.PassiveVerifier` is required and must be non-renewing. Only admission, explicit replacement and the actor’s own observation use the renewing verifier; snapshots, idle sweeps and scope/evidence queries never extend another actor’s lease. Revocation is seen
on next successful check or trusted revoke notification; actual transport
latency is measured only in the disposable TLS fixture, not a deployment. Clock rollback latches the registry fail-closed.

## Observations: visual replication only

`Observe(ctx,handle,RawObservation{Sequence,Position})` accepts no identity,
client timestamp, vehicle/role, model, privilege or reward data. Server stamps
receipt before verifier latency; the transport passes its own trusted receipt time through ObserveAt before room-lock waiting. Never accept a client timestamp or re-stamp queued frames.
Sequence starts at 1 per generation, must be contiguous, cannot wrap. Position
finite ±100000m/axis; sample interval ≥100ms, gap >2s or impossible movement
retires actor and requires explicit reconnect. Cumulative movement allowance:
90m/s plus bounded replenishing 15m slack, never reset per packet. Invalid
coordinates retire actor. Transport must independently rate-limit packets and
close malformed requests. Plausible movement is not anti-cheat evidence.

`Snapshot(ctx,recipientHandle)` returns sorted fresh ≤2s reverified observations
of other actors, never account/profile/binding/saveKey/permissions. Retire a
replica by exact boot epoch+generation; never infer identity from array order.

## Native activity evidence gate (default OFF)

Both explicit `EnableNativeEvidence` and independently proven `NativeVerifier`
provider are required; neither is configured in the existing transport. Do not
provide a verifier echoing client claims or assigning fabricated model/vehicle
identity. Windows/macOS game runs, actual scene, ownership/seat and profile
isolation must be proven first. Current LCT1 P/S cannot satisfy the contract.

`Evidence(ctx,handle,sequence)` requests proof only for the exact latest fresh
accepted observation. One proof attempt consumed per sequence (also on
failure). Trusted provider must independently verify matching peer epoch+gen,
sequence, position, receipt time and actual safe Community free roam plus:
- Runner: actual on-foot, no vehicle ID/kind.
- Driver: actual owning driver seat 0, stable authoritative vehicle identity,
  independently verified Taxi/Cargo/Car classification.

Reverify issuer and exact still-current fresh observation after proof; rotation,
revocation or newer sample invalidates result. No score/reward/complete method.
This is a private result, not a wire format. On unsafe scene, proof failure,
stale sample/retirement/continuity loss, future bridge must invalidate or
 disconnect the exact binding's activity attempt.

Only after proof may trusted relay submit the existing loopback `activities.observe`
with its own bound `ActorScope`, proof sequence/position/freeRoam/role/vehicle
identity/category (runner's empty strings become null). Go and Node clocks
are different: check proof age at immediate dispatch, domain stamps its own
receive time, bound loopback timeout, never queue or retry old evidence as
fresh. This native evidence adapter is deliberately not implemented
here; the LCT1 generation-safe visual wire conveys no evidence responsibility; preserve separate domain key. No native game/release claim is made.

## Checks

From `community-server/transport`, Go 1.26.12:

```
go vet ./...
go test -race -count=1 ./...
```

Tests exercise strict grants/privileges, identity conflict/capacity/history,
explicit generation replacement, old handle denial, retirement, issuer
revocation and expiry during idle or snapshots, initial/contiguous sequence,
finite coordinates and cumulative movement, sample timestamp, cadence and
freshness, clock rollback, default-off native gate, exact scene/role/vehicle/
identity matching, one proof attempt, concurrent replacement and revocation,
nonblocking unrelated actors and duplicate proof exclusion. Injector doubles are test-only; no actual native game or production validation is implied by these unit tests. Separately, the main transport fixture exercises real TLS and Node Entry on loopback with `LL_VERIFY_GENERATIONS=1 python3 verify.py <binary>`.
