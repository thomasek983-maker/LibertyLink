# LibertyLink Online module protocol (RC6 development)

LLM1 version 2 extends the unpublished RC6 framework with explicit server-authoritative solo Time Trial. The typed modules are Shared GPS (reuse existing host LLS2 waypoint), opt-in LAN Party, checkpoint Racing and solo Time Trial. Native client/menu adapters integrate separately; live cross-platform gameplay remains unverified. RC5.1 and legacy peers keep their existing LLN3/LLS2 behavior. Earlier internal LLM1 v1 development builds do not negotiate v2; this protocol was not publicly released.

The new relay accepts precisely 128-byte UDP LLM1UP00 requests on its existing trusted LAN port. All integers and float bit patterns are big endian. Only a registered, fresh LLN3 endpoint may request or mutate state. Host management is bound to the existing host endpoint and story epoch, not just a supplied ID. This is not a public/authenticated service.

## Uplink

| Offset | Type | Meaning |
|---|---|---|
| 0 | 8 bytes | LLM1UP00 |
| 8 | u8 | protocol version 2 (unknown versions are rejected) |
| 9 | u8 | 0 poll, 1 configure, 2 start race, 3 stop event, 4 join party, 5 start solo trial |
| 10 | u16 | module mask for configure: 1 GPS, 2 Party, 4 Racing, 8 Time Trial |
| 12 | u64 | registered peer ID |
| 20 | u32 | nonzero increasing sequence, independently from poses |
| 24 | u32 | current LLS1 host epoch (poll may omit) |
| 28 | u8 | laps (1–3, start only) |
| 29 | u8 | checkpoint count (2–8, start only) |
| 30 | 2 bytes | zero |
| 32 | up to 96 bytes | x,y,z float32 per checkpoint, race/trial start only; unused bytes zero |

Race requires both Party and Racing enabled; at least two fresh explicitly joined players, including host; checkpoints must be finite, in bounds and separated by at least 36 game units. Solo Time Trial requires the separate Trial bit, exact host endpoint, latest accepted supported-driver pose and same validated course. No second player or party enrollment is required; any connected non-host is a spectator. A trial never changes party membership. Module commands are rate-limited independently from pose messages. Client must poll continually and rejoin after an epoch change. Configuration, start and stop require host authority; a guest cannot set shared module state. No host mission or save is written.

## Downlink

128 bytes, LLM1DN00 at offset 0, version 2 at 8 and event at 9 (0 idle, 1 multiplayer race, 2 solo trial). Supported module mask u16 at 10, enabled mask u16 at 12, host u64 at 16, story epoch u32 at 24, module revision u32 at 28. Recipient participating at 32 (party membership outside a trial; host only during a trial), next checkpoint index at 33, finished laps at 34, lap limit at 35, finish elapsed milliseconds u32 at 36 (0 means unfinished), race elapsed ms at 40. Coordinate kind at 44 (0 none, 1 next race checkpoint, 2 fresh host GPS); active participant count at 45 (party count outside a trial; one host during a trial). Coordinates at 48/52/56 as float32. Four bounded 16-byte party rows from offset 64, sorted by numeric peer ID: u64 id, u8 completed laps, u8 checkpoint, two reserved bytes, u32 finish elapsed milliseconds; clients may sort by finish time then progress for the display. Unused bytes are zero.

The server checks newer accepted driver poses against checkpoints in order; no guest-reported scores. Trusted LAN clients can still fabricate poses, so this is not competitive anti-cheat. Race/trial state is ephemeral, times out after ten minutes, and clears on story epoch/host loss. A party race ends without awarding progress when the original host leaves or stops polling, or fewer than two enrolled racers remain. A lost spectator does not interrupt play. With a valid host and at least two racers, the relay waits for every remaining racer to finish. The elapsed clock then freezes at the last finish. Both party races and solo trials hold results for eight seconds within the overall timeout, unless explicitly stopped or interrupted. Cleanup retains current party membership for a rematch. A solo trial also clears on stale host module polling. LLA1 trainer permissions remain suspended for the entire active event and result hold; overtaking the checkpoint requires a valid driver pose, not a passenger or walker. Old clients neither receive LLM1 responses nor participate. GPS uses the existing host sample and TTL, not new arbitrary client coordinates. The dependent F3 view exposes explicit host configuration, race and solo trial starts/stops, recipient-specific markers and authoritative results. It requires a verified supported driver pose for capture/start and stops local minigames while connected. Actual Mac/Windows control and visuals still require live testing before claiming final support.

## Validation

Go tests cover strict packet parser, incompatible version, reserved fields, authority, replay, epoch reset, explicit party enrollment, driver-only ordered checkpoint progression, elapsed times, GPS, exact-host solo trial authority, spectator isolation, bounded result cleanup, trainer permission suspension and actual UDP relay start/finish/reset. Run `go test -race ./...` in dedicated-server. No game files or persistent saves are included.

The two-client C++ regression uses the shared F3 menu keyboard handlers, poses acknowledged by a disposable relay, and a per-guest LAN grant. It checks completion, result timing, effective permissions, a rematch and guest loss. Run from the repository root on Linux or macOS using a free loopback port.

```sh
set -eu
tmp=$(mktemp -d)
(cd dedicated-server && go build -o "$tmp/relay" .)
c++ -std=c++20 tests/f3_party_race_lifecycle.cpp -o "$tmp/f3"
port=$(python3 -c 'import socket; s=socket.socket(socket.AF_INET,socket.SOCK_DGRAM); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$tmp/relay" --bind 127.0.0.1 --port "$port" --discovery-port 0 &
pid=$!
trap 'kill "$pid" 2>/dev/null || true' EXIT
sleep 0.3
"$tmp/f3" "$port"
```

### Internal LLM1 v3: Cops & Robbers

LLM1 v3 supersedes the unreleased v2, not the existing public LLN3/LLS2 or LLA1. Capability bit 16. Role commands 6 police, 7 runner, 8 leave; command 9 starts a round. These commands carry no points, laps, mask, or score fields. The host must explicitly enable the mode and choose a role; at least one current police player and one runner must enroll and have fresh accepted poses. The exact host endpoint alone can start or stop; selection locks for the round.

Downlink byte 9=3 indicates the active Cops & Robbers event and therefore trainer authority remains suspended. Byte 46=1 playing or 2 results, otherwise zero; byte 47 is the selected recipient role (0 none, 1 police, 2 runner). Rows carry selected role in byte 10 and caught flag in byte 11. The server counts each runner at most once after uninterrupted close proximity to the same police player, using only fresh accepted in-game poses. Stale poses reset the hold; no reported client score is accepted. A round ends when all runners are caught or its fixed 90-second time expires. The relay holds the result for eight seconds, then clears the round; disconnect, mission activation, host loss or session epoch transition abort it without inventing a winner. Existing role choices are retained until leaving the team, disabling the mode, disconnecting, or changing story epoch. This is a trusted-LAN tag-style minigame, not a physical restraint mechanic, weapon simulation, or anti-cheat system.

The v3 C++ client and Go relay were exercised using two local endpoints with real UDP pose/control exchange, additionally testing role authorization, hold reset, score, restart, permission suspension, and mission isolation. Pinned native Mac and Windows translation units compile; visual gameplay remains to be verified in actual supported games.

### Internal LLM1 v4: VIP Convoy

LLM1 v4 supersedes only unreleased internal v3. Module bit 32, commands 10 select host VIP driver, 11 select guest escort, 12 start with 2–8 separated route points and exactly one lap; command 8 leaves either role. No client score fields. The exact host endpoint alone can select VIP and start, and guests select escort. All enrolled convoy drivers must have fresh supported accepted driver poses at start; there must be at least one escort. Role choices lock during the round.

Downlink mode 4 denotes an active convoy, byte 46=1 playing/2 completed/3 timed out, byte 47 and row byte 10 use role 3 VIP and 4 escort. All participants share checkpoint progress. The server advances a route gate only when the VIP and every enrolled escort have fresh accepted driver poses within its respective game checkpoint radius. An absent, stale, on-foot or passenger pose cannot advance the group. No NPCs, forced movement, physical combat, or save modification is performed. The round completes at the last gate, or fails after a fixed three-minute timer; the result lasts eight seconds. Mission activation, host loss, member disconnect, and epoch reset abort, not score a win. LLA1 trainer suspension uses the same active-event lock.

Verified with two native C++ clients and actual Go relay on loopback; includes shared progress, absent escort and on-foot escort rejection, explicit host authority, trainer grant suspension and mission cleanup. Server race-enabled and deterministic timeout/disconnect fixtures passed. Actual in-game convoy rendering and real Mac↔Windows gameplay still require validation.

### Internal LLM1 v5: host zombie-wave preview (not shared zombie co-op)

LLM1 v5 supersedes the unreleased v4 only. Capability bit 64, command 13 starts a host-only preview while the host is on foot, 14 toggles score-only observer enrollment, and 15 reports the next confirmed host-native local kill count (request byte 28, 1–18). The exact host endpoint alone can start, stop, and advance count; skipped/replayed numbers and guest reports cannot score. The relay checks authority and bounds, not the physical truth of a host-reported death: a trusted LAN host can lie. The real host-native adapter reports only confirmed deaths of owned handles. Downlink mode 5, byte 33 cumulative confirmed defeats, byte 46 playing/completed/timeout, bytes 60–63 nonzero round token; row byte 10 role 5 host/6 observer. A new token resets host controller and old handles. Three cumulative caps of 4, 10 and 18 constrain the host's spawns to waves of 4, 6, 8, max eight live owned handles, on foot in safe outdoor free roam. No arbitrary guest-controlled spawn, score or native call. Owned host wave handles are excluded from ambient export, so the existing remote visual NPC system is not mistaken for shared combat. Guests who opt in see score only and never create or interact with wave NPCs.

The timer is three minutes; 18 confirmed kills completes the preview. The result remains eight seconds, then clears. Story host/epoch change, host disconnect, unsafe native state, death, invalid player, cutscene or leaving outdoor on-foot free roam suspends or aborts the wave; unsafe transitions defer native cleanup until the next validated safe tick. Local standalone survival remains distinct and off by default. LLA1 trainer rights are suspended while any relay event is active.

Verified with strict C++ owned-handle fixtures and actual two-native-client UDP path with mocked native NPC callbacks: 18 actual fixture-owned death callbacks, host-only report/observer, no guest spawn, stop/unsafe/mission cleanup. Pinned native Mac and Windows translation units compile; deterministic Go race tests verify bounds, role authority, timeout and host disconnect. No actual user game or save was launched or modified. Shared NPC replication, hit/damage authority and guest gameplay remain unsupported and must not be advertised as playable LAN zombie survival.

### Internal LLM1 v6: taxi checkpoint-job adapter

LLM1 v6 supersedes the unreleased v5 only. Module bit 128; commands 16 offer job, 17 accept, 18 complete, 19 abort, 20 capture a host route point, 21 clear host draft. All carry zero route payload, mask and lap count. Instead of trusting client coordinates, the relay captures the exact host endpoint's latest accepted supported-driver LLN3 pose (fresh within 500 ms). Two separated points (50–6000 game metres) form the pickup/destination pair. Host alone controls enablement, route capture/clear, offer and stop. One open job at a time; the first eligible explicit driver accepts. The offer lasts one minute and accepted work lasts three minutes.

The existing pinned LLN3 model map includes the exact taxi model as ID8. Both native driver-pose implementations derive that ID from the actual local vehicle model after proving the driver's seat; the relay also requires owner=self, seat=0, fresh accepted sample and supported model. Cargo is intentionally not exposed: the LLN3 model map contains no verified cargo truck model. Positions come solely from accepted LLN3 samples; the exact four source files of the independently verified jobs state machine are imported unchanged. Taxi jobs advance pickup → destination → explicit completion while still at the destination with fresh accepted position. The engine's plausibility/ordering checks apply. The LLN3 stream does not identify a particular native vehicle handle, so same-model swaps with no observed exit are not distinguishable; loss of valid taxi driver state or a stale/disconnected stream aborts. This is a trusted-LAN arcade checkpoint job, not an anti-cheat guarantee, actual passenger pickup, physical cargo, or employment simulator.

Downlink mode6, byte46 exact jobs.State lifecycle (1–8), bytes60–63 nonzero job token; when idle and jobs enabled, these bytes carry the server-captured draft count 0–2. Byte36–39 carries temporary job points from the pure engine only when completed; not game money, save or persistent account data. One assigned driver row role7, recipient joined set only for this exact driver. Recipient-specific marker points to the current job checkpoint; no marker before acceptance, for other peers or after terminal state. Byte40–43 gives bounded elapsed time for current offer or active job. Job outcome holds eight seconds then clears. Host stop, story activation, host identity/epoch loss and incompatible event transitions remove the job. Draft points clear on story/host loss or explicit clear/disable; the free-roam host may reuse the same draft for another offer. No actual NPC spawning, passenger interaction, game save, account or money mutation.

Verified with original package tests and Go race detector, deterministic relay adapter authority/stale/expiry tests, strict C++ menu/marker fixtures, pinned native Mac and Windows translation units, and real two-client local UDP jobs fixture: host captures real accepted poses, wrong-vehicle and premature completion refused, correct taxi reaches pickup/destination in order, explicit completion awards points once, vehicle loss zero points, mission cleanup and trainer permission suspension. Actual in-game visual and cross-platform gameplay remain to be verified.

### Internal LLM1 v7 / LLJ1: cargo checkpoint-job classification

LLM1 v7 supersedes only unreleased v6. Capability bit 256 enables cargo offers (requires jobs bit 128); command 22 posts a cargo checkpoint job using the already server-captured two-point route. No new LLN3 vehicle code, vehicle asset, remote replica or world entity. Existing twelve LLN3 car IDs remain unchanged. The allowlist is deliberately limited to exact civilian delivery model identifiers `mule`, `yankee`, `boxville`, confirmed in the pinned native project's model list and authorized local installed game vehicle metadata. No other proprietary metadata or assets are copied. Benson is not included. Native adapters verify current real local driver seat/vehicle handle, model hash and exclusion of owned remote visuals using existing read-only native checks.

When an accepted cargo driver is not representable by legacy LLN3 car IDs, the existing LLN3 pose remains unchanged (car/owner/seat zero, no separate cargo visual). A separate 40-byte `LLJ1UP00` v1 claim carries the exact preceding accepted LLN3 pose sequence, sender ID, story epoch, allowlisted actual model hash and monotonic privacy-safe vehicle generation from observed native handle/model changes. No raw native handle is sent and no position, money or score comes from this proof. Zero-model clear claims remove eligibility. The relay accepts it only from the same registered endpoint/id, exact current accepted pose sequence, current free-roam story epoch and compatible enabled jobs/cargo mode, within 500 ms of accepted pose; rejects replay, malformed reserved fields, unknown models, mismatched sequence/epoch/endpoint, unsupported legacy-car claims and stale samples. LLJ1 confirms a trusted client's local-native observation, not cryptographic or independent proof of the model. A malicious trusted peer can lie. The relay scores only ordered checkpoints from the accepted LLN3 world positions paired with fresh matching proof.

Cargo requires explicit host opt-in and offer, exact allowlisted driver proof and explicit acceptance/completion. Cargo job kind 2 is carried in downlink LLM1 mode6 byte14 (taxi kind1; all other modes byte14 zero). Job lifecycle and score use the original unchanged pure jobs engine. Observed handle/model-generation changes, seat change, missing proof for one second, disconnect, host/epoch/mission transition, explicit abort or deadline cancel the job without points. Taxi's existing accepted-model path remains unchanged. This is a real checkpoint objective, without simulated cargo loading, passenger spawning, shared cargo vehicle visual, GTA money or save mutation.

Tests: actual native C++ clients and Go UDP relay exercised cargo and taxi jobs, wrong class rejection, exact accepted route, explicit completion points once, observed same-model generation change and proof loss abort, trainer suspension and mission cleanup. Server race-enabled spoof/sequence/epoch/class/stale/replay tests, C++ actual driver proof and F3 marker/UI tests, both pinned native adapter translation units pass. No actual user game or save was launched or touched; live cross-platform visual gameplay remains unverified.
