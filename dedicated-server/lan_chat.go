// SPDX-License-Identifier: GPL-3.0-only
// lan_chat.go — LibertyLink LAN chat (protocol LLC1), server side.
//
// This file is intentionally "package main" with every identifier prefixed
// (Chat* / llc1*) so it can be dropped next to dedicated-server/main.go
// without import or go.mod changes; main.go then only constructs a
// ChatRelay and registers players (see README.md). It defines no main()
// of its own, so it builds as part of the server, and standalone it is
// verified with "go vet" / "go test". If the server later moves to
// subpackages, changing the package line to "package lanchat" is enough:
// the public API already uses exported names.
//
// LLC1 is a small, independent UDP protocol for text chat between the
// (at most 4) players of one LAN session. It deliberately does not reuse
// the game-state protocol's ordering: chat has its own per-sender
// sequence numbers, deduplication and a bounded reorder window, so a
// lost or reordered game packet can never stall or duplicate chat.
//
// Packet format (all integers big-endian, header is 24 bytes):
//
//	offset  size  field
//	0       4     magic "LLC1"
//	4       1     protocol version, currently 1
//	5       1     packet type (see llc1Type* constants)
//	6       1     flags (bit 0: sender supports LLC1; bit 1: reset
//	              sequence, Register only; other bits must be 0)
//	7       1     reserved, must be 0
//	8       8     player id (uint64, never 0); in a relayed chat packet
//	              this is the original sender's id
//	16      4     sequence number (uint32); chat packets only, per
//	              sender, starting at 1, skipping 0 after wrap;
//	              0 in all other packet types
//	20      2     payload length (uint16), must equal the number of
//	              bytes following the header
//	22      2     reserved, must be 0
//	24      n     payload: UTF-8 chat text for Chat/ChatRelay (no NUL
//	              terminator), one status byte for RegisterAck, empty
//	              for Register/Ping/Pong/Leave
//
// Trust model: a player id is bound to the UDP endpoint (IP + port) it
// registered from. Chat, Ping and Leave are accepted only from that
// exact endpoint; anything else is silently dropped. Registration is
// best driven by main.go (RegisterPlayer) after the main protocol has
// validated the session, with DisableSelfRegistration set — a bare
// LLC1 Register packet proves nothing about who owns an id, it only
// binds the id to an endpoint on a trusted LAN. Either way, an id that
// is already bound cannot be taken over from a different endpoint
// until its registration expires.
//
// Privacy: chat text is never logged, stored or exposed through stats;
// ChatStats carries counters only. The relay sends only to registered
// endpoints, never broadcasts, and makes no external connections. Bind
// it to a LAN interface address and do not port-forward it.
package main

import (
	"encoding/binary"
	"errors"
	"net"
	"sync"
	"time"
	"unicode/utf8"
)

// Protocol constants. ChatMaxPlayers and ChatMaxMessageBytes are hard
// caps from the LLC1 specification; configuration can only lower them.
const (
	ChatDefaultPort     = 27890
	ChatMaxPlayers      = 4
	ChatMaxMessageBytes = 256
	ChatHeaderSize      = 24
	ChatProtocolVersion = 1
)

// Packet types (header offset 5). Values 8–13 are social extension types; 14+ are reserved for future
// LLC1 extensions (party invites, player stats) and must not be reused
// for anything else.
const (
	llc1TypeRegister    = 1 // client -> server, flags carry capability
	llc1TypeRegisterAck = 2 // server -> client, payload = 1 status byte
	llc1TypeChat        = 3 // client -> server, payload = UTF-8 text
	llc1TypeChatRelay   = 4 // server -> other LLC1 clients, same payload
	llc1TypePing        = 5 // client -> server, keepalive
	llc1TypePong        = 6 // server -> client, throttled ping reply
	llc1TypeLeave       = 7 // client -> server, unregister now
)

// Header flags (offset 6).
const (
	// llc1FlagSupportsLLC1 is set by a client in Register to declare
	// that it understands LLC1. Players registered without it (legacy
	// clients, registered by main.go with supportsLLC1=false) occupy a
	// slot but never receive chat and cannot send it.
	llc1FlagSupportsLLC1 = 1 << 0
	// llc1FlagResetSequence is set in Register when the client starts
	// a fresh chat session (sequence numbers restart at 1), e.g. after
	// a reconnect from the same endpoint.
	llc1FlagResetSequence = 1 << 1
)

// RegisterAck status bytes.
const (
	ChatRegisterOK            = 0
	ChatRegisterFull          = 1 // all 4 slots taken
	ChatRegisterIDInUse       = 2 // id bound to a different endpoint
	ChatRegisterInvalidID     = 3 // id 0 or malformed registration
	ChatRegisterLegacy        = 4 // registered, but without LLC1 support
	chatRegisterAckPayloadLen = 1
)

// Errors returned by the programmatic registration API. Packet-driven
// registration reports the same conditions via RegisterAck status bytes.
var (
	ErrChatFull        = errors.New("lanchat: all player slots are taken")
	ErrChatIDInUse     = errors.New("lanchat: player id is bound to a different endpoint")
	ErrChatInvalidID   = errors.New("lanchat: player id must not be 0")
	ErrChatInvalidAddr = errors.New("lanchat: player endpoint must not be nil")
)

// ChatConfig tunes a ChatRelay. The zero value is valid and yields the
// LLC1 defaults; DefaultChatConfig returns them explicitly. Values
// above the protocol caps (players, message size) are clamped down.
type ChatConfig struct {
	// Addr is the UDP listen address for ListenAndServe. Default
	// ":27890". Prefer a LAN interface address such as
	// "192.168.1.10:27890" so chat is not exposed on other networks.
	Addr string
	// MaxPlayers caps registered players. Default and maximum 4.
	MaxPlayers int
	// PlayerTTL expires a registration after this much silence from
	// the player's endpoint. Default 3s. Clients should Ping every
	// second; in embedded mode main.go may instead call TouchPlayer
	// on verified main-protocol traffic.
	PlayerTTL time.Duration
	// MaxMessageBytes caps chat text size in bytes (not runes).
	// Default and maximum 256.
	MaxMessageBytes int
	// RateBurst and RatePerSecond form the per-player token bucket
	// for accepted chat messages. Defaults: burst 5, refill 2/s.
	RateBurst     int
	RatePerSecond float64
	// ReorderWindow is how far ahead of the next expected sequence
	// number a message may be and still be buffered for reordering.
	// Default 32. Messages further ahead are dropped.
	ReorderWindow int
	// ReorderTimeout bounds how long delivery waits for a missing
	// sequence number before skipping the gap. Default 500ms.
	ReorderTimeout time.Duration
	// QueueSize bounds the outbound queue (relayed chat, acks, pongs).
	// When full, the oldest queued packet is dropped. Default 128.
	QueueSize int
	// MessageExpiry drops queued outbound packets older than this.
	// Default 2s.
	MessageExpiry time.Duration
	// DisableSelfRegistration rejects LLC1 Register packets; players
	// can then only be registered by main.go via RegisterPlayer.
	// Recommended when the main protocol already authenticates
	// sessions. Default false (self-registration allowed).
	DisableSelfRegistration bool
	// AllowKnownCapability enables LLC1 only for a pre-registered gameplay peer.
	// With DisableSelfRegistration this never creates a player or extends its TTL.
	AllowKnownCapability bool
	// InviteTTL is the default party-invite lifetime when the client
	// does not request one. Default 60s.
	InviteTTL time.Duration
	// InviteMaxTTL caps a client-requested invite lifetime (and is
	// raised to InviteTTL if set lower). Default 120s.
	InviteMaxTTL time.Duration
	// InviteRateBurst / InviteRatePerSecond form the per-player
	// token bucket for creating invites. Defaults: burst 3, refill
	// one invite per 10s.
	InviteRateBurst     int
	InviteRatePerSecond float64
	// StatsQueryBurst / StatsQueryPerSecond form the per-player
	// token bucket for session-stats queries. Defaults: burst 2,
	// refill one query per 2s.
	StatsQueryBurst     int
	StatsQueryPerSecond float64
	// SocialEventQueueSize bounds queued invite events waiting for
	// DrainSocialEvents. When full, the oldest event is dropped.
	// Default 64.
	SocialEventQueueSize int
	// InviteTombstoneTTL is how long a resolved invite is remembered
	// so retries and late responses get a definitive answer instead
	// of creating a duplicate. Default 2m.
	InviteTombstoneTTL time.Duration
	// Now supplies the clock; nil means time.Now. Tests inject a
	// fake clock through this field.
	Now func() time.Time
}

// DefaultChatConfig returns the LLC1 default configuration.
func DefaultChatConfig() ChatConfig { return ChatConfig{}.normalized() }

func (c ChatConfig) normalized() ChatConfig {
	if c.Addr == "" {
		c.Addr = ":27890"
	}
	if c.MaxPlayers <= 0 || c.MaxPlayers > ChatMaxPlayers {
		c.MaxPlayers = ChatMaxPlayers
	}
	if c.PlayerTTL <= 0 {
		c.PlayerTTL = 3 * time.Second
	}
	if c.MaxMessageBytes <= 0 || c.MaxMessageBytes > ChatMaxMessageBytes {
		c.MaxMessageBytes = ChatMaxMessageBytes
	}
	if c.RateBurst <= 0 {
		c.RateBurst = 5
	}
	if c.RatePerSecond <= 0 {
		c.RatePerSecond = 2
	}
	if c.ReorderWindow <= 0 || c.ReorderWindow > 32 {
		c.ReorderWindow = 32
	}
	if c.ReorderTimeout <= 0 {
		c.ReorderTimeout = 500 * time.Millisecond
	}
	if c.QueueSize <= 0 || c.QueueSize > 128 {
		c.QueueSize = 128
	}
	if c.MessageExpiry <= 0 {
		c.MessageExpiry = 2 * time.Second
	}
	if c.InviteTTL <= 0 {
		c.InviteTTL = 60 * time.Second
	}
	if c.InviteMaxTTL <= 0 {
		c.InviteMaxTTL = 120 * time.Second
	}
	if c.InviteMaxTTL < c.InviteTTL {
		c.InviteMaxTTL = c.InviteTTL
	}
	if c.InviteRateBurst <= 0 {
		c.InviteRateBurst = 3
	}
	if c.InviteRatePerSecond <= 0 {
		c.InviteRatePerSecond = 0.1
	}
	if c.StatsQueryBurst <= 0 {
		c.StatsQueryBurst = 2
	}
	if c.StatsQueryPerSecond <= 0 {
		c.StatsQueryPerSecond = 0.5
	}
	if c.SocialEventQueueSize <= 0 || c.SocialEventQueueSize > 64 {
		c.SocialEventQueueSize = 64
	}
	if c.InviteTombstoneTTL <= 0 {
		c.InviteTombstoneTTL = 2 * time.Minute
	}
	if c.Now == nil {
		c.Now = time.Now
	}
	return c
}

// ChatTransport is where outbound packets go when the relay flushes its
// queue itself. *net.UDPConn satisfies it. WriteToUDP is called with
// the relay lock held, so it must not block for long or call back into
// the relay. If no transport is set, main.go drains the queue with
// DrainOutbound and sends the packets itself.
type ChatTransport interface {
	WriteToUDP(b []byte, addr *net.UDPAddr) (int, error)
}

// ChatOutbound is one queued packet returned by DrainOutbound.
type ChatOutbound struct {
	To     *net.UDPAddr
	Packet []byte
}

// ChatStats holds counters only — never chat text, ids or endpoints —
// so it is safe to expose in diagnostics.
type ChatStats struct {
	Registered        uint64 // successful registrations (new players)
	RegisterRejected  uint64 // full / id-in-use / self-registration off
	ExpiredPlayers    uint64 // registrations removed by TTL
	LeftPlayers       uint64 // registrations removed by Leave/Unregister
	Malformed         uint64 // bad magic/version/length/reserved/type
	SpoofRejected     uint64 // known id from a foreign endpoint
	UnregisteredDrop  uint64 // chat/ping/leave for an unknown id
	LegacyDrop        uint64 // chat/ping/leave from a non-LLC1 player
	InvalidMessage    uint64 // bad UTF-8, control chars, empty, too long
	RateLimited       uint64 // dropped by the token bucket
	Duplicates        uint64 // sequence already delivered/buffered/skipped
	TooFarAhead       uint64 // sequence beyond the reorder window
	GapsSkipped       uint64 // missing sequences skipped after timeout
	DeliveredMessages uint64 // chat messages accepted and relayed
	RelayedCopies     uint64 // per-recipient copies queued
	QueueDropped      uint64 // outbound dropped: queue full or expired
}

type llc1Buffered struct {
	text string
	at   time.Time
}

type llc1Queued struct {
	to      *net.UDPAddr
	packet  []byte
	expires time.Time
}

type llc1Player struct {
	id       uint64
	addr     *net.UDPAddr // verified endpoint, normalized copy
	supports bool         // LLC1 capability flag
	lastSeen time.Time

	expectedSeq uint32 // next sequence to deliver, starts at 1
	sequenceStarted bool // first chat accepted for this capability lifetime
	buffered    map[uint32]llc1Buffered
	skipped     map[uint32]bool // invalid/rate-limited seqs to step over

	tokens     float64
	lastRefill time.Time
	lastPong   time.Time
	lastRegisterAck time.Time
	joinedAt time.Time
	inviteBucket, statsBucket, socialControlBucket llc1Bucket
	socialSeqInit bool
	socialHighest uint32
	socialSeen uint64
	counters llc1PlayerCounters
}

// llc1Bucket is a token bucket for per-player rate limits.
type llc1Bucket struct {
	tokens     float64
	lastRefill time.Time
}

func llc1FullBucket(burst int, now time.Time) llc1Bucket {
	return llc1Bucket{tokens: float64(burst), lastRefill: now}
}

// take refills and spends one token.
func (b *llc1Bucket) take(now time.Time, burst int, perSecond float64) bool {
	if elapsed := now.Sub(b.lastRefill).Seconds(); elapsed > 0 {
		b.tokens += elapsed * perSecond
		if max := float64(burst); b.tokens > max {
			b.tokens = max
		}
		b.lastRefill = now
	}
	if b.tokens >= 1 {
		b.tokens--
		return true
	}
	return false
}

// ChatRelay is the LLC1 server. All methods are safe for concurrent
// use. The zero value is not usable; construct with NewChatRelay.
type ChatRelay struct {
	cfg ChatConfig

	mu        sync.Mutex
	players   map[uint64]*llc1Player
	queue     []llc1Queued
	transport ChatTransport
	conn      *net.UDPConn
	closed    bool
	stats     ChatStats
	invites map[llc1InviteKey]*llc1Invite
	socialEvents []SocialEvent
	socialStats SocialStats
}

// NewChatRelay creates a relay with cfg (zero fields take defaults).
func NewChatRelay(cfg ChatConfig) *ChatRelay {
	return &ChatRelay{
		cfg:     cfg.normalized(),
		players: make(map[uint64]*llc1Player),
		invites:make(map[llc1InviteKey]*llc1Invite),
	}
}

// SetTransport makes the relay flush its outbound queue through t
// after every packet and Tick. Pass nil to go back to DrainOutbound.
func (r *ChatRelay) SetTransport(t ChatTransport) {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.transport = t
	r.flushLocked(r.cfg.Now())
}

// --- Registration API for main.go (embedded mode) ---

// RegisterPlayer binds id to addr with the given LLC1 capability. It
// is the recommended registration path: main.go calls it once the main
// protocol has validated the player's session, passing the endpoint it
// verified there. Re-registering the same id from the same endpoint
// only refreshes activity and capability; a different endpoint is
// rejected with ErrChatIDInUse until the old registration expires or
// is unregistered. Legacy players (supportsLLC1=false) occupy a slot
// but never send or receive chat.
func (r *ChatRelay) RegisterPlayer(id uint64, addr *net.UDPAddr, supportsLLC1 bool) error {
	if id == 0 {
		return ErrChatInvalidID
	}
	if addr == nil {
		return ErrChatInvalidAddr
	}
	r.mu.Lock()
	defer r.mu.Unlock()
	now := r.cfg.Now()
	r.expirePlayersLocked(now)
	if p, ok := r.players[id]; ok {
		if !llc1EndpointEqual(p.addr, addr) {
			r.stats.RegisterRejected++
			return ErrChatIDInUse
		}
		p.supports = supportsLLC1
		p.lastSeen = now
		return nil
	}
	if len(r.players) >= r.cfg.MaxPlayers {
		r.stats.RegisterRejected++
		return ErrChatFull
	}
	r.addPlayerLocked(id, addr, supportsLLC1, now)
	return nil
}

// UnregisterPlayer removes a player immediately (main.go calls this
// when the main-protocol session ends). Unknown ids are ignored.
func (r *ChatRelay) UnregisterPlayer(id uint64) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if _, ok := r.players[id]; ok {
		r.removePlayerLocked(id)
		r.stats.LeftPlayers++
	}
}

// TouchPlayer refreshes a player's TTL. In embedded mode main.go can
// call it on any verified main-protocol packet from that player
// instead of requiring LLC1 Pings. Returns false for unknown ids.
func (r *ChatRelay) TouchPlayer(id uint64) bool {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.expirePlayersLocked(r.cfg.Now())
	p, ok := r.players[id]
	if !ok {
		return false
	}
	p.lastSeen = r.cfg.Now()
	return true
}

// ResetChatSequence restarts a player's chat ordering at sequence 1
// and discards buffered messages, e.g. when the client reconnects
// from the same endpoint with a fresh sequence counter. The rate
// bucket is preserved so reconnecting cannot reset the rate limit.
// removePlayerLocked also discards outbound messages involving the old session.
func (r *ChatRelay) removePlayerLocked(id uint64) {
	p := r.players[id]
	if p == nil { return }
	r.purgePlayerQueueLocked(p)
	r.cancelInvitesForLocked(id,r.cfg.Now())
	for key,inv:=range r.invites { if inv.from==id||inv.to==id {delete(r.invites,key)} }
	delete(r.players, id)
}

func (r *ChatRelay) purgePlayerQueueLocked(p *llc1Player) {
	kept := r.queue[:0]
	for _, q := range r.queue {
		h, valid := llc1Parse(q.packet)
		involves:=valid&&h.id==p.id
		if valid&&(h.typ==llc1TypeInviteRelay||h.typ==llc1TypeInviteAck)&&len(h.payload)==16 {involves=involves||binary.BigEndian.Uint64(h.payload[4:12])==p.id}
		if llc1EndpointEqual(q.to, p.addr) || involves {
			r.stats.QueueDropped++
			continue
		}
		kept = append(kept, q)
	}
	r.queue = kept
}

func (r *ChatRelay) ResetChatSequence(id uint64) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if p, ok := r.players[id]; ok {
		llc1ResetOrdering(p)
	}
}

// PlayerCount returns the number of currently registered players,
// expiring stale registrations first.
func (r *ChatRelay) PlayerCount() int {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.expirePlayersLocked(r.cfg.Now())
	return len(r.players)
}

// Stats returns a copy of the counters. It contains no chat content.
func (r *ChatRelay) Stats() ChatStats {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.stats
}

func (r *ChatRelay) addPlayerLocked(id uint64, addr *net.UDPAddr, supports bool, now time.Time) *llc1Player {
	p := &llc1Player{
		id:          id,
		addr:        llc1CloneAddr(addr),
		supports:    supports,
		lastSeen:    now,
		expectedSeq: 1,
		buffered:    make(map[uint32]llc1Buffered),
		skipped:     make(map[uint32]bool),
		tokens:      float64(r.cfg.RateBurst),
		lastRefill:  now,
		joinedAt:now,
		inviteBucket:llc1FullBucket(r.cfg.InviteRateBurst,now),
		statsBucket:llc1FullBucket(r.cfg.StatsQueryBurst,now),
		socialControlBucket:llc1FullBucket(12,now),
	}
	r.players[id] = p
	r.stats.Registered++
	return p
}

func llc1ResetOrdering(p *llc1Player) {
	p.expectedSeq = 1
	p.sequenceStarted = false
	p.buffered = make(map[uint32]llc1Buffered)
	p.skipped = make(map[uint32]bool)
}

// expirePlayersLocked removes players silent for longer than the TTL.
func (r *ChatRelay) expirePlayersLocked(now time.Time) {
	for id, p := range r.players {
		if now.Sub(p.lastSeen) > r.cfg.PlayerTTL {
			r.removePlayerLocked(id)
			r.stats.ExpiredPlayers++
		}
	}
}

// --- Packet handling ---

type llc1Header struct {
	typ     byte
	flags   byte
	id      uint64
	seq     uint32
	payload []byte
}

func llc1Parse(data []byte) (llc1Header, bool) {
	var h llc1Header
	if len(data) < ChatHeaderSize {
		return h, false
	}
	if string(data[0:4]) != "LLC1" || data[4] != ChatProtocolVersion {
		return h, false
	}
	if data[7] != 0 || data[22] != 0 || data[23] != 0 {
		return h, false // reserved bytes must be zero in version 1
	}
	payloadLen := int(binary.BigEndian.Uint16(data[20:22]))
	if payloadLen != len(data)-ChatHeaderSize {
		return h, false
	}
	h.typ = data[5]
	h.flags = data[6]
	h.id = binary.BigEndian.Uint64(data[8:16])
	h.seq = binary.BigEndian.Uint32(data[16:20])
	h.payload = data[ChatHeaderSize:]
	return h, true
}

func llc1Encode(typ, flags byte, id uint64, seq uint32, payload []byte) []byte {
	pkt := make([]byte, ChatHeaderSize+len(payload))
	copy(pkt[0:4], "LLC1")
	pkt[4] = ChatProtocolVersion
	pkt[5] = typ
	pkt[6] = flags
	binary.BigEndian.PutUint64(pkt[8:16], id)
	binary.BigEndian.PutUint32(pkt[16:20], seq)
	binary.BigEndian.PutUint16(pkt[20:22], uint16(len(payload)))
	copy(pkt[ChatHeaderSize:], payload)
	return pkt
}

// Client-side packet builders, exported for tests and for any Go
// tooling that needs to speak LLC1. The game clients implement the
// same layout in C++ (see README.md).

// ChatEncodeRegister builds a Register packet. supportsLLC1 declares
// the capability flag; resetSequence asks the server to restart chat
// ordering at 1 (fresh client session).
func ChatEncodeRegister(id uint64, supportsLLC1, resetSequence bool) []byte {
	var flags byte
	if supportsLLC1 {
		flags |= llc1FlagSupportsLLC1
	}
	if resetSequence {
		flags |= llc1FlagResetSequence
	}
	return llc1Encode(llc1TypeRegister, flags, id, 0, nil)
}

// ChatEncodeChat builds a Chat packet. seq starts at 1 per session
// and increments per message, skipping 0 after uint32 wrap.
func ChatEncodeChat(id uint64, seq uint32, text string) []byte {
	return llc1Encode(llc1TypeChat, llc1FlagSupportsLLC1, id, seq, []byte(text))
}

// ChatEncodePing builds a keepalive Ping packet.
func ChatEncodePing(id uint64) []byte {
	return llc1Encode(llc1TypePing, llc1FlagSupportsLLC1, id, 0, nil)
}

// ChatEncodeLeave builds a Leave packet.
func ChatEncodeLeave(id uint64) []byte {
	return llc1Encode(llc1TypeLeave, llc1FlagSupportsLLC1, id, 0, nil)
}

// HandlePacket processes one received UDP datagram from src. It never
// retains data. Invalid, spoofed or legacy traffic is dropped
// silently (counters only) — the relay never replies to chat, so it
// cannot be used to amplify or probe. Callers that own the socket
// (embedded mode) pass every datagram whose first four bytes are
// "LLC1" here; ListenAndServe does it for its own socket.
func (r *ChatRelay) HandlePacket(data []byte, src *net.UDPAddr) {
	if src == nil || len(data) == 0 {
		return
	}
	r.mu.Lock()
	defer r.mu.Unlock()
	now := r.cfg.Now()
	r.expirePlayersLocked(now)
	r.expireInvitesLocked(now)
	hdr, ok := llc1Parse(data)
	if !ok {
		r.stats.Malformed++
		return
	}
	if hdr.typ != llc1TypeRegister && hdr.flags != llc1FlagSupportsLLC1 { r.stats.Malformed++; return }
	switch hdr.typ {
	case llc1TypeRegister:
		r.handleRegisterLocked(hdr, src, now)
	case llc1TypeChat:
		r.handleChatLocked(hdr, src, now)
	case llc1TypePing:
		r.handlePingLocked(hdr, src, now)
	case llc1TypeLeave:
		r.handleLeaveLocked(hdr, src, now)
	case llc1TypeInvite:
		r.handleInviteLocked(hdr,src,now)
	case llc1TypeInviteRespond:
		r.handleInviteRespondLocked(hdr,src,now)
	case llc1TypeStatsQuery:
		r.handleStatsQueryLocked(hdr,src,now)
	default:
		// Includes server-to-client types (Ack/Relay/Pong) arriving
		// from a client, and reserved future types.
		r.stats.Malformed++
	}
	r.flushLocked(now)
}

func (r *ChatRelay) handleRegisterLocked(hdr llc1Header, src *net.UDPAddr, now time.Time) {
	ack := func(status byte, supports bool) {
		var flags byte
		if supports {
			flags |= llc1FlagSupportsLLC1
		}
		r.enqueueLocked(src, llc1Encode(llc1TypeRegisterAck, flags, hdr.id, 0, []byte{status}), now)
	}
	if r.cfg.DisableSelfRegistration {
		p := r.players[hdr.id]
		if !r.cfg.AllowKnownCapability || p == nil || !llc1EndpointEqual(p.addr, src) {
			r.stats.RegisterRejected++
			return
		}
		if hdr.seq != 0 || len(hdr.payload) != 0 || hdr.flags & ^byte(llc1FlagSupportsLLC1|llc1FlagResetSequence) != 0 || hdr.flags&llc1FlagSupportsLLC1 == 0 {
			r.stats.Malformed++
			return
		}
		// Idempotent capability handshake; reset only on first enable.
		// A replayed Register cannot reset ordering or rate bucket.
		if !p.supports { llc1ResetOrdering(p); p.supports = true }
		if p.lastRegisterAck.IsZero() || now.Sub(p.lastRegisterAck) >= 250*time.Millisecond {
			p.lastRegisterAck = now
			ack(ChatRegisterOK, true)
		}
		return
	}
	if hdr.id == 0 || hdr.seq != 0 || len(hdr.payload) != 0 {
		r.stats.Malformed++
		ack(ChatRegisterInvalidID, false)
		return
	}
	supports := hdr.flags&llc1FlagSupportsLLC1 != 0
	if p, ok := r.players[hdr.id]; ok {
		if !llc1EndpointEqual(p.addr, src) {
			// Id takeover attempt (or a stale binding): refuse and
			// leave the original registration untouched.
			r.stats.RegisterRejected++
			ack(ChatRegisterIDInUse, false)
			return
		}
		p.supports = supports
		p.lastSeen = now
		if hdr.flags&llc1FlagResetSequence != 0 {
			llc1ResetOrdering(p)
		}
		if supports {
			ack(ChatRegisterOK, true)
		} else {
			ack(ChatRegisterLegacy, false)
		}
		return
	}
	if len(r.players) >= r.cfg.MaxPlayers {
		r.stats.RegisterRejected++
		ack(ChatRegisterFull, false)
		return
	}
	r.addPlayerLocked(hdr.id, src, supports, now)
	if supports {
		ack(ChatRegisterOK, true)
	} else {
		ack(ChatRegisterLegacy, false)
	}
}

// verifiedPlayerLocked returns the player for hdr only if the packet
// came from its registered endpoint. It refreshes activity for
// verified senders and accounts drops in stats.
func (r *ChatRelay) verifiedPlayerLocked(hdr llc1Header, src *net.UDPAddr, now time.Time) *llc1Player {
	p, ok := r.players[hdr.id]
	if !ok {
		r.stats.UnregisteredDrop++
		return nil
	}
	if !llc1EndpointEqual(p.addr, src) {
		r.stats.SpoofRejected++
		return nil
	}
	if !r.cfg.DisableSelfRegistration { p.lastSeen = now }
	if !p.supports {
		r.stats.LegacyDrop++
		return nil
	}
	return p
}

func (r *ChatRelay) handleChatLocked(hdr llc1Header, src *net.UDPAddr, now time.Time) {
	p := r.verifiedPlayerLocked(hdr, src, now)
	if p == nil {
		return
	}
	if hdr.seq == 0 {
		r.stats.InvalidMessage++
		return
	}
	// Serial-number arithmetic so ordering survives uint32 wrap.
	diff := int32(hdr.seq - p.expectedSeq)
	// A relay restart can be transparent to a still-running gameplay client.
	// Only first message of a new verified capability may establish an
	// out-of-window baseline; after this, the usual bounded ordering applies.
	if r.cfg.DisableSelfRegistration && r.cfg.AllowKnownCapability && !p.sequenceStarted {
		if diff < 0 || diff >= int32(r.cfg.ReorderWindow) { p.expectedSeq=hdr.seq; diff=0 }
		p.sequenceStarted=true
	}
	switch {
	case diff < 0:
		r.stats.Duplicates++ // already delivered (or long past)
		return
	case diff >= int32(r.cfg.ReorderWindow):
		r.stats.TooFarAhead++
		return
	}
	if _, dup := p.buffered[hdr.seq]; dup || p.skipped[hdr.seq] {
		r.stats.Duplicates++
		return
	}
	// Invalid or rate-limited messages are marked skipped so one bad
	// or excess message cannot stall the sender's whole stream
	// behind a sequence gap.
	if !llc1ValidChatText(hdr.payload, r.cfg.MaxMessageBytes) {
		r.stats.InvalidMessage++
		p.skipped[hdr.seq] = true
		r.advanceLocked(p, now)
		return
	}
	if !p.takeToken(now, r.cfg) {
		r.stats.RateLimited++
		p.skipped[hdr.seq] = true
		r.advanceLocked(p, now)
		return
	}
	p.buffered[hdr.seq] = llc1Buffered{text: string(hdr.payload), at: now}
	r.advanceLocked(p, now)
}

// advanceLocked delivers every contiguous buffered message starting at
// expectedSeq, stepping over skipped sequence numbers.
func (r *ChatRelay) advanceLocked(p *llc1Player, now time.Time) {
	for {
		if p.expectedSeq == 0 {
			p.expectedSeq = 1 // sequence 0 is never used, also after wrap
			continue
		}
		if p.skipped[p.expectedSeq] {
			delete(p.skipped, p.expectedSeq)
			p.expectedSeq++
			continue
		}
		msg, ok := p.buffered[p.expectedSeq]
		if !ok {
			return
		}
		delete(p.buffered, p.expectedSeq)
		seq := p.expectedSeq
		p.expectedSeq++
		r.relayLocked(p, seq, msg.text, now)
	}
}

// relayLocked queues a copy for every other registered player that
// supports LLC1. The sender gets no echo (the client echoes locally)
// and legacy players get nothing.
func (r *ChatRelay) relayLocked(sender *llc1Player, seq uint32, text string, now time.Time) {
	pkt := llc1Encode(llc1TypeChatRelay, llc1FlagSupportsLLC1, sender.id, seq, []byte(text))
	r.stats.DeliveredMessages++
	sender.counters.chatSent++
	for _, p := range r.players {
		if p.id == sender.id || !p.supports {
			continue
		}
		r.enqueueLocked(p.addr, pkt, now)
		r.stats.RelayedCopies++
		p.counters.chatReceived++
	}
}

func (r *ChatRelay) handlePingLocked(hdr llc1Header, src *net.UDPAddr, now time.Time) {
	p := r.verifiedPlayerLocked(hdr, src, now)
	if p == nil {
		return
	}
	if hdr.seq != 0 || len(hdr.payload) != 0 {
		r.stats.Malformed++
		return
	}
	// Pongs are throttled so Ping cannot be used as a reflector.
	if now.Sub(p.lastPong) >= 250*time.Millisecond {
		p.lastPong = now
		r.enqueueLocked(p.addr, llc1Encode(llc1TypePong, llc1FlagSupportsLLC1, p.id, 0, nil), now)
	}
}

func (r *ChatRelay) handleLeaveLocked(hdr llc1Header, src *net.UDPAddr, now time.Time) {
	p := r.verifiedPlayerLocked(hdr, src, now)
	if p == nil {
		return
	}
	if hdr.seq != 0 || len(hdr.payload) != 0 {
		r.stats.Malformed++
		return
	}
	if r.cfg.DisableSelfRegistration && r.cfg.AllowKnownCapability {
		// Chat-only leave; gameplay remains authoritative. Keep rate bucket.
		p.supports = false
		llc1ResetOrdering(p)
		r.purgePlayerQueueLocked(p)
		r.cancelInvitesForLocked(p.id,now)
		p.lastRegisterAck = time.Time{}
	} else { r.removePlayerLocked(p.id) }
	r.stats.LeftPlayers++
}

// Tick performs periodic maintenance: TTL expiry, skipping sequence
// gaps that outlived the reorder timeout, outbound queue expiry and
// flushing. ListenAndServe calls it every 100ms; embedded mode should
// call it from the server loop at a similar cadence.
func (r *ChatRelay) Tick() {
	r.mu.Lock()
	defer r.mu.Unlock()
	now := r.cfg.Now()
	r.expirePlayersLocked(now)
	r.expireInvitesLocked(now)
	for _, p := range r.players {
		r.advanceLocked(p, now)
		if len(p.buffered) == 0 {
			continue
		}
		// Find the oldest buffered message and the smallest
		// outstanding sequence (serial comparison).
		var oldest time.Time
		var minSeq uint32
		minDiff := int32(0)
		first := true
		for seq, msg := range p.buffered {
			if first || msg.at.Before(oldest) {
				oldest = msg.at
			}
			if d := int32(seq - p.expectedSeq); first || d < minDiff {
				minDiff, minSeq = d, seq
			}
			first = false
		}
		if now.Sub(oldest) >= r.cfg.ReorderTimeout {
			for s := range p.skipped {
				if int32(s-minSeq) < 0 {
					delete(p.skipped, s)
				}
			}
			r.stats.GapsSkipped += uint64(minDiff)
			p.expectedSeq = minSeq
			r.advanceLocked(p, now)
		}
	}
	r.purgeQueueLocked(now)
	r.flushLocked(now)
}

// --- Outbound queue ---

func (r *ChatRelay) enqueueLocked(to *net.UDPAddr, packet []byte, now time.Time) {
	r.purgeQueueLocked(now)
	for len(r.queue) >= r.cfg.QueueSize {
		r.queue = r.queue[1:] // drop oldest, chat freshness wins
		r.stats.QueueDropped++
	}
	r.queue = append(r.queue, llc1Queued{
		to:      llc1CloneAddr(to),
		packet:  append([]byte(nil), packet...),
		expires: now.Add(r.cfg.MessageExpiry),
	})
}

func (r *ChatRelay) purgeQueueLocked(now time.Time) {
	kept := r.queue[:0]
	for _, q := range r.queue {
		if now.After(q.expires) {
			r.stats.QueueDropped++
			continue
		}
		kept = append(kept, q)
	}
	r.queue = kept
}

func (r *ChatRelay) flushLocked(now time.Time) {
	if r.transport == nil {
		return
	}
	r.purgeQueueLocked(now)
	kept := r.queue[:0]
	for _, q := range r.queue {
		if _, err := r.transport.WriteToUDP(q.packet, q.to); err != nil {
			kept = append(kept, q) // retry until MessageExpiry
		}
	}
	r.queue = kept
}

// DrainOutbound removes and returns up to max queued packets (max<=0
// means all), skipping expired ones. Embedded mode sends these from
// its own socket. When a transport is set the queue is flushed
// automatically and DrainOutbound normally returns nothing.
func (r *ChatRelay) DrainOutbound(max int) []ChatOutbound {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.purgeQueueLocked(r.cfg.Now())
	n := len(r.queue)
	if max > 0 && max < n {
		n = max
	}
	out := make([]ChatOutbound, 0, n)
	for _, q := range r.queue[:n] {
		out = append(out, ChatOutbound{To: q.to, Packet: q.packet})
	}
	r.queue = append([]llc1Queued(nil), r.queue[n:]...)
	return out
}

// --- UDP server ---

// ListenAndServe binds cfg.Addr (default :27890) and serves until
// Close is called, ticking maintenance every 100ms. It blocks; run it
// in its own goroutine from main.go.
func (r *ChatRelay) ListenAndServe() error {
	addr, err := net.ResolveUDPAddr("udp", r.cfg.Addr)
	if err != nil {
		return err
	}
	conn, err := net.ListenUDP("udp", addr)
	if err != nil {
		return err
	}
	return r.ServeConn(conn)
}

// ServeConn serves LLC1 on an already-bound UDP socket and takes
// ownership of it (Close closes it). Outbound packets are written to
// the same socket.
func (r *ChatRelay) ServeConn(conn *net.UDPConn) error {
	r.mu.Lock()
	r.conn = conn
	r.transport = conn
	closed := r.closed
	r.mu.Unlock()
	if closed {
		conn.Close()
		return nil
	}
	done := make(chan struct{})
	defer close(done)
	defer conn.Close()
	go func() {
		ticker := time.NewTicker(100 * time.Millisecond)
		defer ticker.Stop()
		for {
			select {
			case <-done:
				return
			case <-ticker.C:
				r.Tick()
			}
		}
	}()
	// Largest legal LLC1 packet is 24+256=280 bytes; anything bigger
	// is truncated here and then fails the payload-length check.
	buf := make([]byte, 512)
	for {
		n, src, err := conn.ReadFromUDP(buf)
		if err != nil {
			r.mu.Lock()
			closed := r.closed
			r.mu.Unlock()
			if closed {
				return nil
			}
			return err
		}
		pkt := append([]byte(nil), buf[:n]...)
		r.HandlePacket(pkt, src)
	}
}

// Close stops ListenAndServe/ServeConn. It is idempotent. Queued
// packets are discarded; registrations are kept for inspection but no
// further traffic is served.
func (r *ChatRelay) Close() error {
	r.mu.Lock()
	defer r.mu.Unlock()
	if r.closed {
		return nil
	}
	r.closed = true
	r.queue = nil
	if r.conn != nil {
		return r.conn.Close()
	}
	return nil
}

// --- Helpers ---

func llc1CloneAddr(addr *net.UDPAddr) *net.UDPAddr {
	if addr == nil {
		return nil
	}
	clone := *addr
	if ip4 := addr.IP.To4(); ip4 != nil {
		clone.IP = append(net.IP(nil), ip4...)
	} else {
		clone.IP = append(net.IP(nil), addr.IP...)
	}
	return &clone
}

func llc1EndpointEqual(a, b *net.UDPAddr) bool {
	if a == nil || b == nil {
		return false
	}
	return a.Port == b.Port && a.Zone == b.Zone && a.IP.Equal(b.IP)
}

// llc1ValidChatText enforces the LLC1 text rules: 1..maxBytes bytes,
// valid UTF-8, at least one non-space character, and no control or
// bidi-override characters. Tab and newline are rejected outright
// (not stripped), so the relayed text is always byte-identical to
// what the sender sent; clients must keep them out of the input box
// (Enter sends the message instead of inserting a newline).
func llc1ValidChatText(payload []byte, maxBytes int) bool {
	if len(payload) == 0 || len(payload) > maxBytes {
		return false
	}
	if !utf8.Valid(payload) {
		return false
	}
	hasNonSpace := false
	for _, r := range string(payload) {
		if r == ' ' {
			continue
		}
		hasNonSpace = true
		switch {
		case r < 0x20, r == 0x7f, r >= 0x80 && r <= 0x9f:
			return false // C0, DEL and C1 controls (incl. tab/newline)
		case r >= 0x202a && r <= 0x202e, r >= 0x2066 && r <= 0x2069:
			return false // bidi overrides/isolates (text spoofing)
		case r == 0xfeff, r == 0x200e, r == 0x200f:
			return false // BOM / directional marks
		}
	}
	return hasNonSpace
}

// takeToken refills and spends from the player's token bucket.
func (p *llc1Player) takeToken(now time.Time, cfg ChatConfig) bool {
	if elapsed := now.Sub(p.lastRefill).Seconds(); elapsed > 0 {
		p.tokens += elapsed * cfg.RatePerSecond
		if max := float64(cfg.RateBurst); p.tokens > max {
			p.tokens = max
		}
		p.lastRefill = now
	}
	if p.tokens >= 1 {
		p.tokens--
		return true
	}
	return false
}

