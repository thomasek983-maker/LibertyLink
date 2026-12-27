# Objectives belong to the mission attempt, not to the connection

A mission script creates its objective blips, actors and GPS route once. The
three host observers (LLS8 actors, coordinate blips, LLS6 route) used to forget
all of them whenever 500 ms passed without a frame, the candidate was uncertain
for one frame, or the relay session, story epoch or candidate revision changed.
A hitch, a cutscene or loading screen, the pause menu or a short relay loss was
enough; the guest then had no objectives until the script happened to make new
ones. Blips made while the relay was away were never seen at all.

`MissionAttempt` names one engine attempt by facts the hooks already deliver:
the serial and thread of main's exact successful `START_NEW_SCRIPT`. It ends
when this game itself reports the mission inactive, a result was observed, or
main launches another audited mission. While it lasts, observers keep what that
script created and still honour every removal and handle reuse.

Nothing is published more freely than before. Each snapshot needs a current
frame, connection, host role, active epoch, confirmed candidate revision and the
native readback of blip, entity, model and display. A reference for guest hits
needs the same. Only the attempt's own thread can add actors; those created
before the first confirmed revision stay visual only. Without a witnessed launch
(mod loaded during a mission, hook missing) the old rule applies unchanged.

`tests/mission_attempt_hold_integration.cpp` covers the rules and, with real
clients and relay, a host paused past the 3 s lease who returns in a new epoch.

Not covered: a mission reloaded from a save, scripts outside the audited
catalogue, and whether the real game keeps the same blips through its own
pause and cutscenes. That needs the story test described in
`STORY-QA-PREFLIGHT.md`; no switch or launcher default changed.

# The session outlives the pause menu and cutscenes

On the Mac the game hook returned before any network work while a cutscene
played or the pause menu was open. After three seconds the relay dropped the
player: the host vanished, the story got a new epoch and the shared world ended.
Mission cutscenes are much longer than that.

`Client::keep_alive` now holds an already connected session at the last real
position. It sends the mission flag read in that very frame and the candidate
the script hook still reports, so a mission that really ends or restarts inside
a cutscene is passed on. If the flag cannot be read, nothing is claimed and the
host's authority expires as before. No body, people, vehicles, seats, objectives,
camera or environment are sent; each ends after its own short lifetime, the body
is marked stale by the relay, and hits and pickups are refused. It never opens
or reopens a connection.

Mac calls it in both states; Windows never stopped during cutscenes and calls it
in the pause menu, which only helps if the engine still runs main's WAIT there –
unverified. A loading screen without a player ped, a minimised game that stops
its frames, and a crash still disconnect after three seconds.
`tests/session_keep_alive_integration.cpp` holds the state for five seconds with
real clients and relay.
