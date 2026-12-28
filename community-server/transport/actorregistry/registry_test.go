// SPDX-License-Identifier: GPL-3.0-only
package actorregistry

import (
	"context"
	"encoding/base64"
	"encoding/json"
	"errors"
	"fmt"
	"math"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"
)

var ctx = context.Background()

type testIssuer struct {
	mu     sync.Mutex
	grants map[string]Grant
	hook   func(ActorScope)
}

func (i *testIssuer) check(ctx context.Context, s ActorScope) (Grant, error) {
	i.mu.Lock()
	g, ok := i.grants[s.AccountID]
	hook := i.hook
	i.mu.Unlock()
	if hook != nil {
		hook(s)
	}
	if !ok || g.scope() != s || ctx.Err() != nil {
		return Grant{}, ErrVerifier
	}
	return g, nil
}
func (i *testIssuer) set(g Grant)                { i.mu.Lock(); defer i.mu.Unlock(); i.grants[g.AccountID] = g }
func (i *testIssuer) remove(g Grant)             { i.mu.Lock(); defer i.mu.Unlock(); delete(i.grants, g.AccountID) }
func (i *testIssuer) setHook(h func(ActorScope)) { i.mu.Lock(); defer i.mu.Unlock(); i.hook = h }

type fakeClock struct {
	mu sync.Mutex
	t  time.Time
}

func (c *fakeClock) now() time.Time       { c.mu.Lock(); defer c.mu.Unlock(); return c.t }
func (c *fakeClock) step(d time.Duration) { c.mu.Lock(); defer c.mu.Unlock(); c.t = c.t.Add(d) }
func grant(account, profile, binding int) Grant {
	a := fmt.Sprintf("%032x", account)
	p := fmt.Sprintf("%032x", profile)
	raw := make([]byte, 32)
	raw[0] = byte(binding)
	raw[1] = byte(binding >> 8)
	return Grant{Version: 1, Server: "official-community", Context: "Community", Mode: "Freeroam", AccountID: a, Profile: p, Binding: base64.RawURLEncoding.EncodeToString(raw), SaveKey: "community/v1/" + p + "/world", LeaseMs: 90000}
}
func fixture(t *testing.T, custom func(*Config)) (*Registry, *testIssuer, *fakeClock) {
	t.Helper()
	issuer := &testIssuer{grants: map[string]Grant{}}
	clock := &fakeClock{t: time.Unix(1000, 0)}
	cfg := Config{Verifier: issuer.check, PassiveVerifier: issuer.check, Clock: clock.now}
	if custom != nil {
		custom(&cfg)
	}
	r, e := New(cfg)
	if e != nil {
		t.Fatal(e)
	}
	return r, issuer, clock
}
func admit(t *testing.T, r *Registry, i *testIssuer, g Grant) *Handle {
	t.Helper()
	i.set(g)
	h, e := r.Admit(ctx, g)
	if e != nil {
		t.Fatal(e)
	}
	return h
}
func observe(t *testing.T, r *Registry, h *Handle, seq uint32, x float64) Observation {
	t.Helper()
	o, e := r.Observe(ctx, h, RawObservation{seq, Vec3{X: x}})
	if e != nil {
		t.Fatal(e)
	}
	return o
}
func expect(t *testing.T, got, want error) {
	t.Helper()
	if !errors.Is(got, want) {
		t.Fatalf("got %v, want %v", got, want)
	}
}
func proof(o Observation) NativeState {
	return NativeState{Peer: o.Peer, Sequence: o.Sequence, Position: o.Position, AcceptedAt: o.AcceptedAt, FreeRoam: true, Role: "driver", VehicleID: "server-vehicle-1", VehicleKind: "Taxi"}
}

func TestGrantAndConfigStrict(t *testing.T) {
	if _, err := New(Config{}); err != ErrConfig {
		t.Fatal(err)
	}
	r, i, _ := fixture(t, nil)
	g := grant(1, 2, 3)
	invalids := []Grant{g, g, g, g, g, g, g, g, g, g, g, g, g}
	invalids[0].Server = "lan"
	invalids[1].Mode = "Story"
	invalids[2].Context = "LAN"
	invalids[3].Permissions.LANHost = true
	invalids[4].Permissions.Trainer = true
	invalids[5].Permissions.Admin = true
	invalids[6].Permissions.OP = true
	invalids[7].Permissions.Campaign = true
	invalids[8].SaveKey = "../story"
	invalids[9].LeaseMs = 90001
	invalids[10].Binding = strings.Repeat("B", 43)
	invalids[11].Profile = "invalid"
	invalids[12].Version = 2
	for j, bad := range invalids {
		i.set(bad)
		if _, err := r.Admit(ctx, bad); err != ErrGrant {
			t.Fatalf("invalid %d accepted: %v", j, err)
		}
	}
	i.set(g)
	m := g
	m.Profile = grant(2, 3, 4).Profile
	m.SaveKey = "community/v1/" + m.Profile + "/world"
	if _, err := r.Admit(ctx, m); err != ErrVerifier {
		t.Fatal(err)
	}
	if _, err := New(Config{Verifier: i.check, PassiveVerifier: i.check, NativeVerifier: func(context.Context, Observation) (NativeState, error) { return NativeState{}, nil }}); err != ErrConfig {
		t.Fatal(err)
	}
	if _, err := New(Config{Verifier: i.check, PassiveVerifier: i.check, EnableNativeEvidence: true}); err != ErrConfig {
		t.Fatal(err)
	}
}
func TestUniqueGenerationNoSlotReuseAndEqualPeers(t *testing.T) {
	r, i, c := fixture(t, nil)
	a, b := grant(1, 11, 101), grant(2, 12, 102)
	ha, hb := admit(t, r, i, a), admit(t, r, i, b)
	if ha.Peer() == hb.Peer() || ha.Peer().Epoch != hb.Peer().Epoch {
		t.Fatal("identity collision")
	}
	observe(t, r, ha, 1, 1)
	observe(t, r, hb, 1, 2)
	for _, x := range []*Handle{ha, hb} {
		s, e := r.Snapshot(ctx, x)
		if e != nil || len(s) != 1 || s[0].Peer == x.Peer() {
			t.Fatalf("snapshot %+v %v", s, e)
		}
		wire, _ := json.Marshal(s)
		for _, secret := range []string{a.AccountID, b.AccountID, a.Profile, b.Profile, a.Binding, b.Binding, a.SaveKey, b.SaveKey} {
			if strings.Contains(string(wire), secret) {
				t.Fatal("private identity leaked")
			}
		}
	}
	if !r.Disconnect(ha) || r.Disconnect(ha) {
		t.Fatal("disconnect not exact")
	}
	if _, e := r.Admit(ctx, a); e != ErrBindingUsed {
		t.Fatal(e)
	}
	c.step(200 * time.Millisecond)
	next := grant(1, 11, 103)
	hc := admit(t, r, i, next)
	if hc.Peer().Generation <= ha.Peer().Generation || hc.Peer() == ha.Peer() {
		t.Fatal("generation reused")
	}
	observe(t, r, hc, 1, 4)
	if _, e := r.Observe(ctx, ha, RawObservation{1, Vec3{}}); e != ErrHandle {
		t.Fatal(e)
	}
	if out := r.DrainRetired(); !reflect.DeepEqual(out, []PeerRef{ha.Peer()}) {
		t.Fatalf("retired %v", out)
	}
	if len(r.DrainRetired()) != 0 {
		t.Fatal("retired replay")
	}
	other, _, _ := fixture(t, nil)
	if _, e := other.BoundActor(ctx, hc); e != ErrHandle {
		t.Fatal(e)
	}
}
func TestCapacityProfileConflictAndUsedBindingHistory(t *testing.T) {
	r, i, _ := fixture(t, func(c *Config) { c.Capacity = 2; c.MaxBindingHistory = 3 })
	a, b := grant(1, 11, 1), grant(2, 12, 2)
	ha := admit(t, r, i, a)
	hb := admit(t, r, i, b)
	g := grant(3, 13, 3)
	i.set(g)
	if _, e := r.Admit(ctx, g); e != ErrCapacity {
		t.Fatal(e)
	}
	r.Disconnect(ha)
	bad := grant(1, 99, 4)
	i.set(bad)
	if _, e := r.Admit(ctx, bad); e != ErrConflict {
		t.Fatal(e)
	}
	bad = grant(3, 11, 5)
	i.set(bad)
	if _, e := r.Admit(ctx, bad); e != ErrConflict {
		t.Fatal(e)
	}
	hc := admit(t, r, i, g)
	r.Disconnect(hb)
	r.Disconnect(hc)
	fresh := grant(4, 14, 6)
	i.set(fresh)
	if _, e := r.Admit(ctx, fresh); e != ErrHistoryCapacity {
		t.Fatal(e)
	}
}
func TestReplacementAndRevocation(t *testing.T) {
	r, i, c := fixture(t, nil)
	a := grant(1, 11, 1)
	h := admit(t, r, i, a)
	observe(t, r, h, 1, 5)
	wrong := grant(2, 12, 2)
	i.set(wrong)
	if _, e := r.Replace(ctx, h, wrong); e != ErrConflict {
		t.Fatal(e)
	}
	next := grant(1, 11, 3)
	i.set(next)
	c.step(200 * time.Millisecond)
	n, e := r.Replace(ctx, h, next)
	if e != nil {
		t.Fatal(e)
	}
	if n.Peer() == h.Peer() {
		t.Fatal("replacement generation same")
	}
	if r.Revoke(h) {
		t.Fatal("old revoked replacement")
	}
	if _, e := r.BoundActor(ctx, h); e != ErrHandle {
		t.Fatal(e)
	}
	observe(t, r, n, 1, 1)
	i.remove(next)
	if _, e := r.BoundActor(ctx, n); e != ErrVerifier {
		t.Fatal(e)
	}
	if _, e := r.Observe(ctx, n, RawObservation{2, Vec3{}}); e != ErrHandle {
		t.Fatal(e)
	}
	if len(r.DrainRetired()) != 2 {
		t.Fatal("retired event missing")
	}
}
func TestObservationSequenceTimingAndMovement(t *testing.T) {
	r, i, c := fixture(t, nil)
	h := admit(t, r, i, grant(1, 11, 1))
	_, e := r.Observe(ctx, h, RawObservation{0, Vec3{}})
	expect(t, e, ErrSequence)
	_, e = r.Observe(ctx, h, RawObservation{2, Vec3{}})
	expect(t, e, ErrSequence)
	first := observe(t, r, h, 1, 0)
	if !first.AcceptedAt.Equal(c.now()) {
		t.Fatal("wrong server time")
	}
	_, e = r.Observe(ctx, h, RawObservation{2, Vec3{X: 1}})
	expect(t, e, ErrInterval)
	c.step(100 * time.Millisecond)
	observe(t, r, h, 2, 23)
	c.step(100 * time.Millisecond)
	_, e = r.Observe(ctx, h, RawObservation{3, Vec3{X: 45}})
	expect(t, e, ErrMovement)
	if _, e = r.BoundActor(ctx, h); e != ErrHandle {
		t.Fatal(e)
	}
}
func TestInvalidCoordinatesAndFreshnessRetireActor(t *testing.T) {
	for _, x := range []float64{math.NaN(), math.Inf(1), 100001} {
		r, i, _ := fixture(t, nil)
		h := admit(t, r, i, grant(1, 11, 1))
		_, e := r.Observe(ctx, h, RawObservation{1, Vec3{X: x}})
		expect(t, e, ErrPosition)
		if _, e = r.BoundActor(ctx, h); e != ErrHandle {
			t.Fatal(e)
		}
	}
	r, i, c := fixture(t, nil)
	a := admit(t, r, i, grant(1, 11, 1))
	b := admit(t, r, i, grant(2, 12, 2))
	observe(t, r, a, 1, 0)
	c.step(Freshness + time.Millisecond)
	s, e := r.Snapshot(ctx, b)
	if e != nil || len(s) != 0 {
		t.Fatal("stale actor published")
	}
	_, e = r.Observe(ctx, a, RawObservation{2, Vec3{}})
	expect(t, e, ErrFreshness)
}
func TestVerifierLatencyCannotRestampSample(t *testing.T) {
	r, i, c := fixture(t, nil)
	h := admit(t, r, i, grant(1, 11, 1))
	before := c.now()
	i.setHook(func(ActorScope) { c.step(600 * time.Millisecond) })
	o := observe(t, r, h, 1, 0)
	if !o.AcceptedAt.Equal(before) {
		t.Fatal("restamped")
	}
	i.setHook(func(ActorScope) { c.step(Freshness + time.Millisecond) })
	c.step(100 * time.Millisecond)
	_, e := r.Observe(ctx, h, RawObservation{2, Vec3{}})
	expect(t, e, ErrFreshness)
}
func TestLeaseExpiryAndClockLatch(t *testing.T) {
	r, i, c := fixture(t, nil)
	h := admit(t, r, i, grant(1, 11, 1))
	c.step(LeaseDuration)
	if _, e := r.BoundActor(ctx, h); e != ErrExpired {
		t.Fatal(e)
	}
	fresh := admit(t, r, i, grant(1, 11, 2))
	c.step(-time.Millisecond)
	if _, e := r.BoundActor(ctx, fresh); e != ErrClock {
		t.Fatal(e)
	}
	c.step(time.Second)
	if _, e := r.Admit(ctx, grant(2, 12, 3)); e != ErrClock {
		t.Fatal(e)
	}
}
func TestIdleIssuerLossAndSnapshotRevocation(t *testing.T) {
	r, i, _ := fixture(t, nil)
	a, b := grant(1, 11, 1), grant(2, 12, 2)
	ha, hb := admit(t, r, i, a), admit(t, r, i, b)
	observe(t, r, ha, 1, 0)
	observe(t, r, hb, 1, 0)
	i.remove(b)
	s, e := r.Snapshot(ctx, ha)
	if e != nil || len(s) != 0 {
		t.Fatal("revoked actor published")
	}
	i.remove(a)
	if e = r.Sweep(ctx); e != nil {
		t.Fatal(e)
	}
	if _, e = r.BoundActor(ctx, ha); e != ErrHandle {
		t.Fatal(e)
	}
}
func TestEvidenceDefaultOffAndOneAttemptPerSequence(t *testing.T) {
	r, i, _ := fixture(t, nil)
	h := admit(t, r, i, grant(1, 11, 1))
	observe(t, r, h, 1, 0)
	_, e := r.Evidence(ctx, h, 1)
	expect(t, e, ErrNativeProofUnavailable)
	r, i, c := fixture(t, func(cfg *Config) {
		cfg.EnableNativeEvidence = true
		cfg.NativeVerifier = func(_ context.Context, o Observation) (NativeState, error) { return proof(o), nil }
	})
	h = admit(t, r, i, grant(1, 11, 1))
	o := observe(t, r, h, 1, 4)
	ev, e := r.Evidence(ctx, h, 1)
	if e != nil || ev.Role != "driver" || ev.VehicleKind != "Taxi" || ev.Position != o.Position || ev.Peer != h.Peer() || !ev.AcceptedAt.Equal(o.AcceptedAt) {
		t.Fatalf("evidence %+v %v", ev, e)
	}
	_, e = r.Evidence(ctx, h, 1)
	expect(t, e, ErrEvidenceReplay)
	c.step(100 * time.Millisecond)
	observe(t, r, h, 2, 5)
	_, e = r.Evidence(ctx, h, 1)
	expect(t, e, ErrNativeProof)
	_, e = r.Evidence(ctx, h, 2)
	expect(t, e, nil)
}
func TestNativeProofRejectsSceneScopeModelAndMismatchedObservation(t *testing.T) {
	tests := []func(*NativeState){func(s *NativeState) { s.FreeRoam = false }, func(s *NativeState) { s.Peer.Generation++ }, func(s *NativeState) { s.Sequence++ }, func(s *NativeState) { s.Position.X++ }, func(s *NativeState) { s.AcceptedAt = s.AcceptedAt.Add(time.Millisecond) }, func(s *NativeState) { s.Role = "passenger" }, func(s *NativeState) { s.VehicleKind = "fake" }, func(s *NativeState) { s.VehicleID = "../../bad" }, func(s *NativeState) { s.Role = "runner" }}
	for _, mutate := range tests {
		r, i, _ := fixture(t, func(cfg *Config) {
			cfg.EnableNativeEvidence = true
			cfg.NativeVerifier = func(_ context.Context, o Observation) (NativeState, error) { s := proof(o); mutate(&s); return s, nil }
		})
		h := admit(t, r, i, grant(1, 11, 1))
		observe(t, r, h, 1, 0)
		_, e := r.Evidence(ctx, h, 1)
		expect(t, e, ErrNativeProof)
		_, e = r.Evidence(ctx, h, 1)
		expect(t, e, ErrEvidenceReplay)
	}
}
func TestEvidenceNewPoseOrRevocationDuringNativeCheck(t *testing.T) {
	for _, replace := range []bool{false, true} {
		entered := make(chan struct{})
		release := make(chan struct{})
		r, i, c := fixture(t, func(cfg *Config) {
			cfg.EnableNativeEvidence = true
			cfg.NativeVerifier = func(_ context.Context, o Observation) (NativeState, error) {
				close(entered)
				<-release
				return proof(o), nil
			}
		})
		g := grant(1, 11, 1)
		h := admit(t, r, i, g)
		observe(t, r, h, 1, 0)
		result := make(chan error, 1)
		go func() { _, e := r.Evidence(ctx, h, 1); result <- e }()
		<-entered
		if replace {
			n := grant(1, 11, 2)
			i.set(n)
			if _, e := r.Replace(ctx, h, n); e != nil {
				t.Fatal(e)
			}
		} else {
			c.step(100 * time.Millisecond)
			observe(t, r, h, 2, 1)
		}
		close(release)
		err := <-result
		if replace {
			expect(t, err, ErrHandle)
		} else {
			expect(t, err, ErrNativeProof)
		}
	}
}
func TestInFlightVerifyCannotReviveRetiredHandleAndDoesNotBlockOtherPeers(t *testing.T) {
	r, i, _ := fixture(t, nil)
	a, b := grant(1, 11, 1), grant(2, 12, 2)
	ha, hb := admit(t, r, i, a), admit(t, r, i, b)
	entered, release := make(chan struct{}), make(chan struct{})
	var once sync.Once
	i.setHook(func(s ActorScope) {
		if s.AccountID == a.AccountID {
			once.Do(func() { close(entered); <-release })
		}
	})
	result := make(chan error, 1)
	go func() { _, e := r.Observe(ctx, ha, RawObservation{1, Vec3{}}); result <- e }()
	<-entered
	other := make(chan error, 1)
	go func() { _, e := r.Observe(ctx, hb, RawObservation{1, Vec3{}}); other <- e }()
	select {
	case e := <-other:
		expect(t, e, nil)
	case <-time.After(500 * time.Millisecond):
		t.Fatal("blocked unrelated peer")
	}
	r.Revoke(ha)
	close(release)
	expect(t, <-result, ErrHandle)
}
func TestConcurrentEvidenceOnlyOneSuccess(t *testing.T) {
	r, i, _ := fixture(t, func(cfg *Config) {
		cfg.EnableNativeEvidence = true
		cfg.NativeVerifier = func(_ context.Context, o Observation) (NativeState, error) { return proof(o), nil }
	})
	h := admit(t, r, i, grant(1, 11, 1))
	observe(t, r, h, 1, 0)
	var wg sync.WaitGroup
	results := make(chan error, 8)
	for k := 0; k < 8; k++ {
		wg.Add(1)
		go func() { defer wg.Done(); _, e := r.Evidence(ctx, h, 1); results <- e }()
	}
	wg.Wait()
	close(results)
	success := 0
	for e := range results {
		if e == nil {
			success++
		} else {
			expect(t, e, ErrEvidenceReplay)
		}
	}
	if success != 1 {
		t.Fatalf("success %d", success)
	}
}

func TestPassiveVerificationNeverRenewsAnotherActorsLease(t *testing.T) {
	renewals := make(map[string]int)
	passive := 0
	r, i, c := fixture(t, func(cfg *Config) {
		active, inspect := cfg.Verifier, cfg.PassiveVerifier
		cfg.Verifier = func(ctx context.Context, s ActorScope) (Grant, error) { renewals[s.AccountID]++; return active(ctx, s) }
		cfg.PassiveVerifier = func(ctx context.Context, s ActorScope) (Grant, error) { passive++; return inspect(ctx, s) }
	})
	a, b := grant(1, 11, 101), grant(2, 12, 102)
	ha, hb := admit(t, r, i, a), admit(t, r, i, b)
	observe(t, r, ha, 1, 1)
	c.step(LeaseDuration - time.Second)
	observe(t, r, hb, 1, 2)
	if _, err := r.Snapshot(ctx, hb); err != nil {
		t.Fatal(err)
	}
	if err := r.Sweep(ctx); err != nil {
		t.Fatal(err)
	}
	if renewals[a.AccountID] != 2 || renewals[b.AccountID] != 2 || passive == 0 {
		t.Fatal("passive checks renewed active verifier")
	}
	c.step(time.Second)
	if err := r.Sweep(ctx); err != nil {
		t.Fatal(err)
	}
	if _, err := r.BoundActor(ctx, ha); err != ErrHandle {
		t.Fatal("idle actor did not expire", err)
	}
	if _, err := r.BoundActor(ctx, hb); err != nil {
		t.Fatal("active actor expired", err)
	}
}

func TestQueuedReceiptCannotRestamp(t *testing.T) {
	r, i, c := fixture(t, nil)
	h := admit(t, r, i, grant(1, 11, 101))
	received := c.now()
	c.step(Freshness + time.Millisecond)
	if _, err := r.ObserveAt(ctx, h, RawObservation{1, Vec3{}}, received); err != ErrFreshness {
		t.Fatal("old queued receipt accepted", err)
	}
	h = admit(t, r, i, grant(1, 11, 102))
	if _, err := r.ObserveAt(ctx, h, RawObservation{1, Vec3{}}, c.now().Add(time.Millisecond)); err != ErrFreshness {
		t.Fatal("future receipt accepted", err)
	}
	h = admit(t, r, i, grant(1, 11, 103))
	received = c.now()
	c.step(100 * time.Millisecond)
	o, err := r.ObserveAt(ctx, h, RawObservation{1, Vec3{}}, received)
	if err != nil || !o.AcceptedAt.Equal(received) {
		t.Fatal("valid queued receipt restamped", err)
	}
}

// The client budget (game-client/community_session_budget.h) relies on these
// exact receipt boundaries. An unclosed grant survives the actor's retirement,
// so only an explicit reconnect grant can replace it before its lease ends.
func TestReceiptGapBoundariesUsedByClientBudget(t *testing.T) {
	for _, c := range []struct {
		gap  time.Duration
		live bool
	}{{1490 * time.Millisecond, true}, {1510 * time.Millisecond, true}, {1990 * time.Millisecond, true}, {2 * time.Second, true}, {2010 * time.Millisecond, false}, {8 * time.Second, false}} {
		r, issuer, clock := fixture(t, nil)
		h := admit(t, r, issuer, grant(1, 1, 1))
		if _, e := r.Observe(ctx, h, RawObservation{Sequence: 1}); e != nil {
			t.Fatal(e)
		}
		clock.step(c.gap)
		_, e := r.Observe(ctx, h, RawObservation{Sequence: 2})
		if (e == nil) != c.live || (!c.live && e != ErrFreshness) {
			t.Fatal(c.gap, e)
		}
		if _, e = r.BoundActor(ctx, h); (e == nil) != c.live {
			t.Fatal("actor state", c.gap, e)
		}
		if !c.live {
			if _, e = r.Admit(ctx, grant(1, 1, 1)); e != ErrBindingUsed {
				t.Fatal("old binding must not be readmitted", e)
			}
			if next := admit(t, r, issuer, grant(1, 1, 2)); next.Peer().Generation <= h.Peer().Generation {
				t.Fatal("generation reused")
			}
		}
	}
}
