# Original Liberty City world synchronization

## Non-negotiable world model

The multiplayer session runs over the original GTA IV Liberty City loaded by each player's own game. It does not load a second map, clone the world, reset the world seed, or replace the game's ambient population. GTA IV remains responsible for rendering, local physics, traffic and mission scripts. LibertyLink only overlays network identities and state for entities that are explicitly admitted to the shared session.

Each player retains their own standard story save and story progress. Joining a session does not require matching mission progress and does not write to either save.

## Hybrid authority model

- Each shared entity has a stable session ID, an owning peer and a lifecycle state.
- The relay validates ownership and distributes state; it does not simulate Liberty City.
- The owner runs that entity's GTA IV behavior locally and publishes state.
- Other clients adopt a matching original ambient entity when safely identifiable; otherwise a future replica may be spawned as a normal GTA IV entity in the same original world.
- Game natives are called only from the existing main script/WAIT thread, never from a socket thread.
- Interest management limits replication to nearby entities rather than the whole map.

## Current implementation boundary

LLW1 transport and server ownership/lifecycle/interest management are implemented. The native clients currently send the local player's model, movement flags, weapon and health, and use that metadata to create a model-correct remote ped with task-driven movement.

A first bounded ambient-pedestrian sampling/adoption/replica path is now wired on both native adapters, including stable local IDs, lifecycle messages and task-driven state application. It remains unverified in a live two-machine game session. Ambient vehicle/traffic enumeration, shared vehicle physics and seats, police/wanted, weather/time, combat effects and mission compatibility still require implementation and actual in-game validation. No such feature is marked gameplay-complete by this document.
