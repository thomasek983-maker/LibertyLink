# LibertyLink community control plane

A standalone Node.js 24 HTTPS-reverse-proxied control plane. It does not expose the existing unauthenticated LAN relay. SQLite stores salted scrypt password hashes, account records, hashed revocable seven-day session tokens, and validated official-server settings. Registration/login/log out work without Rockstar credentials. The directory reserves the official LibertyLink Community identity, explicitly offline and not joinable until an authenticated gameplay transport is verified. Public game hosting is not implemented by this service alone.

## Run and test locally

From the repository root:

```sh
cd community-server
npm test
LL_COMMUNITY_ADMIN_KEY="$(node -e 'console.log(require("node:crypto").randomBytes(32).toString("base64url"))')" npm start
```

The service binds to `127.0.0.1:8080` only. Open `http://127.0.0.1:8080/community.html` for the real local registration and account UI. Keep the randomly generated admin secret private; supply it in a protected environment file if you will administer a persistent installation. Never commit the environment file or database. The website on GitHub Pages cannot host the database or accept registrations until an HTTPS API endpoint is configured.

## API

- `GET /health` checks the HTTP service, not game availability.
- `GET /v1/servers` reads the real configured official row; join is false until public gameplay exists.
- `POST /v1/accounts` and `POST /v1/login` accept JSON `{username,password}` and return a bearer session.
- `GET /v1/me` and `POST /v1/logout` use that bearer session.
- `GET` and `PATCH /v1/admin/settings` require the separate administration secret. Only `name`, `description`, `mode`, `maxPlayers` (1–4), `allowRegistration` are accepted.

## Official community world

The official listing is fixed to Freeroam. This planned persistent world covers jobs, apartments, garages, races and other free-roam activities. All players have equal gameplay rights. No player OP, administrative rank or trainer advantage exists in the account contract. Technical configuration and moderation stay outside gameplay. The service has no game authority. The directory reports planned rules and remains offline pending actual game verification.

On startup, legacy official listings with a different mode and legacy community Story preferences are reset to Freeroam. No private server or story co-op configuration is read or changed. Fresh proxy databases start with registration closed. Existing databases retain their registration policy, so review it before allowing external traffic. Accounts retain up to eight active sessions.

## HTTPS regression

On Linux with Node 24, .NET 8 SDK, Python 3, OpenSSL and Caddy in PATH run `python3 deploy/verify-https.py` from community-server/. The test validates the Caddyfile, starts a temporary loopback-only proxy and database, checks the public route allowlist, preflight and registration policy, and builds a probe linked to the Windows launcher's actual HTTP client. Certificate trust is scoped to the probe process. No trust store changes, public listeners, UI automation or live accounts are involved.

## Account security

POST /v1/password requires a session bearer, currentPassword and newPassword. New credentials require 12 or more Unicode code points and at most 128 UTF-8 bytes. The change revokes all sessions and entry bindings. POST /v1/logout-all revokes every session for the authenticated account. Both return signedOut true. The portal exposes these actions after login. The login endpoint retains compatibility with existing credentials but rejects malformed UTF-8 and unpaired surrogate text rather than silently aliasing replacement characters. The service does not collect email or implement lost-password recovery.

## Deployment prerequisites

Use the [operational checklist](deploy/CHECKLIST.md) before exposing any endpoint. Proxy deployments now require both LL_ENABLE_REGISTRATION=1 and the stored allowRegistration flag. Keep the environment switch off until restricted staging. GET /health exposes the effective registrationOpen state. Run python3 deploy/verify-backup.py with age and age-keygen installed for the encrypted restore drill.

Use a VPS with Node 24, a DNS name, TLS reverse proxy, restricted system account, durable database storage, backups, and abuse controls. Set `LL_COMMUNITY_ADMIN_KEY`, `LL_COMMUNITY_DATABASE` to an absolute path in a private persistent directory, and optional `LL_COMMUNITY_PORT`. Proxy only HTTPS requests to localhost; do not make the origin or existing UDP LAN relay directly reachable. For the GitHub Pages frontend, set `community-config.js` to the independently verified HTTPS API origin, and set `LL_COMMUNITY_PUBLIC_ORIGIN` on the API to the exact Pages origin. Leave the frontend origin empty until the real API is installed and verified. A reverse proxy should enforce per-client rate limits; the app uses the socket peer by default and the direct proxy's overwritten X-Real-IP only in proxy mode. Review account recovery, moderation, data deletion and security before public registration.

No hosting account, credentials, DNS, VPS, public gameplay service, or live server population is assumed or fabricated. Do not deploy the unauthenticated relay publicly. See `docs/COMMUNITY-READINESS.md`.

## Local technical operator

On the approved Linux VPS, use the account/control-plane maintenance CLI from the exact deployed checkout:

```sh
sudo python3 /opt/libertylink/community-server/deploy/community-ctl.py status
sudo python3 /opt/libertylink/community-server/deploy/community-ctl.py set --name "LibertyLink Community" --max-players 4
sudo python3 /opt/libertylink/community-server/deploy/community-ctl.py close-registration
```

The operator key is read only from the private root-owned environment file, never passed on the command line or printed. The interface checks actual local health, directory and effective settings, and can change only the listing name, description and capacity. It never grants player administration, enables trainer/story gameplay, opens registration or starts a public listener. Changes are read back; an uncertain result is not retried automatically. Run `python3 community-server/deploy/verify-operator.py` from the checkout for the disposable Node/SQLite regression.

## Source-only operator staging bundle

From a repository with the exact tested commit, `python3 tools/build_control_plane_bundle.py --source-sha <full SHA> --output LibertyLink-Control-Plane-QA.tar.gz` produces a reproducible source archive containing the community service, website and a SHA256 inventory, but no credentials, database or game files. Transfer it only to the approved VPS. Independently obtain the exact commit, archive SHA256 printed by the reviewed builder and the separately reviewed `tools/rehearse_control_plane_bundle.py` from the trusted operator approval channel. Do **not** treat the bundle's own manifest or commit marker as authentication.

On Linux as a normal unprivileged operator (never sudo), run the trusted checker before extracting or running any archive content:

```sh
python3 rehearse_control_plane_bundle.py --archive LibertyLink-Control-Plane-QA.tar.gz \
  --source-sha <approved-commit> --archive-sha256 <approved-archive-SHA256>
```

The checker validates every file and canonical manifest, rejects links and non-source paths, then stages a temporary private tree with a fresh HOME/TMPDIR, no inherited service configuration, Node 24 tests and the disposable operator CLI fixture. Tests use only temporary SQLite and ephemeral loopback HTTP; the checker never opens a production connection or calls systemd. It is **not a sandbox for untrusted code**: use only approved archives from a reviewed commit and never run it as root. The JSON result reports the exact source digest and outstanding backup/restore, compatibility, retained rollback and independent HTTPS gates. It does not install files, preserve a staging tree, authorize deployment or open registration or gameplay. The archive is not a game server or a release. For the separate closed-source maintenance plan, atomic swap/rollback simulation and future manually approved Ubuntu operator steps, see [CLOSED-SOURCE-UPGRADE.md](deploy/CLOSED-SOURCE-UPGRADE.md).

## Public HTTPS readiness (read-only)

From a computer that can reach the approved API, run `python3 community-server/deploy/check-public.py https://<approved-api-host> --portal https://thomasek983-maker.github.io`. It checks system-trusted TLS, actual health and the closed official directory, rejects exposed admin/internal/room routes, and checks approved versus foreign CORS without creating an account or sending any private credential. Add `--require-portal` only once the operator has configured the Pages origin. Exit 2 means registration is open or portal verification is not ready; it never changes the server. An unreachable endpoint from one computer is not proof the VPS is down. A green check is still only control-plane readiness, not game online status.

## Launcher setup and staging

Set the **launcher process** variable `LL_COMMUNITY_ORIGIN` to an operator-verified HTTPS origin without a trailing slash. Check the displayed host before using an independent LibertyLink password. No endpoint is built in. Both native launchers support directory refresh, registration, login and logout. The bearer is kept in process memory. Saving a preferred activity uses `PATCH /v1/me` with `{"preferredMode":"Freeroam"}`, `Jobs`, `Racing` or `Minigames`. The selection persists in SQLite and returns on login. This preference grants no game permissions. Logout while connected to revoke the session immediately.

Staging on a dedicated Linux host with no untrusted local users:

1. Install Node 24 at /usr/bin/node and Caddy. Copy community-server/ and website/ (source only) into /opt/libertylink as root-owned, read-only application code. Keep all secrets and databases outside that tree.
2. Create /etc/libertylink/community.env as root with mode 0600. Set LL_COMMUNITY_ADMIN_KEY to a unique random 32-byte base64url secret and LL_COMMUNITY_PUBLIC_ORIGIN to https://thomasek983-maker.github.io only after approving that origin. CORS applies to the whole origin. The systemd unit enables proxy mode, so only use it behind the provided direct edge proxy which overwrites X-Real-IP. Do not chain an untrusted proxy.
3. Install deploy/libertylink-community.service under /etc/systemd/system, run systemctl daemon-reload and systemctl start libertylink-community. Before opening ingress, PATCH /v1/admin/settings locally with allowRegistration false using the admin bearer and X-Real-IP: 127.0.0.1. Admin and internal routes remain local: the backend requires a direct loopback socket, no X-Forwarded-For, and exact loopback X-Real-IP when proxy mode is enabled, in addition to the distinct credential. Use a protected local client without logging headers. The Pages UI keeps the local admin form hidden.
4. Set LL_API_HOST to the chosen DNS hostname in Caddy's environment. Validate deploy/Caddyfile with caddy validate --config deploy/Caddyfile --adapter caddyfile. Configure edge abuse protection and restrict ingress to approved testers during staging. Permit only HTTPS and required certificate provisioning traffic, keeping 8080 and game UDP private. Verify TLS, /health, /v1/servers and that admin and room requests return 404 from outside. Test registration only within the restricted staging group.
5. Verify an encrypted SQLite online backup and restore, session revocation, per-client limits and moderation before enabling registration. Update the Pages API origin in a separate website PR after acceptance. For rollback disable ingress, stop the service and revert the frontend origin. Preserve the private database and backups.

## Experimental position exchange

Only tests enable `createCommunity({experimentalRoom:true,...})`. The shipped entry point and proxy leave it inaccessible. Use one process per test room. Each POST requires the original account bearer and JSON. Join /v1/room/join with server official-community. Send the returned ticket, strictly increasing safe integer sequence and three finite coordinates in position to /v1/room/frame at up to 20 Hz. Leave via /v1/room/leave with ticket. A fresh join invalidates the previous ticket. Idle timeout is 10 seconds, ticket lifetime 60 seconds. Logout revokes membership. The server enforces identity, capacity, sequence, bounds and displacement. It cannot validate initial game placement or physics. This prototype has no native game adapter, public availability, load acceptance or compatibility claim. Never use real credentials over plaintext.

The disabled-by-default Community entry interface, integration vectors and security review are in [ENTRY-V1.md](ENTRY-V1.md).
