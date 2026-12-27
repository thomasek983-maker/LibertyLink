// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"math"
	"net"
	"time"
)

// LLV1: hand a parked car of the host's world cut over to one guest.
//
//	guest -> relay  LLV1RQ00  ask / keep asking (poll), or give up
//	host  -> relay  LLV1GR00  grant / refuse / taken, after native readback
//	relay -> both   LLV1ST00  the one current state of that claim
//
// The request / OK / taken order and the timeouts follow the car hand-over in
// crmntt/gta-iv-coop plugin/source/vehicles.inl @ 74fae3e (GPL-3.0); the wire
// format and the relay arbitration are LibertyLink's own. The relay never
// decides that a car is free: only the host's native check can grant it. It
// guarantees one live claim per car and per guest, scope and freshness.
const (
	hostCarRequest   = "LLV1RQ00"
	hostCarDecision  = "LLV1GR00"
	hostCarState     = "LLV1ST00"
	hostCarUpSize    = 56
	hostCarStateSize = 64

	hostCarAsk    = 1
	hostCarGiveUp = 2

	hostCarPending = 1
	hostCarGranted = 2
	hostCarRefused = 3
	hostCarTaken   = 4
	hostCarEnded   = 5

	hostCarReach      = 12.0 // metres between the guest's own pose and the car
	hostCarSilence    = 2 * time.Second
	hostCarGrantLimit = 10 * time.Second
	hostCarKeepResult = 2 * time.Second
)

type hostCarWire struct {
	guest, inc, host uint64
	epoch, seq       uint32
	entity           uint64
	op               byte
}

func parseHostCarWire(b []byte, magic string) (v hostCarWire, ok bool) {
	if len(b) != hostCarUpSize || string(b[:8]) != magic {
		return
	}
	for _, x := range b[49:] {
		if x != 0 {
			return
		}
	}
	v = hostCarWire{binary.BigEndian.Uint64(b[8:16]), binary.BigEndian.Uint64(b[16:24]), binary.BigEndian.Uint64(b[24:32]),
		binary.BigEndian.Uint32(b[32:36]), binary.BigEndian.Uint32(b[36:40]), binary.BigEndian.Uint64(b[40:48]), b[48]}
	ok = v.guest != 0 && v.inc != 0 && v.host != 0 && v.guest != v.host && v.epoch != 0 && v.seq != 0 && v.entity != 0
	return
}

type hostCarClaim struct {
	seq           uint32
	entity        uint64
	state         byte
	since, polled time.Time // since: start of the current state
	returnMode    bool
	returnProof   hostCarReturnProof
}

func (c hostCarClaim) live() bool {
	return c.state == hostCarPending || c.state == hostCarGranted || c.state == hostCarTaken || c.returnMode && (c.state == hostCarReturning || c.state == hostCarBound)
}

type hostCarClaims struct {
	owner             uint64
	epoch             uint32
	claims            map[uint64]hostCarClaim // guest -> its only claim
	marks             map[uint64]uint32       // guest -> newest claim sequence, for as long as it is registered
	returnIDWatermark uint64                  // conservative never-reuse watermark within one authority epoch
	returnAckCut      uint32
	returnAckAt       time.Time
}

func peerDrives(p nativePeer) bool {
	car, owner, seat := vehicle(p.data[:])
	return car != 0 && owner == p.id && seat == 0
}

func (s *hostCarClaims) sync(peers map[string]nativePeer, h storyHost, now time.Time) {
	if s.owner != h.id || s.epoch != h.epoch || h.active {
		marks := s.marks
		watermark := s.returnIDWatermark
		if s.owner != h.id || s.epoch != h.epoch {
			marks = nil
			watermark = 0
		}
		*s = hostCarClaims{owner: h.id, epoch: h.epoch, marks: marks, returnIDWatermark: watermark}
	}
	present := map[uint64]nativePeer{}
	for _, p := range peers {
		if !now.Before(p.seen) && now.Sub(p.seen) <= nativeTTL {
			present[p.id] = p
		}
	}
	for id := range s.marks {
		if _, ok := present[id]; !ok {
			delete(s.marks, id)
		}
	}
	for id, c := range s.claims {
		if c.returnMode {
			continue
		} // independent LLV3 raw-pose/capability lifecycle
		p, ok := present[id]
		if !ok || now.Before(c.since) || now.Before(c.polled) {
			delete(s.claims, id)
			continue
		}
		switch c.state {
		case hostCarPending:
			if now.Sub(c.polled) > hostCarSilence {
				delete(s.claims, id)
			}
		case hostCarGranted:
			if now.Sub(c.polled) > hostCarSilence || now.Sub(c.since) > hostCarGrantLimit {
				c.state, c.since = hostCarEnded, now
				s.claims[id] = c
			}
		case hostCarTaken:
			if !peerDrives(p) {
				c.state, c.since = hostCarEnded, now
				s.claims[id] = c
			}
		default:
			if now.Sub(c.since) > hostCarKeepResult {
				delete(s.claims, id)
			}
		}
	}
}

// request returns whether the claim changed or must be reported.
func (s *hostCarClaims) request(p nativePeer, h storyHost, w *hostWorldAuthority, v hostCarWire, inc uint64, now time.Time) bool {
	return s.requestMode(p, h, w, v, inc, now, false)
}

func (s *hostCarClaims) requestMode(p nativePeer, h storyHost, w *hostWorldAuthority, v hostCarWire, inc uint64, now time.Time, returnMode bool) bool {
	if p.id != v.guest || v.inc != inc || h.id == 0 || h.active || v.host != h.id || v.epoch != h.epoch || s.owner != h.id || s.epoch != h.epoch ||
		now.Before(p.seen) || now.Sub(p.seen) > nativeTTL || v.op != hostCarAsk && v.op != hostCarGiveUp {
		return false
	}
	old, have := s.claims[p.id]
	if returnMode && !have && len(s.claims) >= nativeCap {
		return false
	} // terminal retention cannot grow beyond the live session bound
	if have && old.seq == v.seq {
		if old.entity != v.entity || old.returnMode != returnMode {
			return false
		}
		if returnMode && old.returnProof.guestEndpoint != endpointOf(p) {
			return false
		}
		if returnMode && v.op == hostCarGiveUp && old.state == hostCarTaken {
			return false
		} // actual raw foot must have been accepted first
		old.polled = now
		if v.op == hostCarGiveUp && (old.state == hostCarPending || old.state == hostCarGranted) {
			old.state, old.since = hostCarEnded, now
		}
		s.claims[p.id] = old
		return true
	}
	if mark, seen := s.marks[p.id]; v.op != hostCarAsk || seen && int32(v.seq-mark) <= 0 || have && old.live() {
		return false // replay, or a second car while one is being handed over
	}
	if w.owner != h.id || w.epoch != h.epoch || w.seen.IsZero() || now.Before(w.seen) || now.Sub(w.seen) > hostWorldLease {
		return false
	}
	e, member := w.active[v.entity]
	if car, _, _ := vehicle(p.data[:]); !member || e.Kind != worldVehicle || movingTraffic(e) || car != 0 || returnMode && !rawReturnFoot(p, now) {
		return false
	}
	at := func(o int) float64 { return float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[o : o+4]))) }
	dx, dy, dz := at(20)-float64(e.X), at(24)-float64(e.Y), at(28)-float64(e.Z)
	if !(dx*dx+dy*dy+dz*dz <= hostCarReach*hostCarReach) {
		return false
	}
	state := byte(hostCarPending)
	for id, c := range s.claims {
		if id != p.id && c.entity == v.entity && c.live() {
			state = hostCarRefused // first claim wins; the loser gets an answer
		}
	}
	if s.claims == nil {
		s.claims = map[uint64]hostCarClaim{}
	}
	if s.marks == nil {
		s.marks = map[uint64]uint32{}
	}
	s.marks[p.id] = v.seq
	c := hostCarClaim{seq: v.seq, entity: v.entity, state: state, since: now, polled: now, returnMode: returnMode}
	if returnMode {
		c.returnProof.model = e.Model
		c.returnProof.guestEndpoint = endpointOf(p)
		c.returnProof.hostEndpoint = h.endpoint
	}
	s.claims[p.id] = c
	return true
}

func (s *hostCarClaims) decide(p nativePeer, h storyHost, peers map[string]nativePeer, v hostCarWire, inc uint64, now time.Time) bool {
	if h.id == 0 || h.active || p.id != h.id || p.address == nil || p.address.String() != h.endpoint || v.host != h.id || v.inc != inc || v.epoch != h.epoch || s.owner != h.id || s.epoch != h.epoch {
		return false
	}
	c, ok := s.claims[v.guest]
	if !ok || c.returnMode || c.seq != v.seq || c.entity != v.entity {
		return false
	}
	next := byte(0)
	switch {
	case v.op == hostCarGranted && c.state == hostCarPending:
		next = hostCarGranted
	case v.op == hostCarRefused && c.state == hostCarPending:
		next = hostCarRefused
	case v.op == hostCarRefused && c.state == hostCarGranted:
		next = hostCarEnded
	case v.op == hostCarTaken && c.state == hostCarGranted:
		// The host saw it, and the guest's own newest pose says so too.
		for _, q := range peers {
			if q.id == v.guest && peerDrives(q) {
				next = hostCarTaken
			}
		}
	}
	if next == 0 {
		return false
	}
	c.state, c.since = next, now
	s.claims[v.guest] = c
	return true
}

func (s *hostCarClaims) packet(recipient, guest, inc uint64) []byte {
	c, ok := s.claims[guest]
	if !ok {
		return nil
	}
	b := make([]byte, hostCarStateSize)
	copy(b, hostCarState)
	if c.returnMode {
		copy(b, hostCarReturnState)
	}
	binary.BigEndian.PutUint64(b[8:16], recipient)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], s.owner)
	binary.BigEndian.PutUint64(b[32:40], guest)
	binary.BigEndian.PutUint32(b[40:44], s.epoch)
	binary.BigEndian.PutUint32(b[44:48], c.seq)
	binary.BigEndian.PutUint64(b[48:56], c.entity)
	b[56] = c.state
	return b
}

// report sends the claim's state to its guest and to the host only.
func (s *hostCarClaims) report(c *net.UDPConn, peers map[string]nativePeer, guest, inc uint64) {
	for _, p := range peers {
		if p.address != nil && (p.id == guest || p.id == s.owner) {
			if b := s.packet(p.id, guest, inc); b != nil {
				_, _ = c.WriteToUDP(b, p.address)
			}
		}
	}
}
