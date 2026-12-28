# Windows native Community scene bridge (private test)

Base: 0b89df64155a163d5305cf8168f64d6d3a86952d, containing the dedicated
server scene candidate. Reuses the read-only coherent on-foot observer from
d73add26d51cbb7c7c9f13ee4d5001a2bca8f905 on the current LAN code.
The compiled test-only CWS2 greeting is distinct from CIP1/CIP2/CID2; old
clients and ordinary pipes never negotiate it implicitly. It requires the
explicit pinned scene-only stage, generation wire and exact child PID/session
owned by the managed launcher. No domain calls are accepted on a scene pipe.

After authenticated generation admission, the normal P/T exchange carries
only positions. A single W request receives the 36-byte server w frame,
with exact generation key, tick, minute and semantic weather. Managed and
native decoders check the generation, monotonic tick, formula and bounds.
The dedicated FrameBridge worker issues scene polls no faster than 1050ms,
after a fresh P/T, and validates epoch/heartbeat before publication. The
main frame thread never does IPC, waits for W, or performs any scene effects.
A missing heartbeat, stale capture or stopped bridge invalidates its view.
No GTA weather enum is assumed; no native time or weather setter is called.

Verified: compiled MSVC x86 unit tests for frame/mailbox/codec and generated
on-foot sampler with deterministic mock native readbacks; real Windows
CurrentUserOnly PID-owned named pipes, two compiled Win32 C++ frame-worker
children, two independently authenticated managed clients and actual Node/Go
TLS stage, reciprocal P/T and server W, stale scene and invalid-frame refusal.
No real game, native allocation, save file or current Windows user profile
was used in these test fixtures.

Remaining before genuine gameplay: launcher-owned exact legitimate GTA process
and same-login isolated save/cloud evidence; actual engine allocation lifetime
provider and verified region/replica presentation; matching Mac adapter and
real two-game acceptance. The production Community tick remains blocked
before game natives when no verified profile/provider exists. Do not select
an ordinary save, turn off a guard merely to join, or interpret a successful
fixture as actual Community gameplay. No public game entry is enabled.
