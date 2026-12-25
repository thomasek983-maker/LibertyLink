# Guest interruption recovery (experimental)
LLS9 guest objective combat remains bounded by the current host and epoch.
Both adapters now conservatively discard queued local observations on death,
missing player, player-not-playing, unavailable player control, or a gap in
playable frame observation. They keep the sequence counter, do not resurrect
the queued hit on the next live frame, and do not invoke respawn/mission/save
functions. Actual read-only IS_PLAYER_PLAYING (0x08274BA4), IS_PLAYER_DEAD
(0x12AE0E27), IS_CHAR_DEAD (0x6A6B4F18), IS_PLAYER_CONTROL_ON (0x30CD2F1F)
support this; the latter is a conservative unavailable signal, not proof of
arrest. World player state bit 13 (0x2000) communicates that signal within the
existing LLW1 record; prior peers ignore it, while the existing dead bit
remains backward-compatible. Bit 14 (0x4000) is reserved for relay-only
stale motion; bit 15 (0x8000) remains the original driver seat map. Actual non-playing frames may not send a new
world sample; relay freshness and peer expiry still apply. The guest scene
camera and objective replicas retire on a safe frame that observes the dead
state; if the local ped is absent, native cleanup waits for a valid frame.
The relay retires pending hit observations when it actually sees stale,
dead or unavailable state, even absent host polling, preserving dedup
sequence watermark. Cannot retract an event already applied by a host or
prove an unobserved interruption during packet loss. No auto-respawn, host
failure, teleport, save changes or guest script advancement. Rejoin means
fresh live/playing/control observation and current authority, not forced
rewind. Native gameplay, arrest-specific timing, and mission retries require
manual cross-platform testing. This is not a complete story co-op implementation.
