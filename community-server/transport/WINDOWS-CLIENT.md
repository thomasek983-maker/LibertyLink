# Windows LCT1 launcher/native boundary

This independent review candidate implements a real TLS 1.3 client of the
**loopback-only LCT1 fixture**, not a public GTA service. Neither launcher
Play(), LAN/story code, campaign saves, trainer, nor game-world hooks are
changed. The official directory must remain offline.

## Ownership and security

`desktop/windows/CommunityTransport.cs` uses the existing signed-in launcher
Entry v1 callback and keeps the opaque binding in launcher memory. It pins the
account/origin at creation, checks OS TLS trust and IP identity, sends the
server challenge and previous binding through the existing HTTPS callback,
and sends only the one-use ticket to LCT1. It checks the complete reply before
delivery, bounds input/output, serializes operations, and spaces samples.
Reconnect is explicit, rotates the binding and resets its sequence. A denied
reconnect cannot silently become a new join or LAN. No external endpoint is
accepted. The test certificate bypasses no validation.

`desktop/windows/CommunityNativePipe.cs` uses a single-use random-name Windows
named pipe restricted to the current user/elevation, the exact expected child
process PID and Windows session. Native code verifies the expected launcher
PID. The launcher retains TLS, tickets, session credentials and bindings.
`game-client/community_pipe_client.h` provides a dedicated-worker-thread
Win32 pipe client and cross-platform byte codec. This header is **not** wired
into GTA's tick/render/launch path. A pipe exit or invalid frame closes the
Community connection; no LAN fallback.

The local pipe protocol (CIP1) intentionally has no account identifier,
credential, binding, save path, mode choice, trainer action, or admin action:

- Launcher sends four bytes ASCII CIP1 after process verification.
- Client P + three big-endian IEEE 754 floats (13 bytes) is a synthetic
  position only. The launcher owns the LCT1 sequence number.
- Launcher S + count + count × [slot, sequence, x, y, z], at most three rows.
  A slot is a transient fixture index, **not** a player identity or world
  entity ownership proof. Do not map it to game entities.
- Client Q requests departure; any other opcode closes the connection.
- No TCP/TLS credentials are passed into the game process.

The IPC worker has finite admission/read/write waits; it must not block a
native game frame. All native process startup, crash handling, save isolation,
remote entity generation/ownership, rendering and authenticated gameplay
remain separate acceptance gates. Do not wire this to the existing Play()
or LLN3 code just to obtain a visible connection.

## Reproducible verification

From repo root, with pinned .NET 8, Go, Node 24, Python and OpenSSL:

```sh
c++ -std=c++20 -Wall -Wextra -Werror tests/community_pipe_codec_test.cpp -o /tmp/llct1-codec
/tmp/llct1-codec
(cd community-server/transport && go build -trimpath -o /tmp/llct1 .)
python3 community-server/transport/verify-windows-client.py /tmp/llct1
python3 community-server/transport/verify.py /tmp/llct1
```

The C# test uses the real launcher account callback over an isolated TLS
edge, real temporary Node issuer and Go transport; covers untrusted and
wrong-endpoint certificates, TLS 1.2 rejection, two-way samples, explicit
reconnect, account lock, logout/revocation and malformed peer frames. The
Go fixture additionally measures observed idle revocation and issuer loss
under concurrent exchanges. Those measurements are not a guaranteed maximum.

For an actual Windows native pipe test, build
`tests/windows_community_pipe_fixture.cpp` with MSVC C++20 and pass the
resulting executable as the optional final argument to
`verify-windows-client.py` after the Windows LCT1 executable. The fixture
requires a GitHub-hosted ephemeral VM to install and remove disposable
test-only root certificates; it refuses that operation on an ordinary
Windows PC. The C++ worker verifies the launcher PID and exercises the
pipe; the launcher tests both accepted and wrong-PID child connections.

No public listener, real accounts, game assets, native save directories,
community gameplay, release, or personal CI runner are part of these tests.

## Native frame boundary (development candidate)

The launcher captures a monotonic account/origin selection generation. A
selection change after A, while A is in flight, or around P/S and CIP1
handoff terminates that transport without a stale reconnect. Once J/R may
have been consumed, a lost or malformed A invalidates the remembered binding;
a fresh user-confirmed join must wait for prior revocation/expiry.

`game-client/community_frame_bridge.h` adds a latest-frame mailbox and dedicated
Windows IPC worker. Frame callbacks never wait on network I/O; unsafe world
state invalidates snapshots. Captures expire after 250 ms, snapshots after
750 ms, and a delayed response cannot be published across an invalidation
epoch. The Windows fixture verifies a withheld reply is cancelled by an actual
native child and that a frame stream stops when the game context becomes unsafe.

The patched Win32 native main-script frame has a separate Community selector.
The default Community startup worker remains intentionally null: no real
account-bound save/profile proof exists yet. The selector rejects activation
rather than reach LAN/story/trainer. Do not pass it to ordinary Play.

## Opt-in generation wire and guarded native presentation

The legacy fixture remains CIP1/S and can never render a remote entity.
Only the explicitly selected generation fixture sends j/r and accepts
B (epoch[16], generation:uint64 BE, rotated binding[43]) and T (count:uint8,
at most 3 rows of epoch[16], generation:uint64 BE, sequence:uint32 BE, xyz
floats BE). All peer keys must be distinct, nonzero, match the admitted
server epoch and exclude self; reconnect requires a newer self generation.
Generation and epoch are connection-scoped, not account identifiers.

The exact launcher admission is pinned for the child pipe; reconnect cannot
replace it in place. CIP2 sends only the admitted epoch/generation in its
greeting and then generation snapshots T; neither a ticket nor binding
crosses IPC. The native worker must explicitly select generation_wire=true;
there is no wire downgrade. The new main-script presentation uses local-only
frozen, invincible, non-colliding pedestrian placeholders with the local
player model (not a remote model or weapon choice). It validates the full
snapshot before mutation, preserves generation ownership on reordered rows,
rejects lower sequence or conflicting equal-sequence coordinates, removes
missing/out-of-range peers, limits distance to 120 m and creation/update
cadence to 100 ms. Stale or unsafe snapshots are invalidated; cleanup is
deferred until the next verified free-roam frame when natives are safe.
Native handles are never accepted from the wire. Vehicle, animation,
world/missions, job effects and custom avatars are not implemented here.

Portable tests:

```sh
c++ -std=c++20 -Wall -Wextra -Werror tests/community_generation_replicas_test.cpp -o /tmp/llct1-gen
/tmp/llct1-gen
python3 community-server/transport/verify-generation-windows-client.py
```

The latter runs the actual managed transport against a disposable POSIX
TLS test server, not actual Windows named pipes. For the existing ephemeral
Windows CI fixture, setting LLCT1_TEST_GENERATION=1 with the generation-aware
Go server adds an actual CIP2 child handshake and frame worker check.
That new Windows-only test is required before claiming Windows IPC verified.

The production launcher/game startup remains unconnected. The fixture pipe
uses CurrentUserOnly; an independently isolated Windows account requires a
reviewed account-local launcher or exact child-SID IPC design, not dropping
that restriction. Legally installed GTA and its isolated-profile proof are
still required for real rendering, save acceptance and playability.
