# LAN shared-overlap next-candidate acceptance (not enabled)

The Windows native adapter now invalidates **host ambient observation
metadata** across own host/epoch changes and unobserved native frames.
It keeps the local ID serial sequence and forgets only tracked pedestrian
and vehicle metadata, cached outgoing records, traffic samples and scan
cadence. This does not alter population density, destroy any native entity,
broaden an opt-in, or enable shared-world gameplay. A new host identity
also invalidates old caches. This is a legacy LLW1 receiver/publisher
lifecycle correction, not an LLW2 protocol implementation.

The matched Windows/Mac avatar fix is an earlier prerequisite; it substitutes
a documented stock ordinary multiplayer proxy when the remote story model
cannot safely be instantiated through ordinary CREATE_CHAR. The actual
story character, save, advertised model, host permissions and relay
authority are not changed.

## Narrow Windows legacy sample refinement (not a complete cut)

The separate next candidate only narrows existing experimental LLW1 host
sampling: a verified local exterior/free-roam/control phase, fresh matching
nearby on-foot peer pose/body sample, ordinary civilian model and candidate
within 60 m of both local host and that fresh peer. The existing wire has
**no peer interior/exterior field**; the peer observation is not proof they
are outdoors. Source-pinned mission/human/seat classifiers, tracked player,
objective, ambient and zombie exclusions, finite readbacks and same-handle
model/pose rechecks immediately before metadata registration reject obvious
misattribution. The repeat pose check (1 m tolerance) is not proof of exact
allocation identity. The one-candidate-per-cell legacy scan is still
incomplete, can miss live entities and retains only its existing legacy
miss/expiry semantics. A zero selection is not an authoritative empty cut.
The log explicitly says incomplete and does not claim full observation.
No guest suppression, ordinary/foreign entity mutation, LLW2 publishing or
broadened ambient flag is introduced.

The exact generated Windows fixture
`tests/windows_ambient_sampling_guard_fixture.py` uses fake native readback,
one unused local UDP socket for real metadata ID tracking, and checks old
admission of protected/unverified candidates against the narrowed sampling
path. It exercises missing mission/human classifications, changed model/pose,
known objective and peer/ambient replicas, stale/far peer and local unsafe
phase. No real world, renderer or game effects are tested.

## Independent read-only lifetime/completeness research boundary

The exact MIT CE upstream's
[player slot implementation](https://github.com/DanOSG/iv-coop/blob/c81bc1e01d70d6a92242d4b91237d253c4058317/src/game/player_slots.cpp)
resolves a ped script handle into its engine object; that is neither a
complete ped/vehicle enumerator nor a lifetime provider. The upstream
[ambient adapter](https://github.com/DanOSG/iv-coop/blob/c81bc1e01d70d6a92242d4b91237d253c4058317/src/sync/ambient_sync.cpp)
uses bounded random area queries with mission/human classifiers and cannot
certify pool absence. The reviewed third-party CE sources listed in the
[allocation witness notes](../tools/windows-community-allocation/README.md)
have pool flags and creation/deletion lookup leads, not an independently
proved allocator-retirement observer. No new offsets or code copied.

A candidate read-only observer can be reviewed before any actual LLW2
upload, only with a separately authorized exact CE binary and disposable
profile:

* Prove lawful exact executable version/x86/digest and exact engine source/
  function provenance. Verify both ped and vehicle pool layout, bounds and
  entry access, lookup semantics, world/streaming membership, and actual
  serialization of read-only observation versus allocation/destruction.
  Merely observing a main-script WAIT is not a proof no engine worker can
  mutate the pool. Do not dereference unknown guessed addresses.
* Require independent actual allocation/retirement events or an independently
  verified engine-owned weak-reference/generation carrier. Observe naturally
  occurring allocation, disappearance and same raw handle/address reuse
  without modifying the engine pool, injecting a forced wrap, deleting
  NPCs or changing normal saves. A candidate token must differ on independently
  observed reuse, and unknown retirement remains unknown. The finite flag,
  pointer and model/position alone are insufficient.
* During the bounded proposed exterior overlap observation, prove that **all**
  relevant live slots were enumerated and qualified, with no capacity overflow,
  failed readback, unknown classification, omitted streaming region or
  unobserved allocation/retirement between start and end of the cut. A
  verified engine lifecycle/serialization boundary is required; equal
  start/end flags can hide ABA reuse. Any such uncertainty leaves the
  producer unavailable; no truncation or synthesized empty cut.
* The observer reports only fixed counts/category statuses and approved
  digests while raw handles/addresses/traces remain local. A positive
  read-only observation is not guest mutation/retirement proof. Use the
  separate allocation witness and actual guest-local controlled proxy
  acceptance below before a production effect.
* Density ownership is likewise unproved. The pinned upstream has
  density setters (and restores hardcoded 1.0) but no verified prior-value
  getter or exclusive engine ownership. An eventual disposable-account
  observer may trace the existing native setter calls without changing the
  calls/arguments to investigate script ownership transitions, but script
  observations alone do not establish current density or cover internal
  engine writes. No suppression or default-value restoration until exact
  reversible ownership/readback is independently verified.

## Staged actual local test, with an authorized operator

Use only a separately prepared, disposable standard local Windows user
and an independently approved isolated Mac profile, with legitimate
supported game copies, no ordinary campaign save, and independently checked
cloud/save isolation. Private LAN test relay only, correct matching
build/adapter digests, no public Community or registration changes. Keep
raw captures, profile paths, player identities and local addresses private.
A portable fixture, relay ACK, or valid native handle is not evidence of
visible gameplay.

1. **Peer visual acceptance first.** On both machines enter the same safe
   ordinary outdoor freeroam area, face each other from a measured nearby
   location, observe each other's standing and movement proxy in the actual
   rendered game. Compare the selected same peer and reciprocal pose (not
   just map markers or text). Leave/rejoin and confirm a fresh session
   recreates it without a crash. The pinned native `IS_CHAR_ON_SCREEN`
   (0x59471B11 in the MIT upstream ambient adapter) can be sampled as
   a useful camera/screen classification; it does not certify visible
   drawable pixels. Keep the existing narrow draw-copy guard installed.
   Abort on sustained render guard flood, invisible peer, duplicate,
   unexpected local player/seat/save effect, or crash.

2. **Read-only shared overlap observations.** For the proposed bounded
   host-authority snapshot mode, do not modify local population. A relay
   must explicitly correlate its serving incarnation, host identity,
   epoch, current request and fully committed snapshot. Both adapters
   must positively know the same authority and healthy outdoor peer
   poses. Start with one ordinary civilian pedestrian and one empty
   parked civilian vehicle in a small overlap between both players.
   Observations refer to host-generation entity IDs and model/position,
   never foreign engine handles. A source-derived candidate overlap is
   60 m from both host and guest; with a conservative separate exit
   threshold, never infer coverage outside the overlap. Unknown native
   observation, active/pending story, interior, camera/scene uncertainty,
   disconnect, stale or mismatched epoch, permission loss or unsupported
   relay must produce no new publication. Record only redacted count/
   authority categories. Compare complete snapshot/explicit empty and
   epoch-correct IDs, not visually uniform local population.

3. **Incremental actual controlled proxy presentation, later only.** After
   separately reviewed native creation and retirement proof on both
   platforms, witness only the controlled host civilian and unoccupied
   vehicle proxies (one each, valid ordinary model, no player/mission/
   emergency/adopted object). Show in both actual clients: host position/
   motion and matched guest proxy, no duplicate or unrelated object
   change, explicit retirement when the host removes the fixture from the
   snapshot, and independent proof of only the corresponding guest-local
   allocation retirement. Repeat with delayed/partial/duplicate snapshot,
   authority change and network loss; no old generation mutation or
   replacement until cleanup proof. No deletion of ordinary local or
   foreign game entities. If native ownership/retirement cannot be proved,
   refuse native object changes; retain obligations until documented actual
   disposable-game process teardown. Do not substitute fake "players"
   or overlay screenshots for this test.

4. **Population suppression/restore is separate, not needed above.** Do not
   set density or blanket-prune local population to hide duplicate ambient.
   A future opt-in density feature would need an exact engine ownership/
   restoration witness, verified previous values with script/mission
   changes, bounded overlap, and actual failure/exit/reconnect restoration
   on disposable accounts, including native unavailability. Never write
   a guessed default or apply a global population change on the owner's
   ordinary story session. Until that proof exists, local NPCs/cars outside
   the isolated shared observations may differ and the UI must say so.

The other platform/relay agents are reviewing a proposed separate LLW2
complete-snapshot contract; this Windows patch allocates no new wire ID or
packet, and does not send LLW2. Legacy LLW1 remains unchanged. Run the exact
generated Windows fixture with a C++20 compiler and the clean pinned
iv-coop source:

```sh
python3 tests/windows_ambient_host_scope_fixture.py /path/to/clean/iv-coop
```

The fixture opens an unused loopback UDP socket solely for the real local
ID tracker, sends no packets, and exercises synthetic observations in the
actual generated host gate. It shows serial freshness and metadata
invalidation only; no live native world/game/visibility/cleanup proof.
