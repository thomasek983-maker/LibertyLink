// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"time"
)

// LLV3: opt-in parked borrowed-car return. A relay observation is not native
// ownership: host and guest still perform their own local identity/readback
// checks. The relay binds their one claim to an actual current LLW2 commit.
const (
	hostCarReturnQuery           = "LLV3QRY0"
	hostCarReturnCapabilityMagic = "LLV3CAP0"
	hostCarReturnRequest         = "LLV3RQ00"
	hostCarReturnDecision        = "LLV3GR00"
	hostCarReturnState           = "LLV3ST00"
	hostCarReturnMap             = "LLV3MAP0"
	hostCarReturnReceipt         = "LLV3RET0"
	hostCarReturnAck             = "LLV3ACK0"
	hostCarReturnQuerySize       = 32
	hostCarReturnCapabilitySize  = 48
	hostCarReturnMapSize         = 72
	hostCarReturnReceiptSize     = 80
	hostCarReturnAckSize         = 72
	hostCarReturning             = 6
	hostCarBound                 = 7
	hostCarApplied               = 8
	hostCarFailed                = 9
	hostCarReturnCapTTL          = 3 * time.Second
	hostCarReturnFresh           = 600 * time.Millisecond
	hostCarReturnLimit           = 5 * time.Second
	hostCarReturnReportInterval  = 250 * time.Millisecond
	// One host cut per 200 ms over the whole return limit, with some reserve.
	hostCarReturnSentCuts = 32
)

type rawCarReturnPose struct {
	valid, named   bool // actual accepted wire format, unlike sticky peer.identified
	car            uint32
	owner          uint64
	seat, instance uint32
}
type hostCarReturnCapability struct {
	host         uint64
	epoch, nonce uint32
	seen         time.Time
}
type hostCarReturnProof struct {
	model, instance, takenSeq      uint32
	maxAtTaken                     uint64
	guestEndpoint, hostEndpoint    string
	returning, proofAt, lastReport time.Time
	newEntity                      uint64
	cut                            uint32
	sent                           [hostCarReturnSentCuts]sentReturnCut
	sentCount                      uint32
	transfer                       identityTransfer
}

// One binding this relay really handed to the socket for the claim's guest
// endpoint. It is never changed or renewed: the claim's own return limit bounds
// it. The nonces are the opt-ins of both sides at that send.
type sentReturnCut struct {
	cut, guestNonce, hostNonce uint32
}
type carReturnMapWire struct {
	host, inc, guest, oldEntity, newEntity uint64
	epoch, seq, cut, model, instance       uint32
}
type carReturnAckWire struct {
	carReturnMapWire
	disposition byte
}

func endpointOf(p nativePeer) string {
	if p.address == nil {
		return ""
	}
	return p.address.String()
}
func freshReturnTime(at, now time.Time, limit time.Duration) bool {
	return !at.IsZero() && !now.Before(at) && now.Sub(at) <= limit
}
func rawReturnFoot(p nativePeer, now time.Time) bool {
	r := p.returnPose
	return r.valid && r.named && r.car == 0 && r.owner == 0 && r.seat == 0 && r.instance == 0 && freshReturnTime(p.seen, now, hostCarReturnFresh)
}

// LLN3 short car codes are not model hashes. Keep the exact existing native
// array order; arbitrary model hashes are >= 0x10000 on the same wire.
func returnCarModel(car uint32) uint32 {
	names := [...]string{"admiral", "banshee", "comet", "dukes", "futo", "infernus", "sultan", "taxi", "police", "sentinel", "washington", "buffalo"}
	if car > 0 && car <= uint32(len(names)) {
		return cargoHash(names[car-1])
	}
	if car > 0xffff {
		return car
	}
	return 0
}
func rawReturnDriver(p nativePeer, model, instance uint32, now time.Time) bool {
	r := p.returnPose
	c, o, s := vehicle(p.data[:])
	return r.valid && r.named && r.car != 0 && r.owner == p.id && r.seat == 0 && r.instance != 0 && r.instance == instance && returnCarModel(r.car) == model && c == r.car && o == r.owner && s == r.seat && p.instance == r.instance && freshReturnTime(p.seen, now, hostCarReturnFresh)
}
func liveReturnScope(h storyHost, now time.Time) bool {
	return h.id != 0 && h.epoch != 0 && h.endpoint != "" && !h.active && freshReturnTime(h.seen, now, nativeTTL)
}
func returnCapCurrent(p nativePeer, h storyHost, now time.Time) bool {
	q := p.returnCap
	return p.id != 0 && endpointOf(p) != "" && liveReturnScope(h, now) && q.host == h.id && q.epoch == h.epoch && q.nonce != 0 && freshReturnTime(q.seen, now, hostCarReturnCapTTL) && freshReturnTime(p.seen, now, nativeTTL)
}
func returnPeer(peers map[string]nativePeer, id uint64) (nativePeer, bool) {
	var found nativePeer
	for _, p := range peers {
		if p.id == id {
			if found.id != 0 {
				return nativePeer{}, false
			}
			found = p
		}
	}
	return found, found.id != 0 && endpointOf(found) != ""
}
func mutuallyReturning(peers map[string]nativePeer, h storyHost, guest uint64, now time.Time) bool {
	owner, ok := returnPeer(peers, h.id)
	g, exists := returnPeer(peers, guest)
	return ok && exists && guest != h.id && endpointOf(owner) == h.endpoint && returnCapCurrent(owner, h, now) && returnCapCurrent(g, h, now)
}
func updateCarReturnCapability(peers map[string]nativePeer, key string, h storyHost, b []byte, inc uint64, now time.Time) []byte {
	if len(b) != hostCarReturnQuerySize || string(b[:8]) != hostCarReturnQuery || b[28] != 1 || b[29] != 0 || b[30] != 0 || b[31] != 0 || inc == 0 || binary.BigEndian.Uint64(b[16:24]) != inc {
		return nil
	}
	p, ok := peers[key]
	nonce := binary.BigEndian.Uint32(b[24:28])
	if !ok || nonce == 0 || p.id == 0 || p.id != binary.BigEndian.Uint64(b[8:16]) || endpointOf(p) != key || !freshReturnTime(p.seen, now, nativeTTL) {
		return nil
	}
	old := p.returnCap
	if old.nonce == 0 || nativeNewer(nonce, old.nonce) {
		// The nonce watermark belongs to the registered endpoint, not the
		// host scope. A delayed query cannot opt into a different epoch.
		p.returnCap = hostCarReturnCapability{host: h.id, epoch: h.epoch, nonce: nonce}
		if liveReturnScope(h, now) {
			p.returnCap.seen = now
		}
		peers[key] = p
	} else if nonce != old.nonce || old.host != h.id || old.epoch != h.epoch {
		return nil
	}
	// An exact duplicate may recover a lost response but never renews opt-in.
	reply := make([]byte, hostCarReturnCapabilitySize)
	copy(reply, hostCarReturnCapabilityMagic)
	binary.BigEndian.PutUint64(reply[8:16], p.id)
	binary.BigEndian.PutUint64(reply[16:24], inc)
	binary.BigEndian.PutUint64(reply[24:32], h.id)
	binary.BigEndian.PutUint32(reply[32:36], h.epoch)
	binary.BigEndian.PutUint32(reply[36:40], nonce)
	reply[40] = 1
	if q, ok := returnPeer(peers, h.id); ok && endpointOf(q) == h.endpoint && returnCapCurrent(q, h, now) {
		reply[40] |= 2
	}
	return reply
}
func parseCarReturnMap(b []byte) (v carReturnMapWire, ok bool) {
	if len(b) != hostCarReturnMapSize || string(b[:8]) != hostCarReturnMap || binary.BigEndian.Uint32(b[68:72]) != 0 {
		return
	}
	v = carReturnMapWire{host: binary.BigEndian.Uint64(b[8:16]), inc: binary.BigEndian.Uint64(b[16:24]), guest: binary.BigEndian.Uint64(b[24:32]), oldEntity: binary.BigEndian.Uint64(b[32:40]), newEntity: binary.BigEndian.Uint64(b[40:48]), epoch: binary.BigEndian.Uint32(b[48:52]), seq: binary.BigEndian.Uint32(b[52:56]), cut: binary.BigEndian.Uint32(b[56:60]), model: binary.BigEndian.Uint32(b[60:64]), instance: binary.BigEndian.Uint32(b[64:68])}
	ok = validReturnMap(v)
	return
}
func parseCarReturnAck(b []byte) (v carReturnAckWire, ok bool) {
	if len(b) != hostCarReturnAckSize || string(b[:8]) != hostCarReturnAck || b[69] != 0 || b[70] != 0 || b[71] != 0 {
		return
	}
	v = carReturnAckWire{carReturnMapWire: carReturnMapWire{guest: binary.BigEndian.Uint64(b[8:16]), inc: binary.BigEndian.Uint64(b[16:24]), host: binary.BigEndian.Uint64(b[24:32]), oldEntity: binary.BigEndian.Uint64(b[32:40]), newEntity: binary.BigEndian.Uint64(b[40:48]), epoch: binary.BigEndian.Uint32(b[48:52]), seq: binary.BigEndian.Uint32(b[52:56]), cut: binary.BigEndian.Uint32(b[56:60]), model: binary.BigEndian.Uint32(b[60:64]), instance: binary.BigEndian.Uint32(b[64:68])}, disposition: b[68]}
	ok = validReturnMap(v.carReturnMapWire) && (v.disposition == hostCarApplied || v.disposition == hostCarFailed)
	return
}
func validReturnMap(v carReturnMapWire) bool {
	return v.host != 0 && v.inc != 0 && v.guest != 0 && v.guest != v.host && v.oldEntity != 0 && v.newEntity > v.oldEntity && v.epoch != 0 && v.seq != 0 && v.cut != 0 && v.model != 0 && v.instance != 0
}
func returnWorldCurrent(w *hostWorldAuthority, h storyHost, now time.Time, limit time.Duration) bool {
	return w.latched && w.owner == h.id && w.endpoint == h.endpoint && w.epoch == h.epoch && w.flags&hostWorldVehicle != 0 && w.committed != 0 && freshReturnTime(w.seen, now, limit)
}

// The host must have been sent the actual current accepted LLW2 status ACK.
// This records a successful relay send, not proof the UDP recipient saw it.
func (s *hostCarClaims) noteReturnCutAck(p nativePeer, h storyHost, w *hostWorldAuthority, reply []byte, now time.Time) {
	if len(reply) >= hostWorldStatusSize && reply[50] == 1 && binary.BigEndian.Uint32(reply[40:44]) == w.committed && p.id == h.id && endpointOf(p) == h.endpoint && s.owner == h.id && s.epoch == h.epoch && returnWorldCurrent(w, h, now, hostCarReturnFresh) {
		s.returnAckCut = w.committed
		s.returnAckAt = w.seen
	}
}
func (s *hostCarClaims) requestReturn(p nativePeer, h storyHost, peers map[string]nativePeer, w *hostWorldAuthority, v hostCarWire, inc uint64, now time.Time) bool {
	if !mutuallyReturning(peers, h, v.guest, now) || !returnCapCurrent(p, h, now) || p.id != v.guest {
		return false
	}
	if old, ok := s.claims[p.id]; !ok || old.seq != v.seq {
		if !returnWorldCurrent(w, h, now, hostWorldLease) || !rawReturnFoot(p, now) {
			return false
		}
	}
	old, had := s.claims[p.id]
	if !s.requestMode(p, h, w, v, inc, now, true) {
		return false
	}
	if c, ok := s.claims[p.id]; ok && (!had || old.seq != c.seq) {
		s.reserveIdentityTransfer(&c, peers, h, w, p.id, now)
		s.claims[p.id] = c
	}
	return true
}
func sameReturnClaim(c hostCarClaim, v carReturnMapWire) bool {
	return c.returnMode && c.seq == v.seq && c.entity == v.oldEntity && c.returnProof.model == v.model && c.returnProof.instance == v.instance
}
func returnClaimEndpoints(c hostCarClaim, p nativePeer, h storyHost) bool {
	return c.returnProof.guestEndpoint == endpointOf(p) && c.returnProof.hostEndpoint == h.endpoint
}
func (s *hostCarClaims) decideReturn(p nativePeer, h storyHost, peers map[string]nativePeer, w *hostWorldAuthority, v hostCarWire, inc uint64, now time.Time) bool {
	if v.inc != inc || v.host != h.id || v.epoch != h.epoch || s.owner != h.id || s.epoch != h.epoch || p.id != h.id || endpointOf(p) != h.endpoint || !mutuallyReturning(peers, h, v.guest, now) {
		return false
	}
	c, ok := s.claims[v.guest]
	g, present := returnPeer(peers, v.guest)
	if !ok || !present || !c.returnMode || !returnClaimEndpoints(c, g, h) || c.seq != v.seq || c.entity != v.entity {
		return false
	}
	next := byte(0)
	switch {
	case v.op == hostCarGranted && c.state == hostCarPending && rawReturnFoot(g, now):
		next = hostCarGranted
	case v.op == hostCarRefused && c.state == hostCarPending:
		next = hostCarRefused
	case v.op == hostCarRefused && c.state == hostCarGranted:
		next = hostCarEnded
	case v.op == hostCarTaken && c.state == hostCarGranted:
		if !returnWorldCurrent(w, h, now, hostWorldLease) || !rawReturnDriver(g, c.returnProof.model, g.returnPose.instance, now) {
			return false
		}
		c.returnProof.instance = g.returnPose.instance
		c.returnProof.takenSeq = g.seq
		c.returnProof.maxAtTaken = w.maxID
		next = hostCarTaken
	case v.op == hostCarFailed && c.live():
		next = hostCarFailed
	}
	if next == 0 {
		return false
	}
	c.state, c.since = next, now
	c.returnProof.lastReport = time.Time{}
	s.claims[v.guest] = c
	return true
}
func (s *hostCarClaims) syncReturn(peers map[string]nativePeer, h storyHost, now time.Time) {
	for id, c := range s.claims {
		if !c.returnMode {
			continue
		}
		if !c.live() {
			if now.Before(c.since) || now.Sub(c.since) > hostCarKeepResult {
				delete(s.claims, id)
			}
			continue
		}
		g, present := returnPeer(peers, id)
		if c.returnProof.transfer.token != 0 && !mutuallyTransfer(peers, h, id, now) {
			c.returnProof.transfer.failed = true
		}
		next := byte(0)
		if !present || !returnClaimEndpoints(c, g, h) || !mutuallyReturning(peers, h, id, now) || s.owner != h.id || s.epoch != h.epoch || now.Before(c.since) || now.Before(c.polled) {
			if c.state == hostCarPending || c.state == hostCarGranted {
				next = hostCarEnded
			} else {
				next = hostCarFailed
			}
		}
		if next == 0 {
			switch c.state {
			case hostCarPending, hostCarGranted:
				if now.Sub(c.polled) > hostCarSilence || c.state == hostCarGranted && now.Sub(c.since) > hostCarGrantLimit {
					next = hostCarEnded
				}
			case hostCarTaken:
				if nativeNewer(g.seq, c.returnProof.takenSeq) {
					// Every accepted pose calls syncReturn. A sanitized passenger or a
					// conflicting raw car/legacy pose cannot be hidden by a later foot pose.
					if rawReturnFoot(g, now) {
						c.returnProof.returning = now
						next = hostCarReturning
					} else if !rawReturnDriver(g, c.returnProof.model, c.returnProof.instance, g.seen) {
						next = hostCarFailed
					}
				}
			case hostCarReturning, hostCarBound:
				if !freshReturnTime(c.returnProof.returning, now, hostCarReturnLimit) || !nativeNewer(g.seq, c.returnProof.takenSeq) || !rawReturnFoot(g, g.seen) {
					next = hostCarFailed
				}
			}
		}
		if next != 0 {
			c.state, c.since = next, now
			c.returnProof.lastReport = time.Time{}
		}
		s.claims[id] = c
	}
}

// A mapping is the proposed exact new parked network ID in a current accepted
// LLW2 host cut. Do not queue ahead-of-cut or reinterpret an earlier snapshot.
func (s *hostCarClaims) bindReturn(p nativePeer, h storyHost, peers map[string]nativePeer, w *hostWorldAuthority, v carReturnMapWire, inc uint64, now time.Time) bool {
	if !validReturnMap(v) || v.inc != inc || v.host != h.id || v.epoch != h.epoch || s.owner != h.id || s.epoch != h.epoch || p.id != h.id || endpointOf(p) != h.endpoint || !mutuallyReturning(peers, h, v.guest, now) {
		return false
	}
	c, ok := s.claims[v.guest]
	g, present := returnPeer(peers, v.guest)
	if !ok || !present || !sameReturnClaim(c, v) || !returnClaimEndpoints(c, g, h) || c.state != hostCarReturning && c.state != hostCarBound || !freshReturnTime(c.returnProof.returning, now, hostCarReturnLimit) || !nativeNewer(g.seq, c.returnProof.takenSeq) || !rawReturnFoot(g, now) || !returnWorldCurrent(w, h, now, hostCarReturnFresh) || w.committed != v.cut || s.returnAckCut != v.cut || s.returnAckAt != w.seen || v.newEntity <= c.returnProof.maxAtTaken {
		return false
	}
	if _, still := w.active[v.oldEntity]; still {
		return false
	}
	e, live := w.active[v.newEntity]
	if !live || e.ID != v.newEntity || e.Owner != h.id || e.Kind != worldVehicle || e.Op != worldSpawn || e.Model != v.model || movingTraffic(e) || e.Seen != w.seen {
		return false
	}
	q := &c.returnProof
	if q.newEntity != 0 {
		if q.newEntity != v.newEntity {
			return false
		}
		if q.cut == v.cut {
			return true
		} // repeat exact proof: no renewal, even on report
		if !nativeNewer(v.cut, q.cut) {
			return false
		}
	} else {
		// New IDs are monotonic within the exact host epoch. Keep a bounded
		// never-reuse watermark: lower concurrently mapped IDs out of order fail
		// closed rather than allocating unbounded terminal identity history.
		if v.newEntity <= s.returnIDWatermark {
			return false
		}
		s.returnIDWatermark = v.newEntity
		q.newEntity = v.newEntity
	}
	q.cut = v.cut
	q.proofAt = w.seen
	q.lastReport = time.Time{}
	c.state, c.since = hostCarBound, now
	s.claims[v.guest] = c
	return true
}
func currentBoundProof(c hostCarClaim, h storyHost, w *hostWorldAuthority, now time.Time) bool {
	q := c.returnProof
	if q.newEntity == 0 || !freshReturnTime(q.returning, now, hostCarReturnLimit) || !freshReturnTime(q.proofAt, now, hostCarReturnFresh) || !returnWorldCurrent(w, h, now, hostCarReturnFresh) || w.committed != q.cut || w.seen != q.proofAt {
		return false
	}
	if _, live := w.active[c.entity]; live {
		return false
	}
	e, live := w.active[q.newEntity]
	return live && e.ID == q.newEntity && e.Kind == worldVehicle && e.Owner == h.id && e.Model == q.model && e.Op == worldSpawn && !movingTraffic(e) && e.Seen == q.proofAt
}

// Only a complete successful send of a bound receipt to the claim's own guest
// endpoint counts. A repeat of a known cut leaves the first record untouched;
// a full history forgets its oldest cut and so refuses, never accepts, more.
func (q *hostCarReturnProof) noteSent(cut, guestNonce, hostNonce uint32) {
	if _, known := q.sentCut(cut); known || cut == 0 || guestNonce == 0 || hostNonce == 0 {
		return
	}
	q.sent[q.sentCount%hostCarReturnSentCuts] = sentReturnCut{cut, guestNonce, hostNonce}
	q.sentCount++
}
func (q *hostCarReturnProof) sentCut(cut uint32) (sentReturnCut, bool) {
	for _, r := range q.sent {
		if cut != 0 && r.cut == cut {
			return r, true
		}
	}
	return sentReturnCut{}, false
}

// Opt-in nonces advance about every second, so a later one is the same
// uninterrupted opt-in. A lower one is an endpoint that registered again.
func sameReturnOptIn(current, sent uint32) bool {
	return current == sent || nativeNewer(current, sent)
}

// The current accepted host world must itself still show the mapping, whatever
// cut the guest answered: new car present and parked, old ID gone.
func returnMappingCurrent(c hostCarClaim, h storyHost, w *hostWorldAuthority, now time.Time) bool {
	q := c.returnProof
	if q.newEntity == 0 || !returnWorldCurrent(w, h, now, hostCarReturnFresh) {
		return false
	}
	if _, live := w.active[c.entity]; live {
		return false
	}
	e, live := w.active[q.newEntity]
	return live && e.ID == q.newEntity && e.Kind == worldVehicle && e.Owner == h.id && e.Model == q.model && e.Op == worldSpawn && !movingTraffic(e) && e.Seen == w.seen
}

// The host commits a new cut about every 200 ms, so an honest answer is often
// overtaken. Its authority is the exact cut this relay sent and the original
// return limit. Pose and world freshness are separate, current requirements.
func (s *hostCarClaims) ackReturn(p nativePeer, h storyHost, peers map[string]nativePeer, w *hostWorldAuthority, v carReturnAckWire, inc uint64, now time.Time) bool {
	if !validReturnMap(v.carReturnMapWire) || v.disposition != hostCarApplied && v.disposition != hostCarFailed || v.inc != inc || v.host != h.id || v.epoch != h.epoch || s.owner != h.id || s.epoch != h.epoch || p.id != v.guest || !mutuallyReturning(peers, h, v.guest, now) {
		return false
	}
	c, ok := s.claims[v.guest]
	if !ok || !sameReturnClaim(c, v.carReturnMapWire) || c.returnProof.newEntity != v.newEntity || !returnClaimEndpoints(c, p, h) {
		return false
	}
	if c.state == hostCarApplied || c.state == hostCarFailed {
		return c.returnProof.cut == v.cut && c.state == v.disposition
	}
	sent, known := c.returnProof.sentCut(v.cut)
	owner, present := returnPeer(peers, h.id)
	if c.state != hostCarBound || !known || !present || !sameReturnOptIn(p.returnCap.nonce, sent.guestNonce) || !sameReturnOptIn(owner.returnCap.nonce, sent.hostNonce) || !freshReturnTime(c.returnProof.returning, now, hostCarReturnLimit) || !returnMappingCurrent(c, h, w, now) || !nativeNewer(p.seq, c.returnProof.takenSeq) || !rawReturnFoot(p, now) {
		return false
	}
	c.state, c.since = v.disposition, now
	s.finishIdentityTransfer(&c, peers, h, w, v.guest, now)
	// Remember which cut was answered. Its proof time stays as it was, so a
	// receipt for an overtaken cut is never re-aged; LLV3ST00 tells the result.
	c.returnProof.cut = v.cut
	c.returnProof.lastReport = time.Time{}
	s.claims[v.guest] = c
	return true
}
func (s *hostCarClaims) returnPacket(recipient, guest, inc uint64, h storyHost, w *hostWorldAuthority, now time.Time) []byte {
	c, ok := s.claims[guest]
	if !ok || !c.returnMode || recipient != guest && recipient != h.id || s.owner != h.id || s.epoch != h.epoch || c.state != hostCarBound && c.state != hostCarApplied && c.state != hostCarFailed || !currentBoundProof(c, h, w, now) {
		return nil
	}
	q := c.returnProof
	age := uint16((now.Sub(q.proofAt) + time.Millisecond - 1) / time.Millisecond)
	if age > 600 {
		return nil
	}
	b := make([]byte, hostCarReturnReceiptSize)
	copy(b, hostCarReturnReceipt)
	binary.BigEndian.PutUint64(b[8:16], recipient)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], h.id)
	binary.BigEndian.PutUint64(b[32:40], guest)
	binary.BigEndian.PutUint64(b[40:48], c.entity)
	binary.BigEndian.PutUint64(b[48:56], q.newEntity)
	binary.BigEndian.PutUint32(b[56:60], h.epoch)
	binary.BigEndian.PutUint32(b[60:64], c.seq)
	binary.BigEndian.PutUint32(b[64:68], q.cut)
	binary.BigEndian.PutUint32(b[68:72], q.model)
	binary.BigEndian.PutUint32(b[72:76], q.instance)
	binary.BigEndian.PutUint16(b[76:78], age)
	b[78] = c.state
	return b
}
func (s *hostCarClaims) reportReturn(conn *net.UDPConn, peers map[string]nativePeer, h storyHost, w *hostWorldAuthority, guest, inc uint64, now time.Time) {
	c, ok := s.claims[guest]
	if !ok || !c.returnMode || s.owner != h.id || s.epoch != h.epoch {
		return
	}
	for _, p := range peers {
		if endpointOf(p) == "" || !freshReturnTime(p.seen, now, nativeTTL) {
			continue
		}
		if p.id == guest && endpointOf(p) == c.returnProof.guestEndpoint || p.id == h.id && endpointOf(p) == c.returnProof.hostEndpoint {
			if b := s.packet(p.id, guest, inc); b != nil {
				_, _ = conn.WriteToUDP(b, p.address)
			}
			if mutuallyReturning(peers, h, guest, now) {
				if b := s.returnPacket(p.id, guest, inc, h, w, now); b != nil {
					sent, err := conn.WriteToUDP(b, p.address)
					if owner, ok := returnPeer(peers, h.id); ok && err == nil && sent == len(b) && p.id == guest && c.state == hostCarBound {
						c.returnProof.noteSent(c.returnProof.cut, p.returnCap.nonce, owner.returnCap.nonce)
					}
				}
			}
		}
	}
	c.returnProof.lastReport = now
	s.claims[guest] = c
}
func (s *hostCarClaims) pumpReturn(conn *net.UDPConn, peers map[string]nativePeer, h storyHost, w *hostWorldAuthority, inc uint64, now time.Time) {
	for guest, c := range s.claims {
		if c.returnMode && (c.returnProof.lastReport.IsZero() || now.Before(c.returnProof.lastReport) || now.Sub(c.returnProof.lastReport) >= hostCarReturnReportInterval) {
			s.reportReturn(conn, peers, h, w, guest, inc, now)
		}
	}
}
