# LibertyLink 1.0: readiness and next gates

Audit base: `0fcc985dc024c4e86a95cefb1eacbb77a9888a10` (`integration/1.0`). Public release RC5.1 remains a development build. Main and integration have separate website history; never merge the entire development branch solely to publish the website.

| Area | Observed in the source | Remaining release/hosting gates |
| --- | --- | --- |
| Game connection | Windows Forms and SwiftUI launch paths; native LLN3 discovery and bounded relay. Existing save-protection and compatibility gates. | Actual Windows-to-Mac sessions, reconnects, native startup/draw fault validation, correct guest save isolation, no public exposure. |
| Launcher | Native dashboards and additive Tauri prototype. The Tauri prototype is not a safe replacement for the verified native launch paths. | This branch switches both native clients to a server-first two-column view with explicit selection/Join. Both launchers now have opt-in HTTPS account, directory and saved mode controls. Native render/button tests on both target platforms remain. |
| In-game UI | F10 multiplayer, F3 minigames, F4 trainer, host permissions, chat and invitations in native sources. | Review all pages directly in GTA IV on both platforms. Full trainer parity, configurable controls/scrolling, working roster, real public server browsing. |
| World / story | Host story observation, objective actors, mission hits, seats and lifecycle code; guarded environment experiments. | Real mission completion and progression in shared game, physics, traffic, NPCs, vehicle ownership, health/damage, desync and safe shutdown. |
| Online modes | Racing, time trials, cops/robbers, VIP convoy, taxi and local zombie preview; additional feature branches. | Apartments/garages, cargo and other jobs, heists, shared zombie gameplay, voice and full server-authoritative gameplay. Verify every mode rather than counting prototype code. |
| Community | This branch adds a standalone account/settings API with SQLite, login sessions, rate limits and an honest directory. | TLS/VPS deployment, account recovery and abuse review, live endpoint in both launchers, authenticated public gameplay protocol with replay protection, capacity and state validation; public listing must never advertise an unverified game endpoint. |
| Website | Site-only PR #10 deployed from main; PR #11 adds the cinematic redesign and community portal. | New cinematic responsive site, account API connection after hosting and genuine offline/online state. Keep instructions truthful. |
| Release | CI on self-hosted Windows and Apple Silicon macOS; internal artifacts only. | Both platform builds, fixture and actual gameplay evidence, proper packaging and license provenance; final 1.0 only after acceptance. |

## Community server architecture

The existing Go UDP relay deliberately rejects public bind addresses and is **not authenticated**. Do not remove its local-IP check or forward UDP 27890/27891 to the internet. Keep the existing transport and native save gates for LAN. Host the new HTTPS control plane separately; it can provide accounts, server settings and the official directory while gameplay remains offline. The test-only authenticated position exchange in community-server/room.mjs is isolated from LLN3. Public gameplay still needs short-lived scoped join credentials, authenticated packets, replay and rate controls, server-side authority, disconnect/reconnect, expiration and load tests. Only then can the official row become joinable. Do not link the public account password to GTA/Steam/Rockstar credentials or request game credentials.

## Proposed design and acceptance

A consistent dark charcoal/amber identity with original wordmark, server-first two-column view (session rows/status/ping left, quick connect/account/news right), explicit join action, accessible navigation, reduced motion and responsive layout. Native dashboard must call existing safe launcher actions; public account and server APIs are separate until actual transport acceptance. The reference serves as layout inspiration, not copied assets. Shared in-game menu keeps keyboard routing and uses layered graphite surfaces, clear selection and counts. All controls must show unavailable states rather than fabricated data.

The full release gates are in `FINAL-ACCEPTANCE-CHECKLIST.md` and `FINAL-RELEASE-POLICY.md`.
