# LibertyLink fictional cooperative activity (protocol-neutral server prototype)

Original Go activity concept from Muse, independently reviewed and hardened
against client-claimed objective success, stale role assignments and
unbounded/aborted reward state. This is purely fictional in-game LAN state
and does not implement any real-world action, native gameplay effects,
game saves, money, network packet numbers or capability IDs. It is not
wired into LLM1 or playable.

## Adapter contract

- Fresh authenticated session epoch; mode disabled initially. Only trusted
  relay dispatch enables it after authenticated host explicitly selects the
  activity and relay independently verifies compatible free-roam and absence
  of other/story modes. Disable before a story mission, unsafe/unverified
  context, incompatible mode or teardown. Host migration/disconnect disables
  and aborts all attempts. Players must explicitly join roles; no role or
  ownership is restored on reconnect.
- Actor is verified relay player ID, canonical endpoint and nonzero peer
  generation, never a payload field. Unique connected endpoints, four
  lifetime identities, disconnected identity cannot be re-registered. A
  future authenticated reconnect system must prove identity separately.
  Adapter must check epoch/revision, rate-limit and discard stale/replayed
  requests.
- Host explicitly chooses an approved original game activity from an
  adapter-owned allowlisted objective registry. CreateHeist takes bounded
  role definitions and ordered opaque nonzero unique objective refs (Reach,
  Hold, Escort, Interact). No arbitrary client coordinates, text, script,
  native actions or invented outcomes. Required role slots must exist and
  be filled by connected, explicitly consenting players before start.
  Any objective-specific role must be required; optional roles may leave
  without blocking progression. Max one active role reservation/membership
  across disjoint attempts per player.
- Own role claims and leaving carry monotonic per actor/run request IDs.
  Host assignments reserve an exact role with independent monotonic
  request and server AssignmentID, not team membership. Player confirms
  exact still-pending assignment ID; decline/cancel must match it.
  Duplicate requests/confirmations cannot restart deadlines or enroll
  another role; expiry and host start clear remaining optional
  reservations. Role conflicts serialized.
- Start returns an exact immutable AttemptID. Adapter owns actual gameplay
  observation and must associate each verified objective event with its
  current attempt, objective ref/index/kind, authenticated responsible role
  holder and trusted server accepted observation timestamp/sequence.
  ConfirmObjective takes that typed proof as a **trusted adapter-only**
  entry point; no client or host 'objective complete' packet may invoke it
  without independent actual game-state witness. Observation ID is not a
  client ACK/packet sequence. Module verifies freshness <=2s (never future
  nor before start), current attempt, exact role/actor/definition, strict
  index and observation sequence, and exact retry. Old proof cannot
  progress a later attempt. If actual objective proof is unavailable,
  never report success. No fictitious NPC or reward event.
- Only a fully confirmed sequence within deadline yields completion and
  temporary session score. No partial score and no completion for host
  abort, failure, timeout, mode change, host change, key-player leave or
  disconnect. Trusted ObserveFailure for exact attempt and host explicit
  AbortHeist both safely end without reward; required-role departure
  fails, optional-role departure removes them from future score. No actual
  money, save change or mission script progression is performed.
- Dispatch returned expiry/cleanup events even when the requested command
  errors. Never force game movement or objective state. Consume snapshots
  for verified session participants only (no endpoint/private data
  broadcasting). Close/retire the engine at epoch end.

## Bounds

Default 4 lifetime players, 4 nonterminal activities, 64 lifetime activity IDs
including tombstones; hard max 256. Up to 32 objectives, unique refs, up to 4
roles, 256 assignment IDs default (hard 1024). Lobby max 10m, assignment max
60s, running 30s–30m. Explicit objective point values 1–10000, completion
bonus <=10000, bounded scoreboard arithmetic. Default completion bonus 200
scaled by remaining deadline. No terminal ID reuse. All score in memory.

## Verified

Go 1.23.12, standard library only: go vet and go test -race -count=1 -v
pass seven suites plus six abort/failure/timeout/mode/host/key-player
subcases: exact ordered proof/role/timestamp/ref/attempt/sequence,
duplicate-confirmed objective and score, no partial reward for every
unsuccessful terminal path, stale assignment response, explicit consent,
foreign identity/generation, host/mode gate, concurrent role claim,
bounded history and request replay, config/definition guard, close.

These tests use synthetic trusted observations solely to test the state
machine. The actual native observation producers, versioned transport,
F3 menu, adapter objective registry, gameplay/cleanup and Mac/Windows
crossplay tests are still required before presenting a playable mode.
