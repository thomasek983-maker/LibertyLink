# Shared LibertyLink account contract (v1)

Community uses one immutable account ID in the account database, not three
platform-specific identities. Website, Windows and Mac each obtain their own
separate seven-day bearer session from the same **operator-verified HTTPS origin**.
The username is case-insensitive during login; its stored spelling and immutable
account ID remain authoritative. There is no Rockstar/Steam credential flow,
no LAN identity migration and no account-based player operator privilege.

| Method | Path | Authorization | Result |
| --- | --- | --- | --- |
| GET | `/health` | none | service `libertylink-community`, version 1, registrationOpen |
| GET | `/v1/servers` | none | official persistent Freeroam directory (online and joinable independent) |
| POST | `/v1/accounts` | none | `201`, account, preferredMode, bearer and expiry if registration is open |
| POST | `/v1/login` | none | `200`, same account and a new independent session |
| GET | `/v1/me` | bearer | immutable ID, stored username, preferredMode |
| PATCH | `/v1/me` | bearer | preferredMode only: Freeroam, Jobs, Racing, Minigames |
| POST | `/v1/logout` | bearer | `ok: true`, revoke just this session |
| POST | `/v1/logout-all` | bearer | `signedOut: true`, revoke all account sessions |
| POST | `/v1/password` | bearer | `signedOut: true`, revoke all sessions after a valid rotation |

A directory refresh must never attach bearer credentials or invalidate an
unrelated signed-in session. A 401 on a request carrying a bearer invalidates
that local session. An online but closed server must not be called offline.
The official directory is display data; it cannot start the game. Preferred
mode is a preference, not gameplay selection or authority. Authentication
requests are native HTTPS in the launchers with no redirect or cookie storage;
no token is exposed to unrelated UI or the game IPC pipe. The website keeps its
own token in memory and sends only the configured portal Origin; foreign
origins and browser-origin `/v1/entry` calls are denied.

The API origin is configured by the operator. Do not copy a private host,
secret, test account or trust override into release assets, public source or
Pages. Until verified staging, leave website origin unset and registration and
Community gameplay closed. A verified account login does not authorize actual
native gameplay, jobs/rewards, a physical property/vehicle effect, or story save
access; native admission and profile/ownership acceptance are independent gates.

## Verification

- `node --test community-server/server.test.mjs`: the shared-account regression
  registers through the portal origin and logs in like Windows/Mac clients.
  It proves the same immutable identity with distinct sessions, preference
  continuity, selective logout, logout-all and password rotation, browser
  gameplay-entry refusal, foreign-origin refusal and closed directory.
  This is actual backend HTTP on loopback; the named Windows/Mac clients are
  protocol fixtures, not a claim that their graphical login screens ran.
- `python3 community-server/deploy/verify-https.py`: actual local Caddy HTTPS
  proxy with temporary trust, separate accounts and C# account/entry client,
  verifies native routes and rejects unsafe alternate destinations; requires
  Node 24, Caddy, OpenSSL and .NET 8. Swift probe is optional. No game starts.
- `python3 tests/windows_community_account_contract.py` and
  `python3 tests/macos_dashboard_contract.py`: source regression contracts for
  isolated directory and account state; native desktop acceptance remains separate.
- `python3 tests/macos_community_account_test.py` on Apple Silicon compiles the
  exact Swift account class and exercises a local intercepted URLSession
  (no network): registration gate, identity verification, directory errors,
  preference and per-device/global revocation/password. Actual certified
  network/installed UI acceptance remains separate.
- `node --test desktop/launcher/tests/community-portal-identity.test.mjs` with
  launcher dependencies installed runs the actual website account form and
  preferred-activity controls in a DOM fixture with the real disposable Node
  API, emulating the configured browser Origin on loopback. It verifies the
  same immutable identity, preference persistence, foreign/incompatible
  directory rejection, logout-all and absence of persisted tokens.
  The Tauri account HTTPS fixture separately exercises real native TLS.


For staging, both users must be able to create and use the exact same account
through the real website and installed launchers at the certified configured
origin. Confirm the returned identity/preferences, sign out from one client
without signing out the other, then revoke all. Use only disposable test
accounts and clean up afterward. Keep the public Community game closed until
separate real GTA profile, transport and gameplay tests pass.
