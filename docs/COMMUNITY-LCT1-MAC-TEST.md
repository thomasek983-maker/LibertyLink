# macOS LCT1 disposable client proof

This standalone test-only Swift actor is **not compiled into the app**, not reachable from launcher UI, and cannot start GTA or join LAN or production Community. The only possible endpoint is IPv4 127.0.0.1 and a caller-supplied disposable certificate anchor. TLS 1.3, explicit endpoint identity (IP SAN), only the supplied anchor, and no certificate-network fetches; no Keychain writes or global trust changes. Use a disposable fixture with trusted local processes; do not point this tool at a real issuer. No persistent account, ticket, profile, save or diagnostic files. The callback has the same `(challenge, previous) async throws -> ticket` signature as `CommunityAccount.requestCommunityEntry`; the first fixture calls the exact existing `CommunityEntryV1.issue` implementation through a fake HTTPS `URLProtocol` and uses no real account. The actual Go interop fixture uses a deliberately fake issuer (not secure authentication and not a production substitute).

LCT1 J/R admission, A replacement, P/S sequence/position and Q are implemented as bounded exact stream reads. If sending admission was attempted and A cannot be verified, the actor becomes terminal, with an explicit `admissionUncertain`: wait for issuer expiry and explicitly start a new session, never automatically retry R as J. Callback errors are generic. Disconnect retains the last valid binding in memory for explicit reconnect only. No fallback or automatic retry. Test anchor and callback are provided only by fixture code; there is no configuration or production UI path.

## Reproduce from checkout after applying source-only patch

```sh
set -eu
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
{ printf 'import Foundation\n'; sed -n '/^\/\/ BEGIN CommunityEntryV1/,/^\/\/ END CommunityEntryV1/p' desktop/macos/LauncherDashboard.swift; } > "$scratch/Entry.swift"
xcrun swiftc -swift-version 5 -parse-as-library desktop/macos/CommunityLCT1Test.swift "$scratch/Entry.swift" tests/macos_community_lct1_test.swift -o "$scratch/test-lct1"
python3 tests/macos_community_lct1_fixture.py "$scratch/test-lct1"
# Optional actual Go interop; audited Tom PR15 transport must already be present in checkout.
(cd community-server/transport && GOTOOLCHAIN=local go build -trimpath -buildvcs=false -o "$scratch/go-lct1" .)
python3 tests/macos_community_lct1_go_fixture.py "$scratch/test-lct1" "$scratch/go-lct1"
```

Synthetic Python fixture exercises split stream reads, challenge-bound Entry request, valid J/P/S, >=100ms pacing, reconnect R with prior binding, new A and sequence reset, Q, consumed/lost A, invalid outbound float and malformed inbound position, and rejecting wrong certificate anchor and wrong IP SAN. Actual Go transport fixture exercises two Swift peers, real TLS, J/R/P/S/Q, slot/pose exchange, reconnect and close via strictly local fake internal grants. Tests intentionally do not install/use Node, real accounts, production services, game, VM or actual saves. The actual Go binary is built from locally audited transport source (main.go sha256 `44529d67931450c00e7df6526657b864681ed3f8670e592fa44e28cd3b9c2342`, verifier.go sha256 `ebbecc4c746906cfbb2cb7e20abf5d1ce2a3ac42e0603a91ff1c7fb95a3f05b2`). For public testing, real authenticated issuer, production trust/identity, secure local bridge, Community native profile/save isolation, native gameplay transport, capacity and abuse controls, platform parity and real end-to-end testing remain separate gates. Do not mark the listing online.
