# LCT1 | loopback Community transport

TCP/TLS Community boundary for [Entry v1](../ENTRY-V1.md), with a server-owned actor registry for generation-safe visual replication. No independently verified native GTA state, public listener, LAN compatibility, world simulation, save operations, activity reward evidence or directory updates. The four seats remain a hard test ceiling; the issuer now enforces the operator's 1–4 capacity at fresh ticket redemption, without evicting current sessions. Never forward or proxy this port. Use an isolated machine or network namespace with trusted local processes only.

## Linux ARM64

From this directory on a disposable ARM64 Linux machine with Go (tested 1.26.12), Node 24, Python 3.10+ and OpenSSL 3 installed, run

```sh
set -eu
tmp=$(mktemp -d)
go test -count=1 ./...
CGO_ENABLED=0 GOOS=linux GOARCH=arm64 go build -trimpath -buildvcs=false -o "$tmp/lct1" .
sha256sum "$tmp/lct1"
python3 verify.py "$tmp/lct1"
LL_VERIFY_GENERATIONS=1 python3 verify.py "$tmp/lct1"
```

On Linux x64 use the same cross-build and replace the last command with
`python3 verify.py qemu-aarch64 "$tmp/lct1"`. For native race checks use
`go test -race ./...`, `go build -race -o "$tmp/local" .` and
`python3 verify.py "$tmp/local"`.

The script starts the sibling Node issuer with fresh secrets, in-memory SQLite and five disposable accounts. It starts the selected executable with a temporary IP certificate and a random loopback port, checks TLS trust and exchanges real Entry v1 tickets. It ends both processes, including on assertion failure. Do not use production secrets or accounts. The fixture uses local HTTP for the disposable issuer only. Native launcher calls still require authenticated HTTPS. Keep secrets out of command arguments, logs, files and URLs.

For a manually managed isolated fixture, the executable invocation is
`"$tmp/lct1" -cert /path/to/test-cert.pem -key /path/to/test-key.pem -api 8080 -port 9443`.
The certificate needs a 127.0.0.1 IP SAN. Inject the same freshly generated 32-byte unpadded base64url LL_COMMUNITY_ENTRY_KEY into the two service environments. Only Node receives its own separate admin key. Run the sibling server.mjs on loopback before the transport. Neither service should share a namespace with untrusted local users. The internal verifier uses plain HTTP to a fixed loopback address, no proxy or redirects. It assumes a trusted local issuer and port ownership. Keep the private key protected and trust the test certificate only in the fixture client.

## Legacy synthetic test adapter

Lock the client to Community / official-community / Freeroam before connecting. Verify server certificate and endpoint identity, TLS 1.3 only. TCP is a stream. Read exactly the widths below, no delimiters. Letters are literal ASCII, opaque strings are 43 ASCII unpadded base64url bytes, integers and IEEE 754 floats are big-endian.

|Direction|Bytes|Meaning|
|---|---|---|
|Server → client|LCT1 + challenge (47 total)|Fresh 32 random bytes encoded for this connection, 30 s deadline including admission|
|Client → server|J + ticket (44) or R + previous + ticket (87)|Exactly one admission request|
|Server → client|A + slot:u8 + binding (45)|Slot 0–3 is reusable, binding stays in memory for reconnect|
|Client → server|P + sequence:u32 + x,y,z:f32 (17)|Synthetic sample only, start at 1, increment by 1, finite components within ±100000|
|Server → client|S + count:u8 + count × (slot:u8 + sequence:u32 + x,y,z:f32)|0–3 other active samples younger than 2 s at selection|
|Client → server|Q (1)|Intentional departure, best-effort issuer close, then EOF|

For this legacy fixture, pass the received challenge and null (J) or previous binding (R) to the existing launcher entry callback on its authenticated session. Send only its ticket and, for R, the prior binding. Never send a login bearer. Use a fresh challenge and fresh ticket on every reconnect. Replace the binding and reset sequence after A. Wait for each S before another P and allow at least 100 ms after each response. First P with (1,2,3) is hex `50 00000001 3f800000 40000000 40400000`. Empty S is `53 00`. Unknown commands, denial and timeout close the socket without details. Never downgrade to LAN or auto-retry R as J.

## Generation-safe Community wire

The TLS server still sends `LCT1+challenge[43]`. New clients MUST explicitly
choose the generation-safe form, with no silent fallback to the legacy slot format.
Challenge/ticket issuance, scope and TLS validation are unchanged.

|Direction|Bytes|Meaning|
|---|---|---|
|Client → server|`j + ticket[43]` (44) or `r + previous[43] + ticket[43]` (87)|Opt in to generation-safe admission; reconnect preserves negotiated mode|
|Server → client|`B + epoch[16] + generation:u64 + binding[43]` (68)|Opaque server boot epoch, positive unsigned generation and newly rotated binding|
|Client → server|`P + sequence:u32 + x,y,z:f32` (17)|Visual observation only; start sequence at 1 per admitted generation|
|Server → client|`T + count:u8 + count × (epoch[16] + generation:u64 + sequence:u32 + x,y,z:f32)`|Complete snapshot, at most 3 peers, 40 bytes per peer|
|Client → server|`Q` (1)|Deliberate departure, close exact issuer binding, then EOF|

All numbers are big-endian. A replica key is the **full 24-byte epoch and
generation**, never array index or account information. Epoch is shared by
all current peer rows and the local B response. The recipient's own peer ID
is never returned in T. First P begins at 1, contiguous sequence only, minimum
100 ms between received samples. Wait for T before sending the next P. A gap
over 2 seconds or impossible movement (90m/s plus bounded slack) retires the
actor and requires explicit reconnect. T excludes unavailable, revoked,
expired, disconnected and stale observations; remove replicas absent from the
complete snapshot and clear all on transport loss. Reconnect rotates the
binding and **always mints a new peer generation** with no transferred state.
Do not attempt R after j, r after J, or any downgrade to slots.

The legacy uppercase A/S mode exists only for previous synthetic test clients;
the generation-safe form is required for native replica integration.
Both are visual and untrusted: accepted client positions prove neither actual
GTA game state nor activity/reward eligibility. No native evidence provider is
configured. Community game/profile/launcher gates and public directory remain
closed. Account/profile/binding of other players are never in snapshots.

## Limits and acceptance

Handshakes have 5 s, authenticated reads 20 s, writes 2 s. At most 12 sockets are handled. A single room lock serializes admission, replacement and validation. Each sample checks and renews only its sender; all passive peer, snapshot and sweep checks use the private non-renewing issuer inspect endpoint. A 5 s sweep checks active sockets, including idle revocation, without extending idle leases. Each check has a 1 s timeout. Invalid grants, changed permissions, verifier errors and local monotonic expiry fail closed. A disconnected actor is immediately removed from snapshots; its seat can remain reserved for the remainder of its 90 s lease without renewal, for explicit reconnect only. A server restart loses local reconnect state. If a reply is lost after redemption, wait for issuer expiry and explicitly start a new Community join. Delivery of already-authorized in-flight data cannot be recalled.

The default probe exercises wrong-connection consumption and replay, two peers, reconnect replacement, session mismatch, saturation, nonfinite and repeated frames, voluntary exit, idle logout and issuer loss. The generation probe exercises exact reciprocal peer IDs, reconnect identity rotation, rejected downgrade, impossible movement, immediate disappearance and logout. Before public testing, replace the synthetic exchange with a separately reviewed authoritative adapter, enforce configured capacity and abuse controls, review trusted service isolation and ingress, and verify Windows and macOS together. Demonstrate campaign-save isolation including crash recovery, no campaign access, no LAN host, trainer, admin or OP capabilities, and equal player rights. Keep the listing offline until accepted.

## Inactive Windows candidate

[windows-hosted.patch](validation/windows-hosted.patch) is inert text. Review only with
`git apply --check community-server/transport/validation/windows-hosted.patch` from repository root. It assumes this module and the launcher are present. Do not activate or submit workflow changes while the legacy workflow can queue personal runners. Coordinate with the CI owner first. After migration and review the candidate requires a manual dispatch on main, runs on GitHub-hosted Windows Server 2025 x64 and publishes no releases. Public repositories keep outputs only on the ephemeral VM. Private repositories can retain only the development launcher for one day. A successful build does not exercise the GUI or game.
