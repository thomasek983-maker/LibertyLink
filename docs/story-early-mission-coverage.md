# Expanded exact base-game story catalog (33 candidate IDs)

## Scope and evidence

This is classification/replication coverage, **not proof that 33 missions can be completed in co-op**. The first 14 Roman IDs are unchanged. The next 19 exact IDs are append-only and fit the existing one-byte candidate field:

| IDs | Exact audited names |
| --- | --- |
| 1–14 | roman1, roman2, roman3, roman4, roman5, roman6, roman7, roman8m, roman9, roman10m, roman11, roman12, roman13, roman14 |
| 15–18 | vlad1, vlad2, vlad3, vlad4 |
| 19–21 | jacob1, jacob2, jacob3m |
| 22–28 | faustin1, faustin2, faustin3, faustin4, faustin5, faustin6, faustin7 |
| 29–32 | brucie1, brucie2, brucie4, brucie5m |
| 33 | michelle1 |

The pinned [DanOSG/iv-coop static mission audit](https://github.com/DanOSG/iv-coop/blob/c81bc1e01d70d6a92242d4b91237d253c4058317/docs/missions.md) identifies every added base-game script as a full mission with REGISTER_MISSION_PASSED and a death/arrest handler. The locally installed 1.0.8.0 port's own source additionally documents its native launcher and selected mission names including faustin7 and michelle1. The owned Complete Edition's base script archive is present, but its header is encrypted, so this audit did not decode, extract or upload it or any proprietary script data. Names are exact ASCII case-insensitive matches; no prefix/wildcard classification. Social/friend activity scripts, ambient helpers, split-stage Brucie3 scripts and episode scripts are deliberately out of scope. An old receiver that only knows IDs 1–14 rejects additions instead of treating them as a different mission.

## Actual script observation and guest exclusion

The pinned Mac registrations in generated/gen_070.cpp identify START_NEW_SCRIPT (0x4E2260B9, handler 00625880) and START_NEW_SCRIPT_WITH_ARGS (0x706707E6, handler 00625900). Both call the original game launcher before writing a successful thread ID. On a failed launch, actual engine code may yield the caller without returning a new thread: fabricating zero or blindly skipping the call could strand that script. The Mac wrappers and Windows post-native callbacks therefore always preserve the original engine call and inspect only a changed nonzero result from an exact `main` launch. A launch alone never announces an active mission, forces an attempt boundary or writes any state: exact candidate WAIT observation and the actual mission-active flag are still required. A recent successful launch of a different audited script suppresses an old surviving WAIT until the newly launched script is independently observed; concurrent audited WAITs remain ambiguous rather than guessing.

The existing CAN_PLAYER_START_MISSION guard remains the narrow primary eligibility exclusion on the guest's `main` thread while selected/authority remote or unresolved. It applies to the expanded set without invoking or suppressing game scripts. When any story replication option is enabled, the guard and original launch observer are requested. If both launch native callbacks and the eligibility hook are verified, a guest may participate in guarded combat/camera interactions. If a separate audited story nevertheless launches locally while the guest is selected, the mod latches a conflict, hides its host objective/route/camera and stops mod-owned hit traffic until explicit leave. It does not kill the local script, fake a thread handle, change mission flags, force a retry or alter either save. Existing local game progression remains outside the mod's control. Windows cannot treat uninstalled launch hooks as proof of guest isolation.

No new wire types or raw script identifiers are sent: all candidate validators (including actor/hit/camera/result) now accept the same append-only maximum, while relay host/epoch/sequence authority and terminal-attempt closure remain unchanged. Actual inactive→active transitions still define retry boundaries; same-state retries cannot yet be distinguished reliably and remain closed. Unknown or ambiguous scripts are not classified as covered.

## Live acceptance still pending

Supplemental manual acceptance plan: Muse's supplied draft story-coop-test-matrix.md proposes real two-machine tests for NPC driving/seat changes, chase, combat, cinematic skip/return, interiors/loading, failure/retry, completion and save reload. It calls for backed-up pre/post save state, logs and video on both peers, at least two clean and one fault/interrupt run per mission type, and no unexplained save differences or open progression-blocking issues. None of the manual scenarios have been run or passed by this code change. Begin with a backed-up early Roman mission, then a short Vlad pursuit/combat mission, before expanding to complex scenes, retries and later chapters. The automated test proves only classifier/guard policy and actual C++/Go relay compatibility; native compile proves build-time integration, not in-game runtime behavior.
