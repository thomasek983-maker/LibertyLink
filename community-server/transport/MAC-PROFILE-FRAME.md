# macOS Community profile and read-only native frame boundary

This candidate deliberately does **not** make a server public or a Community
game launch possible yet. It does not replace Martin's launcher-to-native
IPC/TLS implementation, change LCT1, add LAN authority, or copy campaign saves.

## Source evidence and boundaries

The verified Liberty Pro Max commit is `9bc800e54577fe1d6b11d122e1e016a362473b6e`.
Its pinned x86recomp dependency is
`81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3` (see the upstream `X86RECOMP` lock).

- x86recomp `src/runtime/process.cpp` uses `XDG_DATA_HOME/<id>` for
  `DataDir()` (game id is `gtaiv`). `kernel32_file.cpp` maps non-install
  guest paths to `DataDir()/drive_c` and install writes to
  `DataDir()/install`. `Resolve()` follows links, so a fresh, empty private
  profile is required; reusing an existing profile is unsafe.
- LPM's own launch/sync paths consult `GTAIV_SAVE_SYNC`. The Community
  environment explicitly disables cloud saves, achievement writes, trainer,
  auto-continue and external mods; it omits the service origin, credentials,
  LAN variables and inherited paths. It sets its own HOME, XDG data/config/cache
  and TMPDIR under a one-use, canonical, owner-only directory.
- `MacCommunityProfile.prepare` accepts the authenticated account ID only,
  binds it to the in-memory launcher object (never transmits it into game env),
  never touches campaign data, and creates a new UUID profile per attempt.
  The server remains the source of truth for Community progression.
- `llmp_community_profile.h` is checked at the **first line** of pinned
  `main()`, before upstream launcher, logging, save sync and game code.
  An explicit probe checks all directories, ownership, permissions and
  emptiness and exits. A Community launch request without the explicit
  probe is refused. No normal-story fallback even if the request is malformed.
  This is source-level isolation evidence, not an OS sandbox or proof of a real
  GTA session: same-user local tampering, runtime mapping during live startup,
  and crash/quit file observations remain acceptance requirements.

## Native frame handoff

The patch inserts a separate read-only branch before trainer/LAN actions in
the pinned `trainer.cpp`. `llmp_community_frame.inc` validates the actual
native hashes, checks ped/mission/cutscene/interior and reads coordinates
only on the game script thread. Pause, loading, cutscene and invalid frames
suspend all observations. The `FrameMailbox` uses try-lock calls on the
game thread, a monotonically increasing local generation and suspension epoch,
120 stable frames, a 250 ms outgoing sample window and 500 ms local snapshot
window. No network I/O or wait in the frame hook; no peds, vehicles, saves,
commands, story changes or trainer actions on Community branch.

A future **authenticated** IPC worker owns `begin(generation)` and `end()`,
calls `take(now)`, rechecks `can_send(capture, now)` immediately before
sending, then uses `publish(capture, validatedSnapshot, now)` only if still
authorized. The game thread must not consume peers for replica creation yet.
The launcher remains responsible for ensuring the same account/origin across
admission, every sample and native handoff. No worker starts in this candidate;
therefore no native Community frame exchange occurs in real GTA.

## No-game validation

```sh
tmp=$(mktemp -d)
c++ -std=c++20 -Wall -Wextra -Werror tests/mac_community_profile_probe.cpp -o "$tmp/probe"
c++ -std=c++20 -Wall -Wextra -Werror -pthread tests/mac_community_frame_test.cpp -o "$tmp/frame"
python3 tests/mac_community_profile_probe.py "$tmp/probe"
"$tmp/frame"
# On macOS; verifies actual Swift launcher environment against the native guard:
xcrun swiftc -swift-version 5 -parse-as-library desktop/macos/MacCommunityProfile.swift tests/macos_community_profile_test.swift -o "$tmp/launcher"
"$tmp/launcher" "$tmp/probe"
```

These fixtures use disposable fake campaign files only. The native source
transform must also be tested against the exact upstream lock. No use of
Rockstar binaries, actual user saves or service credentials is necessary.

## Required before real Community launch

1. Reconcile this guard and mailbox with the verified Mac authenticated native
   IPC worker; prove peer binding, cancellation and logout close the worker,
   and no stale generation can continue exchanging.
2. Strengthen live runtime file-path isolation and inspect a controlled game
   launch on a disposable account, including cloud-sync refusal, no access to
   normal campaign, file/symlink containment, crash/quit and fresh relaunch.
   Native capability must remain gated until this is proven.
3. Replace synthetic transport with the authoritative Community world/actor
   protocol, server-side activity and account progress, and verify actual
   independently rendered players and jobs on both platforms. Keep public
   directory offline until accepted.
