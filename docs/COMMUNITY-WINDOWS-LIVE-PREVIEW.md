# Windows Community connection preview (not full multiplayer)

This is the first **user-run real-game connection path** to the official
account-bound TLS beta relay at 144.24.204.196:9443. The modern Tauri
dashboard shows "JOIN COMMUNITY BETA" after sign-in. It uses the
legitimate installed Complete Edition 1.2.0.59. A volatile, session-local
named mapping advertises only the ephemeral random pipe, launcher PID,
creation timestamp and five-minute startup deadline. GTA can discover
it even when started through an already-running Steam or Rockstar
Launcher. The actual pipe still requires the exact selected image/hash,
same logon session and new process lifetime. No credentials enter GTA.

This preview displays the positions of real concurrent connected players
as in-world screen markers and distance labels, plus read-only server
clock. It does NOT spawn avatars, synchronize NPCs/cars/police or implement
jobs, rewards, apartments or campaign. No LAN/trainer fallback, no game
state mutations from Community. A mission, vehicle transition, unsafe
scene, disconnect, logout or invalid identity terminates the connection.
The full physical replica and isolated save gate are unchanged.

The player explicitly accepts that the normal GTA process can modify its
own story saves even though the Community preview does not. A verified
local story-save snapshot is taken before startup; Steam/Rockstar cloud
sync and autosave should be disabled manually by the player. A receipt-
owned existing LAN configuration is parked without overwriting user files
and restored after GTA exits. A manually edited LAN configuration is
refused. Close only GTA IV itself before requesting the preview. Steam
and Rockstar Launcher can stay open. If the official launch does not
open the game, use Play in Steam/Rockstar within five minutes. No launcher
processes are terminated. The volatile mapping disappears on handle close;
an invalid active mapping never falls back to LAN or trainer.

No auto-launch by the release build or unattended gameplay test. The
official account directory intentionally stays nonjoinable for full
gameplay; this is a separate, visibly limited experimental entry.

In GTA, the Community HUD reports the current connection stage, including
the reason for waiting. F10 opens or closes the read-only session card,
not LAN or trainer controls. Wait outdoors on foot and out of a mission.
If the status says disconnected, exit the game and rejoin from the dashboard.
The native log records stage transitions without credentials or coordinates.
