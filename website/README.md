# LibertyLink website

A dependency-free, responsive static website for the LibertyLink repository.

## GitHub Pages

Public website:

    https://thomasek983-maker.github.io/LibertyLink/

The dedicated `.github/workflows/deploy-website.yml` on `main` publishes this folder when `website/**` or the deployment workflow changes. It uses GitHub-hosted Ubuntu and uploads only the static website, not the complete repository. Pages deploys only from `main`, avoiding the environment's restriction against `integration/1.0`. Keep development changes on feature branches; use a site-only pull request to main when the website needs updating.

### One-time repository setup

1. Open the repository's **Settings → Pages**.
2. Under **Build and deployment → Source**, select **GitHub Actions**.
3. Save the setting if GitHub presents a Save button.
4. Merge a website-only PR to `main`; the **Publish LibertyLink website** workflow starts automatically.
5. Open **Actions → Publish LibertyLink website**. The successful Pages job and github-pages environment summary show the live URL.

The repository is currently public. This means both the website and the source code in the repository are publicly readable. GitHub Pages itself is also public. No private source code is published separately from the repository.

## Preview locally

From the repository root, run:

    cd website
    py -m http.server 8080

Open http://localhost:8080.

No npm install or build step is required.

## Pages

- index.html — project overview, feature status, and FAQ.
- getting-started.html — client download and first-session guide.
- server-guide.html — Windows LAN relay hosting tutorial.
- styles.css, app.js — shared responsive styling, language switch, mobile navigation, and copy buttons.
- assets/liberty-city.svg — original vector skyline artwork.

## Optional account recovery (development candidate)

The Community portal has bilingual account recovery controls, hidden and disabled by default. They are shown **only** after the configured HTTPS API (or the documented localhost-only fixture) passes the existing health/directory checks and returns exactly `{"enabled":true}` from `GET /v1/recovery`. A 404, malformed capability, unavailable service or unverified session leaves the controls hidden. Neither the website nor this change enables a production endpoint, registration, Caddy routes, or gameplay.

- Signed-in users explicitly confirm generation/revocation using their current LibertyLink password. Generation replaces the previous code and displays the new canonical code once; no previous code can be retrieved.
- The receipt is held only in the live DOM, erased on close, navigation/tab hide, refresh, language/account changes, logout/revocation or after at most 60 seconds (sooner on session expiry). Copy requires a deliberate button click; clipboard contents are outside the portal's control, so save the code privately and clear the clipboard.
- Signed-out reset uses an account username, valid saved recovery code, and matching new password. Successful reset consumes the code and signs out existing sessions; the portal does not automatically sign in. Automated recovery is not available without a valid code.
- Requests use existing bounded fixed-origin JSON transport without redirects, credentials cookies, referrer or browser cache. Recovery mutation successes also require the server's `Cache-Control: no-store` header. Stale or uncertain mutations never display a late receipt or auto-retry; perform a fresh verification after settlement.

Run the portal tests with the existing launcher test toolchain (Node and the locked JSDOM dependency): `cd desktop/launcher && node --test tests/community-portal-recovery.test.mjs tests/community-portal-identity.test.mjs`. Recovery tests use synthetic exact API replies and disposable DOM, not production credentials or an enabled hosted backend. The identity test uses a disposable real Node account API. Once the default-off backend recovery candidate is integrated, explicitly run `node --test tests/community-portal-recovery-backend.integration.mjs` in the launcher directory: it rehearses the actual enabled Node API with only an in-memory database, random fixture credentials, a loopback listener and the same portal DOM, including one-time code replay, session revocation, reset and revoke. Browser TLS/CORS acceptance and live hosting remain separate operator tasks.

## Accuracy notes

The site intentionally describes the current relay as trusted-LAN only, unauthenticated, and limited to four peers. It warns against public internet exposure and router port forwarding. The server commands and UDP ports are based on dedicated-server/main.go in integration/1.0.

Update the pinned release links and capability/limitation copy when a new gameplay release is accepted. The 0.5.0 Windows launcher preview is not advertised as a gameplay client because its Play and Join paths are disabled.
