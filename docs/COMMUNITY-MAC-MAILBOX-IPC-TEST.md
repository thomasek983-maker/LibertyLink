# macOS PR17 profile and mailbox IPC regression (synthetic only)

This test compiles Tom's actual `MacCommunityProfile`, `llmp_community_profile.h` and `llmp_community_frame.h`, using existing test-only Mac CIP1 peer identity/I/O helpers and exact Go LCT1 transport. **No production launcher, native game, save, game assets, VM, real account or service is launched or changed.** The same standalone executable is invoked in two *distinct processes*: first as a profile-only native probe, then as an empty-env, authenticated AF_UNIX synthetic mailbox worker. A successful profile probe is never passed to the IPC worker as permission to start a game.

The Swift launcher test builds only disposable fake ordinary campaign and isolated profile directories. The fake campaign file is chmod 000 and verified unreadable by the ordinary fixture UID throughout the native probes and IPC; at the end it is restored to 0600 and verified unchanged. This establishes that this test doesn't require access to ordinary campaign data, **not** that real GTA has an OS file sandbox. Valid profile probe exits; missing profile or explicit intent, extra arguments, LAN host, trainer enabled, or ordinary XDG path are refused. Profile belongs to only the synthetic account; all isolated subdirectories remain empty after probes. No source path, account or profile environment is sent to the separate CIP1 child.

The native synthetic frame thread performs 120 stable frames before any capture, then dedicated IPC worker `take`/`can_send` over actual CIP1 → Swift actor → Go LCT1 TLS. The worker receives a real synthetic peer snapshot; frame thread suspends while response is in flight, rejects stale `publish`, then fresh generation is required. Old generation cannot be reused or send; fresh capture/sample/publish works; `peers` stops immediately on suspension and after end; Q closes the remote grant. There are no frame-time sockets in real game code or any actor creation.

**Audit finding in PR17 exact fb370b41:** existing native profile probe `probe_failure()` validates specific forbidden environment keys, but an otherwise valid probe with `LL_UNEXPECTED_TEST_BEARER=synthetic-placeholder` passes. It still exits before game startup. The launcher `MacCommunityProfile.prepare` itself only emits known permitted environment keys; the native defense-in-depth should independently allowlist exact keys before any future real launch. This regression reports accepted/refused explicitly and accepts refusal if Tom later hardens the probe; no real secret is used. It is not approval for real account or game startup.

## Reproduction (disposable macOS only)

From integrated source including exact reviewed PR17 and CIP1 test fixture:

```sh
set -eu
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
clang++ -std=c++20 -Wall -Wextra -Werror -pthread tests/macos_community_mailbox_child.cpp -o "$scratch/mailbox-child"
xcrun swiftc -swift-version 5 -parse-as-library desktop/macos/CommunityLCT1Test.swift desktop/macos/CommunityNativePipeTest.swift desktop/macos/MacCommunityProfile.swift tests/macos_community_mailbox_test.swift -o "$scratch/mailbox-test"
(cd community-server/transport && GOTOOLCHAIN=local go build -trimpath -buildvcs=false -o "$scratch/go-lct1" .)
python3 tests/macos_community_lct1_go_fixture.py "$scratch/mailbox-test" "$scratch/go-lct1" "$scratch/mailbox-child" 2
```

The Go fixture's optional expected redemption count defaults to the existing test cases and is 2 here (both grants must close). The test-only source is excluded from all launcher package builds. Exact audited PR17 source blobs: MacCommunityProfile.swift `e80afcaafd5f73e5bf56b317de3db9a621579e24`, llmp_community_profile.h `18024ecfb0b548046580f676f79cf59ca7255856`, llmp_community_frame.h `70a5146c1a8e42001839a239c4131e61285cfa17`.
