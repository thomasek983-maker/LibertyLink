# In-game menus

The multiplayer menu opens and closes with **F10** on Windows and macOS. Arrow keys move the selection, Enter confirms, and Backspace returns to the previous page. The panel uses a native-HUD slide/fade transition and a clearer session, player-count and RTT header. It is rendered with GTA IV's script HUD natives rather than adding a second D3D9/ImGui hook to the game.

On Windows, **F4 is reserved for the trainer** and does not toggle the multiplayer menu. On macOS, F4 remains the original Liberty Pro Max trainer key. The multiplayer menu is F10 on both platforms.

While a session is active, LibertyLink asks GTA IV to keep its original radar visible, adds a friendly radar blip for each replicated remote player, and projects a compact `PLAYER xxxx` label above each visible remote ped. The suffix is the peer ID because LLN3 currently carries no display-name field. Blips are removed with their remote ped on disconnect, despawn or model replacement.

Choose Join configured server or select an actual discovered LAN server. Host Game and Stop hosting send local, token-scoped commands to the running desktop launcher, which starts/stops the real bundled server on the network interface selected before launching. Friends can copy the current session IP:port via the launcher's clipboard. Keep the desktop launcher running. The menu includes vehicle replication settings (change while disconnected). No public/global directory, friend accounts, invitation service, or voice chat is implemented.

The menu rendering, radar blip and name-tag paths are source-level changes and compile-test targets only; they still require an actual Windows Steam ↔ native Apple Silicon gameplay run to confirm rendering, radar behavior, key handling, and cleanup in the live GTA IV 1.2.0.59 engine. This document does not claim that live gameplay has been verified.

## Next trainer revision (source preview)

F4 now offers a shared GTA IV-inspired graphite panel with orange highlights and native HUD transitions. The Avatar page selects a validated model for other LibertyLink peers; your actual story character, inventory and save remain unchanged. Missing local models fall back to the current story character. The selection is session-local, not persisted. New offline free-roam actions include stopping the current vehicle, equipping unarmed, noon/midnight and restoring normal time scale. They are blocked during a mission or active connection. The avatar selection is not a local player-model swap. Existing locomotion and network protocols are unchanged. Live visual and gameplay validation is still required.
