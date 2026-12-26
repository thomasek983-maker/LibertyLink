# Windows Community disposable account preflight (no launch)

This independent, read-only gate is **not** WindowsGuestSession or the LAN
copy/backup path. It prepares no guest draft and reads/copies no campaign
save. It does not create a Windows account, change registry/cloud settings,
terminate existing processes, install anything, start GTA IV or certify a
game. Use an existing disposable local standard Windows user or VM, chosen
and prepared manually by the operator.

## API for later launcher integration

`WindowsCommunityProfile.Inspect(disposableWindowsSid, protectedStoryWindowsSid)`
returns a `VerifiedProfileEvidence` object. Its construction is internal to
the actual Windows inspection; the portable lexical policy/fixture cannot
produce an approval. `PreflightPassed` records only the OS/profile checks.
`CanLaunch` is unconditionally false; blockers always include
`actual-gta-file-io-witness-missing` and
`actual-cloud-sync-isolation-witness-missing`. A later separately reviewed
runtime witness is necessary before changing this gate. No confirmation
checkbox, environment variable, CLI flag or remote response can enable it.

Inspect verifies the process's actual local Windows user SID, a distinct
registered protected story SID, no thread impersonation, a primary
interactive standard medium-integrity token, no full/limited elevated token
or administrator group even if marked deny-only, and no AppContainer. It
compares ProfileList metadata (read-only), the actual token's user profile,
and Windows Known Folders. Documents, Local and Roaming AppData must be
direct canonical descendants of the selected profile. Both profiles must be
distinct nonoverlapping fixed local NTFS directories. Reject UNC/device,
traversal, ADS, DOS device names, short aliases, trailing dots/spaces and
reparse points on all ancestors. Directory handles are checked against the
OS actual final path; current profile, AppData and Known Folder leaf DACLs
must grant the current user private access, permitting only the current
SID, SYSTEM, Administrators and inherit-only CREATOR OWNER.

For the other account's registered protected root, only directory metadata
handles and access probes are opened (`OPEN_EXISTING`), never its directory
listing or any files. Actual canonical-root metadata must be available and
the current token must be denied directory-list/add-file/add-subdirectory,
extended-attribute access, child deletion, attribute mutation, deletion,
DACL changes and owner changes. If metadata isn't available under the standard token, this
preflight refuses instead of requesting admin privileges. This is not a
proof of ACLs on every child of that protected account. The selected
disposable account's known `Rockstar Games\GTA IV` and
`Rockstar Games\GTAIV` directories under all three selected Known
Folders must each be absent or empty. Both aliases are checked; an empty
alias cannot hide a populated one. Existing game directories are opened
without following the final reparse point and checked for actual canonical
path, directory type and private ACL. Only the same validated directory
handle is queried for entries using
[GetFileInformationByHandleEx / FILE_FULL_DIR_INFO](https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-file_full_dir_info);
no child file contents or names are logged. Missing, nonempty, inaccessible
and malformed observations are distinct; only missing or verified empty
passes. Common game/Steam/Rockstar process names must not be visible.
The result is still a snapshot, not a lock across a later actual launch.

Keep returned SIDs and actual paths local; never upload or log the full
evidence object. The CLI outputs only the three redacted fields
`preflightPassed`, `gameLaunchAuthorized` and `blockers`.

## No-game validation

```powershell
dotnet run --project tests/windows_community_profile_fixture/Fixture.csproj -c Release
```

Portable fixtures check SID/path rejection, component-boundary containment,
both known game aliases using a real temporary directory tree, bounded
directory-buffer parsing and read-only gate refusal. On a real Windows
runtime, additional tests exercise actual SDDL evaluation, wrong actual
token, directory-handle canonicalization and enumeration, private/nonprivate
DACLs, populated alternate aliases and direct/ancestor/game-alias junctions
in only a disposable temporary folder. No real profile is modified.
Running this suite on Linux tests only the portable policy.

## Practical positive preflight (operator-run, no game)

1. Choose an already disposable local standard Windows login with an
   independently distinct SID from the normal story account. Use a disposable
   VM if desired, but the VM alone doesn't prove account/game isolation.
   Confirm the actual normal profile account SID separately before switching,
   for example using `whoami /user` in that account. Do not copy saved games,
   log in as administrator, redirect Documents or use an existing campaign
   account as the disposable test profile.
2. In the disposable login, close GTA IV, Steam and Rockstar/cloud launchers
   by normal means. Obtain its SID with `whoami /user`. Keep both SIDs local.
   Do not run Steam/Rockstar or edit cloud settings through this harness.
3. Build and execute the fixture inside that ordinary login:
   ```powershell
   dotnet run --project tests/windows_community_profile_fixture/Fixture.csproj -c Release -- --inspect "<disposable SID>" "<protected story SID>"
   ```
   Exit 2 means preflight refused; exit 3 means read-only preflight passed
   but launch remains blocked. Exit 0 is reserved for the synthetic test
   suite. Share only redacted blocker codes, not paths or SIDs.
4. A future real-game acceptance must separately prove the exact game
   binary and independently disabled cloud sync across Steam/Rockstar and
   any sync process, actual file operations under the disposable account
   (including shared installation paths, other profile/save variants,
   hardlinks/NT aliases and child launchers), and no normal campaign
   access, writes or fallback through startup, autosave, exit/crash and
   relaunch. Revalidate profile/identity immediately before any proposed
   launch, with a durable runtime observation and tested failure handling.
   A private-path metadata snapshot and manually closed launchers cannot
   satisfy those requirements or prevent same-account concurrent changes.

No actual Windows account/game/cloud inspection was performed during source
development. This is a conservative preflight only; the Community gameplay
release gate remains blocked pending actual Windows and Mac acceptance.
