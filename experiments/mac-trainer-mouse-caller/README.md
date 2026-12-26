# Experimental Mac F4 caller — source-only, NOT production

This experiment is independent of the normal macOS trainer patch, launcher,
native manifest, and build. The production F4 menu still truthfully shows
keyboard-only/unverified mouse. This directory generates a separate C++
translation unit for review; it never edits or replaces the existing
production trainer, adds the result to a target, runs a game, or activates
mouse control.

## Exact version boundary

- Production trainer transformation:
  LibertyLink `d57cdb8ab531ab65f7426eef47bab949a903260b`.
- Lawful public LPM source:
  `9bc800e54577fe1d6b11d122e1e016a362473b6e`.
- x86recomp source:
  `81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3`.
- The separate host provider experiment:
  LibertyLink `9179919cd35de1e073ec3482ef40a753786becf0`, and optional
  actual Apple compilation script
  `3e8e17f8fa9522d0baef9b2a029591430977c644`.
  It installs `runtime/hle/llmp_mouse_experiment.h` with
  `recomp::TrainerMouseRequest(uint64_t)` and
  `recomp::TrainerMouseRead()`. This caller consumes exactly that API,
  with `recomp::OnMainThread()` declared identically to the pinned
  `user32_window.h`, not a speculative GTA pointer native.

The SHA256 of the exact generated d57 production trainer text is
`277ab0f2344870f0a6bbe5f3b003ac64e7fc5650a7ba5a1cd34b1766c701fef9`;
the caller transform refuses a different input or existing output path.
The actual provider header SHA256 in the source test is
`eec78e48a7bd0afb20c3caff0763c7fd27b738088341aeefb57b374251d96a4c`.

## Caller safety boundary

Even if someone separately builds a reviewed runtime and adds this
experimental TU, both explicit env opt-ins would be required:
`LLMP_MAC_TRAINER_MOUSE_CALLER=1` and `LLMP_MAC_MOUSE_EXPERIMENT=1`.
Nothing here sets them in a real game or supplies a production action
caller. The unit fixture sets them only in its own mock process.

The caller requires the real runtime's main-thread check at every request,
sample, draw and intent. Its main-loop frame witness and WAIT must match the
same current frame. The visible, stable F4-only menu must have no
F10/F3/minigame or Community ownership; safe scene means existing
`TrainerLocalFreeRoam` (alive, existing ped, no mission/fade) plus verified
playing, player-control-on, not paused, and on-foot. It does not assume a
missing native is safe. No new permissions, player-control toggling,
or ownership evidence are invented.

An eligible open gets a monotonic, nonzero 250 ms runtime lease token;
the initial pending acquisition has a stricter 180 ms caller deadline.
A ready sample must match the epoch and finite normalized pointer
coordinates. After ownership, one invalid or missing sample immediately
cancels the lease and prevents reacquisition until explicit F4 reopen.
Closing, other menu ownership, missed WAIT, missing draw natives, cutscene,
loading/death/pause, Community bypass, or unsafe scene cancels it.
Only a genuinely owned provider sample enables the shared cursor/buttons.

The previous *presented* page/row/geometry signature includes page index,
visible list layout, item label/value/key/action/permission/lock,
ped and LAN rights/vehicle witness. A monotone presentation token and
existing shared `TrainerMouse` require release then press/release on the
same control and unchanged snapshot. Animation uses stable geometry only
after visible opening ≥.97. The caller verifies the current page and rows,
provider ownership, release coordinates and snapshot token again immediately
before interpreting the intent. A keyboard edge or physical held navigation
key resets the mouse pairing and takes priority in that frame. Hover only
selects a visible row; Back/Close/Up/Down only change local navigation.
A row release sets the existing Enter path, which still calls the exact
production `TrainerMayAct` / typed permission gate. No separate native
action path is introduced.

**Known boundary:** the exact host API reports only ready/not-ready, not
pending versus revoked. While initial acquisition is pending, a focus loss
is rejected/revoked immediately by the runtime, and no click is possible;
the caller cancels by its 180 ms pending deadline if it never owned a
sample. After a ready sample, focus loss cancels the caller on its next
read. The provider API is main-thread-only, so an unexpected off-main WAIT
or callback cannot call the provider from that thread; an atomic revocation
marker blocks dispatch/renewal, the next real main-loop tick cancels, and
the runtime's own 250 ms lease expires independently. Actual main-thread
WAIT cadence and focus/event ordering must be verified before live enablement.
These limitations are why the experiment has no production activation.

## Repeatable source checks (no game)

With separate exact public LPM and x86recomp sources (runtime already
patched by the separate 9179919 experiment in a disposable checkout):

```sh
PYTHONDONTWRITEBYTECODE=1 python3 experiments/mac-trainer-mouse-caller/test_caller.py \
  /path/to/pinned/lpm /path/to/experiment/x86recomp
# Generate a separate TU from the exact prepared d57 production trainer.
python3 experiments/mac-trainer-mouse-caller/patch_caller.py \
  /isolated/pinned/lpm/src/trainer.cpp /new/path/trainer_experiment.cpp
```

The fixture extracts the **actual generated experimental** keyboard/action
and presentation functions, uses the actual shared F4 layout/TrainerMouse,
actual production permission dispatcher, and actual provider header with
a deliberately mocked provider ownership API. It verifies the default
off, pending handshake, held-open click, fresh click, different release
row, locked permission, row/value/ACL mutation, keyboard page change,
scroll/back/close, simultaneous keyboard and mouse, provider loss and
revalidation immediately before action, unsafe scene/menu/native/thread
and missed ownership cancellation. No real SDL events, game input or
gameplay are used.

A genuine full generated C++ TU syntax compile was also performed against
exact pinned LPM, d57 shared adapter source, and the actual generated
provider header on Linux. The only platform stub was the existing minimal
TargetConditionals test header; this is not an Apple compilation or
link. No full runtime build, native capture, or actual in-game mouse action
has been verified. An approved isolated Apple ARM64 source and runtime
compile/link, then real gameplay/focus/Retina/fullscreen/held-click and
no-fire/no-aim/no-drive regression is still required before any opt-in
could be considered for a shipped build.

### Isolated Apple caller compilation (2026-12-26)

[Validation run 51971224063](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51971224063)
compiled the full exact separate generated caller TU into a genuine ARM64
Mach-O object on Apple Silicon. The actual provider API imports
`TrainerMouseRequest`, `TrainerMouseRead` and `OnMainThread` were checked;
the exact mocked-provider safety fixture passed on this runner. The runtime
provider dylibs separately linked in run 51970195655. Neither run loaded a
runtime or game, enabled a production input path, or proved actual GTA focus
and click ownership. Production remains keyboard-only.
