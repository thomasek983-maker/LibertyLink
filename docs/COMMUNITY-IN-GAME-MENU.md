# Community in-game menu — CID2 presentation fixture

This **opt-in test-only** presentation is separate from the LAN/story F10
menu. It does not install a GTA keyboard hook, expose Community to the real
game, or grant a player trainer/host privileges. It uses the same normalized
rectangle and native text callback convention as the existing F10 renderer;
the graphite/green style and four stable tabs are implemented in the actual
C++ draw path, not an HTML mockup.

## Controls

- F10: open/close; opening against an admitted fixture loads the server ledger.
- Left/right: Overview / Activities / Apartments / Garages.
- Up/down: select; the list scrolls for a full catalog.
- Enter: open a tab, refresh, review an allowed request; all mutations require
  a second explicit confirmation (Cancel is initially selected).
- Backspace: cancel confirmation, return to Overview, or close from Overview.

The header explicitly says `FIXTURE ONLY / Not live gameplay`. Overview shows
virtual points/completions, property ownership and equal-player access.
Activities show actual server route IDs, kinds, duration limits, checkpoints,
descriptive points and active/last-result state. A running activity only offers
abort; another activity cannot be started until the server confirms no active
activity. Apartments and Garages expose only real catalog entries, availability,
current virtual ownership and virtual capacity. They do not create physical
houses, vehicles, markers, weapons, money or GTA objectives. All details are
snapshots, not animated/fabricated live gameplay counters. Czech and English
copy is available via the explicit presentation language setting.

## Owner contract

Include `game-client/community_menu.h` only with
`LLCT1_NATIVE_DOMAIN_FIXTURE` defined. This fixture owns a single
`llct1::domain::ui::Menu`. Supply an authenticated CID2 `Key` from the owning
fixture transport using `admit(key,monotonicMs)`. There are no paths, addresses,
account IDs, raw JSON, arbitrary requests or identity controls in this object.
Do not derive an admission from a LAN session or let gameplay input supply
a key. The trusted owner must invalidate the old admission on identity or
coordinator changes; never deliver old admissions from untrusted data. A
repeated or lower generation in the same epoch cannot reopen a closed menu.

Each frame call `frame(monotonicMs,keys,rect,text)`, including while hidden.
`Keys` contains already edge-detected key presses (not held-key state).
The draw callback signatures are identical to the shared F10 renderer. Consume
`take_command()` at most once; it returns an optional typed Request (exact
generation and Command), already accepted by the existing MenuState. The
owner serializes one outstanding D/d exchange on CID2 and continues required
P/T exchanges independently. Supply `accept(request.key,replyBytes,monotonicMs)`
only for the exact taken request. On timeout, send failure, invalid P/T,
disconnect, identity loss or stop call `disconnect(key)` immediately. Never
attempt automatic retransmission. The presentation does not own sockets or
a scheduler and cannot itself guarantee delivery of a disconnect callback.

Refresh reads Properties, Catalog, Activities, Status, and Profile serially.
Only a complete set is usable, and mutation controls expire 15 seconds after
the **first** read was issued. Expired or partial views cannot submit changes.
Explicit selection is bound to the previous rendered row, typed ID, operation
and revision; moving and pressing Enter together does not submit. The server
still decides whether a claim, release, start or abort is allowed. A confirmed
mutation triggers **read-only** refresh; a definitive rejection needs explicit
refresh and review. A malformed, uncertain, disconnected or unavailable
mutation closes the view and requires a new admission with fresh server data.
No automatic mutation replay occurs even if a server commit actually happened.
The presentation never displays the internal ownership ID. It has no separate
account store and no reward/completion authority.

## Verified fixture

```sh
c++ -std=c++20 -Wall -Wextra -Werror tests/community_menu_test.cpp -o /tmp/ll-community-menu-test
/tmp/ll-community-menu-test
```

The test drives the C++ frame function with synthetic keyboard edges and real
rectangle/text callbacks, checking screen coordinates and visible strings,
then feeds actual typed wire frames through MenuState. It verifies navigation,
all five read opcodes, claim/release for both properties, start/abort, unavailable
and active-state gates, confirmation/cancel, no duplicate send while hidden,
freshness including slow first-to-last refresh, list scrolling at max size,
wrong generation, malformed and mismatched mutation replies, conflict,
uncertain outcome, reconnect and Czech text. No network, real credentials, game
files or native game calls are involved. The existing CID2 IPC fixture remains
separate.

Still required before production: exact Windows/macOS renderer and input
integration, actual worker scheduling and transport ownership, real admission
and identity verification, real GTA play/coordinates/checkpoint evidence,
save isolation/permissions tests, real visual QA and platform builds. Do not
enable Community gameplay or advertise these virtual ledger controls as a
production game feature based solely on this fixture.


## Real disposable control-plane round trip (still not GTA)

The shared test-only `tests/community_native_domain_fixture/rendered_menu_fixture.h`
now drives the exact C++ `Menu::frame`/draw/confirmation code from real
server-provided CID2 replies through the existing transport owner. It does
not supply arbitrary user credentials, commands outside the rendered rows,
physical activity witnesses or synthetic success replies. A separate fresh
fixture account claims and releases a virtual apartment, claims/transfers/
releases a virtual garage, receives actual server conflict for a taxi start
without trusted native evidence, explicitly refreshes, and retains zero
points/completions. Ownership IDs are never rendered. The Linux explicit
loopback TCP test against the actual C#/Go TLS/Node/SQLite stack passed; its
hosted Unix PID, actual Windows named-pipe and Apple inherited-socket/Network
variants have separate acceptance checks. The production menu and native game
remain unchanged and Community stays disabled.

The actual Apple rendered fixture exposed a freshness mismatch: five paced
reads could age the property snapshot past the existing 2s transport mutation
guard even while the menu's 15s display snapshot was valid. The fixture owner
now refreshes only the relevant read-only prerequisites immediately before
an already-confirmed property or start command, compares the full old and new
views, and submits the original command once through the same strict 2s
mutation/1.5s pose/revision/key gates. A changed revision, ownership, catalog,
route or activity results in a conflict, not a replay or relaxed authority.
The worker never invents a fresh pose. Abort remains on the original gate
because no immutable attempt identity is available in this fixture wire.
Controlled-clock Swift tests verify unchanged confirmation, changed revision,
and changed availability, including zero mutation writes on conflict.

[Actual Windows x86 current-user/PID named pipe and Linux peer PID/UID,
rendered C++ menu and TLS verification](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51973699240)
passed. The actual Apple Network/Security and inherited native CID2 socket
round trip also passed after the strict read-only revalidation correction
[run 51974843660](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51974843660),
including wrong certificate/account refusal, virtual ownership persistence,
release and transfer, and zero reward ledger. All three are disposable
control-plane fixtures; not physical apartments, vehicles, jobs, a real
game process, public entry, or a release. The product QA artifacts remain
exact source 8499b0ee, not this later fixture source.
