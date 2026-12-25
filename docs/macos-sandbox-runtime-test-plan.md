# Mac self-test against the isolated Parallels guest: write-denied launch plan

The owner has requested an independent crossplay test through Parallels. This does **not** make a production game profile disposable. Use only a locked candidate whose complete lifted Mac executable, relay, and Windows ASI/launcher have been verified against the same source commit. Follow `actual-crossplay-verification-runbook.md`: no gameplay during an active user's game, no heavy rebuild during CI, and no use of ordinary saves or production app pointer. Coordinate the actual start/stop with the project coordinator and the isolated Windows VM owner; no unexpected VM start/reset or game launch.

## Why a second layer is necessary

The pinned x86recomp `DataDir()` uses `XDG_DATA_HOME/<game id>` when set, and its normal guest drive and install-write overlay use that directory. The Mac port's two save-sync paths both check `GTAIV_SAVE_SYNC=0` before any sync; achievements are explicitly disabled by environment. `--no-launcher` bypasses the GUI launcher and allows the pinned game binary to use the supplied game folder. Those program paths are source-backed, not a proof of runtime save/file-handle isolation. To protect the current user's data without taking over their normal launcher, add a kernel-enforced process sandbox as an independent barrier, plus a unique internal test HOME and XDG root. The configured approved game is outside the actual user's home, and the normal data root resolves within the actual user's home; these conditions were checked read-only without exposing the configured paths or reading any save. Recheck both before launch. The candidate app is external scratch, not the existing app. The external volume mounted `noowners` must not store the test data, saves, or logs.

On the actual Mac, `sandbox-exec` was available. A **synthetic-only** trial successfully wrote a new file inside an allowed directory, denied reading a protected fixture, denied writing outside the allowed directory, rejected equivalent symlink escape reads and writes, left the protected fixture unchanged, and allowed a synthetic loopback UDP datagram. The script tested below uses the same policy shape; no GTA process, actual user file, or VM was touched. `sandbox-exec` is a local runtime precondition, not a portable supported app distribution mechanism. There is no claim of successful game execution under this policy until it is genuinely attempted in the isolated environment. If the policy cannot be verified in the final execution environment, the game cannot run within it, or any dependency requests an unrelated filesystem allowance, stop and use a separate user/VM instead of loosening the protection. A user-selected fresh local test macOS account is an additional independent isolation option.

## 1. Prepare an isolated local test root (only after the build and actual test go-ahead)

- Confirm the matching CI run and candidate, the actual candidate binary hashes and ad-hoc signature, the intended VM isolated profile/Steam 1.2.0.59 game installation and matching ASI/relay artifacts, the correct private VM-reachable Mac host interface, both games closed, and no existing relay conflict. Do not stop or change other running processes. Ask if current VM/game state is uncertain. On the Mac, the owned game's executable hash must match exactly the 1.0.8.0 hash in the candidate lock; candidate app must be the new scratch binary, and current production version/pointer remain untouched.
- The current `HOME` and normal application's data root must resolve canonically. Check that the selected legitimate game folder and scratch app do not lie inside the real home, and that no external redirected ordinary save location would bypass the home-denial rule. Do not inspect/read the old save slots. Stop if these conditions cannot be established. If the user has an XDG_DATA_HOME override, deny that ordinary directory too or use a separate local account; do not guess.
- Prepare two fresh test profiles, one for each platform. On Mac, use a unique owner-private directory within internal `/private/tmp` (or another approved internal owner-private test root). Never copy, alias, or hard-link real saves into it. It is intentionally empty so the game starts a new test campaign. Set `HOME`, `CFFIXED_USER_HOME`, and `XDG_*`/`TMPDIR` to directories inside this root, and preserve the original environment only for recording the canonical old home before sandbox startup. If more internal space is needed, stop rather than move to the `noowners` external disk or remove unrelated files.

The following skeleton **must not be run until the coordinator authorizes the actual launch**. `CANDIDATE_BIN`, `OWNED_GAME_DIR`, `RELAY_HOST`, and `RELAY_PORT` are explicit approved local inputs, verified against the same candidate and private LAN plan. The exact candidate build is not yet a tested runtime artifact. Use a confirmed local IP address reachable from the disposable Windows VM; don't expose the relay publicly or use another network user's IP. The relay is a separate verified candidate binary, run only when no existing process occupies the chosen port; test with manual F10 first, so `LLMP_AUTO_JOIN=0` and vehicles off until the on-foot baseline is stable.

```bash
# Run from the coordinator-approved isolated test session only.
set -euo pipefail
umask 077
: "${CANDIDATE_BIN:?exact candidate scratch app executable}"
: "${OWNED_GAME_DIR:?verified authorized 1.0.8.0 game folder}"
: "${RELAY_HOST:?verified VM-reachable private host address}"
: "${RELAY_PORT:?unused approved UDP port}"
real_home=$(cd "$HOME" && pwd -P)
# Require no inherited XDG override unless explicitly incorporated in protected roots.
test -z "${XDG_DATA_HOME:-}"
# Verify CANDIDATE_BIN and OWNED_GAME_DIR canonical locations are outside
# real_home and the ordinary data root resolves within the protected home.
# Recheck locked binary + game SHA-256, free internal disk and no active game/VM work.
root=$(mktemp -d /private/tmp/LibertyLink-MacTest.XXXXXXXX)
root=$(cd "$root" && pwd -P)
chmod 700 "$root"
mkdir -m 700 "$root/home" "$root/data" "$root/config" "$root/cache" "$root/tmp" "$root/logs"
# Fresh root: no copied saves, symlinks, hardlinks or redirected paths.
cat > "$root/write-denied.sb" <<'PROFILE'
(version 1)
(allow default)
(deny file-read* (subpath (param "REAL_HOME")))
(deny file-write* (require-not (subpath (param "TEST_ROOT"))))
PROFILE
chmod 600 "$root/write-denied.sb"
# Repeat the tested guard on a dedicated synthetic sibling fixture, not a real save.
# Proceed only if protected reads/writes and symlink escape are actually denied,
# allowed test writes work, and the synthetic fixture's bytes remain unchanged.
# Launch uses a whitelist of env values, not the original launcher preferences.
cd "$root"
/usr/bin/env -i PATH="/opt/homebrew/bin:/usr/bin:/bin:/usr/sbin:/sbin" \
  HOME="$root/home" CFFIXED_USER_HOME="$root/home" XDG_DATA_HOME="$root/data" \
  XDG_CONFIG_HOME="$root/config" XDG_CACHE_HOME="$root/cache" TMPDIR="$root/tmp/" \
  LANG="en_US.UTF-8" GTAIV_SAVE_SYNC=0 GTAIV_ACHIEVEMENTS=0 GTAIV_STEAM_ACHIEVEMENTS=0 \
  GTAIV_CONTINUE=0 GTAIV_SKIP_INTRO=0 GTAIV_TRAINER=1 GTAIV_GFX=metal \
  GTAIV_LOG="$root/logs/native.log" LLMP_NATIVE_HOST="$RELAY_HOST" \
  LLMP_NATIVE_PORT="$RELAY_PORT" LLMP_NATIVE_VEHICLES=0 LLMP_AUTO_JOIN=0 \
  LLMP_NICKNAME=HostTest LLMP_UI_LANGUAGE=en \
  /usr/bin/sandbox-exec -D "REAL_HOME=$real_home" -D "TEST_ROOT=$root" \
  -f "$root/write-denied.sb" "$CANDIDATE_BIN" --no-launcher --game-dir "$OWNED_GAME_DIR" \
  > "$root/logs/stdout.log" 2> "$root/logs/stderr.log" &
test_pid=$!
# Track only this exact launched test PID. Never kill unrelated GTA IV or VM processes.
```

This policy allows unspecified system reads and IPC but forbids direct filesystem reads from the ordinary real-home subtree and direct file writes anywhere outside the new test root, including the owned game folder and candidate app. `HOME` and `XDG_DATA_HOME` are explicit test roots; direct real save reads/writes are independently blocked even if path selection fails. Cloud save and achievement integrations are disabled. The sandbox's synthetic proof covers direct filesystem operations and symlink traversal, not arbitrary privileged system services or all possible malicious process behavior. If normal paths are redirected to elsewhere or any user-data write is observed, stop. The policy does not constrain the VM: Windows' isolation must be proven separately. If Metal/SDL, system services, or the game require a denied operation outside test root, treat it as a blocked test; no broad additional read/write exceptions merely to start a game.

If available and authorized, inspect only this exact candidate process's open file descriptors (filtered to save-path classification and aggregate counts, not raw paths or contents) and note whether every observed game save handle resolves inside the disposable XDG data tree. Polling open handles does not prove all transient writes; a game-runtime file-open/write witness or stricter independent test account remains necessary before a positive claim about save/reload. Round 5 does not incorporate the optional Mac save FD audit patch, so do not modify the locked candidate to add a diagnostic mid-test or claim verified save/reload from its synthetic fixture. Initial crossplay crash stability only requires a fresh disposable profile plus proven direct write-barrier; story/save acceptance remains blocked without runtime evidence of actual expected writes/reload. Do not inspect any normal save file to compare it.

## 2. First actual self-test with Parallels

- Use the exact same locked commit on both sides; do not install an earlier round's ASI into the VM or substitute the user's existing RC5.1 Mac build. The VM side must use a separate authorized Windows game/test account with verified non-shared local data root and no cloud sync; ordinary guest draft is not enough. Confirm launch of the actual official 1.2.0.59 Steam game instance in the disposable isolation before proceeding. No switching accounts or cloud options on a real primary profile. If Windows isolation remains unproved, **do not launch either game for crossplay**; report that blocker.
- Start only the matching relay bound to the confirmed private host-side VM-reachable interface and unused nonprivileged UDP port; no router/firewall changes, no external traffic exposure, no shutdown of any other server. Verify private reachability/nonce diagnostics from both test instances and exact host election. Keep the candidate's optional environment/traffic/story/combat/mission/camera/experimental modes disabled initially. Start Mac and VM games separately and manually join via F10 in their fresh disposable profiles (Windows safe replica mode, on-foot baseline). If a fresh profile is still in intro/initial story, only progress the disposable instance; no copying real saves to shortcut. A passing socket exchange without both native games actually playing does not count as gameplay.
- Perform the outdoor first-join, repeated disconnect/reconnect, and ordinary interior fresh-host/reconnect scenarios in the parent runbook. Record exact elapsed durations, candidate SHA, platform/replica mode and whether the known Mac/Windows crash signature occurred; record sanitized class and observed guard counters only. No raw crash output, private paths, IPs, game files, player/account IDs or saves leave the test root. Escalate from Windows safe to player-tasks/full and vehicles only after prior real in-game tests pass. Do not claim full co-op, save synchronization or local avatar replacement from a safe-mode crash-free run.
- Close the exact isolated game instances gracefully; if hung, stop only the known test PID/VM instance after coordinator review. Confirm the production app/pointer and normal game install were unchanged, no ordinary user data access was required, no active runner disturbed, and the private relay is stopped if it was created solely for this test. Retain the disposable test root and local read-only evidence until the coordinator authorizes cleanup; never remove the user's actual saves or change the production launcher. If no confirmed fresh playable native session can be achieved, report BLOCKED/FAIL with what actually occurred rather than a passing gameplay claim.
