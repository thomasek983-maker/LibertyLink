# GrandCoopIV (direct copy)

- Source: https://github.com/BreadChaser/GrandCoopIV
- Commit: `04eabbbec111f891289003d6106d53d9b9d4c1c9`
- Licence: MIT, see `LICENSE`
- Paths are the upstream paths. No file here is edited. `SHA256SUMS` pins them;
  `python3 tools/grandcoop_export.py` checks the pin and
  `python3 tools/grandcoop_export.py --upstream <checkout>` compares with git.

The upstream code reaches the game only through `iv::Call(hash, ...)`, which
goes to `IVHooks::InvokeNative`. LibertyLink supplies that class itself
(`game-client/grandcoop/iv_hooks.hpp`), so none of upstream's Windows
addresses, hooks, memory reads or patches are here or in a build.

Not copied, replaced by LibertyLink files of the same name in
`game-client/grandcoop`: `iv_hooks`, `net_client`, `char_studio`,
`remote_protagonist`, `player_damage_filter`, `player_damage_sync`,
`script_attack_orders`, `script_native_hook`, `script_route`,
`deep_telemetry`, `vehicle_controls`, `mission_vehicle_seats`.
Addresses that remain in the copied files are comments only.
