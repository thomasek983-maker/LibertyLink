# Windows Community connection preview (not full multiplayer)

This is the first **user-run real-game connection path** to the official
account-bound TLS beta relay at 144.24.204.196:9443. The standalone WinForms
launcher shows "Join Community beta (markers)" after sign-in. It uses the
legitimate installed Complete Edition 1.2.0.59 and passes only an ephemeral
pipe name and launcher PID to the official game launch. The game must
actually inherit that context and connect from the exact selected image,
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
refused. Close Steam and Rockstar Launcher before requesting preview so
the new game can inherit launch context.

No auto-launch by the release build or unattended gameplay test. The
official account directory intentionally stays nonjoinable for full
gameplay; this is a separate, visibly limited experimental entry.
