# Host permissions (LLA1 v1, LibertyLink 1.0 development)

The host settings page in F10 lets the host grant and revoke individual trainer capabilities, with a default permission mask plus overrides for each registered peer. Guests see their own current permissions. Default is deny, including host until explicitly enabled. Select an individual player to set or inherit rights. Changes are visible only after authoritative relay state is observed. A UDP send is not confirmation: the client permits only one permission edit at a time until the requested configured state is observed, at a strictly newer revision. Polls continue while an edit is pending; after two seconds the outcome is unconfirmed and further mask edits stay locked. A delayed old-revision heartbeat or unrelated newer revision cannot unlock the editor. A matching later revision can confirm the write. A strictly newer story epoch permanently invalidates the prior mutation; once the same host receives a matching new-epoch ACL snapshot with a newer relay revision, the obsolete edit is retired (not confirmed) and editing can resume. Missing authority, a story-only edge or an unrelated same-epoch snapshot cannot unlock the editor. Otherwise reconnect for a fresh authoritative snapshot. No-op edits are not sent. This prevents stale-mask toggles from replacing earlier grants after lost or delayed responses. The actual trainer action gates are a separate adapter integration step; the presence of the menu and relay protocol alone does not mean all cheat actions are enabled.

Initial bounded scope:
- bit 1: heal/armour on one's own local player
- bit 2: repair/clean/stop one's own locally driven vehicle, not a remote visual replica
- bit 4: equip unarmed without granting inventory

Persistent money, weapons, world time/weather, traffic, NPC spawning, teleport, god mode, mass effects and persistent changes remain offline-only until specifically designed and verified. Effective rights are zero during any host mission or active online race, regardless of configuration, and must also be gated by the client's current local mission and safe actor state. Overrides are removed on disconnect, reset on new host, and not persisted to saves. A missing, old, mismatched or unsupported protocol grants nothing. Host authority uses the existing bound registered host endpoint and story epoch; this remains a trusted LAN cooperative protocol, **not server anti-cheat or Internet authentication**. The server cannot prevent a deliberately modified game client from executing arbitrary local commands.

## Wire

128-byte UDP requests (big endian):
- 0..7 LLA1UP00; version 1 at 8; action at 9 (0 poll, 1 configure default, 2 set per-player override, 3 clear override).
- 10..11 rights mask; 12..19 registered requester ID; 20..23 nonzero monotonic sequence; 24..27 host story epoch; 28..35 target peer ID (0 for poll/default). Rest zero.
- Relay validates source endpoint, registered peer, current epoch, host authority for mutations, supported mask, target presence, independent sequence/rate limits. Poll doesn't change config.

128-byte response LLA1DN00: version 8, suspended flag 9, supported mask 10, default 12, effective recipient rights 14, host ID 16, story epoch 24, revision 28, recipient ID 32, row count 40. Four bounded rows at 64..127, each 16 bytes: u64 peer ID, u16 configured, u16 effective, override flag byte, three reserved bytes. The client matches recipient, current host/epoch and freshness, rejecting malformed frames, older revisions, and conflicting same-revision policy (roster-only additions/removals are permitted). The relay pushes changed permissions to already negotiated, live endpoints immediately; periodic polls remain the recovery mechanism for lost UDP messages. The native menu has no raw endpoint or actor handle write path. Requests never transfer saves.

Tests: Go race suite validates authority, spoofing, replay, mask bounds, per-player zero override and inheritance, epoch transitions, race/mission suspension and actual UDP grant/suspension. Native C++ fixture compiles Mac and Windows, drives actual F10 navigation with a Go relay, checks host default grant, per-player grant, withheld-receive stale-mask regression, authoritative confirmation/timeout, same-revision contradiction, mission/race suspension, revocation, and new-host reconnect. Live in-game trainer interaction is pending.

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
