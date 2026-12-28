# Community world authority: contract proposal (not implemented)

Status: proposal for review. No wire, server or client in this repository
implements it, and nothing here authorizes a deployment.

## Why a contract is needed

The server does not run GTA. It cannot create traffic, pedestrians or police by
itself. It can decide who may simulate, check what it receives, own durable
state, and refuse everything else. "Server authoritative" here means authority
over identity, ownership, time, rules and progress, **not** over physics.

## Roles

- **Server**: room epoch, simulator lease, entity registry, clock, weather,
  accounts, jobs, economy, property. Final word on all of it.
- **Simulator**: one elected client whose GTA produces ambient world data.
  Holds a lease, never a permission. No access to other accounts or rewards.
- **Player**: authority over intent and position of the own character only.

## Identity

Every world message carries `(room epoch, simulator term, entity id, entity
generation, sequence)`. Terms only grow and are issued by the server. Entity
ids are issued by the server and never reused inside a room epoch. A message
with an old term, a foreign entity or a non-increasing sequence is dropped.

## Simulator lease and migration

1. The server grants term N with a lease of 1.5 s, renewed by accepted world
   frames. Renewal is measured from server receipt.
2. Leave, `Q`, unsafe scene, mission, revocation or expiry ends term N. The
   server fences it **before** it grants N+1: two simulators never overlap.
3. Between terms the world is frozen, not empty. Clients keep the last entities
   for a bounded time and mark them unknown. Unknown never means deleted.
4. Term N+1 must adopt or explicitly retire each surviving entity. Adoption
   keeps the server id with a new generation. Retirement is acknowledged by the
   server before an id disappears for others.
5. No candidate, or too many failed terms in a short time: players and server
   services continue without an ambient world.

Candidate choice: eligible build and safe scene, then measured frame stability
and round trip, then lowest peer generation. Never self-declared.

## Vehicles and seats

- One driver lease per vehicle, granted by the server on request. Only the
  driver sends its motion; the simulator stops doing so once the grant is
  acknowledged and resumes after the driver lease has ended.
- Seats are `(vehicle id, generation, seat) -> one player`. Compare-and-set on
  the server; the loser keeps standing.
- Occupied vehicles survive simulator migration unchanged.

## Validation the server can really do

Bounded rates, counts and coordinates; plausible movement per class; one owner
per entity; distance between actor and claimed interaction; damage only from
the attacking player's own session, with rate and range limits; time and
weather only from the server. It cannot prove that a client's GTA is honest.
Rewards therefore need server-owned routes, minimum times and independent
observation by a second player where available, and stay off until then.

## Never

Money, items or property from a client claim. Player trainer or host rights.
Story or personal saves. Raw native handles, offsets or addresses on the wire.
LAN rooms or LAN identities in Community, or the reverse.

## Order of work and exit criteria

1. This contract agreed by Martin, Tomas and the Windows and Mac owners.
2. Room model as pure code with a fake clock: overlap, lost leave, late frames,
   crash during hand-over, seat races, 4/4 rejoin.
3. Same scenarios against the real relay on loopback.
4. Exact entity lifetime proof per platform; without it nothing is created.
5. Private two-machine test with disposable profiles.
6. Owner approval before any live server change.

## Decisions needed from the owners

- A player's machine simulates the ambient world (recommended), or Community
  starts without NPCs and traffic.
- Reuse of the LAN entity codec inside the Community session (recommended), or
  a separate codec.
