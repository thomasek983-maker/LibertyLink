# Windows Community allocation-lifetime witness (not a game launcher)

## Source audit and known limit

The Win32 adapter is pinned to the MIT upstream
[iv-coop commit c81bc1e01d70d6a92242d4b91237d253c4058317](https://github.com/DanOSG/iv-coop/tree/c81bc1e01d70d6a92242d4b91237d253c4058317),
whose supported host is GTA IV Complete Edition **1.2.0.59, 32-bit**.
The actual game executable is not bundled, and no CE binary was inspected here.

The pinned upstream [native invoker](https://github.com/DanOSG/iv-coop/blob/c81bc1e01d70d6a92242d4b91237d253c4058317/src/game/natives.h)
can create, resolve and delete script pedestrians. Its
[player slot implementation](https://github.com/DanOSG/iv-coop/blob/c81bc1e01d70d6a92242d4b91237d253c4058317/src/game/player_slots.cpp)
uses an engine pool lookup and a script handle-to-object pointer for player slots;
neither distinguishes the destruction and subsequent reuse of the same handle and
pool address. The upstream parks certain player allocations to work around a
queued-engine-job lifetime issue; that is not an ownership claim for Community.
The [native hook API](https://github.com/DanOSG/iv-coop/blob/c81bc1e01d70d6a92242d4b91237d253c4058317/src/game/native_hooks.h)
observes script native calls, not every engine allocation and destructor.
A hook only on CREATE_CHAR or DELETE_CHAR cannot observe destruction by
streaming, world reset, an unrelated script, or an engine subsystem.

The open-source [IV-SDK](https://github.com/Zolika1351/iv-sdk) and
[IV-SDK .NET](https://github.com/ClonkAndre/IV-SDK-DotNet) explicitly support
1.0.7.0/1.0.8.0, not the reviewed CE build. Their offsets cannot be transplanted.
A newer third-party research lead reviewed after the prerelease is the
GPL-3.0 [unofficial CE IV-SDK.NET beta, pinned 45322ceda](https://github.com/bassisthip63-ui/IV-SDK-DotNet/tree/45322ceda8e8739e9932aceb8eeeb3b6af0bceb3).
Its [CPool API](https://github.com/bassisthip63-ui/IV-SDK-DotNet/blob/45322ceda8e8739e9932aceb8eeeb3b6af0bceb3/IVSDKDotNet/IVSDK/CPool.h)
and [ped factory wrappers](https://github.com/bassisthip63-ui/IV-SDK-DotNet/blob/45322ceda8e8739e9932aceb8eeeb3b6af0bceb3/IVSDKDotNet/IVSDK/CPedFactoryNY.h)
provide allocation/lookups and script-facing factory creation/deletion leads,
not a demonstrated full engine retirement observer. The pool tracks flags in
one byte, and the factory delete wrapper is not independent destruction
evidence. Its [CEntity layout](https://github.com/bassisthip63-ui/IV-SDK-DotNet/blob/45322ceda8e8739e9932aceb8eeeb3b6af0bceb3/IVSDKDotNet/IVSDK/CEntity.h)
contains an unknown deletion-related pointer, which must not be assumed to be
an engine-managed weak reference. The beta explicitly has unverified fields.

MIT [GrandCoopIV, pinned 04eabbbec](https://github.com/BreadChaser/GrandCoopIV/tree/04eabbbec111f891289003d6106d53d9b9d4c1c9)
has a [CE factory resolver](https://github.com/BreadChaser/GrandCoopIV/blob/04eabbbec111f891289003d6106d53d9b9d4c1c9/src/client/ce_player_factory.hpp)
and [pool enumeration/handle checks](https://github.com/BreadChaser/GrandCoopIV/blob/04eabbbec111f891289003d6106d53d9b9d4c1c9/src/client/iv_hooks.hpp).
These are useful candidate research targets, but their lifetime validation
remains finite handle/pool flag checking. Its
[ped cleanup helper](https://github.com/BreadChaser/GrandCoopIV/blob/04eabbbec111f891289003d6106d53d9b9d4c1c9/src/client/ped_sync_helper.hpp)
can call DeleteChar even for a handle no longer resolving, to reclaim a
script entity slot; that is specifically not the exact-lifetime contract
required here. Neither repository is imported or executed by LibertyLink,
and no offsets, vtable methods or third-party game binary are taken from them.

No independently supported CE allocation callback, destructor callback,
engine-managed weak-reference API, or non-repeating lifetime token was
established in the reviewed source. No guessed offsets or guessed vtable calls
are introduced.

In particular, a script handle, pointer, model, position, nearby blip, mission
ped flag, remote generation, side-table counter, or combination of these is
not an allocation-lifetime identity. A fresh token is meaningful only when
its provenance and invalidation are tied to independently observed actual
engine allocation/destruction, including same-address and same-handle reuse.

## Changes to the native contract

The Windows Community frame remains fail-closed; the previous unreachable
model/proximity mutation lambdas have been removed. No real provider is
registered and no native Community entity is created. LAN/story/trainer
logic is not changed.

An exact backend for `game-client/community_replicas.h` now must implement:

* `create_owned(model, pose) -> Entity` with an exact local lifetime identity
  obtained at the actual creation point. Zero/zero means no entity was created
  (e.g. model loading); a partial identity quarantines the session indefinitely
  pending an independently reviewed process teardown. The backend may not
  present an ordinary handle or locally guessed lifetime as exact.
* `allocation_state(Entity) -> AllocationState` distinguishing **Owned**,
  **Retired** (positively witnessed retirement of that exact old lifetime)
  and **Unavailable** (unknown, unresolvable or provider not safe). An
  unavailable query is never equivalent to destruction.
* `owns(Entity, model, pose) -> bool` for immediate supplemental safety checks.
* `move_owned(Entity, model, oldPose, newPose) -> bool` and
  `remove_owned(Entity, model, oldPose) -> bool`, each revalidating the actual
  allocation at the last guarded mutation point. If the engine can recycle
  the object concurrently between validation and mutation, these must refuse
  unless a reviewed engine-owned serialization boundary prevents the race.

Rows remain pending until the independent provider reports Retired.
An uncertain attempted deletion is not attempted twice; a successful
asynchronous delete return is not a destruction witness. A create result
that repeats an already tracked exact handle/lifetime violates the allocation
contract. ReplicaSet records the original obligation only once, blocks
destructive calls to that ambiguous handle and permanently quarantines the
unattributed create (known retirement alone cannot account for an unknown
allocation). Two different exact lifetimes sharing the same raw handle remain
separate retirement obligations: a mutation may not proceed while another
tracked lifetime of that handle is still Owned or Unavailable. Positively
witnessed retirement of the old lifetime is required before the new lifetime
can be removed. This rule does not make a handle/lifetime heuristic a provider. The coordinator
must keep the verified isolated profile and exact backend alive through a
stopped worker and defer cleanup until a verified safe main-script frame.
It must not start another admission or discard the ownership record until
`cleanup_complete()` is true or actual, verified disposable game-process
teardown has occurred. Unexpected identity/geometry or incomplete creation
cannot be converted into success with a timeout or manual checkbox.

## Test-only callback probe

`AllocationProbe.h` is a bounded, in-process **observer policy**, not a live
CE hook. Its inputs must be wired to a separately reviewed actual provider;
the portable test exercises synthetic callback ordering only. The observer
stores local raw handle/address and opaque independent allocation references in
memory solely to test reuse. Do not serialize them. Its `Report` exposes
only fault code, counts and booleans; use `summary_json(probe.report())` outside native callbacks. `Report::launchAuthorized` is always false.

Schema 2 of the observer requires the old and replacement allocation to
be the **same exact pair** for both stale move and delete refusal; a successful
move on another recycled allocation is not corroboration. An unsafe cleanup
refusal and later safe guarded delete/destruction must concern the **same**
owned allocation. A reached delete sink is permanently pending until
independent retirement of that lifetime: neither another delete nor movement
can reach a sink in that interval. The observed trace must also include at
least one otherwise authorized attempt whose allocation is independently
retired/reused after begin but before sink (refused), and a safe, live,
nonstopping allocation whose candidate lookup is Unavailable (refused before
sink). A fresh Owned observation is needed after an Unavailable query before
the native effect is permitted. Schema 2 reports only redacted counters
`inFlightReuseRefusals` and `unavailableRefusals` in addition to the existing
fields; it still never authorizes launch.

The intended private operator workflow after the provider is implemented:

1. Use the already reviewed disposable Windows account and baseline profile
   preflight/actual file/cloud witness documented in
   [windows-community-acceptance](../windows-community-acceptance/README.md).
   No ordinary story account, existing campaign save, elevation or public
   Community connection. Do not run this experiment on a normal game session.
2. Independently match the executable's actual SHA-256 to the *reviewed
   exact CE executable* and verify its 1.2.0.59 x86 identity. Do not infer
   digest acceptance from a path, file name, version or successful native
   resolver. `Target` compares both reviewed and observed digests; passing it
   alone establishes no provenance. Do not publish private paths, raw process
   memory or the executable. The probe is not built into the released ASI.
3. Before any controlled allocations, an independent reviewed engine
   lifecycle observer must provide these callbacks. Use a single ordered
   event source and correct main-script synchronization; call the probe
   only inside its dedicated local test coordinator.
   * `allocated(sequence, Ref, fixtureOwned, appearanceAlias)` at the
     independently verified actual allocation boundary. `Ref.oracleLifetime`
     is an independent engine lifetime observation, not the candidate's token
     or script handle. `appearanceAlias` identifies equal controlled fixture
     model/coordinates without emitting their values.
   * `destroyed(sequence, Ref)` at the verified engine destruction/retirement
     boundary, including streaming/reset/destructor cases, not merely at
     a script DELETE_CHAR call or its return.
   * `bound(sequence, Ref, candidateToken)` when the candidate has acquired
     its separately verified lifetime identity. `query(..., State)` reports
     candidate lookup results against independent ground truth.
   * `frame(sequence, verifiedSafe)` and `request_stop(sequence)` are actual
     coordinator events, not network messages. The probe cannot attest the
     safe-world or profile condition itself.
   * `begin(sequence, expectedRef, token, Operation)` before the candidate
     attempt; `sink(sequence, independentlyResolvedActualRef, Operation)`
     at the last actual guarded native-effect point (not merely the
     wrapper's optimistic return); `finish(sequence, applied)` after the
     effect result. A destruction/reuse may occur between begin and sink.
     Stale/unsafe attempts must not reach sink.
   * `acknowledge_cleanup(sequence)` only after independent retirement of
     every controlled owned allocation and all effects have ended, then stop
     the probe event stream. A lost
     worker, logout, successful delete return or host exit alone is not a
     substitute for this in-process acknowledgement.
4. In that isolated fixture world, prove a normal controlled move. Observe
   actual retirement and reallocation of a **new test-owned allocation at
   the identical raw handle, address and controlled appearance**. It must
   have a distinct lifetime token and accept its own move while both stale
   move and stale delete for the old allocation are refused before sink.
   Repeat with a separately controlled but candidate-*foreign* fixture
   allocation (not an ordinary ambient NPC or user's entity). Old effects
   must remain refused. Never force allocator wrap or reuse by writing
   engine internals. A bounded experiment that cannot observe identical
   reuse is inconclusive, not a pass.
5. Request stop in a verified unsafe phase; no cleanup mutation may occur
   there. On the next verified safe phase, remove only the controlled live
   lifetime. Observe the actual independent destruction before reporting
   cleanup. Also test loss/recycling between query and last native guard,
   and unavailable queries. If any callback is missing, mismatched, unknown,
   or an unexpected native call occurs, stop and leave Community disabled.
6. Keep raw instrumentation and actual game/account trace private. Share
   only `Report` summary categories and counts; a positive report says
   the observed sequence is internally consistent and still requires source,
   binary, and live-device review. A fabricated/incomplete observer could
   produce misleading events, so this tool cannot certify itself.

## Smallest safe preliminary device observation (no game launch)

Before a full provider exists, an authorized operator can gather **read-only**
input evidence from an already-created distinct disposable standard local
Windows profile. The ordinary story account is not used. Close the game and
cloud launchers normally; run the existing profile check documented in
[Windows Community profile](../../docs/WINDOWS-COMMUNITY-PROFILE.md).
A pass is exit **3**, preflight only, `CanLaunch=false`. Keep both SIDs and
canonical paths private. Separately inspect the *lawful selected game file*
without starting or attaching to any process:

```powershell
# Set locally to the legit installation path; never paste it into a report.
$exe = '<local canonical GTAIV.exe>'
(Get-Item -LiteralPath $exe).VersionInfo.FileVersion
(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
# If already available in Visual Studio Developer PowerShell:
dumpbin /headers $exe
```

Record only the approved digest, observed version and machine/PE32 finding;
inspect complete headers locally, do not share full output, executable or
path. Independent exact binary/source review must determine the approved
digest; this command does **not** bless whatever local file it hashes. It
cannot establish mapped-image identity, allocation lifecycle, game I/O, cloud
isolation or permission to launch Community. The next authorized step is the
existing clean-game baseline observer (separate disposable profile, actual
official game startup and complete Procmon capture) described in the adjacent
acceptance README. That baseline can be completed before native provider
development; it intentionally rejects ASI-loaded game installs. Do not use
this as a shortcut to test mod-loaded or normal-save sessions.

## Concrete next private device evidence

The prerelease at `d346ea4` intentionally has no Win32 production
provider/worker binding. To review a proposed implementation for the exact
supported build, a separate authorized device test must produce **all** of
the following evidence in sequence, without normal saves or public services:

| Gate | Required observation | Refusal |
|---|---|---|
| Clean baseline | Disposable standard-user token and canonical NTFS profile, actual complete clean-game file/process trace, independently reviewed cloud disabled and no save import | Existing profile data, elevation, redirection, incomplete trace or cloud ambiguity |
| Exact executable | Independently reviewed CE 1.2.0.59 x86 executable digest and source audit of actual engine allocation/destructor or engine-owned reference API, plus an independently verified observer at actual allocation/retirement boundary | Version string/pool handle alone, address guesses, script CREATE/DELETE observation substituted for retirement |
| Controlled module run | **Different fresh disposable profile** following approved baseline, lawful copy of same exact game with only independently reviewed test adapter, offline/local fixture and actual pinned process/token + filesystem/cloud observation over startup, exit and reload | Normal campaign save path, ordinary LAN entry, asset substitution, existing save import, unreviewed game/adapter change |
| Final mutation guard | Real verified engine serialization covering validation and final native effect, exact lifetime rechecked at actual sink; independent controlled identical address/handle/model/position reuse, stale move/delete refused for newly owned and candidate-foreign allocations | Local counter, asynchronous delete return, no observed exact reuse, insufficient sink/serialization evidence |
| Teardown | Loss of worker, unsafe phase, deferred deletion, same-handle alias or conflicting lifetime result leaves pending cleanup; no further creation when quarantined; independently witnessed retirements or actual verified whole disposable process exit | Repeated deletion, inferred retirement from lookup failure, successful simulated fixture used as device proof |

The current portable duplicate-lifetime cases exercise intentionally malformed
provider responses; do not induce engine pointer/handle aliasing by modifying
memory or forcing generation wrap on the actual game. For the live experiment,
review the candidate and separate observer first, then wait for naturally
observed reuse within a bounded supervised session. If the fixture cannot
establish those observations, leave the worker and profile gate disabled.
Record only fixed result categories, redacted counts and approved executable/
test-adapter digests. Raw game binaries, memory addresses, private paths,
SIDs, full process traces and ordinary saves must remain on the controlled
device. No operator attestation or portable result authorizes public gameplay.

The probe has no file access, network, process control or game code, and
the native provider is deliberately missing until the exact CE callbacks can
be demonstrated. It must not be used as a replacement for genuine Windows/Mac
gameplay, profile/save isolation, or activity acceptance.

## Portable tests

From repository root:

```sh
c++ -std=c++20 -Wall -Wextra -Werror tools/windows-community-allocation/ProbeTest.cpp -o /tmp/llct1-allocation-probe-test
/tmp/llct1-allocation-probe-test
c++ -std=c++20 -Wall -Wextra -Werror tests/community_generation_replicas_test.cpp -o /tmp/llct1-replica-test
/tmp/llct1-replica-test
```

On an actual Windows C++20 developer environment, the same self-test can be
compiled with MSVC; no GTA process is needed and no game action is performed.
Tests exercise identical-handle/identical-address reuse, token reuse,
stale mutation at the final sink, dropped/misordered events, unsupported
binary identity, unknown retirement, premature cleanup, deferred deletion,
missing exact provider, duplicate exact lifetime quarantine, conflicting same-handle
lifetime claims and incomplete creation. Observer-negative traces additionally
reject pending-delete re-entry, movement after delete, composite reuse pairs,
and unrelated cleanup witnesses. These are synthetic tests,
not positive device evidence.
