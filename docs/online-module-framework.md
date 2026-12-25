# LibertyLink Online module protocol (RC6 development)

This is the server-side foundation, not a finished in-game feature. The initial typed modules are Shared GPS (reuse the existing host LLS2 waypoint), opt-in LAN Party, and checkpoint Racing. Native menu/client adapters are required before these online modules can be advertised as playable. RC5.1 and legacy peers keep their existing LLN3/LLS2 behavior.

The new relay accepts precisely 128-byte UDP LLM1UP00 requests on its existing trusted LAN port. All integers and float bit patterns are big endian. Only a registered, fresh LLN3 endpoint may request or mutate state. Host management is bound to the existing host endpoint and story epoch, not just a supplied ID. This is not a public/authenticated service.

## Uplink

| Offset | Type | Meaning |
|---|---|---|
| 0 | 8 bytes | LLM1UP00 |
| 8 | u8 | protocol version 1 (unknown versions are rejected) |
| 9 | u8 | 0 poll, 1 configure, 2 start race, 3 stop race, 4 join party |
| 10 | u16 | module mask for configure: 1 GPS, 2 Party, 4 Racing |
| 12 | u64 | registered peer ID |
| 20 | u32 | nonzero increasing sequence, independently from poses |
| 24 | u32 | current LLS1 host epoch (poll may omit) |
| 28 | u8 | laps (1–3, start only) |
| 29 | u8 | checkpoint count (2–8, start only) |
| 30 | 2 bytes | zero |
| 32 | up to 96 bytes | x,y,z float32 per checkpoint, start only; unused bytes zero |

Race requires both Party and Racing enabled; at least two fresh explicitly joined players, including host; checkpoints must be finite, in bounds and separated by at least 36 game units. Module commands are rate-limited independently from pose messages. Client must poll continually and rejoin after an epoch change. Configuration, start and stop require host authority; a guest cannot set shared module state. No host mission or save is written.

## Downlink

128 bytes, LLM1DN00 at offset 0, version at 8 and race active at 9. Supported module mask u16 at 10, enabled mask u16 at 12, host u64 at 16, story epoch u32 at 24, module revision u32 at 28. Recipient joined at 32, next checkpoint index at 33, finished laps at 34, lap limit at 35, finish elapsed milliseconds u32 at 36 (0 means unfinished), race elapsed ms at 40. Coordinate kind at 44 (0 none, 1 next race checkpoint, 2 fresh host GPS); party count at 45. Coordinates at 48/52/56 as float32. Four bounded 16-byte party rows from offset 64, sorted by numeric peer ID: u64 id, u8 completed laps, u8 checkpoint, two reserved bytes, u32 finish elapsed milliseconds; clients may sort by finish time then progress for the display. Unused bytes are zero.

The server checks newer accepted driver poses against checkpoints in order; no guest-reported scores. Trusted LAN clients can still fabricate poses, so this is not competitive anti-cheat. Race state is ephemeral, times out after ten minutes, and clears on story epoch/host loss; overtaking the checkpoint requires a valid driver pose, not a passenger or walker. Old clients neither receive LLM1 responses nor participate. GPS uses the existing host sample and TTL, not new arbitrary client coordinates. For the next adapter phase, add the dedicated in-game minigames menu, negotiate capability while connected, let only the host configure/start/stop, clear native UI/markers on epoch change or timeout, and test actual Mac/Windows control and cleanup before shipping.

## Validation

Go tests cover strict packet parser, incompatible version, reserved fields, authority, replay, epoch reset, explicit party enrollment, driver-only ordered checkpoint progression, elapsed times, GPS and actual UDP relay start/finish/reset. Run `go test -race ./...` in dedicated-server. No game files or persistent saves are included.
