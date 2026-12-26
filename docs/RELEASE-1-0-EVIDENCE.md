# LibertyLink 1.0 acceptance evidence — development checkpoint

This is an evidence ledger, **not a released 1.0.0 or a claim that GTA IV has
been played successfully**. The official gameplay entry and registration gates
remain closed. No game files are included; do not expose the unauthenticated
LAN relay publicly.

## What has been exercised

| Capability | Verified evidence | Unverified game behavior |
| --- | --- | --- |
| Windows desktop | Actual native Windows v2 status and Tauri build [51956768982](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51956768982). Full exact Win32 ASI, Tauri, exclusive UDP bind/host readiness tests and actual installer/uninstaller passed [51959716334](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51959716334), source `2e3c799`. New selection/full-row guards pass 14 frontend DOM tests and actual browser visual fixture [51960901527](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51960901527); shared palette and reduced motion verified in actual build preview [51962065506](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51962065506). The actual packaged Windows WebView2 window and UI Automation document/controls also passed [51964198232](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51964198232), source `5210ae58`: disabled Community and no-game LAN, enabled Servers navigation, no game. The initial viewport clipped Join until a nonactivating accessibility scroll; newer compact layout targets that problem. | Live desktop interactions with a legitimately installed GTA IV game; correct installation/launch/save backup in the tester's setup. |
| macOS desktop | Actual Apple Silicon SwiftUI launcher/package, exact source fingerprint, native trainer and CRT object compilation, and six real Go/C++ LAN tests [51959716334](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51959716334), source `2e3c799142fae9bac46f2bdc1e8115f36c7ab1be`. | Full native recompiled game built from local legitimate game files; real window and game interaction. Actual shared SwiftUI content previews passed nonblank pixel checks in [51960901527](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51960901527); native AppKit-backed field placeholders are replaced with static synthetic preview readouts, independently checked in [51962065506](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51962065506). Live window acceptance still required. |
| Website | Website deployed from main `18b6d835f448a5592c4ccac17ed0849949e453fd`: [Pages deployment](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51957623192). Actual official photo slideshow, mobile layout and fallback [visual fixture](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51957315920). | Public API origin deliberately unconfigured until operator staging review; public registration closed. No invented live server population. |
| Identity and accounts | Real disposable Node/Caddy HTTPS and C# account probe: registration, login, preference, password rotation, global logout, strict UTF-8 and local-only service boundaries. 63 Node tests including strict account boundaries; current combined route/activity/security suite 71/71 and frontend 14/14 (local actual runtime tests). | Operator-approved public HTTPS origin, production registration, recovery/moderation/abuse review on the actual hosted instance. |
| Community connection | [Mac Apple Network/Security and Windows PID-bound CID2 fixtures](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51957919537): exact generation, wrong-account/cert refusal, reconnect, virtual property state, no raw pose rewards. A separate [real four-player capacity/churn fixture](../community-server/transport/CAPACITY-CHURN.md) exercised 576 reciprocal observations in 36 seconds, full-room fifth-player rejection and the unmodified idle lease; this is not a VPS benchmark. The real C# and Swift runtimes also completed a simultaneous two-account TLS test on Linux against exact source `5210ae58` ([reproduction](../community-server/transport/CROSS-RUNTIME.md)); not Windows/macOS game-process proof. | Actual process-bound production worker, native shared player rendering, account/save separation in a real running game. |
| Community activities | Account-bound persistent completion receipts; taxi, cargo, race and checkpoint-sprint engine fixture; exact status recovery, expiry, no duplicate points, immutable persisted route fingerprints. | Actual verified world coordinates, ownership/vehicle/driver evidence, physical activities, multiplayer races, game rewards. |
| Community properties | Actual isolated TLS/CID2 fixtures claim/release and atomic virtual garage transfer, receipt loss/reconnect, retained retired vehicle entitlement, no unauthorized new vehicle. | Apartment/garage physical entrances, teleport/spawn, actual GTA vehicle allocation and safe cleanup; **virtual only**. |
| LAN multiplayer | Portable 39 C++/Go fixtures passed, plus the 5-case targeted real restart/ACL regression. F10 actual draw commands, F3 relay-confirmed configuration, rapid story restart, stale waypoint expiry and host migration, seat stale-owner handling, taxi/race/cops/VIP/zombie mode fixtures. New exact pending vehicle retirement, expired mission-result replay barrier and Mac frame/scene continuity fixes have targeted source/loopback regression evidence; engine ownership and real effects remain unverified. The F10 effective-vs-configured permission indicator was corrected against a real four-client LAN fixture in both languages: trainer blocks during missions/trials and restoration are visible while grants remain intact. F3/EN/CZ draw geometry was checked at 1280×720 and 854×480, not actual GTA font rasterization. | In-game crossplay, actual mission progression, player/vehicle visibility, NPCs and physical effects. |
| Profile isolation | Actual Windows ephemeral ACL/token/junction/hardlink policy, Mac native profile probe, save backup and mailbox fixture [51957919537](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51957919537), [51959716334](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51959716334). | Supervised clean game profile/file I/O and cloud proof on both platforms. No live owner saves were inspected. |

**Exact matched internal package checkpoint:** [run 51962065506](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51962065506) is all green across the six validation jobs. Its source is `5210ae58bb4a28b375cdc1d7325b825700cdeb38`; successful package pair verification proves matching artifacts and permitted contents only. Newer source commits are not retroactively validated by that run.

**Subsequent checks:** [run 51963798429](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51963798429) (source `3f983fe`) passed 42/42 portable C++/Go and 68 Node, source-only archive, Mac and Tauri jobs. Its Windows native job stopped at a portable test’s constant NaN expression under MSVC; that expression was corrected. [run 51964859940](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51964859940) (source `8468669`) passed Windows actual Rust/Go and C#/Go relay lifetime and MSVC tests, plus compact React layout. Its real Apple ARM64 Swift/Go lifetime tests passed five cases; a static source contract still referenced the old inline exit callback and was updated to check the guarded cleanup function. The full Apple app build was not reached in that targeted run.

**5fe3d9f exact matched package:** [source build 51965962791](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51965962791) passed Windows native, Tauri, Apple ARM64 compile/package, Chromium visuals and control-plane QA (45 portable + 71 Node, actual encrypted restore and 576 TLS exchanges); its integrated Windows native UI test passed with Join visible at 1044×788, but the disposable WebView2 log cleanup initially failed. [Artifact-only package repair 51967654479](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51967654479) reused the exact hashed Windows binaries and original Mac artifact; installer/native window and exact pair verification passed. This is separate from newer trainer, discovery and recovery work.

The exact integrated source changes as defects are fixed. Validation artifacts
must be associated with their own exact source marker rather than relabeled
as a later commit.

## Real-game test required before release

1. On a legitimate, supported Windows CE 1.2.0.59 and Mac 1.0.8.0 installation,
   use separately approvable disposable profiles and clean installations made from the owners’ own legitimate game. Disable save-cloud synchronization for the isolated test before first launch; retain original story saves and never copy or share them with the other participant. Verify the exact installed native payload. Windows current-user snapshot is **backup, not isolation**; the clean Windows profile observer and module-loaded test are different runs.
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

## Additional development evidence (not part of the 5fe3d9f package)

[Run 51968688181](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51968688181) exact source `d57cdb8ab531ab65f7426eef47bab949a903260b` passed the actual Apple ARM64 trainer/CRT object compilation, generated Mac trainer fixture, Mac app package, Windows Tauri and Chromium source build, 84 Node tests including recovery, 48/48 real portable Go/C++ and 17/17 native MSVC fixtures. Windows classic launcher compilation found a static-context regression in the new display-name row; the correction passes a local Windows-x64 C# target build. The complete new Windows native adapter/installer pair must be revalidated at the newer exact source. No game was run.


- Optional named LAN discovery: real old/new CLI compatibility and unchanged legacy preflight; desktop labels are bounded and non-authoritative.
- F4 shared trainer redesign and focus/held-key safeguards: actual generated Windows/Mac dispatch and portable EN/CZ draw and mouse-hit tests pass. No safe exclusive native mouse provider has been proven; both production adapters still use keyboard.
- Default-off recovery code: 84/84 Node tests, actual disposable Go TLS revocation test, actual Node/JSDOM portal recovery. No CLI/env/Caddy/public activation. Sanitized snapshots remove codes; older passwords may return when restoring a historical snapshot.
- Operator-only closed-source staging: disposable exact archive simulation, atomic source swap/rollback, verified no private/live service mutations.

The optional [Mac mouse source experiment](../experiments/mac-trainer-mouse/README.md) is not in the production trainer/build. Instrumented exact source reproduces RawInput/key/window-message leakage and verifies a separately gated scoped capture, focus and release barriers. [Apple ARM64 runtime and DirectInput dylib link](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51970195655) passed on exact experiment `3e8e17f8fa9522d0baef9b2a029591430977c644`; the linker warned installed SPIRV-Cross libs target a newer macOS, so older-OS compatibility is not established. The separate [experimental F4 caller](../experiments/mac-trainer-mouse-caller/README.md) passed the exact generated mock-provider safety checks and Linux C++ syntax check, not a game. Real focus, held-click, no-fire and native gameplay proof remain required; keyboard-only remains the production policy.

For the shortest supervised tester handoff in Czech, see [QA-CS](QA-CS.md).

## Exact matched F4/F10 package checkpoint (2026-12-26)

[Pair verification 51972349582](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51972349582)
succeeded for exact product source `8499b0eef88d5af10357ab93a83e19d5589a0f0b`.
The report verified SHA-256, native bridge/module manifests, archive safety,
and matching source, with `actualGameplayVerified: false`. Later changes to
regression harnesses and isolated input experiments are **not** included in
these packages or labeled as the same source.

- [Windows native 51971090279](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51971090279):
  19/19 actual MSVC fixtures, classic Win-x64 launcher, full pinned Win32 ASI,
  native relay and loader checks. A Windows-only UDP reset on the Python
  regression proxy was handled in a test-only correction; the original
  8499 source was restored before producing binaries.
- [Windows packaged 51972017204](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51972017204):
  reused exact hashed native and Tauri binaries; installer, actual native
  PID-owned WebView2 window and initially visible LAN Join passed. The
  controls remain disabled correctly without a verified game or Community.
- [Mac package 51971935930](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51971935930):
  revalidated the formerly red named LAN fixture after the isolated
  [Darwin diagnostic](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51971663962)
  proved test timer coalescing (~100–130ms for nominal 2ms sleeps) caused
  the valid 1400ms production scan to expire. The fix is test-only, uses
  bounded yielding and does not change the production deadline; source
  restored before actual Apple ARM64 SwiftUI application packaging/signing.
  The initial 8499 native trainer/CRT object and other 18 native checks
  already passed in run 51970404119.
- [Exact control 51970404119](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51970404119):
  49/49 portable relay/C++ cases, 84 Node tests, named discovery, restore,
  recovery and closed upgrade rehearsal, frontend visual and Tauri jobs.
- [Actual Mac experimental caller object](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51971224063)
  compiled and matched expected provider symbol imports. Separate Windows
  [offline PE audit](https://github.com/thomasek983-maker/LibertyLink/actions/runs/51972466658)
  passed actual MSVC direct/delay import fixture inspection without accessing
  a game. Neither experiment is activated or proves exclusive mouse ownership.

This is the newest matching internal QA pair, not a released 1.0 or a live
game result. Game files and personal saves were not consulted. The genuine
blocking gates remain those in [Two-device QA](TWO-DEVICE-QA.md) and
[QA-CS](QA-CS.md).
