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
