# Simultaneous C#/Swift generation protocol acceptance (disposable Linux)

This test starts a real temporary SQLite-backed Node Entry v1/domain issuer,
a fixed loopback TLS 1.3 Go LCT1 generation relay and a private HTTPS fixture
edge. It creates two separate disposable accounts and runs the actual C#
launcher account-ticket callback + shared generation transport and actual
Swift CommunityFixtureAccountSession/Transport/Wire at the same time.

Both clients receive their own temporary bearer via stdin; the Swift peer also
receives its expected account ID. Fixture coordination stdout consists only of
public ephemeral server epoch/generation, sequence/position samples and
descriptive virtual property/activity summaries. No production worker,
account data, game files, save paths, public listener, trust-store changes or
real native activity evidence is used.

The Linux Swift executable uses the same fixture-only OpenSSL TLS 1.3 channel
pattern as the existing Mac Swift fixture. The C# executable uses its normal
loopback TLS/HTTPS client trust with the generated test certificate. The
fixture HTTPS edge accepts both bounded HttpClient chunked and Swift
Content-Length requests to only the exact Entry/account routes. No TLS parser
or domain server mock stands in for the actual runtime transports.

## Assertions

- Two distinct admitted server generation identities in the same server
  epoch; each runtime sees the other peer's exact synthetic P/T position,
  generation and sequence, never its own identity.
- Swift explicitly reconnects with R. The old generation's visual sample
  disappears from the still-connected managed runtime before any new P,
  then the new generation becomes observable.
- The managed runtime deliberately ends its pinned admission (no reconnect
  in place), and the still-connected Swift peer observes removal. A new
  explicit shared session for that authenticated account has a newer
  generation and no inherited observation.
- Each account sees its own empty initial virtual properties, claims a
  different apartment, and sees only its own durable revision/ownership.
  The fresh managed session observes its persisted record; independent real
  TLS reads after both runtime processes leave confirm both separate records.
- Both peers list activities and attempt to start a route after sending real
  raw P frames. With no independently trusted native observation provider,
  job start fails and both account reward ledgers remain zero.
- Deliberate Swift quit removes its snapshot from the managed peer. All
  disposable children, keys and database are torn down afterward.

## Run on Linux

Use the local tools already appropriate to the disposable fixture
(Swift 6.2.3, .NET 8.0.416, Go 1.26.12, Node 24, Python and OpenSSL were used).
From repository root:

```sh
build="$(mktemp -d)"
trap 'rm -rf -- "$build"' EXIT
swiftc -swift-version 5 -parse-as-library \
  desktop/macos/CommunityFixtureWire.swift \
  desktop/macos/CommunityFixtureTransport.swift \
  desktop/macos/CommunityFixtureTLS.swift \
  tests/community_cross_runtime_fixture/SwiftPeer.swift -o "$build/swift-peer"
dotnet build tests/community_cross_runtime_fixture/Fixture.csproj -c Release \
  --artifacts-path "$build/dotnet"
(cd community-server/transport && go build -trimpath -o "$build/lct1" .)
python3 community-server/transport/verify-cross-runtime.py \
  "$build/lct1" "$build/dotnet/bin/Fixture/release/Fixture.dll" "$build/swift-peer"
```

This is **cross-runtime protocol** evidence, not actual Windows or macOS
operating-system, native-process, GTA entity/rendering, profile/cloud-save or
player experience acceptance. Windows named-pipe and Apple Network/Security
device checks remain separate, and real legitimate-game crossplay, native
world effects and authoritative jobs remain gated.
