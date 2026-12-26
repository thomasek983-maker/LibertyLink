# In-game menus

The multiplayer menu opens and closes with **F10** on Windows and macOS. Left/Right switches between Servers, Session, and Settings; Up/Down moves the selection, Enter opens the focused action, and Backspace goes back. The visually simplified graphite/amber panel opens directly on the real LAN server browser and shows the connection state, recently seen player count and measured RTT (unknown values stay blank/--). It is rendered with GTA IV's script HUD natives rather than adding a second D3D9/ImGui hook to the game.

On Windows, **F4 is reserved for the trainer** and does not toggle the multiplayer menu. On macOS, F4 remains the original Liberty Pro Max trainer key. The multiplayer menu is F10 on both platforms.

While a session is active, LibertyLink asks GTA IV to keep its original radar visible, adds a friendly radar blip for each replicated remote player, and projects a compact `PLAYER xxxx` label above each visible remote ped. The suffix is the peer ID because LLN3 currently carries no display-name field. Blips are removed with their remote ped on disconnect, despawn or model replacement.

Servers: Quick connect uses the configured private address, Refresh LAN servers performs a local discovery scan, and Host LAN game asks the launcher to start its relay. Explicitly opening with F10 starts one scan; a programmatic menu open does not. Portable test fixtures use loopback-only discovery (no LAN broadcast or configured-address packet); replies are a 15-second snapshot, not an assurance of current availability. Full servers are marked unavailable until refreshed. Discovery never performs automatic joining. Public Community is visibly locked in this client; no public-server count or LAN fallback is shown.

Session: Players, Permissions, LAN chat, Invites and statistics, Share server address, Disconnect/Cancel connection and Stop local hosting. Only a connected session can open player/permission/chat controls. Host permission controls are accessible under Permissions; grant status is the server-confirmed state, and when the authority layer reports a pending write the UI disables further permission edits until resolved. Hosting/stop/copy require a running, configured desktop launcher and local token-scoped requests. F3 activities and F4 trainer are shown in the footer; the existing native access rules still apply.

Settings: Vehicle replication can only change while disconnected; voice chat remains unavailable, and network diagnostics use the desktop launcher. No public/global directory or cross-server friend accounts are claimed.

The menu rendering, radar blip and name-tag paths are source-level changes and compile-test targets only; they still require an actual Windows Steam ↔ native Apple Silicon gameplay run to confirm rendering, radar behavior, key handling, and cleanup in the live GTA IV 1.2.0.59 engine. This document does not claim that live gameplay has been verified.

## Next trainer revision (source preview)

F4 now offers a shared GTA IV-inspired graphite panel with orange highlights and native HUD transitions. The Avatar page selects a validated model for other LibertyLink peers; your actual story character, inventory and save remain unchanged. Missing local models fall back to the current story character. The selection is session-local, not persisted. New offline free-roam actions include stopping the current vehicle, equipping unarmed, noon/midnight and restoring normal time scale. They are blocked during a mission or active connection. The avatar selection is not a local player-model swap. Existing locomotion and network protocols are unchanged. Live visual and gameplay validation is still required.
