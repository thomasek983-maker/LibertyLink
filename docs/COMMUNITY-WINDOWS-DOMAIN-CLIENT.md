# Windows managed Community domain consumer (loopback fixture)

The original domain-only C# client uses the generation LCT1 D/d transport, not public gameplay.
It is an **explicit domain-only fixture** selected by
`Launcher.CreateCommunityDomainFixture()`, which captures the current signed-in
launcher identity and scope exactly as the existing Community transport does.
It joins only the existing fixed loopback TLS 1.3 endpoint. No remote endpoint,
production config, registration, native operation, UI/Play path or fallback is
introduced. Legacy and generation P/T clients cannot send domain commands;
the domain-only instance cannot send poses or claim a native IPC pipe.

The consumer exposes only typed property state/catalog/claim/release and
activity catalog/status/profile/start/abort functions. It validates IDs,
revisions, bounded typed responses (including nested fields and duplicate
or unknown fields), and request-specific success semantics. No raw action
string, account/binding/profile identity, coordinates, privileged operations,
evidence, reward request or arbitrary JSON is accepted or exposed. Catalog
coordinates and points are server-provided descriptions; property/vehicle
records are virtual entitlements only (`NativeEffects` is false).

Every stream exchange is serialized by the existing transport gate.
The domain-only session never interleaves P/T or IPC. It waits at least
275 ms after each response (retained across explicit reconnect), and checks
the captured identity before writing and after reading. It never renews
leases via domain reads. Valid error responses are a typed status and null
value; malformed data, timeout or lost stream interrupt the connection.

Before property edits, callers must have the last validated revision, and
before starting or aborting an activity they must have read its status.
Successful mutations return authoritative typed state. Failed or uncertain
mutations invalidate that knowledge. A reconnect always resets those views.
Never reissue a lost mutation: reconnect explicitly, refresh durable state,
and make a new explicit user action if still necessary. The domain service
can commit before a lost response. No operation tries another wire mode.

## Disposable verification (Linux managed client)

From the repository root with .NET 8, Node 24, Go and OpenSSL:

```sh
(cd community-server/transport && go build -race -o /tmp/lct1-domain .)
python3 community-server/transport/verify-windows-domain-client.py /tmp/lct1-domain
python3 community-server/transport/verify-windows-client.py /tmp/lct1-domain
python3 community-server/transport/verify-generation-windows-client.py
```

The domain fixture uses the actual C# launcher HTTPS account/entry callback
via a local TLS edge, real Node/SQLite issuer and domain service, actual Go
TLS transport with enabled/disabled domain instances, temporary generated
accounts/certificate and isolated process trust. Multi-account ownership and
revision checks, reconnect refresh, revocation, concurrent serialized reads,
catalog/status/profile, denied untrusted activity start, and malformed reply
rejection are exercised. A synthetic TLS failure fixture simulates a committed
claim with lost reply and asserts that reconnect refreshes before any next
mutation. No trust store changes, live accounts, native GTA, cloud, or game
saves. Existing managed legacy and generation fixtures still run unchanged.

## One authenticated generation for Windows test traffic

The separate `Launcher.CreateCommunitySharedFixture()` opts in to a single
loopback generation. A claimed CIP2 child retains its key until teardown.
Reconnecting in place is forbidden. The launcher can send a typed domain
command after a successful P/T exchange within 750 ms. The position channel
carries only positions and peer snapshots. It cannot request domain actions.
A recent snapshot is a scheduling check only. The issuer still owns identity,
entitlements and activity authorization. Untrusted P never proves checkpoints.

One pending D is allowed. Its 275 ms rate wait leaves the stream available to P.
A shared D exchange has a 500 ms budget after acquiring the stream. A lost
response interrupts both paths. Never replay an uncertain mutation. Close the
child, obtain a fresh admission after the old lease ends, then refresh state.
The standalone domain and position modes keep their previous restrictions.

The domain verification command above exercises the real launcher account
callback, Node/SQLite, Go TLS, managed pipe position handler and exact CIP2
peer bytes with two accounts. It checks seven sequential P samples on the
same generation across apartment and garage claims, a taxi catalog read,
denied untrusted start, stale frame rejection and revocation. It calls the
payload handler directly. It cannot verify Windows process identity, an OS
named pipe, native frame scheduling or a legitimate GTA runtime on Linux.
The primary Tauri dashboard still has no Community Play path.

## Required device evidence before allowing native effects

1. Follow [the Windows disposable profile observer](../tools/windows-community-acceptance/README.md).
   Require a legitimate matched game and ASI, separate standard account,
   zero protected campaign accesses and verified cloud/helper isolation
   across normal exit, disconnect and crash. Stop on any uncertainty.
2. Verify actual child PID and session checks, a wrong PID refusal, one
   generation across seven P/T exchanges interleaved with the D requests,
   and termination of both channels on logout. A new child must not inherit
   the old generation or an outstanding mutation.
3. The current Win32 callbacks can only check model and proximity.
   `ReplicaSet` rejects this backend before creation. A reviewed backend
   must mint an engine allocation lifetime at creation and revalidate the
   handle and lifetime inside move and delete on the script thread. A
   counter kept only in a side table cannot detect external reuse.
   Require one local replica per peer and zero remaining after disconnect
   on the first safe frame. Force same-handle, same-model, same-position
   replacement and require zero writes/deletes against the replacement.
   Exercise this contract locally with `tests/community_generation_replicas_test.cpp`.
4. Keep the worker unbound until those proofs are reviewed. Virtual ownership
   must never trigger a native spawn by itself. Taxi starts and rewards
   require independently trusted evidence. No LAN, story, OP or trainer
   privileges are created by the shared channel.
