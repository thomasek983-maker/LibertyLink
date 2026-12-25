# Native Windows draw-list null-copy guard

The pinned Windows adapter's upstream already contains a bounded guard for the engine draw-list copy routine at static VA `0x008DC9E0`, which can otherwise fault at `0x00DF969A` when an entity's render data is not ready. An ordinary upstream startup installs that hook, but LibertyLink's deferred native startup previously skipped it.

The patch reuses the upstream detour verbatim (zero-filled buffer for null, nonzero copies up to 4096 bytes; unmodified normal copies). The only new fixed-address hook in the native path is this existing copy guard. The two broader legacy render/model-swap hooks are unchanged and not enabled by this fix. The exact supported version (1.2.0.59) is checked again, and the intended address must be in an executable committed image page belonging to the game. Both MinHook creation and enabling must succeed with a non-null original trampoline; otherwise multiplayer activation stops before native WAIT/script hooks or any remote entity creation. On successful activation the diagnostic log records the guard and periodically reports the count of substituted null copies. The normal upstream startup path is unchanged.

Run the fixture against the exact locked clean source (no game installation needed):

```sh
python3 tests/windows_draw_copy_guard_fixture.py /path/to/clean/iv-coop
```

The fixture extracts the actual transformed guard and unchanged original detour, then runs synthetic setup, pass-through, exact 0x370-byte null copy, bounded size, rollback and reporting tests. The generated startup module and guard were also cross-compiled for Windows i386 against the actual Windows and MinHook headers; the unrelated legacy render callback's existing MSVC-only SEH body was stubbed solely in the MinGW compile fixture. Full MSVC build, detour activation in a real executable, and live Mac-Windows gameplay remain to be verified. No saves or game files are modified by this change.
