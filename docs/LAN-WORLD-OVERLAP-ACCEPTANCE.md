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
