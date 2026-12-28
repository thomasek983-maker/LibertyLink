# Independent macOS Swift Community CID2 fixture

This is a separate **no-game transport acceptance fixture**, not a production
launcher worker or authorization to enable Community entry. It implements the
public LCT1 j/r → B/T, D/d and CID2 contracts only. No private Martin source,
existing SwiftUI/launcher account UI, native game/profile/save code, Caddy,
workflow, directory, public registration or release was changed.

## Boundary

- An immutable native launcher account session owns the exact 127.0.0.1 HTTPS
  port, account ID and disposable bearer. It verifies the exact account via
  `GET /v1/me` and issues only the scoped `POST /v1/entry` request with the
  server challenge and previous binding; redirects, other endpoints, malformed or duplicate
  content lengths, malformed fields and unknown scope fail closed.
- On Apple, `LLFixtureMacTLSChannel` uses Network/Security TLS 1.3,
  SSL server policy for the exact IP SAN, a supplied temporary exact DER leaf,
  pinned trust anchors and complete trust evaluation. It never installs a
  trust root or changes global trust. Both HTTPS and LCT1 ports are immutable.
  The fixture deliberately accepts only loopback IP, not arbitrary hosts.
- The Swift worker permits one outstanding operation and only lowercase j/r
  admission. B must contain a new nonzero generation for the same boot epoch
  and a rotated binding on R; never downgrade, retry as J, or reuse uncertain
  binding after a lost B. Every raw P is visual only; T must be complete,
  generation-bound, same epoch, unique, finite and omit the local peer.
  Old/changed replay and disappeared peer replay fail closed.
- Domain D uses only the 12 typed allowlisted operations. D/d response lengths
  are bounded, statuses enumerated and success JSON is strict (duplicate,
  escaped-duplicate, unknown fields, malformed types and number bounds
  rejected). Property effects must be virtual. The typed CID2 native channel
  omits labels, configured job coordinates, run IDs, account/identity
  credentials, native authority, arbitrary verbs or reward/effect commands.
- The worker requires a recent P/T, correct generation and fresh typed
  property/catalog/activity prerequisites; revisions and expected mutations
  must match. Mutation prerequisites are invalidated **before** sending;
  missing/malformed responses interrupt the channel, explicit R rotates the
  generation, then fresh reads are mandatory before further mutation. Transfer checks the old and rotated ownership tokens and retains
  exact virtual vehicle identities internally, projecting only their count
  to native. No automatic mutation retry. Native ownership is pinned for that admission;
  explicit R is refused while a native child is attached. Account invalidation
  and transport cancellation fail closed.
- The disposable C++ fixture is a known child of the Swift parent, using only
  its inherited anonymous socketpair (stdin/stdout). The child verifies its
  expected parent PID and socket type/peer UID; Linux also verifies SO_PEERCRED
  PID, Apple getpeereid verifies UID only. No listening path or port is created
  for native IPC. This is not hostile-same-user process isolation or a real GTA
  child. Only the launcher owns TLS and the bearer. The child uses the existing
  CID2 codec and tests virtual catalog/claim/garage transfer, stale revision refusal, activity
  start refused without native evidence, and a zero points ledger.

## Portable and Apple tests

Run from repository root in a disposable workspace, with Swift, Go, Node.js 24,
Python, OpenSSL 3 and C++20 available. On Apple Silicon use the actual
`xcrun swiftc` arm64 compiler; on Linux use `swiftc`.

```sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
swiftc -swift-version 5 -parse-as-library \
  desktop/macos/CommunityFixtureWire.swift \
  desktop/macos/CommunityFixtureTransport.swift \
  desktop/macos/CommunityFixtureTLS.swift \
  tests/macos_community_transport_test.swift -o "$tmp/wire-test"
"$tmp/wire-test"
c++ -std=c++20 -Wall -Wextra -Werror tests/mac_community_domain_ipc_fixture.cpp -o "$tmp/native-child"
swiftc -swift-version 5 -parse-as-library \
  desktop/macos/CommunityFixtureWire.swift \
  desktop/macos/CommunityFixtureTransport.swift \
  desktop/macos/CommunityFixtureTLS.swift \
  desktop/macos/MacCommunityProfile.swift \
  tests/macos_community_transport_fixture.swift -o "$tmp/swift-fixture"
(cd community-server/transport && go build -trimpath -o "$tmp/lct1" .)
python3 community-server/transport/verify-macos-swift-domain.py "$tmp/lct1" "$tmp/swift-fixture" "$tmp/native-child"
```

The Python harness creates two temporary self-signed leaf certificates, a
fixed-loopback TLS 1.3 HTTPS proxy limited to me/entry, real Node Entry/domain
with throwaway SQLite, and real Go TLS. It attempts wrong-certificate and
wrong-account admission (both refused), normal authentication, exact R,
inherited native CID2, three persistent virtual property mutations (apartment
claim, garage claim and garage transfer), exact rotated ownership and
independent verification of zero rewards. Credentials are passed to the Swift
executable only by stdin; none reach the C++ child environment or arguments.
TLS/HTTPS on Linux use a fixture-only OpenSSL s_client subprocess with
verification, certificate file and IP SAN; the actual Mac executable instead
uses the Apple Network/Security implementation. No system trust-store changes.

Verified on disposable Linux x86_64 with Swift 6.2.3 (official signed release),
Go 1.26.12 and Node 24. Portable Swift codec/state checks and the real
Node/Go HTTPS/TLS/Swift/native-child fixture passed. **Apple Network/Security and the getpeereid branch also passed on actual macOS ARM64**
with Apple Swift 6.4.4, using the exact integrated source a1dce8e in the
[isolated Mac validation run 51955810398](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51955810398).
That run validated the original apartment-claim fixture only. The new garage-transfer extension passed on Linux Swift; rerun the updated fixture on Mac ARM64 before accepting that extension. Neither test runs a real GTA game process.

Real GTA launch/profile/save isolation, actual authenticated game-worker
lifecycle, cross-platform native replica rendering and independently verified
native scene/ownership/vehicle/activity evidence still require acceptance.
No public server, account registration, physical apartment/garage/job effect,
LAN/story/trainer path or release gate is enabled.
