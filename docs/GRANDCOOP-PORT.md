# GrandCoopIV audited offline corpus (native activation quarantined)

Source revision: BreadChaser/GrandCoopIV `04eabbbec111f891289003d6106d53d9b9d4c1c9` tree `338eab8d15aebb9a584eb35e6de045d987171d85`, MIT. Independent verification compared all 102 vendored originals, including LICENSE and 20 tests, byte-for-byte against the pinned Git object. Source files and original SHA manifest, adapted simulated layer, and offline tests are carried from LibertyLink public commit `9cb07b8df2316b7d0dadebcd88b1352821507175` (tree `b7ee0d66c771d98669212460a423b3a5545111fb`). MIT license remains in vendor folder and third-party notices.

## Actual code retained, production activation intentionally excluded

The 102 upstream originals are unmodified. The `game-client/grandcoop` seam and tests are a **simulation-only experiment**, not an authorized native engine integration. Existing Mac and Windows patchers do not include or export it, neither game tick references its native host or player manager, the QA switch allowlist does not include `LLMP_UPSTREAM_PLAYERS`. Do not export this adapter into a game build or try its native hosts. No launcher, gameplay, network, population, ownership, marker, Community or save path is modified by this offline import. Existing LLW3/cadence/canonical state and all native guards remain the only live paths.

The independent negative control used exact Claude portable seam with its Fake engine. It reproduced:

- raw ped handle freed and reused with the same model: foreign ambient ped moved by former ownership;
- raw vehicle handle freed and reused with the same model: foreign ambient car moved;
- raw blip handle reused by a foreign marker: marker restyled and removed;
- global density mutation reaches raw native invocation with no matching ownership rule.

Existence/model equality, cached same-ms verification, and returned positive handles do not prove birth or ownership. Existing upstream test covers different-model reuse but misses same-model reuse. The native pilot also lacks existing full replica/scene/participation/guest-cleanup gates, independently proved allocation, reciprocal car/seat binding, and scoped lifecycle. In particular the synthetic local-car destination uses one constant and accepts passenger owner identity without verifying the exact vehicle serial or current reciprocal seat proof. A successful offline test cannot establish native safety. The source fixture Windows marker decoder also does not exercise high handle bytes in its default counter (starts at 100); its raw==handle<=4 exception can accept an unchanged result as display. The proposed decoder/style change is **not integrated** until complete ownership and ABI proof; existing marker route unchanged.

Future actual integration must adapt upstream algorithms into the existing checked registry/verified callbacks, with independently bound and fresh scoped network identity, exact local generation and ownership, before/after birth proof, safe native scene gating, full occupied/mission/foreign refusal, reciprocal seat checks and no raw unknown mutation fallback. Mac allocator/density and attached-marker guards remain blocked. No actual gameplay, OS isolation or native build proof.

## Offline tests

`python3 tests/grandcoop_upstream_tests.py` tests the upstream corpus and pin/rule provenance. `grandcoop_world_port_test`, `grandcoop_players_test`, and `grandcoop_mac_host_test` in the portable test runner are simulation-only. They do not prove the unsafe native seam is safe. The exact negative-control reproduction and results are in the private independent review receipt. NPC/traffic payloads are not integrated in this port; do not claim a shared world from this code.
