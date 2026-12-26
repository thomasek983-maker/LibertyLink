// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"sort"
	"time"
)

// LLW2 snapshot binding (LLW2SN00): sent to each guest right after the LLW1
// snapshot chunks of one send round. It names that round's snapshot sequence,
// the committed host cut it carries and how many host-cut records the guest's
// own snapshot contains. The relay keeps the exact membership per recipient
// for the last few rounds, so a receipt can only be credited for a snapshot
// that was really sent to that guest, with exactly those records. The binding
// lists the member IDs (48 + 8n bytes, n <= 112), so the guest can check that
// its complete snapshot holds all of them. Old clients ignore the datagram.
const (
	hostWorldBinding     = "LLW2SN00"
	hostWorldBindingSize = 48
	hostWorldBindingKeep = 8
)

type hostWorldSnapshotBinding struct {
	commit uint32
	ids    map[uint64]bool
}

func marshalHostWorldBinding(recipient, inc, host uint64, epoch, snapshot, commit uint32, ids []uint64) []byte {
	b := make([]byte, hostWorldBindingSize+8*len(ids))
	copy(b, hostWorldBinding)
	binary.BigEndian.PutUint64(b[8:16], recipient)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], host)
	binary.BigEndian.PutUint32(b[32:36], epoch)
	binary.BigEndian.PutUint32(b[36:40], snapshot)
	binary.BigEndian.PutUint32(b[40:44], commit)
	binary.BigEndian.PutUint16(b[44:46], uint16(len(ids)))
	for i, id := range ids {
		binary.BigEndian.PutUint64(b[hostWorldBindingSize+8*i:], id)
	}
	return b
}

// Record, for one send round, which committed host-cut records each guest's
// snapshot carried. Returns the bindings to send (recipient address -> packet).
func (s *hostWorldAuthority) bindSnapshots(peers map[string]nativePeer, world map[uint64]WorldEntity, h storyHost, snapshot uint32, inc uint64, now time.Time) map[string][]byte {
	out := map[string][]byte{}
	// A valid empty cut is bound too (zero members): the guest must learn that
	// everything was withdrawn, and older memberships must keep ageing out.
	live := !h.active && h.id != 0 && s.owner == h.id && s.epoch == h.epoch && !s.seen.IsZero() && !now.Before(s.seen) && now.Sub(s.seen) <= hostWorldLease
	if s.bindings == nil {
		s.bindings = map[uint64]map[uint32]hostWorldSnapshotBinding{}
	}
	present := map[uint64]bool{}
	for key, p := range peers {
		present[p.id] = true
		if !live || p.id == h.id || p.address == nil {
			continue
		}
		ids := map[uint64]bool{}
		for _, e := range worldSnapshotForPeer(world, p, p.id) {
			if _, member := s.active[e.ID]; member && e.Owner == h.id && e.Op != worldDespawn {
				ids[e.ID] = true
			}
		}
		list := make([]uint64, 0, len(ids))
		for id := range ids {
			list = append(list, id)
		}
		sort.Slice(list, func(i, j int) bool { return list[i] < list[j] })
		if len(list) > hostWorldMax {
			continue
		}
		ring := s.bindings[p.id]
		if ring == nil {
			ring = map[uint32]hostWorldSnapshotBinding{}
			s.bindings[p.id] = ring
		}
		ring[snapshot] = hostWorldSnapshotBinding{s.committed, ids}
		out[key] = marshalHostWorldBinding(p.id, inc, h.id, h.epoch, snapshot, s.committed, list)
	}
	// Age every ring each round, also for peers that got no binding this time.
	for id, ring := range s.bindings {
		if !present[id] {
			delete(s.bindings, id)
			continue
		}
		for old := range ring {
			if int32(snapshot-old) >= hostWorldBindingKeep {
				delete(ring, old)
			}
		}
	}
	for id := range s.ackMarks {
		if !present[id] {
			delete(s.ackMarks, id)
		}
	}
	return out
}

func sendHostWorldBindings(c *net.UDPConn, peers map[string]nativePeer, packets map[string][]byte) {
	for key, b := range packets {
		if p, ok := peers[key]; ok && p.address != nil {
			_, _ = c.WriteToUDP(b, p.address)
		}
	}
}
