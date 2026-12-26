# Host permissions (LLA1 v1/v2, LibertyLink 1.0 development)

The host settings page in F10 lets the host grant and revoke individual trainer capabilities, with a default permission mask plus overrides for each registered peer. Guests see their own current permissions. Default is deny, including host until explicitly enabled. Select an individual player to set or inherit rights. Changes are visible only after authoritative relay state is observed. A UDP send is not confirmation: only a strictly newer revision with the requested policy confirms a mutating edit. A delayed pre-write heartbeat cannot unlock the editor, even after the two-second confirmation timeout. Polls continue while a write is unresolved. The host can explicitly retry only the exact original command/mask/target while the baseline revision is still current; a newer conflicting revision disables that retry. No recomputed full-mask edit is allowed while the same authority's write is unresolved. Wait for a matching newer revision or explicitly reconnect; a new authoritative host/epoch cannot accept the prior edit. An already observed identical policy is a no-op, not an unresolved write. This protects the existing single-host LAN authority; it is not a new server-side compare-and-swap protocol. The actual trainer action gates are a separate adapter integration step; the presence of the menu and relay protocol alone does not mean all cheat actions are enabled.

The F10 presentation distinguishes configured grant, effective relay/session rights and paused trainer state. A matching newer relay-incarnation witness avoids carrying stale authority across an actual relay restart; no change grants access during a mission or race.

Initial bounded scope:
- bit 1: heal/armour on one's own local player
- bit 2: repair/clean/stop one's own locally driven vehicle, not a remote visual replica
- bit 4: equip unarmed without granting inventory
- bit 8 (v2 only): peer-visible appearance selection; no local model replacement or save write.

Persistent money, weapons, world time/weather, traffic, NPC spawning, teleport, god mode, mass effects and persistent changes remain offline-only until specifically designed and verified. Effective rights are zero during any host mission or active online race, regardless of configuration, and must also be gated by the client's current local mission and safe actor state. Overrides are removed on disconnect, reset on new host, and not persisted to saves. A missing, old, mismatched or unsupported protocol grants nothing. Host authority uses the existing bound registered host endpoint and story epoch; this remains a trusted LAN cooperative protocol, **not server anti-cheat or Internet authentication**. The server cannot prevent a deliberately modified game client from executing arbitrary local commands.

## Wire

128-byte UDP requests (big endian):
- 0..7 LLA1UP00; version 1 or 2 at 8; action at 9 (0 poll, 1 configure default, 2 set per-player override, 3 clear override).
- 10..11 rights mask; 12..19 registered requester ID; 20..23 nonzero monotonic sequence; 24..27 host story epoch; 28..35 target peer ID (0 for poll/default). Rest zero.
- Relay validates source endpoint, registered peer, current epoch, host authority for mutations, supported mask, target presence, independent sequence/rate limits. Poll doesn't change config.

128-byte response LLA1DN00: version 8, suspended flag 9, supported mask 10, default 12, effective recipient rights 14, host ID 16, story epoch 24, revision 28, recipient ID 32, row count 40. Four bounded rows at 64..127, each 16 bytes: u64 peer ID, u16 configured, u16 effective, override flag byte, three reserved bytes. The client matches recipient, current host/epoch and freshness, rejecting malformed frames, older revisions, and conflicting same-revision policy (roster-only additions/removals are permitted). The relay pushes changed permissions to already negotiated, live endpoints immediately using each recipient's last negotiated wire version (v1 masks bit 8); periodic polls remain the recovery mechanism for lost UDP messages. The native menu has no raw endpoint or actor handle write path. Requests never transfer saves.

Tests: Go race suite validates authority, spoofing, replay, mask bounds, per-player zero override and inheritance, epoch transitions, race/mission suspension and actual UDP grant/suspension. Native C++ fixture compiles Mac and Windows, drives actual F10 navigation with a Go relay, checks host default grant, per-player grant, withheld-receive stale-mask regression, authoritative confirmation/timeout, same-revision contradiction, mission/race suspension, revocation, and new-host reconnect. Live in-game trainer interaction is pending.

The loopback-only C++ fixture `tests/acl_delayed_revision_test.cpp` uses the real native Client and fixed wire packets to drop replies, deliver an older heartbeat after the write, exercise exact retry, late and timely newer confirmation, conflicting newer revision, the new epoch, and v1/v2 response masks including Avatar. No game is launched.
Delayed-reply regression: compile `tests/host_permissions_client_test.cpp` as
C++20 and build the Go `dedicated-server` relay. Run

```sh
python3 tests/verify_acl_delayed.py /path/to/relay /path/to/host_permissions_client_test
```

The disposable loopback proxy withholds newer host ACL responses and injects
the unchanged earlier heartbeat 1.8 seconds after the first real mutation.
After the write timeout, it verifies that the old mask is still fresh, but
both the C++ client and F10 are locked; a subsequent matching relay revision
restores editing. No LAN broadcasts, actual game process, or real saved data
are used.

A rapid restart of an updated LAN relay now causes the client to retire the old network identity on a fresh changed LLR1 incarnation receipt (see [host story status](HOST-STORY-STATUS.md)). Cached grants and unconfirmed edits are cleared, never rolled forward into the new relay. Host/guest can renegotiate permissions from the new default-deny state.

Epoch recovery regression: build `tests/relay_acl_epoch_recovery_integration.cpp` with C++20, then run `python3 tests/verify_acl_epoch_recovery.py RELAY_BINARY CLIENT_FIXTURE`. The disposable proxy drops a real permission mutation, verifies same-epoch timeout stays locked, replays the obsolete request only after the actual Go relay moves to a new story epoch, and checks that the same native host can configure and revoke permissions without reconnecting. During the mission the effective mask stays zero.
