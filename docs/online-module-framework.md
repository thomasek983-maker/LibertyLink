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

The server checks newer accepted driver poses against checkpoints in order; no guest-reported scores. Trusted LAN clients can still fabricate poses, so this is not competitive anti-cheat. Race/trial state is ephemeral, times out after ten minutes, and clears on story epoch/host loss. Solo trial also clears on stale host module polling and holds its finished result for eight seconds before cleaning up. LLA1 trainer permissions remain suspended for the entire active event and result hold; overtaking the checkpoint requires a valid driver pose, not a passenger or walker. Old clients neither receive LLM1 responses nor participate. GPS uses the existing host sample and TTL, not new arbitrary client coordinates. The dependent F3 view exposes explicit host configuration, race and solo trial starts/stops, recipient-specific markers and authoritative results. It requires a verified supported driver pose for capture/start and stops local minigames while connected. Actual Mac/Windows control and visuals still require live testing before claiming final support.

## Validation

Go tests cover strict packet parser, incompatible version, reserved fields, authority, replay, epoch reset, explicit party enrollment, driver-only ordered checkpoint progression, elapsed times, GPS, exact-host solo trial authority, spectator isolation, bounded result cleanup, trainer permission suspension and actual UDP relay start/finish/reset. Run `go test -race ./...` in dedicated-server. No game files or persistent saves are included.
