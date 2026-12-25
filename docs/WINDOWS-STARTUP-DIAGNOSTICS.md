# Windows startup hang investigation

The reported 1.2.0.59 log confirms ASI loading, successful address resolution and both script hooks, and a server acknowledgment during the startup script before the main script took over. The subsequent watchdog samples repeatedly show a stalled thread inside ntdll/GTAIV. These samples do not establish which component caused the stall.

This revision prevents the native crossplay tick from calling game natives in borrowed startup scripts. It also requires an explicit F10 after loading into the playable world before any multiplayer native calls or relay traffic. The hooks themselves are still installed at startup. This is a targeted diagnostic mitigation, not a confirmed fix.

A/B test: close the game, temporarily rename plugins/iv-coop.asi to iv-coop.asi.disabled, and start the original game through Steam. Do not remove other mods, saves or executables. If vanilla loads, quit, restore the original filename, and compare with the new module. If startup still hangs before F10, compare the game without the module and investigate the script hooks or other installed mods. Record the full new log and whether F10 was pressed. No release may be described as gameplay verified from CI alone.
