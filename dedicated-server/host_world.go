// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"time"
)

// LLW2 is an explicit host observation lease, not proof of guest rendering,
// local population suppression, police AI, damage, or shared physics.
const (
	hostWorldUp                     = "LLW2UP00"
	hostWorldVitalityUp             = "LLW2UP01"
	hostWorldVitalityPoll           = "LLW2QRY1"
	hostWorldVitalityDown           = "LLW2DN01"
	hostWorldVitalityAgePoll        = "LLW2QRY2"
	hostWorldVitalityAgeDown        = "LLW2DN02"
	hostWorldPoll                   = "LLW2QRY0"
	hostWorldDown                   = "LLW2DN00"
	hostWorldHeader                 = 40
	hostWorldStatusSize             = 52
	hostWorldPollSize               = 28
	hostWorldPed             uint16 = 1
	hostWorldVehicle         uint16 = 2
	hostWorldAll                    = hostWorldPed | hostWorldVehicle
	hostWorldMax                    = 112
	hostWorldMaxChunks              = 8
	hostWorldLease                  = 1200 * time.Millisecond
	hostWorldPendingTTL             = 400 * time.Millisecond
)

type hostWorldChunk struct {
	owner, incarnation   uint64
	epoch, seq           uint32
	flags, index, chunks uint16
	records              []WorldEntity
	vitality             bool
}

func parseHostWorldChunk(b []byte) (hostWorldChunk, bool) {
	var v hostWorldChunk
	if len(b) < hostWorldHeader || (string(b[:8]) != hostWorldUp && string(b[:8]) != hostWorldVitalityUp) {
		return v, false
	}
	v.vitality = string(b[:8]) == hostWorldVitalityUp
	v.owner = binary.BigEndian.Uint64(b[8:16])
	v.incarnation = binary.BigEndian.Uint64(b[16:24])
	v.epoch = binary.BigEndian.Uint32(b[24:28])
	v.seq = binary.BigEndian.Uint32(b[28:32])
	v.flags = binary.BigEndian.Uint16(b[32:34])
	count := binary.BigEndian.Uint16(b[34:36])
	v.index = binary.BigEndian.Uint16(b[36:38])
	v.chunks = binary.BigEndian.Uint16(b[38:40])
	if v.owner == 0 || v.incarnation == 0 || v.epoch == 0 || v.flags&^hostWorldAll != 0 || v.chunks == 0 || v.chunks > hostWorldMaxChunks || v.index >= v.chunks || count > worldMaxRecords || len(b) != hostWorldHeader+int(count)*worldRecordSize {
		return v, false
	}
	// Canonical full chunks except the last; empty means one explicit empty/disabled observation.
	if v.index+1 < v.chunks && count != worldMaxRecords || v.chunks > 1 && count == 0 || v.flags == 0 && (v.chunks != 1 || count != 0) {
		return v, false
	}
	for i := 0; i < int(count); i++ {
		e, ok := decodeWorldRecord(b[hostWorldHeader+i*worldRecordSize : hostWorldHeader+(i+1)*worldRecordSize])
		if !ok || e.Owner != v.owner || e.ID == e.Owner || e.Op != worldSpawn || !hostWorldKindAllowed(e, v.flags) {
			return v, false
		}
		if e.Kind == worldPed {
			if v.vitality && !validPedVitalitySource(e) {
				return v, false
			}
			if !v.vitality {
				stripPedVitality(&e)
			}
		}
		v.records = append(v.records, e)
	}
	return v, true
}
func hostWorldKindAllowed(e WorldEntity, flags uint16) bool {
	if e.Kind == worldPed {
		return flags&hostWorldPed != 0 && e.Flags == worldHostVisualPed
	}
	return e.Kind == worldVehicle && flags&hostWorldVehicle != 0
}
func isAmbientKind(e WorldEntity) bool { return e.Kind == worldPed || e.Kind == worldVehicle }

type hostWorldPending struct {
	seq           uint32
	flags, chunks uint16
	mask          uint16
	parts         [hostWorldMaxChunks][]WorldEntity
	since         time.Time
	vitality      bool
}
type hostWorldAuthority struct {
	latched   bool // no legacy ambient downgrade in this relay lifetime after a complete LLW2 commit
	owner     uint64
	epoch     uint32
	endpoint  string
	seq       uint32
	seqSeen   bool
	pending   hostWorldPending
	seen      time.Time
	flags     uint16
	committed uint32
	active    map[uint64]WorldEntity
	regions   [2]hostWorldRegion
	seats     [2]hostSeats
	// Highest record ID ever committed for this owner and epoch. A record
	// not in the current cut must exceed it: retired IDs can never revive,
	// in O(1) memory and without a lifetime cap (host IDs are monotonic).
	maxID           uint64
	receipts        map[uint64]hostWorldReceipt
	ackMarks        map[uint64]hostWorldAckMark
	bindings        map[uint64]map[uint32]hostWorldSnapshotBinding // per guest: snapshot seq -> membership
	identities      [2]identityParts
	identityCommit  uint32
	identityMax     uint64
	identityActive  map[uint64]identityMeta
	identityRows    map[uint64]uint64
	identityAliases map[uint64]identityAlias
	identityPolls   map[uint64]time.Time
}

func (s *hostWorldAuthority) retire(world map[uint64]WorldEntity, now time.Time) bool {
	changed := false
	for id := range s.active {
		if e, ok := world[id]; ok && e.Owner == s.owner && isAmbientKind(e) && e.Op != worldDespawn {
			e.Op = worldDespawn
			e.Seen = now
			world[id] = e
			changed = true
		}
	}
	s.active = nil
	s.receipts = nil
	s.bindings = nil
	s.regions = [2]hostWorldRegion{}
	s.seats = [2]hostSeats{}
	s.identities = [2]identityParts{}
	s.identityActive = nil
	s.identityRows = nil
	s.identityAliases = nil
	s.identityPolls = nil
	s.seen = time.Time{}
	s.flags = 0
	return changed
}
func (s *hostWorldAuthority) sync(world map[uint64]WorldEntity, h storyHost, now time.Time) bool {
	if s.owner != h.id || s.epoch != h.epoch || s.endpoint != h.endpoint || h.active {
		changed := s.retire(world, now)
		// New epoch requires an entirely new observation. Old datagrams cannot revive it.
		latch := s.latched
		*s = hostWorldAuthority{latched: latch, owner: h.id, epoch: h.epoch, endpoint: h.endpoint}
		return changed
	}
	if !s.pending.since.IsZero() && (now.Before(s.pending.since) || now.Sub(s.pending.since) > hostWorldPendingTTL) {
		s.pending = hostWorldPending{}
	}
	if !s.seen.IsZero() && (now.Before(s.seen) || now.Sub(s.seen) > hostWorldLease) {
		return s.retire(world, now)
	}
	return false
}
func (s *hostWorldAuthority) apply(world map[uint64]WorldEntity, peers map[string]nativePeer, h storyHost, p nativePeer, v hostWorldChunk, inc uint64, movingAllowed bool, now time.Time) bool {
	if h.id == 0 || h.active || h.epoch == 0 || v.owner != h.id || v.owner != p.id || v.incarnation != inc || v.epoch != h.epoch || p.address == nil || p.address.String() != h.endpoint || now.Before(h.seen) || now.Sub(h.seen) > nativeTTL || now.Before(p.seen) || now.Sub(p.seen) > nativeTTL {
		return false
	}
	if s.owner != h.id || s.epoch != h.epoch || s.endpoint != h.endpoint {
		return false
	} // caller synchronizes prior to accepting
	if !s.seqSeen || nativeNewer(v.seq, s.seq) {
		s.seqSeen = true
		s.seq = v.seq
		s.pending = hostWorldPending{seq: v.seq, flags: v.flags, chunks: v.chunks, since: now, vitality: v.vitality}
	} else if v.seq != s.seq || s.pending.since.IsZero() {
		return false
	}
	q := &s.pending
	if q.flags != v.flags || q.chunks != v.chunks || q.vitality != v.vitality {
		s.pending = hostWorldPending{}
		return false
	}
	bit := uint16(1) << v.index
	if q.mask&bit != 0 {
		old := q.parts[v.index]
		same := len(old) == len(v.records)
		if same {
			for i := range old {
				if old[i] != v.records[i] {
					same = false
					break
				}
			}
		}
		if !same {
			s.pending = hostWorldPending{}
		}
		return false
	}
	q.parts[v.index] = v.records
	q.mask |= bit
	if q.mask != (uint16(1)<<q.chunks)-1 {
		return false
	}
	// Consume the sequence even on invalid complete content. A retry must be a newer complete observation.
	pending := *q
	s.pending = hostWorldPending{}
	next := map[uint64]WorldEntity{}
	for _, part := range pending.parts {
		for _, e := range part {
			// The complete atomic path must obey the same shared ID reserve as
			// LLW1. Recheck the CURRENT peer set at commit: a player may
			// have registered after an earlier reordered fragment arrived.
			prior, live := s.active[e.ID]
			// Terminal health is monotonic for this network generation.
			if e.Kind == worldPed {
				if pending.vitality && !validPedVitalitySource(e) {
					return false
				}
				if live && pedVitalityTerminal(prior) && (!pending.vitality || e.State != pedVitalityDeadSource) {
					return false
				}
				if pending.vitality {
					e.State += 0x10
				} else {
					stripPedVitality(&e)
				}
			}
			if _, duplicate := next[e.ID]; duplicate || !live && e.ID <= s.maxID || !worldEntityIDAvailable(e, peers, now) || movingTraffic(e) && !movingAllowed {
				return false
			}
			if old, ok := world[e.ID]; ok && (old.Owner != e.Owner || old.Kind != e.Kind || old.Model != e.Model || old.Flags != e.Flags || (old.Op == worldDespawn && !(live && pedVitalityTerminal(prior) && pedVitalityTerminal(e)))) {
				return false
			}
			if parkedAppearanceTagged(e) && !validParkedAppearanceSource(e) {
				stripParkedAppearance(&e)
			}
			e.Seen = now
			next[e.ID] = e
		}
	}
	if len(next) > hostWorldMax {
		return false
	}
	// Reserve space for still-live player/object records and tombstones; no partial eviction to make room.
	newIDs := 0
	for id := range next {
		if _, ok := world[id]; !ok {
			newIDs++
		}
	}
	// LLW2 commits directly, so explicitly preserve LLW1's last four
	// body slots; refresh/withdrawal of existing IDs remains possible even
	// if registered bodies have since filled the reserve. All old tombstones
	// still occupy their actual registry slots, no active eviction.
	if len(world)+newIDs > worldEntityCap || newIDs > 0 && len(world)+newIDs > worldEntityCap-nativeCap {
		return false
	}
	// The next cut replaces all ambient entries. Only surviving host
	// non-player objects count in addition to the new ambient cut. Keep
	// the owner's reserved body slot regardless of legacy object uploads.
	ownedNonPlayer := len(next)
	for _, e := range world {
		if e.Owner == h.id && e.Op != worldDespawn && e.Kind != worldPlayer && !isAmbientKind(e) {
			ownedNonPlayer++
		}
	}
	if ownedNonPlayer >= worldPeerEntityCap {
		return false
	}
	// Distinct generation IDs in an authoritative complete pool cut can be
	// physically adjacent (motorcycles, traffic queues, collisions). The
	// duplicate-ID and owner checks above are the identity proof; proximity
	// alone must not reject an entire cut. Legacy LLW1 retains its separate
	// incremental duplicate-visual heuristic.
	// Commit the bounded host cut atomically in the relay read loop. Retire only network records,
	// never game entities. WorldPlayer and WorldObject paths remain independent.
	for id, e := range world {
		if !isAmbientKind(e) || e.Op == worldDespawn {
			continue
		}
		if _, ok := next[id]; !ok {
			e.Op = worldDespawn
			e.Seen = now
			world[id] = e
		}
	}
	for id, e := range next {
		// Terminal observation is a network withdrawal, never a living replica.
		if pedVitalityTerminal(e) {
			e.Op = worldDespawn
		}
		world[id] = e
	}
	s.latched = true
	s.active = next
	s.flags = pending.flags
	s.seen = now
	s.committed = pending.seq
	for id := range next {
		if id > s.maxID {
			s.maxID = id
		}
	}
	return true
}
func (s *hostWorldAuthority) status(recipient, inc uint64, h storyHost, request uint32, now time.Time) []byte {
	b := make([]byte, hostWorldStatusSize)
	copy(b, hostWorldDown)
	binary.BigEndian.PutUint64(b[8:16], recipient)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], h.id)
	binary.BigEndian.PutUint32(b[32:36], h.epoch)
	binary.BigEndian.PutUint32(b[36:40], request)
	if s.latched {
		b[51] = 1
	}
	if h.active || h.id == 0 || s.owner != h.id || s.epoch != h.epoch || s.seen.IsZero() || now.Before(s.seen) || now.Sub(s.seen) > hostWorldLease {
		return b
	}
	binary.BigEndian.PutUint32(b[40:44], s.committed)
	binary.BigEndian.PutUint16(b[44:46], s.flags)
	var peds, cars uint16
	for _, e := range s.active {
		if e.Kind == worldPed && !pedVitalityTerminal(e) {
			peds++
		} else if e.Kind == worldVehicle {
			cars++
		}
	}
	binary.BigEndian.PutUint16(b[46:48], peds)
	binary.BigEndian.PutUint16(b[48:50], cars)
	b[50] = 1
	return b
}

// The requested current status, with source age rounded UP. The guest binds
// the same commit to a complete snapshot and adds its entire local poll RTT.
func (s *hostWorldAuthority) vitalityAgeStatus(recipient, inc uint64, h storyHost, request uint32, now time.Time) []byte {
	b := s.status(recipient, inc, h, request, now)
	copy(b, hostWorldVitalityAgeDown)
	b = append(b, 0, 0)
	if b[50] != 0 {
		age := (now.Sub(s.seen) + time.Millisecond - 1) / time.Millisecond
		if age < 0 || age > 1200 {
			b[50] = 0
			for i := 40; i < 50; i++ {
				b[i] = 0
			}
		} else {
			binary.BigEndian.PutUint16(b[52:54], uint16(age))
		}
	}
	return b
}
