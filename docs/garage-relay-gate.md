# Virtual garage relay boundary — production disabled

The independently audited `dedicated-server/garage/` package is now paired
with a tested, nil-provider server adapter. It is not a playable garage.
No wire message, capability ID, native hook, F10 control, actual vehicle
spawn/despawn, forced movement, economy or save/persistence change was
introduced. The real relay constructs zero-valued `garageRelay`; no
native effect registry exists, no environment override or command enables it,
and reservation methods cannot dispatch a physical operation.

## Native feasibility audit

- LLN3 52-byte driver pose is a network player ID, sequence, position,
  heading, vehicle **model category**, owner-player ID and seat. There is
  no globally authoritative particular vehicle identity.
- LLW1 WorldPlayer seat-map `state` bit 15 uses `flags` for model category,
  count and blocked-seat mask; `target` is a local instance serial.
  `DriverSeatPublisher` in pinned native header increments serial when
  sampled handle/kind changes, resets handle when invalid. This stream
  validates current seat/driver continuity but is not a persistent
  cross-platform vehicle registry; unsampled same-handle/same-model reuse
  or peer restart can alias. Cargo LLJ1 strengthens driver sample binding
  but remains observational, not owned entity custody/effect proof.
- LLW1 WorldVehicle IDs arise from local handle scan tracking and host-only
  ambient visual replicas. A tombstone may follow three missed scans,
  owner authority loss, TTL, model/driver discontinuity or session/mission
  cleanup. `worldDespawn` is therefore **not evidence of an actual original
  vehicle being physically deleted**. Absence of an LLW1 snapshot cannot
  prove absence in the game world.
- Both native paths have real local existence/model/driver reads and
  create/delete routines for separately tracked visual replicas. Mac
  `llmp_native_frame.inc` availability checks actual native hashes
  (car exists 0x67A42263, model 0x5FF84497, driver 0x22457083,
  delete 0x7F71342D); Windows driver path verifies
  `DoesVehicleExist/GetDriverOfCar/GetCarModel` and excludes known replica
  IDs. Existing removal callbacks are local, release tracked replicas or
  abandon them when occupied; they do not prove global non-replica vehicle
  ownership, exact native effect dispatch/acknowledgment, no late native
  effect, or authoritative absence after a garage transaction.
- No risky takeover/delete of an actual user's current car is justified
  by this evidence. A genuine future adapter must identify a non-replica
  owned entity and stable exact generation per epoch, independent of
  seat-map/visual IDs, independently prove safe garage access and sealed
  actual operation outcome on both platforms. No existing game save
  mutation or arbitrary world operation.

## Implemented boundary

- Explicit authorized host enable in current fresh LLN3/story epoch,
  inactive story, no other mode; explicit peer enrollment, exact local
  accepted endpoint and monotonic actor generation. Disconnected IDs
  cannot silently reacquire virtual ownership. Mode/host/mission changes
  disable and quarantine outstanding operations. Prior pending receipts
  must be resolved before reactivating/replacing epoch.
- Claim/store from an independently produced held proof only: exact current
  accepted pose ID/sequence/time, LLW1 seat serial/fresh metadata cross-check,
  owned driver seat, no other passenger or blocked seat, actual non-replica,
  exclusive vehicle, verified garage access, exact pinned category/model.
  Reject using the numeric player ID or known world record ID as the
  supposed independent actual entity key. Both key ID and generation are
  needed; no fabricated stable identity.
- Store and retrieve dispatch only a logical operation reservation. Actual
  store requires exact sealed authoritative absence; a contradictory
  currently observed held vehicle denies commit. Retrieval reservation
  additionally requires an affirmative accepted on-foot access observation,
  not coordinates or absence of a witness. Actual retrieve commit requires
  exact sealed receipt and newly observed matching held entity; independent
  driver existence/ownership validation cannot be replaced by receipt
  alone. These functions do not call a spawn/delete routine.
- Receipt binds exact epoch, operation ID, virtual vehicle ID, direction,
  actor generation and accepted observation time. No public receipt route.
  Unknown/time-out/cancel/revoke/disconnect keeps reservation quarantined.
  Late positive spawn receipt cannot restore it. Only a **sealed**
  conclusive adapter registry outcome (never dispatched or retired actual
  entity demonstrably absent, with no contradictory driver witness)
  resolves retrieve quarantine. Store can reconcile exact confirmed
  absence or exact original presence after operation seal. Never release
  slot based on a network timeout, world TTL, visual tombstone or a claim.
- Future provider deliberately nil. Tests inject fake read-only witness
  and receipt state explicitly; not native proof or effect execution.
  No packet/capability numbers allocated and no game-facing action is
  reachable. Future adapter must define actual authorization/rate limits,
  epoch/operation ledger, complete physical outcome observation and
  versioned transport/menu only after real tests support it.

## Verification

Go vet and six focused Go race suites passed with GOMAXPROCS=2 / -p=1:
disabled production, host/peer/seat/non-replica/exclusive evidence rejection,
exact sealed operation proof plus contradiction detection, quarantine/late
spawn/replay and actual fresh driver proof, mission/host epoch/disconnect
cleanup, actual UDP negative test (illustrative unallocated `LLGAUP00`
receives no reply, no peer registered; ordinary LLN3 still works).
The ten pure garage-engine suites were independently race-tested earlier;
they remain unchanged. Exact base source verified before staging.
No C++ native edits or game test; full combined suite belongs to
integration CI. No claim of physical garage behavior or release readiness.
