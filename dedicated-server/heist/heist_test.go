package heist

import (
	"errors"
	"sync"
	"testing"
	"time"
)

var host = Actor{1, "h", 1}
var p2 = Actor{2, "b", 2}
var p3 = Actor{3, "c", 3}
var p4 = Actor{4, "d", 4}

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
	for _, a := range []Actor{host, p2, p3, p4} {
		_, err = e.RegisterPlayer(a, a == host, now)
		ok(t, err)
	}
	_, err = e.SetModeActive(true, now)
	ok(t, err)
	return e, now
}
func def(id HeistID) Definition {
	return Definition{ID: id, Objectives: []Objective{{Reach, 10, RoleDriver, 100}, {Interact, 11, RoleTechnician, 100}, {Hold, 12, RoleNone, 100}}, Roles: []RoleSlot{{RoleDriver, true}, {RoleTechnician, true}, {RoleLookout, false}}, TimeLimit: 10 * time.Minute}
}
func create(t *testing.T, e *Engine, id HeistID, n time.Time) {
	t.Helper()
	_, err := e.CreateHeist(host, def(id), n)
	ok(t, err)
}
func started(t *testing.T, e *Engine, id HeistID, n time.Time) AttemptID {
	t.Helper()
	create(t, e, id, n)
	_, err := e.ClaimRole(host, id, RoleDriver, 1, n)
	ok(t, err)
	_, err = e.ClaimRole(p2, id, RoleTechnician, 1, n)
	ok(t, err)
	_, err = e.ClaimRole(p3, id, RoleLookout, 1, n)
	ok(t, err)
	ev, err := e.StartHeist(host, id, n)
	ok(t, err)
	if len(ev) != 1 || ev[0].Type != EventStarted || ev[0].Attempt == 0 {
		t.Fatal("bad start")
	}
	return ev[0].Attempt
}
func proof(id HeistID, attempt AttemptID, index int, a Actor, seq uint64, n time.Time) ObjectiveProof {
	d := def(id).Objectives[index]
	return ObjectiveProof{Heist: id, Attempt: attempt, Index: index, Ref: d.Ref, Kind: d.Kind, Actor: a, ObservationID: seq, ObservedAt: n}
}
func TestObjectiveProofOrderAndScore(t *testing.T) {
	e, n := setup(t, Config{})
	at := started(t, e, 1, n)
	n = n.Add(2 * time.Minute)
	bad := proof(1, at, 1, p2, 1, n)
	_, err := e.ConfirmObjective(bad, n)
	want(t, err, ErrOrder)
	p := proof(1, at, 0, host, 1, n)
	for _, bad := range []ObjectiveProof{
		{Heist: 1, Attempt: at + 1, Index: 0, Ref: 10, Kind: Reach, Actor: host, ObservationID: 1, ObservedAt: n},
		{Heist: 1, Attempt: at, Index: 0, Ref: 99, Kind: Reach, Actor: host, ObservationID: 1, ObservedAt: n},
		{Heist: 1, Attempt: at, Index: 0, Ref: 10, Kind: Hold, Actor: host, ObservationID: 1, ObservedAt: n},
		{Heist: 1, Attempt: at, Index: 0, Ref: 10, Kind: Reach, Actor: host, ObservationID: 1, ObservedAt: n.Add(-3 * time.Second)},
		{Heist: 1, Attempt: at, Index: 0, Ref: 10, Kind: Reach, Actor: host, ObservationID: 1, ObservedAt: n.Add(time.Second)},
	} {
		_, err = e.ConfirmObjective(bad, n)
		want(t, err, ErrProof)
	}
	wrong := p
	wrong.Actor = p2
	_, err = e.ConfirmObjective(wrong, n)
	want(t, err, ErrRole)
	wrong.Actor = p4
	_, err = e.ConfirmObjective(wrong, n)
	want(t, err, ErrRole)
	wrong.Actor = host
	wrong.Actor.Generation++
	_, err = e.ConfirmObjective(wrong, n)
	want(t, err, ErrIdentity)
	_, err = e.ConfirmObjective(p, n)
	ok(t, err)
	ev, err := e.ConfirmObjective(p, n)
	ok(t, err)
	if len(ev) != 0 {
		t.Fatal("retry advanced")
	}
	next := proof(1, at, 1, p2, 1, n)
	_, err = e.ConfirmObjective(next, n)
	want(t, err, ErrProof)
	next.ObservationID = 2
	_, err = e.ConfirmObjective(next, n)
	ok(t, err)
	last := proof(1, at, 2, p3, 3, n)
	ev, err = e.ConfirmObjective(last, n)
	ok(t, err)
	if len(ev) != 2 || ev[1].Type != EventCompleted {
		t.Fatalf("not completed %+v", ev)
	}
	s, _ := e.Heist(1)
	if s.State != Completed || s.Score != 460 || s.Next != 3 {
		t.Fatalf("score %+v", s)
	}
	ev, err = e.ConfirmObjective(last, n)
	ok(t, err)
	if len(ev) != 0 {
		t.Fatal("duplicate completion")
	}
	for _, row := range e.Scoreboard() {
		if row.Points != 460 || row.Completed != 1 {
			t.Fatal(row)
		}
	}
}
func TestNoPartialSuccessOnAbortFailureTimeout(t *testing.T) {
	for _, end := range []string{"abort", "fail", "timeout", "mode", "host", "key"} {
		t.Run(end, func(t *testing.T) {
			e, n := setup(t, Config{})
			at := started(t, e, 1, n)
			_, err := e.ConfirmObjective(proof(1, at, 0, host, 1, n), n)
			ok(t, err)
			switch end {
			case "abort":
				_, err = e.AbortHeist(host, 1, n)
			case "fail":
				_, err = e.ObserveFailure(1, at, n)
			case "timeout":
				_, err = e.Tick(n.Add(11 * time.Minute))
			case "mode":
				_, err = e.SetModeActive(false, n)
			case "host":
				_, err = e.SetHost(p4, n)
			case "key":
				_, err = e.PlayerDisconnected(p2, n)
			}
			ok(t, err)
			s, _ := e.Heist(1)
			if !terminal(s.State) || s.State == Completed || s.Score != 0 || len(e.Scoreboard()) != 0 {
				t.Fatalf("false success %+v", s)
			}
		})
	}
}
func TestAssignmentConsentAndReplay(t *testing.T) {
	e, n := setup(t, Config{})
	create(t, e, 1, n)
	_, err := e.StartHeist(host, 1, n)
	want(t, err, ErrRole)
	ev, err := e.AssignRole(host, 1, p2, RoleTechnician, 1, n)
	ok(t, err)
	as := ev[0].Assignment
	s, _ := e.Heist(1)
	if len(s.Team) != 0 {
		t.Fatal("host assigned team without consent")
	}
	_, err = e.ConfirmAssignment(p3, 1, as, n)
	want(t, err, ErrAssignment)
	_, err = e.DeclineAssignment(p2, 1, as, n)
	ok(t, err)
	ev, err = e.AssignRole(host, 1, p2, RoleTechnician, 1, n)
	ok(t, err)
	if len(ev) != 0 {
		t.Fatal("assignment replay")
	}
	ev, err = e.AssignRole(host, 1, p2, RoleTechnician, 2, n)
	ok(t, err)
	as2 := ev[0].Assignment
	if as2 == as {
		t.Fatal("recycled assignment")
	}
	_, err = e.ConfirmAssignment(p2, 1, as, n)
	want(t, err, ErrAssignment)
	_, err = e.ConfirmAssignment(p2, 1, as2, n)
	ok(t, err)
	ev, err = e.ConfirmAssignment(p2, 1, as2, n)
	ok(t, err)
	if len(ev) != 0 {
		t.Fatal("retry emitted event")
	}
}
func TestModeGateAndIdentity(t *testing.T) {
	e, n := setup(t, Config{})
	_, err := e.SetModeActive(false, n)
	ok(t, err)
	_, err = e.CreateHeist(host, def(1), n)
	want(t, err, ErrMode)
	_, err = e.SetModeActive(true, n)
	ok(t, err)
	forged := host
	forged.Endpoint = p2.Endpoint
	_, err = e.CreateHeist(forged, def(1), n)
	want(t, err, ErrIdentity)
	_, err = e.CreateHeist(p2, def(1), n)
	want(t, err, ErrRole)
	at := started(t, e, 1, n)
	_, err = e.SetModeActive(false, n)
	ok(t, err)
	_, err = e.ConfirmObjective(proof(1, at, 0, host, 1, n), n)
	want(t, err, ErrState)
	_, err = e.RegisterPlayer(p2, false, n)
	ok(t, err)
	_, err = e.PlayerDisconnected(p2, n)
	ok(t, err)
	_, err = e.RegisterPlayer(p2, false, n)
	want(t, err, ErrConflict)
}
func TestConcurrentRolesAndRequestOrdering(t *testing.T) {
	e, n := setup(t, Config{})
	create(t, e, 1, n)
	var wg sync.WaitGroup
	winners := make(chan Actor, 2)
	for _, a := range []Actor{p2, p3} {
		wg.Add(1)
		go func(a Actor) {
			defer wg.Done()
			ev, err := e.ClaimRole(a, 1, RoleDriver, 1, n)
			if err == nil && len(ev) == 1 {
				winners <- a
			}
		}(a)
	}
	wg.Wait()
	close(winners)
	if len(winners) != 1 {
		t.Fatal("role assigned twice")
	}
	a := <-winners
	_, err := e.LeaveHeist(a, 1, 2, n)
	ok(t, err)
	ev, err := e.ClaimRole(a, 1, RoleDriver, 1, n)
	ok(t, err)
	if len(ev) != 0 {
		t.Fatal("stale claim rejoined")
	}
}
func TestDefinitionBoundsAndNoOptionalRequiredProof(t *testing.T) {
	e, n := setup(t, Config{MaxHistory: 1, MaxActive: 1})
	d := def(1)
	d.Objectives[1].Role = RoleLookout
	_, err := e.CreateHeist(host, d, n)
	want(t, err, ErrProof)
	d = def(1)
	d.Objectives[1].Ref = d.Objectives[0].Ref
	_, err = e.CreateHeist(host, d, n)
	want(t, err, ErrProof)
	create(t, e, 1, n)
	_, err = e.AbortHeist(host, 1, n)
	ok(t, err)
	_, err = e.CreateHeist(host, def(2), n)
	want(t, err, ErrLimit)
	d = def(1)
	d.Objectives[0].Points = 99
	_, err = e.CreateHeist(host, d, n)
	want(t, err, ErrConflict)
}
func TestExpiryAndClosed(t *testing.T) {
	e, n := setup(t, Config{AssignmentTTL: time.Second})
	create(t, e, 1, n)
	ev, err := e.AssignRole(host, 1, p2, RoleTechnician, 1, n)
	ok(t, err)
	as := ev[0].Assignment
	n = n.Add(2 * time.Second)
	_, err = e.ConfirmAssignment(p2, 1, as, n)
	want(t, err, ErrAssignment)
	_, err = e.Tick(n.Add(-time.Second))
	want(t, err, ErrClock)
	_, err = e.CloseSession(n)
	ok(t, err)
	_, err = e.CreateHeist(host, def(2), n)
	want(t, err, ErrClosed)
}
