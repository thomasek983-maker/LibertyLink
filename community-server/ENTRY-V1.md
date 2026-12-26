# Community entry v1

Status: integration contract only. The shipped directory remains offline. No launch, game transport, LAN migration or campaign-save adapter is enabled. An account alone cannot join a game.

## Trust boundary

Use one community API process per database and a co-located game verifier on a trusted dedicated machine. Without LL_COMMUNITY_ENTRY_KEY the endpoints return 404. For isolated tests inject an independent 32-byte CSPRNG value encoded as 43 base64url characters without padding into the two services via protected configuration. Never send it to a launcher. The admin key is different. Keep the loopback listener private and Caddy's /internal/* deny rule intact. Behind the supplied proxy the verifier sets X-Real-IP to 127.0.0.1 on direct loopback requests. A remote verifier requires a separately reviewed authenticated channel. Do not port-forward this API or the LAN relay.

All calls use POST with application/json and an Authorization Bearer header. Do not send an Origin header. Client issuance requires the account bearer over HTTPS. Internal calls require the entry service key over loopback. Never put any credential, challenge response or bearer into command lines, query strings, telemetry, files or logs. Transfer only a ticket over the authenticated, confidential game channel. Use protected in-process callbacks or private IPC between launcher and client, never a public URL handler. No redirects.

## Integration sequence

Every body has exactly the listed fields. Every request includes the four fixed fields in this example. A game server must generate an independent unpredictable 32-byte challenge per connection attempt, encode it as unpadded base64url and retain it on that connection for at most 30 seconds. Never accept an echoed client challenge as the server's expected value. Pin the connection's original context before authentication. Reject any LAN or Story transition in either direction, including reconnect and error recovery.

1. On a new Community connection pass the fresh challenge and null previous binding to the signed-in launcher. The Windows instance method is Launcher.RequestCommunityEntry(challenge, previous). Swift uses CommunityAccount.requestCommunityEntry(challenge:previous:) on the existing account instance. Both return only the opaque ticket in memory. No button or automatic launch is wired. The launcher sends /v1/entry as below. This deterministic test challenge is 32 bytes of 0x01 and must never be used in a real connection.

```json
{"version":1,"server":"official-community","context":"Community","mode":"Freeroam","challenge":"AQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQEBAQE","previous":null}
```

2. HTTP 200 echoes the six fields plus ticket (43 base64url characters) and expiresInMs (30000). The game verifier POSTs /internal/v1/redeem with the original six fields from its connection state plus ticket, without expiresInMs. Validate the entire response before admitting anyone. Example shape below, with placeholders for random fields.

```json
{"version":1,"server":"official-community","context":"Community","mode":"Freeroam","accountId":"<32 lowercase hex>","profile":"<32 lowercase hex>","binding":"<43 base64url>","saveKey":"community/v1/<profile>/world","leaseMs":90000,"permissions":{"lanHost":false,"trainer":false,"admin":false,"op":false,"campaign":false}}
```

3. Bind the verified account, profile, scope and binding to the authenticated connection. Enforce capacity, ownership and all restrictions on the gameplay server, independently of client claims. No LAN host inheritance or privilege escalation. For /internal/v1/check send the four fixed fields plus accountId and binding. Require the same grant and renew only from the actor’s own authenticated activity. For passive validation (other actors, idle sweep, peer snapshots or capacity pruning), /internal/v1/inspect uses the same body and returns the same full grant **without renewing** either deadline. Stop processing immediately on failure. Enforce a local monotonic 90-second maximum from the last successful check. /internal/v1/close uses the same body and returns {"closed":true}. Close on intentional departure. Never fall back to another mode.
4. For transient reconnect use a fresh server challenge and the last verified binding as previous on both issue and redeem. Keep the original account session. Accept only the same verified account, profile, mode and server, atomically replace the binding and evict the old connection. A previous binding is a correlation value, never authorization. The old binding and sibling pending tickets become invalid. A missing binding while active returns 409. Expiry, logout or restart requires a fresh, explicitly initiated Community entry. Never retry a failed reconnect as a new join.

## Save isolation

saveKey is a **logical SQLite path**, never an OS filename. The API allocates a random stable profile under community_profiles for the authenticated account. The reserved world_state column starts NULL. No payload import, save upload or game data mutation is exposed. Resolve storage only by the verified account and profile pair. Never append client strings to a directory or reinterpret this key as a native path. The issuer and both launcher entry calls perform zero campaign file operations. Before enabling play the adapter must prove native campaign reads, writes, autosave and cloud sync are disabled or isolated, including crash and reconnect. If isolation cannot be established, refuse launch. Never call the LAN/story launch or backup path for Community.

## Security review and reproducible checks

The server keeps only a digest of each ticket, bound to account, session, challenge and prior binding. The synchronous consume step precedes grant creation. Invalid scope is rejected before lookup. A wrong challenge after lookup burns the ticket. Same-process replay, cross-account reconnect, revoked sessions, expired bindings and invalid fields fail closed. A stolen live bearer or compromised verifier remains a risk. TLS, endpoint trust, challenge freshness and protected local IPC are essential. Logout invalidates server state immediately, but an already admitted game sees revocation on its next check. Do not run multiple issuers behind a load balancer. Clock integrity, key rotation, crash recovery, load, native sandbox and adversarial cross-platform checks remain deployment gates.

Run node --test entry.test.mjs and python3 deploy/verify-https.py from community-server/. The Node vectors use fixed challenge bytes 01 and 02 and disposable credentials. Expect one 200 and one 403 on simultaneous redemption, 400 on Story/LAN/extra fields, 403 on cross-session or wrong-challenge redemption, 403 at exactly 30000 ms and 90000 ms respectively, and the same profile after reopening SQLite. The staging probe runs real Caddy TLS for the linked Windows client. With swiftc installed it also compiles the Swift entry source and exercises a synthetic URLProtocol fixture, including a mismatched Story response. This does not certify macOS TLS, SwiftUI or gameplay.


### Authoritative room capacity

Fresh ticket redemption reserves an account binding atomically in the single
issuer, using the current operator `maxPlayers` value (1–4). The relay's fixed
physical four-slot ceiling is unchanged. Reserved disconnected bindings count
until close, logout or expiry; a lower capacity never evicts current players
and their exact reconnect remains allowed. Fresh redemption at the capacity
limit is denied and the consumed ticket is not reusable. The reserved count
is internal only: the public directory stays offline with unknown player count
until actual gameplay acceptance. Test with `node --test entry.test.mjs` and
`LL_VERIFY_CAPACITY=1 python3 transport/verify.py /path/to/compiled/lct1` from
`community-server/`.
