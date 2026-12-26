# macOS explicit domain-only D/d consumer (development fixture)

This test-only Swift transport matches Tom's Windows domain-only candidate: explicitly compile with `COMMUNITY_DOMAIN_TEST` and select immutable `.domain` mode on the standalone `CommunityLCT1Test` actor. The same TLS1.3 loopback j/r/B admission is used, but no visual admission key is exposed, P/T and CIP2 are rejected, and no account/domain result/ticket is sent to a native process. The default legacy and generation actor compile without the flag, and existing package/UI/native game files are unchanged. No production service, account, profile, reward or game effect is enabled.

All 11 D commands are typed and bounded (catalog/ownership/route IDs, unsigned revision ceiling), never arbitrary verbs or JSON requests. D/d is one serialized operation on the actor; concurrent requests fail locally and a minimum 275 ms delay follows each response/failed attempt, retained across reconnect. Exact seven-byte d header validates tag, status, bounded 256KiB body and empty error bodies before allocation. JSON is strictly UTF-8 with bounded depth/nodes/arrays, duplicate decoded object keys refused, exact op-specific schema/known fields/types/bounds, no nativeEffects true, no server error body or arbitrary identifiers; typed responses only. Property mutation requires last validated current revision, successful mutation must raise revision by one and correspond to the intended action. Activity start/abort requires refreshed status; response must match route or absent active state. Descriptive virtual entitlements/activity ledger results never trigger native actions. Potentially committed mutation followed by loss/invalid response is explicit `uncertainMutation`; pending views reset and socket closes. Explicit same-mode reconnect with rotated generation requires fresh read; no automatic replay. Invalid read-only response is terminal. Valid non-200 status clears relevant mutation/read prerequisites before any future attempt.

Reproduce on disposable macOS (no game or Node installation):

```sh
set -eu
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
xcrun swiftc -swift-version 5 -D COMMUNITY_DOMAIN_TEST -parse-as-library desktop/macos/CommunityLCT1Test.swift desktop/macos/CommunityDomainTest.swift tests/macos_community_domain_test.swift -o "$scratch/domain-test"
python3 tests/macos_community_domain_fixture.py "$scratch/domain-test"
(cd community-server/transport && GOTOOLCHAIN=local go build -trimpath -buildvcs=false -o "$scratch/go-bac" .)
python3 tests/macos_community_domain_go_fixture.py "$scratch/domain-test" "$scratch/go-bac"
```

Deterministic loopback TLS fixture covers all 11 typed operations, concurrent D refusal, revision/status prerequisites, pacing, denial, lost/malformed mutation -> explicit reconnect and read refresh (no replay), and 16 hostile frames (duplicate/nested/escaped keys, unknown identity, native effect, invalid revision/type/UTF8/trailing/depth/array, bad status/tag/body length including oversize/empty success/error body). Actual exact bac Go D/d forwarding fixture uses a separate *synthetic* Entry/domain-key local mock issuer, validates exact actor/action/payload and no domain request renews the grant (one initial `/check` only), verifies 11 commands and denied read, close. This does not model real Node persistence, activity evidence, revocation timing, or account authority. Go exact main `b31f7ce98c39794f160d7fefd0d8218ff852902c36ffffadb8f52b9045959460`, domain.go `f45967ed03e19e4da216b85824c755fd6f9f8ab65994db89ee9df77287f92afd`. No actual credentials/trust store/native game/account touched. Real authenticated launcher UI, native profile/game isolation and server-authoritative gameplay remain release gates. Public directory stays offline.
