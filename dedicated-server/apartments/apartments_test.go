package apartments

import (
	"errors"
	"sync"
	"testing"
	"time"
)

var host = Actor{1, "h", 1}
var owner = Actor{2, "o", 2}
var guest = Actor{3, "g", 3}
var other = Actor{4, "p", 4}
var loc = Descriptor{10, 20}
var loc2 = Descriptor{11, 21}

func ok(t *testing.T, err error) {
	t.Helper()
	if err != nil {
		t.Fatal(err)
	}
}
func want(t *testing.T, a, b error) {
	t.Helper()
	if !errors.Is(a, b) {
		t.Fatalf("got %v want %v", a, b)
	}
}
func setup(t *testing.T, c Config) (*Engine, time.Time) {
	t.Helper()
	e, err := NewEngine(c)
	ok(t, err)
	now := time.Unix(100, 0)
	for _, a := range []Actor{host, owner, guest, other} {
		_, err = e.RegisterPlayer(a, a == host, now)
		ok(t, err)
	}
	_, err = e.SetModeActive(true, now)
	ok(t, err)
	_, err = e.ClaimApartment(owner, 1, loc, now)
	ok(t, err)
	_, err = e.ObserveOwnerEntered(owner, 1, loc, 1, now)
	ok(t, err)
	return e, now
}
func invite(t *testing.T, e *Engine, id ApartmentID, a, g Actor, request uint64, n time.Time) InviteID {
	t.Helper()
	ev, err := e.Invite(a, id, g, request, n)
	ok(t, err)
	if len(ev) != 1 || ev[0].Type != EventInvited || ev[0].Invite == 0 {
		t.Fatalf("wrong invite %+v", ev)
	}
	return ev[0].Invite
}
func reserved(t *testing.T, e *Engine, id ApartmentID, g Actor, token InviteID, n time.Time) {
	t.Helper()
	ev, err := e.AcceptInvite(g, id, token, n)
	ok(t, err)
	if len(ev) != 1 || ev[0].Type != EventVisitReserved {
		t.Fatalf("not reserved %+v", ev)
	}
	a, _ := e.Apartment(id)
	for _, v := range a.Visitors {
		if v == g.ID {
			t.Fatal("acceptance claimed physical arrival")
		}
	}
}
func TestConsensualObservedArrivalAndExit(t *testing.T) {
	e, n := setup(t, Config{})
	_, err := e.AcceptInvite(guest, 1, 123, n)
	want(t, err, ErrInvite)
	token := invite(t, e, 1, owner, guest, 1, n)
	reserved(t, e, 1, guest, token, n)
	_, err = e.ObserveVisitorEntered(guest, 1, token, loc2, n)
	want(t, err, ErrPresence)
	_, err = e.ObserveVisitorEntered(guest, 1, token, loc, n)
	ok(t, err)
	a, _ := e.Apartment(1)
	if len(a.Visitors) != 1 || a.Visitors[0] != guest.ID {
		t.Fatal("actual entry missing")
	}
	ev, err := e.AcceptInvite(guest, 1, token, n)
	ok(t, err)
	if len(ev) != 0 {
		t.Fatal("duplicate accepted")
	}
	_, err = e.Leave(guest, 1, uint64(token), n)
	ok(t, err)
	a, _ = e.Apartment(1)
	if len(a.Visitors) != 0 {
		t.Fatal("revoked still visible")
	}
	p, exists := e.Presence(guest.ID)
	if !exists || p.State != PresenceRevoked {
		t.Fatal("unobserved exit freed occupancy")
	}
	_, err = e.ObserveExit(guest, 1, uint64(token), n)
	ok(t, err)
	if _, exists = e.Presence(guest.ID); exists {
		t.Fatal("verified exit did not free occupancy")
	}
}
func TestInviteReplayAndExpiredArrival(t *testing.T) {
	e, n := setup(t, Config{ArrivalTTL: time.Second})
	t1 := invite(t, e, 1, owner, guest, 1, n)
	_, err := e.DeclineInvite(guest, 1, t1, n)
	ok(t, err)
	ev, err := e.Invite(owner, 1, guest, 1, n)
	ok(t, err)
	if len(ev) != 0 {
		t.Fatal("replayed request made invite")
	}
	t2 := invite(t, e, 1, owner, guest, 2, n)
	if t1 == t2 {
		t.Fatal("recycled invite")
	}
	_, err = e.AcceptInvite(guest, 1, t1, n)
	want(t, err, ErrInvite)
	reserved(t, e, 1, guest, t2, n)
	n = n.Add(2 * time.Second)
	_, err = e.Tick(n)
	ok(t, err)
	_, err = e.ObserveVisitorEntered(guest, 1, t2, loc, n)
	want(t, err, ErrPresence)
	_, err = e.Invite(owner, 1, guest, 3, n)
	want(t, err, ErrPresence)
	_, err = e.ObserveExit(guest, 1, uint64(t2), n)
	ok(t, err)
	t3 := invite(t, e, 1, owner, guest, 3, n)
	reserved(t, e, 1, guest, t3, n)
	_, err = e.ObserveExit(guest, 1, uint64(t2), n)
	want(t, err, ErrPresence)
	_, err = e.ObserveVisitorEntered(guest, 1, t3, loc, n)
	ok(t, err)
}
func TestOwnerReentryTokenAndClosure(t *testing.T) {
	e, n := setup(t, Config{})
	token := invite(t, e, 1, owner, guest, 1, n)
	reserved(t, e, 1, guest, token, n)
	_, err := e.ObserveExit(owner, 1, 1, n)
	ok(t, err)
	p, _ := e.Presence(guest.ID)
	if p.State != PresenceRevoked {
		t.Fatal("owner exit didn't revoke")
	}
	_, err = e.ObserveOwnerEntered(owner, 1, loc, 1, n)
	want(t, err, ErrPresence)
	_, err = e.ObserveOwnerEntered(owner, 1, loc, 2, n)
	ok(t, err)
	_, err = e.ObserveExit(owner, 1, 1, n)
	want(t, err, ErrPresence)
	_, err = e.ObserveVisitorEntered(guest, 1, token, loc, n)
	want(t, err, ErrPresence)
}
func TestIdentityAndOwnerAuthorization(t *testing.T) {
	e, n := setup(t, Config{})
	_, err := e.Invite(host, 1, guest, 1, n)
	want(t, err, ErrRole)
	forged := owner
	forged.Generation++
	_, err = e.Invite(forged, 1, guest, 1, n)
	want(t, err, ErrIdentity)
	forged = owner
	forged.Endpoint = guest.Endpoint
	_, err = e.ClaimApartment(forged, 2, loc2, n)
	want(t, err, ErrIdentity)
	_, err = e.ClaimApartment(guest, 2, loc, n)
	want(t, err, ErrConflict)
	_, err = e.ClaimApartment(guest, 2, Descriptor{loc.Location, loc.Interior + 1}, n)
	want(t, err, ErrConflict)
	_, err = e.PlayerDisconnected(owner, n)
	ok(t, err)
	_, err = e.RegisterPlayer(owner, false, n)
	want(t, err, ErrConflict)
}
func TestConcurrentReservationsAndNoDoublePresence(t *testing.T) {
	e, n := setup(t, Config{Limits: Limits{MaxApartments: 4, MaxPerOwner: 2, MaxVisitors: 1, InviteTTL: time.Minute}})
	t1 := invite(t, e, 1, owner, guest, 1, n)
	t2 := invite(t, e, 1, owner, other, 1, n)
	var wg sync.WaitGroup
	wins := make(chan PlayerID, 2)
	for _, x := range []struct {
		a Actor
		i InviteID
	}{{guest, t1}, {other, t2}} {
		wg.Add(1)
		go func(a Actor, i InviteID) {
			defer wg.Done()
			ev, err := e.AcceptInvite(a, 1, i, n)
			if err == nil && len(ev) == 1 {
				wins <- a.ID
			}
		}(x.a, x.i)
	}
	wg.Wait()
	close(wins)
	if len(wins) != 1 {
		t.Fatal("oversold reservation")
	}
	win := <-wins
	winActor := guest
	if win == other.ID {
		winActor = other
	}
	_, err := e.ClaimApartment(winActor, 2, loc2, n)
	ok(t, err)
	_, err = e.ObserveOwnerEntered(winActor, 2, loc2, 1, n)
	want(t, err, ErrPresence)
}
func TestHostModeTransitionAndCap(t *testing.T) {
	e, n := setup(t, Config{MaxHistory: 2, MaxInvites: 1, Limits: Limits{MaxApartments: 2, MaxPerOwner: 1, MaxVisitors: 3, InviteTTL: time.Second}})
	token := invite(t, e, 1, owner, guest, 1, n)
	reserved(t, e, 1, guest, token, n)
	_, err := e.Invite(owner, 1, other, 1, n)
	want(t, err, ErrLimit)
	_, err = e.SetHost(other, n)
	ok(t, err)
	_, err = e.ObserveVisitorEntered(guest, 1, token, loc, n)
	want(t, err, ErrMode)
	_, err = e.SetModeActive(true, n)
	ok(t, err)
	_, err = e.ObserveVisitorEntered(guest, 1, token, loc, n)
	want(t, err, ErrPresence)
	_, err = e.ReleaseApartment(other, 1, n)
	ok(t, err)
	_, err = e.ClaimApartment(guest, 1, loc2, n)
	want(t, err, ErrConflict)
	_, err = e.ClaimApartment(guest, 2, loc2, n)
	ok(t, err)
	_, err = e.ClaimApartment(other, 3, Descriptor{90, 91}, n)
	want(t, err, ErrLimit)
}
func TestConfigAndClose(t *testing.T) {
	_, err := NewEngine(Config{MaxPlayers: 5})
	want(t, err, ErrConfig)
	_, err = NewEngine(Config{MaxInvites: 1025})
	want(t, err, ErrConfig)
	e, n := setup(t, Config{})
	token := invite(t, e, 1, owner, guest, 1, n)
	reserved(t, e, 1, guest, token, n)
	_, err = e.Tick(n.Add(-time.Second))
	want(t, err, ErrClock)
	_, err = e.CloseSession(n)
	ok(t, err)
	_, err = e.AcceptInvite(guest, 1, token, n)
	want(t, err, ErrClosed)
}
