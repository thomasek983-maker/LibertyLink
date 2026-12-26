# Mac F4 mouse capture: **source-only opt-in experiment**

This directory is not imported by the normal Mac installer, native adapter,
launcher, or build. It has no LPM trainer caller and no actual game action.
The existing shipped UI must keep mouse input visibly unverified/disabled.

## Exact source boundary

- Liberty Pro Max `9bc800e54577fe1d6b11d122e1e016a362473b6e`:
  `trainer.cpp` leaves gameplay movement enabled; `NoInputWhileMenu` masks
  script-native results only. `widescreen.cpp:f_00B4D880` (GET_MOUSE_POSITION)
  is a guest pointer/native web-frame coordinate, not a host input-ownership API.
- x86recomp `81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3`:
  physical SDL events enter `PumpHostEvents -> DeliverHostEvent -> HandleSdlEvent`.
  Old mouse buttons flow to `EmitRawInput -> dinput8.cpp:OnRawInput`, then
  `SetKey` (including GetAsyncKeyState's pressed-since-last-call bit), then
  WM button messages. Motion and wheel also go to DirectInput and WM. SDL2
  games can use an independent host event sink; the experiment refuses capture
  with that sink. Synthetic TEST_INPUT/INPUT_LIVE and Background runs refuse
  capture because they bypass or alter the physical pump.

`patch_runtime.py` requires a clean **separate** x86recomp checkout at that
exact commit, validates each source anchor, and installs the experiment API.
It deliberately does not change the LPM build, pins, manifest, trainer patcher
or UI. Calling no API leaves the original dispatch untouched. Even a separately
built runtime must have explicit `LLMP_MAC_MOUSE_EXPERIMENT=1` and a reviewed
main-thread caller before capture can arm.

## Scoped capture contract

A future reviewed trainer caller may request a monotonically increasing,
nonzero open token with `recomp::TrainerMouseRequest(epoch)`, renewing only
while F4 alone owns the visible interactive presentation. Zero immediately
revokes any readable intent. The 250 ms lease, actual SDL keyboard/mouse focus,
matching guest active/focused HWND, same SDL window ID and HWND identity,
positive client dimensions and live relative mode must all pass. Background,
freed pointer, alternate sink, lost focus, resized/destroyed window, stale
token, elapsed or rollback time, unverified scope, or physical button mask
mismatch invalidate the capture. No source reads a guessed GTA memory offset.

The input gate begins at `DeliverHostEvent`, before any raw, Win32 key or
WM event delivery. It waits until existing physical buttons are released
and queued guest mouse messages have drained naturally. The exact
DirectInput callback validates *every* acquired mouse device under the
device lock: at least one scoped relative mouse, no unrelated HWND/absolute
device/held guest mouse button. It flushes only that mouse's relative axes,
button array and buffered events, and clears the HLE mouse-specific stale
pressed/toggle bits. Keyboard, pad and other-window messages remain untouched.
A separate full host pump then discards stale events before arming.
Only the matching owner window's mouse motion/buttons/wheel are suppressed.
A normal focus/keyboard event still follows the old path. On deactivation,
the matching owner's queued release and other mouse events are consumed
until a clean full pump sees focus and physical release; unrelated windows
remain unaffected. Destroyed/replaced HWND identity retires the old epoch.

The provider reports a **software pointer** in the existing normalized
0–1 client frame, moving by audited relative mickeys divided by the
pinned client's game width and height. It does not warp the host pointer,
toggle player control, use screenshots, or replace relative mode. A sample
can be enabled only while the exact captured epoch is ready; it contains
only left-button state and normalized coordinates, no action or permission.
Fast press/release pairs within one host pump may be dropped (safe).
The independent shared `TrainerMouse` state machine must still pair a
press/release on the same visible row/control and presentation token, reset
on loss/change, and send only a UI intent to the existing ACL-gated dispatcher.
No caller is included, and no Community/story/permission logic is changed.

## Repeatable local proof and limitations

```sh
PYTHONDONTWRITEBYTECODE=1 python3 experiments/mac-trainer-mouse/test_source.py /path/to/exact/x86recomp
# Optional, only in a separate disposable clean checkout:
python3 experiments/mac-trainer-mouse/patch_runtime.py /path/to/disposable/exact/x86recomp
```

Test compiles exact old pinned button/raw-delivery source, exact transformed
event routing/pump, exact scope callback and actual capture state machine
with a deterministic instrumented SDL/HLE facade. It reproduces the old
simultaneous RawInput/key/WM leakage, then checks capture isolation,
pre-existing held click/queued release, arming-pump stale clicks, pointer
motion, release barrier, focus loss, unrelated window/keyboard,
device scope, absolute axes, sink mismatch, epoch replay, lease/clock
rollback, size/identity replacement, physical mask mismatch and default
off. This is not a test of SDL's real Mac event ordering, the full
runtime/dylib build, GTA IV's cached controls, or actual trainer clicks.

**Do not ship or auto-enable this experiment.** Before any activation,
compile/link the exact patched runtime on Apple ARM64, review callback
library lifetime and actual DInput cooperative-level/thread usage, verify
that WAIT runs on the host main thread, validate full GUI focus/relative
pointer/retina/fullscreen behavior, and prove with a real game that
captured clicks do not fire/aim/drive or leak on close/focus loss. Test
pre-existing game state and all guest input paths. If any condition cannot
be proven, retain the existing honest keyboard-only mode.

## Apple ARM64 actual source compile/link gate (separate experiment)

The pinned LPM `CMakeLists.txt` only creates `gtaiv` when
`recomp_add_lifted(gtaiv_lifted, generated)` finds lifted proprietary game
code. **Neither LPM nor GTA IV is required for this gate.** Standalone
x86recomp's own `CMakeLists.txt` defines:

- `recomp_runtime` SHARED, containing the actual changed
  `user32_window.cpp` and `user32_input.cpp`, and linking
  `recomp_image`, `recomp_x87`, SDL3, Threads and private `recomp_gfx`;
- `recomp_dinput8` SHARED, containing the actual changed `dinput8.cpp`
  and linking `recomp_runtime` and `recomp_xinput` (which also links runtime).

Only those two build targets are requested. No EXE, generated source, game
assets, Steam login, user account, save data, application launch, library
load, installation, or runtime provider caller is involved. Keep the output
on an isolated Apple ARM64 runner, outside a real game or original checkout.

### Fast checkpoint: compile the three genuine translation units

On an **approved isolated native ARM64 Mac** with Xcode/CLT, macOS SDK
15+, Python 3, Git and an installed approved SDL3 development prefix:

```sh
# Obtain clean public runtime source separately only if not already supplied.
# git init /tmp/x86recomp-public && git -C /tmp/x86recomp-public fetch --depth=1 \
#   https://github.com/Awis13/x86recomp.git 81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3
# git -C /tmp/x86recomp-public checkout --detach FETCH_HEAD
SDL3_PREFIX="$(brew --prefix sdl3)" bash experiments/mac-trainer-mouse/validate_apple.sh \
  objects /tmp/x86recomp-public /tmp/ll-mouse-apple-objects
```

Set `SDL3_PREFIX` explicitly if SDL3 is provisioned outside Homebrew.
The script does not install or fetch packages. It rejects non-native ARM64
hosts, wrong source pin, dirty source or existing output. It clones the clean
public pinned source locally, runs the exact-source facade tests, applies
the independent source patch in the new directory, and compiles **all three
actual upstream TUs** against real SDL3 and Apple SDK headers with Apple's
Clang C++20, arm64-macos15 target, shared-library/export definitions and the
upstream `RelWithDebInfo` / `-ftls-model=initial-exec` flags. It checks
Mach-O arm64 architecture and experimental symbol presence/import in each
object. This checkpoint does not prove dylib link or behavior. Success is
explicitly labeled `PASS APPLE_ARM64_ACTUAL_OBJECTS (not linked...)`.

### Full source link checkpoint

The pinned upstream CMake requires version ≥3.25, Ninja, pkg-config, SDL3
CMake config, glslang and SPIRV-Cross CMake configs + their CLI shader tools,
an LLVM 22 root with `lib/libLLVMDemangle.a`, and the pinned public source
dependencies below. A full link also builds `recomp_gfx` with genuine
Metal/MetalFX and Apple frameworks; **macOS SDK 26+** is required because
`rt_denoise.mm` uses SDK-declared MTLFX temporal denoiser types (an
`@available` runtime guard is insufficient on an older SDK). The
deployment target can still be 15.0. ffmpeg is discovered optionally at
configure but video and audio targets are not needed by these two targets.
The lifter and x64 CRT dependencies are configured even when not built.

Review/provision these public dependencies at exact upstream-pinned commits
before invoking the link mode; no dependency fetch is performed by the
validation script. If not already present, a separately approved provisioning
step can clone/fetch and detach these public commits (as for x86recomp above):

| Local source directory | Public upstream | Exact commit |
|---|---|---|
| `SOFTFLOAT_SRC` | github.com/ucb-bar/berkeley-softfloat-3 | `5c06db33fc1e2130f67c045327b0ec949032df1d` |
| `COREMATH_SRC` | gitlab.inria.fr/core-math/core-math.git | `74fcd1094a316164c94481f40f5c9658439bee63` |
| `ZYDIS_SRC` | github.com/zyantific/zydis | `a2278f1d254e492f6a6b39f6cb5d1f5d515659dc` |

Initialize the Zydis `dependencies/zycore` submodule at its exact gitlink
(`git -C "$ZYDIS_SRC" submodule update --init --recursive dependencies/zycore`);
the script checks that SHA and cleanliness. If the public CORE-MATH server
or any package/pin is unavailable, the link gate is blocked: do not substitute
another source, stub the API, or claim a successful dylib link.

```sh
export SOFTFLOAT_SRC=/tmp/softfloat-public
export COREMATH_SRC=/tmp/coremath-public
export ZYDIS_SRC=/tmp/zydis-public
export SDL3_PREFIX="$(brew --prefix sdl3)"
export GLSLANG_PREFIX="$(brew --prefix glslang)"
export SPIRV_CROSS_PREFIX="$(brew --prefix spirv-cross)"
export LLVM_PREFIX="$(brew --prefix llvm@22)"
bash experiments/mac-trainer-mouse/validate_apple.sh link \
  /tmp/x86recomp-public /tmp/ll-mouse-apple-link
```

This first performs the genuine object checkpoint, then runs standalone
upstream CMake with explicit Apple compilers, SDK, arm64 architecture,
15.0 deployment, C++20, pinned `FETCHCONTENT_SOURCE_DIR_*` overrides and
`FETCHCONTENT_FULLY_DISCONNECTED=ON`. It builds only `recomp_runtime
recomp_dinput8` using their original target definitions. The gate checks
both produced dylibs with `lipo`, `nm` and `otool -L` (ARM64, runtime
exported capture API, DI quiesce registration import and linkage against
the actual runtime). No dylib is loaded. Link success is explicitly
labeled `PASS APPLE_ARM64_RUNTIME_DYLIB_LINK (not loaded...)`.

**Evidence boundary:** the source and shell script were prepared/audited in a
Linux workspace; Bash syntax and rejection of Linux were checked there,
but the actual Apple compilation and dylib link require the approved native
runner to execute the above script. Both checkpoints are independent of
real mouse/game testing. Production keyboard-only mode and the opt-in
experiment's no-caller/default-off boundary remain unchanged.

### Isolated Apple object checkpoint (2026-12-26)

[Validation run 51969672107](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51969672107)
on exact experiment source `3e8e17f8fa9522d0baef9b2a029591430977c644` passed the
actual source `user32_window.cpp`, `user32_input.cpp` and `dinput8.cpp` Apple
ARM64 object compilation with SDK 27.3 and genuine SDL3 headers. Exact expected
capture exports/imports were checked. This is stronger than the instrumented
facade but is still compile-only: no dylib loading, trainer caller, game input
or real capture activation was verified. The production build remains
unchanged.

### Isolated Apple dylib link checkpoint (2026-12-26)

[Validation run 51970195655](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51970195655)
used the exact same experiment source and the pinned original CORE-MATH commit
from a verified mirror after the upstream GitLab was unreachable. Both real
Apple ARM64 dylibs linked and symbol/linkage checks passed. Installed
SPIRV-Cross static libraries emitted newer macOS version warnings, so this
result alone is not a compatibility guarantee on macOS 15 or other older
systems. Nothing was loaded or activated in GTA. An independent
[caller prototype](../mac-trainer-mouse-caller/README.md) remains outside
production until real input ownership and no-gameplay-leak tests pass.

[Deployment metadata audit 51972976515](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51972976515)
rebuilt the exact official SPIRV-Cross release pin 9386697ee5848b5244ebd39009568822a9d915bb
inside the isolated temporary runner workspace using the 15.0 deployment
target. Both actual ARM64 provider dylibs linked, local SPIRV-Cross resolution
and 15.0 Mach-O minos metadata were checked; the SPIRV-Cross static-library
warning disappeared. Installed SDL3, glslang and SPIRV-Tools dynamic libraries
still warn that their own minimum macOS is 27.0. Do not equate this metadata
with a runnable older-OS build or enable input; no game or dylib was loaded.
