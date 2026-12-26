# Private, actual Windows GTA IV baseline acceptance

This tool gathers observations on a real, legitimately installed GTA IV
1.2.0.59, not a synthetic network player. It is intentionally **not** a
Community launcher and cannot enable gameplay. It neither starts nor stops
GTA, modifies installed files, creates a Windows user, modifies cloud
settings, reads story-save contents, connects to a server, or accepts a
CSV/report as launch authorization.

## A supervised test on an actual Windows PC

Use a distinct, already-created **standard local Windows account** dedicated
to the test. Do not use the owner's ordinary story account, an elevated
game process, or an account with existing GTA saves. The protected story
account must not be used by this tool. Obtain the two Windows SIDs privately
(for example, run `whoami /user` in each account's own normal session).
Only the disposable account runs the steps below. Do not publish the SIDs,
game installation path, Procmon trace, or account details.

1. Back up story saves separately first; close GTA and the Steam/Rockstar
   launchers. Disable cloud saves in the test account's legitimate game
   platforms and confirm that no existing story data will be downloaded.
   These settings need a separate human review. The harness does not
   silently change or certify them.
2. Use a clean, supported copy of GTA IV owned by the tester, without ASI
   loaders or LibertyLink payload. Obtain Microsoft's official Sysinternals
   Process Monitor separately. Have an authorized operator supervise the
   capture if elevated observation is necessary; the **game and harness stay
   non-elevated**, in the disposable account's normal interactive session.
   Capture process/thread and filesystem events, including the complete
   actual game's process lifetime, not just successes or save paths.
   [Official Process Monitor documentation](https://learn.microsoft.com/sysinternals/downloads/procmon)
3. From this checkout in the standard disposable account, run (substitute
   the two actual SIDs and local GTAIV install folder):
   ```powershell
   dotnet run --project tools/windows-community-acceptance/Acceptance.csproj -c Release -- --observe "<disposable SID>" "<protected story SID>" "D:\Games\GTAIV"
   ```
   The existing preflight must pass first. If it refuses (including a
   redirected folder, unproven ACL, or visible running launcher), stop and
   investigate; do not bypass the guard or change protected ACLs merely
   to pass the test.
4. After the tool prompts, begin a complete trace and manually start GTA IV
   using the legitimate Steam/Rockstar launch path. With the game running,
   enter the exact GTAIV.exe PID shown in Task Manager > Details. The harness
   pins that process using query/synchronization rights only, checks that
   it appeared after preflight, that its underlying image is the selected
   version, and that its primary token has the same local nonadmin SID,
   interactive session and canonical profile. A PID, image name or user
   assertion by itself is not considered proof.
5. In this disposable account only, create a new local save in game. Do not
   import, load or copy an existing story save. Close GTA normally; the
   observer will stop waiting after 15 minutes or Ctrl+C without killing
   anything. Stop the trace; filter the display to the exact GTAIV.exe PID
   from this observed run, retain **all** events for that process including
   Process Start and Process Exit, and export displayed events as CSV inside
   the disposable profile (not its real story counterpart).
6. When prompted, enter the CSV path. The tool checks the observed process
   start/exit times (in local time), exact PID and image name, successful game
   save writes inside the disposable profile, protected root accesses
   (including denied attempts), potentially foreign save paths and unusable
   path spellings. It rejects missing/out-of-order boundaries, foreign rows,
   long/oversized/malformed traces, and unlinked-path failures. Exporting a
   small trace with only successful save operations is invalid.

The printed JSON shares evidence categories/counts and the public game
executable hash only, not SIDs, save paths, trace content or account tokens.
Keep the raw CSV local. Exit **3** means the narrow trace review looked
consistent; **2** means blocked/inconclusive. Neither means the actual game
is safe to start as Community. The separate `--self-test` command exercises
portable trace parsing with synthetic rows; it proves no actual profile I/O.

## What an actual positive run does and does not establish

A pinned actual process, matching token and matching trace produce useful
local evidence about a clean game running in the disposable profile. A CSV
export can be incomplete or edited, and a trace covering one image cannot
certify helper/cloud processes or exclusive engine object ownership. A
reviewer must inspect the full original capture, cloud configuration,
other relevant launcher/service processes and actual resulting save path.
This harness never flips `VerifiedProfileEvidence.CanLaunch`.

Next live acceptance still requires (1) a reviewed Community launch
coordinator started inside the same disposable user, with the exact native
process produced by the official launcher and verified process lifetime,
(2) the actual GTA native CIP2 pipe peer binding under CurrentUserOnly
(no production integration or public endpoint yet), (3) actual game file
I/O and cloud isolation with the adapter loaded, (4) exact engine-owner
allocation identity that survives handle reuse and safe cleanup, then
(5) private Windows/Mac play, reconnect, despawn and save/reward regression
tests. Never select an unrelated GTA PID as a production pipe peer just
because this baseline observer has validated its identity.
