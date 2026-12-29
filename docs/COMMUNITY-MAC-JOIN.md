# Narrow Mac Community join (not connected to the game)

`game-adapters/liberty-pro-max/llmp_community_preview.h` is the Mac side of the
same position-only session the Windows preview uses: identical CWS2 local wire,
identical `game-client/community_session_budget.h`, no server or wire change.

**Status:** the C++ client passes the real issuer/relay scenarios on Linux with
a faked script thread. It has not run on macOS, ARM or in GTA. Nothing includes
it in the pinned trainer, and `llmp_community_profile.h` `startup()` still
refuses every live Community launch. That gate was not changed.

## Boundary

| Owner | Must provide |
| --- | --- |
| Client (this header) | descriptor and peer checks, CWS2, time/movement budget, explicit `Q`, rejoin back-off, static end reason |
| Mac game adapter | one `PreviewClient::frame()` call per script frame; no value for mission, interior, cutscene, fade, death, no control or an unknown read; ped handle as private continuity stamp; HUD |
| Mac launcher | TLS, account, tickets; mode-0700 directory; for each admission a new `llct1-<32 hex>` socket plus a mode-0600 `descriptor` replaced atomically; concurrent read of `Q` while `P`/`W` is pending |

Descriptor: the 64 bytes of `CommunityPreviewRendezvous.Encode`. The deadline is
in milliseconds of `CLOCK_UPTIME_RAW` on both sides (`DispatchTime` in Swift;
the client reads that clock by name, not through `steady_clock`). The client
accepts the socket only if the kernel reports the expected launcher PID and the
same user; the file itself proves nothing.

The launcher must follow `CommunityTransport.EnterPreviewAsync` and
`LeavePreviewAsync`: one transport pinned to one account, origin and sign-in
for the whole run; `Q` before anything else; fresh ticket refused with 409 then
resume, resume refused with 403 then fresh; exactly one `j` or `r` per
connection.

## Launcher side: `desktop/macos/CommunityPreviewJoin.swift`

Written against the existing `LLFixtureTransport`; **never compiled or run**
(no Swift here) and deliberately absent from `package.sh`, so it is not in any
app. `LLPreviewJoin.run` keeps one account for the whole game run, offers a new
socket and descriptor per admission, serves CWS2, and chooses `j` or `r`:

- `Q` from the game: `Q` to the server, then a fresh `j` next time;
- lost game or server reply: the binding is kept and the next admission is `r`;
- `r` refused with 403: fresh `j`; `j` refused with 409: wait, up to 95 s;
- sign-out or another account: the run ends for good.

The client never sends `Q` and a request at once: a `Q` written while a reply is
pending is read right after that reply, or from the buffer when the reply can no
longer be delivered. So the launcher needs no second reader.

It starts no process. `begin` requires `validatedProbeEnvironment` of the
prepared one-use profile, and `llmp_community_profile.h` still refuses any extra
variable, so there is no channel yet to tell a game the directory and launcher
PID. Opening one is the readiness decision below, not part of this file.

## Open decisions for the Mac adapter

- Who may turn the profile probe into a launch capability, and on which evidence.
- `FrameMailbox` needs 120 frames after any gap over 250 ms. At 60 fps a single
  hitch therefore exceeds the 1.5 s budget and causes a clean leave and rejoin.
- No entity, vehicle or world call may be added here. The unverified
  `CREATE_CAR` allocator containment in the LAN adapter is a separate matter.
