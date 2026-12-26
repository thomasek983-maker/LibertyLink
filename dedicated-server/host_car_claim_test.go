// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"testing"
	"time"
)

func carWire(magic string, guest, inc, host uint64, epoch, seq uint32, entity uint64, op byte) []byte {
	b := make([]byte, hostCarUpSize)
	copy(b, magic)
	binary.BigEndian.PutUint64(b[8:16], guest)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], host)
	binary.BigEndian.PutUint32(b[32:36], epoch)
	binary.BigEndian.PutUint32(b[36:40], seq)
	binary.BigEndian.PutUint64(b[40:48], entity)
	b[48] = op
	return b
}

type carClaimWorld struct {
	t     *testing.T
	now   time.Time
	h     storyHost
	peers map[string]nativePeer
	w     hostWorldAuthority
	s     hostCarClaims
}

func newCarClaimWorld(t *testing.T) *carClaimWorld {
	now := time.Unix(1000, 0)
	c := &carClaimWorld{t: t, now: now, peers: map[string]nativePeer{"h": peerAt(1, 1, 0, 0, 0, now), "g": peerAt(2, 2, 1, 0, 0, now), "k": peerAt(3, 3, 2, 0, 0, now)}}
	c.h = storyHost{id: 1, epoch: 4, endpoint: c.peers["h"].address.String(), seen: now}
	car := func(id uint64, x float32) WorldEntity {
		return WorldEntity{ID: id, Owner: 1, Kind: worldVehicle, Op: worldSpawn, Model: 7, X: x, Seen: now}
	}
	ped := car(12, 1)
	ped.Kind, ped.Flags = worldPed, worldHostVisualPed
	c.w = hostWorldAuthority{owner: 1, epoch: 4, seen: now, committed: 9, active: map[uint64]WorldEntity{10: car(10, 3), 11: car(11, 40), 12: ped}}
	c.s.sync(c.peers, c.h, now)
	return c
}
func (c *carClaimWorld) ask(key string, seq uint32, entity uint64, op byte) bool {
	v, ok := parseHostCarWire(carWire(hostCarRequest, c.peers[key].id, 9, 1, 4, seq, entity, op), hostCarRequest)
	return ok && c.s.request(c.peers[key], c.h, &c.w, v, 9, c.now)
}
func (c *carClaimWorld) say(key string, guest uint64, seq uint32, entity uint64, op byte) bool {
	v, ok := parseHostCarWire(carWire(hostCarDecision, guest, 9, 1, 4, seq, entity, op), hostCarDecision)
	return ok && c.s.decide(c.peers[key], c.h, c.peers, v, 9, c.now)
}
func (c *carClaimWorld) step(d time.Duration) {
	c.now = c.now.Add(d)
	for k, p := range c.peers {
		p.seen = c.now
		c.peers[k] = p
	}
	c.h.seen, c.w.seen = c.now, c.now
	c.s.sync(c.peers, c.h, c.now)
}
func (c *carClaimWorld) drive(key string, car uint32) {
	p := c.peers[key]
	binary.BigEndian.PutUint32(p.data[36:40], car)
	owner := p.id
	if car == 0 {
		owner = 0
	}
	binary.BigEndian.PutUint64(p.data[40:48], owner)
	c.peers[key] = p
}
func (c *carClaimWorld) state(guest uint64) byte {
	if b := c.s.packet(guest, guest, 9); b != nil {
		return b[56]
	}
	return 0
}

func TestHostCarHandover(t *testing.T) {
	c := newCarClaimWorld(t)
	c.drive("g", 5)
	if !peerDrives(c.peers["g"]) {
		t.Fatal("pose fixture layout is wrong")
	}
	if c.ask("g", 1, 10, hostCarAsk) {
		t.Fatal("claimed while already driving")
	}
	c.drive("g", 0)
	for _, id := range []uint64{11, 12, 99} { // too far, a ped, not in the cut
		if c.ask("g", 1, id, hostCarAsk) {
			t.Fatalf("entity %d claimable", id)
		}
	}
	if c.ask("h", 1, 10, hostCarAsk) {
		t.Fatal("host claimed its own car")
	}
	if !c.ask("g", 1, 10, hostCarAsk) || c.state(2) != hostCarPending {
		t.Fatal("valid claim refused")
	}
	if c.say("k", 2, 1, 10, hostCarGranted) || c.say("g", 2, 1, 10, hostCarGranted) {
		t.Fatal("a guest granted a claim")
	}
	// Second guest, same car: one winner, and the loser gets an answer.
	if !c.ask("k", 1, 10, hostCarAsk) || c.state(3) != hostCarRefused {
		t.Fatal("conflicting claim not refused")
	}
	if c.say("h", 2, 2, 10, hostCarGranted) || c.say("h", 2, 1, 11, hostCarGranted) {
		t.Fatal("decision for another claim accepted")
	}
	if !c.say("h", 2, 1, 10, hostCarGranted) || c.state(2) != hostCarGranted {
		t.Fatal("grant refused")
	}
	if c.say("h", 2, 1, 10, hostCarGranted) {
		t.Fatal("duplicate grant changed state")
	}
	// The host's cut may drop the car once someone sits in it.
	delete(c.w.active, 10)
	if !c.ask("g", 1, 10, hostCarAsk) || c.state(2) != hostCarGranted {
		t.Fatal("grant lost with the cut membership")
	}
	if c.say("h", 2, 1, 10, hostCarTaken) {
		t.Fatal("taken without the guest's driving pose")
	}
	c.drive("g", 5)
	if !c.say("h", 2, 1, 10, hostCarTaken) || c.state(2) != hostCarTaken {
		t.Fatal("taken refused")
	}
	c.step(30 * time.Second) // driving needs no polling
	if c.state(2) != hostCarTaken {
		t.Fatal("taken expired while driving")
	}
	c.drive("g", 0)
	c.step(0)
	if c.state(2) != hostCarEnded {
		t.Fatal("claim survived leaving the car")
	}
	if c.ask("g", 1, 10, hostCarAsk) && c.state(2) != hostCarEnded {
		t.Fatal("old sequence revived the claim")
	}
	c.step(3 * time.Second)
	if c.ask("g", 1, 10, hostCarAsk) {
		t.Fatal("replay after cleanup accepted")
	}
}

func TestHostCarLossAndRejoin(t *testing.T) {
	c := newCarClaimWorld(t)
	c.ask("g", 1, 10, hostCarAsk)
	c.say("h", 2, 1, 10, hostCarGranted)
	// Polls lost for less than the silence limit keep the grant.
	c.step(1500 * time.Millisecond)
	if c.state(2) != hostCarGranted {
		t.Fatal("grant dropped too early")
	}
	c.ask("g", 1, 10, hostCarAsk)
	c.step(1500 * time.Millisecond)
	if c.state(2) != hostCarGranted {
		t.Fatal("poll did not refresh")
	}
	c.step(time.Second)
	if c.state(2) != hostCarEnded {
		t.Fatal("silent guest kept the car")
	}
	if !c.ask("k", 1, 10, hostCarAsk) || c.state(3) != hostCarPending {
		t.Fatal("car not claimable after the silent guest")
	}
	// Endless polling without ever driving still ends.
	c.say("h", 3, 1, 10, hostCarGranted)
	for i := 0; i < 11; i++ {
		c.step(time.Second)
		c.ask("k", 1, 10, hostCarAsk)
	}
	if c.state(3) == hostCarGranted {
		t.Fatal("grant without a driver never ends")
	}
	// Disconnect while driving frees everything; the rejoined player starts anew.
	c.step(3 * time.Second)
	c.ask("g", 2, 10, hostCarAsk)
	c.say("h", 2, 2, 10, hostCarGranted)
	c.drive("g", 5)
	c.say("h", 2, 2, 10, hostCarTaken)
	saved := c.peers["g"]
	delete(c.peers, "g")
	c.step(0)
	if len(c.s.claims) != 0 || len(c.s.marks) != 1 {
		t.Fatalf("disconnected guest left state: %d claims %d marks", len(c.s.claims), len(c.s.marks))
	}
	c.peers["g"] = saved
	c.drive("g", 0)
	c.step(0)
	if !c.ask("g", 1, 10, hostCarAsk) {
		t.Fatal("rejoined guest refused")
	}
	// A story mission or a new epoch ends every claim.
	c.h.active = true
	c.step(0)
	if len(c.s.claims) != 0 || c.ask("g", 5, 10, hostCarAsk) {
		t.Fatal("claims live during a mission")
	}
	c.h.active, c.h.epoch = false, 5
	c.step(0)
	if c.ask("g", 6, 10, hostCarAsk) {
		t.Fatal("old epoch accepted")
	}
}
