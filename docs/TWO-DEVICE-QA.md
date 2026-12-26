# Two-device acceptance — internal only

This is an operator/tester handoff, not a release. An installer or a green
regression cannot establish gameplay. The owner must approve a clean, separate
profile test before running the native game. No personal saves, credentials,
proprietary game binaries or raw logs should be uploaded or shared in GitHub.

## Before testers meet

- Download matching Windows and macOS QA artifacts from one successful exact
  source pair and check `QA-SOURCE.txt` and `SHA256SUMS.txt`. Do not mix builds.
- Windows: a standard local Windows account created for testing, a legitimate
  GTA IV CE 1.2.0.59 clean installation, cloud saves disabled **for the test**.
  The profile observer in [tools/windows-community-acceptance](../tools/windows-community-acceptance/README.md)
  is for a clean, unmodified game. Do not bypass its ASI refusal or use this
  clean observation as proof of the later module-loaded run. Use a separate
  fresh profile for module-loaded acceptance.
- Mac: the owner's legitimate 1.0.8.0 installation and the exact native
  rebuild in an approved isolated profile. No cross-user save copy or access.
- Have a trusted private LAN/VPN path between both machines. No forwarding
  public UDP 27890/27891. Do not use the official Community account/entry as a
  substitute for the private LAN test.
- Stop if the game folder, module, cloud-profile boundary or payload cannot be
  verified. A normal profile snapshot does not isolate a Windows guest save.

## The first supervised LAN session (Windows host, then Mac host)

| Step | Evidence to record (yes/no/blocked, brief observation) |
| --- | --- |
| 1. Open launcher, Game Setup, verify module | Correct game/build shown; no unexpected overwrite or repair bypass. |
| 2. Host a private LAN relay | Local invite shows actual bound IP/port, remains correct after selecting another server; discovery and game preflight succeed. |
| 3. Other device joins | Each actual game reaches playable world and sees the other avatar, not just server rows. |
| 4. Move, turn, jump, aim, enter/exit interior | Both observe movement/appearance; no freezing, crash, duplicate entity or disappearing control. Note exact failing action if any. |
| 5. Enter car, change seats, exit, re-enter and leave | Actual driver/passenger visible on both; local player not warped/deleted on seat loss; no orphan vehicle or remote mutation. |
| 6. Open F10, change one guest trainer permission, revoke | Guest actual action denied before grant and after revoke. Private host only. No power granted on reconnect without new authority. |
| 7. F3: race, taxi and Cops/VIP | Actual mode start/finish/reset and stable result, not menu labels; verify both players' state. |
| 8. Disconnect/reconnect; stop/start relay | Prior permissions, round, actor, vehicle and waypoint states do not return unexpectedly. |
| 9. Normal exit | No crash or lingering process; original user's saves untouched. |

Repeat with opposite host. Record actual observed session durations, platform
and source, not a guessed pass. If any row fails, reproduce on isolated profiles
and share only typed issue category, OS/build and minimal non-sensitive steps.

## Story and Community are distinct gates

Story tests require actual supported mission starts/checkpoints/failures/retry,
completion once on host, host save reload and unchanged isolated guest save.
Do not treat one free-roam pair or one mission as the whole campaign verified.

Community uses separate account and game profile, no LAN host/admin/trainer,
no campaign save. Public game entry is closed. Even if the control plane is
reachable, raw positions are not trusted evidence for vehicle ownership or
job rewards. Private isolated acceptance needs the exact native process/profile
and independently validated scene/vehicle/driver evidence before exercising
physical jobs, garages/apartments or game rewards. Virtual ownership and
TLS interoperability alone are not game acceptance.

## Minimal result to send to the maintainer

```
source: <exact 40-character QA source>
windows build: <supported build, not a path>
mac build: <supported build, not a path>
windows-host: <step 1–9 results>
mac-host: <step 1–9 results>
story: <not run / exact tested scenario + result>
community: <not run / exact authorized isolated test + result>
```

Do not include IP addresses, names of user profiles, real account IDs, bearer
keys, file paths, screenshots of personal settings or save contents. Review
results with both testers and the release checklist before publication.
