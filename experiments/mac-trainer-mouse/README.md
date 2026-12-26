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
