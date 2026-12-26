// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"math"
	"testing"
	"time"
)

func ackWire(guest, inc, host uint64, epoch, seq, committed uint32, received uint16, ids ...uint64) []byte {
	b := make([]byte, hostWorldAckSize+8*len(ids))
	copy(b, hostWorldAck)
	binary.BigEndian.PutUint64(b[8:16], guest)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], host)
	binary.BigEndian.PutUint32(b[32:36], epoch)
	binary.BigEndian.PutUint32(b[36:40], seq)
	binary.BigEndian.PutUint32(b[40:44], committed)
	binary.BigEndian.PutUint16(b[44:46], uint16(len(ids)))
	binary.BigEndian.PutUint16(b[46:48], received)
	for i, id := range ids {
		binary.BigEndian.PutUint64(b[hostWorldAckSize+8*i:], id)
	}
	return b
}

func receiptOf(t *testing.T, b []byte, guest uint64) (committed uint32, applied, eligible uint16, found bool) {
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

func peerAt(id uint64, x, y, z float32, now time.Time) nativePeer {
	p := nativePeer{id: id, seen: now}
	for i, v := range []float32{x, y, z} {
		binary.BigEndian.PutUint32(p.data[20+4*i:24+4*i], math.Float32bits(v))
	}
	return p
}

func TestHostWorldReceiptScope(t *testing.T) {
	now := time.Now()
	h := storyHost{id: 1, epoch: 4, endpoint: "h", seen: now}
	guest := peerAt(2, 0, 0, 0, now)
	peers := map[string]nativePeer{"g": guest, "h": {id: 1, seen: now}}
	s := hostWorldAuthority{owner: 1, epoch: 4, endpoint: "h"}
	ack := func(p nativePeer, b []byte) bool {
		v, ok := parseHostWorldAck(b)
		return ok && s.acknowledge(p, h, v, 9, now)
	}
	cut := map[uint64]WorldEntity{10: {X: 10}, 11: {X: 20}, 12: {X: 30}, 13: {X: 400}} // 13 is outside the guest's interest
	if ack(guest, ackWire(2, 9, 1, 4, 1, 77, 5, 10, 11)) {
		t.Fatal("receipt accepted without a committed observation")
	}
	s.seen, s.committed, s.active = now, 77, cut
	s.rememberCommit(77, cut)
	for _, bad := range [][]byte{
		ackWire(2, 8, 1, 4, 1, 77, 5, 10),     // other relay incarnation
		ackWire(2, 9, 3, 4, 1, 77, 5, 10),     // other host
		ackWire(2, 9, 1, 5, 1, 77, 5, 10),     // other epoch
		ackWire(2, 9, 1, 4, 1, 77, 1, 10, 11), // more applied than received
		ackWire(3, 9, 1, 4, 1, 77, 5, 10),     // sender is not the named guest
		ackWire(2, 9, 1, 4, 1, 76, 5, 10),     // a sequence the relay never committed
		ackWire(2, 9, 1, 4, 1, 0, 5, 10),      // no commit
		ackWire(2, 9, 1, 4, 0, 77, 5, 10),     // no receipt sequence
		ackWire(2, 9, 1, 4, 1, 77, 5, 10)[:hostWorldAckSize+4],
	} {
		if ack(guest, bad) {
			t.Fatalf("receipt outside scope accepted: %x", bad)
		}
	}
	if ack(peerAt(1, 0, 0, 0, now), ackWire(1, 9, 1, 4, 1, 77, 5, 10)) {
		t.Fatal("host acknowledged its own cut")
	}
	// Only IDs of that commit and inside the guest's interest count; the
	// host is told how many of that commit the guest was eligible for.
	if !ack(guest, ackWire(2, 9, 1, 4, 1, 77, 5, 10, 10, 13, 99)) {
		t.Fatal("valid receipt refused")
	}
	if s.receiptPacket(2, 9, h, peers, now) != nil {
		t.Fatal("receipts leaked to a guest")
	}
	if c, applied, eligible, ok := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); !ok || c != 77 || applied != 1 || eligible != 3 {
		t.Fatalf("bad receipt c=%d applied=%d eligible=%d", c, applied, eligible)
	}
	// Domi #8103285126: a fresh zero report, then a byte-identical replay of
	// the older full report. The replay must not overwrite the newer one.
	full := ackWire(2, 9, 1, 4, 2, 77, 5, 10, 11, 12)
	if !ack(guest, full) || !ack(guest, ackWire(2, 9, 1, 4, 3, 77, 5)) {
		t.Fatal("sequenced receipts refused")
	}
	if ack(guest, full) {
		t.Fatal("replayed receipt accepted")
	}
	if _, applied, _, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); applied != 0 {
		t.Fatalf("replay credited %d", applied)
	}
	// A newer commit removes 11. A late receipt for 77 keeps 77 and its own
	// positions; it is never restamped as the newer commit.
	cut2 := map[uint64]WorldEntity{10: {X: 10}, 12: {X: 30}}
	s.committed, s.active = 78, cut2
	s.rememberCommit(78, cut2)
	if !ack(guest, ackWire(2, 9, 1, 4, 4, 77, 5, 10, 11)) {
		t.Fatal("receipt for a recent commit refused")
	}
	if c, applied, _, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); c != 77 || applied != 2 {
		t.Fatalf("receipt attributed to commit %d with %d", c, applied)
	}
	if !ack(guest, ackWire(2, 9, 1, 4, 5, 78, 5, 10, 11)) {
		t.Fatal("current receipt refused")
	}
	if c, applied, eligible, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); c != 78 || applied != 1 || eligible != 2 {
		t.Fatalf("current receipt c=%d applied=%d eligible=%d", c, applied, eligible)
	}
	// A newer sequence naming an older commit than the last accepted is refused.
	if ack(guest, ackWire(2, 9, 1, 4, 6, 77, 5, 10)) {
		t.Fatal("older commit replaced a newer one")
	}
	// The guest moves away: same IDs, no longer in its interest, no credit.
	far := peerAt(2, 2000, 0, 0, now)
	if !ack(far, ackWire(2, 9, 1, 4, 7, 78, 5, 10, 12)) {
		t.Fatal("receipt from moved guest refused")
	}
	if _, applied, eligible, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); applied != 0 || eligible != 0 {
		t.Fatal("credit outside the guest's interest")
	}
	// Commits older than the history window are refused.
	for seq := uint32(79); seq < 79+hostWorldCommitHistory; seq++ {
		s.committed = seq
		s.rememberCommit(seq, cut2)
	}
	if len(s.history) > hostWorldCommitHistory {
		t.Fatalf("history unbounded: %d", len(s.history))
	}
	if ack(peerAt(5, 0, 0, 0, now), ackWire(5, 9, 1, 4, 1, 78, 5, 10)) {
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
