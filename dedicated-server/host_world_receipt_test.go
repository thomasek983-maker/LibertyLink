// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"testing"
	"time"
)

func ackWire(guest, inc, host uint64, epoch, committed uint32, received uint16, ids ...uint64) []byte {
	b := make([]byte, hostWorldAckSize+8*len(ids))
	copy(b, hostWorldAck)
	binary.BigEndian.PutUint64(b[8:16], guest)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], host)
	binary.BigEndian.PutUint32(b[32:36], epoch)
	binary.BigEndian.PutUint32(b[36:40], committed)
	binary.BigEndian.PutUint16(b[40:42], uint16(len(ids)))
	binary.BigEndian.PutUint16(b[42:44], received)
	for i, id := range ids {
		binary.BigEndian.PutUint64(b[hostWorldAckSize+8*i:], id)
	}
	return b
}

func receiptOf(t *testing.T, b []byte, guest uint64) (committed uint32, applied, received uint16, found bool) {
	t.Helper()
	if len(b) < hostWorldReceiptHeader || (len(b)-hostWorldReceiptHeader)%hostWorldReceiptRecord != 0 {
		t.Fatalf("malformed receipt packet %x", b)
	}
	for o := hostWorldReceiptHeader; o < len(b); o += hostWorldReceiptRecord {
		if binary.BigEndian.Uint64(b[o:o+8]) == guest {
			return binary.BigEndian.Uint32(b[o+8 : o+12]), binary.BigEndian.Uint16(b[o+12 : o+14]), binary.BigEndian.Uint16(b[o+14 : o+16]), true
		}
	}
	return
}

func TestHostWorldReceiptScope(t *testing.T) {
	now := time.Now()
	h := storyHost{id: 1, epoch: 4, endpoint: "h", seen: now}
	guest := nativePeer{id: 2, seen: now}
	peers := map[string]nativePeer{"g": guest, "h": {id: 1, seen: now}}
	s := hostWorldAuthority{owner: 1, epoch: 4, endpoint: "h", retired: map[uint64]bool{}}
	ack := func(p nativePeer, b []byte, at time.Time) bool {
		g, inc, host, epoch, committed, ids, received, ok := parseHostWorldAck(b)
		return ok && s.acknowledge(p, h, g, inc, host, epoch, committed, ids, received, 9, at)
	}
	if ack(guest, ackWire(2, 9, 1, 4, 77, 5, 10, 11), now) {
		t.Fatal("receipt accepted without a committed observation")
	}
	s.seen, s.committed, s.active = now, 77, map[uint64]WorldEntity{10: {}, 11: {}, 12: {}}
	s.rememberCommit(77, s.active)
	for _, bad := range [][]byte{
		ackWire(2, 8, 1, 4, 77, 5, 10),                      // other relay incarnation
		ackWire(2, 9, 3, 4, 77, 5, 10),                      // other host
		ackWire(2, 9, 1, 5, 77, 5, 10),                      // other epoch
		ackWire(2, 9, 1, 4, 77, 1, 10, 11),                  // more applied than received
		ackWire(3, 9, 1, 4, 77, 5, 10),                      // sender is not the named guest
		ackWire(2, 9, 1, 4, 76, 5, 10),                      // a sequence the relay never committed
		ackWire(2, 9, 1, 4, 0, 5, 10),                       // no sequence
		ackWire(2, 9, 1, 4, 77, 5, 10)[:hostWorldAckSize+4], // truncated ID list
	} {
		if ack(guest, bad, now) {
			t.Fatalf("receipt outside scope accepted: %x", bad)
		}
	}
	if ack(nativePeer{id: 1, seen: now}, ackWire(1, 9, 1, 4, 77, 5, 10), now) {
		t.Fatal("host acknowledged its own cut")
	}
	// Invented (99) and duplicate (10) IDs never count.
	if !ack(guest, ackWire(2, 9, 1, 4, 77, 5, 10, 10, 99), now) {
		t.Fatal("valid receipt refused")
	}
	if s.receiptPacket(2, 9, h, peers, now) != nil {
		t.Fatal("receipts leaked to a guest")
	}
	if c, applied, received, ok := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); !ok || c != 77 || applied != 1 || received != 5 {
		t.Fatalf("bad receipt c=%d applied=%d received=%d", c, applied, received)
	}
	// A newer commit removes 11. A late receipt for 77 is still counted
	// against 77's own set, and keeps its own sequence (not the newer one).
	s.committed, s.active = 78, map[uint64]WorldEntity{10: {}, 12: {}}
	s.rememberCommit(78, s.active)
	if !ack(guest, ackWire(2, 9, 1, 4, 77, 5, 10, 11), now) {
		t.Fatal("receipt for a recent commit refused")
	}
	if c, applied, _, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); c != 77 || applied != 2 {
		t.Fatalf("stale receipt attributed to commit %d with %d", c, applied)
	}
	if !ack(guest, ackWire(2, 9, 1, 4, 78, 5, 10, 11), now) {
		t.Fatal("receipt for current commit refused")
	}
	if c, applied, _, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); c != 78 || applied != 1 {
		t.Fatalf("current receipt c=%d applied=%d", c, applied)
	}
	// Reordered older receipt cannot replace the newer one.
	if ack(guest, ackWire(2, 9, 1, 4, 77, 5, 10, 11), now) {
		t.Fatal("older receipt replaced a newer one")
	}
	// Commits older than the history window are refused.
	for seq := uint32(79); seq < 79+hostWorldCommitHistory; seq++ {
		s.committed = seq
		s.rememberCommit(seq, s.active)
	}
	if len(s.history) > hostWorldCommitHistory {
		t.Fatalf("history unbounded: %d", len(s.history))
	}
	if ack(nativePeer{id: 5, seen: now}, ackWire(5, 9, 1, 4, 78, 5, 10), now) {
		t.Fatal("expired commit accepted")
	}
	if b := s.receiptPacket(1, 9, h, peers, now.Add(2*time.Second)); len(b) != hostWorldReceiptHeader {
		t.Fatal("stale receipt reported")
	}
	world := map[uint64]WorldEntity{}
	s.receipts = map[uint64]hostWorldReceipt{2: {guest: 2, seen: now}}
	if s.sync(world, storyHost{id: 1, epoch: 5, endpoint: "h"}, now); len(s.receipts) != 0 || len(s.history) != 0 {
		t.Fatal("receipt or commit history survived an epoch change")
	}
}
