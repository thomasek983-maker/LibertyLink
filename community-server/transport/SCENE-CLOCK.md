# Dedicated Community scene baseline (private QA only)

The dedicated relay, not any GTA player or a LAN host, supplies one clock and
weather schedule shared by admitted peers. It is an initial server-owned
scene baseline, not a headless GTA simulation and not proof of shared native
NPCs, vehicles, weather, or game rendering.

## Exact additive wire

Enable only for the existing disposable closed roster stage, using
`--qa-users 2 --pose-only --scene-clock`. The stage requires loopback,
generation-only admissions, locked signup, and no domain adapter.
The default stage and legacy admissions refuse this opcode. No server
directory or public registration/entry behavior changes.

After a successful generation-only LCT1 admission, a client can send a
single ASCII `W` byte without a payload. The reply is exactly 36 bytes:

| Offset | Bytes | Meaning |
| --- | ---: | --- |
| 0 | 1 | ASCII lowercase `w` |
| 1 | 16 | relay epoch (wire order, exact opaque bytes) |
| 17 | 8 | recipient generation (uint64 big-endian) |
| 25 | 8 | elapsed seconds since this relay epoch's scene start (uint64 BE) |
| 33 | 2 | minute of day (uint16 BE, 0..1439) |
| 35 | 1 | semantic weather (0 clear, 1 overcast, 2 rain) |

All clients share the formula `(480 + tick/2) % 1440` using integer division.
Weather is `(tick/360) % 3`. The clock runs from the server's monotonic start;
reconnect preserves the same world clock, server restart changes epoch and
starts a new clock. No wall-clock timestamps, account IDs, caller-authored
time/weather, profile changes, rewards or native effect commands are sent.
The server rechecks the exact binding on every request without renewing it.
Requests faster than once per 500 ms terminate that connection; clients
should query at most once per second, interleaved with normal pose exchange.
No authenticated scene is returned on expiry, replacement, logout, legacy
or unconfigured transport.

Clients must explicitly opt in only to a matching reviewed private stage,
verify the certificate as before, serialize W with the existing pose pump,
validate the exact recipient key against the admission and reject decreasing
ticks/equivalent tick with conflicting contents. Preserve the last accepted
scene tick for that relay epoch across a generation reconnect. Map semantic
weather IDs to each verified game version's native enum; do NOT cast them
directly. Suspend/discard effects on identity changes or unverified game
state, and only apply with proof of isolated Community play. Do not feed
these values into LAN or story saves. The pinned managed Windows stage client now validates and reads the scene; no
native client applies it yet. Its scene wait happens outside the P/T stream
gate; a response has a 500 ms budget. A peer or epoch mismatch, stale tick,
invalid formula or malformed frame interrupts the exact connection.

## Verification

Run the standard Go race tests and the actual isolated Node + Go TLS check:

```sh
go test -race ./...
go build -trimpath -buildvcs=false -o /tmp/libertylink-scene .
python3 verify-scene-clock.py /tmp/libertylink-scene
python3 verify-private-qa.py /tmp/libertylink-scene --pose-only
```

Check: two independent forwarded clients using distinct closed-roster
accounts, same epoch and independently derived shared clock/weather,
normal generation poses, reconnect continuity, throttling, logout
revocation, unknown client mutation refusal, no rewards, and default refusal.
Unit tests cover time progression, weather transitions, midnight, and
invalid seat refusal. This establishes only server-side behavior; actual
Windows/Mac rendering, native lifecycle, saves and public gameplay remain
unproven.

Optional real managed client test (no native GTA):

```sh
dotnet build ../../tests/community_private_stage_client/Fixture.csproj -c Release
dotnet ../../tests/community_private_stage_client/bin/Release/net8.0/Fixture.dll --scene-codec-self-test
python3 verify-scene-clock.py /tmp/libertylink-scene \  --managed ../../tests/community_private_stage_client/bin/Release/net8.0/Fixture.dll
```

The optional argument runs two compiled managed clients via TLS and pinned
closed-roster accounts. It interleaves a paced scene query and P/T exchange,
verifies scene consistency and domain refusal, and ends both sessions.
The codec self-test rejects truncated, mismatched-generation/epoch,
replayed, invalid-weather/minute and out-of-range tick frames.
