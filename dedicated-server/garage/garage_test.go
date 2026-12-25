package garage

import (
	"errors"
	"sync"
	"testing"
	"time"
)

var host = Actor{ID: 1, Endpoint: "local-host", Generation: 11}
var owner = Actor{ID: 2, Endpoint: "local-owner", Generation: 12}
var peer = Actor{ID: 3, Endpoint: "local-peer", Generation: 13}
var other = Actor{ID: 4, Endpoint: "local-other", Generation: 14}
var desc = Descriptor{Model: 17, PrimaryColor: 1, DamagePermille: 5}

func proof(id uint64) EntityProof {
	return EntityProof{Key: EntityKey{ID: id, Generation: 1}, Model: desc.Model}
}
func must(t *testing.T, err error) {
	t.Helper()
	if err != nil {
		t.Fatal(err)
	}
}
func want(t *testing.T, got, want error) {
	t.Helper()
	if !errors.Is(got, want) {
		t.Fatalf("got %v want %v", got, want)
	}
}
func h(t *testing.T, c Config) (*Engine, time.Time) {
	t.Helper()
	e, err := NewEngine(c)
	must(t, err)
	now := time.Unix(100, 0)
	for _, a := range []Actor{host, owner, peer, other} {
		_, err := e.RegisterPlayer(a, a == host, now)
		must(t, err)
	}
	_, err = e.SetModeActive(true, now)
	must(t, err)
	return e, now
}
func register(t *testing.T, e *Engine, id VehicleID, a Actor, p EntityProof, now time.Time) {
	t.Helper()
	_, err := e.RegisterVehicle(id, a, desc, p, now)
	must(t, err)
}
func vehicle(t *testing.T, e *Engine, id VehicleID, state State) Vehicle {
	t.Helper()
	v, ok := e.Vehicle(id)
	if !ok || v.State != state {
		t.Fatalf("vehicle %d got %+v expect %v", id, v, state)
	}
	return v
}
func store(t *testing.T, e *Engine, id VehicleID, a Actor, p EntityProof, now time.Time) OpID {
	t.Helper()
	ev, err := e.StoreVehicle(a, id, desc, 0, p, now)
	must(t, err)
	if len(ev) != 1 || ev[0].Type != EventOperationReserved || ev[0].Direction != Store {
		t.Fatalf("bad event %+v", ev)
	}
	op := ev[0].Operation
	v := vehicle(t, e, id, StateReservedStore)
	if v.Slot == 0 || v.Entity != p || op == 0 {
		t.Fatal("store reserved without proof/slot")
	}
	ev, err = e.StoreVehicle(a, id, desc, 0, p, now)
	must(t, err)
	if len(ev) != 0 {
		t.Fatal("duplicate store dispatched")
	}
	_, err = e.ConfirmStored(id, op, p, now)
	must(t, err)
	vehicle(t, e, id, StateStored)
	return op
}
func retrieve(t *testing.T, e *Engine, id VehicleID, a Actor, now time.Time) OpID {
	t.Helper()
	ev, err := e.RetrieveVehicle(a, id, now)
	must(t, err)
	if len(ev) != 1 || ev[0].Direction != Retrieve || ev[0].Operation == 0 {
		t.Fatalf("bad retrieve %+v", ev)
	}
	return ev[0].Operation
}
func TestRoundtripExactProofAndRetries(t *testing.T) {
	e, now := h(t, Config{})
	p := proof(1)
	register(t, e, 1, owner, p, now)
	op := store(t, e, 1, owner, p, now)
	_, err := e.ConfirmStored(1, op, proof(2), now)
	want(t, err, ErrOperation)
	ev, err := e.ConfirmStored(1, op, p, now)
	must(t, err)
	if len(ev) != 0 {
		t.Fatal("duplicate commit")
	}
	op2 := retrieve(t, e, 1, owner, now)
	v := vehicle(t, e, 1, StateReservedRetrieve)
	if v.Slot == 0 || v.Entity.valid() {
		t.Fatal("reservation freed slot or created entity")
	}
	ev, err = e.RetrieveVehicle(owner, 1, now)
	must(t, err)
	if len(ev) != 0 {
		t.Fatal("duplicate spawn request")
	}
	_, err = e.ConfirmRetrieved(1, op2, owner, p, now)
	want(t, err, ErrConflict) // prior entity generation cannot be reused
	_, err = e.ConfirmRetrieved(1, op2, peer, proof(2), now)
	want(t, err, ErrOperation)
	bad := proof(2)
	bad.Model = 88
	_, err = e.ConfirmRetrieved(1, op2, owner, bad, now)
	want(t, err, ErrProof)
	p2 := proof(2)
	_, err = e.ConfirmRetrieved(1, op2, owner, p2, now)
	must(t, err)
	v = vehicle(t, e, 1, StateOut)
	if v.Slot != 0 || v.Entity != p2 || v.Holder != owner.ID {
		t.Fatalf("bad world state %+v", v)
	}
	ev, err = e.ConfirmRetrieved(1, op2, owner, p2, now)
	must(t, err)
	if len(ev) != 0 {
		t.Fatal("repeat confirm dispatched")
	}
	ev, err = e.RetrieveVehicle(owner, 1, now)
	must(t, err)
	if len(ev) != 0 {
		t.Fatal("repeat retrieve dispatched")
	}
}
func TestTimeoutQuarantineAndLateSpawn(t *testing.T) {
	e, now := h(t, Config{ReservationTTL: time.Second})
	p := proof(1)
	register(t, e, 1, owner, p, now)
	store(t, e, 1, owner, p, now)
	op := retrieve(t, e, 1, owner, now)
	now = now.Add(2 * time.Second)
	ev, err := e.Tick(now)
	must(t, err)
	if len(ev) != 1 || ev[0].Reason != ReasonTimeout {
		t.Fatalf("missing timeout %+v", ev)
	}
	v := vehicle(t, e, 1, StateQuarantined)
	if v.Slot == 0 {
		t.Fatal("unknown spawn freed slot")
	}
	_, err = e.RetrieveVehicle(owner, 1, now)
	want(t, err, ErrState)
	_, err = e.RemoveVehicle(host, 1, now)
	want(t, err, ErrState)
	_, err = e.ConfirmRetrieved(1, op, owner, proof(2), now)
	want(t, err, ErrOperation)
	// Only trusted adapter conclusively retires exact operation and any spawned proof.
	_, err = e.ResolveRetrievalAbsent(1, op, proof(2), now)
	must(t, err)
	vehicle(t, e, 1, StateStored)
	op2 := retrieve(t, e, 1, owner, now)
	if op2 == op {
		t.Fatal("recycled operation")
	}
	_, err = e.ConfirmRetrieved(1, op, owner, proof(3), now)
	want(t, err, ErrOperation)
	_, err = e.ConfirmRetrieved(1, op2, owner, proof(2), now)
	want(t, err, ErrConflict)
	_, err = e.ConfirmRetrieved(1, op2, owner, proof(3), now)
	must(t, err)
}
func TestStoreUnknownOutcomeCannotRetrieve(t *testing.T) {
	e, now := h(t, Config{ReservationTTL: time.Second})
	p := proof(1)
	register(t, e, 1, owner, p, now)
	ev, err := e.StoreVehicle(owner, 1, desc, 0, p, now)
	must(t, err)
	op := ev[0].Operation
	_, err = e.ConfirmStored(1, op, proof(2), now)
	want(t, err, ErrProof)
	_, err = e.CancelOperation(owner, 1, op, now)
	must(t, err)
	vehicle(t, e, 1, StateQuarantined)
	_, err = e.RetrieveVehicle(owner, 1, now)
	want(t, err, ErrState)
	_, err = e.ResolveStorePresent(1, op, proof(9), now)
	want(t, err, ErrProof)
	_, err = e.ResolveStorePresent(1, op, p, now)
	must(t, err)
	vehicle(t, e, 1, StateOut)
	ev, err = e.StoreVehicle(owner, 1, desc, 0, p, now)
	must(t, err)
	op2 := ev[0].Operation
	_, err = e.ConfirmStored(1, op, p, now)
	want(t, err, ErrOperation)
	_, err = e.Tick(now.Add(2 * time.Second))
	must(t, err)
	vehicle(t, e, 1, StateQuarantined)
	_, err = e.ConfirmStored(1, op2, p, now.Add(2*time.Second))
	must(t, err)
	vehicle(t, e, 1, StateStored)
}
func TestExplicitPartyAndRevocation(t *testing.T) {
	e, now := h(t, Config{})
	p := proof(1)
	register(t, e, 1, owner, p, now)
	store(t, e, 1, owner, p, now)
	_, err := e.RetrieveVehicle(host, 1, now)
	want(t, err, ErrUnauthorized)
	_, err = e.SetSharedWithParty(owner, 1, true, now)
	must(t, err)
	_, err = e.RetrieveVehicle(peer, 1, now)
	want(t, err, ErrUnauthorized)
	_, err = e.SetPartyMember(peer, true, now)
	must(t, err)
	_, err = e.RetrieveVehicle(peer, 1, now)
	want(t, err, ErrUnauthorized)
	_, err = e.SetPartyMember(owner, true, now)
	must(t, err)
	op := retrieve(t, e, 1, peer, now)
	_, err = e.SetPartyMember(owner, false, now)
	must(t, err)
	vehicle(t, e, 1, StateQuarantined)
	_, err = e.ConfirmRetrieved(1, op, peer, proof(2), now)
	want(t, err, ErrOperation)
	_, err = e.ResolveRetrievalAbsent(1, op, EntityProof{}, now)
	must(t, err)
	_, err = e.RetrieveVehicle(peer, 1, now)
	want(t, err, ErrUnauthorized)
}
func TestIdentityGenerationAndDisconnect(t *testing.T) {
	e, now := h(t, Config{})
	p := proof(1)
	register(t, e, 1, owner, p, now)
	store(t, e, 1, owner, p, now)
	spoof := owner
	spoof.Generation++
	_, err := e.RetrieveVehicle(spoof, 1, now)
	want(t, err, ErrIdentity)
	spoof = owner
	spoof.Endpoint = peer.Endpoint
	_, err = e.RetrieveVehicle(spoof, 1, now)
	want(t, err, ErrIdentity)
	_, err = e.RebindEndpoint(owner, peer.Endpoint, now)
	want(t, err, ErrIdentity)
	op := retrieve(t, e, 1, owner, now)
	_, err = e.PlayerDisconnected(owner, now)
	must(t, err)
	vehicle(t, e, 1, StateQuarantined)
	_, err = e.RegisterPlayer(owner, false, now)
	want(t, err, ErrConflict)
	spoof = owner
	spoof.Generation++
	_, err = e.RegisterPlayer(spoof, false, now)
	want(t, err, ErrConflict)
	_, err = e.ConfirmRetrieved(1, op, owner, proof(2), now)
	want(t, err, ErrOperation)
	_, err = e.ResolveRetrievalAbsent(1, op, EntityProof{}, now)
	must(t, err)
	vehicle(t, e, 1, StateStored)
	_, err = e.RetrieveVehicle(owner, 1, now)
	want(t, err, ErrIdentity)
}
func TestModeGateAndHostTransfer(t *testing.T) {
	e, now := h(t, Config{})
	p := proof(1)
	register(t, e, 1, owner, p, now)
	store(t, e, 1, owner, p, now)
	op := retrieve(t, e, 1, owner, now)
	_, err := e.SetModeActive(false, now)
	must(t, err)
	vehicle(t, e, 1, StateQuarantined)
	_, err = e.ConfirmRetrieved(1, op, owner, proof(2), now)
	want(t, err, ErrOperation)
	_, err = e.ResolveRetrievalAbsent(1, op, EntityProof{}, now)
	must(t, err)
	_, err = e.RetrieveVehicle(owner, 1, now)
	want(t, err, ErrModeInactive)
	_, err = e.SetModeActive(true, now)
	must(t, err)
	op = retrieve(t, e, 1, owner, now)
	_, err = e.SetHost(other, now)
	must(t, err)
	vehicle(t, e, 1, StateQuarantined)
	_, err = e.ResolveRetrievalAbsent(1, op, EntityProof{}, now)
	must(t, err)
	_, err = e.SetModeActive(true, now)
	must(t, err)
	_, err = e.SetLimits(host, Limits{Slots: 2}, now)
	want(t, err, ErrUnauthorized)
	_, err = e.SetLimits(other, Limits{Slots: 2}, now)
	must(t, err)
}
func TestBoundedTombstonesAndKeyReservation(t *testing.T) {
	e, now := h(t, Config{MaxVehicles: 2, MaxEntityKeys: 3, MaxSlots: 2, InitialSlots: 2})
	p := proof(1)
	register(t, e, 1, owner, p, now)
	_, err := e.RegisterVehicle(2, peer, desc, p, now)
	want(t, err, ErrConflict)
	store(t, e, 1, owner, p, now)
	register(t, e, 2, peer, proof(2), now)
	store(t, e, 2, peer, proof(2), now)
	op := retrieve(t, e, 1, owner, now)
	_, err = e.RetrieveVehicle(peer, 2, now)
	want(t, err, ErrCapacity)
	_, err = e.ConfirmRetrieved(1, op, owner, proof(3), now)
	must(t, err)
	_, err = e.RetireOut(1, proof(3), now)
	must(t, err)
	vehicle(t, e, 1, StateRemoved)
	_, err = e.RegisterVehicle(1, owner, desc, proof(4), now)
	want(t, err, ErrConflict)
	_, err = e.RegisterVehicle(3, owner, desc, proof(4), now)
	want(t, err, ErrCapacity)
}
func TestConcurrentRetrieveSingleReservation(t *testing.T) {
	e, now := h(t, Config{})
	p := proof(1)
	register(t, e, 1, owner, p, now)
	store(t, e, 1, owner, p, now)
	for _, a := range []Actor{owner, peer, other} {
		_, err := e.SetPartyMember(a, true, now)
		must(t, err)
	}
	_, err := e.SetSharedWithParty(owner, 1, true, now)
	must(t, err)
	var wg sync.WaitGroup
	winners := make(chan Event, 3)
	for _, a := range []Actor{owner, peer, other} {
		wg.Add(1)
		go func(a Actor) {
			defer wg.Done()
			ev, err := e.RetrieveVehicle(a, 1, now)
			if err == nil && len(ev) == 1 {
				winners <- ev[0]
			}
		}(a)
	}
	wg.Wait()
	close(winners)
	if len(winners) != 1 {
		t.Fatalf("retrieval dispatched %d times", len(winners))
	}
	vehicle(t, e, 1, StateReservedRetrieve)
}
func TestSlotLimitsAndStoragePolicy(t *testing.T) {
	e, now := h(t, Config{InitialSlots: 1, MaxSlots: 1})
	register(t, e, 1, owner, proof(1), now)
	register(t, e, 2, owner, proof(2), now)
	_, err := e.SetLimits(host, Limits{Slots: 1, Policy: StorePartyOnly}, now)
	must(t, err)
	_, err = e.StoreVehicle(owner, 1, desc, 0, proof(1), now)
	want(t, err, ErrUnauthorized)
	_, err = e.SetPartyMember(owner, true, now)
	must(t, err)
	store(t, e, 1, owner, proof(1), now)
	_, err = e.StoreVehicle(owner, 2, desc, 0, proof(2), now)
	want(t, err, ErrCapacity)
	_, err = e.SetLimits(host, Limits{Slots: 0}, now)
	want(t, err, ErrCapacity)
	_, err = e.RemoveVehicle(owner, 1, now)
	must(t, err)
	store(t, e, 2, owner, proof(2), now)
}
func TestClosedAndBadConfig(t *testing.T) {
	for _, c := range []Config{{MaxPlayers: 5}, {MaxVehicles: 257}, {MaxVehicles: 5, MaxEntityKeys: 4}, {MaxSlots: 33}, {ReservationTTL: 2 * time.Minute}} {
		_, err := NewEngine(c)
		want(t, err, ErrInvalidConfig)
	}
	e, now := h(t, Config{})
	register(t, e, 1, owner, proof(1), now)
	ev, err := e.StoreVehicle(owner, 1, desc, 0, proof(1), now)
	must(t, err)
	op := ev[0].Operation
	_, err = e.Tick(now.Add(-time.Second))
	want(t, err, ErrClock)
	_, err = e.CloseSession(now)
	must(t, err)
	vehicle(t, e, 1, StateQuarantined)
	_, err = e.ConfirmStored(1, op, proof(1), now)
	want(t, err, ErrClosed)
}
