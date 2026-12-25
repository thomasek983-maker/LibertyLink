# LibertyLink website

A dependency-free, responsive static website for the LibertyLink repository.

## Preview locally

From the repository root, run:

    cd website
    py -m http.server 8080

Open http://localhost:8080.

You can also use any static file server. No npm install or build step is required.

## Deploy

Publish the contents of this folder as the static site root. For Netlify, set the publish directory to website and leave the build command empty. For another static host, use website/ as the document root.

## Pages

- index.html — project overview, feature status, and FAQ.
- getting-started.html — client download and first-session guide.
- server-guide.html — Windows LAN relay hosting tutorial.
- styles.css, app.js — shared responsive styling, language switch, mobile navigation, and copy buttons.
- assets/liberty-city.svg — original vector skyline artwork.

## Accuracy notes

The site intentionally describes the current relay as trusted-LAN only, unauthenticated, and limited to four peers. It warns against public internet exposure and router port forwarding. The server commands and UDP ports are based on dedicated-server/main.go in integration/1.0.

Update the pinned release links and capability/limitation copy when a new gameplay release is accepted. The 0.5.0 Windows launcher preview is not advertised as a gameplay client because its Play and Join paths are disabled.
