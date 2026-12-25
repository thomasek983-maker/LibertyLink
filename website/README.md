# LibertyLink website

A dependency-free, responsive static website for the LibertyLink repository.

## GitHub Pages

Public website:

    https://thomasek983-maker.github.io/LibertyLink/

The GitHub Pages job in .github/workflows/ci.yml publishes this folder when website/** changes on integration/1.0 or main. Website-only pushes run a lightweight change-detection job and the Pages deployment; native Windows/macOS build jobs are skipped. The deployment uses the repository's self-hosted Apple Silicon runner, so it does not consume GitHub-hosted runner minutes.

### One-time repository setup

1. Open the repository's **Settings → Pages**.
2. Under **Build and deployment → Source**, select **GitHub Actions**.
3. Save the setting if GitHub presents a Save button.
4. Push website changes to integration/1.0 or main; the Pages job starts automatically inside **LibertyLink CI**.
5. Open **Actions → LibertyLink CI**. The successful Pages job and github-pages environment summary show the live URL.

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
