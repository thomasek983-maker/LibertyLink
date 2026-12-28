// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"bytes"
	"encoding/binary"
	"time"
)

// Optional read-only identity projection sidecar; LLW2 remains unchanged.
// Tokens are scoped to relay incarnation/host/epoch and never authorize a native operation.
const (
	hostIdentityUp                 = "LLW3IDUP"
	hostIdentityDown               = "LLW3IDDN"
	hostIdentityPoll               = "LLW3IDQ0"
	hostIdentityHeader             = 44
	hostIdentityRow                = 28
	hostIdentityPerPacket          = 40
	hostIdentityChunks             = 14
	relayIdentityProjection uint32 = 4
)

type identityParts struct {
	seq     uint32
	chunks  uint8
	first   time.Time
	parts   [hostIdentityChunks][]byte
	invalid bool
}
type identityMeta struct {
	kind  byte
	model uint32
}

func validIdentityRow(r []byte) bool {
	if len(r) != hostIdentityRow || binary.BigEndian.Uint64(r) == 0 || binary.BigEndian.Uint64(r[8:]) == 0 || r[26] != 0 || r[27] != 0 {
		return false
	}
	model, serial := binary.BigEndian.Uint32(r[16:]), binary.BigEndian.Uint32(r[20:])
	kind, seat := r[24], r[25]
	return model != 0 && (serial != 0 && kind == worldPed && seat <= 8 && model > 0xffff || serial == 0 && seat == 255 && (kind == worldPed || kind == worldVehicle))
}
func (s *hostWorldAuthority) observeIdentity(p nativePeer, h storyHost, b []byte, inc uint64, now time.Time) bool {
	if len(b) < hostIdentityHeader || string(b[:8]) != hostIdentityUp || h.id == 0 || h.active || p.id != h.id || p.address == nil || p.address.String() != h.endpoint || now.Before(p.seen) || now.Sub(p.seen) > nativeTTL || now.Before(h.seen) || now.Sub(h.seen) > nativeTTL || s.owner != h.id || s.epoch != h.epoch || s.endpoint != h.endpoint || binary.BigEndian.Uint64(b[8:]) != h.id || binary.BigEndian.Uint64(b[16:]) != inc || binary.BigEndian.Uint64(b[24:]) != h.id || binary.BigEndian.Uint32(b[32:]) != h.epoch {
		return false
	}
	seq, count, index, chunks := binary.BigEndian.Uint32(b[36:]), int(binary.BigEndian.Uint16(b[40:])), b[42], b[43]
	if seq == 0 || chunks == 0 || chunks > hostIdentityChunks || index >= chunks || count > hostIdentityPerPacket || len(b) != hostIdentityHeader+count*hostIdentityRow || (index+1 < chunks && count != hostIdentityPerPacket) || (chunks > 1 && count == 0) {
		return false
	}
	for o := hostIdentityHeader; o < len(b); o += hostIdentityRow {
		if !validIdentityRow(b[o : o+hostIdentityRow]) {
			return false
		}
	}
	q := &s.identities[1]
	if q.seq != seq {
		if q.seq != 0 && !nativeNewer(seq, q.seq) {
			return false
		}
		s.identities[0], s.identities[1] = s.identities[1], identityParts{seq: seq, chunks: chunks, first: now}
	}
	if q.invalid {
		return false
	}
	if q.chunks != chunks {
		q.invalid = true
		if q.seq == s.identityCommit {
			s.identityActive = nil
		}
		return false
	}
	if prior := q.parts[index]; prior != nil {
		if !bytes.Equal(prior, b[hostIdentityHeader:]) {
			q.invalid = true
			if q.seq == s.identityCommit {
				s.identityActive = nil
			}
		}
		return false
	}
	if now.Before(q.first) || now.Sub(q.first) > hostWorldPendingTTL {
		q.invalid = true
		if q.seq == s.identityCommit {
			s.identityActive = nil
		}
		return false
	}
	q.parts[index] = append([]byte{}, b[hostIdentityHeader:]...)
	return true
}

// A registered guest can request at most one bounded projection every 80 ms.
func (s *hostWorldAuthority) identityPollAllowed(id uint64, now time.Time) bool {
	if s.identityPolls == nil {
		s.identityPolls = make(map[uint64]time.Time)
	}
	for id, at := range s.identityPolls {
		if now.Before(at) || now.Sub(at) > nativeTTL {
			delete(s.identityPolls, id)
		}
	}
	if at, ok := s.identityPolls[id]; ok && now.Sub(at) < 80*time.Millisecond {
		return false
	}
	if _, ok := s.identityPolls[id]; !ok && len(s.identityPolls) >= nativeCap {
		return false
	}
	s.identityPolls[id] = now
	return true
}
func (s *hostWorldAuthority) identityPackets(recipient, inc uint64, h storyHost, now time.Time) [][]byte {
	if h.id == 0 || h.active || recipient == h.id || s.owner != h.id || s.epoch != h.epoch || s.seen.IsZero() || now.Before(s.seen) || now.Sub(s.seen) > hostWorldLease {
		return nil
	}
	for _, q := range s.identities {
		if q.seq == 0 || q.seq != s.committed || q.invalid {
			continue
		}
		// Every row must refer to an actual current cut projection. Validate occupants against
		// the existing independently assembled LLW2 seat roster, not arbitrary serials.
		seatRows := map[uint32][]byte{}
		for _, part := range s.seatPackets(recipient, inc, h, now) {
			for o := hostSeatDownHeader; o < len(part); o += hostSeatRecord {
				r := part[o : o+hostSeatRecord]
				if r[17] == 0 {
					seatRows[binary.BigEndian.Uint32(r[8:])] = r
				}
			}
		}
		tokens := map[uint64]identityMeta{}
		entities := map[uint64]bool{}
		rawRows := map[uint64]uint64{}
		serials := map[uint32]bool{}
		var out [][]byte
		for i := uint8(0); i < q.chunks; i++ {
			part := q.parts[i]
			if part == nil {
				return nil
			}
			for o := 0; o < len(part); o += hostIdentityRow {
				r := part[o : o+hostIdentityRow]
				token, id := binary.BigEndian.Uint64(r), binary.BigEndian.Uint64(r[8:])
				model, serial := binary.BigEndian.Uint32(r[16:]), binary.BigEndian.Uint32(r[20:])
				kind, seat := r[24], r[25]
				meta := identityMeta{kind, model}
				if _, dup := tokens[token]; dup {
					return nil
				}
				tokens[token] = meta
				e, ok := s.active[id]
				if !ok || e.Owner != h.id || e.Op != worldSpawn || pedVitalityTerminal(e) {
					return nil
				}
				if serial != 0 {
					sr, ok := seatRows[serial]
					if !ok || serials[serial] || !movingTraffic(e) || binary.BigEndian.Uint64(sr) != id || binary.BigEndian.Uint32(sr[12:]) != model || sr[16] != seat {
						return nil
					}
					serials[serial] = true
				} else {
					if entities[id] || e.Kind != kind || e.Model != model {
						return nil
					}
					entities[id] = true
					rawRows[id] = token
				}
			}
			b := make([]byte, hostIdentityHeader, len(part)+hostIdentityHeader)
			copy(b, hostIdentityDown)
			binary.BigEndian.PutUint64(b[8:], recipient)
			binary.BigEndian.PutUint64(b[16:], inc)
			binary.BigEndian.PutUint64(b[24:], h.id)
			binary.BigEndian.PutUint32(b[32:], h.epoch)
			binary.BigEndian.PutUint32(b[36:], s.committed)
			binary.BigEndian.PutUint16(b[40:], uint16(len(part)/hostIdentityRow))
			b[42], b[43] = i, q.chunks
			out = append(out, append(b, part...))
		}
		for id, e := range s.active {
			if !pedVitalityTerminal(e) && !entities[id] {
				return nil
			}
		}
		if len(serials) != len(seatRows) {
			return nil
		}
		// Tokens disappear permanently on a confirmed projection withdrawal; a later
		// projection can only reuse a still-present token with same kind/model, or a
		// numerically newer token. This is bounded and scoped to one host epoch.
		if s.identityCommit != q.seq {
			if s.identityCommit != 0 && !nativeNewer(q.seq, s.identityCommit) {
				return nil
			}
			max := s.identityMax
			for token, meta := range tokens {
				if prev, ok := s.identityActive[token]; ok {
					if prev != meta {
						return nil
					}
				} else if token <= s.identityMax {
					return nil
				}
				if token > max {
					max = token
				}
			}
			s.identityMax = max
			s.identityCommit = q.seq
			s.identityActive = tokens
			s.identityRows = rawRows
			pruneIdentityAliases(s.identityAliases, tokens)
		} else {
			if len(tokens) != len(s.identityActive) {
				return nil
			}
			for token, meta := range tokens {
				if s.identityActive[token] != meta {
					return nil
				}
			}
		}
		// Rewrite only on a strictly newer complete cut than the accepted LLV3 ACK.
		canonical := map[uint64]bool{}
		for _, b := range out {
			for at := hostIdentityHeader; at < len(b); at += hostIdentityRow {
				raw := binary.BigEndian.Uint64(b[at:])
				token := s.canonicalToken(raw, q.seq)
				if canonical[token] {
					return nil
				}
				canonical[token] = true
				binary.BigEndian.PutUint64(b[at:], token)
			}
		}
		return out
	}
	return nil
}
