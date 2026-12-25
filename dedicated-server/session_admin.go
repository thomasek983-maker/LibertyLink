// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"time"
)

const kickSize = 40
const kickCooldown = 15 * time.Second
const kickLimit = 32
const (
	kickRequest byte = 1
	kickReceipt byte = 2
	kickNotice  byte = 3
)

type kickPacket struct {
	kind       byte
	host       uint64
	seq, epoch uint32
	target     uint64
}
type kickTombstone struct {
	packet            kickPacket
	until, lastNotice time.Time
}
type sessionAdmin struct {
	host       uint64
	endpoint   string
	epoch, seq uint32
	last       time.Time
	removed    map[string]kickTombstone
}

func parseKick(b []byte, magic string) (kickPacket, bool) {
	var r kickPacket
	if len(b) != kickSize || string(b[:8]) != magic || b[8] != 1 || b[10] != 0 || b[11] != 0 {
		return r, false
	}
	if magic == "LLK1UP00" && b[9] != kickRequest || magic == "LLK1DN00" && b[9] != kickReceipt && b[9] != kickNotice {
		return r, false
	}
	for _, v := range b[36:] {
		if v != 0 {
			return r, false
		}
	}
	r = kickPacket{b[9], binary.BigEndian.Uint64(b[12:20]), binary.BigEndian.Uint32(b[20:24]), binary.BigEndian.Uint32(b[24:28]), binary.BigEndian.Uint64(b[28:36])}
	return r, r.host != 0 && r.target != 0 && r.target != r.host && r.seq != 0 && r.epoch != 0
}
func encodeKick(magic string, r kickPacket) []byte {
	b := make([]byte, kickSize)
	copy(b, magic)
	b[8] = 1
	b[9] = r.kind
	binary.BigEndian.PutUint64(b[12:20], r.host)
	binary.BigEndian.PutUint32(b[20:24], r.seq)
	binary.BigEndian.PutUint32(b[24:28], r.epoch)
	binary.BigEndian.PutUint64(b[28:36], r.target)
	return b
}
func (s *sessionAdmin) sync(h storyHost, now time.Time) {
	if s.removed == nil {
		s.removed = make(map[string]kickTombstone)
	}
	// Preserve sequence across epoch changes for the same host endpoint to
	// reject a replay even if a stale packet somehow has the current epoch.
	if s.host != h.id || s.endpoint != h.endpoint {
		s.host = h.id
		s.endpoint = h.endpoint
		s.seq = 0
		s.last = time.Time{}
	}
	s.epoch = h.epoch
	for k, v := range s.removed {
		if !now.Before(v.until) {
			delete(s.removed, k)
		}
	}
}
func (s *sessionAdmin) authorize(h storyHost, peers map[string]nativePeer, key string, r kickPacket, now time.Time) (string, nativePeer, bool) {
	s.sync(h, now)
	p, ok := peers[key]
	if !ok || p.address == nil || p.address.String() != key || h.id != p.id || r.host != p.id || h.endpoint != key || h.epoch != r.epoch || r.target == p.id || r.kind != kickRequest || now.Sub(h.seen) > nativeTTL || now.Sub(p.seen) > nativeTTL || now.Before(h.seen) || now.Before(p.seen) || s.seq != 0 && !nativeNewer(r.seq, s.seq) || !s.last.IsZero() && now.Sub(s.last) < 500*time.Millisecond {
		return "", nativePeer{}, false
	}
	// Only authorized traffic consumes the host operation budget.
	s.seq = r.seq
	s.last = now
	for target, q := range peers {
		if q.id != r.target || q.address == nil || q.address.String() != target || now.Sub(q.seen) > nativeTTL || now.Before(q.seen) {
			continue
		}
		if len(s.removed) >= kickLimit {
			if _, exists := s.removed[target]; !exists {
				return "", nativePeer{}, false
			}
		}
		notice := r
		notice.kind = kickNotice
		s.removed[target] = kickTombstone{notice, now.Add(kickCooldown), now}
		return target, q, true
	}
	return "", nativePeer{}, false
}
func (s *sessionAdmin) rejectPose(endpoint string, id uint64, now time.Time) (bool, []byte) {
	v, ok := s.removed[endpoint]
	if !ok || !now.Before(v.until) || id != v.packet.target {
		return false, nil
	}
	if now.Sub(v.lastNotice) < 500*time.Millisecond {
		return true, nil
	}
	v.lastNotice = now
	s.removed[endpoint] = v
	return true, encodeKick("LLK1DN00", v.packet)
}
