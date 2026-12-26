// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"math"
	"sort"
	"time"
)

// LLW2 guest receipts. A guest names the committed cut it applied and the
// network IDs of the replicas it verified in its latest tick. The relay counts
// only IDs of that exact commit that were inside the guest's own interest
// (what the relay actually sends it), against the positions of that commit,
// and reports applied/eligible to the host only. Receipts are sequenced per
// guest; duplicates, replays and reorders are refused. A receipt is an
// observation, never permission to suppress or delete anything.
const (
	hostWorldAck           = "LLW2AK00"
	hostWorldAckSize       = 48
	hostWorldReceipts      = "LLW2RC00"
	hostWorldReceiptHeader = 28
	hostWorldReceiptRecord = 18
	hostWorldReceiptMax    = 8
	hostWorldReceiptTTL    = 1500 * time.Millisecond
	hostWorldCommitHistory = 8
)

type hostWorldReceipt struct {
	guest             uint64
	seq, committed    uint32
	applied, eligible uint16
	seen              time.Time
}

type hostWorldAckWire struct {
	guest, inc, host      uint64
	epoch, seq, committed uint32
	ids                   []uint64
	received              uint16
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
	v.committed = binary.BigEndian.Uint32(b[40:44])
	n := binary.BigEndian.Uint16(b[44:46])
	v.received = binary.BigEndian.Uint16(b[46:48])
	for o := hostWorldAckSize; o < len(b); o += 8 {
		v.ids = append(v.ids, binary.BigEndian.Uint64(b[o:o+8]))
	}
	ok = v.guest != 0 && v.inc != 0 && v.host != 0 && v.epoch != 0 && v.seq != 0 && v.committed != 0 && v.guest != v.host && int(n) == len(v.ids) && n <= v.received && v.received <= hostWorldMax
	return
}

func peerPosition(p nativePeer) (x, y, z float64, ok bool) {
	x = float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[20:24])))
	y = float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[24:28])))
	z = float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[28:32])))
	return x, y, z, !math.IsNaN(x) && !math.IsNaN(y) && !math.IsNaN(z)
}

// Accept only for the current host epoch and incarnation, from the named,
// registered, fresh non-host guest, while a committed observation exists, for
// a commit still in history, with a receipt sequence newer than the last.
func (s *hostWorldAuthority) acknowledge(p nativePeer, h storyHost, v hostWorldAckWire, relayInc uint64, now time.Time) bool {
	if p.id != v.guest || p.id == h.id || v.inc != relayInc || v.host != h.id || v.epoch != h.epoch || h.active || s.owner != h.id || s.epoch != h.epoch ||
		s.seen.IsZero() || now.Before(s.seen) || now.Sub(s.seen) > hostWorldLease || now.Before(p.seen) || now.Sub(p.seen) > nativeTTL {
		return false
	}
	set, known := s.history[v.committed]
	if !known {
		return false
	}
	if s.receipts == nil {
		s.receipts = map[uint64]hostWorldReceipt{}
	}
	old, had := s.receipts[v.guest]
	if !had && len(s.receipts) >= hostWorldReceiptMax {
		return false
	}
	if had && (int32(v.seq-old.seq) <= 0 || int32(v.committed-old.committed) < 0) {
		return false // duplicate, replay or reorder
	}
	gx, gy, gz, ok := peerPosition(p)
	if !ok {
		return false
	}
	inside := func(e WorldEntity) bool {
		dx, dy, dz := float64(e.X)-gx, float64(e.Y)-gy, float64(e.Z)-gz
		return dx*dx+dy*dy+dz*dz <= worldInterestRadius*worldInterestRadius
	}
	eligible := uint16(0)
	for _, e := range set {
		if inside(e) {
			eligible++
		}
	}
	applied := uint16(0)
	seen := map[uint64]bool{}
	for _, id := range v.ids {
		if e, member := set[id]; member && inside(e) && !seen[id] {
			seen[id] = true
			applied++
		}
	}
	s.receipts[v.guest] = hostWorldReceipt{v.guest, v.seq, v.committed, applied, eligible, now}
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

// Called with each newly committed cut: its records and positions.
func (s *hostWorldAuthority) rememberCommit(seq uint32, records map[uint64]WorldEntity) {
	if s.history == nil {
		s.history = map[uint32]map[uint64]WorldEntity{}
	}
	set := make(map[uint64]WorldEntity, len(records))
	for id, e := range records {
		set[id] = e
	}
	s.history[seq] = set
	for old := range s.history {
		if int32(seq-old) >= hostWorldCommitHistory {
			delete(s.history, old)
		}
	}
}
