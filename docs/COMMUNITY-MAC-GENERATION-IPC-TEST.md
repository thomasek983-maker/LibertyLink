# macOS LCT1 generation and CIP2 synthetic consumer

A test-only actor explicitly selects `.generation` (j/r, B/T), or the existing `.legacy` (J/R, A/S). There is no downgrade/fallback. The generation actor validates the full 16-byte boot epoch and positive 64-bit generation, same epoch and strictly newer generation on reconnect, a rotated opaque binding, exact fixed frame widths, finite bounded coordinates, complete T count <=3, peer keys distinct and not self, nonzero sequence, and monotonically observed sequence per key (same sequence only for the same coordinates). All malformed/mixed wire or ambiguous admission becomes terminal; no new join or reconnect on that actor. Normal transport loss allows only explicit reconnect in the same mode with remembered binding; visible state is cleared on loss and reconnect. Snapshot state is keyed by full 24-byte peer key, never slot or array index; absent rows are removed, snapshots expire locally after 500ms, and sequence history is bounded (512 keys, fail closed rather than forget). It is a visual test mailbox, not game state or account identity.

The existing protected disposable Mac IPC worker can explicitly choose CIP2; it binds to one verified immutable admission before creating its native child. Greeting is `CIP2` + admitted epoch[16] + generation:uint64 BE. P is unchanged (13 bytes), T is complete generation snapshot (up to 122 bytes), Q closes. No ticket, binding or credentials cross IPC. It rejects missing/changed admission, cannot carry a reconnect into the same child, and does not fall back to CIP1. The separate standalone C++ child validates the launcher PID/UID through existing AF_UNIX helpers and full peer keys before consuming a known synthetic pose. No game-native hook, launcher UI, native avatar or real profile launch; production build remains unchanged. Child receives empty environment. Existing CIP1 mode remains available only as old synthetic fixture.

The Go fixture synthetic internal grant handler accepts exact `/check` and `/inspect`; it does not simulate lease/revocation timing, or authenticate real users. The actual Go transport is exact reviewed ceaf6771ae9d0df49da8ef2deb2bc5c6af63ed82, source SHA256 main.go `9f1ef7123096efe807ab06cf0c7d5b14ce2a52a204ba7339fa56440b2c44a256`, verifier.go `2524571efc72ebdf322f6c796d11f5de550fe4630c8a2f7155d10527b8d9eee4`, actorregistry/registry.go `6d14d28fb10420385ce1b111e4a3353836cae376b6082de847c404d0afaaf9b7`.

## Reproduction against integrated reviewed source (macOS, no game)

```sh
set -eu
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
clang++ -std=c++20 -Wall -Wextra -Werror tests/macos_community_generation_child.cpp -o "$scratch/generation-child"
xcrun swiftc -swift-version 5 -parse-as-library desktop/macos/CommunityLCT1Test.swift desktop/macos/CommunityNativePipeTest.swift tests/macos_community_generation_test.swift -o "$scratch/generation-test"
(cd community-server/transport && GOTOOLCHAIN=local go build -trimpath -buildvcs=false -o "$scratch/go-generation" .)
python3 tests/macos_community_generation_bad_fixture.py "$scratch/generation-test"
python3 tests/macos_community_generation_go_fixture.py "$scratch/generation-test" "$scratch/go-generation"
python3 tests/macos_community_lct1_go_fixture.py "$scratch/generation-test" "$scratch/go-generation" "$scratch/generation-child" 2
```

Adversarial TLS server (disposable loopback only) sends legacy A/S, zero epoch/generation, altered boot epoch or reused generation on reconnect, mixed epochs, self/duplicate keys, zero sequence, nonfinite position, lower/conflicting equal sequence and count >3. The actor rejects all and cannot reconnect or make a fresh join. Actual Go server tests two generation clients, reciprocal full keys, visible disappearance, explicit reconnect key rotation and sequence reset, separate explicit legacy clients; second actual Go test exchanges a full-key generation sample through an actual separate native C++ CIP2 process. No real account, production network, trust store, game/profile or save touched. Real game-thread generation-mailbox wiring, actor presentation, native save/cloud isolation and authenticated cross-platform gameplay remain release gates. Public directory stays offline.

## Tom profile allowlist follow-up

Exact revised `llmp_community_profile.h` SHA256 `921ee6db98d9d9aec3501b86f2c15e0a3293b2d332bf6e35fb8918f640ea4924` independently enumerates required/optional env keys, rejects duplicate/unexpected keys, and checks PATH. Prior `COMMUNITY-MAC-MAILBOX-IPC-TEST.md` synthetic profile+mailbox fixture rerun against ceaf: unexpected `LL_UNEXPECTED_TEST_BEARER` refused, ordinary synthetic save remained unreadable and unchanged, malformed intents rejected, old CIP1 mailbox still passed. This closes the earlier probe-only env blacklist gap, not live OS sandbox or actual campaign isolation proof.
