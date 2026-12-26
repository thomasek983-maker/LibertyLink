# LibertyLink

**Website:** [libertylink project website](https://thomasek983-maker.github.io/LibertyLink/) · [live development status](https://mrtnvltrs.github.io/libertylink.html)

**Development version 0.4.0 · native protocol LLN3**

LibertyLink is an experimental LAN crossplay integration for a locally built Apple Silicon Liberty Pro Max client and a Windows Steam GTA IV installation.

The launcher now gates PLAY on supported game/mod versions and separate nonce-based UDP request/response tests for the game port (27890) and discovery port (27891). Once the story world has a stable player, the adapter attempts to join automatically. F10 still opens the multiplayer menu; the Mac's existing Liberty Pro Max trainer remains available with F4. Mac users can optionally enable anonymized diagnostic issue uploads to the private repository; this is off by default and requires an authenticated GitHub CLI session.

The current relay is a small trusted-LAN player-pose/vehicle-seat prototype. It is **not** a synchronized GTA IV world server and does **not** provide a working story campaign co-op. See [integration status](docs/INTEGRATION-STATUS.md) for verified scope and known limitations.

Do not expose the relay to the public internet. No real macOS-to-Windows gameplay test is claimed by this source change.
