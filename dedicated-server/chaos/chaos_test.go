package chaos

import (
	"bytes"
	"errors"
	"fmt"
	"net"
	"sort"
	"sync"
	"testing"
	"time"
)

var t0 = time.Unix(1_700_000_000, 0)

func mustEngine(t *testing.T, cfg Config) *Engine {
	t.Helper()
	e, err := NewEngine(cfg)
	if err != nil {
		t.Fatalf("NewEngine(%+v): %v", cfg, err)
	}
	return e
}

// runScenario drives an engine through a fixed fake-clock script and
// returns a comparable transcript of deliveries.
func runScenario(t *testing.T, cfg Config) ([]string, Stats) {
	t.Helper()
	e := mustEngine(t, cfg)
	var out []string
	now := t0
	for i := 0; i < 60; i++ {
		flow := i % 2
		payload := []byte(fmt.Sprintf("pkt-%d", i))
		if err := e.Submit(flow, payload, now); err != nil {
			t.Fatalf("Submit %d: %v", i, err)
		}
		now = now.Add(7 * time.Millisecond)
		for _, d := range e.Poll(now) {
			out = append(out, fmt.Sprintf("f%d s%d %s @%dms", d.Flow, d.Seq, d.Payload,
				d.DeliverAt.Sub(t0)/time.Millisecond))
		}
	}
	e.FlushReorder(now)
	for _, d := range e.Poll(now.Add(time.Hour)) {
		out = append(out, fmt.Sprintf("f%d s%d %s @%dms", d.Flow, d.Seq, d.Payload,
			d.DeliverAt.Sub(t0)/time.Millisecond))
	}
	st := e.Stats()
	out = append(out, fmt.Sprintf("stats %+v", st))
	return out, st
}

func TestDeterminismSameSeed(t *testing.T) {
	cfg := Config{
		Seed:                 42,
		LossProbability:      0.2,
		DuplicateProbability: 0.3,
		MinDelay:             5 * time.Millisecond,
		MaxDelay:             80 * time.Millisecond,
		Jitter:               20 * time.Millisecond,
		ReorderWindow:        4,
		ReorderHold:          30 * time.Millisecond,
	}
	a, st := runScenario(t, cfg)
	b, _ := runScenario(t, cfg)
	if len(a) != len(b) {
		t.Fatalf("transcript lengths differ: %d vs %d", len(a), len(b))
	}
	for i := range a {
		if a[i] != b[i] {
			t.Fatalf("transcript differs at %d:\n%s\n%s", i, a[i], b[i])
		}
	}
	// The scenario must actually exercise loss, duplication and reorder,
	// otherwise the equality above proves little.
	if st.Lost == 0 || st.DuplicateCopies == 0 || st.ReorderedDeliveries == 0 {
		t.Fatalf("scenario did not exercise impairment: %+v", st)
	}
}

func TestDifferentSeedDiffers(t *testing.T) {
	base := Config{
		LossProbability:      0.3,
		DuplicateProbability: 0.3,
		MinDelay:             0,
		MaxDelay:             100 * time.Millisecond,
		ReorderWindow:        5,
	}
	a, _ := runScenario(t, func() Config { c := base; c.Seed = 1; return c }())
	b, _ := runScenario(t, func() Config { c := base; c.Seed = 2; return c }())
	same := len(a) == len(b)
	if same {
		for i := range a {
			if a[i] != b[i] {
				same = false
				break
			}
		}
	}
	if same {
		t.Fatalf("different seeds produced identical transcripts")
	}
}

func TestLossAllAndNone(t *testing.T) {
	e := mustEngine(t, Config{Seed: 7, LossProbability: 1})
	for i := 0; i < 10; i++ {
		if err := e.Submit(0, []byte("x"), t0); err != nil {
			t.Fatalf("Submit: %v", err)
		}
	}
	if got := e.Poll(t0.Add(time.Hour)); len(got) != 0 {
		t.Fatalf("loss=1 delivered %d packets", len(got))
	}
	if st := e.Stats(); st.Lost != 10 || st.Accepted != 0 || st.Delivered != 0 {
		t.Fatalf("stats = %+v", st)
	}

	e = mustEngine(t, Config{Seed: 7, LossProbability: 0})
	for i := 0; i < 10; i++ {
		_ = e.Submit(0, []byte("x"), t0)
	}
	if got := e.Poll(t0); len(got) != 10 {
		t.Fatalf("loss=0, no delay: delivered %d, want 10", len(got))
	}
}

func TestDuplication(t *testing.T) {
	e := mustEngine(t, Config{Seed: 9, DuplicateProbability: 1})
	for i := 0; i < 5; i++ {
		_ = e.Submit(0, []byte{byte(i)}, t0)
	}
	got := e.Poll(t0)
	if len(got) != 10 {
		t.Fatalf("dup=1 delivered %d copies, want 10", len(got))
	}
	bySeq := map[uint64]int{}
	for _, d := range got {
		bySeq[d.Seq]++
		if d.Payload[0] != byte(d.Seq-1) {
			t.Fatalf("seq %d carries payload %d", d.Seq, d.Payload[0])
		}
	}
	for seq, n := range bySeq {
		if n != 2 {
			t.Fatalf("seq %d delivered %d times, want 2", seq, n)
		}
	}
	if st := e.Stats(); st.DuplicateCopies != 5 || st.ReorderedDeliveries != 0 {
		t.Fatalf("stats = %+v", st)
	}
}

func TestDelayBoundsFakeClock(t *testing.T) {
	cfg := Config{
		Seed:     3,
		MinDelay: 50 * time.Millisecond,
		MaxDelay: 100 * time.Millisecond,
		Jitter:   25 * time.Millisecond,
	}
	e := mustEngine(t, cfg)
	for i := 0; i < 50; i++ {
		_ = e.Submit(0, []byte("x"), t0)
	}
	if got := e.Poll(t0.Add(49 * time.Millisecond)); len(got) != 0 {
		t.Fatalf("delivered %d packets before MinDelay", len(got))
	}
	got := e.Poll(t0.Add(125 * time.Millisecond))
	if len(got) != 50 {
		t.Fatalf("delivered %d by MaxDelay+Jitter, want 50", len(got))
	}
	for _, d := range got {
		delay := d.DeliverAt.Sub(d.SubmittedAt)
		if delay < cfg.MinDelay || delay > cfg.MaxDelay+cfg.Jitter {
			t.Fatalf("delay %v outside [%v,%v]", delay, cfg.MinDelay, cfg.MaxDelay+cfg.Jitter)
		}
	}
}

func TestReorderWindowPermutation(t *testing.T) {
	const window = 8
	e := mustEngine(t, Config{Seed: 1234, ReorderWindow: window, ReorderHold: time.Hour})
	for i := 0; i < window; i++ {
		_ = e.Submit(0, []byte{byte(i)}, t0)
	}
	got := e.Poll(t0)
	if len(got) != window {
		t.Fatalf("delivered %d, want %d", len(got), window)
	}
	seqs := make([]int, 0, window)
	identity := true
	for i, d := range got {
		seqs = append(seqs, int(d.Seq))
		if int(d.Seq) != i+1 {
			identity = false
		}
		if d.Payload[0] != byte(d.Seq-1) {
			t.Fatalf("payload/seq mismatch: seq %d payload %d", d.Seq, d.Payload[0])
		}
	}
	sorted := append([]int(nil), seqs...)
	sort.Ints(sorted)
	for i, s := range sorted {
		if s != i+1 {
			t.Fatalf("deliveries are not a permutation of 1..%d: %v", window, seqs)
		}
	}
	if identity {
		t.Fatalf("seed 1234 unexpectedly delivered in order; pick another seed")
	}
	if st := e.Stats(); st.ReorderedDeliveries == 0 {
		t.Fatalf("expected ReorderedDeliveries > 0, stats = %+v", st)
	}
}

func TestReorderHoldAndFlush(t *testing.T) {
	e := mustEngine(t, Config{Seed: 5, ReorderWindow: 10, ReorderHold: 40 * time.Millisecond})
	_ = e.Submit(0, []byte("a"), t0)
	_ = e.Submit(0, []byte("b"), t0.Add(10*time.Millisecond))
	if got := e.Poll(t0.Add(39 * time.Millisecond)); len(got) != 0 {
		t.Fatalf("released %d packets before ReorderHold", len(got))
	}
	if got := e.Poll(t0.Add(40 * time.Millisecond)); len(got) != 2 {
		t.Fatalf("released %d at ReorderHold, want 2", len(got))
	}

	// FlushReorder releases immediately regardless of hold.
	_ = e.Submit(0, []byte("c"), t0.Add(time.Second))
	e.FlushReorder(t0.Add(time.Second))
	if got := e.Poll(t0.Add(time.Second)); len(got) != 1 {
		t.Fatalf("after flush delivered %d, want 1", len(got))
	}
}

func TestQueueLimit(t *testing.T) {
	e := mustEngine(t, Config{Seed: 1, MaxQueue: 3, MinDelay: time.Hour, MaxDelay: time.Hour})
	for i := 0; i < 3; i++ {
		if err := e.Submit(0, []byte("x"), t0); err != nil {
			t.Fatalf("Submit %d: %v", i, err)
		}
	}
	if err := e.Submit(0, []byte("x"), t0); !errors.Is(err, ErrQueueFull) {
		t.Fatalf("4th Submit err = %v, want ErrQueueFull", err)
	}
	if st := e.Stats(); st.QueueFullDropped != 1 || st.Queued != 3 {
		t.Fatalf("stats = %+v", st)
	}
	// Draining frees capacity again.
	_ = e.Poll(t0.Add(2 * time.Hour))
	if err := e.Submit(0, []byte("x"), t0.Add(2*time.Hour)); err != nil {
		t.Fatalf("Submit after drain: %v", err)
	}

	// Duplicates count against the queue all-or-nothing.
	e = mustEngine(t, Config{Seed: 1, MaxQueue: 3, DuplicateProbability: 1,
		MinDelay: time.Hour, MaxDelay: time.Hour})
	_ = e.Submit(0, []byte("x"), t0) // 2 copies queued
	if err := e.Submit(0, []byte("x"), t0); !errors.Is(err, ErrQueueFull) {
		t.Fatalf("duplicating Submit err = %v, want ErrQueueFull", err)
	}
	if st := e.Stats(); st.Queued != 2 || st.Accepted != 1 {
		t.Fatalf("stats = %+v", st)
	}
}

func TestOversizedAndInvalidFlow(t *testing.T) {
	e := mustEngine(t, Config{Seed: 1, MaxPacketBytes: 4})
	if err := e.Submit(0, []byte("12345"), t0); !errors.Is(err, ErrPacketTooLarge) {
		t.Fatalf("err = %v, want ErrPacketTooLarge", err)
	}
	if err := e.Submit(-1, []byte("x"), t0); !errors.Is(err, ErrInvalidFlow) {
		t.Fatalf("err = %v, want ErrInvalidFlow", err)
	}
	if st := e.Stats(); st.OversizedDropped != 1 {
		t.Fatalf("stats = %+v", st)
	}
}

func TestPayloadCopied(t *testing.T) {
	e := mustEngine(t, Config{Seed: 1, MinDelay: time.Second, MaxDelay: time.Second})
	buf := []byte("abc")
	_ = e.Submit(0, buf, t0)
	buf[0] = 'z'
	got := e.Poll(t0.Add(time.Second))
	if len(got) != 1 || string(got[0].Payload) != "abc" {
		t.Fatalf("payload mutated through caller buffer: %q", got[0].Payload)
	}
}

func TestConfigValidation(t *testing.T) {
	bad := []Config{
		{LossProbability: -0.1},
		{LossProbability: 1.1},
		{DuplicateProbability: 2},
		{MinDelay: -time.Second},
		{MinDelay: 2 * time.Second, MaxDelay: time.Second},
		{Jitter: -time.Millisecond},
		{ReorderWindow: -1},
		{ReorderHold: -time.Millisecond},
		{MaxQueue: -1},
		{MaxPacketBytes: -1},
	}
	for i, cfg := range bad {
		if _, err := NewEngine(cfg); !errors.Is(err, ErrInvalidConfig) {
			t.Errorf("bad config %d (%+v): err = %v, want ErrInvalidConfig", i, cfg, err)
		}
	}
	if _, err := NewEngine(Config{}); err != nil {
		t.Errorf("zero config rejected: %v", err)
	}
}

func TestProxyConfigValidation(t *testing.T) {
	good := ProxyConfig{
		RelayAddr:         "127.0.0.1:27890",
		ClientListenAddrs: []string{"127.0.0.1:27891", "127.0.0.1:27892"},
	}
	if err := good.Validate(); err != nil {
		t.Fatalf("good config rejected: %v", err)
	}
	// IPv6 loopback is fine too.
	v6 := good
	v6.RelayAddr = "[::1]:27890"
	v6.ClientListenAddrs = []string{"[::1]:27891"}
	if err := v6.Validate(); err != nil {
		t.Fatalf("IPv6 loopback rejected: %v", err)
	}

	cases := []struct {
		name string
		mut  func(*ProxyConfig)
		want error
	}{
		{"public relay", func(c *ProxyConfig) { c.RelayAddr = "8.8.8.8:27890" }, ErrNotLoopback},
		{"lan relay", func(c *ProxyConfig) { c.RelayAddr = "192.168.1.10:27890" }, ErrNotLoopback},
		{"unspecified relay", func(c *ProxyConfig) { c.RelayAddr = "0.0.0.0:27890" }, ErrNotLoopback},
		{"broadcast relay", func(c *ProxyConfig) { c.RelayAddr = "255.255.255.255:27890" }, ErrNotLoopback},
		{"multicast relay", func(c *ProxyConfig) { c.RelayAddr = "224.0.0.1:27890" }, ErrNotLoopback},
		{"hostname relay", func(c *ProxyConfig) { c.RelayAddr = "localhost:27890" }, ErrInvalidAddress},
		{"relay port 0", func(c *ProxyConfig) { c.RelayAddr = "127.0.0.1:0" }, ErrInvalidAddress},
		{"client port 0", func(c *ProxyConfig) {
			c.ClientListenAddrs = []string{"127.0.0.1:0"}
		}, ErrInvalidAddress},
		{"public client", func(c *ProxyConfig) {
			c.ClientListenAddrs = []string{"203.0.113.7:27891"}
		}, ErrNotLoopback},
		{"no clients", func(c *ProxyConfig) { c.ClientListenAddrs = nil }, ErrNoClients},
		{"three clients", func(c *ProxyConfig) {
			c.ClientListenAddrs = []string{"127.0.0.1:1", "127.0.0.1:2", "127.0.0.1:3"}
		}, ErrTooManyClients},
		{"duplicate listen", func(c *ProxyConfig) {
			c.ClientListenAddrs = []string{"127.0.0.1:27891", "127.0.0.1:27891"}
		}, ErrDuplicateListen},
		{"bad engine", func(c *ProxyConfig) { c.Engine.LossProbability = 2 }, ErrInvalidConfig},
		{"missing port", func(c *ProxyConfig) { c.RelayAddr = "127.0.0.1" }, ErrInvalidAddress},
		{"port too big", func(c *ProxyConfig) { c.RelayAddr = "127.0.0.1:70000" }, ErrInvalidAddress},
	}
	for _, tc := range cases {
		cfg := good
		cfg.ClientListenAddrs = append([]string(nil), good.ClientListenAddrs...)
		tc.mut(&cfg)
		if err := cfg.Validate(); !errors.Is(err, tc.want) {
			t.Errorf("%s: err = %v, want %v", tc.name, err, tc.want)
		}
		if _, err := NewProxy(cfg); !errors.Is(err, tc.want) {
			t.Errorf("%s: NewProxy err = %v, want %v", tc.name, err, tc.want)
		}
	}

	// Port 0 is allowed only with the explicit test opt-in, and never
	// for the relay.
	eph := good
	eph.AllowEphemeralPorts = true
	eph.ClientListenAddrs = []string{"127.0.0.1:0", "127.0.0.1:0"}
	if err := eph.Validate(); err != nil {
		t.Errorf("ephemeral client ports rejected: %v", err)
	}
	eph.RelayAddr = "127.0.0.1:0"
	if err := eph.Validate(); !errors.Is(err, ErrInvalidAddress) {
		t.Errorf("ephemeral relay port: err = %v, want ErrInvalidAddress", err)
	}
}

func TestConcurrentSubmitPoll(t *testing.T) {
	e := mustEngine(t, Config{
		Seed:                 11,
		LossProbability:      0.1,
		DuplicateProbability: 0.1,
		MaxDelay:             10 * time.Millisecond,
		ReorderWindow:        4,
		MaxQueue:             100000,
	})
	var wg sync.WaitGroup
	for g := 0; g < 4; g++ {
		wg.Add(1)
		go func(flow int) {
			defer wg.Done()
			for i := 0; i < 250; i++ {
				_ = e.Submit(flow, []byte("x"), t0)
			}
		}(g)
	}
	wg.Add(1)
	go func() {
		defer wg.Done()
		for i := 0; i < 100; i++ {
			_ = e.Poll(t0.Add(time.Duration(i) * time.Millisecond))
			_ = e.Stats()
		}
	}()
	wg.Wait()
	e.FlushReorder(t0.Add(time.Hour))
	_ = e.Poll(t0.Add(2 * time.Hour))
	st := e.Stats()
	if st.Submitted != 1000 {
		t.Fatalf("Submitted = %d, want 1000", st.Submitted)
	}
	if st.Accepted+st.Lost+st.QueueFullDropped != st.Submitted {
		t.Fatalf("accounting mismatch: %+v", st)
	}
	if st.Delivered != st.Accepted+st.DuplicateCopies {
		t.Fatalf("delivered %d, want accepted+duplicates %d", st.Delivered, st.Accepted+st.DuplicateCopies)
	}
	if st.Queued != 0 || st.PendingReorder != 0 {
		t.Fatalf("engine not drained: %+v", st)
	}
}

// probeLoopbackUDP reports whether this environment actually delivers
// UDP over loopback in both directions. Some sandboxes deliver one way
// only or silently drop it; the real-socket tests skip there instead of
// failing. The probe is a full echo round trip, not just a one-way send.
func probeLoopbackUDP() bool {
	server, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.ParseIP("127.0.0.1")})
	if err != nil {
		return false
	}
	defer server.Close()
	go func() {
		buf := make([]byte, 16)
		n, src, err := server.ReadFromUDP(buf)
		if err == nil {
			_, _ = server.WriteToUDP(buf[:n], src)
		}
	}()
	client, err := net.DialUDP("udp", nil, server.LocalAddr().(*net.UDPAddr))
	if err != nil {
		return false
	}
	defer client.Close()
	if _, err := client.Write([]byte("probe")); err != nil {
		return false
	}
	buf := make([]byte, 16)
	_ = client.SetReadDeadline(time.Now().Add(300 * time.Millisecond))
	n, err := client.Read(buf)
	return err == nil && string(buf[:n]) == "probe"
}

func TestProxyLoopbackEcho(t *testing.T) {
	if !probeLoopbackUDP() {
		t.Skip("environment does not deliver UDP over loopback")
	}
	// Echo "relay" on an ephemeral loopback port.
	relay, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.ParseIP("127.0.0.1")})
	if err != nil {
		t.Fatalf("relay listen: %v", err)
	}
	defer relay.Close()
	go func() {
		buf := make([]byte, 65535)
		for {
			n, src, err := relay.ReadFromUDP(buf)
			if err != nil {
				return
			}
			_, _ = relay.WriteToUDP(buf[:n], src)
		}
	}()

	proxy, err := NewProxy(ProxyConfig{
		Engine:              Config{Seed: 1}, // pass-through
		RelayAddr:           relay.LocalAddr().String(),
		ClientListenAddrs:   []string{"127.0.0.1:0", "127.0.0.1:0"},
		AllowEphemeralPorts: true,
	})
	if err != nil {
		t.Fatalf("NewProxy: %v", err)
	}
	if err := proxy.Start(); err != nil {
		t.Fatalf("Start: %v", err)
	}
	defer proxy.Close()
	if err := proxy.Start(); !errors.Is(err, ErrAlreadyStarted) {
		t.Fatalf("second Start err = %v, want ErrAlreadyStarted", err)
	}

	for i := 0; i < 2; i++ {
		addr, err := proxy.ClientAddr(i)
		if err != nil {
			t.Fatalf("ClientAddr(%d): %v", i, err)
		}
		client, err := net.DialUDP("udp", nil, addr)
		if err != nil {
			t.Fatalf("client dial: %v", err)
		}
		msg := []byte(fmt.Sprintf("hello-%d", i))
		if _, err := client.Write(msg); err != nil {
			t.Fatalf("client write: %v", err)
		}
		buf := make([]byte, 64)
		_ = client.SetReadDeadline(time.Now().Add(2 * time.Second))
		n, err := client.Read(buf)
		if err != nil {
			t.Fatalf("client %d read: %v", i, err)
		}
		if !bytes.Equal(buf[:n], msg) {
			t.Fatalf("client %d echo = %q, want %q", i, buf[:n], msg)
		}
		client.Close()
	}

	es, ps := proxy.Stats()
	if es.Submitted != 4 || es.Delivered != 4 || es.Lost != 0 {
		t.Fatalf("engine stats = %+v", es)
	}
	if ps.ForwardedToRelay != 2 || ps.ForwardedToClients != 2 {
		t.Fatalf("proxy stats = %+v", ps)
	}
	if err := proxy.Close(); err != nil {
		t.Fatalf("Close: %v", err)
	}
	if err := proxy.Close(); err != nil {
		t.Fatalf("second Close: %v", err)
	}
}

func TestProxyLoopbackTotalLoss(t *testing.T) {
	if !probeLoopbackUDP() {
		t.Skip("environment does not deliver UDP over loopback")
	}
	relay, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.ParseIP("127.0.0.1")})
	if err != nil {
		t.Fatalf("relay listen: %v", err)
	}
	defer relay.Close()
	received := make(chan struct{}, 1)
	go func() {
		buf := make([]byte, 64)
		if _, _, err := relay.ReadFromUDP(buf); err == nil {
			received <- struct{}{}
		}
	}()

	proxy, err := NewProxy(ProxyConfig{
		Engine:              Config{Seed: 1, LossProbability: 1},
		RelayAddr:           relay.LocalAddr().String(),
		ClientListenAddrs:   []string{"127.0.0.1:0"},
		AllowEphemeralPorts: true,
	})
	if err != nil {
		t.Fatalf("NewProxy: %v", err)
	}
	if err := proxy.Start(); err != nil {
		t.Fatalf("Start: %v", err)
	}
	defer proxy.Close()

	addr, _ := proxy.ClientAddr(0)
	client, err := net.DialUDP("udp", nil, addr)
	if err != nil {
		t.Fatalf("client dial: %v", err)
	}
	defer client.Close()
	for i := 0; i < 5; i++ {
		_, _ = client.Write([]byte("gone"))
	}
	select {
	case <-received:
		t.Fatal("relay received a packet despite LossProbability=1")
	case <-time.After(300 * time.Millisecond):
	}
	// Give the proxy a moment to count the submissions, then check.
	deadline := time.Now().Add(2 * time.Second)
	for {
		es, _ := proxy.Stats()
		if es.Submitted == 5 {
			if es.Lost != 5 || es.Delivered != 0 {
				t.Fatalf("engine stats = %+v", es)
			}
			break
		}
		if time.Now().After(deadline) {
			t.Fatalf("proxy counted %d submissions, want 5", es.Submitted)
		}
		time.Sleep(5 * time.Millisecond)
	}
}
