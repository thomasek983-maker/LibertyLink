# Windows managed Community domain consumer (loopback fixture)

The typed C# client uses the generation LCT1 D/d transport, not public gameplay.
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

Actual game-side presentation, native property effects, live activity
evidence and rewards remain gated, as does production Community launch.
This fixture does not establish a safe gameplay session. A later reviewed
platform coordinator must own any real client-side scheduling of domain
operations alongside gameplay poses; this domain-only client cannot be
silently repurposed as an active game transport.
