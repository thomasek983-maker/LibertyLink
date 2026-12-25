package main

import (
	"bytes"
	"net"
	"testing"
	"time"
)

// drainTo removes and returns outbound packets addressed to one
// endpoint, leaving packets for other endpoints queued.
func drainTo(r *ChatRelay, to *net.UDPAddr) [][]byte {
	r.mu.Lock()
	defer r.mu.Unlock()
	r.purgeQueueLocked(r.cfg.Now())
	var pkts [][]byte
	kept := r.queue[:0]
	for _, q := range r.queue {
		if llc1EndpointEqual(q.to, to) {
			pkts = append(pkts, q.packet)
		} else {
			kept = append(kept, q)
		}
	}
	r.queue = kept
	return pkts
}

func wantAck(t *testing.T, pkts [][]byte, status byte) SocialInviteAck {
	t.Helper()
	if len(pkts) != 1 {
		t.Fatalf("got %d packets, want 1 InviteAck", len(pkts))
	}
	ack, ok := ChatParseInviteAck(pkts[0])
	if !ok {
		t.Fatalf("not an InviteAck: % x", pkts[0])
	}
	if ack.Status != status {
		t.Fatalf("ack status = %d, want %d", ack.Status, status)
	}
	return ack
}

func TestLLC1SocialInviteAcceptFlow(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	// Alice invites Bob to a race.
	r.HandlePacket(ChatEncodeInvite(1, 1, 42, 2, InviteActivityRace, 0), alice)
	relayPkts := drainTo(r, bob)
	if len(relayPkts) != 1 {
		t.Fatalf("bob got %d packets, want 1 InviteRelay", len(relayPkts))
	}
	relay, ok := ChatParseInviteRelay(relayPkts[0])
	if !ok || relay.InviteID != 42 || relay.FromID != 1 || relay.ToID != 2 ||
		relay.Activity != InviteActivityRace || relay.ExpiresInSeconds == 0 {
		t.Fatalf("relay = %+v ok=%v", relay, ok)
	}
	ack := wantAck(t, drainTo(r, alice), InviteStatusPending)
	if ack.InviteID != 42 || ack.OtherID != 2 || ack.ExpiresInSeconds == 0 {
		t.Fatalf("pending ack = %+v", ack)
	}
	if ev := r.DrainSocialEvents(0); len(ev) != 0 {
		t.Fatalf("events before response = %v, want none", ev)
	}

	// Bob accepts: both sides are acked, one event for main.go, and
	// nobody was auto-added anywhere (the event is all LLC1 does).
	r.HandlePacket(ChatEncodeInviteRespond(2, 1, 42, 1, true), bob)
	wantAck(t, drainTo(r, bob), InviteStatusAccepted)
	wantAck(t, drainTo(r, alice), InviteStatusAccepted)
	ev := r.DrainSocialEvents(0)
	if len(ev) != 1 || ev[0].Kind != SocialEventInviteAccepted ||
		ev[0].InviteID != 42 || ev[0].FromID != 1 || ev[0].ToID != 2 ||
		ev[0].Activity != InviteActivityRace {
		t.Fatalf("events = %+v, want one accepted race invite", ev)
	}

	// A second response (fresh social sequence) is already-resolved:
	// no second event, counters do not move.
	r.HandlePacket(ChatEncodeInviteRespond(2, 2, 42, 1, true), bob)
	wantAck(t, drainTo(r, bob), InviteStatusAlreadyResolved)
	if ev := r.DrainSocialEvents(0); len(ev) != 0 {
		t.Fatalf("duplicate response queued events %v", ev)
	}
	aliceStats, _ := r.PlayerStats(1)
	bobStats, _ := r.PlayerStats(2)
	if aliceStats.InvitesSent != 1 || bobStats.InvitesReceived != 1 ||
		bobStats.InvitesAccepted != 1 || bobStats.InvitesDeclined != 0 {
		t.Fatalf("alice=%+v bob=%+v", aliceStats, bobStats)
	}
}

func TestLLC1SocialInviteDeclineAndTimeTrialSpectate(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	r.HandlePacket(ChatEncodeInvite(1, 1, 7, 2, InviteActivityTimeTrialSpectate, 30), alice)
	relay, ok := ChatParseInviteRelay(drainTo(r, bob)[0])
	if !ok || relay.Activity != InviteActivityTimeTrialSpectate ||
		relay.ExpiresInSeconds < 29 || relay.ExpiresInSeconds > 31 {
		t.Fatalf("relay = %+v ok=%v, want spectate invite ~30s", relay, ok)
	}
	r.DrainOutbound(0)
	r.HandlePacket(ChatEncodeInviteRespond(2, 1, 7, 1, false), bob)
	wantAck(t, drainTo(r, bob), InviteStatusDeclined)
	wantAck(t, drainTo(r, alice), InviteStatusDeclined)
	ev := r.DrainSocialEvents(0)
	if len(ev) != 1 || ev[0].Kind != SocialEventInviteDeclined {
		t.Fatalf("events = %+v, want one declined", ev)
	}
	if st, _ := r.PlayerStats(2); st.InvitesDeclined != 1 {
		t.Fatalf("bob stats = %+v, want 1 declined", st)
	}
}

func TestLLC1SocialInviteExpiry(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, func(c *ChatConfig) { c.InviteTTL = 10 * time.Second })
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	r.HandlePacket(ChatEncodeInvite(1, 1, 9, 2, InviteActivityParty, 0), alice)
	r.DrainOutbound(0)

	// Keep both registrations alive past the invite lifetime.
	for i := 0; i < 5; i++ {
		clock.Advance(2 * time.Second)
		r.TouchPlayer(1)
		r.TouchPlayer(2)
		r.Tick()
	}
	// 10s reached: both parties notified, one expired event.
	wantAck(t, drainTo(r, alice), InviteStatusExpired)
	wantAck(t, drainTo(r, bob), InviteStatusExpired)
	ev := r.DrainSocialEvents(0)
	if len(ev) != 1 || ev[0].Kind != SocialEventInviteExpired {
		t.Fatalf("events = %+v, want one expired", ev)
	}
	if st, _ := r.PlayerStats(2); st.InvitesExpired != 1 {
		t.Fatalf("bob stats = %+v, want 1 expired", st)
	}

	// Responding after expiry is already-resolved, not an accept.
	r.HandlePacket(ChatEncodeInviteRespond(2, 1, 9, 1, true), bob)
	wantAck(t, drainTo(r, bob), InviteStatusAlreadyResolved)
	if ev := r.DrainSocialEvents(0); len(ev) != 0 {
		t.Fatalf("late response queued events %v", ev)
	}
}

func TestLLC1SocialInviteValidationAndLegacy(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice := llc1TestAddr("192.168.1.10", 40001)
	bob := llc1TestAddr("192.168.1.11", 40002)
	legacy := llc1TestAddr("192.168.1.12", 40003)
	mallory := llc1TestAddr("192.168.1.99", 40001)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)
	if err := r.RegisterPlayer(3, legacy, false); err != nil {
		t.Fatal(err)
	}

	seq := uint32(0)
	invite := func(inviteID uint32, target uint64, activity InviteActivity) []byte {
		seq++
		return ChatEncodeInvite(1, seq, inviteID, target, activity, 0)
	}
	// Self-invite, absent target, legacy target (indistinguishable),
	// bad activity, invite id 0.
	r.HandlePacket(invite(1, 1, InviteActivityParty), alice)
	wantAck(t, drainTo(r, alice), InviteStatusSelfInvite)
	r.HandlePacket(invite(2, 77, InviteActivityParty), alice)
	wantAck(t, drainTo(r, alice), InviteStatusTargetUnavailable)
	r.HandlePacket(invite(3, 3, InviteActivityParty), alice)
	wantAck(t, drainTo(r, alice), InviteStatusTargetUnavailable)
	if pkts := drainTo(r, legacy); len(pkts) != 0 {
		t.Fatalf("legacy player received %d packets, want none", len(pkts))
	}
	r.HandlePacket(invite(4, 2, InviteActivity(99)), alice)
	wantAck(t, drainTo(r, alice), InviteStatusInvalid)
	r.HandlePacket(invite(0, 2, InviteActivityParty), alice)
	wantAck(t, drainTo(r, alice), InviteStatusInvalid)

	// Spoofed inviter (Alice's id, foreign endpoint) and
	// unregistered inviter get silence; Bob receives nothing.
	r.HandlePacket(ChatEncodeInvite(1, 100, 5, 2, InviteActivityParty, 0), mallory)
	r.HandlePacket(ChatEncodeInvite(77, 1, 5, 2, InviteActivityParty, 0), mallory)
	// Legacy player cannot invite either.
	r.HandlePacket(ChatEncodeInvite(3, 1, 5, 2, InviteActivityParty, 0), legacy)
	if pkts := drainTo(r, bob); len(pkts) != 0 {
		t.Fatalf("bob received %d packets from invalid invites", len(pkts))
	}
	if got := r.SocialCounters().InvitesCreated; got != 0 {
		t.Fatalf("InvitesCreated = %d, want 0", got)
	}
}

func TestLLC1SocialInviteDedupAndRetry(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	r.HandlePacket(ChatEncodeInvite(1, 1, 42, 2, InviteActivityParty, 0), alice)
	r.DrainOutbound(0)

	// Exact replay (same social sequence) is dropped silently.
	r.HandlePacket(ChatEncodeInvite(1, 1, 42, 2, InviteActivityParty, 0), alice)
	if pkts := r.DrainOutbound(0); len(pkts) != 0 {
		t.Fatalf("replay produced %d packets, want silence", len(pkts))
	}
	// Retry with a fresh social sequence and the same invite id:
	// acked as pending again, no second relay yet (throttled), and
	// counters still show one invite.
	r.HandlePacket(ChatEncodeInvite(1, 2, 42, 2, InviteActivityParty, 0), alice)
	wantAck(t, drainTo(r, alice), InviteStatusPending)
	if pkts := drainTo(r, bob); len(pkts) != 0 {
		t.Fatalf("immediate retry re-relayed %d packets", len(pkts))
	}
	// After the resend throttle the relay is repeated (lost-UDP
	// recovery); the invitee deduplicates by invite id.
	clock.Advance(600 * time.Millisecond)
	r.TouchPlayer(1)
	r.TouchPlayer(2)
	r.HandlePacket(ChatEncodeInvite(1, 3, 42, 2, InviteActivityParty, 0), alice)
	wantAck(t, drainTo(r, alice), InviteStatusPending)
	if pkts := drainTo(r, bob); len(pkts) != 1 {
		t.Fatalf("throttled retry relayed %d packets, want 1", len(pkts))
	}
	// Same invite id, different target/activity: id-in-use error.
	r.HandlePacket(ChatEncodeInvite(1, 4, 42, 2, InviteActivityRace, 0), alice)
	wantAck(t, drainTo(r, alice), InviteStatusIDInUse)
	// A second pending invite to the same player (new id) is a
	// duplicate, whatever the activity.
	r.HandlePacket(ChatEncodeInvite(1, 5, 43, 2, InviteActivityRace, 0), alice)
	wantAck(t, drainTo(r, alice), InviteStatusDuplicatePending)
	if pkts := drainTo(r, bob); len(pkts) != 0 {
		t.Fatalf("duplicate-pair invite relayed %d packets", len(pkts))
	}
	if st, _ := r.PlayerStats(1); st.InvitesSent != 1 {
		t.Fatalf("alice stats = %+v, want 1 invite sent", st)
	}
	if got := r.SocialCounters().SocialDuplicates; got != 1 {
		t.Fatalf("SocialDuplicates = %d, want 1", got)
	}
}

func TestLLC1SocialInviteRateLimit(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, func(c *ChatConfig) {
		c.InviteRateBurst = 2
		c.InviteRatePerSecond = 0.1 // one token per 10s
	})
	alice := llc1TestAddr("192.168.1.10", 40001)
	llc1TestRegister(t, r, 1, alice)
	for id := uint64(2); id <= 4; id++ {
		llc1TestRegister(t, r, id, llc1TestAddr("192.168.1.10", 40000+int(id)))
	}

	r.HandlePacket(ChatEncodeInvite(1, 1, 1, 2, InviteActivityParty, 0), alice)
	r.HandlePacket(ChatEncodeInvite(1, 2, 2, 3, InviteActivityParty, 0), alice)
	r.DrainOutbound(0)
	r.HandlePacket(ChatEncodeInvite(1, 3, 3, 4, InviteActivityParty, 0), alice)
	wantAck(t, drainTo(r, alice), InviteStatusRateLimited)

	// After 10s one token is back (registrations kept alive).
	for i := 0; i < 5; i++ {
		clock.Advance(2 * time.Second)
		for id := uint64(1); id <= 4; id++ {
			r.TouchPlayer(id)
		}
	}
	r.HandlePacket(ChatEncodeInvite(1, 4, 3, 4, InviteActivityParty, 0), alice)
	wantAck(t, drainTo(r, alice), InviteStatusPending)
}

func TestLLC1SocialInviteCancelledOnLeaveAndExpiry(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	r.HandlePacket(ChatEncodeInvite(1, 1, 11, 2, InviteActivityParty, 0), alice)
	r.DrainOutbound(0)
	// Inviter leaves: invitee is notified, event queued.
	r.HandlePacket(ChatEncodeLeave(1), alice)
	wantAck(t, drainTo(r, bob), InviteStatusCancelled)
	ev := r.DrainSocialEvents(0)
	if len(ev) != 1 || ev[0].Kind != SocialEventInviteCancelled {
		t.Fatalf("events = %+v, want one cancelled", ev)
	}

	// Registration expiry cancels the same way.
	llc1TestRegister(t, r, 1, alice)
	r.HandlePacket(ChatEncodeInvite(1, 1, 12, 2, InviteActivityParty, 0), alice)
	r.DrainOutbound(0)
	clock.Advance(2 * time.Second)
	r.TouchPlayer(2)
	clock.Advance(2 * time.Second) // Alice silent 4s > TTL 3s
	r.Tick()
	wantAck(t, drainTo(r, bob), InviteStatusCancelled)
	if ev := r.DrainSocialEvents(0); len(ev) != 1 ||
		ev[0].Kind != SocialEventInviteCancelled || ev[0].InviteID != 12 {
		t.Fatalf("events = %+v, want cancelled invite 12", ev)
	}
}

func TestLLC1SocialStatsQuery(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, func(c *ChatConfig) {
		c.StatsQueryBurst = 10
		c.StatsQueryPerSecond = 10
	})
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	legacy := llc1TestAddr("192.168.1.12", 40003)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)
	if err := r.RegisterPlayer(3, legacy, false); err != nil {
		t.Fatal(err)
	}

	// Server-confirmed activity: 2 chat messages Alice->Bob, one
	// accepted invite Alice->Bob, 65 seconds of session.
	r.HandlePacket(ChatEncodeChat(1, 1, "jedna"), alice)
	r.HandlePacket(ChatEncodeChat(1, 2, "dva"), alice)
	r.HandlePacket(ChatEncodeInvite(1, 1, 42, 2, InviteActivityParty, 0), alice)
	r.HandlePacket(ChatEncodeInviteRespond(2, 1, 42, 1, true), bob)
	r.DrainOutbound(0)
	r.DrainSocialEvents(0)
	for i := 0; i < 65; i++ {
		clock.Advance(time.Second)
		r.TouchPlayer(1)
		r.TouchPlayer(2)
		r.TouchPlayer(3)
	}

	// Bob queries Alice (target id + nonce echo).
	r.HandlePacket(ChatEncodeStatsQuery(2, 2, 1, 0xdeadbeef), bob)
	pkts := drainTo(r, bob)
	if len(pkts) != 1 {
		t.Fatalf("stats response count = %d, want 1", len(pkts))
	}
	resp, ok := ChatParseStatsResponse(pkts[0])
	if !ok || resp.Status != StatsStatusOK || resp.Nonce != 0xdeadbeef ||
		resp.Stats.PlayerID != 1 {
		t.Fatalf("response = %+v ok=%v", resp, ok)
	}
	st := resp.Stats
	if st.ChatMessagesSent != 2 || st.ChatMessagesRecv != 0 ||
		st.InvitesSent != 1 || st.InvitesAccepted != 0 ||
		st.SessionSeconds < 65 || st.SessionSeconds > 66 {
		t.Fatalf("alice stats = %+v", st)
	}

	// Self query via target 0.
	r.HandlePacket(ChatEncodeStatsQuery(2, 3, 0, 7), bob)
	resp, ok = ChatParseStatsResponse(drainTo(r, bob)[0])
	if !ok || resp.Stats.PlayerID != 2 || resp.Stats.ChatMessagesRecv != 2 ||
		resp.Stats.InvitesReceived != 1 || resp.Stats.InvitesAccepted != 1 {
		t.Fatalf("bob self stats = %+v ok=%v", resp, ok)
	}

	// Unknown target: not-found status, zero counters.
	r.HandlePacket(ChatEncodeStatsQuery(2, 4, 77, 8), bob)
	resp, ok = ChatParseStatsResponse(drainTo(r, bob)[0])
	if !ok || resp.Status != StatsStatusNotFound || resp.Stats.PlayerID != 77 ||
		resp.Stats.ChatMessagesSent != 0 {
		t.Fatalf("unknown target response = %+v ok=%v", resp, ok)
	}

	// Legacy and spoofed requesters get silence. A client also
	// cannot submit counters: the response type from a client is
	// malformed.
	r.HandlePacket(ChatEncodeStatsQuery(3, 1, 1, 9), legacy)
	r.HandlePacket(ChatEncodeStatsQuery(1, 50, 2, 9), bob) // Alice's id from Bob
	forged := llc1Encode(llc1TypeStatsResponse, llc1FlagSupportsLLC1, 1, 9, make([]byte, 36))
	r.HandlePacket(forged, alice)
	if pkts := r.DrainOutbound(0); len(pkts) != 0 {
		t.Fatalf("invalid stats traffic produced %d packets", len(pkts))
	}
	if st, _ := r.PlayerStats(1); st.ChatMessagesSent != 2 {
		t.Fatalf("counters changed by forged packet: %+v", st)
	}
}

func TestLLC1SocialStatsQueryRateLimit(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, func(c *ChatConfig) {
		c.StatsQueryBurst = 2
		c.StatsQueryPerSecond = 0.5 // one token per 2s
	})
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	for seq := uint32(1); seq <= 3; seq++ {
		r.HandlePacket(ChatEncodeStatsQuery(1, seq, 2, seq), alice)
	}
	if pkts := drainTo(r, alice); len(pkts) != 2 {
		t.Fatalf("got %d stats responses, want 2 (burst)", len(pkts))
	}
	if got := r.SocialCounters().StatsRateLimited; got != 1 {
		t.Fatalf("StatsRateLimited = %d, want 1", got)
	}
	clock.Advance(2 * time.Second)
	r.TouchPlayer(1)
	r.TouchPlayer(2)
	r.HandlePacket(ChatEncodeStatsQuery(1, 4, 2, 4), alice)
	if pkts := drainTo(r, alice); len(pkts) != 1 {
		t.Fatalf("got %d stats responses after refill, want 1", len(pkts))
	}
}

func TestLLC1SocialSocialSequenceWindow(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	carol := llc1TestAddr("192.168.1.13", 40004)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)
	llc1TestRegister(t, r, 4, carol)

	// Out-of-order social sequences inside the window both count.
	r.HandlePacket(ChatEncodeInvite(1, 2, 2, 4, InviteActivityParty, 0), alice)
	r.HandlePacket(ChatEncodeInvite(1, 1, 1, 2, InviteActivityParty, 0), alice)
	r.DrainOutbound(0)
	if got := r.SocialCounters().InvitesCreated; got != 2 {
		t.Fatalf("InvitesCreated = %d, want 2", got)
	}
	// Replay of an in-window sequence is dropped even with a new
	// invite id.
	r.HandlePacket(ChatEncodeInvite(1, 2, 3, 2, InviteActivityRace, 0), alice)
	if pkts := r.DrainOutbound(0); len(pkts) != 0 {
		t.Fatalf("replayed social sequence produced %d packets", len(pkts))
	}
	if got := r.SocialCounters().SocialDuplicates; got != 1 {
		t.Fatalf("SocialDuplicates = %d, want 1", got)
	}
}

func TestLLC1SocialSocialPacketLayout(t *testing.T) {
	// Invite: header + 16-byte payload, byte-exact per README.
	pkt := ChatEncodeInvite(1, 5, 42, 2, InviteActivityRace, 30)
	want := []byte{
		'L', 'L', 'C', '1', 1, 8, 1, 0, // magic, version, type, flags, reserved
		0, 0, 0, 0, 0, 0, 0, 1, // inviter id
		0, 0, 0, 5, // social sequence
		0, 16, // payload length
		0, 0, // reserved
		0, 0, 0, 42, // invite id
		0, 0, 0, 0, 0, 0, 0, 2, // target id
		2,     // activity = race
		0,     // reserved
		0, 30, // requested TTL seconds
	}
	if !bytes.Equal(pkt, want) {
		t.Fatalf("invite layout = % x, want % x", pkt, want)
	}

	// Stats response from a live query: 24 + 36 bytes, type 13,
	// nonce in the header sequence.
	r, _ := llc1TestNewTestRelay(t, nil)
	alice := llc1TestAddr("192.168.1.10", 40001)
	llc1TestRegister(t, r, 1, alice)
	r.HandlePacket(ChatEncodeStatsQuery(1, 1, 0, 0x01020304), alice)
	pkts := drainTo(r, alice)
	if len(pkts) != 1 || len(pkts[0]) != ChatHeaderSize+36 || pkts[0][5] != 13 ||
		!bytes.Equal(pkts[0][16:20], []byte{1, 2, 3, 4}) {
		t.Fatalf("stats response layout = % x", pkts)
	}
}

