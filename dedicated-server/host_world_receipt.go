// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"sort"
	"time"
)

// LLW2 guest receipts: the network IDs of the replicas a guest actually holds
// and how many records it received. Only IDs in the relay's current committed
// cut count (an ID names one entity generation of one epoch). Reported to the
// host only. A receipt is an observation, never permission to
// suppress or delete anything.
const (
	hostWorldAck           = "LLW2AK00"
	hostWorldAckSize       = 44
	hostWorldReceipts      = "LLW2RC00"
	hostWorldReceiptHeader = 28
	hostWorldReceiptRecord = 18
	hostWorldReceiptMax    = 8
	hostWorldReceiptTTL    = 1500 * time.Millisecond
	hostWorldCommitHistory = 8
)

type hostWorldReceipt struct {
	guest             uint64
	committed         uint32
	applied, received uint16
	seen              time.Time
}

func parseHostWorldAck(b []byte) (guest, inc, host uint64, epoch, committed uint32, ids []uint64, received uint16, ok bool) {
	if len(b) < hostWorldAckSize || (len(b)-hostWorldAckSize)%8 != 0 || (len(b)-hostWorldAckSize)/8 > hostWorldMax || string(b[:8]) != hostWorldAck {
		return
	}
	guest = binary.BigEndian.Uint64(b[8:16])
	inc = binary.BigEndian.Uint64(b[16:24])
	host = binary.BigEndian.Uint64(b[24:32])
	epoch = binary.BigEndian.Uint32(b[32:36])
	committed = binary.BigEndian.Uint32(b[36:40])
	applied := binary.BigEndian.Uint16(b[40:42])
	received = binary.BigEndian.Uint16(b[42:44])
	for o := hostWorldAckSize; o < len(b); o += 8 {
		ids = append(ids, binary.BigEndian.Uint64(b[o:o+8]))
	}
	ok = guest != 0 && inc != 0 && host != 0 && epoch != 0 && committed != 0 && guest != host && int(applied) == len(ids) && applied <= received && received <= hostWorldMax
	return
}

// Accept only for the current host epoch, from a registered fresh guest, while
// a committed observation exists. The committed sequence is the relay's own.
// The guest names the committed sequence it applied. Its IDs are counted
// against that commit's own record set (kept for the last few commits), never
// against a newer one; an unknown or expired sequence is refused.
func (s *hostWorldAuthority) acknowledge(p nativePeer, h storyHost, guest, inc, host uint64, epoch, committed uint32, ids []uint64, received uint16, relayInc uint64, now time.Time) bool {
	if p.id != guest || p.id == h.id || inc != relayInc || host != h.id || epoch != h.epoch || h.active || s.owner != h.id || s.epoch != h.epoch ||
		s.seen.IsZero() || now.Before(s.seen) || now.Sub(s.seen) > hostWorldLease || now.Before(p.seen) || now.Sub(p.seen) > nativeTTL {
		return false
	}
	if s.receipts == nil {
		s.receipts = map[uint64]hostWorldReceipt{}
	}
	if _, known := s.receipts[guest]; !known && len(s.receipts) >= hostWorldReceiptMax {
		return false
	}
	set, known := s.history[committed]
	if !known {
		return false
	}
	if old, ok := s.receipts[guest]; ok && int32(committed-old.committed) < 0 {
		return false // an older receipt never replaces a newer one
	}
	applied := uint16(0)
	seen := map[uint64]bool{}
	for _, id := range ids {
		if set[id] && !seen[id] {
			seen[id] = true
			applied++
		}
	}
	s.receipts[guest] = hostWorldReceipt{guest, committed, applied, received, now}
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
		binary.BigEndian.PutUint16(b[o+14:o+16], r.received)
		age := now.Sub(r.seen) / time.Millisecond
		binary.BigEndian.PutUint16(b[o+16:o+18], uint16(age))
	}
	return b
}

// Called with each newly committed cut.
func (s *hostWorldAuthority) rememberCommit(seq uint32, ids map[uint64]WorldEntity) {
	if s.history == nil {
		s.history = map[uint32]map[uint64]bool{}
	}
	set := make(map[uint64]bool, len(ids))
	for id := range ids {
		set[id] = true
	}
	s.history[seq] = set
	for old := range s.history {
		if int32(seq-old) >= hostWorldCommitHistory {
			delete(s.history, old)
		}
	}
}
