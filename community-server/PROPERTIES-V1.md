# Community durable property records (development foundation)

This module implements **virtual** account-owned apartment and garage records in
the Community SQLite database. It is not a GTA IV interior/teleport implementation,
a physical garage, or a public API, and it does not change LAN/story gameplay.
There is no shared admin, host, OP, or trainer authority in this system.

## Integration contract

Use one `createProperties(db, {authorize, catalog, verifyAward, reject})` per
Community account service. Provide an existing SQLite handle with foreign keys
enabled and the real Entry-v1 `community_profiles` schema already created. The
module creates its own two tables; no change to the account, session or profile
schemas is necessary.

The adapter must supply the **trusted** scope of an admitted connection:
`{version:1, server:"official-community", context:"Community", mode:"Freeroam",
accountId, binding}`. In the issuer process, use the actual synchronous
`authorize: actor => entry.verify(actor, false)` callback. The callback validates
the live binding, expiry, session and reconnect generation; the property module
rechecks the identity, profile, save-key namespace and all-false permissions,
on every view and mutation. Do not copy identity, token, binding, host flag or
profile from a raw property command. Use the already-authenticated transport
connection's server-side grant. The properties module opens its own
`BEGIN IMMEDIATE` transaction; do not invoke inside a caller transaction.

Configure the immutable catalog with operator-reviewed descriptors:
`{apartments:[{id,label}], garages:[{id,label,capacity}],
vehicleModels:[{id,label}]}`. Default empty catalogs allow no claims. IDs are
bounded lowercase alphanumeric/dash/underscore names; labels are bounded.
The catalog has **no coordinates or native entity keys**. Each apartment and
garage ID is a unique private virtual unit, not an actual in-game interior.
Use actual reviewed available assets, not guessed map locations.

Methods:

- `view(actor)`: one's revision and owned apartment, garage, virtual vehicle
  entitlements. No another-account records, credentials, or raw profile.
- `catalog(actor)`: available catalog units (no owner identity or occupancy).
- `command(actor, "claimApartment"|"claimGarage", {revision,catalogId})`: first
  free virtual claim, one of each per account; competition serialized with
  SQLite uniqueness. A claim grants no physical access.
- `command(actor, "releaseApartment"|"releaseGarage", {revision,ownershipId})`:
  exact immutable current ownership ID required. A nonempty garage cannot
  be released. Releases cannot be replayed against a later claim.
- `awardVehicle(actor, {revision,awardId})`: **server-only**, not a player route.
  Disabled unless the operator supplies `verifyAward`, a synchronous, read-only
  authoritative entitlement source. The callback accepts the verified
  `{awardId,accountId,profile}` and must independently validate a server-created
  award ledger record, returning exactly `{awardId,accountId,profile,modelId}`.
  A unique consumed award ID prevents duplicate entitlements across reconnect
  and restart. Garage capacity bounds inventory. The model must be in the
  configured server allowlist. Never validate a purported award from a client
  packet or merely echo its claim. `awardVehicle` creates a virtual ownership
  record only, not a physical car, money or native inventory.

Every successful state mutation advances the account's persistent revision
(CAS). Stale requests must refresh and obtain explicit player intent again;
never automatically replay. Changing account binding fails closed. Removing a
catalog entry leaves the previously owned record marked unavailable rather than
reallocating it; no implicit ownership loss or relocation. Retired model
entitlements remain in inventory with an exact `available:false` descriptor,
consume capacity, and may transfer with the same identity. Trusted awards
for a retired model are rejected; it is omitted from the acquisition catalog.

## Tests

`node --test community-server/properties.test.mjs` (Node 24+) covers actual
Entry-v1 promotion/reconnect/expiry/revocation against SQLite, two-account
ownership and collision, stale replay and exact release, database reopen,
all-privileges-false scope and forged profile/save/owner fields, trusted-only
award ledger/unique award/capacity, removed catalog handling and input validation.

## Not yet integrated / safe native acceptance

The opt-in D/d and CID2 fixtures expose typed virtual garage transfer (opcode
12), requiring the exact old garage ownership ID, revision and target catalog
ID. See [DOMAIN-WIRE.md](transport/DOMAIN-WIRE.md).

No public listener, production launcher controls, native GUI, GTA save, physical
entry/exit, vehicle spawn/store, vehicle sharing, money deduction, or game-world
effects are implemented by this module. The snapshots explicitly return
`nativeEffects:false` and vehicle records `status:"virtual-entitlement"`.
Native doors and garage operations must stay disabled until a separately
reviewed actual native registry validates the player's account-bound profile,
real location/interior and entity ownership. Before actual store/retrieve,
use durable exact operation tokens and quarantine unknown-effect outcomes
across disconnect/restart; a network ACK, timeout or virtual entitlement is
never proof of physical absence or successful spawn. Native apartment entry
and guest visits require voluntary verified arrival and exact occupancy
observation, not a virtual claim or arbitrary teleport. Real cross-platform
gameplay and profile isolation remain acceptance requirements.
