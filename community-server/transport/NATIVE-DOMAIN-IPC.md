# CID2 typed native domain fixture

This is an **opt-in test boundary**, not a production worker, gameplay
release or verified game launch. The existing launcher generation-aware
transport owns TLS, account binding, all D/d schema parsing and sequencing.
The native side never receives bearer/ticket/binding/account/profile
identifiers, JSON, arbitrary actions, URLs, privilege flags, native effects,
reward authority, raw job coordinates, or game handles. All display points
and vehicle ownership are virtual ledger data only.

The ordinary CIP1 and CIP2 greetings and P/S and P/T exchanges are unchanged.
CID2 is available only when the dedicated fixture explicitly asks for a shared
generation transport, constructs `CommunityNativePipe(...,domainFixture:true)`
and the separate native fixture defines `LLCT1_NATIVE_DOMAIN_FIXTURE`.
Production native builds reject CID2 even if asked to connect. Current named
pipe security is unchanged: Windows CurrentUserOnly, pinned child process
handle/PID/session and native verification of exact launcher PID. No real game
PID/profile or worker has been admitted.

## Wire

Greeting: ASCII **CID2** + server epoch (16 bytes) + unsigned generation
(u64 BE), same exact generation as CIP2. No implicit downgrade. P (12 bytes
xyz:f32 BE) / T and Q remain identical; D is a local typed menu command only.
Wait for each response before sending another operation. Perform P/T regularly;
the managed shared underlying session requires a recent T and never opens a
second account connection just for a command.

D request: `D + length:u16 BE + opcode:u8 + typed arguments`, total body
1–89 bytes, same typed grammar as [DOMAIN-WIRE.md](DOMAIN-WIRE.md).
The managed bridge independently validates lengths, opcode and ASCII IDs, then
dispatches exclusively to the existing typed CommunityTransport methods.
No JSON or untrusted identity data is forwarded from native. Invalid or
unsupported commands close the transport; local view/revision preconditions
must be refreshed before mutation. No retry on loss or uncertainty.

Domain response: `d + opcode:u8 + status:u16 BE + length:u16 BE + exact
epoch[16] + generation:u64 BE + typed payload`. Header exactly 30 bytes,
body max 24576 bytes; error status has zero body, no service error text.
Success status 200 requires the typed body below and full consumption;
unknown op/status, stale epoch/generation, malformed lengths or values fail
closed.

Every ID below is length:u8 + ASCII bytes, respecting DOMAIN-WIRE ID class.
Booleans exactly u8 0/1; counts and numbers unsigned big endian. Deliberately
omit raw configured labels, game coordinates and ledger run IDs from native
IPC. UI may render safe internal IDs or locally mapped display names.

- **Properties** (op 1,3,4,5,6,12): revision:u64 (<=9007199254740990),
  apartment present:u8, if present catalogID + ownershipID; garage same plus
  capacity:u8 (0 means former unavailable catalog entry, otherwise 1–16);
  virtual vehicle count:u8 (0–16). Successful mutation requires exact revision
  increment and expected claim/release/transfer result, not a physical effect.
  Transfer requires the exact existing ownership ID and target catalog ID,
  fresh property/catalog views and explicit confirmation. The bridge checks
  that the returned token rotated, target and revision match, every virtual
  vehicle and apartment are retained and capacity fits. Native verifies the
  projected count; a garage with vehicles cannot be released. A lost or 503
  transfer response invalidates the view without retry.
- **Catalog** (op 2): apartment group count:u16 (<=128) + repeated catalogID,
  available:u8; garage group same plus capacity:u8 (1–16); model group count
  and IDs only. Reject duplicate IDs.
- **Routes** (7): count:u16 (<=128); routeID, kind:u8 (Taxi=1, Cargo=2,
  Race=3, CheckpointSprint=4), timeLimitMs:u32, descriptive points:u32,
  checkpointCount:u8 (2–16). No coordinates or reward mutation.
- **Activity status** (8,10,11): state:u8 (0 inactive; 1 active + routeID,
  kind:u8, nextCheckpoint:u8, count:u8, remainingMs:u32; 2 ended +
  endStatus:u8). End codes 1 sample gap, 2 expired, 3 not credited, 4 unsafe
  or stale, 5 vehicle/role changed, 6 movement discontinuity, 7 aborted,
  8 adapter invalidated, 9 disconnected, 10 completed. Completed adds
  routeID, kind:u8, descriptive points:u32, elapsedMs:u32. No native
  authority or effect. Raw P cannot start/complete jobs without independent
  evidence.
- **Profile** (9): descriptive total points:u32, completions:u16,
  best count:u16 (<=completions <=2048). The managed layer retains detailed
  per-route ledger history; native only gets the summary.

`domain::MenuState` is a pure, isolated C++ presentation state, not rendered
in the real game yet. It binds the exact generation, allows one explicit
pending command, requires fresh catalog/property/activity views, invalidates
prerequisites before a mutation, and drops all state after malformed/uncertain
responses. Never reuse this menu for a new admission. A future worker must
clear it on any P/T failure, unsafe frame, identity change, disconnect or
coordinator stop. The current fixture-only pipe exchange itself rejects a
menu from another generation before writing anything. No automatic command
retry or synthetic completion exists.

## Tests

Portable codec and display-state tests:

```sh
c++ -std=c++20 -Wall -Wextra -Werror tests/community_native_domain_test.cpp -o /tmp/ll-domain-codec
/tmp/ll-domain-codec
```

Actual disposable C++ process -> managed fixture -> generation-aware TLS ->
Node Entry/domain and temporary SQLite. On ephemeral hosted Windows only, the
entry point first requires the separate real file-backed `verify_domain.py`
TLS suite (including transfer, lost committed response, revocation, and issuer
restart persistence), then uses SQLite `:memory:` for the PID-bound fixture.
This separates filesystem commit latency from the unchanged managed 500ms
identity/timing boundary. Linux retains the combined file-backed fixture.
Neither the production database nor its durability settings change. A positive
fixture still does not establish a Windows disk-backed 500ms latency bound,
real game admission or gameplay.

```sh
c++ -std=c++20 -Wall -Wextra -Werror tests/community_native_domain_fixture/native.cpp -o /tmp/ll-domain-child
dotnet build tests/community_native_domain_fixture/Fixture.csproj -c Release -o /tmp/ll-domain-managed
(cd community-server/transport && go build -o /tmp/ll-domain-lct1 .)
python3 community-server/transport/verify-native-domain-ipc.py /tmp/ll-domain-lct1 /tmp/ll-domain-managed/Fixture.dll /tmp/ll-domain-child
```

Default local Unix socket fixture checks peer UID/PID both directions. In a
sandbox where AF_UNIX creation is denied, pass the explicit `--tcp` option for
the disposable loopback TCP fixture. It exercises exactly the same framing
and generation-bound typed dispatcher but **does not** establish OS peer
identity. Neither variant claims actual Windows process identity or GTA.
No native child environment includes an account/service credential.
Fixture cases include virtual catalog/claim, cross-account occupied property,
fresh admission rotation/persistence, uncertain committed transfer IPC reply (refresh
shows exactly one mutation), revoked account, local identity change, malformed
command, no reward from raw P. Legacy and existing generation fixtures remain.

An explicit isolated Windows harness is also supplied as source:
`tests/community_native_domain_fixture/windows-native.cpp` builds the real
named-pipe child with the fixture macro. Start the managed fixture with
`<issuer-api-port> <lct1-port> <native-child.exe> <disposable-dir> --windows-pipe`
only against independently provisioned temporary fixture Node/Go TLS services
and temporary trusted loopback certificate. It exercises actual Windows
CurrentUserOnly pipe, valid child and refused wrong PID; do not install test
certificates on a user's normal machine. The Python harness now supports
`--windows-pipe` **only** on an ephemeral GitHub-hosted runner: it generates a
unique one-day loopback certificate, installs and removes only that exact
fixture root, starts disposable Node/Go, runs the matched native child and
cleans up. The hosted Windows named-pipe fixture passed on the actual Windows runner
in workflow run 51952831850, job 160628352907, against source 0821689f (exact
launcher/child PID guards, including wrong-PID refusal). A later static test
failed on Windows text encoding, not the pipe; native ASI/package and actual
GTA gameplay remain separate. The fixture still cannot authorize a game PID
or physical effects. The real game F10 menu, main-frame scheduling, Mac equivalent, actual
save/cloud isolation and genuine GTA world acceptance are still outstanding.
