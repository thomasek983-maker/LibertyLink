// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"sort"
	"time"
)

// LLW2 guest receipts. A guest names one LLW1 snapshot it received completely
// (all chunks), together with that snapshot's binding (commit, member count),
// and the network IDs of the replicas it verified at exactly that snapshot's
// records in its latest tick. The relay credits only IDs that were in that
// guest's own snapshot of that round, reports applied/eligible to the host
// only, and refuses replays, reorders and unknown or expired snapshots. A
// receipt is an observation, never permission to suppress or delete anything.
const (
	hostWorldAck           = "LLW2AK00"
	hostWorldAckSize       = 52
	hostWorldReceipts      = "LLW2RC00"
	hostWorldReceiptHeader = 28
	hostWorldReceiptRecord = 18
	hostWorldReceiptMax    = 8
	hostWorldReceiptTTL    = 1500 * time.Millisecond
)

type hostWorldReceipt struct {
	guest             uint64
	seq, snapshot     uint32
	committed         uint32
	applied, eligible uint16
	seen              time.Time
}

type hostWorldAckMark struct{ seq, snapshot uint32 }

type hostWorldAckWire struct {
	guest, inc, host                uint64
	epoch, seq, snapshot, committed uint32
	ids                             []uint64
	received                        uint16
}

func parseHostWorldAck(b []byte) (v hostWorldAckWire, ok bool) {
	if len(b) < hostWorldAckSize || (len(b)-hostWorldAckSize)%8 != 0 || (len(b)-hostWorldAckSize)/8 > hostWorldMax || string(b[:8]) != hostWorldAck {
		return
	}
	v.guest = binary.BigEndian.Uint64(b[8:16])
	v.inc = binary.BigEndian.Uint64(b[16:24])
	v.host = binary.BigEndian.Uint64(b[24:32])
	v.epoch = binary.BigEndian.Uint32(b[32:36])
	v.seq = binary.BigEndian.Uint32(b[36:40])
	v.snapshot = binary.BigEndian.Uint32(b[40:44])
	v.committed = binary.BigEndian.Uint32(b[44:48])
	n := binary.BigEndian.Uint16(b[48:50])
	v.received = binary.BigEndian.Uint16(b[50:52])
	for o := hostWorldAckSize; o < len(b); o += 8 {
		v.ids = append(v.ids, binary.BigEndian.Uint64(b[o:o+8]))
	}
	ok = v.guest != 0 && v.inc != 0 && v.host != 0 && v.epoch != 0 && v.seq != 0 && v.snapshot != 0 && v.committed != 0 && v.guest != v.host && int(n) == len(v.ids) && n <= v.received && v.received <= hostWorldMax
	return
}

func (s *hostWorldAuthority) acknowledge(p nativePeer, h storyHost, v hostWorldAckWire, relayInc uint64, now time.Time) bool {
	if p.id != v.guest || p.id == h.id || v.inc != relayInc || v.host != h.id || v.epoch != h.epoch || h.active || s.owner != h.id || s.epoch != h.epoch ||
		s.seen.IsZero() || now.Before(s.seen) || now.Sub(s.seen) > hostWorldLease || now.Before(p.seen) || now.Sub(p.seen) > nativeTTL {
		return false
	}
	binding, known := s.bindings[v.guest][v.snapshot]
	// The snapshot must have been sent to this guest, carrying exactly the
	// named commit and the member count the guest reports having received.
	if !known || binding.commit != v.committed || int(v.received) != len(binding.ids) {
		return false
	}
	if s.receipts == nil {
		s.receipts = map[uint64]hostWorldReceipt{}
	}
	_, had := s.receipts[v.guest]
	if !had && len(s.receipts) >= hostWorldReceiptMax {
		return false
	}
	// Outlives the receipt's display TTL: kept while the guest is registered.
	if mark, seen := s.ackMarks[v.guest]; seen && (int32(v.seq-mark.seq) <= 0 || int32(v.snapshot-mark.snapshot) < 0) {
		return false // duplicate, replay or reorder
	}
	if s.ackMarks == nil {
		s.ackMarks = map[uint64]hostWorldAckMark{}
	}
	s.ackMarks[v.guest] = hostWorldAckMark{v.seq, v.snapshot}
	applied := uint16(0)
	seen := map[uint64]bool{}
	for _, id := range v.ids {
		if binding.ids[id] && !seen[id] {
			seen[id] = true
			applied++
		}
	}
	s.receipts[v.guest] = hostWorldReceipt{v.guest, v.seq, v.snapshot, v.committed, applied, uint16(len(binding.ids)), now}
	return true
}

func (s *hostWorldAuthority) receiptPacket(recipient, inc uint64, h storyHost, peers map[string]nativePeer, now time.Time) []byte {
	if recipient == 0 || recipient != h.id || h.active || s.owner != h.id || s.epoch != h.epoch {
		return nil
	}
	list := make([]hostWorldReceipt, 0, len(s.receipts))
	for id, r := range s.receipts {
		if now.Before(r.seen) || now.Sub(r.seen) > hostWorldReceiptTTL || !registeredWorldPlayer(peers, id, now) {
			delete(s.receipts, id)
			continue
		}
		list = append(list, r)
	}
	sort.Slice(list, func(i, j int) bool { return list[i].guest < list[j].guest })
	b := make([]byte, hostWorldReceiptHeader+len(list)*hostWorldReceiptRecord)
	copy(b, hostWorldReceipts)
	binary.BigEndian.PutUint64(b[8:16], recipient)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint32(b[24:28], h.epoch)
	for i, r := range list {
		o := hostWorldReceiptHeader + i*hostWorldReceiptRecord
		binary.BigEndian.PutUint64(b[o:o+8], r.guest)
		binary.BigEndian.PutUint32(b[o+8:o+12], r.committed)
		binary.BigEndian.PutUint16(b[o+12:o+14], r.applied)
		binary.BigEndian.PutUint16(b[o+14:o+16], r.eligible)
		age := now.Sub(r.seen) / time.Millisecond
		binary.BigEndian.PutUint16(b[o+16:o+18], uint16(age))
	}
	return b
}
