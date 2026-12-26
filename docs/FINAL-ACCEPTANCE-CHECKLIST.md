# LibertyLink 1.0 – final acceptance (development)

The next GitHub release is 1.0.0 only, not an RC or a patch release. This is the acceptance checklist, **not claims of completion**. Record a tested immutable commit, OS/game builds and reproducible evidence at each review. Build success alone is never the release decision. No game executable/assets or personal logs are shipped.

| Area | Acceptance requirements |
| --- | --- |
| Stability | Mac native Apple Silicon ↔ Windows CE Steam: real free roam connect, reconnect, interior/exterior, character model/animation, player map position, vehicles, NPCs, safe startup/shutdown; repeat observed renderer copy faults without crash. |
| Windows launcher | Modrinth-inspired charcoal/green, accessible clickable controls at supported DPI/window sizes. Verify actual Windows desktop Play, Join, Host, Stop, Cancel, setup, scan, diagnostics, profiles, nickname/language, exit and disabled states, not just cross-compile. |
| Mac launcher | Install / native rebuild correct version, auto join and host, reconnect, diagnostics, CZ/EN, proper local save backup and guest isolation. |
| Story co-op | Both platforms can host/join. Host script and save authority, actual mission starts, objectives, cutscenes, checkpoint/failure/retry/completion, synced story actors, seats, damage/interactions; no guest duplicate story execution. Verify all supported campaign missions, progression and host save reload, guest save unchanged. No claim based only on observed markers or results. |
| Entity sync | Correct ownership for ambient/persistent NPCs, traffic, vehicles, collisions/physics, passengers, damage, police/wanted, health/animations and objects. Bounded network state, fail-closed cleanup on leaving/interior/fades, mission epochs, resync/packet loss. |
| Host server controls | F10 host settings, individual and default trainer permissions, effective server authority and revocation, invitations and player management/admin controls (kick/ban/teleport only within authorized private session), explicit host-only mode/rules changes. Guest trainer safe authorized free-roam actions, local story/race restrictions, no unintended persistent save changes. |
| Shared online platform | Versioned module registry/config/capability negotiation, module enable/disable, isolated state: GPS, friends/party, invitations, LAN chat, profiles/levels/stats. |
| F3 minigames | Distinct offline/online menus; racing custom checkpoints/laps, time trials, standings, stunt records, zombie survival waves, deathmatch FFA/team, Cops & Robbers, escort/VIP convoy, daily shared objectives. Matching native visuals on both platforms. Real mode progression and cleanup. |
| Online life | Vehicle ownership, customization colors/wheels/tuning, garages, apartments/visits/spawn, taxi/truck/cops/mechanic jobs, cooperative heists roles/rewards, proximity voice, living city/traffic, dynamic weather and vehicle damage. Original gameplay implementation; no online service bypass. |
| Trainer | F4 on both, choice of avatar and requested cheat tools, robust control, host-granted LAN rights, separate F3. Fail closed during story or races; test real use and revocation. |
| Diagnostics | Automatically queue compatible typed errors (both Mac and Windows) and send without each-error prompts **after authorized setup** to verified private repository. No personal raw log/secret/save/dump, strict dedup/rate limits/retry/off switch. Test real authorized private destination separately from fake fixtures; no unnecessary real issues. |
| Packaging | Internal CI only throughout development, verified version/payload manifest and hashes, tested installers on both platforms, final exact commit tagged after full acceptance. |

Use the same original game assets from each owner's lawful installed game. The proprietary engine/game files are not included. Development should avoid copying source portions unless compatible license, copyright and notices have been verified.

## One-command portable regression suite

Run `python3 tests/run_native_regressions.py --jobs 3` from the checkout with Go and a C++20 compiler. A Windows VS Developer PowerShell can select `--compiler cl`. The harness compiles the exact local Go relay and portable C++ cases, binds only 127.0.0.1 with discovery disabled, waits for actual readiness, and reaps each temporary child. Use `--list` or repeated `--case <name>` for targeted reruns; `--report <path>` saves a test-only JSON report. A green report is a no-game regression result, never approval for a GTA release.
