# macOS CIP1 native child boundary, disposable test only

The Mac test-only launcher side `CommunityNativePipeTest` accepts only a controlled standalone native fixture, not GTA or a real game launch. It binds a random private 0700 directory under `/tmp` and 0600 AF_UNIX socket. The launcher checks the connecting peer's exact spawned PID (`LOCAL_PEERPID`) and effective UID (`getpeereid`), and the native test child checks its parent/expected launcher PID and peer UID. Missing or wrong credentials fail closed. The listener is closed and no more connections accepted after the first validated peer. Child environment is empty and its arguments are only endpoint path, expected launcher PID and test scenario. No account data, ticket, binding, endpoint selection, save path, mode choice or privilege passes over CIP1. The immutable LCT1 test actor owns synthetic callback/anchor/port; no account UI or shared live account can change underneath it.

CIP1 matches the Windows candidate byte contract: launcher greeting `CIP1`; child `P` and exactly three big-endian float32 values; launcher `S` count and at most three rows (slot, seq, x/y/z); `Q` departure. Reads/writes use finite monotonic deadlines, nonblocking sockets, `SO_NOSIGPIPE`, and bounded buffers. Any malformed/unknown opcode, invalid nonfinite/out-of-range client coordinate, peer mismatch, timeout or lost IPC forces terminal LCT1 departure and invalidates the remembered binding. It **never** falls back to LAN or retries a new join. A stale/broken LCT1 connection cannot reconnect because of the test-only `terminateForPipeFailure`. The fixture expects only one peer's known synthetic sample, not remote entity ownership or a native game world. No new UI, package, native game hook, updater, real account or save files. Never trust arbitrary native binaries. A native game adapter, process crash/restart lifecycle, full real account locking/revocation, save isolation, and gameplay remain separate gates.

From source checkout with reviewed local Go transport and Swift/C++ toolchains:

```sh
set -eu
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
clang++ -std=c++20 -Wall -Wextra -Werror tests/macos_community_pipe_child.cpp -o "$scratch/pipe-child"
xcrun swiftc -swift-version 5 -parse-as-library desktop/macos/CommunityLCT1Test.swift desktop/macos/CommunityNativePipeTest.swift tests/macos_community_pipe_test.swift -o "$scratch/pipe-test"
(cd community-server/transport && GOTOOLCHAIN=local go build -trimpath -buildvcs=false -o "$scratch/go-lct1" .)
python3 tests/macos_community_lct1_go_fixture.py "$scratch/pipe-test" "$scratch/go-lct1" "$scratch/pipe-child"
```

The Python fixture accepts an optional native child argument; with no argument the prior two-Swift-client LCT1 test remains unchanged. With the child it uses fake temporary issuer grants and real Go loopback TLS, exchanges a known peer pose through an actual separate native C++ process, confirms Q, rejects a different child PID (intentional fork only in negative test), wrong launcher PID, malformed X command and admission timeout. Each failure checks both reconnect and new join fail, and the synthetic issuer verifies six ticket redemptions and all grants closed. The production directory remains offline. Tested with local ARM64 macOS and audited Go main/verifier SHA-256 `44529d67931450c00e7df6526657b864681ed3f8670e592fa44e28cd3b9c5342` / `ebbecc4c746906cfbb2cb7e20abf5d1ce2a3ac42e0603a91ff1c7fb95a3f05b2`. No Windows live or production issuer testing is claimed.
