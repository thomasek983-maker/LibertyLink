# LibertyLink session garage (protocol-neutral state-machine prototype)

Derived from Muse's virtual garage design and independently reviewed against
live-world duplication risks. Pure Go, no game calls, socket, wire/capability
numbers, files, real economy, game saves, or native effects. This package is
**not integrated or playable** until an authoritative native adapter and real
cross-platform tests implement the contract below.

## Required trusted adapter

- A fresh engine per authenticated session epoch; disabled by default.
- All Actor values (player ID, canonical endpoint, nonzero session
  generation) must come from the relay's verified peer registry, not a garage
  request. Endpoint and identity ownership are checked again. A connected
  same-generation peer can explicitly rebind after verification; pending
  effects quarantine before rebind. Disconnected IDs cannot be re-registered
  in this engine. Current gameplay IDs alone must never recover ownership on
  reconnect. A future stable identity/authenticated reconnect mechanism with
  proof of possession/ownership would need its own review. The engine allows
  up to four lifetime identities, preserving security rather than silently
  recycling disconnected ownership.
- Host authority, explicit free-roam activation, no story/race/other
  incompatible mode, membership, physical garage proximity, valid vehicle
  model/customization allowlist, current owning/holding non-replica vehicle
  and current participant permission are trusted adapter validations.
  SetModeActive(false) on mode/mission/interior transition before processing
  requests; host migration/disconnect disables and quarantines outstanding
  operation effects. No party enrollment or sharing by default.
- RegisterVehicle is a trusted registry entry for the exact actual entity
  proof (nonzero native registry ID + generation + model), verified held by
  the owner. Never register arbitrary ambient cars/replicas or an ID suggested
  by an untrusted client. No in-game money deduction or virtual ownership
  transfer is included. Raw native entity keys and endpoint values need not
  leave the relay; only typed virtual state and bounded event data should.
- Ordinary commands StoreVehicle / RetrieveVehicle reserve a slot and a
  monotonic per-engine Operation ID. They do **not** make a physical effect
  claim. On each EventOperationReserved, the adapter must dispatch any
  allowed native effect **at most once**, keyed by session epoch and operation
  ID, with actual verified actor/entity authority. Client packets do not
  call trusted confirm/reconciliation APIs.
- The adapter must keep an authoritative effect registry; before reporting
  a final status it seals the operation (no delayed native effect can occur).
  ConfirmStored requires actual absence of precisely the original entity.
  ConfirmRetrieved requires exact reserved actor generation, operation ID,
  new actual authoritative entity key and matching model. Do not treat
  requested/native-call-return-only or client ACK as real proof.
- No confirmation based on a network timeout. On timeout, user cancel,
  revocation, disconnect or mode/host loss, the slot and virtual identity
  quarantine; no further store/spawn/removal is possible. Only after sealing
  the exact native effect and verifying its outcome can trusted adapter:
    * ResolveStorePresent: exact original entity remains out and no late
      despawn is possible (release slot), or ConfirmStored after absence.
    * ResolveRetrievalAbsent: confirm no spawn could have occurred (zero
      retired proof), or actual spawned entity was conclusively retired
      (exact nonzero retired proof). Slot remains stored. Late retrieval
      confirmation is rejected, so a late effect must be cleaned by adapter.
- Every physical operation must complete against authoritative state or
  remain locked; avoid action retries simply because an ACK is lost. No
  native effect on reservation alone unless actual ownership, allowed model,
  validated garage position, and active mode are independently verified.
  RetireOut requires exact authoritative absence. RemoveVehicle retires
  confirmed Stored only. On teardown stop native effects, clean actual owned
  entities in the adapter's registry, quarantine and close the logical
  engine; never reuse an old operation across a new session epoch.
- Job/event mutations are serialized. Dispatch returned expiration events
  even if a concurrent requested command failed. Tick from trusted relay
  time. Provide bounded and authenticated adapter rate limiting independently.

## State model and limits

Out --reserve store--> ReservedStore --actual absence confirmation--> Stored
Stored --reserve retrieve--> ReservedRetrieve --actual spawn confirmation--> Out

Reserved indeterminate operations --> Quarantined (slot kept); only exact
trusted conclusive reconciliation resolves. Unknown outcomes never fall back
automatically to Stored. Stored --remove--> Removed immutable tombstone;
verified absent Out can retire directly.

Stable nonzero virtual IDs; no ID recycle. Bounds: default 64 lifetime
vehicle keys (hard max 256) including tombstones, default 256 actual entity
keys (hard max 1024) including retired keys, at most four lifetime identities,
32 slots maximum. Pending retrievals reserve entity-key budget. Default
8 slots and 30-second reservation; host can set slot count, Everyone/Party/
Host policy and per-owner stored cap. Capacity cannot shrink below occupied
slots. Explicit party sharing requires connected owner and borrower both
in verified party. Owner/host may cancel a reservation, but cancellation
quarantines until proof. The host cannot retrieve another player's private
vehicle. A borrower already holding an actual vehicle isn't arbitrarily
teleported or destroyed when sharing changes.

## Verified

Independent Go 1.23.12 tests and `go vet ./...`, `go test -race -count=1 -v
./...` pass ten suites covering exact store/retire/spawn proof and
idempotency, concurrent competing retrieval, timeout/quarantine/late ACK,
store rollback/absence, explicit membership and revocation, spoofed endpoint
or generation, disconnect/reconnect identity denial, host/mode transition,
bounded tombstones/key reservation, slot policy, closed session and limits.
No native entity operation or real gameplay tested. Original Muse tests were
replaced with stricter lifecycle tests because their optimistic timeout and
single-phase store assumptions were unsafe.
