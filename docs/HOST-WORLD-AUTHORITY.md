# Host world observation contract (LLW2, source integration only)

**Not shared gameplay proof.** The current public d346 uses separate local
worlds, with optional host visual replicas. A connected player or a complete
relay snapshot is not a clean guest world. LLW2 establishes one bounded,
explicit host observation cut at the existing LAN relay. No game adapter
currently calls `Client::send_host_world`; no experimental ambient flags or
population suppression are enabled. `Client::host_world_status()` reports only
a correlated relay response, not an actual game render or successful effect.
Community is separate and unchanged.

## Wire contract

Big endian, same registered LLN3 UDP endpoint; all messages remain within the
existing 1200-byte maximum. This is a trusted-LAN protocol, not internet-facing
authentication. No raw handles or protected game data are transferred.

| Message | Fields after eight-byte magic |
|---|---|
| `LLW2UP00` | owner u64, LLR1 relay incarnation u64, current LLS1 host epoch u32, observation sequence u32, scope flags u16, count u16, chunk index u16, total chunks u16, exact LLW1 64-byte records |
| `LLW2QRY0` | recipient u64, relay incarnation u64, request u32 |
| `LLW2DN00` | recipient u64, relay incarnation u64, host u64, epoch u32, echoed request u32, committed observation sequence u32, flags u16, ped count u16, vehicle count u16, valid observation u8, strict latch u8 |

Scope flags: `1` host visual peds, `2` host visual vehicles. Both mean two
observed categories; neither means no capabilities claimed. Counts refer to
**the host's bounded local observation**, not every entity in Liberty City,
not recipient interest, not render success. A zero-count valid observation is
explicitly different from unavailable (`valid=0`, flags, counts and committed
sequence zero). The status is polled only after a correlated LLR1 receipt and
accepted only for the current host, epoch, incarnation and latest outstanding
request. A client considers receipt fresh for at most 600 ms. Old relays ignore
the new datagrams; old clients still read ordinary LLW1 snapshots.

Only a fresh, registered host endpoint matching the current inactive-story
scope can publish. Each cut has at most 112 records, eight chunks of at most
14 records, exact canonical partition; incomplete packets never mutate the
cache. All records must be host-owned SPAWN observations, flagged visual peds
or supported vehicle records; existing moving-traffic experimental relay gate
still applies. Duplicate IDs, conflicting duplicate chunks, model/kind/owner
changes, reused retired IDs and over-capacity cuts are rejected in full.
At atomic commit, the current LLN3 peer ID namespace is reserved even
before a player uploads its body metadata (including a peer that registered
between reordered fragments). New ambient IDs preserve the same global
last-four slots and host per-owner body slot as legacy LLW1, accounting
for surviving host-owned objects and tombstones. In-place refreshes and
withdrawals do not need another slot. Live player body dormancy versus
actual owner-removal tombstones retain the shared LLW1 lifecycle rules.
Unacknowledged or lost chunks expire after 400 ms. Signed-wrap sequence rules
reject stale cuts within the scope; a relay restart changes LLR1 incarnation.
A complete cut is atomically reconciled into the existing LLW1 relay cache;
missing ambient network generations become tombstones, player and object
records unaffected. A complete cut expires after 1200 ms; old generations
cannot restart after expiry. A monotonic ID watermark per host epoch refuses any record
ID that is not in the current cut and not above every ID committed before, so
retired IDs never revive, with constant relay state and no lifetime cap. Host loss,
mission transition and epoch change retire the observation. Once a relay
accepts any complete LLW2 cut, legacy ambient LLW1 uploads are blocked for that
relay lifetime; player LLW1 metadata remains compatible. No fallback from a
negotiated authoritative source to independent guest ambient uploads.

## Platform integration prerequisites

1. Host must capture a complete, bounded local ped/vehicle view using verified
   pool/handle/model/position identity, current frame eligibility and new stable
   virtual IDs after lifecycle loss/epoch changes. A disabled or incomplete scan
   is not an authoritative empty cut. Host never uploads guest replicas as its
   own population. Only call `send_host_world` after this evidence exists.
2. Guest must apply a complete host epoch **to independently owned local
   replicas**, verify actual creation/updates/removals, and distinguish missing
   pool/readback from successful emptiness. The current LLW1 interest stream
   remains partial/chunked at the receiver; no complete guest snapshot receipt
   or guest application proof exists yet. Do not equate LLW2 receipt with it.
3. Native guest traffic/ped/police population suppression needs version-specific
   proof, mission exclusions, bounded ownership and reliable restoration on
   timeout/disconnect/offline. Do not delete arbitrary NPCs or force the user's
   existing game pool. Neither SAFE nor an environment flag proves capability.
4. Real host-authoritative police/AI/tasks, damage, effects, weather/time and
   story/save effects need their own verified native observation and application
   paths. The current free-roam LLW2 contract does not cover them.

## References and test scope

GrandCoopIV public project documents an explicit mission host and a clean-world
partner mode suppressing contradictory ambient traffic/police, on Windows CE
1.2.0.59: https://github.com/BreadChaser/GrandCoopIV. Architectural inspiration
only; no code, binary streaming loader, offsets or game assets copied. IV:MP
and IV-SDK show version-specific native multiplayer/SDK boundaries:
https://github.com/Neproify/ivmultiplayer and https://github.com/Zolika1351/iv-sdk
(the latter targets 1.0.8.0/1.0.7.0); not compatibility proof for this native
Mac adapter or Windows SAFE.

Source/relay tests cover atomically completed reordered chunks, fragment loss,
conflicting duplicates, ownership, capacity, tombstones, explicit empty,
incarnation restart, old epoch, guest reconnect, legacy upload downgrade and
lifecycle expiry. Actual C++ client queries and publishes synthetic bounded
records to actual local Go relay. No real gameplay, local profile, external
service, production clean-world suppression or new release was tested.

## Native producer: engine pool cut (`LLMP_SYNC_HOST_WORLD=1`, developer opt-in)

`llmp_entity_pool.h` reads the engine's own `CPool<CPed>` / `CPool<CVehicle>`
slot table read-only (no entity memory, no writes). A script handle is
`slot << 8 | generation`. A cut counts as complete only if, within one frame:
the header is plausible and `m_nUsed` equals the live slots; `DOES_CHAR_EXIST` /
`DOES_VEHICLE_EXIST` accepts every enumerated handle; handles obtained without
the pool (local player ped, own car, `GET_CLOSEST_CAR`) are members of it;
and header plus slot bytes are unchanged after all entities were read.
Otherwise no cut is sent (never an empty one). The memory reader checks page
commitment/protection on Mac and uses `ReadProcessMemory` on Windows, so a
wrong address fails instead of faulting.

Pool variables per exact executable, never transplanted:
1.0.8.0 (Mac): vehicles `0x01252CD0` (used by pinned liberty-pro-max itself),
peds `0x018CB03C` (IV-SDK 1.0.8.0 column + 0x400000). 1.2.0.59 (Windows):
peds `0x018B6F1C` (pinned iv-coop), vehicles `0x012E22A4` (GrandCoopIV,
IV-SDK .NET 12059.ini); Windows also requires `query_game_version()` to equal
iv-coop's supported version. The witness checks are what make a wrong
address show up as a refusal in the log instead of a false world.

`llmp_host_world.h` turns the cut into LLW2: every eligible entity within a
bounded region (110 m, shrinking when more than 112 records would be needed,
15 m exit margin) is included. Eligible = on-foot non-mission non-player
ambient peds with ordinary models; empty, alive, non-mission supported cars.
Excluded entities are positively classified; any unreadable one aborts the
cut. A published entity missing from a later cut is counted *destroyed* only
if its handle left the pool, otherwise *withdrawn* (streaming/region/contract).
IDs are fresh per entity and per generation; after a relay lease expiry,
authority change or a gap over 10 s all IDs are renewed. While active, the
legacy 3x3 LLW1 ambient sample is off.

Not covered yet (blockers): complete guest
application (the guest replica cap of 9 still applies; receipts below), guest
traffic/ped suppression with restoration, moving traffic, police, damage,
seats of ambient cars, and missions.
Tests: `native_entity_pool_test` (synthetic memory) and
`relay_host_world_cut_integration` (actual C++ host/guest, actual Go relay).
No GTA runtime was available.

## Guest application and receipts (LLW2AK00 / LLW2RC00)

Guest replicas are chosen nearest-first (20 m hysteresis) when the host sends
more records than the guest replica cap (still 9 per kind, a crash guard).
Each guest reports, at most twice a second, the IDs of the replicas it
actually holds and how many records it received for the host's current epoch:

| Message | Fields after magic |
|---|---|
| `LLW2SN00` (48 + 8n B, relay to each guest after every LLW1 snapshot round) | recipient u64, incarnation u64, host u64, epoch u32, LLW1 snapshot sequence u32, commit it carries u32, n u16, 2 zero bytes, then the n sorted host-cut IDs in that recipient's snapshot |
| `LLW2AK00` (52 + 8n B, guest to relay, n <= 112) | guest u64, relay incarnation u64, host u64, epoch u32, receipt sequence u32 (fresh per send), LLW1 snapshot sequence u32, that snapshot's bound commit u32, n u16, bound member count u16, then the n IDs whose verified record equals that snapshot's record |
| `LLW2RC00` (28 + 18n B, relay to host only, n <= 8) | recipient u64, incarnation u64, epoch u32; per guest: guest u64, commit the guest applied u32, applied u16, eligible u16, age ms u16 |

The relay accepts a receipt only from a fresh registered non-host peer for the
current host, epoch and incarnation while a committed cut exists, stamps it
with its own committed sequence, sends receipts only to the host (after the
host's LLW2 poll), expires them after 1.5 s and drops them on any epoch change.
Old relays ignore `LLW2AK00`; old clients ignore `LLW2RC00`. The relay
keeps the ID sets of its last 8 commits and counts the listed IDs only against
the commit the guest names (an ID names one entity generation of one epoch);
an unknown or expired commit, or one older than the guest's last accepted
receipt, is refused, so a stale receipt is never credited to a newer cut.
"Verified" means the replica passed the identity check (exists, same model)
and was moved to its record in that tick; its rendered pose is not read back. A
receipt is never permission to suppress anything.

## Review corrections (Domi #8102950508, #8102964142, #8102971168)

- Pool reader: header, slots, used count and witness membership are checked
  from memory first; no existence native is called before a witness holds.
  The witness is bound to the full layout (pool, object base, flags, capacity,
  stride); an object range that wraps 32 bits is refused.
- Thread affinity (argued, not proven in game): the cut and its natives run in
  one tick of the game's main script thread, where script creation and
  population streaming/deletion also run, so slots are not freed between the
  slot read and the existence natives; the generation byte check of those
  natives and the unchanged() recheck are additional guards.
- Unknown is not excluded: vehicle occupancy is tri-state (failed or sentinel
  read aborts the cut); the player's own current car must be read to exclude it.
- `destroyed` is now `left_pool`: leaving the pool is not proof of destruction.
- The publisher gates on authority and relay status before enumerating, and
  every attempt (also refused ones) consumes the 200 ms interval.
- Commit correlation: the relay's committed sequence must name one of our
  uploads since the current IDs were first sent; without that for 1.5 s the
  IDs are renewed, at most once per window. Covers a lost first positive
  status (actual relay + fault proxy test) and expiry.
- The radius of a cut is frozen before selection; the next radius is derived
  afterwards. Logs separate attempted counts, sent sequence, relay committed
  sequence and guest-verified receipts.

## Receipt corrections (Domi #8103285126, #8103302581)

- Per-guest receipt sequence: duplicates, byte-identical replays and reorders
  are refused; a newer sequence naming an older commit than the last accepted
  is refused too.
- Recipient membership: the relay counts only IDs of the named commit whose
  commit-time position was inside the guest's interest (220 m, what the relay
  sends that guest), and reports `eligible` (that commit's records inside the
  interest) instead of the guest's own received count.
- Host view: only receipts at most 1 s old naming one of the last 8 commits of
  the host's current status; each keeps its own commit sequence.
- Guest: capacity counts live handles only (failed/pending allocations never
  starve a farther record; at most 4x cap pending entries). Removals of a newer
  cut are processed before allocations. A replica is credited only if, in that
  tick, it passed the identity check and the mover read it back within 3 m of
  its record (vehicles: the existing witness readback); a no-op or void mover
  is never credited. Every release goes through the adapters' proving release
  callbacks (exists, same model, vehicle witness; an occupied car is handed
  back to the game, not deleted). Same-model recycled ordinary peds remain a
  source-level hazard that only a live test can rule out. Vehicle-only guests send
  receipts.

## Receipts bound to the data channel (Domi #8103743909)

The status channel alone cannot prove what a guest applied. The relay now
sends, after each LLW1 snapshot round, a binding naming the snapshot sequence,
the host commit it carries and the exact host-cut IDs in that recipient's
snapshot (kept per recipient for 8 rounds). A guest acknowledges only a
snapshot it received completely (all chunks) whose binding is fresh and whose
records include every bound ID, listing only replicas verified in its latest
tick at exactly that snapshot's record (model, kind, position). The relay
credits only IDs in that recipient's binding, requires the bound commit and
member count, and reports the snapshot's own commit. Actual UDP test: guest
snapshots dropped after the host moved its entity (x110 to x150) while status
flowed; no receipt named the newer commit; after recovery the x150 record is
acknowledged.

## Replay, membership and probing (Domi #8104088711, #8104104979, #8104115136)

- The relay keeps each registered guest's receipt watermark for as long as the
  guest is registered, not only for the receipt's display lifetime, so a delayed
  old receipt cannot revive after expiry.
- A guest withdraws a replica as soon as a complete newer cut omits it. Failed
  allocations back off from 0.3 s to 4.8 s. At the replica cap one probe per tick
  may replace the farthest replica, and only after its own allocation succeeded.
- Receipts are sent after both replica passes. Mac player markers are proven by
  captured native type, display, colour and position before update or removal.

## Paired test switches (private builds only)

Shipped builds keep every experiment off. Windows reads
`<game folder>/plugins/llmp-qa.txt` once at start; Mac takes the same names from
the launcher's environment. One unknown, repeated or malformed line rejects the
whole Windows file. It can set only the switches below, never a guard, story,
save, network or Community setting:

    LLMP_SYNC_HOST_WORLD=1
    LLMP_SYNC_AMBIENT_PEDS=1
    LLMP_SYNC_AMBIENT_VEHICLES=1
    LLMP_WINDOWS_REPLICA_MODE=full
    LLMP_SYNC_THIN_GUEST_POPULATION=1
    LLMP_SYNC_TAKE_HOST_CARS=1

Mac, launcher closed first:

    open -a LibertyLink --env LLMP_SYNC_HOST_WORLD=1 \
      --env LLMP_SYNC_AMBIENT_PEDS=1 --env LLMP_SYNC_AMBIENT_VEHICLES=1

Both launchers now set these, the moving traffic pair and
`LLMP_SYNC_ENVIRONMENT`/`LLMP_SYNC_WEATHER_TEST` by default. "Shared world" in the
launcher turns them off. A hand-made switch file is left as it is.

This is a source contract. No game run has confirmed it yet.

## Reading a world that changes while it is read

Windows log of 27 Dec (02:08-02:15): 40-70 people and 50-90 vehicles, every cut
refused as "pool changed", nothing sent for the whole session. IV vehicles carry
pretend occupants (`CVehicle::bPretendOccupants`, dummy ped pool in IV-SDK); our
explanation, not yet proven in the game, is that asking for a driver makes a real
ped, so the ped pool grows under every read. A cut is now read in passes: after
each pass the pools are enumerated again, new handles are read, vanished ones
dropped, until one enumeration is unchanged after all its members were read (at
most five passes, otherwise still no cut). The log line reports passes, joined
and left handles, so the next session proves or disproves the explanation.

## Region of a cut (LLW2RG00/LLW2RD00) and LLV2 negotiation

A client asks once a second with `LLV2QRY0`; a relay that knows the extensions
answers `LLV2CAP0` with its incarnation. Old clients and relays never see a
changed packet. The host then names the centre, radius and number of live
entities outside the contract for each cut; the relay repeats them only for the
commit they were sent for. `LLN3UP01`/`DN01` is LLN3 plus the number of the
driver's physical car. Passenger seats are valid only for exactly that number,
also between two cars of one model.

## Who drives the host's cars (LLW2ST00/LLW2SD00)

The host names a moving vehicle driver only after its current ped-pool
generation and model/seat backreference are witnessed. The relay repeats only
a complete canonical unique roster for its committed moving vehicles. The
guest uses it only for the same current commit and a complete bound vehicle
snapshot. Duplicate fragments do not renew it, conflicting fragments are
rejected. An omitted or lost seat is unknown, never an empty seat. While the
list is unknown nothing new is invented; a previously proven local visual
may remain until its vehicle is retired or a fresh roster replaces it. With
verified driver zero and all passenger seats free, the host car changes from
moving to parked, gets a new network ID, and the old replica/driver is
withdrawn under its own native ownership proof. The guest only creates the
reported ped model after its installed-model and new pool allocation are
verified (`CREATE_CHAR_INSIDE_CAR`); uncertain results are abandoned. These
are source/network checks, not a paired gameplay rendering guarantee.

Passengers use the same list. For every passenger seat of a moving vehicle the
host sends a person, "taken by someone not shared" (state 1) or "could not be
read" (state 2). One more record per vehicle (seat 15) says whether all its
passenger seats were read (state 3) or none is known (state 2); only with state
3 is an unlisted seat proven empty. The seat native is never asked about a free
seat, and a person counts only while the settled ped pool of that cut still
holds the handle. A list has at most 448 records; the farthest vehicles then
become unknown, never empty. The guest creates the exact model in the exact seat
(`CREATE_CHAR_AS_PASSENGER`) with the same allocation witness as a driver, at
most 24 passengers in all, and never touches a seat somebody else took.
People named in the list no longer count as omitted from the cut.

Police, ambulance and fire vehicles are moving traffic of the host too, with
their crews. Older relays refuse a whole cut because of one, so the host sends
them only to a relay that announced `LLV2CAPS` bit 0. This is what the host
sees, not shared law enforcement: the guest's own wanted level, its own police
and every AI decision stay local, and nothing is chased or arrested through it.
`SHARED-LAW.md` describes the separate opt-in that moves a guest's stars to the host.

## Guest's own population (`LLMP_SYNC_THIN_GUEST_POPULATION=1`)

A free-roam guest rehearses this decision without touching anything and logs
`LLMP mirror rehearsal: ready N% of … sampled frames, longest gap … ms; mostly: …`
after five seconds of continuous measurement. Interrupted windows are discarded
and the next result includes their count and longest unobserved span. This is
native readback evidence, not proof of actual screen rendering or a full shared
world. Do not enable thinning or taking on this number alone; a paired in-game
run and approval are required. `omitted` counts host members inside the claimed
region that the contract cannot show. An unknown, stale or invalid position is
conservatively counted as inside. The host's current player and driven car, plus
nearby peer replicas with an independently witnessed allocation, current body,
vehicle generation and actual seat readback, are exempt because LLN3 represents
them. A raw/recycled handle, unknown seat, or borrowed car without independent
allocation proof is not exempt. Host-driver passenger and independently witnessed
remote-driver passenger paths are checked; a failed witness does not change or
remove the game entity. The two native callback regressions can be run with
`python3 tests/host_excluded_position_frame_fixture.py` and
`python3 tests/host_peer_coverage_frame_fixture.py` using a C++20 compiler.

Off by default in both launchers until its proof is reviewed and seen in the
game; until then a guest sees the host's people and cars in addition to its own.
It acts only while every one of these is read in the
same frame: guest in free roam, outdoors, playable, no wanted level; the newest
committed cut held completely, both categories observed; its region containing
60 m around the guest (65 m to begin); every member of the cut inside those 60 m
created and read back at its place. Moving cars additionally need every seat from the exact current host roster to agree with the locally witnessed driver, passengers and empty seats, not just the placed car. A present cut with uncertain moving seats immediately withdraws the completeness proof, even during the short packet-gap grace. Then no new local people and traffic are
made, and at most three ordinary local ones per 0.7 s are removed, never on
screen, never a mission entity, player, replica, own or occupied-by-other car
(method: iv-coop `ambient_sync.cpp`). A gap longer than 500 ms, or any danger
sign at once, sets the multipliers back to 1.0. Taking a parked host car needs
the same evidence. The multiplier in force before cannot be read. If the game
unloads without another frame, nothing can be restored from here.

## Taking a parked host car (LLV1/LLV3, experimental)

`LLMP_SYNC_TAKE_HOST_CARS` remains disabled by default. The existing F12
feature asks for a parked car in the host's cut. A grant requires native
readback of an empty vehicle; passengers and foreign drivers are not evicted.
LLV1 supports a legacy grant and drive, but cannot prove the identity of a new
parked record after the old network ID retires. It never moves or rebinds a
returned local car based on model or distance. A separate mirror may appear
next to the ordinary returned car; this is explicitly incomplete.

LLV3 adds an opt-in, mutually negotiated return binding without changing the
LLV1 or LLV2 wire formats. The relay accepts exactly one claim per guest/car,
retains the original model and actual LLV2 self-driver instance, and accepts a
return only after a newer explicitly accepted raw on-foot pose. A disconnect,
invalidated seat, passenger or different driver instance is not an exit proof.
The host independently retains current native allocation identity across the
borrow and requires actual current wheel and seat metadata before TAKEN. The
returned allocation must become empty, appear as a fresh parked ID in the
host's settled cut, and match the actual current relay acknowledgement. The
relay will not revive a retired ID or accept an unrelated active record, stale
cut, conflicting mapping or old endpoint/epoch. Same-ID mappings may refresh
on a newer coherent cut only; a duplicate cannot refresh their age.

The guest holds only its original continuously witnessed allocation during a
bounded return window, defers new parked births while awaiting exact proof,
and checks the current bound snapshot before attempting rebind. It checks
identity and emptiness before each native effect. Success or failure is cached
before sending an acknowledgment so retransmission cannot repeat an effect.
If proof expires, ownership becomes uncertain, or the peer lacks capability,
no guessed rebind occurs; an exact free local car can be left ordinary, and
tracked or uncertain handles remain excluded from cleanup until a complete
pool cut proves they no longer refer to that allocation. No opt-in changes are
made by the launcher or these source tests.

Wire families (big-endian, reserved bytes zero): capability 32-byte LLV3QRY0
and 48-byte LLV3CAP0, claim 56-byte LLV3RQ00/LLV3GR00 and 64-byte LLV3ST00,
72-byte LLV3MAP0 host binding, 80-byte LLV3RET0 aged receipt, and 72-byte
LLV3ACK0 guest disposition. The claim sequence plus host, guest, relay
incarnation and epoch scope all state. The map binds original ID, new parked
ID, current relay committed revision, model and driver instance. Returning,
Bound, Applied and Failed are additional states; legacy peers cannot opt in.

Pure source tests, mock native allocation/seat/pose tests and actual isolated
Go relay/C++ client tests check this contract (including conflicting same-model
ID, stale/current cut, capability/epoch and acknowledgment replay). These do
not prove an actual GTA vehicle was rendered or returned in either game.
The feature must remain off until a separately approved paired live test
verifies the real car, both player views and safe cleanup; even with the
protocol a failed or uncertain return can leave duplicate-looking ordinary
cars. The complete shared world and story are not implied by these tests.

Occupied cars are refused; riding along with a remote driver stays the
existing F12 passenger path. Request/OK/taken from crmntt/gta-iv-coop
`vehicles.inl` @ `74fae3e` (GPL-3.0); boarding event from iv-coop `puppet.cpp`
@ `c81bc1e` (MIT).
