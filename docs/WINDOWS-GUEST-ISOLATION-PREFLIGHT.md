# Windows guest isolation preflight (not runtime certification)

## Actual behavior in this branch

Normal remote JOIN remains available with the existing explicit warning that GTA uses the player's own normal saves and that the game and cloud may change them. The host still uses the normal profile with a verified prelaunch backup. Neither copying nor a static audit is runtime isolation.

The opt-in Game Setup **Prepare guest save copy** action (manual cloud-off confirmation, game/PlayGTAIV closed) creates a fresh local per-session Documents-shaped tree:

```text
%LOCALAPPDATA%/LibertyLink/guest-sessions/<random id>/
  manifest.json                           schema 2; relative profile/slot, bytes and SHA-256
  Documents/Rockstar Games/GTA IV/Profiles/<profile>/SGTA4nn
```

All ancestors must be local plain directories, and the destination cannot overlap the original source. Source save streams are opened read-only, with write/delete denied for the brief copy, then verified byte-for-byte before releasing the handles. The prepared tree is verified before moving it from a pending directory; the fresh ready session is revalidated against its manifest, rejecting unknown entries, modified slots, linked folders/files and legacy schema. A damaged/interrupted pending draft stays separate for inspection. No restoration operation changes an actual save; guest drafts may be kept or discarded independently, and nothing uploads them. The current launcher deliberately does **not** make GTA use the draft. Sample lexical routing maps only known full absolute SGTA4 slot paths into an independent profile copy; it rejects relative paths, traversal, ADS, unexpected profile files and overlapping destination. This policy does not prove Windows path canonicalization across hardlinks, NT aliases or child processes.

The explicit preparation also attempts a bounded read-only PE32 import assessment on the selected official version 1.2.0.59 game executable. No executable bytes or personal paths are included in the assessment: it lists only allowlisted static Known Folder imports and flags other folder calls, direct file access, dynamic resolution, ordinals and delay imports. These are possible gaps, not proof either way. Missing or unsupported executable does not stop independent draft creation or ordinary JOIN.

### Opened-file preflight evidence

The Windows launcher validates actual opened file handles before and after the independent copy and ready-draft check. `GetFileInformationByHandle` must report a regular disk file with exactly one hardlink, and `GetFinalPathNameByHandleW` must match the expected absolute local DOS path (after removing only the ordinary `\\?\` prefix). Unknown handle evidence, alternate streams, network/device paths, reparse ancestors, or a different path fails closed. Source read-share locks remain held through the full copy and publication; reopened expected paths must identify the same Windows volume/file index. The ready check holds all draft slot handles through the complete manifest/directory recheck and rejects unknown root entries as well as profile extras. The original source listing must still match. No prior draft or save is overwritten. This closes the matching-content hardlink/alias loophole in the preflight; it does not establish a permanent file lease after the verifier returns or protect against an external mutation after verification.

Portable fixtures exercise the pure evidence decision, synthetic copy, ancestor rejection, root extras, source-list change and whole-host-source locking. On Windows only, the fixture creates actual hardlinks in its disposable temporary tree and verifies that both a slot and manifest hardlink are refused. A Mac/Unix run explicitly skips native Windows link-count/path checks; neither a portable PASS nor successful Windows-target compilation is actual Windows runtime evidence. The prepared draft still is **not** used by GTA IV. No profile redirection, account creation, cloud change or game launch is introduced.

## Standalone native candidate (not in game build)

`game-client/windows_guest_folder_redirect.h` is an experimental independent test helper. The entry points are expressly named `install_for_test_process` and `remove_from_test_process`; the game patcher does not include them. They inspect only the current x86 executable's loaded import address table, reject unsupported directly imported shell folder calls, validate preexisting import pointers before replacing them, and transactionally replace only the known Shell Documents APIs. Current user Documents requests resolve to a caller-supplied local plain directory; other folder requests pass through. ANSI conversion cannot silently substitute characters, and unsupported Documents flags/tokens fail rather than fall back to the original. The fixture uses a fresh directory, checks API results and performs a synthetic write exclusively there before restoring the original import pointers. This candidate requires a quiesced single-thread caller and is not sufficient to redirect all GTA/launcher save I/O. It is not a security sandbox. The fixture now also rejects an API-set Shell alias, a missing named-thunk table, a nonzero delay-import table, or an unsupported named folder call in any module before changing any pointer. The static assessor reports these as unpatchable or outside coverage, rather than counting a fallback FirstThunk or API-set as a supported Shell import. Direct filesystem, dynamic resolution and unrelated ordinal imports remain outside the fixture’s coverage. This does not address Steam/Rockstar child processes, pre-ASI I/O, cached paths, or cloud saves.

## Validation

Portable synthetic fixtures:

```sh
dotnet run --project tests/windows_guest_session_fixture/Fixture.csproj -c Release
dotnet run --project tests/windows_save_import_audit_fixture/Fixture.csproj -c Release
```

The native test executable is built separately and is never shipped with the game adapter. On a disposable 32-bit Windows toolchain/runtime:

```text
i686-w64-mingw32-g++ -std=c++20 -Wall -Wextra -Werror tests/windows_guest_folder_redirect_fixture.cpp -o guest-folder-redirect-fixture.exe -lshell32 -lole32 -luuid
guest-folder-redirect-fixture.exe
```

The portable fixtures cover manifest verification, mapped guest-only writes leaving original saves byte-identical, protection against unexpected entries and interrupted copy, original cloud/process gates, path refusal and bounded synthetic-PE parsing. Native Windows-only junction checks and actual Shell API fixture execution must be run separately on a disposable Windows session. Compiling a PE32 fixture on Mac is not running it.

## Release gate: what remains necessary

- Run the native fixture in actual Windows, then read-only inspect the exact installed official 1.2.0.59 build; verify early save API call paths before enabling any game hook. Directly imported Known Folder APIs do not catch all dynamic Shell calls, direct Win32/CRT paths, NT aliases, or existing launcher/cloud processes. Local environment variables alone cannot prove routing under Steam/Rockstar.
- Establish a process-local, startup-verified binding and a positive protection witness for the selected guest draft before any save access. Never silently fall back to real profile for an explicitly isolated request. Unverified isolation must not be presented as certified or disable ordinary remote JOIN.
- Use an independently disposable Windows profile/test copy with the user's cloud already disabled manually (do not change global cloud preferences, accounts, registry or original saves). Test initial load, autosave, manual save, new slots, checkpoint/retry, disconnect/reconnect, normal exit and crash recovery; prove original profile files and directory entries stayed unmodified and guest writes appeared only in the draft. Also establish full host-authoritative story progression/restore independently.
- No cloud toggles, user-account sandbox creation, actual save relocation/junction swap, hardlink substitution, save suppression based on guessed native hashes, game DRM changes, or actual game/VM launch have been performed. Until runtime coverage is verified, Windows guest isolation remains a 1.0 blocker.
