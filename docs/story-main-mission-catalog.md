# Append-only base-game story catalog: 85 classified script IDs

This expands the previously audited 33 candidates by 52 exact base-game main-mission script names. It does **not** certify their full two-player gameplay or claim 85 complete story missions. A candidate is a recognized script for the existing host-authoritative replica/result/scene predicates, not a save, mission checkpoint, progress instruction or game asset.

## Evidence and IDs

`tools/check_story_catalog.py` verifies the exact append-only table, unique names, one-byte capacity and Go/native bound agreement against the public [DanOSG/iv-coop static mission audit](https://github.com/DanOSG/iv-coop/blob/c81bc1e01d70d6a92242d4b91237d253c4058317/docs/missions.md) (pinned file SHA-256 checked by the script). Each of the 52 additions has a dedicated base-game audit section with a positive created-entity count, REGISTER_MISSION_PASSED and a death/arrest handler. The locally installed port's pinned source also independently names selected later scripts in its game-specific mission code (manny1, playboy3, bell7, gambetti1, jimmy1, finale2). Its verified native START_NEW_SCRIPT and WITH_ARGS original callbacks, exact observed WAIT thread and actual mission-active flag are unchanged. The encrypted owned game script archive was not decrypted, extracted or uploaded. No proprietary script text is included.

| ID range | Exact candidate names |
| --- | --- |
| 1–33 | Unchanged; see story-early-mission-coverage.md |
| 34–36 | manny1, manny2, manny3 |
| 37–40 | elizabeta1, elizabeta2, elizabeta3, elizabeta4 |
| 41–43 | playboy2, playboy3, playboy4 |
| 44–45 | dwayne1, dwayne3 |
| 46–48 | packie1, packie2, packie3 |
| 49–53 | francis1, francis3, francis4, francis5, francis6 |
| 54–56 | derrick1, derrick2, derrick3 |
| 57–60 | gerry1, gerry2, gerry4, gerry5 |
| 61–66 | ray1, ray2, ray3, ray4, ray5, ray6 |
| 67–69 | bernie1, bernie2, bernie3 |
| 70–72 | gambetti1, gambetti2, gambetti3 |
| 73–75 | jimmy1, jimmy2, jimmy3 |
| 76–80 | bell2, bell3m, bell5, bell6, bell7 |
| 81–84 | cia1, cia2, cia3, cia4 |
| 85 | finale2 |

Excluded pending stronger lifecycle evidence: split/associated stages (Brucie3, Francis2, Gerry3, Jimmy4/4a, Finale1 variants), mission helper/intro/contact texts, social/side activities, random encounters and episode-only scripts. Finale2 is one specifically documented base-game script, not a claim both branches of the finale work in co-op. Large missions exceed the current bounded six-actor objective snapshot; their complete world, interior, actor and script synchronization remains incomplete. Concurrent or ambiguous script evidence still returns unknown. No guessing missing names or prefix matching.

## Compatibility and acceptance

Existing one-byte candidate IDs and message sizes are unchanged. Native and Go validators now admit 1–85; 0 remains unknown and 86+ is rejected. Old 33-cap relay/client builds retain old ID meaning, reject unfamiliar candidate/actor/camera/result packets and keep ordinary position crossplay working. Generic route hints do not carry a candidate field; old receivers may still see a visual hint, which cannot run or advance a script. No new gameplay protocol or automatic mission success is introduced.

The direct mixed-version UDP fixture is `tests/relay_mission_catalog_compat_integration.cpp`; compile the same source with the old pinned header via LLMP_CATALOG_COMPAT_HEADER and compile normally for the new client. On real loopback UDP, test new host→old guest (85 rejected), old 33-cap relay→new clients (85 rejected), old host→new guest (33 retained), and new host→new guest (85 accepted including actor/camera/result), alongside expanded candidate/actor/camera/result epoch rollover for representative IDs across each group. The guest/host processes are synthetic fixture clients, not the actual games. The internal runner now executes those four cases with `python3 tests/relay_mission_catalog_compat_runner.py NEW_RELAY OLD_RELAY NEW_CLIENT OLD_CLIENT`, using the actual 33-candidate source checkout pinned to `9f1d16178dfa73ae6d494a8aca7cd893d2f934ab` for the older client and relay. It uses separate ephemeral loopback ports and terminates only its own synthetic child processes. Source verification, old/new decoding and pinned native compilation are necessary development evidence, not proof the game scripts have run successfully.

Muse's draft manual matrix remains the acceptance plan: backed-up disposable profiles, both players' actual videos/logs, two clean and one fault/interrupt runs per class, actual host save/reload and no unexplained changes to guest originals. None has passed in-game here. Prioritize driving, short chase/combat and early host save/retry before complex later cinematic/interior/choice/finale tests. No release certification until actual gameplay evidence exists.
