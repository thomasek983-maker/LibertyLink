# Local-only UDP chaos regression

This is a test-only package and harness, not a production protocol, network configuration or public forwarding tool. It never uses an existing game connection, real user traffic or a public/LAN destination.

The three imported Muse files (chaos.go, chaos_test.go, README) were read in full before any execution, then reconstructed locally at matching attachment byte lengths. The original implementation uses opaque bytes, seeded splitmix64, bounded configurable queue and counters only. Audit revealed mutable last-source replacement, close-before-start leakage, missing maximum lifetime / hard proxy bounds and non-finite probability validation; hardened code addresses these.

- Explicit IP-literal loopback-only relay and client listeners. Upstream binds to loopback; a client source must itself be loopback and is pinned on first packet. A second sender cannot redirect replies. Test listeners are ephemeral and newly allocated.
- At most two slots, max queue 8192, max payload 65,507 bytes and max held product 64 MiB (default 1024 × 16 KiB), capped delay/jitter/hold, reorder window and poll interval. No self-forward loop. Invalid/non-finite configuration rejected before sockets open.
- Automatic default 30-second/max120-second shutdown, idempotent close and no start after close. Test processes have their own bounded deadlines.
- No packet-content logging in proxy; forwarding/impairment counters only. The original pure-engine tests use synthetic literal payloads.

## Reproducible controlled fault case

The Go fixture uses seed 0x5EED and an explicit monotonic fake-clock Submit/Poll sequence carrying actual LLA1 request bytes, with duplicate/reorder and separate lossy retry rounds. It verifies a delayed old grant cannot resurrect a revoked permission, wrong endpoint and old epoch cannot grant, bounded repeated controls recover dropped messages, and a real positive grant is cleared after original host expires and host identity changes. Actual relay permission code and parser are exercised. This is deterministic for the same order and fake clock; live socket scheduling is not.

## Actual isolated native/relay case

The synthetic native protocol client executable tests/chaos_acl_client_test.cpp uses no game. TestChaosNativeACLFixture is opt-in via the exact absolute fixture executable path in LLMP_CHAOS_NATIVE_FIXTURE. It creates a new ephemeral loopback Go relay and hardened two-slot proxy, uses seed 0x5EED, 5% loss, 30% duplicate, 3–12 ms delay and a two-packet reorder window with 10 ms hold. It runs with a 25-second context, verifies host election/normal guest negotiation, bounded permission-grant retries, accepted revocation not resurrected, trial-active trainer suspension, current grant restored after stop, then host expiry removes an actually nonzero grant. The test only uses the current accepted native protocol/API; no user game process.

Final observed test run: 66 lost submissions, 343 duplicate copies, 243 reordered deliveries, 417 forwarded toward relay and 1047 toward clients; all assertions passed. A prior passing run produced different counts, as expected from scheduling. These counters demonstrate impairment actually occurred, not an exact wall-clock replay guarantee.

## Run locally

From the repository root, compile the synthetic executable in a temporary test directory:

    clang++ -std=c++20 -Wall -Wextra -Werror tests/chaos_acl_client_test.cpp -o /tmp/chaos_acl_client_test
    cd dedicated-server
    GOMAXPROCS=2 go test -race -p 2 ./chaos -count=1 -timeout 20s
    GOMAXPROCS=2 go test -race -p 2 -run TestChaosACLControlledSequence -count=1 -timeout 15s
    LLMP_CHAOS_NATIVE_FIXTURE=/tmp/chaos_acl_client_test GOMAXPROCS=2 go test -race -p 2 -run TestChaosNativeACLFixture -count=1 -timeout 35s -v

All three categories passed in the isolated local test window, including required actual echo and negative second-source/auto-close fixtures (not skipped), original fake-clock and total-loss suite, deterministic LLA1 regression and real native UDP fault test. No production protocol or game behavior changed. This does not substitute for real Mac↔Windows gameplay validation or full story/PvP functionality.
