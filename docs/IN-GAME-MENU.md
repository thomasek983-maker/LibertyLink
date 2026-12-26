# In-game menus

The multiplayer menu opens and closes with **F10** on Windows and macOS. Left/Right switches between Servers, Session, and Settings; Up/Down moves the selection, Enter opens the focused action, and Backspace goes back. The visually simplified graphite/amber panel opens directly on the real LAN server browser and shows the connection state, recently seen player count and measured RTT (unknown values stay blank/--). It is rendered with GTA IV's script HUD natives rather than adding a second D3D9/ImGui hook to the game.

On Windows, **F4 is reserved for the trainer** and does not toggle the multiplayer menu. On macOS, F4 remains the original Liberty Pro Max trainer key. The multiplayer menu is F10 on both platforms.

While a session is active, LibertyLink asks GTA IV to keep its original radar visible, adds a friendly radar blip for each replicated remote player, and projects a compact `PLAYER xxxx` label above each visible remote ped. The suffix is the peer ID because LLN3 currently carries no display-name field. Blips are removed with their remote ped on disconnect, despawn or model replacement.

Servers: While disconnected, Quick connect uses the configured private address, Refresh LAN servers performs a local discovery scan, and Host LAN game asks the launcher to start its relay. During a live or pending session, the first row instead opens **Current LAN session / Connection in progress** and displays that endpoint. The current discovered relay is labeled CURRENT; other discovered relays and Host LAN game are locked until the player explicitly disconnects or cancels in Session. Opening F10 and pressing Enter therefore preserves the ongoing session rather than resetting the player identity and permissions. Moving selection and pressing Enter in the same sampled frame only navigates; it does not activate the newly focused action. A host-removal notification also cannot consume the same-frame Enter as a rejoin. Explicitly opening with F10 starts one scan; a programmatic menu open does not. Portable test fixtures use loopback-only discovery (no LAN broadcast or configured-address packet); replies are a 15-second snapshot, not an assurance of current availability. Full servers are marked unavailable until refreshed. Discovery never performs automatic joining. Public Community is visibly locked in this client; no public-server count or LAN fallback is shown.

Session: Players, Permissions, LAN chat, Invites and statistics, Share server address, Disconnect/Cancel connection and Stop local hosting. Only a connected session can open player/permission/chat controls. Host permission controls are accessible under Permissions; grant status is the server-confirmed state, and when the authority layer reports a pending write the UI disables further permission edits until resolved. Hosting/stop/copy require a running, configured desktop launcher and local token-scoped requests. F3 activities and F4 trainer are shown in the footer; the existing native access rules still apply.

**Grant vs effective trainer access:** the Session Permissions row and every permissions subpage show trainer suspension in a visible heading/status, rather than leaving it on a roster row below the scroll window. Host defaults show configured grants, with “paused” when a story mission or relay activity suspends effects. Per-player controls show the selected configured grant and the relay's effective grant separately; a player viewing their own grants sees their current network-session effective mask, which also respects an observed host mission or active relay event. A setting can be confirmed while the trainer is still paused. These are network permission observations, not a promise that a GTA native action is available in every local world state.

The real-loopback `tests/f10_permission_visibility_test.cpp` uses four disposable relay clients, a host default and per-player override. It checks the Session row, first host permission viewport, selected player and guest view in English/Czech, configures and confirms changes during story suspension, then verifies actual solo Time Trial pauses and restored access. Run the C++20 binary with the port of the locally built Go relay bound to `127.0.0.1 --discovery-port 0`. No GTA state or saves are touched.

### Native F10 layout preview

Relays that support optional LLN3 names show their actual validated title on the discovery card, with the legacy IP:game port, player count and measured discovery ping underneath. Unnamed or older relays retain the IP:port title. Names are display-only and are never authority, identity or permission evidence; joining still uses the exact previously presented IP:port. See [named discovery protocol](../dedicated-server/NAMED-DISCOVERY.md). The native Browser sends the old probe immediately and reads without blocking; on the first eligible frame at least 40 ms later it sends the separate independently challenged named probe. The original 1.4-second scan bounds both, with at most 24 legacy rows and 24 unmatched names; a name can only attach to the same advertised endpoint and responder IPv4/source discovery port. Malformed or missing extensions leave the legacy snapshot usable.

The portable `tests/native_named_discovery_test.cpp` validates both packet forms, source/nonce mismatch, strict ASCII titles, out-of-order legacy/name arrival, stale refresh and bounded pairing using loopback-only sockets. To exercise the actual Go implementations, compile it as C++20 and run `LL_NATIVE_F10_DISCOVERY_PROBE=/absolute/path/to/native_named_discovery_test go test -run '^TestNativeF10DiscoveryFixture$' -v` from `dedicated-server` (port 27891 must be available on loopback). The Go fixture binds only 127.0.0.1 and uses the unchanged legacy reply path plus the real default/custom named discovery server; no wildcard discovery or gameplay listener is started. This does not verify GTA rendering itself.

The Servers tab uses a wide, two-column native composition: the **LAN SERVER BROWSER** on the left shows the last discovery snapshot, with separate AVAILABLE, FULL, CURRENT or DISCONNECT FIRST badges and four visible, scrollable rows. The right **CONNECTION** area keeps Quick connect/current session, Refresh and Host cards visible regardless of scrolling. The current connection status and observed player count/RTT occupy their own header card, and the footer shows the selected action (join, refresh, host, session, disconnect, or info only) plus the focus position. Navigation remains the same Up/Down order across both columns; Left/Right changes tabs. The snapshot badge AVAILABLE means slots in that reply, not a current transport guarantee.

[Open the deterministic F10 draw-command SVG preview](assets/f10-native-layout.svg). It is generated from the production C++ rectangle/text layout with explicitly synthetic loopback presentation data, not a live GTA screenshot or a real server directory. The renderer only uses existing HUD text and rectangles. It conservatively shrinks/ellipsizes narrow labels without splitting UTF-8 or exceeding the native string buffer; the worst-case frame reserves footer space and stays at or below 36 text calls (Windows' bank is 40). The actual GTA font, visual scale, key handling and platform rendering still need a game run.

The portable `tests/native_menu_layout_test.cpp` verifies real Menu::frame column positions (without firing discovery), synthetic maximum-catalog scrolling/badges, text budget, UTF-8 clipping, EN/CZ labels, footer and hidden-text behavior. Compile with C++20 as for the native menu tests. Run with an optional SVG path to regenerate the same preview, e.g. `LLMP_UI_LANGUAGE=en ./native_menu_layout_test docs/assets/f10-native-layout.svg`; run with `LLMP_UI_LANGUAGE=cs` for the Czech layout assertions. The same draw fixture audits F3 offline and all 30 online host/guest selections at 1280×720 and 854×480 against conservative normalized text-width/line-height bounds (including footer separation). This checks layout geometry, not the actual GTA font rasterization.

Settings: Vehicle replication can only change while disconnected; voice chat remains unavailable, and network diagnostics use the desktop launcher. No public/global directory or cross-server friend accounts are claimed.

The shared C++ menu controller has a portable loopback regression for session preservation. To test against a disposable relay compiled from the same source, start the relay bound to `127.0.0.1` with a free UDP port and `--discovery-port 0`, then run `tests/lan_menu_connection_test.cpp` (compiled as C++20 with the same toolchain as `native_menu_test.cpp`) with the chosen port and a new nonexistent file path in a temporary test directory. The test establishes two real relay clients and a host-granted guest permission, verifies the current-session action preserves the real identity and permission, confirms Host does not queue a launcher request, then disconnects and cancels deliberately. It does not open a real game or use any live player saves.

The menu rendering, radar blip and name-tag paths are source-level changes and compile-test targets only; they still require an actual Windows Steam ↔ native Apple Silicon gameplay run to confirm rendering, radar behavior, key handling, and cleanup in the live GTA IV 1.2.0.59 engine. This document does not claim that live gameplay has been verified.

## Next trainer revision (source preview)

F4 now offers a shared GTA IV-inspired graphite panel with orange highlights and native HUD transitions. The Avatar page selects a validated model for other LibertyLink peers; your actual story character, inventory and save remain unchanged. Missing local models fall back to the current story character. The selection is session-local, not persisted. New offline free-roam actions include stopping the current vehicle, equipping unarmed, noon/midnight and restoring normal time scale. They are blocked during a mission or active connection. The avatar selection is not a local player-model swap. Existing locomotion and network protocols are unchanged. Live visual and gameplay validation is still required.

## F3 Checkpoint Rush (source integration)

During offline free roam on foot, the local challenge asks the engine for a walkable point. Each active safe frame now draws that point in the world with GTA IV's frame-only checkpoint rendering native (0x29FC3E19), using the existing four-unit reach radius. If the optional draw registration is unavailable, the HUD explicitly shows that only the direction/distance guide is available; progress still works. Checkpoint Rush needs its own position, on-foot and safe-point registrations, not zombie spawning/combat registrations. Connecting to LAN, missions, loading/cutscenes, interiors, death, entering a car, position jumps, player loss, stop or completion immediately cease subsequent drawing. No persistent checkpoint or radar blip, waypoint, player position, save, or network state is changed. Actual visual confirmation on Mac and Windows remains required. Native signature evidence: GTA Connected's client native documentation (https://wiki.gtaconnected.com/Client/Natives/IV/All), HappinessMP native catalogue (https://www.citizeniv.net/natives/DRAW_CHECKPOINT/), and the pinned Windows adapter's `src/story/hud.cpp` frame-native registration.

## F3 online checkpoint guidance (source integration)

In the existing LAN race, time trial, VIP convoy and taxi/cargo checkpoint jobs, the recipient-specific fresh server checkpoint now also draws a frame-only orange world checkpoint on both native adapters. This reuses the known `DRAW_CHECKPOINT` rendering native independently of radar-blip availability. The draw size follows the current relay acceptance radius (12 metres for race/trial/jobs and the VIP leader, 24 metres for the VIP escort). Only a currently joined participant in playable outdoor free roam can see the live checkpoint; stale state, GPS waypoints, spectators, completed events, invalid coordinates, mission/indoor/loading and network loss cease world drawing. Existing radar markers and server pose validation/scoring remain unchanged. No new persistent marker, save, waypoint, teleport, reward or network command is added. Real in-game marker visibility and cross-platform play still require acceptance tests.

F4 vehicle appearance: **Wash vehicle (offline)** and **Dirty vehicle (offline)** set only the locally driven vehicle dirt level, 0 or 15, using existing native GET 0x571152F5 / SET 0x02A57428. No repair, spawn, permanent toggle, game-save operation or network permission extension. Require free roam outside missions/interiors/loading, no local F3 activity, actual current driver/existence/model, both registered natives, valid read and revalidated target; readback reports confirmed/already/unconfirmed honestly. No effect during LAN or Community. Native implementation and synthetic regression are not live-game certification.

## F4 trainer — shared visual redesign

Both generated native adapters use `llmp_trainer_ui.h`: charcoal panels,
green selected rows, amber locked-state indicators, a consistent header,
seven visible rows with bounded scrolling, and a distinct action/notice footer.
[English draw-command preview](assets/f4-trainer-preview-en.svg) ·
[Czech draw-command preview](assets/f4-trainer-preview-cs.svg). The previews
are actual shared draw commands, **not screenshots from GTA IV**. Native text
sizes and usability still need in-game testing on both systems.

The keyboard remains the supported F4 control path. New edge barriers prevent
held Enter/Left/quick keys from being delivered on opening, submenu changes,
conflicting menu ownership, foreground-window changes, pause/loading, or
missed frames. LAN permission checks and offline-only actions are unchanged;
Community cannot use the trainer. The shared `TrainerMouse` resolves bounded
hit geometry and only emits a press/release intent on the same presented
control and page token, after an initial release. Both actual adapters pass
`mouseAvailable=false`: a raw cursor position/button is not exclusive
in-game mouse ownership, and an unverified click could also fire in GTA IV.
Do not enable it until the platform provider proves safe focus, exclusive
mouse capture/release and real game behavior. The keyboard-only status is
shown explicitly. `python3 tests/run_native_regressions.py --case
trainer_ui_layout_test --case trainer_ui_layout_test_cs` checks the current
shared drawing budget, actual normalized geometry and pointer state machine.
The pinned Windows and Mac source fixtures test their actual generated action
and focus/transition paths separately.

### Unified F3 Events presentation
The phone-style seven categories now cover all 35 rows including verified taxi, human passenger taxi and cargo job proofs. Left/right changes category, up/down selection, navigation plus Enter never sends a command. Local zombie survival remains three finite 4/6/8 waves, 180-second global deadline and four-second breaks, with safe native identity continuity and no credit for uncertain actors. Online zombie remains host-local preview; observers see score only.
