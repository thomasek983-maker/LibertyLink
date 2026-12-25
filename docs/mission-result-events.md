# Explicit host mission result observation (LLS7)

This opt-in experiment (`LLMP_SYNC_MISSION_RESULTS=1` on both game processes) captures explicit native result calls from the Mac host's audited Roman mission thread and displays the observation on the guest. The original handler always executes first; the adapter never invokes register/failure/cancellation natives itself, changes rewards or progression, or writes any saves. The Windows adapter receives and displays the Mac result; Windows host capture is not implemented.

Pinned 1.0.8.0 registration and signatures were checked against the locally installed native port and the HappinessMP native reference:
- [REGISTER_MISSION_PASSED](https://happinessmp.net/natives/REGISTER_MISSION_PASSED/) — 0x5FBE5F52, handler 0x00B1ACE0
- [PLAYSTATS_MISSION_FAILED](https://happinessmp.net/natives/PLAYSTATS_MISSION_FAILED/) — 0x50BB02F7, handler 0x00B1ADC0
- [PLAYSTATS_MISSION_CANCELLED](https://happinessmp.net/natives/PLAYSTATS_MISSION_CANCELLED/) — 0x60D94FA7, handler 0x00B1ADE0

Only the 14 audited Roman script names are accepted, after recent observation of the local host's active epoch. LLS7 carries only the host identity, attempt epoch, sequence, bounded candidate and status. The relay accepts a result from the registered host endpoint only, once per attempt; the immediately following inactive epoch can still receive a late result. Duplicates/conflicts cannot overwrite or extend its lifetime. A new attempt or host invalidates the previous result. No text keys, pointers, game assets or personal data are sent.

This is evidence that the game script reported a result, not a proof of successful save persistence or of a full co-op campaign. No guest-side mission scripting, objectives, cutscenes, shared NPC damage, or save progress is implemented by this feature. A new local Mac engine build is required because the hooks are added to the lifted manifest. Real gameplay and mission result capture have not yet been verified.
