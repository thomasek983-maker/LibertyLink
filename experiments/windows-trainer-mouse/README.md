# Windows F4 mouse feasibility — local observation only

Production Windows F4 remains keyboard-only. The shared trainer UI already
has bounded hit testing, release-on-same-row semantics and typed permission
checks; neither the pinned Windows script's relative mouse native nor its
window-focus/render hook proves exclusive ownership of mouse input. In
particular, a DirectInput ASI loader or visible ImGui overlay is not evidence
that the game cannot also aim, fire or steer on a click.

This additive experiment provides a **read-only, offline** PE32 import
inventory from an owner-approved local installed game executable. It never
runs or modifies the game, hooks input, reads save files, sends data, or
records real mouse/keyboard events. It reports only allowlisted API/module
names from direct/delay import tables; names are normalized for comparison.
It does not print file paths, game bytes, game strings, or arbitrary imports.
No executable is shipped or fetched. Windows CE 1.2.0.59 remains the supported
native target; the scanner does not assert a game/version from a PE file.

Run only after the owner has approved the specific local installed executable
for this isolated input audit:

```powershell
python experiments/windows-trainer-mouse/inspect_input_imports.py "<approved-local-game-exe>"
```

A static import is not proof of actual API use. Absent imports, ordinal
imports, API-set aliases or dynamic resolution are inconclusive. The next
stage is separately supervised actual GTA input observation in a disposable
profile, then a proven scoped mouse provider with independently checked
focus, game-menu ownership, release/drain, loss/reconnect, no-fire/no-aim and
no-drive behavior. No input-changing hook is provided here. No trainer in
Community or permission bypass is introduced. Don't infer success from the
shared visual fixture or a visible cursor.

Synthetic test (not GTA):

```sh
python3 experiments/windows-trainer-mouse/test_inspect.py
```

The fixture exercises direct and delay imports (RVA/old VA), ordinal-only
imports and malformed/unsupported PE rejection without a real game file.

`pe_fixture.cpp` is a tiny original source for an actual MSVC x86 DLL import
fixture. Compile both ordinary and `/DELAYLOAD:dinput8.dll` variants when
validating on ephemeral Windows; inspect, never load or invoke either DLL.

[Validation run 51972466658](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51972466658)
passed four synthetic scanner cases and actual MSVC PE32 direct/delay import
fixtures on ephemeral Windows. Both original fixture DLLs were compiled and
statically inspected, not loaded. This provides a reviewed local audit tool,
not confirmation of the installed GTA IV input path or exclusive capture.
