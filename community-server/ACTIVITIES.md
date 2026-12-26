# Official Community activity engine (isolated candidate)

**Status:** real tested server-side state and account-bound SQLite receipts;
not a live game feature. The protected, explicitly configured internal domain
adapter can compose this engine; it is not a public player API and the LAN
relay/loopback LCT1 fixture do not supply trusted native evidence. This module
opens no listener and is disabled by default. It neither touches GTA saves nor awards GTA money. Native profile
isolation, actual vehicle ownership/model identity and verified driver/runner
positions must be demonstrated on Windows and macOS before activation.

## Available activity models

- **Taxi:** a trusted operator-defined pickup/destination pair, with a
  continuously owned, verified taxi; no real passenger spawning.
- **Cargo:** the same ordered two-checkpoint mechanics for a verified cargo
  truck; the current LAN/LCT1 model contract does **not** prove a cargo truck.
- **Race:** an individual timed driver checkpoint course (two to sixteen
  ordered points). This is a timed result, not a simultaneous multiplayer race.
- **CheckpointSprint:** individual timed on-foot checkpoint minigame.

The official server defines an immutable versioned route ID, kind, ordered
coordinates, radius, time limit and fixed point award. No catalog is invented
from unsupported GTA coordinates; only fixture routes are supplied in tests.
Changing a course must allocate a new route ID so historical best times remain
comparable. When activities are explicitly enabled, the database pins each
route ID in `community_activity_route_versions` to a canonical version-1 JSON
definition and its SHA-256 fingerprint. This includes kind, ordered checkpoint
coordinates, radius, time limit and points: changing any of them under the
same ID fails startup. Object key order and equivalent finite numbers do not
change the fingerprint. Omitting a route retires it from the active catalog,
not from the ledger; the exact definition can be reintroduced later, or a
changed course can use a new ID. Catalog pinning is transactional and never
silently updates a prior pin. No coordinates or fingerprints originate from
player messages.

On migration from a database containing pre-pin receipts, the old receipts
retain their existing ID, elapsed time and points. Their missing definition
cannot be inferred from a new config or reward record. Each unknown ID receives
a permanent `legacy_unknown` registry entry; using it again fails activation
with `legacy-route-definition-unknown`. The operator must configure a **new**
route ID, not rename or delete historical receipts. These migration entries
persist even when a conflicting catalog is rejected or an account is later
deleted. Existing totals/best times and last receipts remain readable under
the historic IDs. New receipts require the exact pinned fingerprint, kind and
points; a downgraded unpinned writer is rejected by SQLite. The registry also
rejects replacing or editing route pins. Back up and restore the ledger and
route-version table together (the POSIX snapshot fixture verifies both).

Verified in-game maps, course choice, route rendering, simultaneous
races/leaderboards and other minigames are separate integration tasks.

## Offline operator route-catalog preflight

After a later isolated, authorized real GTA IV Community session, record the
actual three-axis world coordinates of the intended pickup/destination or
ordered checkpoint course using a reviewed native position diagnostic.
Record the game/build and map context, confirm units and axis order, and
verify every checkpoint in safe free roam on **both Windows and macOS** with
the required owning driver or on-foot role. Confirm route traversal, vehicle
kind, scene safety, and actual checkpoint arrival in-game; do not copy player
pose messages, guesses, map screenshots or synthetic test coordinates as
authoritative evidence. Keep any diagnostic logs private and free of
account/session IDs or secrets. A successful preflight does not verify these
native requirements or grant the adapter permission to operate.

Prepare a local UTF-8 JSON array containing the operator's recorded route
definitions. Each object must have exactly these fields:

- `id`: unique versioned route identifier (ASCII letters, digits, underscore
  or hyphen; 1–48 characters).
- `kind`: `Taxi`, `Cargo`, `Race` or `CheckpointSprint`.
- `checkpoints`: ordered arrays of three finite numbers `[x,y,z]`, using only
  the recorded world coordinates; exactly two for Taxi/Cargo, 2–16 for
  other kinds.
- `radiusM`, `timeLimitMs`, `points`: integer radius (4–30m), time budget
  (30,000–1,800,000ms), and fixed server-owned points (1–100,000).

Run locally from the checkout (Node 24+, no cloud or database access):

```sh
node community-server/verify-route-catalog.mjs --catalog ./recorded-routes.json
node community-server/verify-route-catalog.mjs --previous ./previous-routes.json --catalog ./recorded-routes.json
```

Use an explicit local regular JSON file (max 512 KiB, max 128 routes per
catalog). Repeat `--previous` for up to sixteen previously pinned **test
catalogs**, oldest first, including retired definitions. Use complete
previous catalogs rather than simply the latest active set: a retired ID
must stay pinned. The preflight invokes the actual activity constructor and
SQLite route-version pinning in a fresh in-memory database. It has no
accounts, credentials, evidence, gameplay listener, or production data
connection; it never awards points. A successful result prints only route
IDs, kinds, checkpoint counts and the exact canonical SHA-256 fingerprints.
A rejected input exits nonzero with a sanitized error code. Keep previous
catalogs and their fingerprints alongside the operator's private release
records; use a **new route ID** whenever geometry/order, kind, radius, budget
or points change. Existing IDs may only be reintroduced with their exact
original definition. This rehearsal cannot infer pins from missing prior
catalogs or legacy unknown receipts; actual durable ledger startup checks
remain mandatory and the tool must not be pointed at a production database.

Run `node --test community-server/verify-route-catalog.test.mjs` for the
offline CLI regression, including malformed/duplicate catalogs, equivalent
object/catalog ordering, checkpoint reordering, changed parameters and
retired/reintroduced IDs. Tests use artificial geometry, never a public
route catalog. Native Windows/macOS game evidence, reviewed production
activation and actual route rendering/traversal remain separate blockers.

## In-process adapter contract v1 (no socket or HTTP fields allocated)

Instantiate the activity engine once per official Community issuer/database,
with the issuer's existing native-entry profile tables and foreign keys enabled:

```js
// In-process contract used by the explicitly guarded domain constructor.
const activities = createActivities(db, {
  enabled: true,
  routes: trustedOperatorRouteCatalog,
  maxTracked: 4,
  verifyCurrent: data => entry.inspect(data),
  clock: () => performance.now(),
  wallClock: Date.now,
});
```

The adapter receives the exact Entry v1 grant on a successful admission and
retains it privately for that authenticated connection; no grant/binding or
account ID is supplied by a player command. Each public engine operation
checks the exact official Community/Freeroam scope and **all** privilege flags
false, verifies the issuer's current binding, and confirms the account/profile
pair in SQLite. Never expose the grant, service key, seed data, or internal
profile to the game/client. The authority callback must be synchronous and
must return the full current grant, not a Boolean or unverified caller data.

`list(grant)` returns the trusted course catalog. The only player control that
starts an attempt is `start(grant, routeId)`, which requires a fresh accepted
native sample from that same binding. `abort(grant)` terminates an attempt;
`status(grant)` and `profile(grant)` return only that account's sanitized
progress or points, completion count and per-course best elapsed times.
There is deliberately **no complete/reward/score API**.

`observe(grant, evidence)` is an **internal native-adapter operation**, NOT a
message that a client may invoke or populate. A trusted adapter must create
this record only after verifying the actual current game world and owning
player/vehicle, and use the accepted authoritative position stream:

- `sequence`: strictly increasing uint32 for that binding; reject replay at
  the transport first; no accepted wrap or arbitrary reset.
- `observedAtMs`: accepted sample receive time from the engine's *same
  monotonic clock*, not client timestamps, never restamp cached samples.
- `position`: three finite accepted world coordinates.
- `freeRoam`: exactly true only in verified safe Community free roam (not
  mission, story, loading, interior, transitioning or unverified context).
- `role`: `driver` for an owning accepted driver (seat 0), or `runner` for
  verified on-foot movement. Never classify a replica/passenger as driver.
- `vehicleId`: stable trusted vehicle identity (not merely a player ID, model
  ID or client-selected native handle) and `vehicleKind`: trusted `Taxi`,
  `Cargo` or `Car`; both null for runner. Any swap/loss invalidates the run.

The current LCT1 synthetic pose and CIP1 process test expose **none** of this
native ownership/scene evidence. Do not feed their poses into this engine or
invent a driver/model ID. A compromised client cannot be distinguished by
plausible movement alone; these checks are not a claim of anti-cheat. The
actual server/game adapter must independently validate evidence and prohibit
client-defined reward logic before this module can be used.

Call `invalidate(grant)` immediately at unsafe scene, unsupported model or
pose/vehicle loss; it clears evidence/attempt and retains replay cursor.
`disconnect(grant)` marks the exact binding terminal, clearing the attempt;
close the issuer lease on intentional departure, otherwise complete the Entry
reconnect handshake and rotate the binding before new samples. Never allow a
second socket under the disconnected binding. Replacement of the binding
never restores an unfinished attempt. Obsolete bindings cannot cancel a
new one. Call `sweep()` on a bounded cadence while the room runs to revoke
active bindings and expire stale attempts; stale disconnected evidence is not
renewed merely by this sweep. Use one issuer and one activity engine per
server/database; don't load-balance the active in-memory state.

## State and durability

One active attempt per account, at most four tracked connections. Routes have
2–16 mutually non-overlapping checkpoints, configurable 4–30m radius, 30s–30m
budget, maximum 6000m segment. Advance at most one checkpoint per newly
accepted sample after the attempt began; a destination-first report cannot
finish a job. Sample age max 2s, exact sequence/time must increase, and a
freshness gap aborts. Driver speed limit 90m/s; runner 14m/s; a cumulative
15m movement allowance replenishes only with elapsed server time. Clock
rollback latches fail-closed. No reward on timeout, abort, revoked binding,
scene/driver change, impossible movement, duplicate sequence or failed insert.

Completion is server-derived only on the final accepted checkpoint. The
issuer binding is rechecked immediately before a single SQLite transaction,
which inserts an immutable random run-ID receipt owned by the verified account
and profile. Unique run ID, max 2048 receipts/account-profile and a 5s completed
run cooldown guard against duplicates/storage exhaustion. Points (1–100000
per server-configured route) are computed server-side, nontransferable and
not GTA money. Account deletion cascades receipts. Read models derive totals
and per-route best time from durable receipts; do not cache uncommitted points
or publish a success before the transaction commits. Engine restart has no
active run state and does not restore bindings/tickets; only awarded receipts
persist. The profile's reserved `world_state` and any campaign/native save
files are unchanged. Deployment backup/restore coverage for these new tables
still needs validation before public activation.

## Verification

Node 24.24: `node --test community-server/activities.test.mjs` runs actual
`createEntry`, one SQLite database and deterministic trusted-adapter sample
fixtures. It tests default-disabled state, course constraints, pickup-before-
destination, vehicle role/identity continuity, timed race/sprint, account
scope/privilege and rotated/revoked binding rejection, mission/unknown/native
input rejection, stale sequence/freshness/clock failure, cumulative movement
slack, capacity/cooldown/history limits, rollback/no duplicate credit, restart
persistence and account deletion. There is no GTA game launch, player save or
public listener. Test coordinates are only synthetic evidence of backend
state transitions, not evidence that these activities are playable in GTA.
