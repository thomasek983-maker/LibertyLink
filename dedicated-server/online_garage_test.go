package main

import (
	"encoding/binary"
	"errors"
	"net"
	"sync/atomic"
	"testing"
	"time"

	"libertylink/dedicated-server/garage"
)

// Never a production witness. Synthetic exact observations exercise only
// the relay identity/effect transaction boundary.
type fakeGarageWitness struct {
	stable                                                    bool
	meta                                                      map[string]WorldEntity
	proofs                                                    map[string]garage.EntityProof
	replicas, notExclusive, noAccess, stale, spoof, badSerial map[string]bool
	receipts                                                  map[garage.OpID]garageEffectObservation
}

func (f *fakeGarageWitness) stableEffectRegistry() bool { return f.stable }
func (f *fakeGarageWitness) held(key string, p nativePeer) (garageHeldObservation, bool) {
	proof, ok := f.proofs[key]
	if !ok {
		return garageHeldObservation{}, false
	}
	m := f.meta[key]
	o := garageHeldObservation{peer: p.id, poseSeq: p.seq, received: p.seen, seatSeen: m.Seen, seatSerial: m.Target, nonReplica: !f.replicas[key], exclusive: !f.notExclusive[key], atGarage: !f.noAccess[key], entity: proof, descriptor: garage.Descriptor{Model: proof.Model}}
	if f.stale[key] {
		o.poseSeq--
	}
	if f.spoof[key] {
		o.peer++
	}
	if f.badSerial[key] {
		o.seatSerial++
	}
	return o, true
}
func (f *fakeGarageWitness) access(key string, p nativePeer) (uint64, uint32, time.Time, bool) {
	return p.id, p.seq, p.seen, !f.noAccess[key]
}
func (f *fakeGarageWitness) effect(op garagePendingOp) (garageEffectObservation, bool) {
	o, ok := f.receipts[op.op]
	return o, ok
}

type garageRelayHarness struct {
	a                  garageRelay
	f                  *fakeGarageWitness
	host, guest, third string
	peers              map[string]nativePeer
	world              map[uint64]WorldEntity
	story              storyHost
	n                  time.Time
}

func garageTestPeer(id uint64, port int, seq uint32, now time.Time) nativePeer {
	p := nativePeer{address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port}, id: id, seq: seq, seen: now}
	copy(p.data[:8], nativeDown)
	binary.BigEndian.PutUint64(p.data[8:16], id)
	binary.BigEndian.PutUint32(p.data[16:20], seq)
	binary.BigEndian.PutUint32(p.data[36:40], 8)
	binary.BigEndian.PutUint64(p.data[40:48], id)
	return p
}
func garageFixtureProof(id uint64) garage.EntityProof {
	return garage.EntityProof{Key: garage.EntityKey{ID: id, Generation: 1}, Model: garageModelHash(8)}
}
func garageSetup() *garageRelayHarness {
	n := time.Unix(100, 0)
	h, g, q := garageTestPeer(91, 31001, 1, n), garageTestPeer(92, 31002, 1, n), garageTestPeer(93, 31003, 1, n)
	f := &fakeGarageWitness{stable: true, meta: map[string]WorldEntity{}, proofs: map[string]garage.EntityProof{h.address.String(): garageFixtureProof(500), g.address.String(): garageFixtureProof(600)}, replicas: map[string]bool{}, notExclusive: map[string]bool{}, noAccess: map[string]bool{}, stale: map[string]bool{}, spoof: map[string]bool{}, badSerial: map[string]bool{}, receipts: map[garage.OpID]garageEffectObservation{}}
	x := &garageRelayHarness{f: f, host: h.address.String(), guest: g.address.String(), third: q.address.String(), peers: map[string]nativePeer{h.address.String(): h, g.address.String(): g, q.address.String(): q}, world: map[uint64]WorldEntity{}, n: n}
	x.a.source = f
	for k, p := range x.peers {
		m := WorldEntity{ID: p.id, Owner: p.id, Kind: worldPlayer, Op: worldSpawn, Model: 1, State: worldDriverSeatMap, Flags: 8<<12 | 1<<8, Target: 1, Seen: n}
		x.world[p.id] = m
		f.meta[k] = m
	}
	x.story = storyHost{id: h.id, endpoint: x.host, epoch: 1, seen: n}
	return x
}
func (x *garageRelayHarness) onFoot(key string) {
	p := x.peers[key]
	clear(p.data[36:52])
	x.peers[key] = p
	delete(x.f.proofs, key)
}
func (x *garageRelayHarness) drive(key string, proof garage.EntityProof) {
	p := x.peers[key]
	binary.BigEndian.PutUint32(p.data[36:40], 8)
	binary.BigEndian.PutUint64(p.data[40:48], p.id)
	binary.BigEndian.PutUint32(p.data[48:52], 0)
	x.peers[key] = p
	x.f.proofs[key] = proof
}
func (x *garageRelayHarness) advance(d time.Duration) {
	x.n = x.n.Add(d)
	x.story.seen = x.n
	for k, p := range x.peers {
		p.seq++
		p.seen = x.n
		binary.BigEndian.PutUint32(p.data[16:20], p.seq)
		x.peers[k] = p
		m := x.world[p.id]
		m.Seen = x.n
		x.world[p.id] = m
		x.f.meta[k] = m
	}
}
func gOK(t *testing.T, e error) {
	t.Helper()
	if e != nil {
		t.Fatal(e)
	}
}
func gWant(t *testing.T, e, w error) {
	t.Helper()
	if !errors.Is(e, w) {
		t.Fatalf("got %v want %v", e, w)
	}
}
func (x *garageRelayHarness) open(t *testing.T) {
	t.Helper()
	gOK(t, x.a.enable(x.host, x.story.epoch, x.story, x.peers, x.world, false, x.n))
	gOK(t, x.a.join(x.guest, x.story, x.peers, x.world, false, x.n))
}
func (x *garageRelayHarness) claim(t *testing.T) garage.VehicleID {
	t.Helper()
	id, e := x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
	gOK(t, e)
	if id == 0 {
		t.Fatal("zero claim")
	}
	return id
}
func (x *garageRelayHarness) state(t *testing.T, id garage.VehicleID, s garage.State) garage.Vehicle {
	t.Helper()
	v, ok := x.a.engine.Vehicle(id)
	if !ok || v.State != s {
		t.Fatalf("state %+v want %v", v, s)
	}
	return v
}
func (x *garageRelayHarness) store(t *testing.T, id garage.VehicleID) garage.OpID {
	t.Helper()
	ev, e := x.a.store(x.host, id, 0, x.story, x.peers, x.world, false, x.n)
	gOK(t, e)
	if len(ev) != 1 || ev[0].Type != garage.EventOperationReserved {
		t.Fatalf("bad store %+v", ev)
	}
	x.state(t, id, garage.StateReservedStore)
	return ev[0].Operation
}
func (x *garageRelayHarness) receipt(id garage.OpID, outcome garageOutcome, entity garage.EntityProof) garageEffectObservation {
	op := x.a.pending[id]
	return garageEffectObservation{epoch: op.epoch, vehicle: op.vehicle, op: id, direction: op.direction, actor: op.actor, sealed: true, outcome: outcome, entity: entity, received: x.n}
}
func (x *garageRelayHarness) sync() { x.a.sync(x.story, x.peers, x.world, false, x.n) }
func TestGarageRelayProductionDisabled(t *testing.T) {
	x := garageSetup()
	var a garageRelay
	gWant(t, a.enable(x.host, 1, x.story, x.peers, x.world, false, x.n), errGarageDisabled)
	a.sync(x.story, x.peers, x.world, false, x.n)
	if a.engine != nil || a.enabled {
		t.Fatal("production enabled")
	}
	x.f.stable = false
	gWant(t, x.a.enable(x.host, 1, x.story, x.peers, x.world, false, x.n), errGarageDisabled)
}
func TestGarageRelayIdentityProofAndExclusiveVehicle(t *testing.T) {
	x := garageSetup()
	gWant(t, x.a.enable(x.guest, 1, x.story, x.peers, x.world, false, x.n), errGarageGate)
	gWant(t, x.a.enable(x.host, 2, x.story, x.peers, x.world, false, x.n), errGarageGate)
	gWant(t, x.a.enable(x.host, 1, x.story, x.peers, x.world, true, x.n), errGarageGate)
	x.open(t)
	for _, m := range []map[string]bool{x.f.replicas, x.f.notExclusive, x.f.noAccess, x.f.stale, x.f.spoof, x.f.badSerial} {
		m[x.host] = true
		_, e := x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
		gWant(t, e, errGarageProof)
		m[x.host] = false
	}
	p := x.peers[x.host]
	world := x.world[p.id]
	bad := world
	bad.Op = worldDespawn
	x.world[p.id] = bad
	_, e := x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
	gWant(t, e, errGarageProof)
	x.world[p.id] = world
	bad = world
	bad.Flags |= 1
	x.world[p.id] = bad
	_, e = x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
	gWant(t, e, errGarageProof)
	x.world[p.id] = world
	q := x.peers[x.third]
	old := q
	binary.BigEndian.PutUint64(q.data[40:48], p.id)
	binary.BigEndian.PutUint32(q.data[48:52], 1)
	x.peers[x.third] = q
	_, e = x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
	gWant(t, e, errGarageProof)
	x.peers[x.third] = old
	orig := x.f.proofs[x.host]
	x.f.proofs[x.host] = garageFixtureProof(p.id)
	_, e = x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
	gWant(t, e, errGarageProof)
	x.f.proofs[x.host] = orig
	x.world[orig.Key.ID] = WorldEntity{ID: orig.Key.ID, Kind: worldVehicle, Op: worldSpawn}
	_, e = x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
	gWant(t, e, errGarageProof)
	delete(x.world, orig.Key.ID)
	id := x.claim(t)
	again, e := x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
	gOK(t, e)
	if id != again {
		t.Fatal("duplicate virtual claim")
	}
}
func TestGarageRelayExactSealedStoreRetrieveProof(t *testing.T) {
	x := garageSetup()
	x.open(t)
	id := x.claim(t)
	op := x.store(t, id)
	old := x.f.proofs[x.host]
	second, e := x.a.store(x.host, id, 0, x.story, x.peers, x.world, false, x.n)
	gOK(t, e)
	if len(second) != 0 {
		t.Fatal("duplicate store dispatched")
	}
	bad := x.receipt(op, garageStoreAbsent, old)
	bad.sealed = false
	x.f.receipts[op] = bad
	x.sync()
	x.state(t, id, garage.StateReservedStore)
	bad = x.receipt(op, garageStoreAbsent, old)
	bad.actor.Generation++
	x.f.receipts[op] = bad
	x.sync()
	x.state(t, id, garage.StateReservedStore)
	bad = x.receipt(op, garageStoreAbsent, old)
	bad.epoch++
	x.f.receipts[op] = bad
	x.sync()
	x.state(t, id, garage.StateReservedStore)
	bad = x.receipt(op, garageStoreAbsent, old)
	bad.entity = garageFixtureProof(999)
	x.f.receipts[op] = bad
	x.sync()
	x.state(t, id, garage.StateReservedStore)
	x.f.receipts[op] = x.receipt(op, garageStoreAbsent, old)
	x.sync()
	x.state(t, id, garage.StateReservedStore) // current driver still proves old vehicle present
	x.onFoot(x.host)
	x.advance(time.Second)
	x.f.receipts[op] = x.receipt(op, garageStoreAbsent, old)
	x.sync()
	x.state(t, id, garage.StateStored)
	if len(x.a.pending) != 0 {
		t.Fatal("sealed store remained pending")
	}
	x.f.noAccess[x.host] = true
	_, e = x.a.retrieve(x.host, id, x.story, x.peers, x.world, false, x.n)
	gWant(t, e, errGarageProof)
	x.f.noAccess[x.host] = false
	ev, e := x.a.retrieve(x.host, id, x.story, x.peers, x.world, false, x.n)
	gOK(t, e)
	op2 := ev[0].Operation
	x.state(t, id, garage.StateReservedRetrieve)
	newProof := garageFixtureProof(700)
	x.f.receipts[op2] = x.receipt(op2, garageRetrievedPresent, newProof)
	x.sync()
	x.state(t, id, garage.StateReservedRetrieve)
	// A sealed receipt alone is not enough; newly verified actual held entity.
	x.drive(x.host, newProof)
	x.advance(time.Second)
	x.f.receipts[op2] = x.receipt(op2, garageRetrievedPresent, newProof)
	x.sync()
	v := x.state(t, id, garage.StateOut)
	if v.Entity != newProof || v.Slot != 0 || len(x.a.pending) != 0 {
		t.Fatalf("invalid committed proof %+v", v)
	}
	again, e := x.a.claim(x.host, x.story, x.peers, x.world, false, x.n)
	gOK(t, e)
	if again != id {
		t.Fatal("retrieved entity got duplicate virtual ID")
	}
}
func TestGarageRelayUnknownOutcomeAndLateSpawn(t *testing.T) {
	x := garageSetup()
	x.open(t)
	id := x.claim(t)
	op := x.store(t, id)
	old := x.f.proofs[x.host]
	x.onFoot(x.host)
	x.advance(time.Second)
	x.f.receipts[op] = x.receipt(op, garageStoreAbsent, old)
	x.sync()
	ev, e := x.a.retrieve(x.host, id, x.story, x.peers, x.world, false, x.n)
	gOK(t, e)
	op2 := ev[0].Operation
	x.advance(31 * time.Second)
	x.sync()
	v := x.state(t, id, garage.StateQuarantined)
	if v.Slot == 0 || len(x.a.pending) != 1 {
		t.Fatal("timeout released unknown slot")
	}
	newProof := garageFixtureProof(700)
	x.drive(x.host, newProof)
	x.advance(time.Millisecond)
	x.f.receipts[op2] = x.receipt(op2, garageRetrievedPresent, newProof)
	x.sync()
	x.state(t, id, garage.StateQuarantined)
	_, e = x.a.retrieve(x.host, id, x.story, x.peers, x.world, false, x.n)
	gWant(t, e, errGarageProof)
	x.onFoot(x.host)
	x.advance(time.Millisecond)
	_, e = x.a.retrieve(x.host, id, x.story, x.peers, x.world, false, x.n)
	gWant(t, e, garage.ErrState)
	x.drive(x.host, newProof)
	x.advance(time.Millisecond)
	bad := x.receipt(op2, garageRetrieveNeverDispatched, newProof)
	x.f.receipts[op2] = bad
	x.sync()
	x.state(t, id, garage.StateQuarantined)
	x.f.receipts[op2] = x.receipt(op2, garageRetrieveRetiredAbsent, newProof)
	x.sync()
	x.state(t, id, garage.StateQuarantined)
	x.onFoot(x.host)
	x.advance(time.Second)
	x.f.receipts[op2] = x.receipt(op2, garageRetrieveRetiredAbsent, newProof)
	x.sync()
	x.state(t, id, garage.StateStored)
	ev, e = x.a.retrieve(x.host, id, x.story, x.peers, x.world, false, x.n)
	gOK(t, e)
	op3 := ev[0].Operation
	if op3 == op2 {
		t.Fatal("stale op recycled")
	}
	x.drive(x.host, newProof)
	x.advance(time.Second)
	x.f.receipts[op3] = x.receipt(op3, garageRetrievedPresent, newProof)
	x.sync()
	x.state(t, id, garage.StateReservedRetrieve) // retired proof cannot be reused
}
func TestGarageRelayMissionEpochAndDisconnect(t *testing.T) {
	x := garageSetup()
	x.open(t)
	id := x.claim(t)
	op := x.store(t, id)
	x.story.active = true
	x.story.epoch++
	x.sync()
	if x.a.enabled {
		t.Fatal("mission didn't suspend")
	}
	x.state(t, id, garage.StateQuarantined)
	x.story.active = false
	x.story.epoch++
	gWant(t, x.a.enable(x.host, x.story.epoch, x.story, x.peers, x.world, false, x.n), errGaragePending)
	x.f.receipts[op] = x.receipt(op, garageStoreStillPresent, x.f.proofs[x.host])
	x.sync()
	x.state(t, id, garage.StateOut)
	gOK(t, x.a.enable(x.host, x.story.epoch, x.story, x.peers, x.world, false, x.n))
	if _, ok := x.a.engine.Vehicle(id); ok {
		t.Fatal("old epoch garage restored")
	}
	gOK(t, x.a.join(x.guest, x.story, x.peers, x.world, false, x.n))
	old := x.peers[x.guest]
	delete(x.peers, x.guest)
	x.sync()
	x.peers[x.guest] = old
	gWant(t, x.a.join(x.guest, x.story, x.peers, x.world, false, x.n), errGaragePeer)
}
func TestGarageRelayNoUnallocatedWireIngress(t *testing.T) {
	relay, e := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	gOK(t, e)
	var count atomic.Int32
	done := make(chan error, 1)
	go func() { done <- nativeServeCount(relay, &count) }()
	defer func() { relay.Close(); <-done }()
	c, e := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
	gOK(t, e)
	defer c.Close()
	b := sampleNative(19, 1, 1)
	copy(b[:8], "LLGAUP00")
	_, e = c.Write(b)
	gOK(t, e)
	_ = c.SetReadDeadline(time.Now().Add(180 * time.Millisecond))
	buf := make([]byte, 1200)
	_, e = c.Read(buf)
	if e == nil {
		t.Fatal("unallocated garage magic returned reply")
	}
	if count.Load() != 0 {
		t.Fatal("unallocated magic registered peer")
	}
	_, e = c.Write(sampleNative(19, 2, 1))
	gOK(t, e)
	_ = c.SetReadDeadline(time.Now().Add(time.Second))
	n, e := c.Read(buf)
	gOK(t, e)
	if n != nativePacket || string(buf[:8]) != nativeDown || count.Load() != 1 {
		t.Fatal("native pose relay changed")
	}
}
