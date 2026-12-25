# LibertyLink round5 — live acceptance (Mac + Windows/Parallels)

**Candidate only:** 9f1d16178dfa73ae6d494a8aca7cd893d2f934ab. Confirm the
server plus both client builds are from this exact commit before testing.
This source review confirms LLM1 v6 (supported mask 255) and LLA1, but is
not proof of live gameplay. Keep a separate result for each action. Never
mark a source feature, successful build, synthetic UDP test or CI run as
live acceptance.

## Preparation and controls (5 minutes after installation/startup)

- Use a separate copied/test save on each game; back up the primary saves.
  Start both outside, in ordinary free roam, not during a mission or
  cutscene. Keep all traffic on the isolated private test LAN; do not
  forward ports. No main save edits, money changes, or trainer spawn cheats.
- H = Mac, first to join the local relay and establish actual host
  authority; G = Windows in Parallels, second to join. Confirm both
  F10 → Players display two distinct peers and Host free roam. If the
  actual host differs, use that role instead. Verify Vehicle replication
  is Enabled in F10 → Settings; retain the normal safe Windows replica
  mode, do not enable risky full replication.
- F3 is online minigames (or separate local modes if disconnected);
  Up/Down + Enter select, F3/Backspace close. F10 multiplayer menu;
  F4 trainer. Close one before opening another and verify focus returns
  to gameplay. A Mac/VM keyboard must actually deliver these function
  keys (use the normal Fn setting as needed).
- H: F10 → Host settings → select G by its nickname → Equip unarmed
  ON (or Heal + armour). Wait until G's F10 host settings view shows the
  effective granted bit; "Permission request sent" alone is not a
  confirmation. G: F4 → Weapons → Equip unarmed with an existing held
  item, or Player → Heal + full armour when armour is not already full.
  Do not deliberately damage the character. Verify host grant works
  locally, and unauthorized effects remain locked. Never actually execute
  money/spawn/teleport commands in this test.
- During each relay activity (including a taxi offer and the result
  hold), verify G's previously granted action is locked and F10 says
  Permissions suspended. Use the same harmless action to check actual
  denial at least during the first race and one other mode; otherwise
  distinguish a displayed lock from tested execution. After event cleanup
  the configured permission may return; after final revocation it must
  remain zero. Wait for observed state, not just a sent request.

## Short sequential run (approximately 18–25 minutes total with preparation)

Use a quiet, safe outdoor road for A/B, approximately 80–150 game metres
apart, so the same route can serve race, Time Trial and VIP tests. Known
supported models include Admiral and Taxi (the exact model ID, not arbitrary
cars). Car progress is measured from the accepted own-driver pose, not
passenger/remote vehicle appearance. In the Windows safe replica mode,
the other car may not be rendered as a fully synchronized vehicle; that
is not sufficient evidence for or against the accepted checkpoint progress.
Select toggles once and wait for server-confirmed ON/OFF before retrying.

| Step | Exact actions | Expected live evidence / cleanup | Time |
|---|---|---|---|
| 1 — Shared GPS | H F3 → Shared GPS ON; set normal GTA map waypoint; move it, clear it; toggle OFF. | G sees distinct shared waypoint change/remove; own and normal peer map markers unaffected. This is a shared point, not verified turn-by-turn GPS. | ~1 min |
| 2 — LAN race | H F3 → Party and racing ON; **both** Join party. H Clear course, enter supported car as driver, Add checkpoint here at A then B (minimum separation 36m, 2–8 points), choose 1 lap. Both return to A in supported cars; H Start race. Drive A→B. | Both show LAN RACE, current CP/lap and independent finish/standings; current checkpoint marker advances and disappears when finished. G cannot start/stop as host. H Stop current event explicitly: ordinary race does not automatically end when all finish (10 min server limit). | ~3 min |
| 3 — solo Time Trial | H Solo Time Trial ON; reuse course, H starts from A in supported driver seat, Start Time Trial. G drives over B alone before H finishes. | G shows Watching host and no trial checkpoint marker; guest crossing cannot advance host. H A→B, Finished; result clears after ~8s, trainer grant may return; explicit Stop also works. | ~2 min |
| 4 — Cops & Robbers | H enable Cops & Robbers, H Join police team, G Join runner team. Start on foot >8m apart; H Start Cops & Robbers. Approach within 8m continuously ≥2s. | Police score stays 0 while separated; one runner Caught/Police wins after valid hold. This is proximity tag, not combat or actual GTA police simulation. 90s max, ~8s result hold. Stop/toggle off or leave team before next activity. | ~1–2 min |
| 5 — VIP Convoy | H VIP Convoy ON + Select VIP driver, G Join escort. Both own supported driver seats; reuse A/B and H Start VIP Convoy. Keep G >24m from first gate while H within 12m, then G joins gate; both drive together to B. | Shared CP must not advance when escort absent. Both show same progress and result Convoy completed; 180s max, ~8s hold. No NPC attacks or actual VIP defense simulation. | ~3 min |
| 6 — Taxi job | H Taxi checkpoint jobs ON; separate Clear taxi route and Capture taxi route point at A/B (50–6000m, H actual accepted supported-driver pose), await 2/2; Offer taxi job. G explicitly accepts in exact supported Taxi model (not taxi2 or another car), reaches pickup then destination, F3 Complete taxi job while still in destination. | Offer open ~60s, work ~180s, marker only for assigned driver, ordered states, temporary session points once on complete, no GTA cash/save/passenger spawning. Try wrong non-taxi briefly if available (must not claim); a second offer + driver exit mid-route must abort without points. Result hold ~8s. If no Taxi can be obtained normally, mark BLOCKED. | ~4–5 min |
| 7 — Zombie waves **HOST PREVIEW** | H on foot outside, Zombie waves (host preview) ON, Start host waves; G Observe host score. H defeats one actual locally spawned wave NPC in the game and stops via F3 Stop current event. | H sees local owned hostile NPCs and confirmed count; G sees same score only (must not see/interact with shared wave NPCs). Stop removes owned wave peds and HUD; no local-mode leak. Full waves are 4/6/8 total 18, max 8 live, 180s limit: smoke test does NOT verify full completion. Do complete 18 only if safe/time. | ~1–2 min smoke |
| 8 — cleanup | H Stop current event if any active, disable tested toggles, clear GPS/route as needed, revoke G's permission; G F10 Disconnect then H disconnect; stop only isolated relay. | No minigame HUD/marker or owned wave entities left, G permissions zero, primary saves untouched, no lingering test process. Repeat connection only if safe. | ~2 min |

A full zombie 18-defeat run and extra taxi abort/timeout negatives add
3–5 minutes or more depending on game conditions. A blocked case must not
be pursued by bypassing safe mode.

## Round5-specific differences from later branches

- No cargo job class, LLJ1 or LLM1 v7; no physical passenger/cargo loading
  or shared cargo vehicle visual. Taxi is checkpoint-only.
- No Deathmatch FFA/team or later disabled Deathmatch row in this candidate.
  No verified player hit/death scoring. Host zombie preview is **not**
  LAN zombie combat. No full story campaign claim; separate story matrix.
- No later LLPW host-wanted observation, garage/store/retrieval work, or
  later hardened chaos regression harness in the exact build.
- F10 LAN chat uses the ASCII character palette; Czech diacritics should
  be marked BLOCKED rather than assumed. Social invitation selection
  may require Enter again for confirmation, and "Accepted (no automatic
  join)" does not enroll players into F3 party. F3 Join party is explicit.
  Voice chat is unavailable.

## Record and stop criteria

For each row record UTC/local time, commit of server/Mac/Windows, H/G,
Free roam state, selected controls, actual visible HUD/map/ACL state,
result (OK / FAIL / BLOCKED / N/A) and logs of both clients plus relay.
Use both actual game windows' screenshots/video or direct observation,
with matching phase timestamps. Screen evidence of a lock is different
from verified denied execution; "Request sent", compiled adapters, Go
fixtures, CI artifacts and synthetic UDP data are not game evidence.

Immediately stop an activity on a crash, stuck input, unexpected mission
or story/save change, permission enabled during an active mode, wrong
role/score or observer advancing a score, unexplained duplicate entities
or stale event HUD/checkpoint markers persisting after normal cleanup
(allow typical relay expiry ~3s). Do not repeatedly reattempt crashes;
capture exact phase/time, local logs and error, then use H Stop current
event if responsive, disconnect both and stop only the isolated relay.
If a feature was absent/not attempted/unsafe to complete, mark BLOCKED,
not OK; report partial smoke separately from full functional acceptance.
