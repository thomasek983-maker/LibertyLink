# Optional account recovery codes (development only)

The Community API has a **default-disabled** constructor option,
`createCommunity({ recoveryEnabled: true, ... })`, solely for isolated
development/testing. The CLI, production environment, Caddy allowlist, health
schema, account/login responses, registrations and directory have **not**
been changed to activate or advertise recovery. The production launcher or
website must not enable recovery based on a guessed URL or a stale setting.

## HTTP contract

All recovery responses use the existing JSON and `Cache-Control: no-store`
policy. HTTPS is mandatory for a future deployed client. Respect the configured
portal origin and trusted proxy boundary. Never place passwords/codes in URLs,
logs, telemetry, browser storage, cookies, analytics, or automatic retries;
only send exact JSON bodies. Code generation receipts are one-time displays:
there is no endpoint to retrieve an existing code.

| Method | Path | Request | Successful response |
|---|---|---|---|
| GET | `/v1/recovery` | No body, no account credentials required | 200 `{"enabled":true}` only when enabled |
| POST | `/v1/recovery/generate` | Current bearer, `{"currentPassword":"..."}` | 200 `{"recoveryCode":"..."}` |
| POST | `/v1/recovery/revoke` | Current bearer, `{"currentPassword":"..."}` | 200 `{"revoked":true}` |
| POST | `/v1/recovery/reset` | No bearer required, `{"username":"...","recoveryCode":"...","newPassword":"..."}` | 200 `{"signedOut":true}` |

404 on discovery (including older deployments) means unavailable, not a prompt
to submit credentials. Fail closed if discovery is malformed or unreachable.
Disabled routes are 404. Code generation replaces the sole prior code; it
does not add spare codes. Revoke is idempotent. The code is canonical,
case-sensitive, 43-character unpadded base64url for 32 bytes of OS-generated
randomness. Store it offline in a private password manager or safe place. Do
not send it to a support operator, agent, or chat. If both password and code
are lost, there is no email/operator rescue mechanism in this implementation.

Recovery requests reject unexpected/missing/duplicate fields, non-string
values, noncanonical code aliases, invalid UTF-8/passwords, and same-password
reset. Username follows normal account case-insensitive rules. A structurally
valid unknown username, absent/revoked code, wrong code, or stale/replayed
code yields the same 403 body `{"error":"Invalid recovery credentials"}`.
400 is invalid input, 401 is missing/expired management session, 403 on
management may be incorrect current password, 409 on management is a
competing recovery change (refresh before any deliberate retry), and 429 is
the existing bounded rate-limiter response. A lost generate/reset response
is uncertain: never automatically retry; a signed-in owner can explicitly
rotate the code again, or after reset attempt login with the new password.
Reset generates no session or bearer; sign in explicitly with the new password.

## Security and state

SQLite stores only a SHA-256 digest of the one 256-bit random code, associated
with the immutable account ID. No plaintext code, username enumeration/status
endpoint, recovery role, alternate profile, or native game permissions.
Management requires fresh current-password scrypt verification and rechecks
the actual session and original password hash inside the write transaction;
the prior digest is checked to prevent a concurrent rotate/revoke from silently
overwriting newer state. Structurally valid unsuccessful reset guesses receive
the same fixed digest comparison/error without invoking expensive scrypt.
The existing four-worker password hash limit remains shared.

Reset atomically consumes the exact digest, updates the exact previous
password hash with a new random salt, and deletes every account session.
A stale or racing operation cannot commit. The server then synchronously
revokes the account's room membership and pending/live Entry state; even
reservations left by previously pruned sessions are removed by immutable
account ID. Ordinary password changes also delete the recovery digest even
with routes disabled. Account ID, preferences, separate Community profile and
durable property data are not modified. Set no new cookie or auto-login token.

Generation/revocation share 8 requests/minute per IP and 5 per account;
reset has 8/minute per IP and 5 per case-normalized username, including unknown
names. The existing overall API and bounded map limits also apply. These
are single-process, in-memory limits, reset on service restart; per-name
throttling can temporarily affect a legitimate owner under abuse. This is not
distributed abuse protection or a timing-indistinguishability guarantee.

## Backup and rollback boundary

The existing POSIX sanitized snapshot tool now removes recovery digests from
the **copy only**, alongside sessions, closes registration, securely deletes
rows, VACUUMs, and verifies the scrub. The source database is unchanged.
Sanitized backups from this schema cannot resurrect consumed codes; older
schemas with no recovery table remain supported. Restored players must create
new recovery codes after an audited feature activation. A raw/unsanitized
SQLite copy could roll credentials back and is not a supported recovery
restore; invalidate all recovery digests offline before using such a copy.
Even with sanitized snapshots, historical password hashes inherently roll back:
a backup is not a password-revocation journal. Keep restores offline/closed
until operator review and appropriate password rotation; do not assume that
a previously changed password stays invalid after an older restore.

Run `node --test recovery.test.mjs` and `node --test` in
`community-server`. Test accounts, keys, and databases are temporary and
disposable. These tests are not approval to expose any recovery endpoint to
the Internet. Public deployment, independent security review, actual TLS
edge configuration, operational restore procedures, and UI acceptance are
separate gates.

The generation-aware Go transport is also exercised using real TLS sockets
and the actual opt-in Node issuer:
```sh
cd transport
go build -o /tmp/libertylink-recovery-lct1 .
python3 verify-recovery-tls.py /tmp/libertylink-recovery-lct1
```
Two live account peers exchange B/T observations. Reset revokes the old socket,
generation, bearer and outstanding reconnect ticket while preserving the
other peer and the reset account's private profile on fresh admission. This
is a disposable loopback protocol test, not actual public/gameplay acceptance.
