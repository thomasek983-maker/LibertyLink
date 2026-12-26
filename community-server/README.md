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

## Deployment prerequisites

Use a VPS with Node 24, a DNS name, TLS reverse proxy, restricted system account, durable database storage, backups, and abuse controls. Set `LL_COMMUNITY_ADMIN_KEY`, `LL_COMMUNITY_DATABASE` to an absolute path in a private persistent directory, and optional `LL_COMMUNITY_PORT`. Proxy only HTTPS requests to localhost; do not make the origin or existing UDP LAN relay directly reachable. For the GitHub Pages frontend, set `community-config.js` to the independently verified HTTPS API origin, and set `LL_COMMUNITY_PUBLIC_ORIGIN` on the API to the exact Pages origin. Leave the frontend origin empty until the real API is installed and verified. A reverse proxy should enforce per-client rate limits; the app's rate limiter uses the socket peer and intentionally does not trust spoofable forwarded headers. Review account recovery, moderation, data deletion and security before public registration.

No hosting account, credentials, DNS, VPS, public gameplay service, or live server population is assumed or fabricated. Do not deploy the unauthenticated relay publicly. See `docs/COMMUNITY-READINESS.md`.
