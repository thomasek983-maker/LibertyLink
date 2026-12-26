# LCT1 | disposable Community transport

Test-only TCP/TLS boundary for [Entry v1](../ENTRY-V1.md). No GTA integration, public listener, LAN compatibility, world simulation, save operations or directory updates. The four synthetic seats are a fixed fixture, independent of operator settings. Never forward or proxy this port. Use an isolated machine or network namespace with trusted local processes only.

## Linux ARM64

From this directory on a disposable ARM64 Linux machine with Go (tested 1.26.12), Node 24, Python 3.10+ and OpenSSL 3 installed, run

```sh
set -eu
tmp=$(mktemp -d)
go test -count=1 ./...
CGO_ENABLED=0 GOOS=linux GOARCH=arm64 go build -trimpath -buildvcs=false -o "$tmp/lct1" .
sha256sum "$tmp/lct1"
python3 verify.py "$tmp/lct1"
```

On Linux x64 use the same cross-build and replace the last command with
`python3 verify.py qemu-aarch64 "$tmp/lct1"`. For native race checks use
`go test -race ./...`, `go build -race -o "$tmp/local" .` and
`python3 verify.py "$tmp/local"`.

The script starts the sibling Node issuer with fresh secrets, in-memory SQLite and five disposable accounts. It starts the selected executable with a temporary IP certificate and a random loopback port, checks TLS trust and exchanges real Entry v1 tickets. It ends both processes, including on assertion failure. Do not use production secrets or accounts. The fixture uses local HTTP for the disposable issuer only. Native launcher calls still require authenticated HTTPS. Keep secrets out of command arguments, logs, files and URLs.

For a manually managed isolated fixture, the executable invocation is
`"$tmp/lct1" -cert /path/to/test-cert.pem -key /path/to/test-key.pem -api 8080 -port 9443`.
The certificate needs a 127.0.0.1 IP SAN. Inject the same freshly generated 32-byte unpadded base64url LL_COMMUNITY_ENTRY_KEY into the two service environments. Only Node receives its own separate admin key. Run the sibling server.mjs on loopback before the transport. Neither service should share a namespace with untrusted local users. The internal verifier uses plain HTTP to a fixed loopback address, no proxy or redirects. It assumes a trusted local issuer and port ownership. Keep the private key protected and trust the test certificate only in the fixture client.

## Native test adapter

Lock the client to Community / official-community / Freeroam before connecting. Verify server certificate and endpoint identity, TLS 1.3 only. TCP is a stream. Read exactly the widths below, no delimiters. Letters are literal ASCII, opaque strings are 43 ASCII unpadded base64url bytes, integers and IEEE 754 floats are big-endian.

|Direction|Bytes|Meaning|
|---|---|---|
|Server → client|LCT1 + challenge (47 total)|Fresh 32 random bytes encoded for this connection, 30 s deadline including admission|
|Client → server|J + ticket (44) or R + previous + ticket (87)|Exactly one admission request|
|Server → client|A + slot:u8 + binding (45)|Slot 0–3 is reusable, binding stays in memory for reconnect|
|Client → server|P + sequence:u32 + x,y,z:f32 (17)|Synthetic sample only, start at 1, increment by 1, finite components within ±100000|
|Server → client|S + count:u8 + count × (slot:u8 + sequence:u32 + x,y,z:f32)|0–3 other active samples younger than 2 s at selection|
|Client → server|Q (1)|Intentional departure, best-effort issuer close, then EOF|

Pass the received challenge and null (J) or previous binding (R) to the existing launcher entry callback on its authenticated session. Send only its ticket and, for R, the prior binding. Never send a login bearer. Use a fresh challenge and fresh ticket on every reconnect. Replace the binding and reset sequence after A. Wait for each S before another P and allow at least 100 ms after each response. First P with (1,2,3) is hex `50 00000001 3f800000 40000000 40400000`. Empty S is `53 00`. Unknown commands, denial and timeout close the socket without details. Never downgrade to LAN or auto-retry R as J.

## Limits and acceptance

Handshakes have 5 s, authenticated reads 20 s, writes 2 s. At most 12 sockets are handled. A single room lock serializes admission, replacement and validation. Each sample checks its sender and each included peer with the issuer. A 5 s sweep checks active sockets, including idle revocation. Each check has a 1 s timeout. Invalid grants, changed permissions, verifier errors and local monotonic expiry fail closed. A disconnected seat can remain reserved for the remainder of its 90 s lease without renewal. A server restart loses local reconnect state. If a reply is lost after redemption, wait for issuer expiry and explicitly start a new Community join. Delivery of already-authorized in-flight data cannot be recalled.

The probe exercises wrong-connection consumption and replay, two peers, reconnect replacement, session mismatch, saturation, nonfinite and repeated frames, voluntary exit, idle logout and issuer loss. Before public testing, replace the synthetic exchange with a separately reviewed authoritative adapter, enforce configured capacity and abuse controls, review trusted service isolation and ingress, and verify Windows and macOS together. Demonstrate campaign-save isolation including crash recovery, no campaign access, no LAN host, trainer, admin or OP capabilities, and equal player rights. Keep the listing offline until accepted.

## Inactive Windows candidate

[windows-hosted.patch](validation/windows-hosted.patch) is inert text. Review only with
`git apply --check community-server/transport/validation/windows-hosted.patch` from repository root. It assumes this module and the launcher are present. Do not activate or submit workflow changes while the legacy workflow can queue personal runners. Coordinate with the CI owner first. After migration and review the candidate requires a manual dispatch on main, runs on GitHub-hosted Windows Server 2025 x64 and publishes no releases. Public repositories keep outputs only on the ephemeral VM. Private repositories can retain only the development launcher for one day. A successful build does not exercise the GUI or game.
