# LibertyLink 1.0 acceptance evidence — development checkpoint

This is an evidence ledger, **not a released 1.0.0 or a claim that GTA IV has
been played successfully**. The official gameplay entry and registration gates
remain closed. No game files are included; do not expose the unauthenticated
LAN relay publicly.

## What has been exercised

| Capability | Verified evidence | Unverified game behavior |
| --- | --- | --- |
| Windows desktop | Actual native Windows v2 status and Tauri build [51956768982](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51956768982). Full exact Win32 ASI, Tauri, exclusive UDP bind/host readiness tests and actual installer/uninstaller passed [51959716334](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51959716334), source `2e3c799`. New selection/full-row guards pass 14 frontend DOM tests and actual browser visual fixture [51960901527](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51960901527); enhanced shared palette and reduced motion require refreshed preview. | Live desktop interactions with a legitimately installed GTA IV game; correct installation/launch/save backup in the tester's setup. |
| macOS desktop | Actual Apple Silicon SwiftUI launcher/package, exact source fingerprint, native trainer and CRT object compilation, and six real Go/C++ LAN tests [51959716334](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51959716334), source `2e3c799142fae9bac46f2bdc1e8115f36c7ab1be`. | Full native recompiled game built from local legitimate game files; real window and game interaction. Actual shared SwiftUI content previews passed nonblank pixel checks in [51960901527](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51960901527); native AppKit-backed field placeholders are separately addressed by static synthetic preview readouts. Live window acceptance still required. |
| Website | Website deployed from main `18b6d835f448a5592c4ccac17ed0849949e453fd`: [Pages deployment](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51957623192). Actual official photo slideshow, mobile layout and fallback [visual fixture](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51957315920). | Public API origin deliberately unconfigured until operator staging review; public registration closed. No invented live server population. |
| Identity and accounts | Real disposable Node/Caddy HTTPS and C# account probe: registration, login, preference, password rotation, global logout, strict UTF-8 and local-only service boundaries. 63 Node tests including strict account boundaries; current combined route/activity/security suite 68/68 and frontend 14/14. | Operator-approved public HTTPS origin, production registration, recovery/moderation/abuse review on the actual hosted instance. |
| Community connection | [Mac Apple Network/Security and Windows PID-bound CID2 fixtures](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51957919537): exact generation, wrong-account/cert refusal, reconnect, virtual property state, no raw pose rewards. | Actual process-bound production worker, native shared player rendering, account/save separation in a real running game. |
| Community activities | Account-bound persistent completion receipts; taxi, cargo, race and checkpoint-sprint engine fixture; exact status recovery, expiry, no duplicate points, immutable persisted route fingerprints. | Actual verified world coordinates, ownership/vehicle/driver evidence, physical activities, multiplayer races, game rewards. |
| Community properties | Actual isolated TLS/CID2 fixtures claim/release and atomic virtual garage transfer, receipt loss/reconnect, retained retired vehicle entitlement, no unauthorized new vehicle. | Apartment/garage physical entrances, teleport/spawn, actual GTA vehicle allocation and safe cleanup; **virtual only**. |
| LAN multiplayer | Portable 39 C++/Go fixtures passed, plus the 5-case targeted real restart/ACL regression. F10 actual draw commands, F3 relay-confirmed configuration, rapid story restart, stale waypoint expiry and host migration, seat stale-owner handling, taxi/race/cops/VIP/zombie mode fixtures. | In-game crossplay, actual mission progression, player/vehicle visibility, NPCs and physical effects. |
| Profile isolation | Actual Windows ephemeral ACL/token/junction/hardlink policy, Mac native profile probe, save backup and mailbox fixture [51957919537](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51957919537), [51959716334](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51959716334). | Supervised clean game profile/file I/O and cloud proof on both platforms. No live owner saves were inspected. |

The exact integrated source changes as defects are fixed. Validation artifacts
must be associated with their own exact source marker rather than relabeled
as a later commit.

## Real-game test required before release

1. On a legitimate, supported Windows CE 1.2.0.59 and Mac 1.0.8.0 installation,
   preserve the original story saves and verify the installed native payload.
2. In an isolated private LAN session, test both host directions: connect,
   remote player appearance, movement, entering/exiting a vehicle, seat changes,
   reconnect, interior/exterior, normal quit. No public UDP.
3. Exercise F10 individual/default permissions and revocation, then F3 race,
   Cops & Robbers, VIP and taxi; ensure leaving or restarting a relay cannot
   retain grants or resurrect a round. Check gameplay, not merely menu labels.
4. Verify a real story mission completes and progresses once on the host;
   guest does not execute or persist a second story. Confirm original saves
   unchanged on the guest.
5. For Community, complete dedicated-profile and cloud/file I/O acceptance,
   exact engine entity ownership and worker/IPC acceptance, before enabling
   private staging. Then prove actual jobs, garages, apartments, clean
   reconnect and separation from LAN/story/trainer. Only after these gates
   are met evaluate public exposure and 1.0.

See the full [final acceptance checklist](FINAL-ACCEPTANCE-CHECKLIST.md).
