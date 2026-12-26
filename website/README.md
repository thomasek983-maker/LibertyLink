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

## Accuracy notes

The site intentionally describes the current relay as trusted-LAN only, unauthenticated, and limited to four peers. It warns against public internet exposure and router port forwarding. The server commands and UDP ports are based on dedicated-server/main.go in integration/1.0.

Update the pinned release links and capability/limitation copy when a new gameplay release is accepted. The 0.5.0 Windows launcher preview is not advertised as a gameplay client because its Play and Join paths are disabled.

## Community portal staging

In community-config.js leave apiOrigin empty until the operator confirms TLS, public ingress and CORS from the exact Pages origin. Set it to a verified HTTPS origin without a trailing slash to read only GET /health and GET /v1/servers. Never put credentials in the config. This Pages client has no administration interface.

Keep accountsEnabled false for directory-only operation, even when the server reports open registration. Only the boolean true enables the account client after both service checks succeed. Registration additionally requires registrationOpen true from /health. Missing, malformed or failed responses disable the account form. Keep the server-side registration lock and proxy allowlist independent of these UI controls.

Before publishing, test offline, read-only, closed registration and enabled accounts using a fixture. Verify that directory reads omit credentials, offline rows have no population, and the disabled form sends no POST even on explicit submission or a language change.
