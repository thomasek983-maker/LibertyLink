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
120 distinct stable frame timestamps, a 250 ms outgoing sample window,
ongoing 250 ms game-frame heartbeat and 500 ms local snapshot window. No network I/O or wait in the frame hook; no peds, vehicles, saves,
commands, story changes or trainer actions on Community branch.

A future **authenticated** IPC worker owns `begin(generation)` and `end()`,
calls `take(now)`, rechecks `can_send(capture, now)` immediately before
sending, then uses `publish(capture, validatedSnapshot, now)` only if still
authorized. The game thread must not consume peers for replica creation yet.
The launcher remains responsible for ensuring the same account/origin across
admission, every sample and native handoff. No worker starts in this candidate;
therefore no native Community frame exchange occurs in real GTA.

## Pinned local role and allocation audit: continuity, not authority

The exact verified upstream `9bc800e54577fe1d6b11d122e1e016a362473b6e`
contains public source references, not a trusted Community evidence adapter:

- `src/pad_feedback.cpp`, its `Read` and `Out` functions, use the script-thread
  native calls `IS_PLAYER_PLAYING`, `IS_PLAYER_CONTROL_ON`,
  `IS_CHAR_IN_ANY_CAR`, `GET_CAR_CHAR_IS_USING` and `GET_DRIVER_OF_CAR`.
  `src/now_playing.cpp` checks playing, pause, faded screen and cutscene;
  `src/script_natives.h` defines the bounded scratch/out-slot calling ABI.
- `src/vehicles_misc.cpp` documents `PlayerPed`, `PlayerVehicle`, driver
  pointer, `Handle` and `VehicleAt`: a local vehicle handle comprises a
  pool slot and one flag byte, rechecked against that slot. Its
  `Update` function resets local indicators when that handle changes.
  `src/rt_lights.cpp`'s `TrainPlaces` skips the pool free bit.
  This is a useful **local** slot/reuse observation, but that bounded
  flag can recycle; the source does not expose an unbounded, independently
  authenticated allocation serial or a complete ownership history. Same
  handle after an unobserved reuse/ABA, arbitrary client modification and
  remote owner/driver authorization are not proven. We therefore did not
  add raw pool offsets, pointer handles or model classification to Community.
- The read-only Community frame uses the above named playing/control/in-car/
  current-car/driver native patterns with its existing mission/fade/death/
  interior gates. It requires two coherent scene reads surrounding finite
  coordinates; an absent/ambiguous driver or changed player, ped, vehicle
  or driver invalidates the local epoch. The local stamp distinguishes
  outside-car, local driver and other driver. Outside-car is merely the
  negative in-car predicate, not verified on-foot activity; driver is not
  ownership, road-vehicle type or evidence of rewards. The stamp is
  never serialized. Existing worker IPC still sends **only position P**.
- The frame mailbox now resets the 120-frame qualification after a scene
  stamp change, a duplicate/rollback timestamp, a >250 ms callback gap,
  or coordinator invalidation of the current epoch. Even an otherwise valid
  pending network response cannot publish when the game-frame heartbeat
  goes stale; a later new frame cannot resurrect the former capture epoch.
  Only one response per captured frame is admitted in an epoch, so replay
  cannot re-stamp snapshot age. The worker checks time after reading its
  atomic heartbeat, and a successful transport reply may take up to 2 s
  only while coherent frame callbacks continue.
- The fixture currently terminates on a revoked/unsafe in-flight capture;
  live scene transition/requalification policy must be reviewed as part
  of future actual game-worker integration. No real GTA worker, account
  entry, scene/ownership verification or reward provider was activated.

Verified without GTA files on disposable Linux: exact LPM source fingerprint
and pinned x86recomp `81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3`; the actual
pinned-source transform copied the changed headers and the full transformed
trainer passed C++20 `-fsyntax-only` with the pinned runtime headers and a
test-only minimal TargetConditionals header. This is not an Apple native build
or game launch. The native pure fixture covers coherent driver/scene changes,
lost heartbeat, rollback/duplicate timestamps, asynchronous invalidation,
response replay and generation rotation. Both actual Entry/Go TLS inherited
CIP1/CIP2 fixture suites passed, including a deliberately withheld T after a
fresh TLS admission and no further native callbacks: the native channel
closes on the heartbeat deadline, with no stale snapshot or reconnect.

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

## Executable mailbox worker integration fixture

Martin's reviewed Swift launcher-native IPC candidate is not yet a published
source ref. The transport-independent `llmp_community_mailbox_pump.h` owns the
single local generation, drives the mailbox on a dedicated worker and gives
Martin's IPC implementation four narrow operations: `authorized`,
`exchange(position, deadline, maySend, mayReceive)`, `idle_until`, `close`.
It rechecks the mailbox's capture epoch and live frame heartbeat immediately before each exchange and
after response, passes cancellation predicates to the bounded I/O, spaces
samples at least 100 ms apart, and closes after an idle timeout or any
malformed/stale/revoked exchange. A coordinator can revoke its own generation
without a lock on the frame thread; a delayed stop for a previous generation
cannot invalidate a later session. Only the worker ends the generation. The
IPC worker must poll cancellation during every partial read/write; no game
frame may join or wait for the worker. There is no implicit reconnect.

**No new Mac wire protocol is specified.** A separate no-game native child
fixture uses the repository's existing CIP1 byte codec solely for this test,
over a one-use anonymous inherited Unix socketpair (no listening path/port).
The Python launcher harness starts the actual existing disposable Entry v1
issuer and Go LCT1 TLS service. It alone obtains and redeems the ticket and
owns the TLS sequence, session and binding. A separate authenticated TLS
peer sends a position; the fixture proves that exact position reaches the
native frame mailbox. The parent owns the exact spawned process and passes
only its private inherited file descriptor and expected parent PID; the
child checks parent identity and socket peer credentials (UID on macOS;
UID/PID on Linux). This is a trusted parent/child fixture boundary, not a
claim that `getpeereid` gives a Mac peer PID or that a hostile same-user process
is isolated by the mode bit.

The child validates the exact disposable private-profile probe environment
before authorizing the fixture mailbox. It exercises cancellation while a
reply is withheld, frame suspension, launcher logout before delivering a
pending snapshot, malformed duplicate-slot snapshot, profile and parent
identity rejection, and terminal no-fallback cleanup. It never uses live
game files, account credentials or the normal launcher Play flow.

```sh
tmp=$(mktemp -d)
c++ -std=c++20 -Wall -Wextra -Werror -pthread tests/mac_community_mailbox_ipc_fixture.cpp -o "$tmp/native"
(cd community-server/transport && go build -trimpath -o "$tmp/lct1" .)
LLMP_MAC_MAILBOX_FIXTURE="$tmp/native" python3 community-server/transport/verify.py "$tmp/lct1"
# Without the explicit fixture environment, verify.py runs its original LCT1 suite.
```

This fixture was exercised on Linux POSIX, not the Mac runner; the macOS
socket credential branch and actual Swift IPC integration remain to be
verified. `run_fixture` requires the existing empty private-profile probe
environment and is not called by native game startup. The real game still
refuses Community launch until the separate authenticated IPC, live isolated
profile/runtime path proof and gameplay acceptance gates are satisfied.

## Explicit generation-aware CIP2 mailbox

The Mac mailbox now accepts the same **opt-in fixture** generation grammar as
Windows, without changing ordinary CIP1/S or inventing a second game wire.
The authenticated launcher uses LCT1 `j/r` admission and receives B containing
the server epoch (16 bytes), nonzero generation (uint64 big-endian), and rotating
binding (43 bytes). The launcher alone retains the binding and account bearer.
After B, it sends only the admitted 24-byte generation key over the existing
inherited IPC channel as `CIP2 + epoch + generation`. Native sends P with its
12-byte position; launcher assigns the LCT1 sequence. The T snapshot consists of
count (0–3), then exactly count 40-byte rows (epoch, generation, uint32 sequence,
three f32 positions, network byte order).

The Mac mailbox separately pins its local worker generation/capture epoch and
admitted server peer key. The server epoch/generation never serves as a local
authorization or a save/account ID. The native codec rejects duplicates, zero
generation/sequence, self, other epochs, invalid coordinates and S downgrade.
Mailbox publication additionally rejects mismatched admission or local capture
epoch and live frame heartbeat; stale/revoked snapshots never become frame data. A reconnect uses a new
authenticated B identity and a freshly inherited child channel; no old visual
observation is copied forward.

Run the shared native frame and inherited-channel fixture:
```sh
tmp=$(mktemp -d)
c++ -std=c++20 -Wall -Wextra -Werror -pthread tests/mac_community_frame_test.cpp -o "$tmp/frame"
"$tmp/frame"
c++ -std=c++20 -Wall -Wextra -Werror -pthread tests/mac_community_mailbox_ipc_fixture.cpp -o "$tmp/native"
(cd community-server/transport && go build -trimpath -o "$tmp/lct1" .)
LLMP_MAC_GENERATION_MAILBOX_FIXTURE="$tmp/native" python3 community-server/transport/verify.py "$tmp/lct1"
LLMP_MAC_MAILBOX_FIXTURE="$tmp/native" python3 community-server/transport/verify.py "$tmp/lct1"
```

Verified on a disposable Linux POSIX host: genuine Node Entry + Go TLS admission
with two peers, snapshot reaches native mailbox, both keys rotate on reconnect,
old observations disappear, logout/cancel/suspend, malformed keys and no
downgrade, and unchanged legacy fixture. This is not a real Mac game launch.
The `getpeereid` Apple branch and production Swift launcher channel need actual
macOS validation; Martin's Swift IPC work must still be reconciled with this
codec, and runtime game/save/cloud isolation, exact native entity ownership,
coordinator cleanup and actual cross-platform GTA gameplay remain unproven.
No rendering, reward, vehicle, story, trainer, public listener or launch gate
was enabled.
