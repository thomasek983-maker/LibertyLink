// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"testing"
	"time"

	"libertylink/dedicated-server/chaos"
)

// Fully deterministic test: explicit submit/poll sequence and fake clock.
// Datagram duplication/reordering and stale old epochs must not grant rights
// after an accepted revocation. A fixture retries controls, not scores.
func TestChaosACLControlledSequence(t *testing.T) {
	base := time.Unix(1000, 0)
	seed := uint64(0x5EED)
	e, err := chaos.NewEngine(chaos.Config{Seed: seed, DuplicateProbability: 1, ReorderWindow: 3, ReorderHold: 15 * time.Millisecond, MaxDelay: 10 * time.Millisecond, MaxQueue: 64})
	if err != nil {
		t.Fatal(err)
	}
	ah := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}
	ag := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1002}
	host, guest := ah.String(), ag.String()
	peers := map[string]nativePeer{host: {id: 1, address: ah, seen: base}, guest: {id: 2, address: ag, seen: base}}
	h := storyHost{id: 1, endpoint: host, epoch: 1, seen: base}
	var a hostPermissions
	now := base
	deliver := func(d chaos.Delivery) {
		t.Helper()
		now = now.Add(100 * time.Millisecond)
		h.seen = now
		for k, p := range peers {
			p.seen = now
			peers[k] = p
		}
		req, ok := parseACL(d.Payload)
		if !ok {
			t.Fatal("valid test ACL payload corrupted")
		}
		key := host
		if d.Flow == 2 {
			key = guest
		}
		a.apply(h, peers, key, req, false, now)
	}
	// A grant, then revocation, then duplicated older grant with the same
	// lower sequence. Seeded buffer reorders independently of fake clock.
	for _, q := range [][]byte{aclSample(1, 1, 1, aclSetPlayer, aclAll, 2), aclSample(1, 2, 1, aclSetPlayer, 0, 2), aclSample(1, 1, 1, aclSetPlayer, aclAll, 2)} {
		if err = e.Submit(0, q, base); err != nil {
			t.Fatal(err)
		}
	}
	e.FlushReorder(base)
	now = base.Add(time.Second)
	for _, d := range e.Poll(now) {
		deliver(d)
	}
	if a.effective(2) != 0 {
		t.Fatal("stale grant resurrected", seed)
	}
	// Repeat old request from wrong source and then high sequence old-epoch
	// request after host's story epoch transitions. Neither can grant rights.
	h.epoch = 2
	h.active = true
	a.sync(h, peers, false, now)
	if err = e.Submit(2, aclSample(1, 99, 2, aclSetPlayer, aclAll, 2), now); err != nil {
		t.Fatal(err)
	}
	if err = e.Submit(0, aclSample(1, 3, 1, aclSetPlayer, aclAll, 2), now); err != nil {
		t.Fatal(err)
	}
	e.FlushReorder(now)
	now = now.Add(time.Second)
	for _, d := range e.Poll(now) {
		deliver(d)
	}
	if a.effective(2) != 0 {
		t.Fatal("mission/endpoint old packet revived grant")
	}
	h.active = false
	h.epoch = 3
	a.sync(h, peers, false, now)
	if a.effective(2) != 0 {
		t.Fatal("old epoch grant survived")
	}
	// Loss profile: explicit controlled retries of a new epoch grant and
	// revoke. Delivery fates reproducible for this exact seed/sequence.
	lossy, err := chaos.NewEngine(chaos.Config{Seed: seed, LossProbability: .25, DuplicateProbability: .5, MaxDelay: 10 * time.Millisecond, MaxQueue: 128})
	if err != nil {
		t.Fatal(err)
	}
	for i := uint32(4); i < 24; i++ {
		if err = lossy.Submit(0, aclSample(1, i, 3, aclSetPlayer, aclHeal, 2), now); err != nil {
			t.Fatal(err)
		}
		now = now.Add(time.Second)
		for _, d := range lossy.Poll(now) {
			deliver(d)
		}
	}
	if a.effective(2) != aclHeal {
		t.Fatal("bounded control retries failed")
	}
	for i := uint32(24); i < 44; i++ {
		if err = lossy.Submit(0, aclSample(1, i, 3, aclSetPlayer, 0, 2), now); err != nil {
			t.Fatal(err)
		}
		now = now.Add(time.Second)
		for _, d := range lossy.Poll(now) {
			deliver(d)
		}
	}
	if a.effective(2) != 0 {
		t.Fatal("bounded revocation retries failed")
	}
	st := lossy.Stats()
	if st.Lost == 0 || st.DuplicateCopies == 0 || st.Delivered == 0 {
		t.Fatal("fault profile did not exercise losses/duplicates", st)
	}
	if e.Stats().ReorderedDeliveries == 0 {
		t.Fatal("seed did not exercise reordering")
	}
	// Restore one valid grant before expiry so the regression proves an
	// actually nonzero permission is removed, not merely a pre-denied value.
	for i := uint32(44); i < 64; i++ {
		if err = lossy.Submit(0, aclSample(1, i, 3, aclSetPlayer, aclHeal, 2), now); err != nil {
			t.Fatal(err)
		}
		now = now.Add(time.Second)
		for _, d := range lossy.Poll(now) {
			deliver(d)
		}
	}
	if a.effective(2) != aclHeal {
		t.Fatal("pre-expiry grant not installed")
	}
	// Expire the original host and transfer to new endpoint/epoch. Old
	// endpoint cannot restore its grants after ownership has changed.
	now = now.Add(nativeTTL + time.Second)
	delete(peers, host)
	p := peers[guest]
	p.seen = now
	peers[guest] = p
	h = storyHost{id: 2, endpoint: guest, epoch: 4, seen: now}
	a.sync(h, peers, false, now)
	old, _ := parseACL(aclSample(1, 100, 3, aclSetDefault, aclAll, 0))
	if a.apply(h, peers, host, old, false, now) || a.effective(2) != 0 {
		t.Fatal("expired host restored grant")
	}
}

// Actual native test fixture is opt-in and test-only. It uses two dedicated
// ephemeral loopback listeners and an isolated relay, never a game or existing
// online endpoint. The wall-clock packet order is scheduling-dependent;
// only the controlled fake-clock test above promises exact replay.
func TestChaosNativeACLFixture(t *testing.T) {
	exe := os.Getenv("LLMP_CHAOS_NATIVE_FIXTURE")
	if exe == "" {
		t.Skip("set exact compiled chaos_acl_client_test fixture path for actual native UDP integration")
	}
	if !filepath.IsAbs(exe) || filepath.Base(exe) != "chaos_acl_client_test" {
		t.Fatal("unexpected native test fixture")
	}
	info, err := os.Lstat(exe)
	if err != nil || !info.Mode().IsRegular() {
		t.Fatal("fixture not a regular file")
	}
	relay, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	defer relay.Close()
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
	proxy, err := chaos.NewProxy(chaos.ProxyConfig{Engine: chaos.Config{Seed: 0x5EED, LossProbability: .05, DuplicateProbability: .30, MinDelay: 3 * time.Millisecond, MaxDelay: 12 * time.Millisecond, ReorderWindow: 2, ReorderHold: 10 * time.Millisecond, MaxQueue: 512}, RelayAddr: relay.LocalAddr().String(), ClientListenAddrs: []string{"127.0.0.1:0", "127.0.0.1:0"}, AllowEphemeralPorts: true, MaxDuration: 30 * time.Second})
	if err != nil {
		t.Fatal(err)
	}
	if err = proxy.Start(); err != nil {
		t.Fatal(err)
	}
	defer proxy.Close()
	one, err := proxy.ClientAddr(0)
	if err != nil {
		t.Fatal(err)
	}
	two, err := proxy.ClientAddr(1)
	if err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 25*time.Second)
	defer cancel()
	output, err := exec.CommandContext(ctx, exe, strconv.Itoa(one.Port), strconv.Itoa(two.Port)).CombinedOutput()
	if err != nil {
		t.Fatalf("native fixture failed: %v\n%s", err, output)
	}
	st, ps := proxy.Stats()
	if st.Lost == 0 || st.DuplicateCopies == 0 || ps.ForwardedToRelay == 0 || ps.ForwardedToClients == 0 {
		t.Fatal("no real impairment/traffic observed", st, ps)
	}
	t.Logf("seed=0x5EED counters only: lost=%d duplicate=%d reordered=%d forwarded=%d/%d; native fixture: %s", st.Lost, st.DuplicateCopies, st.ReorderedDeliveries, ps.ForwardedToRelay, ps.ForwardedToClients, output)
	_ = relay.Close()
	select {
	case <-done:
	case <-time.After(time.Second):
		t.Fatal("relay did not stop")
	}
}
