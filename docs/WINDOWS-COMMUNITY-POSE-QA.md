# Windows private Community pose observation — unbound native candidate

This is the smallest **read-only** actual-game transport path being prepared,
separate from native entity presentation, normal LAN/story/trainer and
Community domain activities. It does not enable public Community Join. No
production profile coordinator, exact engine allocation provider, private
game-process admission or mode-selector is added. The existing production
Community native tick is still fail-closed before any game native or P send.

## What is implemented and what remains absent

`LLMPCommunityReadOnFoot` is actual generated Win32 adapter source using
pinned native call shapes (iv-coop c81bc1e and existing reviewed local
Windows free-roam checks), not a gameplay claim. It checks native availability,
local player playing/control/alive, actual player ped and model, no dead/
ragdoll/get-up, no mission/fade/unfinished loaded cutscene, no observed
scripted-camera scene, exterior interior readback zero, no current/entering
vehicle. The pinned `GET_CAR_CHAR_IS_USING` read rejects entering/leaving states
even when `IS_CHAR_IN_ANY_CAR` is false. Unknown out parameters are initialized
to NaN/sentinels; position must be finite and the local player/ped/model and
scene predicates must still match after the read. The scripted-camera
observation is supplemental: absence of a local script-camera event does not
independently certify every engine camera/scene. This limited local on-foot
sample is not grounded, movement, ownership, allocation-lifetime, profile or
reward evidence. Only its XYZ crosses the existing P frame; no local handle,
model, health, mission state, credentials or domain command is sent.

The unbound `PrivatePoseObserver` in `community_frame_driver.h` takes
**independently verified** profile/process and private-stage admission
prerequisites from a future trusted coordinator and the actual coherent
native sampler. It qualifies 120 monotonically timed safe scene frames before
the coordinator may start the pipe worker off the game thread. Frame gaps
>250ms, same/rolled-back clock, changed player/ped/model or unsafe state
reset qualification (and stop an already connected observation). It accepts
only a negotiated generation CIP2 bridge, never CIP1/legacy fallback, prevents
bridge replacement and changed generation self identity, and returns a
neutral optional count of validated T peers. Pose queued in local mailbox is
not proof of real network receipt; a valid empty T differs from no observed
snapshot. It invokes no ReplicaSet, model streaming, native setter, spawn,
move/delete, trainer, chat/domain operation, job, XP, teleport, garage or save
effect. No HUD/game rendering is implemented by this observer.

The distinct `NativeFrameDriver` is for later genuine remote presentation.
Before acting, it needs the same verified profile/safe native-frame evidence,
explicit generation bridge, an independently reviewed exact allocation
backend and locally verified availability of the ordinary upstream stock proxy
`M_Y_MULTIPLAYER` (0x879495E2). Never create the protagonist model 0x6F0783F5
as an ordinary entity; the local player may legitimately wear it, but the
read-only observer does not transmit model or create anything. The eventual
backend must initialize default components on a freshly exact owned
allocation, recheck the allocation at every final effect, and prove actual
destruction. A type satisfying the compile-time callback shape is not the
necessary proof. On unsafe/closed bridge, no presentation writes proceed;
retain cleanup obligations through a newly coherent safe phase or verified
disposable process teardown. No further effect or new admission is allowed
merely because a void delete returned or a pipe closed.
`NoVerifiedAllocationProvider` and the unbound worker/profile proof remain
unchanged blockers in production. An independently reviewed exact CE actual
allocation/destruction or engine-managed weak-reference interface and
serialization at the final mutation point are still absent; see
[allocation witness research](../tools/windows-community-allocation/README.md).

The frame mailbox remains nonblocking on the main script and latest-only.
The worker now rechecks safe epoch and heartbeat immediately before P.
A paused/dropped game heartbeat (>250ms) cannot authorize a late response;
T age is bounded by the **original request capture** (750ms) rather than
receipt time. A request already authorized and issued cannot be physically
recalled; this is not an atomic cross-process rollback guarantee.

## Real private pose-only QA prerequisites (not authorized by source tests)

* An actual lawful exact supported CE game and reviewed native source/build
  digest. An immutable, reviewed coordinator must pin the same launched
  process handle, PID/token/session and actual private profile/file/cloud
  witness. Existing separate standard-user baseline acceptance is not
  evidence of same-login confinement. If testing under the owner's same
  Windows login, a separately reviewed actual confinement/path/cloud
  observation of the whole legitimate platform launch chain is required;
  using a normal save or simply changing an environment variable is not
  isolation. Do not skip this just because this observer is read-only.
* An independently approved closed private pose-only staging service, e.g. the
  reviewed separate server candidate
  [28cdd256](https://github.com/thomasek983-maker/LibertyLink/commit/28cdd2564d573f4e37d9bf8f721aa5f310ee6c5f)
  with its two-account, loopback-only, exact TLS pin mode and no domain adapter/
  secret, no public registration/listener, no rewards/progression. Generation
  admission only. Future Windows coordinator must pin that immutable private
  endpoint/account/session and bind CurrentUserOnly CIP2 to the same exact
  reviewed game process; no legacy/domain opcode, public service or LAN
  fallback. The local native class cannot establish the C# remote endpoint
  by itself. No service activation or account secrets in this source.
* First run the reviewed read-only observer while actual legitimate game
  starts in the isolated profile, qualify actual stable outdoors on-foot
  native frames, start the generation pipe worker off the frame thread, walk
  a short controlled route, observe actual increasing P/T reciprocally at
  the closed stage, stop on mission/vehicle/scene change or logout. The
  test uses real native frames not fixture positions. Observe both sides,
  verify actual same process/profile and no unapproved game or cloud/save
  effects over startup/exit/relaunch. Report only redacted counts and shared
  QA digests, never raw logs, private paths, account tokens or ordinary saves.
* No exact engine allocation proof is needed for **read-only** pose
  observation, precisely because it cannot create/move/remove native
  entities or apply any progression. A successful actual pose-only run
  is still not visible native crossplay, Community gameplay or an authorized
  release. Verify actual controlled remote allocations/renderer, safe
  teardown and domain effects in separate subsequent device acceptance.

## Tests before actual device review

```sh
c++ -std=c++20 -Wall -Wextra -Werror tests/community_frame_bridge_test.cpp -o /tmp/ll-frame-mailbox
/tmp/ll-frame-mailbox
c++ -std=c++20 -Wall -Wextra -Werror tests/community_frame_driver_test.cpp -o /tmp/ll-frame-driver
/tmp/ll-frame-driver
python3 tests/windows_community_native_scene_fixture.py /path/to/clean/pinned/iv-coop
```

The generated native fixture connects actual **source** pose sampling to the
real mailbox and wire encoding using deterministic mock native readbacks.
The existing Windows named-pipe fixture's generation-frame mode can exercise
the same PrivatePoseObserver API via real loopback CurrentUserOnly pipe when
run on Windows, with explicitly synthetic poses and no game/process-profile
claim. This is not the actual device acceptance above.
