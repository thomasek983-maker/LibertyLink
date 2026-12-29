# Third-party source used by LibertyLink

LibertyLink is GPL-3.0. Adapted source keeps its own notice.

| Project | Pinned revision | Licence | Used in LibertyLink |
|---|---|---|---|
| DanOSG/iv-coop | `c81bc1e01d70d6a92242d4b91237d253c4058317` | MIT | Windows game client base (patched at build); guest population thinning and off-screen cleanup in `llmp_host_world.h`, method and constants from `src/sync/ambient_sync.cpp`; early boarding from `src/sync/puppet.cpp`; compatible native blip hash/out-argument dispatch and returned-handle map update from `src/story/story_sync.cpp` (lines 282–308), adapted with independently confirmed generation/ownership and fail-closed partial telemetry in `llmp_native_net.h`; exact notice also retained in `docs/third-party/DanOSG-iv-coop-MIT.txt` |
| BreadChaser/GrandCoopIV | `04eabbbec111f891289003d6106d53d9b9d4c1c9` | MIT | Offline-only, unmodified copies of its player, NPC, vehicle, weapon and dent synchronisation (`src/client`, `src/shared`) with its own tests in `third_party/grandcoopiv`; file list and hashes in `UPSTREAM.md` and `SHA256SUMS`. `game-client/grandcoop/session.hpp` and `mission_vehicle_seats.hpp` are quarantined simulated adapters adapted from `world_sync.hpp` and `mission_vehicle_seats.hpp` |
| Awis13/liberty-pro-max | `9bc800e54577fe1d6b11d122e1e016a362473b6e` | GPL-3.0 | Mac engine boundary (patched locally by the user) |
| crmntt/gta-iv-coop | `74fae3e8d5fb8bbd0a9d6b71e586588307c3ab86` | GPL-3.0 | Car hand-over in `llmp_host_car.h` and `host_car_claim.go`: order and timeouts of `plugin/source/vehicles.inl`; bounded 250 ms extrapolation in `RemotePoseTrack` after `plugin/source/interp.h`; stopping the guest's own new traffic after `plugin/source/world.inl` |
| Zolika1351/iv-sdk | `dddbd3f54b146bdb3a9852809e48e5cb169af3cd` | GPL-3.0 | One native hash (IS_INTERIOR_SCENE) looked up in `include/Scripting/NativeHashes.h`; no code copied |
| diegoredi/iv-coop | `06741b5e0c63e21d58bf7e876d3283e82753828d` | MIT | Portable roster-pruning routine from `src/features/world_sync/world_sync_service.cpp` (`WorldSyncService::ApplyRoster`), translated to Go in `dedicated-server/identity_transfer.go` for scoped canonical transfer aliases. Also the guest map transfer/erase routine from `src/game/rage_game_bridge.cpp` (`BindWorldVehicle`), adapted in `game-client/native_crossplay.inc` with verified, scoped handle reuse. No engine-specific code or ABI imported. |

## iv-coop licence

MIT License

Copyright (c) 2026 DanOSG and contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## diegoredi/iv-coop licence

MIT License

Copyright (c) 2026 diegoredi and IV-COOP contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## GrandCoopIV licence

```
MIT License

Copyright (c) 2026 BreadChaser

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
