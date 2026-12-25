# LLC1 LAN text chat (server)
Muse contributed the original LLC1 wire specification and relay implementation. LibertyLink integrates the audited relay into the **existing LLN3 UDP socket** on 27890. No second listener or alternate chat identity is used.

## Capability and lifetime
Only a fresh registered LLN3 gameplay peer (same uint64 ID and exact UDP IP/port) may announce LLC1. Server-side native pose registration initially marks all peers as legacy; an LLC1 Register enables capability for that exact peer, and the ACK confirms it. Unknown or mismatched identities receive nothing. Chat/registration/ping cannot refresh gameplay TTL. Accepted LLN3 pose updates maintain the existing 3-second lifetime, and expiry drops buffered/queued messages and chat capability. Leave clears chat capability and ordering only, not the player or story session. Repeated Register does not reset sequence or token bucket. A fresh registration after gameplay expiry starts a fresh chat session.

## Wire layout (big-endian)
24-byte header: magic LLC1 (0–3), version 1 (4), type (5), flags (6), reserved zero (7), sender ID u64 (8–15), sequence u32 (16–19), payload length u16 (20–21), reserved zero (22–23). The exact payload follows. 
- Register (1): flags 3 initially, seq 0, empty; from the existing gameplay socket after first accepted LLN3 pose. Retry every 500 ms until ACK. 
- RegisterAck (2): flags 1, same player ID, seq 0, one status byte 0.
- Chat (3): flags 1, nonzero sequence starting at 1 (skip 0 on wrap), UTF-8 1–256 bytes; relay (4) retains sender ID/sequence/payload unchanged. Sender receives no echo.
- Ping (5), Pong (6), Leave (7): flags 1, seq 0, empty. Ping is optional and cannot maintain gameplay lifetime. Leave is chat-only.
- All unsupported types, malformed, unauthorized, stale or oversized frames are discarded.
- Server validates control characters and bidi marks, limits burst 5 / refill 2 per second per sender, orders/deduplicates within window 32 and skips gaps after 500 ms. Queue <=128, message expiry 2 sec. First datagram after fresh capability negotiation may establish an out-of-window sequence baseline for a still-running client recovering after server restart; subsequent traffic follows normal dedup/order. UDP loss is possible, no retransmission guarantee. Renderers must safely display text, including GTA formatting escapes; don't interpret chat as commands.
- No chat text logs/files/diagnostics or external traffic, no history for late joins. Chat is unencrypted and intended for trusted LAN only; never port-forward it.

## Integration test
`cd dedicated-server; go test -v ./...` includes original contributed synthetic tests and a live loopback test exercising the actual nativeServe shared socket with two capability peers, a legacy peer and a foreign endpoint, expiry and session replacement. The standalone relay API remains for the original synthetic tests only; production never invokes it. 

## Social extension (LLC1 packet types 8–13)
Muse's original wire definitions are documented in dedicated-server/lan_social.go. Clients use a separate nonzero social sequence (64-entry replay window). Invitations are user-visible pending/accept/decline/expire/cancel events only; they grant **no** party membership, race control, mission rights, or host authority. One pending invite per pair, 5–120-second lifetime, default invite bucket 3 then 1 per 10 s; max 128 active/recent invite records and 64 outcome events. Peer departure/capability loss cancels pending invites. Session counters are created by the server, not submitted by clients: chat messages accepted/queued, invites created/received/resolved, elapsed time. Only currently chat-capable peers may query/appear in stats; nothing is persisted or logged. Stats are server-observed, not proof of actual display or game achievements.

