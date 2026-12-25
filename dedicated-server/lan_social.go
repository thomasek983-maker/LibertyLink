// SPDX-License-Identifier: GPL-3.0-only
// lan_social.go — LibertyLink party invites + session stats (LLC1
// types 8-13), server side. Same package and drop-in rules as
// lan_chat.go; it extends ChatRelay, so invites and stats share the
// chat registration, endpoint binding, TTL and outbound queue. There
// is no second registry to keep in sync.
//
// Design rules (same as chat):
//   - Only a registered player with LLC1 support, sending from its
//     verified endpoint, can invite, respond or query stats. Legacy
//     players receive nothing and cannot send; a legacy or absent
//     invite target is reported identically ("unavailable"), so LLC1
//     cannot be used to probe who is legacy.
//   - Client social packets (types 8/10/12) carry a per-sender social
//     sequence in the header seq field, independent of the chat
//     sequence, starting at 1 and skipping 0 after wrap. The server
//     deduplicates with a 64-wide sliding window; a retry after a
//     lost ack must use a fresh social sequence (the invite id /
//     stats nonce then deduplicates the operation itself).
//   - Invites are explicit and never add anyone to anything: an
//     accept only queues a SocialEvent for the main protocol, which
//     owns party membership, race control (host) and Time Trial
//     rules. LLC1 grants no host rights.
//   - Session stats are server-confirmed counters only. No packet
//     type lets a client submit counters; clients can only query.
//     Counters live in memory, reset when the registration ends, and
//     are never logged or persisted. No names or other personal
//     data travel in LLC1 — player ids and activity codes only.
//
// Packet payloads (big-endian, after the 24-byte header from
// lan_chat.go; header id is the sender for client packets, the
// addressed/subject player for server packets):
//
//	Type 8 Invite (client -> server), seq = social sequence, 16 B:
//	  0  4  invite id (uint32, never 0; client-chosen, unique per
//	        inviter while pending/recently resolved)
//	  4  8  target player id (uint64)
//	  12 1  activity (InviteActivity*)
//	  13 1  reserved, must be 0
//	  14 2  requested lifetime seconds (uint16; 0 = server default,
//	        clamped to [5, InviteMaxTTL])
//	Type 9 InviteRelay (server -> invitee), header id = inviter,
//	seq = invite id, 16 B:
//	  0  4  invite id
//	  4  8  invitee player id (the recipient)
//	  12 1  activity
//	  13 1  reserved, 0
//	  14 2  seconds until expiry (uint16, rounded up)
//	Type 10 InviteRespond (client -> server), seq = social
//	sequence, 16 B:
//	  0  4  invite id
//	  4  8  inviter player id
//	  12 1  decision: 1 = accept, 2 = decline
//	  13 3  reserved, must be 0
//	Type 11 InviteAck (server -> client), header id = recipient,
//	seq = invite id, 16 B:
//	  0  4  invite id
//	  4  8  other player id (target for the inviter, inviter for
//	        the invitee)
//	  12 1  status (InviteStatus*)
//	  13 1  activity (0 if unknown)
//	  14 2  seconds until expiry when pending, else 0
//	Type 12 StatsQuery (client -> server), seq = social sequence,
//	12 B:
//	  0  8  target player id (0 = the requester)
//	  8  4  nonce, echoed in the response header seq
//	Type 13 StatsResponse (server -> requester), header id =
//	subject player, seq = nonce, 36 B:
//	  0  1  status (StatsStatus*)
//	  1  3  reserved, 0
//	  4  4  session seconds (uint32, since (re)registration)
//	  8  4  chat messages sent (delivered)
//	  12 4  chat messages received (relayed copies queued)
//	  16 4  invites sent
//	  20 4  invites received
//	  24 4  invites accepted (as invitee)
//	  28 4  invites declined (as invitee)
//	  32 4  invites expired unanswered (as invitee)
package main

import (
	"encoding/binary"
	"net"
	"time"
)

// Social packet types (header offset 5). Values 14+ stay reserved.
const (
	llc1TypeInvite        = 8  // client -> server, invite a player
	llc1TypeInviteRelay   = 9  // server -> invitee
	llc1TypeInviteRespond = 10 // client -> server, accept/decline
	llc1TypeInviteAck     = 11 // server -> inviter/invitee, status
	llc1TypeStatsQuery    = 12 // client -> server
	llc1TypeStatsResponse = 13 // server -> requester
)

// InviteActivity says what the invitee is invited to. Accepting
// never joins anything by itself; the main protocol decides what an
// accepted invite means (party membership is an explicit join there,
// races are host-controlled, Time Trial has one host driver and
// everyone else spectates).
type InviteActivity byte

const (
	InviteActivityParty             InviteActivity = 1 // join the party/session
	InviteActivityRace              InviteActivity = 2 // join a host-run race
	InviteActivityTimeTrialSpectate InviteActivity = 3 // watch the host's Time Trial
)

func (a InviteActivity) valid() bool {
	return a == InviteActivityParty || a == InviteActivityRace ||
		a == InviteActivityTimeTrialSpectate
}

// InviteAck status bytes.
const (
	InviteStatusPending           = 0  // delivered, awaiting response
	InviteStatusAccepted          = 1  // invitee accepted
	InviteStatusDeclined          = 2  // invitee declined
	InviteStatusExpired           = 3  // lifetime ran out unanswered
	InviteStatusNotFound          = 4  // unknown invite (or not yours)
	InviteStatusTargetUnavailable = 5  // target absent or legacy
	InviteStatusSelfInvite        = 6  // cannot invite yourself
	InviteStatusIDInUse           = 7  // invite id reused with other params
	InviteStatusRateLimited       = 8  // invite rate limit hit
	InviteStatusAlreadyResolved   = 9  // response to a resolved invite
	InviteStatusDuplicatePending  = 10 // a pending invite to that player exists
	InviteStatusCancelled         = 11 // peer left / registration expired
	InviteStatusInvalid           = 12 // invite id 0 or unknown activity
)

// InviteRespond decision bytes.
const (
	llc1DecisionAccept  = 1
	llc1DecisionDecline = 2
)

// StatsResponse status bytes.
const (
	StatsStatusOK       = 0
	StatsStatusNotFound = 1 // target not currently registered
)

// SocialStats holds global invite/stats counters only — no ids,
// endpoints or content — so it is safe for diagnostics.
type SocialStats struct {
	InvitesCreated    uint64 // invites accepted by the server
	InvitesAccepted   uint64
	InvitesDeclined   uint64
	InvitesExpired    uint64
	InvitesCancelled  uint64 // peer left/expired while pending
	InviteRejected    uint64 // self/unavailable/invalid/id-in-use
	InviteRateLimited uint64
	DuplicateInvites  uint64 // retries / second invite to same player
	ResponsesRejected uint64 // unknown, foreign or already resolved
	StatsQueries      uint64 // answered queries
	StatsRateLimited  uint64
	SocialDuplicates  uint64 // social sequence already seen/too old
	EventsDropped     uint64 // event queue full, oldest dropped
}

// PlayerSessionStats is one player's server-confirmed counters for
// the current registration. It resets when the player leaves or the
// registration expires; nothing is persisted.
type PlayerSessionStats struct {
	PlayerID         uint64
	SessionSeconds   uint64 // since (re)registration, server clock
	ChatMessagesSent uint64
	ChatMessagesRecv uint64
	InvitesSent      uint64
	InvitesReceived  uint64
	InvitesAccepted  uint64 // as invitee
	InvitesDeclined  uint64 // as invitee
	InvitesExpired   uint64 // unanswered, as invitee
}

type llc1PlayerCounters struct {
	chatSent, chatReceived           uint64
	invitesSent, invitesReceived     uint64
	invitesAccepted, invitesDeclined uint64
	invitesExpired                   uint64
}

// SocialEventKind distinguishes invite outcomes handed to the main
// protocol via DrainSocialEvents.
type SocialEventKind int

const (
	SocialEventInviteAccepted SocialEventKind = iota + 1
	SocialEventInviteDeclined
	SocialEventInviteExpired
	SocialEventInviteCancelled
)

// SocialEvent is one resolved invite. An accepted event is only a
// signal: the main protocol still performs the actual party join /
// race entry / spectate attach, with its own host and permission
// rules. LLC1 never adds a player to anything.
type SocialEvent struct {
	Kind     SocialEventKind
	InviteID uint32
	FromID   uint64 // inviter
	ToID     uint64 // invitee
	Activity InviteActivity
	At       time.Time
}

type llc1InviteState byte

const (
	llc1InvitePending llc1InviteState = iota
	llc1InviteAccepted
	llc1InviteDeclined
	llc1InviteExpired
	llc1InviteCancelled
)

func (st llc1InviteState) ackStatus() byte {
	switch st {
	case llc1InviteAccepted:
		return InviteStatusAccepted
	case llc1InviteDeclined:
		return InviteStatusDeclined
	case llc1InviteExpired:
		return InviteStatusExpired
	case llc1InviteCancelled:
		return InviteStatusCancelled
	default:
		return InviteStatusPending
	}
}

type llc1InviteKey struct {
	from uint64
	id   uint32
}

type llc1Invite struct {
	id         uint32
	from, to   uint64
	activity   InviteActivity
	state      llc1InviteState
	expiresAt  time.Time
	resolvedAt time.Time
	lastRelay  time.Time // last InviteRelay send, for retry resends
}

// --- Client packet builders (tests / Go tooling; C++ mirrors) ---

// ChatEncodeInvite builds an Invite packet. socialSeq is the
// sender's social sequence (from 1, independent of chat); ttlSeconds
// 0 asks for the server default.
func ChatEncodeInvite(id uint64, socialSeq, inviteID uint32, targetID uint64, activity InviteActivity, ttlSeconds uint16) []byte {
	payload := make([]byte, 16)
	binary.BigEndian.PutUint32(payload[0:4], inviteID)
	binary.BigEndian.PutUint64(payload[4:12], targetID)
	payload[12] = byte(activity)
	binary.BigEndian.PutUint16(payload[14:16], ttlSeconds)
	return llc1Encode(llc1TypeInvite, llc1FlagSupportsLLC1, id, socialSeq, payload)
}

// ChatEncodeInviteRespond builds an accept/decline packet.
func ChatEncodeInviteRespond(id uint64, socialSeq, inviteID uint32, inviterID uint64, accept bool) []byte {
	payload := make([]byte, 16)
	binary.BigEndian.PutUint32(payload[0:4], inviteID)
	binary.BigEndian.PutUint64(payload[4:12], inviterID)
	if accept {
		payload[12] = llc1DecisionAccept
	} else {
		payload[12] = llc1DecisionDecline
	}
	return llc1Encode(llc1TypeInviteRespond, llc1FlagSupportsLLC1, id, socialSeq, payload)
}

// ChatEncodeStatsQuery builds a stats query. targetID 0 means self;
// nonce is echoed in the response header sequence.
func ChatEncodeStatsQuery(id uint64, socialSeq uint32, targetID uint64, nonce uint32) []byte {
	payload := make([]byte, 12)
	binary.BigEndian.PutUint64(payload[0:8], targetID)
	binary.BigEndian.PutUint32(payload[8:12], nonce)
	return llc1Encode(llc1TypeStatsQuery, llc1FlagSupportsLLC1, id, socialSeq, payload)
}

// --- Server packet parsers (tests / Go tooling; C++ mirrors) ---

// SocialInviteRelay is a decoded InviteRelay packet (type 9).
type SocialInviteRelay struct {
	InviteID         uint32
	FromID, ToID     uint64
	Activity         InviteActivity
	ExpiresInSeconds uint16
}

// ChatParseInviteRelay decodes an InviteRelay packet.
func ChatParseInviteRelay(pkt []byte) (SocialInviteRelay, bool) {
	hdr, ok := llc1Parse(pkt)
	if !ok || hdr.typ != llc1TypeInviteRelay || len(hdr.payload) != 16 || hdr.payload[13] != 0 {
		return SocialInviteRelay{}, false
	}
	return SocialInviteRelay{
		InviteID:         binary.BigEndian.Uint32(hdr.payload[0:4]),
		FromID:           hdr.id,
		ToID:             binary.BigEndian.Uint64(hdr.payload[4:12]),
		Activity:         InviteActivity(hdr.payload[12]),
		ExpiresInSeconds: binary.BigEndian.Uint16(hdr.payload[14:16]),
	}, true
}

// SocialInviteAck is a decoded InviteAck packet (type 11).
type SocialInviteAck struct {
	InviteID         uint32
	RecipientID      uint64 // header id: who the ack addresses
	OtherID          uint64
	Status           byte
	Activity         InviteActivity
	ExpiresInSeconds uint16
}

// ChatParseInviteAck decodes an InviteAck packet.
func ChatParseInviteAck(pkt []byte) (SocialInviteAck, bool) {
	hdr, ok := llc1Parse(pkt)
	if !ok || hdr.typ != llc1TypeInviteAck || len(hdr.payload) != 16 {
		return SocialInviteAck{}, false
	}
	return SocialInviteAck{
		InviteID:         binary.BigEndian.Uint32(hdr.payload[0:4]),
		RecipientID:      hdr.id,
		OtherID:          binary.BigEndian.Uint64(hdr.payload[4:12]),
		Status:           hdr.payload[12],
		Activity:         InviteActivity(hdr.payload[13]),
		ExpiresInSeconds: binary.BigEndian.Uint16(hdr.payload[14:16]),
	}, true
}

// SocialStatsResponse is a decoded StatsResponse packet (type 13).
type SocialStatsResponse struct {
	Status byte
	Nonce  uint32
	Stats  PlayerSessionStats
}

// ChatParseStatsResponse decodes a StatsResponse packet.
func ChatParseStatsResponse(pkt []byte) (SocialStatsResponse, bool) {
	hdr, ok := llc1Parse(pkt)
	if !ok || hdr.typ != llc1TypeStatsResponse || len(hdr.payload) != 36 {
		return SocialStatsResponse{}, false
	}
	u32 := func(off int) uint64 {
		return uint64(binary.BigEndian.Uint32(hdr.payload[off : off+4]))
	}
	return SocialStatsResponse{
		Status: hdr.payload[0],
		Nonce:  hdr.seq,
		Stats: PlayerSessionStats{
			PlayerID:         hdr.id,
			SessionSeconds:   u32(4),
			ChatMessagesSent: u32(8),
			ChatMessagesRecv: u32(12),
			InvitesSent:      u32(16),
			InvitesReceived:  u32(20),
			InvitesAccepted:  u32(24),
			InvitesDeclined:  u32(28),
			InvitesExpired:   u32(32),
		},
	}, true
}

// --- Main-protocol facing API ---

// DrainSocialEvents removes and returns up to max queued invite
// events (max<=0 means all), oldest first. Embedded mode calls it
// from the server loop (e.g. next to Tick) and acts on accepted
// invites in the main protocol. Expired invites are resolved first,
// so an event is never delayed past its expiry by an idle loop.
func (r *ChatRelay) DrainSocialEvents(max int) []SocialEvent {
	r.mu.Lock()
	defer r.mu.Unlock()
	now := r.cfg.Now()
	r.expirePlayersLocked(now)
	r.expireInvitesLocked(now)
	r.flushLocked(now)
	n := len(r.socialEvents)
	if max > 0 && max < n {
		n = max
	}
	out := append([]SocialEvent(nil), r.socialEvents[:n]...)
	r.socialEvents = append([]SocialEvent(nil), r.socialEvents[n:]...)
	return out
}

// PlayerStats returns a registered player's server-confirmed session
// counters. ok is false if the player is not currently registered
// (counters are not kept after a registration ends).
func (r *ChatRelay) PlayerStats(id uint64) (PlayerSessionStats, bool) {
	r.mu.Lock()
	defer r.mu.Unlock()
	now := r.cfg.Now()
	r.expirePlayersLocked(now)
	p, ok := r.players[id]
	if !ok {
		return PlayerSessionStats{}, false
	}
	return llc1SessionStats(p, now), true
}

// SocialCounters returns a copy of the global invite/stats counters.
func (r *ChatRelay) SocialCounters() SocialStats {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.socialStats
}

func llc1SessionStats(p *llc1Player, now time.Time) PlayerSessionStats {
	secs := now.Sub(p.joinedAt).Seconds()
	if secs < 0 {
		secs = 0
	}
	return PlayerSessionStats{
		PlayerID:         p.id,
		SessionSeconds:   uint64(secs),
		ChatMessagesSent: p.counters.chatSent,
		ChatMessagesRecv: p.counters.chatReceived,
		InvitesSent:      p.counters.invitesSent,
		InvitesReceived:  p.counters.invitesReceived,
		InvitesAccepted:  p.counters.invitesAccepted,
		InvitesDeclined:  p.counters.invitesDeclined,
		InvitesExpired:   p.counters.invitesExpired,
	}
}

// --- Social sequence deduplication ---

// acceptSocialSeq reports whether seq is new for this player, using
// serial-number arithmetic and a 64-wide window behind the highest
// sequence seen, so out-of-order packets inside the window are
// accepted once and replays are dropped.
func (p *llc1Player) acceptSocialSeq(seq uint32) bool {
	if seq == 0 {
		return false
	}
	if !p.socialSeqInit {
		p.socialSeqInit = true
		p.socialHighest = seq
		p.socialSeen = 1
		return true
	}
	diff := int32(seq - p.socialHighest)
	switch {
	case diff > 0:
		if diff >= 64 {
			p.socialSeen = 0
		} else {
			p.socialSeen <<= uint(diff)
		}
		p.socialSeen |= 1
		p.socialHighest = seq
		return true
	case diff == 0:
		return false
	default:
		offset := uint(-diff)
		if offset >= 64 || p.socialSeen&(1<<offset) != 0 {
			return false
		}
		p.socialSeen |= 1 << offset
		return true
	}
}

// --- Invite handling ---

func (r *ChatRelay) enqueueInviteAckLocked(to *llc1Player, inviteID uint32, otherID uint64, status byte, activity InviteActivity, expiresIn uint16, now time.Time) {
	if to == nil || !to.supports {
		return // legacy players never receive LLC1
	}
	payload := make([]byte, 16)
	binary.BigEndian.PutUint32(payload[0:4], inviteID)
	binary.BigEndian.PutUint64(payload[4:12], otherID)
	payload[12] = status
	payload[13] = byte(activity)
	binary.BigEndian.PutUint16(payload[14:16], expiresIn)
	r.enqueueLocked(to.addr,
		llc1Encode(llc1TypeInviteAck, llc1FlagSupportsLLC1, to.id, inviteID, payload), now)
}

func (r *ChatRelay) enqueueInviteRelayLocked(inv *llc1Invite, now time.Time) {
	to, ok := r.players[inv.to]
	if !ok || !to.supports {
		return
	}
	payload := make([]byte, 16)
	binary.BigEndian.PutUint32(payload[0:4], inv.id)
	binary.BigEndian.PutUint64(payload[4:12], inv.to)
	payload[12] = byte(inv.activity)
	binary.BigEndian.PutUint16(payload[14:16], llc1ExpiresInSeconds(inv, now))
	r.enqueueLocked(to.addr,
		llc1Encode(llc1TypeInviteRelay, llc1FlagSupportsLLC1, inv.from, inv.id, payload), now)
	inv.lastRelay = now
}

func llc1ExpiresInSeconds(inv *llc1Invite, now time.Time) uint16 {
	if inv.state != llc1InvitePending {
		return 0
	}
	secs := inv.expiresAt.Sub(now).Seconds()
	if secs <= 0 {
		return 0
	}
	rounded := uint64(secs) + 1 // ceil, so a live invite never shows 0
	if rounded > 0xffff {
		rounded = 0xffff
	}
	return uint16(rounded)
}

func (r *ChatRelay) handleInviteLocked(hdr llc1Header, src *net.UDPAddr, now time.Time) {
	p := r.verifiedPlayerLocked(hdr, src, now)
	if p == nil {
		return
	}
	if !p.socialControlBucket.take(now,12,4){ return }
	if hdr.seq == 0 || len(hdr.payload) != 16 || hdr.payload[13] != 0 {
		r.stats.Malformed++
		return
	}
	inviteID := binary.BigEndian.Uint32(hdr.payload[0:4])
	targetID := binary.BigEndian.Uint64(hdr.payload[4:12])
	activity := InviteActivity(hdr.payload[12])
	ttlReq := binary.BigEndian.Uint16(hdr.payload[14:16])
	if !p.acceptSocialSeq(hdr.seq) {
		r.socialStats.SocialDuplicates++
		return
	}
	reject := func(status byte) {
		r.socialStats.InviteRejected++
		r.enqueueInviteAckLocked(p, inviteID, targetID, status, activity, 0, now)
	}
	if inviteID == 0 || !activity.valid() {
		reject(InviteStatusInvalid)
		return
	}
	// Retry of a known invite id: answer with its current state and
	// never create, count or (except a throttled resend) relay it
	// twice. Reusing the id for different parameters is an error.
	if inv, ok := r.invites[llc1InviteKey{from: p.id, id: inviteID}]; ok {
		if inv.to != targetID || inv.activity != activity {
			reject(InviteStatusIDInUse)
			return
		}
		r.socialStats.DuplicateInvites++
		if inv.state == llc1InvitePending &&
			now.Sub(inv.lastRelay) >= 500*time.Millisecond {
			r.enqueueInviteRelayLocked(inv, now)
		}
		r.enqueueInviteAckLocked(p, inviteID, targetID, inv.state.ackStatus(),
			activity, llc1ExpiresInSeconds(inv, now), now)
		return
	}
	if targetID == p.id {
		reject(InviteStatusSelfInvite)
		return
	}
	target, ok := r.players[targetID]
	if !ok || !target.supports {
		// Absent and legacy look the same on purpose.
		reject(InviteStatusTargetUnavailable)
		return
	}
	// One pending invite per inviter/invitee pair, whatever the
	// activity, so invites cannot be spammed in variants.
	for _, inv := range r.invites {
		if inv.state == llc1InvitePending && inv.from == p.id && inv.to == targetID {
			r.socialStats.DuplicateInvites++
			r.enqueueInviteAckLocked(p, inviteID, targetID,
				InviteStatusDuplicatePending, activity,
				llc1ExpiresInSeconds(inv, now), now)
			return
		}
	}
	if len(r.invites)>=128 || !p.inviteBucket.take(now, r.cfg.InviteRateBurst, r.cfg.InviteRatePerSecond) {
		r.socialStats.InviteRateLimited++
		r.enqueueInviteAckLocked(p, inviteID, targetID,
			InviteStatusRateLimited, activity, 0, now)
		return
	}
	ttl := r.cfg.InviteTTL
	if ttlReq > 0 {
		ttl = time.Duration(ttlReq) * time.Second
		if ttl < 5*time.Second {
			ttl = 5 * time.Second
		}
		if ttl > r.cfg.InviteMaxTTL {
			ttl = r.cfg.InviteMaxTTL
		}
	}
	inv := &llc1Invite{
		id:        inviteID,
		from:      p.id,
		to:        targetID,
		activity:  activity,
		state:     llc1InvitePending,
		expiresAt: now.Add(ttl),
	}
	r.invites[llc1InviteKey{from: p.id, id: inviteID}] = inv
	p.counters.invitesSent++
	target.counters.invitesReceived++
	r.socialStats.InvitesCreated++
	r.enqueueInviteRelayLocked(inv, now)
	r.enqueueInviteAckLocked(p, inviteID, targetID, InviteStatusPending,
		activity, llc1ExpiresInSeconds(inv, now), now)
}

func (r *ChatRelay) handleInviteRespondLocked(hdr llc1Header, src *net.UDPAddr, now time.Time) {
	p := r.verifiedPlayerLocked(hdr, src, now)
	if p == nil {
		return
	}
	if !p.socialControlBucket.take(now,12,4){ return }
	if hdr.seq == 0 || len(hdr.payload) != 16 ||
		hdr.payload[13] != 0 || hdr.payload[14] != 0 || hdr.payload[15] != 0 {
		r.stats.Malformed++
		return
	}
	inviteID := binary.BigEndian.Uint32(hdr.payload[0:4])
	inviterID := binary.BigEndian.Uint64(hdr.payload[4:12])
	decision := hdr.payload[12]
	if decision != llc1DecisionAccept && decision != llc1DecisionDecline {
		r.stats.Malformed++
		return
	}
	if !p.acceptSocialSeq(hdr.seq) {
		r.socialStats.SocialDuplicates++
		return
	}
	inv, ok := r.invites[llc1InviteKey{from: inviterID, id: inviteID}]
	if !ok || inv.to != p.id {
		// Unknown and someone else's invite look the same.
		r.socialStats.ResponsesRejected++
		r.enqueueInviteAckLocked(p, inviteID, inviterID,
			InviteStatusNotFound, 0, 0, now)
		return
	}
	if inv.state != llc1InvitePending {
		r.socialStats.ResponsesRejected++
		r.enqueueInviteAckLocked(p, inviteID, inviterID,
			InviteStatusAlreadyResolved, inv.activity, 0, now)
		return
	}
	accepted := decision == llc1DecisionAccept
	if accepted {
		inv.state = llc1InviteAccepted
		p.counters.invitesAccepted++
		r.socialStats.InvitesAccepted++
	} else {
		inv.state = llc1InviteDeclined
		p.counters.invitesDeclined++
		r.socialStats.InvitesDeclined++
	}
	inv.resolvedAt = now
	kind := SocialEventInviteDeclined
	if accepted {
		kind = SocialEventInviteAccepted
	}
	r.queueSocialEventLocked(SocialEvent{
		Kind: kind, InviteID: inv.id, FromID: inv.from, ToID: inv.to,
		Activity: inv.activity, At: now,
	})
	status := inv.state.ackStatus()
	r.enqueueInviteAckLocked(p, inviteID, inviterID, status, inv.activity, 0, now)
	if inviter, ok := r.players[inv.from]; ok {
		r.enqueueInviteAckLocked(inviter, inviteID, p.id, status, inv.activity, 0, now)
	}
}

// expireInvitesLocked resolves pending invites past their lifetime
// (notifying both parties and queueing an event) and prunes
// resolved invites older than the tombstone TTL.
func (r *ChatRelay) expireInvitesLocked(now time.Time) {
	for key, inv := range r.invites {
		if inv.state == llc1InvitePending && !now.Before(inv.expiresAt) {
			inv.state = llc1InviteExpired
			inv.resolvedAt = now
			r.socialStats.InvitesExpired++
			if invitee, ok := r.players[inv.to]; ok {
				invitee.counters.invitesExpired++
				r.enqueueInviteAckLocked(invitee, inv.id, inv.from,
					InviteStatusExpired, inv.activity, 0, now)
			}
			if inviter, ok := r.players[inv.from]; ok {
				r.enqueueInviteAckLocked(inviter, inv.id, inv.to,
					InviteStatusExpired, inv.activity, 0, now)
			}
			r.queueSocialEventLocked(SocialEvent{
				Kind: SocialEventInviteExpired, InviteID: inv.id,
				FromID: inv.from, ToID: inv.to, Activity: inv.activity, At: now,
			})
		}
		if inv.state != llc1InvitePending &&
			now.Sub(inv.resolvedAt) > r.cfg.InviteTombstoneTTL {
			delete(r.invites, key)
		}
	}
}

// cancelInvitesForLocked cancels every pending invite involving a
// player who is leaving or expiring, notifying the other party.
func (r *ChatRelay) cancelInvitesForLocked(playerID uint64, now time.Time) {
	for _, inv := range r.invites {
		if inv.state != llc1InvitePending ||
			(inv.from != playerID && inv.to != playerID) {
			continue
		}
		inv.state = llc1InviteCancelled
		inv.resolvedAt = now
		r.socialStats.InvitesCancelled++
		otherID := inv.to
		if otherID == playerID {
			otherID = inv.from
		}
		if other, ok := r.players[otherID]; ok && otherID != playerID {
			r.enqueueInviteAckLocked(other, inv.id, playerID,
				InviteStatusCancelled, inv.activity, 0, now)
		}
		r.queueSocialEventLocked(SocialEvent{
			Kind: SocialEventInviteCancelled, InviteID: inv.id,
			FromID: inv.from, ToID: inv.to, Activity: inv.activity, At: now,
		})
	}
}

func (r *ChatRelay) queueSocialEventLocked(ev SocialEvent) {
	for len(r.socialEvents) >= r.cfg.SocialEventQueueSize {
		r.socialEvents = r.socialEvents[1:] // drop oldest
		r.socialStats.EventsDropped++
	}
	r.socialEvents = append(r.socialEvents, ev)
}

// --- Session stats query ---

func llc1CapU32(v uint64) uint32 {
	if v > 0xffffffff {
		return 0xffffffff
	}
	return uint32(v)
}

func (r *ChatRelay) handleStatsQueryLocked(hdr llc1Header, src *net.UDPAddr, now time.Time) {
	p := r.verifiedPlayerLocked(hdr, src, now)
	if p == nil {
		return // unregistered, spoofed and legacy get silence
	}
	if hdr.seq == 0 || len(hdr.payload) != 12 || binary.BigEndian.Uint32(hdr.payload[8:12])==0 {
		r.stats.Malformed++
		return
	}
	targetID := binary.BigEndian.Uint64(hdr.payload[0:8])
	nonce := binary.BigEndian.Uint32(hdr.payload[8:12])
	if !p.acceptSocialSeq(hdr.seq) {
		r.socialStats.SocialDuplicates++
		return
	}
	if !p.statsBucket.take(now, r.cfg.StatsQueryBurst, r.cfg.StatsQueryPerSecond) {
		r.socialStats.StatsRateLimited++
		return // silent: a response is bigger than the query
	}
	r.socialStats.StatsQueries++
	if targetID == 0 {
		targetID = p.id
	}
	payload := make([]byte, 36)
	if target, ok := r.players[targetID]; ok && target.supports {
		st := llc1SessionStats(target, now)
		payload[0] = StatsStatusOK
		put := func(off int, v uint64) {
			binary.BigEndian.PutUint32(payload[off:off+4], llc1CapU32(v))
		}
		put(4, st.SessionSeconds)
		put(8, st.ChatMessagesSent)
		put(12, st.ChatMessagesRecv)
		put(16, st.InvitesSent)
		put(20, st.InvitesReceived)
		put(24, st.InvitesAccepted)
		put(28, st.InvitesDeclined)
		put(32, st.InvitesExpired)
	} else {
		payload[0] = StatsStatusNotFound
	}
	r.enqueueLocked(p.addr,
		llc1Encode(llc1TypeStatsResponse, llc1FlagSupportsLLC1, targetID, nonce, payload), now)
}

