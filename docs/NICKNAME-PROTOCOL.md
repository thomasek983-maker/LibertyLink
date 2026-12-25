# LLP1 optional nickname transport

A development-only extension to the existing LLN3 trusted-LAN protocol. The client sends a fixed 41-byte LLP1NAMU packet once per second after a valid pose acknowledgment; the relay accepts updates only for a registered source endpoint and matching peer ID. It replies to that requesting client with LLP1NAMD records of fresh active named peers. No name packet refreshes peer lifetime. Legacy LLN3 clients/servers ignore unknown packet types and retain the peer-ID fallback.

Packet: 8-byte magic, 8-byte big-endian peer ID, 1-byte length, 24-byte zero-padded ASCII nickname. Allowed: A-Z, a-z, digits, underscore, hyphen, interior spaces. Empty name uses the fallback. No personal account or system username is inferred. Invalid bytes, control/format codes, forged peer ID, expired endpoint and excessive updates are rejected. Names are in-memory session data, not saved or logged by the relay. The LAN relay is not authenticated against malicious LAN attackers.

Native clients read LLMP_NICKNAME initially, and expose set_nickname() and peer_nickname(id) for launcher and HUD integration. The launcher UI/persistence, overhead rendering and real in-game validation are not yet implemented by this protocol milestone. There is deliberately no duplication of the separate HUD/trainer branch. The client ignores unknown peer nicknames and falls back on a later periodic roster update.

Tests cover encoding, validation, name padding, source endpoint authority, rate limiting and expiry. Build and live cross-platform session tests remain required.

## Launcher integration
The optional nickname is entered in each desktop launcher and persisted locally. Mac passes `LLMP_NICKNAME` in the game environment. Windows writes a validated second line to the existing native config (safe even when Steam is already open); old first-line configuration format is unchanged. Current F10 player roster shows the nickname with ID fallback. Real avatar nameplate and coordinate radar label still require the Tomáš HUD integration. Verify valid/empty/invalid names, restart persistence, joining with an old server (ID fallback), and two-way updates. No account name is automatically exposed.
