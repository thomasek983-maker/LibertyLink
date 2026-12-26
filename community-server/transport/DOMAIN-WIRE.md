# LCT1 generation domain commands (isolated test boundary)

This is a private loopback-only domain bridge, default **off**, not a
public gameplay endpoint or a verified GTA client. It uses the actual
generation-aware TLS transport (the existing lowercase j/r admission and B/T).
Legacy J/R connections must never send D. Positions P remain untrusted,
visual-only; the bridge does not turn them into job checkpoints or rewards.
No native entity, world, save or trainer/host/admin operation is implemented.

## Operator boundary

Only the disposable test service should opt in, by passing `-domain` to
LCT1 **and** supplying `LL_COMMUNITY_DOMAIN_KEY` as a separate 43-character
base64url service credential. Missing or equal-to-Entry keys fail startup
when the flag is set. The flag defaults off even if the domain key is
present. The same key must be configured in the Node service through its
existing explicit in-process `createCommunity({domainConfig: ...})`
configuration; no Node production CLI config, proxy, public listener,
or registration behavior is changed. The Node service also rejects
keys equal to its admin or Entry credential.

Domain calls are sent only to the same fixed loopback issuer's
`/internal/v1/domain` endpoint via the private adapter. The server itself
supplies the exact active grant and scope; clients cannot provide account ID,
binding, profile, role, permissions, action strings, service keys or coordinates
in any domain command. Calls serialize under the room lock with seat replacement
and inspect the exact live grant without renewing it before and after the
adapter call. Node independently checks the grant inside each transaction.
Do not pass through arbitrary HTTP routes, proxy headers or error text.

## Binary wire

After B, the peer sends `D + length:u16 BE + opcode:u8 + arguments` where length
includes the opcode and is **1–89** bytes. Wait for the response before sending
another D, P or Q. One domain command per 250 ms minimum per admitted account
seat; rapid requests close the connection without spending issuer calls.
The last command time transfers on explicit reconnect of that seat. Domain
requests do not reset position sequencing, update observations, extend the
Entry lease or preserve stale replicas. Keep normal P/T cadence if using
replication independently; domain calls may take up to the bounded local
HTTP verification time, so any lost/expired pose must be reconnected safely.

IDs are ASCII, with no length prefix other than the outer frame. Property
catalog IDs: lowercase letters, digits, hyphen/underscore, 1–48 chars, first
alphanumeric. Ownership IDs: exactly 32 lowercase hex chars. Revisions:
8-byte unsigned BE, at most 9007199254740990. Route IDs: upper/lower ASCII,
digits, hyphen/underscore, 1–48 chars.

|Opcode|Arguments|Private action|
|---|---|---|
|1|none|properties.view|
|2|none|properties.catalog|
|3|revision + catalog ID|properties.claimApartment|
|4|revision + catalog ID|properties.claimGarage|
|5|revision + ownership ID|properties.releaseApartment|
|6|revision + ownership ID|properties.releaseGarage|
|7|none|activities.list|
|8|none|activities.status|
|9|none|activities.profile|
|10|route ID|activities.start|
|11|none|activities.abort|
|12|revision + ownership ID (32 bytes) + target catalog ID|properties.transferGarage|

Opcodes 1–11 retain their exact argument lengths. Opcode 12 alone extends
the previous frame bound: it changes the virtual garage atomically only if
the account owns the specified old token, the exact revision matches, and the
target is different, available and large enough for all vehicle entitlements.
A successful receipt has the next exact revision, target garage, rotated
ownership token and sufficient capacity; vehicles are retained, not spawned.
Old peers reject this additive command rather than interpreting it as a claim.

Response: `d + status:u16 BE + bodyLength:u32 BE + body`. On 200 the body is
bounded UTF-8 JSON (at most 256 KiB) matching the existing Node action's
documented result schema, with unknown/duplicate fields, identities,
privileges or malformed structures refused. Property records are virtual
entitlements only, and `nativeEffects` must be false. A persisted vehicle model
descriptor is exactly `{id,label}` or the retired-model tombstone
`{id,label,available:false}`. Only inventory snapshots accept this optional
literal false (not true, null or a string); the acquisition catalog still
exposes only configured models. A retired entitlement still occupies garage
capacity, belongs to the same account, and transfers unchanged. CID2 retains
its existing count-only projection, not a new vehicle-spawn or acquisition
operation. Error bodies always
have length zero; no service details, account identifiers, auth keys,
or raw error messages are returned.

- 400: malformed or unknown allowed-length request
- 403: refused command/service authorization (ownership or other denial)
- 404: unavailable configured catalog entry
- 409: conflict, stale revision, or missing trusted native activity evidence
- 429: domain service rate limit
- 503: disabled adapter/activity or unavailable/invalid service response

Malformed lengths, premature EOF, rapid D, legacy D, revoked/expired/replaced
binding, failed passive verification or transport loss close the socket. An
HTTP mutation can commit before a simultaneous logout or failed post-check;
the client must not retry blindly on missing response: reconnect with a valid
grant and refresh account revision before any new action. Ownership checks and
compare-and-swap revisions remain authoritative in Node. Domain list/status/
profile/start/abort may return 503 while native authority is disabled; raw
client poses can never enable or complete a job. No D opcode admits observe,
completion, reward, vehicle award, native effect, privilege, invalidate,
disconnect or arbitrary server commands.

## Verification

Run the new disposable integration separately from the other LCT1 fixtures:

```sh
(cd community-server/transport && go test -race ./... && go build -race -o /tmp/lct1-domain .)
python3 community-server/transport/verify_domain.py /tmp/lct1-domain
```

The Python fixture starts real Node SQLite and Go TLS peers with unique
temporary credentials and database. It tests default-off, missing/same/wrong
service key, virtual apartment/garage exclusivity and revision,
cross-account release/transfer, a lost committed transfer receipt, exact reconnect, revocation, persistence through a
service restart, malformed/legacy/rate limits, and no evidence/rewards from P
even with a disposable fixture's domain activity engine enabled for reads.
It uses no actual profiles, live server credentials or GTA data. The game
launcher still needs a reviewed native/launcher command consumer, proven
isolated profile, real GTA entity ownership and authoritative activity
observation before public gameplay; this change does not authorize them.

The independent retired-model regression uses the real Entry and trusted
property award APIs only in an offline throwaway SQLite fixture, with the
initial issuer stopped. It restarts the issuer with the model removed and
proves actual D/d reads and transfer across Go TLS, C# and Swift/C++ CID2:

```sh
python3 community-server/transport/verify-retired-model.py   /path/to/lct1 /path/to/Fixture.dll /path/to/swift-fixture /path/to/native-child
```

Use the disposable binaries built in
[NATIVE-DOMAIN-IPC.md](NATIVE-DOMAIN-IPC.md) (the C# client binary instead
comes from `tests/community_lct1_client_fixture/Fixture.csproj`) and
[MAC-SWIFT-CID2-FIXTURE.md](MAC-SWIFT-CID2-FIXTURE.md). On Linux, the Mac
fixture uses OpenSSL; this test does not establish Windows or macOS game
acceptance. No public award route, registration change, or physical effect
is introduced.
