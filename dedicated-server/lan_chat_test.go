package main

import (
	"bytes"
	"encoding/binary"
	"net"
	"strings"
	"testing"
	"time"
)

// llc1TestTestClock is a manually advanced clock injected via ChatConfig.Now.
type llc1TestTestClock struct{ now time.Time }

func (c *llc1TestTestClock) Now() time.Time          { return c.now }
func (c *llc1TestTestClock) Advance(d time.Duration) { c.now = c.now.Add(d) }

func llc1TestNewTestRelay(t *testing.T, mutate func(*ChatConfig)) (*ChatRelay, *llc1TestTestClock) {
	t.Helper()
	clock := &llc1TestTestClock{now: time.Unix(1_700_000_000, 0)}
	cfg := ChatConfig{
		Now:            clock.Now,
		RateBurst:      100, // effectively unlimited unless a test opts in
		RatePerSecond:  100,
		ReorderTimeout: 500 * time.Millisecond,
	}
	if mutate != nil {
		mutate(&cfg)
	}
	return NewChatRelay(cfg), clock
}

func llc1TestAddr(ip string, port int) *net.UDPAddr {
	return &net.UDPAddr{IP: net.ParseIP(ip), Port: port}
}

// llc1TestRegister self-registers a player and requires an OK ack.
func llc1TestRegister(t *testing.T, r *ChatRelay, id uint64, from *net.UDPAddr) {
	t.Helper()
	r.HandlePacket(ChatEncodeRegister(id, true, true), from)
	out := r.DrainOutbound(0)
	if len(out) != 1 {
		t.Fatalf("llc1TestRegister id=%d: got %d outbound packets, want 1 ack", id, len(out))
	}
	if status := llc1TestAckStatus(t, out[0].Packet); status != ChatRegisterOK {
		t.Fatalf("llc1TestRegister id=%d: ack status %d, want OK", id, status)
	}
}

func llc1TestAckStatus(t *testing.T, pkt []byte) byte {
	t.Helper()
	if len(pkt) != ChatHeaderSize+1 || string(pkt[0:4]) != "LLC1" || pkt[5] != llc1TypeRegisterAck {
		t.Fatalf("not a RegisterAck packet: % x", pkt)
	}
	return pkt[ChatHeaderSize]
}

// llc1TestRelayedTexts drains the outbound queue and returns the chat texts
// addressed to the given endpoint, in order, verifying the relay
// header (magic, version, type, sender id, payload length) on the way.
func llc1TestRelayedTexts(t *testing.T, r *ChatRelay, to *net.UDPAddr) []string {
	t.Helper()
	var texts []string
	for _, out := range r.DrainOutbound(0) {
		if !llc1EndpointEqual(out.To, to) {
			continue
		}
		pkt := out.Packet
		if len(pkt) < ChatHeaderSize || string(pkt[0:4]) != "LLC1" ||
			pkt[4] != ChatProtocolVersion || pkt[5] != llc1TypeChatRelay {
			t.Fatalf("bad relay header: % x", pkt)
		}
		if int(binary.BigEndian.Uint16(pkt[20:22])) != len(pkt)-ChatHeaderSize {
			t.Fatalf("relay payload length mismatch: % x", pkt)
		}
		texts = append(texts, string(pkt[ChatHeaderSize:]))
	}
	return texts
}

func llc1TestWantTexts(t *testing.T, got, want []string) {
	t.Helper()
	if len(got) != len(want) {
		t.Fatalf("relayed texts = %q, want %q", got, want)
	}
	for i := range want {
		if got[i] != want[i] {
			t.Fatalf("relayed texts = %q, want %q", got, want)
		}
	}
}

func TestLLC1RegisterAndRelay(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	r.HandlePacket(ChatEncodeChat(1, 1, "ahoj"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"ahoj"})
	// No echo back to the sender.
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, alice), nil)

	if got := r.Stats().DeliveredMessages; got != 1 {
		t.Fatalf("DeliveredMessages = %d, want 1", got)
	}
}

func TestLLC1SpoofingForeignEndpointAndUnregistered(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob, mallory := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002), llc1TestAddr("192.168.1.99", 40001)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	// Alice's id from Mallory's endpoint (same port, different IP).
	r.HandlePacket(ChatEncodeChat(1, 1, "podvrh"), mallory)
	// Alice's id from Alice's IP but a different port.
	r.HandlePacket(ChatEncodeChat(1, 1, "podvrh"), llc1TestAddr("192.168.1.10", 40009))
	// Unregistered id from anywhere.
	r.HandlePacket(ChatEncodeChat(77, 1, "podvrh"), mallory)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), nil)

	stats := r.Stats()
	if stats.SpoofRejected != 2 || stats.UnregisteredDrop != 1 {
		t.Fatalf("stats = %+v, want SpoofRejected=2 UnregisteredDrop=1", stats)
	}

	// The real Alice is unaffected; her sequence was not consumed by
	// the spoofed attempts.
	r.HandlePacket(ChatEncodeChat(1, 1, "to jsem ja"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"to jsem ja"})
}

func TestLLC1IDHijackRejected(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, mallory := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.99", 40001)
	llc1TestRegister(t, r, 1, alice)

	r.HandlePacket(ChatEncodeRegister(1, true, true), mallory)
	out := r.DrainOutbound(0)
	if len(out) != 1 || llc1TestAckStatus(t, out[0].Packet) != ChatRegisterIDInUse {
		t.Fatalf("hijack ack = %v, want one IDInUse ack", out)
	}
	// Programmatic registration is rejected the same way.
	if err := r.RegisterPlayer(1, mallory, true); err != ErrChatIDInUse {
		t.Fatalf("RegisterPlayer hijack err = %v, want ErrChatIDInUse", err)
	}
}

func TestLLC1ReorderingAndDuplicates(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	// Out of order, with duplicates of both buffered and delivered.
	r.HandlePacket(ChatEncodeChat(1, 2, "druha"), alice)
	r.HandlePacket(ChatEncodeChat(1, 2, "druha"), alice) // dup while buffered
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), nil)           // gap at seq 1
	r.HandlePacket(ChatEncodeChat(1, 1, "prvni"), alice)
	r.HandlePacket(ChatEncodeChat(1, 1, "prvni"), alice) // dup after delivery
	r.HandlePacket(ChatEncodeChat(1, 3, "treti"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"prvni", "druha", "treti"})
	if got := r.Stats().Duplicates; got != 2 {
		t.Fatalf("Duplicates = %d, want 2", got)
	}
}

func TestLLC1GapSkippedAfterReorderTimeout(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	r.HandlePacket(ChatEncodeChat(1, 2, "bez prvni"), alice)
	clock.Advance(400 * time.Millisecond)
	r.Tick()
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), nil) // still waiting for seq 1

	clock.Advance(200 * time.Millisecond) // past the 500ms timeout
	r.Tick()
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"bez prvni"})
	if got := r.Stats().GapsSkipped; got != 1 {
		t.Fatalf("GapsSkipped = %d, want 1", got)
	}

	// The missing message arriving late is now a duplicate.
	r.HandlePacket(ChatEncodeChat(1, 1, "pozde"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), nil)
}

func TestLLC1TooFarAheadDropped(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, func(c *ChatConfig) { c.ReorderWindow = 4 })
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	r.HandlePacket(ChatEncodeChat(1, 5, "moc daleko"), alice) // diff 4 >= window 4
	if got := r.Stats().TooFarAhead; got != 1 {
		t.Fatalf("TooFarAhead = %d, want 1", got)
	}
	r.HandlePacket(ChatEncodeChat(1, 1, "prvni"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"prvni"})
}

func TestLLC1UnicodeValidAndInvalid(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	// Czech diacritics and emoji pass through byte-identical.
	r.HandlePacket(ChatEncodeChat(1, 1, "Příliš žluťoučký kůň 🐴"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"Příliš žluťoučký kůň 🐴"})

	invalid := []struct {
		name string
		text string
	}{
		{"invalid UTF-8", "ahoj \xff\xfe"},
		{"overlong UTF-8", "\xc0\xaf"},
		{"newline", "radek1\nradek2"},
		{"tab", "a\tb"},
		{"NUL", "a\x00b"},
		{"escape", "\x1b[31mcervena"},
		{"DEL", "a\x7fb"},
		{"bidi override", "ahoj \u202eevil"},
		{"empty", ""},
		{"whitespace only", "   "},
	}
	seq := uint32(2)
	for _, tc := range invalid {
		r.HandlePacket(ChatEncodeChat(1, seq, tc.text), alice)
		seq++
		if got := llc1TestRelayedTexts(t, r, bob); len(got) != 0 {
			t.Fatalf("%s: relayed %q, want nothing", tc.name, got)
		}
	}
	if got := r.Stats().InvalidMessage; got != uint64(len(invalid)) {
		t.Fatalf("InvalidMessage = %d, want %d", got, len(invalid))
	}
	// Invalid messages must not stall the stream: the next valid
	// sequence number is delivered immediately.
	r.HandlePacket(ChatEncodeChat(1, seq, "porad to funguje"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"porad to funguje"})
}

func TestLLC1MessageLimit256Bytes(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	// Exactly 256 bytes of multibyte text (128 x 2-byte 'á') is fine.
	exact := strings.Repeat("á", 128)
	r.HandlePacket(ChatEncodeChat(1, 1, exact), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{exact})

	// 257 bytes is rejected, and does not stall the next message.
	r.HandlePacket(ChatEncodeChat(1, 2, strings.Repeat("a", 257)), alice)
	r.HandlePacket(ChatEncodeChat(1, 3, "po limitu"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"po limitu"})
	if got := r.Stats().InvalidMessage; got != 1 {
		t.Fatalf("InvalidMessage = %d, want 1", got)
	}
}

func TestLLC1RateLimit(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, func(c *ChatConfig) {
		c.RateBurst = 3
		c.RatePerSecond = 2 // one token per 500ms
	})
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	for seq := uint32(1); seq <= 5; seq++ {
		r.HandlePacket(ChatEncodeChat(1, seq, "spam"), alice)
	}
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"spam", "spam", "spam"})
	if got := r.Stats().RateLimited; got != 2 {
		t.Fatalf("RateLimited = %d, want 2", got)
	}

	// After 500ms one token is back; the rate-limited sequence
	// numbers were skipped, so seq 6 flows without a gap stall.
	clock.Advance(500 * time.Millisecond)
	r.HandlePacket(ChatEncodeChat(1, 6, "uz muzu"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"uz muzu"})

	// Bob's bucket is independent of Alice's.
	r.HandlePacket(ChatEncodeChat(2, 1, "bob muze"), bob)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, alice), []string{"bob muze"})
}

func TestLLC1TTLExpiryAndSlotReuse(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, nil) // default TTL 3s
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	// Bob stays alive via Ping; Alice goes silent.
	clock.Advance(2 * time.Second)
	r.HandlePacket(ChatEncodePing(2), bob)
	r.DrainOutbound(0)                     // discard pong
	clock.Advance(1500 * time.Millisecond) // Alice silent 3.5s, Bob 1.5s
	r.Tick()
	if got := r.PlayerCount(); got != 1 {
		t.Fatalf("PlayerCount after TTL = %d, want 1", got)
	}
	if got := r.Stats().ExpiredPlayers; got != 1 {
		t.Fatalf("ExpiredPlayers = %d, want 1", got)
	}

	// Expired Alice can no longer chat, but can re-llc1TestRegister (even
	// from a new endpoint, the old binding is gone).
	r.HandlePacket(ChatEncodeChat(1, 1, "jsem tu?"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), nil)
	llc1TestRegister(t, r, 1, llc1TestAddr("192.168.1.10", 40055))
	r.HandlePacket(ChatEncodeChat(1, 1, "zpet"), llc1TestAddr("192.168.1.10", 40055))
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"zpet"})
}

func TestLLC1MaxFourPlayers(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	for id := uint64(1); id <= 4; id++ {
		llc1TestRegister(t, r, id, llc1TestAddr("192.168.1.10", 40000+int(id)))
	}
	// Fifth player is refused with a Full ack...
	fifth := llc1TestAddr("192.168.1.10", 40005)
	r.HandlePacket(ChatEncodeRegister(5, true, true), fifth)
	out := r.DrainOutbound(0)
	if len(out) != 1 || llc1TestAckStatus(t, out[0].Packet) != ChatRegisterFull {
		t.Fatalf("fifth llc1TestRegister ack = %v, want one Full ack", out)
	}
	// ...and through the programmatic API.
	if err := r.RegisterPlayer(5, fifth, true); err != ErrChatFull {
		t.Fatalf("RegisterPlayer fifth err = %v, want ErrChatFull", err)
	}
	// A legacy player also occupies a slot.
	r.UnregisterPlayer(4)
	if err := r.RegisterPlayer(5, fifth, false); err != nil {
		t.Fatalf("RegisterPlayer legacy err = %v, want nil", err)
	}
	if err := r.RegisterPlayer(6, llc1TestAddr("192.168.1.10", 40006), true); err != ErrChatFull {
		t.Fatalf("RegisterPlayer sixth err = %v, want ErrChatFull", err)
	}
}

func TestLLC1LegacyClientGetsNothingAndCannotSend(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob, legacy := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002), llc1TestAddr("192.168.1.12", 40003)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)
	// Legacy client registered by main.go without LLC1 capability.
	if err := r.RegisterPlayer(3, legacy, false); err != nil {
		t.Fatalf("RegisterPlayer legacy: %v", err)
	}

	r.HandlePacket(ChatEncodeChat(1, 1, "jen pro LLC1"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"jen pro LLC1"})
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, legacy), nil)

	// Even if a legacy client somehow emits an LLC1 chat packet, it
	// is dropped.
	r.HandlePacket(ChatEncodeChat(3, 1, "legacy mluvi"), legacy)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), nil)
	if got := r.Stats().LegacyDrop; got != 1 {
		t.Fatalf("LegacyDrop = %d, want 1", got)
	}

	// Self-registration without the capability flag is acked as
	// legacy and likewise excluded.
	r2, _ := llc1TestNewTestRelay(t, nil)
	llc1TestRegister(t, r2, 1, alice)
	r2.HandlePacket(ChatEncodeRegister(3, false, true), legacy)
	out := r2.DrainOutbound(0)
	if len(out) != 1 || llc1TestAckStatus(t, out[0].Packet) != ChatRegisterLegacy {
		t.Fatalf("legacy llc1TestRegister ack = %v, want one Legacy ack", out)
	}
	r2.HandlePacket(ChatEncodeChat(1, 1, "ahoj"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r2, legacy), nil)
}

func TestLLC1SelfRegistrationDisabled(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, func(c *ChatConfig) { c.DisableSelfRegistration = true })
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)

	r.HandlePacket(ChatEncodeRegister(1, true, true), alice)
	if got := r.PlayerCount(); got != 0 {
		t.Fatalf("PlayerCount = %d, want 0 with self-registration off", got)
	}
	if out := r.DrainOutbound(0); len(out) != 0 {
		t.Fatalf("got %d outbound packets, want silence", len(out))
	}

	// Embedded registration still works and chat flows.
	if err := r.RegisterPlayer(1, alice, true); err != nil {
		t.Fatal(err)
	}
	if err := r.RegisterPlayer(2, bob, true); err != nil {
		t.Fatal(err)
	}
	r.HandlePacket(ChatEncodeChat(1, 1, "embedded"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"embedded"})
}

func TestLLC1MalformedPacketsDropped(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	good := ChatEncodeChat(1, 1, "ahoj")
	variants := map[string][]byte{}
	bad := append([]byte(nil), good...)
	bad[0] = 'X'
	variants["bad magic"] = bad
	bad = append([]byte(nil), good...)
	bad[4] = 2
	variants["bad version"] = bad
	bad = append([]byte(nil), good...)
	bad[7] = 1
	variants["reserved byte set"] = bad
	bad = append([]byte(nil), good...)
	binary.BigEndian.PutUint16(bad[20:22], 999)
	variants["payload length mismatch"] = bad
	variants["truncated"] = good[:10]
	variants["trailing garbage"] = append(append([]byte(nil), good...), 0x00)
	// Server-to-client packet type arriving from a client.
	variants["relay type from client"] = llc1Encode(llc1TypeChatRelay, llc1FlagSupportsLLC1, 1, 1, []byte("ahoj"))
	// Sequence 0 is never valid for chat.
	variants["seq zero"] = ChatEncodeChat(1, 0, "ahoj")

	for name, pkt := range variants {
		r.HandlePacket(pkt, alice)
		if got := llc1TestRelayedTexts(t, r, bob); len(got) != 0 {
			t.Fatalf("%s: relayed %q, want nothing", name, got)
		}
	}
	// None of it consumed Alice's sequence 1.
	r.HandlePacket(good, alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"ahoj"})
}

func TestLLC1LeaveAndPingPong(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)

	// Ping gets one Pong; an immediate second Ping is throttled.
	r.HandlePacket(ChatEncodePing(1), alice)
	r.HandlePacket(ChatEncodePing(1), alice)
	out := r.DrainOutbound(0)
	if len(out) != 1 || out[0].Packet[5] != llc1TypePong {
		t.Fatalf("pong count = %d, want exactly 1", len(out))
	}
	clock.Advance(300 * time.Millisecond)
	r.HandlePacket(ChatEncodePing(1), alice)
	if out := r.DrainOutbound(0); len(out) != 1 {
		t.Fatalf("pong after throttle window = %d, want 1", len(out))
	}

	// Spoofed Leave does not remove Alice; her own Leave does.
	r.HandlePacket(ChatEncodeLeave(1), bob)
	if got := r.PlayerCount(); got != 2 {
		t.Fatalf("PlayerCount after spoofed leave = %d, want 2", got)
	}
	r.HandlePacket(ChatEncodeLeave(1), alice)
	if got := r.PlayerCount(); got != 1 {
		t.Fatalf("PlayerCount after leave = %d, want 1", got)
	}
	r.HandlePacket(ChatEncodeChat(1, 1, "po odchodu"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), nil)
}

func TestLLC1QueueBoundAndExpiry(t *testing.T) {
	r, clock := llc1TestNewTestRelay(t, func(c *ChatConfig) {
		c.QueueSize = 2
		c.MessageExpiry = time.Second
	})
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	// Register programmatically so acks do not fill the queue.
	if err := r.RegisterPlayer(1, alice, true); err != nil {
		t.Fatal(err)
	}
	if err := r.RegisterPlayer(2, bob, true); err != nil {
		t.Fatal(err)
	}

	// Three messages, queue holds two: the oldest is dropped.
	for seq := uint32(1); seq <= 3; seq++ {
		r.HandlePacket(ChatEncodeChat(1, seq, string(rune('a'+seq-1))), alice)
	}
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"b", "c"})
	if got := r.Stats().QueueDropped; got != 1 {
		t.Fatalf("QueueDropped = %d, want 1", got)
	}

	// Queued packets expire instead of being delivered stale.
	r.HandlePacket(ChatEncodeChat(1, 4, "stara"), alice)
	clock.Advance(2 * time.Second)
	// Keep both players inside their TTL for the drain check.
	r.TouchPlayer(1)
	r.TouchPlayer(2)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), nil)
}

func TestLLC1SequenceResetOnReregister(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	llc1TestRegister(t, r, 1, alice)
	llc1TestRegister(t, r, 2, bob)
	r.HandlePacket(ChatEncodeChat(1, 1, "prvni session"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"prvni session"})

	// Client restarts, re-registers from the same endpoint with the
	// reset flag, and its sequence starts at 1 again.
	r.HandlePacket(ChatEncodeRegister(1, true, true), alice)
	r.DrainOutbound(0) // ack
	r.HandlePacket(ChatEncodeChat(1, 1, "druha session"), alice)
	llc1TestWantTexts(t, llc1TestRelayedTexts(t, r, bob), []string{"druha session"})
}

func TestLLC1PacketLayout(t *testing.T) {
	// Hand-built expectation for the byte-level format in README.md.
	pkt := ChatEncodeChat(0x0102030405060708, 0x0a0b0c0d, "hi")
	want := []byte{
		'L', 'L', 'C', '1', // magic
		1,                      // version
		3,                      // type = Chat
		1,                      // flags = supports LLC1
		0,                      // reserved
		1, 2, 3, 4, 5, 6, 7, 8, // player id
		0x0a, 0x0b, 0x0c, 0x0d, // sequence
		0, 2, // payload length
		0, 0, // reserved
		'h', 'i',
	}
	if !bytes.Equal(pkt, want) {
		t.Fatalf("packet layout = % x, want % x", pkt, want)
	}
}

// llc1TestFakeTransport records flushed packets.
type llc1TestFakeTransport struct{ sent []ChatOutbound }

func (f *llc1TestFakeTransport) WriteToUDP(b []byte, llc1TestAddr *net.UDPAddr) (int, error) {
	f.sent = append(f.sent, ChatOutbound{To: llc1TestAddr, Packet: append([]byte(nil), b...)})
	return len(b), nil
}

func TestLLC1TransportFlush(t *testing.T) {
	r, _ := llc1TestNewTestRelay(t, nil)
	transport := &llc1TestFakeTransport{}
	r.SetTransport(transport)
	alice, bob := llc1TestAddr("192.168.1.10", 40001), llc1TestAddr("192.168.1.11", 40002)
	r.HandlePacket(ChatEncodeRegister(1, true, true), alice)
	r.HandlePacket(ChatEncodeRegister(2, true, true), bob)
	r.HandlePacket(ChatEncodeChat(1, 1, "pres transport"), alice)

	// 2 acks + 1 relay, nothing left in the queue.
	if len(transport.sent) != 3 {
		t.Fatalf("transport sent %d packets, want 3", len(transport.sent))
	}
	last := transport.sent[2]
	if !llc1EndpointEqual(last.To, bob) || string(last.Packet[ChatHeaderSize:]) != "pres transport" {
		t.Fatalf("relayed packet = %q to %v, want text to bob", last.Packet[ChatHeaderSize:], last.To)
	}
	if out := r.DrainOutbound(0); len(out) != 0 {
		t.Fatalf("queue not empty after flush: %d packets", len(out))
	}
}

// TestUDPEndToEnd exercises the real socket path on loopback with an
// ephemeral port (the production default is 27890).
func TestLLC1UDPEndToEnd(t *testing.T) {

	// Some sandboxes silently drop loopback UDP; probe first and skip
	// there instead of failing. On a normal machine the probe passes
	// and the full test below runs.
	probeSrv, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.ParseIP("127.0.0.1")})
	if err != nil {
		t.Skipf("loopback UDP unavailable: %v", err)
	}
	defer probeSrv.Close()
	go func() {
		buf := make([]byte, 64)
		if n, from, err := probeSrv.ReadFromUDP(buf); err == nil {
			probeSrv.WriteToUDP(buf[:n], from)
		}
	}()
	probeCli, err := net.DialUDP("udp", nil, probeSrv.LocalAddr().(*net.UDPAddr))
	if err != nil {
		t.Skipf("loopback UDP unavailable: %v", err)
	}
	defer probeCli.Close()
	probeCli.SetReadDeadline(time.Now().Add(500 * time.Millisecond))
	if _, err := probeCli.Write([]byte("probe")); err != nil {
		t.Skipf("loopback UDP unavailable: %v", err)
	}
	if _, err := probeCli.Read(make([]byte, 64)); err != nil {
		t.Skipf("loopback UDP does not deliver in this environment: %v", err)
	}

	relay := NewChatRelay(ChatConfig{Addr: "127.0.0.1:0"})
	conn, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.ParseIP("127.0.0.1")})
	if err != nil {
		t.Fatal(err)
	}
	go relay.ServeConn(conn)
	defer relay.Close()
	serverAddr := conn.LocalAddr().(*net.UDPAddr)

	dial := func() *net.UDPConn {
		c, err := net.DialUDP("udp", nil, serverAddr)
		if err != nil {
			t.Fatal(err)
		}
		c.SetReadDeadline(time.Now().Add(2 * time.Second))
		t.Cleanup(func() { c.Close() })
		return c
	}
	alice, bob := dial(), dial()

	send := func(c *net.UDPConn, pkt []byte) {
		if _, err := c.Write(pkt); err != nil {
			t.Fatal(err)
		}
	}
	recv := func(c *net.UDPConn) []byte {
		buf := make([]byte, 512)
		n, err := c.Read(buf)
		if err != nil {
			t.Fatal(err)
		}
		return buf[:n]
	}

	send(alice, ChatEncodeRegister(1, true, true))
	if status := llc1TestAckStatus(t, recv(alice)); status != ChatRegisterOK {
		t.Fatalf("alice ack status %d, want OK", status)
	}
	send(bob, ChatEncodeRegister(2, true, true))
	if status := llc1TestAckStatus(t, recv(bob)); status != ChatRegisterOK {
		t.Fatalf("bob ack status %d, want OK", status)
	}
	send(alice, ChatEncodeChat(1, 1, "pres UDP"))
	pkt := recv(bob)
	if pkt[5] != llc1TypeChatRelay || string(pkt[ChatHeaderSize:]) != "pres UDP" {
		t.Fatalf("bob received % x, want ChatRelay %q", pkt, "pres UDP")
	}
}

