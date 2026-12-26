// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"testing"
	"time"
)

func ackWire(guest, inc, host uint64, epoch uint32, received uint16, ids ...uint64) []byte {
	applied := uint16(len(ids))
	b := make([]byte, hostWorldAckSize+8*len(ids))
	copy(b, hostWorldAck)
	binary.BigEndian.PutUint64(b[8:16], guest)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], host)
	binary.BigEndian.PutUint32(b[32:36], epoch)
	binary.BigEndian.PutUint16(b[36:38], applied)
	binary.BigEndian.PutUint16(b[38:40], received)
	for i, id := range ids {
		binary.BigEndian.PutUint64(b[hostWorldAckSize+8*i:], id)
	}
	return b
}

func TestHostWorldReceiptScope(t *testing.T) {
	now := time.Now()
	h := storyHost{id: 1, epoch: 4, endpoint: "h", seen: now}
	guest := nativePeer{id: 2, seen: now}
	peers := map[string]nativePeer{"g": guest, "h": {id: 1, seen: now}}
	s := hostWorldAuthority{owner: 1, epoch: 4, endpoint: "h", retired: map[uint64]bool{}}
	ack := func(p nativePeer, b []byte, at time.Time) bool {
		g, inc, host, epoch, ids, received, ok := parseHostWorldAck(b)
		return ok && s.acknowledge(p, h, g, inc, host, epoch, ids, received, 9, at)
	}
	if ack(guest, ackWire(2, 9, 1, 4, 5, 10, 11), now) {
		t.Fatal("receipt accepted without a committed observation")
	}
	s.seen, s.committed = now, 77
	s.active = map[uint64]WorldEntity{10: {}, 11: {}, 12: {}}
	for _, bad := range [][]byte{ackWire(2, 8, 1, 4, 5, 10), ackWire(2, 9, 3, 4, 5, 10), ackWire(2, 9, 1, 5, 5, 10), ackWire(2, 9, 1, 4, 1, 10, 11), ackWire(3, 9, 1, 4, 5, 10)} {
		if ack(guest, bad, now) {
			t.Fatal("receipt outside scope accepted")
		}
	}
	if ack(nativePeer{id: 1, seen: now}, ackWire(1, 9, 1, 4, 5, 10), now) {
		t.Fatal("host acknowledged its own cut")
	}
	if !ack(guest, ackWire(2, 9, 1, 4, 5, 10, 11, 99), now) {
		t.Fatal("valid receipt refused")
	}
	if s.receiptPacket(2, 9, h, peers, now) != nil {
		t.Fatal("receipts leaked to a guest")
	}
	b := s.receiptPacket(1, 9, h, peers, now)
	if len(b) != hostWorldReceiptHeader+hostWorldReceiptRecord || binary.BigEndian.Uint64(b[28:36]) != 2 || binary.BigEndian.Uint32(b[36:40]) != 77 ||
		binary.BigEndian.Uint16(b[40:42]) != 2 || binary.BigEndian.Uint16(b[42:44]) != 5 {
		t.Fatalf("bad receipt packet %x", b)
	}
	if b := s.receiptPacket(1, 9, h, peers, now.Add(2*time.Second)); len(b) != hostWorldReceiptHeader {
		t.Fatal("stale receipt reported")
	}
	world := map[uint64]WorldEntity{}
	s.receipts = map[uint64]hostWorldReceipt{2: {guest: 2, seen: now}}
	if s.sync(world, storyHost{id: 1, epoch: 5, endpoint: "h"}, now); len(s.receipts) != 0 {
		t.Fatal("receipt survived an epoch change")
	}
}
