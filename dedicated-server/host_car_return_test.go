// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func returnQuery(id, inc uint64, nonce uint32) []byte {
	b := make([]byte, hostCarReturnQuerySize)
	copy(b, hostCarReturnQuery)
	binary.BigEndian.PutUint64(b[8:16], id)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint32(b[24:28], nonce)
	b[28] = 1
	return b
}
func returnMapWire(v carReturnMapWire) []byte {
	b := make([]byte, hostCarReturnMapSize)
	copy(b, hostCarReturnMap)
	for i, x := range []uint64{v.host, v.inc, v.guest, v.oldEntity, v.newEntity} {
		binary.BigEndian.PutUint64(b[8+i*8:16+i*8], x)
	}
	for i, x := range []uint32{v.epoch, v.seq, v.cut, v.model, v.instance} {
		binary.BigEndian.PutUint32(b[48+i*4:52+i*4], x)
	}
	return b
}
func returnAckWire(v carReturnMapWire, disposition byte) []byte {
	b := returnMapWire(v)
	copy(b, hostCarReturnAck)
	binary.BigEndian.PutUint64(b[8:16], v.guest)
	binary.BigEndian.PutUint64(b[24:32], v.host)
	b[68] = disposition
	return b
}
func returnPoseWire(id uint64, seq uint32, car uint32, owner uint64, seat, instance uint32, named bool) []byte {
	b := sampleNative(id, seq, 1)
	binary.BigEndian.PutUint32(b[36:40], car)
	binary.BigEndian.PutUint64(b[40:48], owner)
	binary.BigEndian.PutUint32(b[48:52], seat)
	if named {
		copy(b, identifiedUp)
		b = append(b, 0, 0, 0, 0)
		binary.BigEndian.PutUint32(b[52:56], instance)
	}
	return b
}

type returnFixture struct {
	t     *testing.T
	now   time.Time
	h     storyHost
	peers map[string]nativePeer
	keys  [3]string
	w     hostWorldAuthority
	world map[uint64]WorldEntity
	s     hostCarClaims
	model uint32
	cut   uint32
}

func newReturnFixture(t *testing.T) *returnFixture {
	f := &returnFixture{t: t, now: time.Unix(1000, 0), model: returnCarModel(5), peers: map[string]nativePeer{}, world: map[uint64]WorldEntity{}}
	for i := range f.keys {
		p := peerAt(uint64(i+1), 2000+i, 1, 0, 0, f.now)
		p.seq = 1
		p.returnPose = rawCarReturnPose{valid: true, named: true}
		f.keys[i] = endpointOf(p)
		f.peers[f.keys[i]] = p
	}
	f.h = storyHost{id: 1, epoch: 4, endpoint: f.keys[0], seen: f.now}
	f.s.sync(f.peers, f.h, f.now)
	f.w.sync(f.world, f.h, f.now)
	f.commit(100, 101)
	return f
}
func (f *returnFixture) peer(i int) nativePeer { return f.peers[f.keys[i]] }
func (f *returnFixture) cap(i int, nonce uint32) []byte {
	return updateCarReturnCapability(f.peers, f.keys[i], f.h, returnQuery(uint64(i+1), 9, nonce), 9, f.now)
}
func (f *returnFixture) allCaps() {
	for i := range f.keys {
		if p := f.cap(i, 1); p == nil || p[40] != 3 {
			f.t.Fatal("cap refused", i)
		}
	}
}
func (f *returnFixture) state(i int) byte { return f.s.claims[uint64(i+1)].state }
func (f *returnFixture) commit(ids ...uint64) {
	f.t.Helper()
	f.cut++
	records := []WorldEntity{}
	for _, id := range ids {
		records = append(records, WorldEntity{ID: id, Owner: 1, Kind: worldVehicle, Op: worldSpawn, Model: f.model, X: 2})
	}
	v, ok := parseHostWorldChunk(hostWorldWire(1, 9, 4, f.cut, hostWorldVehicle, 0, 1, records))
	if !ok || !f.w.apply(f.world, f.peers, f.h, f.peer(0), v, 9, false, f.now) {
		f.t.Fatal("invalid fixture commit", f.cut, ids)
	}
}
func (f *returnFixture) ackCut(i int) {
	p := f.peer(i)
	f.s.noteReturnCutAck(p, f.h, &f.w, f.w.status(p.id, 9, f.h, 1, f.now), f.now)
}
func (f *returnFixture) step(d time.Duration) {
	f.now = f.now.Add(d)
	f.h.seen = f.now
	for i := range f.keys {
		p := f.peer(i)
		p.seen = f.now
		f.peers[f.keys[i]] = p
	}
	f.s.sync(f.peers, f.h, f.now)
	f.s.syncReturn(f.peers, f.h, f.now)
}
func (f *returnFixture) pose(i int, car uint32, owner uint64, seat, instance uint32, named, sanitize bool) {
	p := f.peer(i)
	p.seq++
	p.seen = f.now
	p.returnPose = rawCarReturnPose{valid: true, named: named, car: car, owner: owner, seat: seat, instance: instance}
	p.instance = instance
	p.identified = p.identified || named
	if sanitize {
		clear(p.data[36:52])
	} else {
		binary.BigEndian.PutUint32(p.data[36:40], car)
		binary.BigEndian.PutUint64(p.data[40:48], owner)
		binary.BigEndian.PutUint32(p.data[48:52], seat)
	}
	f.peers[f.keys[i]] = p
	f.s.syncReturn(f.peers, f.h, f.now)
}
func (f *returnFixture) ask(i int, seq uint32, id uint64, op byte) bool {
	v, ok := parseHostCarWire(carWire(hostCarReturnRequest, uint64(i+1), 9, 1, 4, seq, id, op), hostCarReturnRequest)
	return ok && f.s.requestReturn(f.peer(i), f.h, f.peers, &f.w, v, 9, f.now)
}
func (f *returnFixture) say(actor, guest int, seq uint32, id uint64, op byte) bool {
	v, ok := parseHostCarWire(carWire(hostCarReturnDecision, uint64(guest+1), 9, 1, 4, seq, id, op), hostCarReturnDecision)
	return ok && f.s.decideReturn(f.peer(actor), f.h, f.peers, &f.w, v, 9, f.now)
}
func (f *returnFixture) take(i int, id uint64) {
	f.t.Helper()
	if !f.ask(i, 1, id, hostCarAsk) || !f.say(0, i, 1, id, hostCarGranted) {
		f.t.Fatal("ask/grant failed")
	}
	f.pose(i, 5, uint64(i+1), 0, uint32(40+i), true, false)
	if !f.say(0, i, 1, id, hostCarTaken) {
		f.t.Fatal("take failed")
	}
}
func (f *returnFixture) mapValue(i int, old, new uint64) carReturnMapWire {
	return carReturnMapWire{host: 1, inc: 9, guest: uint64(i + 1), oldEntity: old, newEntity: new, epoch: 4, seq: 1, cut: f.cut, model: f.model, instance: uint32(40 + i)}
}
func (f *returnFixture) bind(actor int, v carReturnMapWire) bool {
	return f.s.bindReturn(f.peer(actor), f.h, f.peers, &f.w, v, 9, f.now)
}
func (f *returnFixture) ack(actor int, v carReturnMapWire, state byte) bool {
	return f.s.ackReturn(f.peer(actor), f.h, f.peers, &f.w, carReturnAckWire{v, state}, 9, f.now)
}

// report runs the relay's real send; only a socket that took the whole receipt
// makes a cut answerable.
func (f *returnFixture) report(i int, open bool) {
	f.t.Helper()
	conn, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		f.t.Fatal(err)
	}
	if !open {
		conn.Close()
	}
	defer conn.Close()
	f.s.reportReturn(conn, f.peers, f.h, &f.w, uint64(i+1), 9, f.now)
}

func TestHostCarReturnCapabilityAndMode(t *testing.T) {
	f := newReturnFixture(t)
	if f.cap(1, 1)[40] != 1 || f.ask(1, 1, 100, hostCarAsk) {
		t.Fatal("guest unilateral opt-in")
	}
	if f.cap(0, 1)[40] != 3 || f.cap(1, 2)[40] != 3 {
		t.Fatal("mutual cap missing")
	}
	prior := f.peer(1).returnCap.seen
	f.step(time.Second)
	if f.cap(1, 2) == nil || f.peer(1).returnCap.seen != prior || f.cap(1, 1) != nil {
		t.Fatal("duplicate/replay renewed cap")
	}
	b := returnQuery(2, 9, 3)
	for _, pos := range []int{28, 29, 30, 31, 16, 8} {
		bad := append([]byte(nil), b...)
		bad[pos] ^= 1
		if updateCarReturnCapability(f.peers, f.keys[1], f.h, bad, 9, f.now) != nil {
			t.Fatal("invalid capability", pos)
		}
	}
	// A valid V3 claim excludes a legacy competing claimant and vice versa.
	if !f.ask(1, 1, 100, hostCarAsk) {
		t.Fatal("v3 ask")
	}
	v, _ := parseHostCarWire(carWire(hostCarRequest, 2, 9, 1, 4, 1, 100, hostCarAsk), hostCarRequest)
	if f.s.request(f.peer(1), f.h, &f.w, v, 9, f.now) {
		t.Fatal("mode downgrade of existing claim")
	}
	v.guest = 3
	if !f.s.request(f.peer(2), f.h, &f.w, v, 9, f.now) || f.state(2) != hostCarRefused {
		t.Fatal("legacy failed arbitration against V3")
	}
	if got := f.s.packet(2, 2, 9); string(got[:8]) != hostCarReturnState {
		t.Fatal("wrong mode response")
	}
	if got := f.s.packet(3, 3, 9); string(got[:8]) != hostCarState {
		t.Fatal("legacy received v3 response")
	}
	f = newReturnFixture(t)
	f.allCaps()
	v.guest = 2
	if !f.s.request(f.peer(1), f.h, &f.w, v, 9, f.now) || !f.ask(2, 1, 100, hostCarAsk) || f.state(2) != hostCarRefused {
		t.Fatal("v3 arbitration against legacy")
	}
	// Nonces wrap, but 0 is invalid. No replay across wrap refreshes.
	f = newReturnFixture(t)
	if f.cap(0, 0xffffffff) == nil || f.cap(0, 1) == nil || f.cap(0, 0xffffffff) != nil || f.cap(0, 0) != nil {
		t.Fatal("nonce wrap")
	}
	f.h.epoch++
	if f.cap(0, 1) != nil || f.cap(0, 0xffffffff) != nil || f.cap(0, 2) == nil {
		t.Fatal("old nonce crossed host epoch")
	}

}
func TestHostCarReturnRawPoseTransitions(t *testing.T) {
	f := newReturnFixture(t)
	f.allCaps()
	f.take(1, 100)
	if f.ask(1, 1, 100, hostCarGiveUp) || f.state(1) != hostCarTaken {
		t.Fatal("command fabricated return")
	}
	p := f.peer(1)
	p.returnPose = rawCarReturnPose{valid: true, named: true}
	f.peers[f.keys[1]] = p
	f.s.syncReturn(f.peers, f.h, f.now)
	if f.state(1) != hostCarTaken {
		t.Fatal("same accepted sequence initiated return")
	}
	f.pose(1, 0, 0, 0, 0, true, false)
	if f.state(1) != hostCarReturning || !f.ask(1, 1, 100, hostCarGiveUp) {
		t.Fatal("genuine new raw foot did not return")
	}
	for _, x := range []struct {
		name            string
		car             uint32
		owner           uint64
		seat, instance  uint32
		named, sanitize bool
	}{
		{"sanitized passenger", 5, 1, 2, 41, true, true}, {"different same-model car", 5, 2, 0, 42, true, false}, {"different model", 6, 2, 0, 41, true, false}, {"legacy foot", 0, 0, 0, 0, false, false}, {"unnamed self-driver", 5, 2, 0, 0, true, false},
	} {
		t.Run(x.name, func(t *testing.T) {
			f := newReturnFixture(t)
			f.allCaps()
			f.take(1, 100)
			f.pose(1, x.car, x.owner, x.seat, x.instance, x.named, x.sanitize)
			if f.state(1) != hostCarFailed {
				t.Fatal("ambiguous raw transition survived")
			}
			f.pose(1, 0, 0, 0, 0, true, false)
			if f.state(1) != hostCarFailed {
				t.Fatal("later foot resurrected failed claim")
			}
		})
	}
	f = newReturnFixture(t)
	f.allCaps()
	if !f.ask(1, 1, 100, hostCarAsk) || !f.say(0, 1, 1, 100, hostCarGranted) {
		t.Fatal("grant")
	}
	f.pose(1, 6, 2, 0, 41, true, false)
	if f.say(0, 1, 1, 100, hostCarTaken) {
		t.Fatal("wrong model taken")
	}
	f.pose(1, 5, 2, 0, 41, true, true)
	if f.say(0, 1, 1, 100, hostCarTaken) {
		t.Fatal("sanitized raw driver taken")
	}
	f.pose(1, 5, 2, 0, 41, true, false)
	if !f.say(0, 1, 1, 100, hostCarTaken) {
		t.Fatal("short ID mapped to exact model not taken")
	}
}
func TestHostCarReturnCurrentCutProof(t *testing.T) {
	f := newReturnFixture(t)
	f.allCaps()
	f.take(1, 100)
	f.pose(1, 0, 0, 0, 0, true, false)
	v := f.mapValue(1, 100, 102)
	v.cut++
	if f.bind(0, v) {
		t.Fatal("ahead-of-cut bound")
	}
	f.commit(100, 101, 102)
	v.cut = f.cut
	f.ackCut(0)
	if f.bind(0, v) {
		t.Fatal("old ID still live")
	}
	f.commit(101, 102)
	v.cut = f.cut
	if f.bind(0, v) {
		t.Fatal("no emitted host status ack")
	}
	f.ackCut(1)
	if f.bind(0, v) {
		t.Fatal("guest status ack granted authority")
	}
	f.ackCut(0)
	for _, bad := range []carReturnMapWire{func() carReturnMapWire { q := v; q.inc++; return q }(), func() carReturnMapWire { q := v; q.epoch++; return q }(), func() carReturnMapWire { q := v; q.cut--; return q }(), func() carReturnMapWire { q := v; q.seq++; return q }(), func() carReturnMapWire { q := v; q.model++; return q }(), func() carReturnMapWire { q := v; q.instance++; return q }(), func() carReturnMapWire { q := v; q.newEntity = 101; return q }()} {
		if f.bind(0, bad) {
			t.Fatal("bad bound", bad)
		}
	}
	wrongHost := f.peer(0)
	wrongHost.address = f.peer(2).address
	if f.s.bindReturn(wrongHost, f.h, f.peers, &f.w, v, 9, f.now) {
		t.Fatal("same host ID from wrong endpoint")
	}
	if f.bind(1, v) || !f.bind(0, v) || f.state(1) != hostCarBound {
		t.Fatal("endpoint binding rejected")
	}
	original := f.s.claims[2].returnProof.proofAt
	f.step(300 * time.Millisecond)
	if !f.bind(0, v) || f.s.claims[2].returnProof.proofAt != original {
		t.Fatal("duplicate renewed or rejected")
	}
	r := f.s.returnPacket(2, 2, 9, f.h, &f.w, f.now)
	if len(r) != 80 || binary.BigEndian.Uint16(r[76:78]) != 300 || r[78] != hostCarBound || f.s.returnPacket(3, 2, 9, f.h, &f.w, f.now) != nil {
		t.Fatal("receipt age or audience")
	}
	f.step(301 * time.Millisecond)
	if f.bind(0, v) || f.s.returnPacket(2, 2, 9, f.h, &f.w, f.now) != nil || f.ack(1, v, hostCarApplied) {
		t.Fatal("stale proof accepted")
	}
	f.commit(101, 102, 103)
	v2 := v
	v2.cut = f.cut
	f.ackCut(0)
	swapped := v2
	swapped.newEntity = 103
	if f.bind(0, swapped) || f.ack(1, v, hostCarApplied) || !f.bind(0, v2) {
		t.Fatal("nonimmutable or stale cut refresh")
	}
	f.report(1, true)
	if f.ack(0, v2, hostCarApplied) || f.ack(2, v2, hostCarApplied) || !f.ack(1, v2, hostCarApplied) || !f.ack(1, v2, hostCarApplied) || f.ack(1, v2, hostCarFailed) || f.bind(0, v2) {
		t.Fatal("terminal idempotence")
	}
	if got := f.s.returnPacket(1, 2, 9, f.h, &f.w, f.now); len(got) != 80 || got[78] != hostCarApplied {
		t.Fatal("terminal mapping missing")
	}
}

// lateReturn has one mapping bound to one cut and, if asked, really sent.
func lateReturn(t *testing.T, sent bool) (*returnFixture, carReturnMapWire) {
	t.Helper()
	f := newReturnFixture(t)
	f.allCaps()
	f.take(1, 100)
	f.pose(1, 0, 0, 0, 0, true, false)
	f.commit(101, 102)
	f.ackCut(0)
	v := f.mapValue(1, 100, 102)
	if !f.bind(0, v) {
		t.Fatal("bind")
	}
	if sent {
		f.report(1, true)
	}
	return f, v
}

// nextCut advances 200 ms of ordinary play: both sides keep their opt-in alive.
func (f *returnFixture) nextCut(ids ...uint64) uint32 {
	f.t.Helper()
	f.step(200 * time.Millisecond)
	for i := range f.keys {
		if f.now.Sub(f.peer(i).returnCap.seen) >= time.Second {
			f.cap(i, f.peer(i).returnCap.nonce+1)
		}
	}
	f.commit(ids...)
	f.ackCut(0)
	return f.cut
}
func TestHostCarReturnLateAnswerWholeLease(t *testing.T) {
	for _, rebind := range []bool{false, true} {
		for _, result := range []byte{hostCarApplied, hostCarFailed} {
			f, v := lateReturn(t, true)
			// 24 cuts are 4.8 s: far beyond any pose or cut freshness.
			for i := 0; i < 24; i++ {
				next := v
				next.cut = f.nextCut(101, 102)
				if rebind {
					if !f.bind(0, next) {
						t.Fatal("rebind", i)
					}
					f.report(1, true)
				}
			}
			before, pose := f.s.claims[2].returnProof, f.peer(1)
			if !f.ack(1, v, result) || f.state(1) != result {
				t.Fatal("answer to a sent cut refused inside the return limit", rebind, result)
			}
			after := f.s.claims[2].returnProof
			if !after.proofAt.Equal(before.proofAt) || !after.returning.Equal(before.returning) || after.sent != before.sent || after.cut != v.cut {
				t.Fatal("late answer renewed or rewrote a proof")
			}
			if got := f.peer(1); !got.seen.Equal(pose.seen) || got.seq != pose.seq || got.data != pose.data || got.returnPose != pose.returnPose {
				t.Fatal("late answer touched the pose or its age")
			}
			if f.s.returnPacket(2, 2, 9, f.h, &f.w, f.now) != nil {
				t.Fatal("receipt of an overtaken cut was given a new age")
			}
			if b := f.s.packet(2, 2, 9); len(b) != 64 || b[56] != result {
				t.Fatal("guest is not told the result")
			}
			if !f.ack(1, v, result) || f.ack(1, v, hostCarApplied+hostCarFailed-result) {
				t.Fatal("repeat or contradiction of a decision")
			}
		}
	}
	f, v := lateReturn(t, true)
	for i := 0; i < 24; i++ {
		f.nextCut(101, 102)
	}
	f.step(200 * time.Millisecond)
	if f.s.claims[2].state != hostCarBound {
		t.Fatal("limit reached early")
	}
	c := f.s.claims[2]
	f.now = f.now.Add(time.Millisecond) // 5.001 s, before any sync can fail the claim
	f.h.seen = f.now
	f.commit(101, 102)
	if f.ack(1, v, hostCarApplied) || f.s.claims[2].state != c.state {
		t.Fatal("answer accepted after the original return limit")
	}
}
func TestHostCarReturnUnsentCutHasNoAuthority(t *testing.T) {
	f, v := lateReturn(t, false)
	if f.ack(1, v, hostCarApplied) {
		t.Fatal("bound but never sent")
	}
	f.report(1, false)
	if f.ack(1, v, hostCarApplied) {
		t.Fatal("failed send counted")
	}
	f.report(1, true)
	next := v
	next.cut = f.nextCut(101, 102)
	if f.ack(1, next, hostCarApplied) {
		t.Fatal("committed but never bound")
	}
	if !f.bind(0, next) || f.ack(1, next, hostCarApplied) {
		t.Fatal("rebound but not yet sent")
	}
	for _, cut := range []uint32{0, 1, v.cut - 1, next.cut + 1, 0xffffffff} {
		bad := v
		bad.cut = cut
		if f.ack(1, bad, hostCarApplied) {
			t.Fatal("unknown cut", cut)
		}
	}
	first := f.s.claims[2].returnProof.sent
	f.report(1, true)
	f.report(1, true)
	if q := f.s.claims[2].returnProof; q.sentCount != 2 || q.sent[0] != first[0] || q.sent[1].cut != next.cut {
		t.Fatal("repeat send rewrote history")
	}
	if !f.ack(1, v, hostCarApplied) {
		t.Fatal("sent cut refused")
	}
	// A full history loses its oldest cut and must then refuse it.
	var q hostCarReturnProof
	for cut := uint32(1); cut <= hostCarReturnSentCuts+1; cut++ {
		q.noteSent(cut, 1, 1)
	}
	_, oldest := q.sentCut(1)
	_, second := q.sentCut(2)
	_, last := q.sentCut(hostCarReturnSentCuts + 1)
	if oldest || !second || !last {
		t.Fatal("history bound")
	}
}
func TestHostCarReturnLateAnswerExactIdentity(t *testing.T) {
	f, v := lateReturn(t, true)
	f.nextCut(101, 102)
	for name, change := range map[string]func(*carReturnMapWire){
		"incarnation": func(q *carReturnMapWire) { q.inc++ }, "host": func(q *carReturnMapWire) { q.host = 3 }, "epoch": func(q *carReturnMapWire) { q.epoch++ },
		"guest": func(q *carReturnMapWire) { q.guest = 3 }, "claim": func(q *carReturnMapWire) { q.seq++ }, "old car": func(q *carReturnMapWire) { q.oldEntity-- },
		"new car": func(q *carReturnMapWire) { q.newEntity++ }, "other live car": func(q *carReturnMapWire) { q.newEntity = 101 }, "model": func(q *carReturnMapWire) { q.model++ }, "instance": func(q *carReturnMapWire) { q.instance++ },
	} {
		bad := v
		change(&bad)
		if f.ack(1, bad, hostCarApplied) || f.state(1) != hostCarBound {
			t.Fatal("foreign identity accepted:", name)
		}
	}
	if f.ack(0, v, hostCarApplied) || f.ack(2, v, hostCarApplied) {
		t.Fatal("foreign sender")
	}
	moved := f.peer(1)
	moved.address = &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 2999}
	if f.s.ackReturn(moved, f.h, f.peers, &f.w, carReturnAckWire{v, hostCarApplied}, 9, f.now) {
		t.Fatal("same guest from another endpoint")
	}
	// Either opt-in registered anew: an earlier nonce, or another host scope.
	for _, i := range []int{0, 1} {
		keep := f.peer(i)
		for name, change := range map[string]func(*hostCarReturnCapability){
			"nonce": func(q *hostCarReturnCapability) { q.nonce = 0xffffffff }, "no nonce": func(q *hostCarReturnCapability) { q.nonce = 0 },
			"scope host": func(q *hostCarReturnCapability) { q.host = 3 }, "scope epoch": func(q *hostCarReturnCapability) { q.epoch++ }, "expired": func(q *hostCarReturnCapability) { q.seen = f.now.Add(-hostCarReturnCapTTL - 1) },
		} {
			bad := keep
			change(&bad.returnCap)
			f.peers[f.keys[i]] = bad
			if f.ack(1, v, hostCarApplied) {
				t.Fatal("opt-in accepted:", name, i)
			}
		}
		f.peers[f.keys[i]] = keep
	}
	if !f.ack(1, v, hostCarApplied) {
		t.Fatal("control refused")
	}
}
func TestHostCarReturnLateAnswerNeedsCurrentWorldAndPose(t *testing.T) {
	f, v := lateReturn(t, true)
	f.nextCut(101)
	if f.ack(1, v, hostCarApplied) {
		t.Fatal("the returned car is gone from the current world")
	}
	f, v = lateReturn(t, true)
	f.step(601 * time.Millisecond)
	if f.ack(1, v, hostCarApplied) {
		t.Fatal("unknown current world counted as unchanged")
	}
	f, v = lateReturn(t, true)
	f.nextCut(101, 102)
	p := f.peer(1)
	p.seen = f.now.Add(-601 * time.Millisecond)
	f.peers[f.keys[1]] = p
	if f.ack(1, v, hostCarApplied) || !f.peer(1).seen.Equal(p.seen) {
		t.Fatal("stale pose accepted or renewed")
	}
	f, v = lateReturn(t, true)
	f.nextCut(101, 102)
	f.pose(1, 5, 2, 0, 41, true, false)
	if f.ack(1, v, hostCarApplied) || f.state(1) != hostCarFailed {
		t.Fatal("guest is in a car again")
	}
	// An old ID cannot return: the relay refuses such a cut outright.
}
func TestHostCarReturnExpiryConcurrentAndWire(t *testing.T) {
	f := newReturnFixture(t)
	f.allCaps()
	f.take(1, 100)
	f.take(2, 101)
	f.pose(1, 0, 0, 0, 0, true, false)
	f.pose(2, 0, 0, 0, 0, true, false)
	f.commit(102, 103)
	f.ackCut(0)
	v := f.mapValue(1, 100, 102)
	other := f.mapValue(2, 101, 102)
	if !f.bind(0, v) || f.bind(0, other) {
		t.Fatal("concurrent duplicate new ID")
	}
	other.newEntity = 103
	if !f.bind(0, other) {
		t.Fatal("unique current other mapping refused")
	}
	// A disappearance is failure, not another player's on-foot return.
	delete(f.peers, f.keys[1])
	f.s.sync(f.peers, f.h, f.now)
	f.s.syncReturn(f.peers, f.h, f.now)
	if f.state(1) != hostCarFailed {
		t.Fatal("disconnect did not fail")
	}
	f.step(hostCarReturnCapTTL + time.Millisecond)
	if f.state(2) != hostCarFailed {
		t.Fatal("expired cap did not fail")
	}
	f.cap(0, 2)
	f.cap(2, 2)
	if f.bind(0, other) {
		t.Fatal("renewed cap revived failed return")
	}
	f = newReturnFixture(t)
	f.allCaps()
	f.take(1, 100)
	f.pose(1, 0, 0, 0, 0, true, false)
	f.step(2500 * time.Millisecond)
	for i := range f.keys {
		f.cap(i, 2)
	}
	f.step(2501 * time.Millisecond)
	if f.state(1) != hostCarFailed {
		t.Fatal("five-second return timeout")
	}
	f = newReturnFixture(t)
	f.allCaps()
	f.take(1, 100)
	f.pose(1, 0, 0, 0, 0, true, false)
	f.h.epoch++
	f.s.sync(f.peers, f.h, f.now)
	if f.state(1) != 0 || f.bind(0, v) {
		t.Fatal("old epoch remained")
	}
	// Canonical big-endian wire and reserved bytes; invalid lengths, flags,<ID rejected.
	v = carReturnMapWire{host: 1, inc: 9, guest: 2, oldEntity: 100, newEntity: 102, epoch: 4, seq: 1, cut: 5, model: returnCarModel(5), instance: 41}
	if q, ok := parseCarReturnMap(returnMapWire(v)); !ok || q != v {
		t.Fatal("map layout")
	}
	if q, ok := parseCarReturnAck(returnAckWire(v, hostCarApplied)); !ok || q.carReturnMapWire != v || q.disposition != hostCarApplied {
		t.Fatal("ack layout")
	}
	for _, pos := range []int{68, 69, 70, 71} {
		b := returnMapWire(v)
		b[pos] = 1
		if _, ok := parseCarReturnMap(b); ok {
			t.Fatal("map padding")
		}
	}
	for _, pos := range []int{69, 70, 71} {
		b := returnAckWire(v, hostCarApplied)
		b[pos] = 1
		if _, ok := parseCarReturnAck(b); ok {
			t.Fatal("ack padding")
		}
	}
	if _, ok := parseCarReturnAck(returnAckWire(v, hostCarBound)); ok {
		t.Fatal("invalid ack disposition")
	}
	if _, ok := parseCarReturnMap(returnMapWire(v)[:71]); ok {
		t.Fatal("truncated map")
	}
}

func TestHostCarReturnActualUDP(t *testing.T)        { runHostCarReturnActualUDP(t, false) }
func TestHostIdentityTransferActualUDP(t *testing.T) { runHostCarReturnActualUDP(t, true) }
func runHostCarReturnActualUDP(t *testing.T, identity bool) {
	relay, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	port := relay.LocalAddr().(*net.UDPAddr).Port
	if port == 27890 || port == 27891 {
		relay.Close()
		t.Fatal("fixed live port refused")
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(relay) }()
	defer func() { relay.Close(); <-done }()
	dial := func() *net.UDPConn {
		p, e := net.DialUDP("udp4", nil, relay.LocalAddr().(*net.UDPAddr))
		if e != nil {
			t.Fatal(e)
		}
		t.Cleanup(func() { p.Close() })
		return p
	}
	h, g, k := dial(), dial(), dial()
	send := func(p *net.UDPConn, b []byte) {
		t.Helper()
		if _, e := p.Write(b); e != nil {
			t.Fatal(e)
		}
	}
	read := func(p *net.UDPConn, magic string, match func([]byte) bool, wait time.Duration) []byte {
		t.Helper()
		p.SetReadDeadline(time.Now().Add(wait))
		for {
			var b [1200]byte
			n, e := p.Read(b[:])
			if e != nil {
				return nil
			}
			if n >= 8 && string(b[:8]) == magic && (match == nil || match(b[:n])) {
				return b[:n]
			}
		}
	}
	want := func(p *net.UDPConn, magic string, fn func([]byte) bool) []byte {
		t.Helper()
		b := read(p, magic, fn, time.Second)
		if b == nil {
			t.Fatal("missing", magic)
		}
		return b
	}
	pose := func(p *net.UDPConn, id uint64, seq, car uint32, owner uint64, seat, instance uint32) {
		time.Sleep(20 * time.Millisecond)
		send(p, returnPoseWire(id, seq, car, owner, seat, instance, true))
		want(p, identifiedDown, func(b []byte) bool {
			return binary.BigEndian.Uint64(b[8:16]) == id && binary.BigEndian.Uint32(b[16:20]) == seq
		})
	}
	pose(h, 1, 1, 0, 0, 0, 0)
	pose(g, 2, 1, 0, 0, 0, 0)
	pose(k, 3, 1, 0, 0, 0, 0)
	story := make([]byte, storyPacketSize)
	copy(story, "LLS1UP01")
	binary.BigEndian.PutUint64(story[8:16], 1)
	binary.BigEndian.PutUint32(story[17:21], 1)
	send(h, story)
	inc := binary.BigEndian.Uint64(want(h, "LLR1DN00", nil)[20:28])
	epoch := binary.BigEndian.Uint32(want(h, "LLS1DN00", nil)[16:20])
	if inc == 0 || epoch == 0 {
		t.Fatal("scope")
	}
	cap := func(p *net.UDPConn, id uint64, seq uint32, flags byte) {
		send(p, returnQuery(id, inc, seq))
		b := want(p, hostCarReturnCapabilityMagic, func(b []byte) bool { return len(b) == 48 && binary.BigEndian.Uint32(b[36:40]) == seq })
		if b[40] != flags {
			t.Fatal("cap flag", b[40], flags)
		}
	}
	cap(g, 2, 1, 1)
	cap(h, 1, 1, 3)
	cap(g, 2, 2, 3)
	cap(k, 3, 1, 3)
	model := returnCarModel(5)
	identityUpload := func(seq uint32, ids ...uint64) {
		if !identity {
			return
		}
		b := make([]byte, hostIdentityHeader+len(ids)*hostIdentityRow)
		copy(b, hostIdentityUp)
		binary.BigEndian.PutUint64(b[8:], 1)
		binary.BigEndian.PutUint64(b[16:], inc)
		binary.BigEndian.PutUint64(b[24:], 1)
		binary.BigEndian.PutUint32(b[32:], epoch)
		binary.BigEndian.PutUint32(b[36:], seq)
		binary.BigEndian.PutUint16(b[40:], uint16(len(ids)))
		b[43] = 1
		for i, id := range ids {
			r := b[hostIdentityHeader+i*hostIdentityRow:]
			binary.BigEndian.PutUint64(r, id-99)
			binary.BigEndian.PutUint64(r[8:], id)
			binary.BigEndian.PutUint32(r[16:], model)
			r[24], r[25] = worldVehicle, 255
		}
		send(h, b)
	}
	nonce := uint32(0)
	identityQuery := func(p *net.UDPConn, id uint64, expect byte) []byte {
		time.Sleep(85 * time.Millisecond)
		nonce++
		b := make([]byte, transferQuerySize)
		copy(b, transferQuery)
		binary.BigEndian.PutUint64(b[8:], id)
		binary.BigEndian.PutUint64(b[16:], inc)
		binary.BigEndian.PutUint64(b[24:], 1)
		binary.BigEndian.PutUint32(b[32:], epoch)
		binary.BigEndian.PutUint32(b[36:], nonce)
		send(p, b)
		if expect == 0 {
			return nil
		}
		return want(p, transferReply, func(b []byte) bool {
			return len(b) == transferReplySize && b[84] == expect && binary.BigEndian.Uint32(b[88:]) == nonce
		})
	}
	if identity {
		identityQuery(h, 1, 0)
		identityQuery(g, 2, 0)
		cap(g, 2, 3, 3)
		pose(h, 1, 2, 0, 0, 0, 0)
		pose(g, 2, 2, 0, 0, 0, 0)
		b := make([]byte, 24)
		copy(b, extensionQuery)
		binary.BigEndian.PutUint64(b[8:], 2)
		binary.BigEndian.PutUint64(b[16:], inc)
		send(g, b)
		want(g, extensionReply, nil)
	}
	identityRows := func(cut uint32) []byte {
		b := make([]byte, 24)
		copy(b, hostIdentityPoll)
		binary.BigEndian.PutUint64(b[8:], 2)
		binary.BigEndian.PutUint64(b[16:], inc)
		send(g, b)
		return want(g, hostIdentityDown, func(b []byte) bool { return binary.BigEndian.Uint32(b[36:]) == cut })
	}
	car := func(id uint64) WorldEntity {
		return WorldEntity{ID: id, Owner: 1, Kind: worldVehicle, Op: worldSpawn, Model: model, X: 2}
	}
	poll := func(seq uint32) []byte {
		b := make([]byte, hostWorldPollSize)
		copy(b, hostWorldPoll)
		binary.BigEndian.PutUint64(b[8:16], 1)
		binary.BigEndian.PutUint64(b[16:24], inc)
		binary.BigEndian.PutUint32(b[24:28], seq)
		send(h, b)
		return want(h, hostWorldDown, func(b []byte) bool { return binary.BigEndian.Uint32(b[36:40]) == seq })
	}
	identityUpload(1, 100, 101)
	send(h, hostWorldWire(1, inc, epoch, 1, hostWorldVehicle, 0, 1, []WorldEntity{car(100), car(101)}))
	if poll(1)[50] != 1 {
		t.Fatal("initial cut")
	}
	state := func(p *net.UDPConn, s byte) {
		want(p, hostCarReturnState, func(b []byte) bool { return len(b) == 64 && b[56] == s && binary.BigEndian.Uint64(b[32:40]) == 2 })
	}
	send(g, carWire(hostCarReturnRequest, 2, inc, 1, epoch, 1, 100, hostCarAsk))
	state(g, hostCarPending)
	send(h, carWire(hostCarReturnDecision, 2, inc, 1, epoch, 1, 100, hostCarGranted))
	state(g, hostCarGranted)
	if identity {
		r := identityQuery(g, 2, hostCarGranted)
		if binary.BigEndian.Uint64(r[56:]) != 1 {
			t.Fatal("wrong reserved token")
		}
	}
	seq := uint32(2)
	if identity {
		seq = 3
	}
	pose(g, 2, seq, 5, 2, 0, 41)
	send(h, carWire(hostCarReturnDecision, 2, inc, 1, epoch, 1, 100, hostCarTaken))
	state(g, hostCarTaken)
	if identity {
		r := identityQuery(h, 1, hostCarTaken)
		if binary.BigEndian.Uint64(r[56:]) != 1 || binary.BigEndian.Uint32(r[76:]) != 41 {
			t.Fatal("wrong taken identity")
		}
	}
	pose(g, 2, seq+1, 0, 0, 0, 0)
	state(g, hostCarReturning)
	v := carReturnMapWire{host: 1, inc: inc, guest: 2, oldEntity: 100, newEntity: 102, epoch: epoch, seq: 1, cut: 2, model: model, instance: 41}
	send(h, returnMapWire(v))
	// Reordered final fragment cannot bind a mapping before the full cut.
	send(h, hostWorldWire(1, inc, epoch, 2, hostWorldVehicle, 1, 2, []WorldEntity{car(102)}))
	if b := poll(20); binary.BigEndian.Uint32(b[40:44]) != 1 {
		t.Fatal("partial replaced current cut")
	}
	send(h, returnMapWire(v))
	records := []WorldEntity{car(101)}
	for id := uint64(103); len(records) < worldMaxRecords; id++ {
		records = append(records, car(id))
	}
	if identity {
		ids := []uint64{102}
		for _, e := range records {
			ids = append(ids, e.ID)
		}
		identityUpload(2, ids...)
	}
	send(h, hostWorldWire(1, inc, epoch, 2, hostWorldVehicle, 0, 2, records))
	send(h, returnMapWire(v))
	if b := read(g, hostCarReturnReceipt, nil, 50*time.Millisecond); b != nil {
		t.Fatal("binding before host cut ack")
	}
	if b := poll(2); b[50] != 1 || binary.BigEndian.Uint32(b[40:44]) != 2 {
		t.Fatal("returned cut absent")
	}
	send(k, returnMapWire(v))
	if b := read(g, hostCarReturnReceipt, nil, 50*time.Millisecond); b != nil {
		t.Fatal("foreign mapping")
	}
	send(h, returnMapWire(v))
	r := want(g, hostCarReturnReceipt, func(b []byte) bool { return b[78] == hostCarBound })
	if binary.BigEndian.Uint64(r[8:16]) != 2 || binary.BigEndian.Uint64(r[48:56]) != 102 || binary.BigEndian.Uint32(r[64:68]) != 2 || r[79] != 0 {
		t.Fatal("receipt wire")
	}
	if b := read(k, hostCarReturnReceipt, nil, 20*time.Millisecond); b != nil {
		t.Fatal("mapping leaked to unrelated peer")
	}
	send(k, returnAckWire(v, hostCarApplied))
	if b := read(h, hostCarReturnReceipt, func(b []byte) bool { return b[78] == hostCarApplied }, 30*time.Millisecond); b != nil {
		t.Fatal("spoofed guest ack")
	}
	// Four newer host cuts, 800 ms, overtake the answer to the sent cut 2.
	for cut := uint32(3); cut <= 6; cut++ {
		time.Sleep(200 * time.Millisecond)
		send(h, story)
		identityUpload(cut, 101, 102)
		send(h, hostWorldWire(1, inc, epoch, cut, hostWorldVehicle, 0, 1, []WorldEntity{car(101), car(102)}))
		if b := poll(cut); b[50] != 1 || binary.BigEndian.Uint32(b[40:44]) != cut {
			t.Fatal("newer cut", cut)
		}
		pose(h, 1, cut, 0, 0, 0, 0)
		pose(g, 2, cut+1+uint32(seq-2), 0, 0, 0, 0)
	}
	applied := func(b []byte) bool { return len(b) == 64 && b[56] == hostCarApplied }
	unsent, foreign := v, v
	unsent.cut = 6
	foreign.inc++
	send(g, returnAckWire(unsent, hostCarApplied))
	send(g, returnAckWire(foreign, hostCarApplied))
	if b := read(g, hostCarReturnState, applied, 100*time.Millisecond); b != nil {
		t.Fatal("unsent cut or foreign incarnation accepted")
	}
	if identity {
		r := identityQuery(g, 2, hostCarBound)
		if binary.BigEndian.Uint32(r[80:]) != 0 {
			t.Fatal("unsent/wrong-scope ACK activated alias")
		}
	}
	send(g, returnAckWire(v, hostCarApplied))
	state(h, hostCarApplied)
	state(g, hostCarApplied)
	if identity {
		r := identityQuery(g, 2, hostCarApplied)
		after := binary.BigEndian.Uint32(r[80:])
		if after != 6 || binary.BigEndian.Uint64(r[56:]) != 1 || binary.BigEndian.Uint64(r[48:]) != 102 {
			t.Fatal("late exact ACK did not activate original token", after)
		}
		// The already-published cut must retain its old raw token; next cut becomes canonical.
		b := identityRows(6)
		if binary.BigEndian.Uint64(b[hostIdentityHeader+hostIdentityRow:]) != 3 {
			t.Fatal("same commit rewritten")
		}
		identityUpload(7, 101, 102)
		send(h, hostWorldWire(1, inc, epoch, 7, hostWorldVehicle, 0, 1, []WorldEntity{car(101), car(102)}))
		if poll(7)[50] != 1 {
			t.Fatal("new cut")
		}
		time.Sleep(85 * time.Millisecond)
		b = identityRows(7)
		if binary.BigEndian.Uint64(b[hostIdentityHeader:]) != 2 || binary.BigEndian.Uint64(b[hostIdentityHeader+hostIdentityRow:]) != 1 {
			t.Fatal("canonical alias missing or duplicate")
		}
		send(g, returnAckWire(v, hostCarApplied))
		r = identityQuery(g, 2, hostCarApplied)
		if binary.BigEndian.Uint32(r[80:]) != after {
			t.Fatal("duplicate ACK remapped alias")
		}
	}
}
