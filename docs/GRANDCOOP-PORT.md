# GrandCoopIV direct port

102 upstream files (MIT, commit `04eabbbec111f891289003d6106d53d9b9d4c1c9`) are
copied unmodified to `third_party/grandcoopiv`. They call the game only through
`iv::Call(hash, ...)`; LibertyLink supplies the class behind it.

| Layer | File | Role |
| --- | --- | --- |
| Seam | `game-client/grandcoop/iv_hooks.hpp` | `NativeHost` (native by hash), ownership ledger, creation gates |
| Fence | `ownership_rules.inc` | 124 generated rules: a changing native reaches only what the port created or what the rule names |
| Session | `session.hpp` | wiring adapted from upstream `world_sync.hpp`; no sockets, no hooks, no ambient pruner |
| Players | `players.hpp` | LAN `Remote` + `WorldPlayer` record -> upstream player, car and seat state |
| Windows | `windows_host.inc` | iv-coop `CallContext`; bodies and cars allowed |
| Mac | `mac_host.inc` | values through trainer guest memory; bodies allowed, **cars never** (`CREATE_CAR` unproven) |

## Player pilot: `LLMP_UPSTREAM_PLAYERS=1`

Off by default, in the environment or the reviewed QA switch file. No launcher
sets it. When on, the port alone shows remote players: body, gait, weapon, car,
seat, one blip. LibertyLink's avatar loop is replaced by a read-only view of the
port's handles, so world scans never publish a remote player's body as an NPC,
and name tags and F12 keep working. It stays off with
`LLMP_SYNC_TAKE_HOST_CARS=1`, where the driven car already is the host's own.
No wire change; each player may choose separately.

## Not connected: shared NPCs and traffic

`Session::OnPedBatch`, `OnVehicleBatch` and the host senders run the upstream
NPC, driver, passenger and car code and pass the simulated multi-game test. The
LAN wire does not carry those payloads. Connecting them belongs with the world
mirror work (`BindWorldVehicle`), which must supply stable host IDs, a sender
sequence and removal, and decide on `SetQuietPopulation` for the guest.

## Tests

`grandcoop_world_port_test`, `grandcoop_players_test`, `grandcoop_mac_host_test`
(in `run_native_regressions.py`) and `tests/grandcoop_upstream_tests.py` (pin,
rules, upstream's own 20 tests). All use a simulated game. Nothing here has run
in GTA IV on either platform.
