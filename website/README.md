# LibertyLink website

A dependency-free, responsive static website for the LibertyLink repository.

## GitHub Pages

The intended public site URL is:

    https://thomasek983-maker.github.io/LibertyLink/

The workflow at .github/workflows/deploy-website.yml publishes the contents of this folder automatically when website/** changes on integration/1.0 or main.

### One-time repository setup

1. Open the repository's **Settings → Pages**.
2. Under **Build and deployment → Source**, select **GitHub Actions**.
3. Save the setting if GitHub presents a Save button.
4. Merge the website and workflow PR into integration/1.0; the first deployment starts automatically.
5. Open the workflow run under **Actions → Deploy LibertyLink website**. The environment summary contains the live URL after a successful deployment.

The repository is currently private. GitHub Pages can publish from a private repository only when the owning account/organization plan supports Pages for private repositories (GitHub Pro, Team, or Enterprise). The published Pages website is public even though the source repository stays private. This project does not change repository visibility.

If the account uses GitHub Free and the repository must remain private, Pages cannot publish from this repository on that plan. Do not make the entire project public just to enable Pages; use a separate public website repository or an eligible plan instead.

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
