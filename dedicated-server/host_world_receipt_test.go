// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"math"
	"net"
	"testing"
	"time"
)

func ackWire(guest, inc, host uint64, epoch, seq, snapshot, committed uint32, received uint16, ids ...uint64) []byte {
	b := make([]byte, hostWorldAckSize+8*len(ids))
	copy(b, hostWorldAck)
	binary.BigEndian.PutUint64(b[8:16], guest)
	binary.BigEndian.PutUint64(b[16:24], inc)
	binary.BigEndian.PutUint64(b[24:32], host)
	binary.BigEndian.PutUint32(b[32:36], epoch)
	binary.BigEndian.PutUint32(b[36:40], seq)
	binary.BigEndian.PutUint32(b[40:44], snapshot)
	binary.BigEndian.PutUint32(b[44:48], committed)
	binary.BigEndian.PutUint16(b[48:50], uint16(len(ids)))
	binary.BigEndian.PutUint16(b[50:52], received)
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

func peerAt(id uint64, port int, x, y, z float32, now time.Time) nativePeer {
	p := nativePeer{id: id, seen: now, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: port}}
	for i, v := range []float32{x, y, z} {
		binary.BigEndian.PutUint32(p.data[20+4*i:24+4*i], math.Float32bits(v))
	}
	return p
}

func TestHostWorldReceiptBoundToRecipientSnapshot(t *testing.T) {
	now := time.Now()
	h := storyHost{id: 1, epoch: 4, endpoint: "h", seen: now}
	guest := peerAt(2, 2, 0, 0, 0, now)
	peers := map[string]nativePeer{"g": guest, "h": peerAt(1, 1, 0, 0, 0, now)}
	s := hostWorldAuthority{owner: 1, epoch: 4, endpoint: "h"}
	ack := func(p nativePeer, b []byte) bool {
		v, ok := parseHostWorldAck(b)
		return ok && s.acknowledge(p, h, v, 9, now)
	}
	ped := func(id uint64, x float32) WorldEntity {
		return WorldEntity{ID: id, Owner: 1, Kind: worldPed, Op: worldSpawn, Flags: worldHostVisualPed, Model: 1, X: x, Seen: now}
	}
	world := map[uint64]WorldEntity{10: ped(10, 10), 11: ped(11, 20), 12: ped(12, 30), 13: ped(13, 400)} // 13 outside the guest's interest
	s.seen, s.committed = now, 77
	s.active = map[uint64]WorldEntity{10: world[10], 11: world[11], 12: world[12], 13: world[13]}
	if b := s.bindSnapshots(peers, world, h, 500, 9, now); len(b) != 1 || len(b["g"]) != hostWorldBindingSize+3*8 || binary.BigEndian.Uint16(b["g"][44:46]) != 3 {
		t.Fatalf("binding wrong: %v", b)
	}
	for _, bad := range [][]byte{
		ackWire(2, 8, 1, 4, 1, 500, 77, 3, 10),     // other relay incarnation
		ackWire(2, 9, 3, 4, 1, 500, 77, 3, 10),     // other host
		ackWire(2, 9, 1, 5, 1, 500, 77, 3, 10),     // other epoch
		ackWire(2, 9, 1, 4, 1, 501, 77, 3, 10),     // a snapshot never sent to this guest
		ackWire(2, 9, 1, 4, 1, 500, 78, 3, 10),     // the snapshot carried another commit
		ackWire(2, 9, 1, 4, 1, 500, 77, 2, 10),     // incomplete membership received
		ackWire(3, 9, 1, 4, 1, 500, 77, 3, 10),     // sender is not the named guest
		ackWire(2, 9, 1, 4, 0, 500, 77, 3, 10),     // no receipt sequence
		ackWire(2, 9, 1, 4, 1, 500, 77, 1, 10, 11), // more applied than received
	} {
		if ack(guest, bad) {
			t.Fatalf("receipt outside scope accepted: %x", bad)
		}
	}
	// 13 was never in this guest's snapshot; duplicates and invented IDs never count.
	if !ack(guest, ackWire(2, 9, 1, 4, 1, 500, 77, 3, 10, 10, 13)) {
		t.Fatal("valid receipt refused")
	}
	if s.receiptPacket(2, 9, h, peers, now) != nil {
		t.Fatal("receipts leaked to a guest")
	}
	if c, applied, eligible, ok := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); !ok || c != 77 || applied != 1 || eligible != 3 {
		t.Fatalf("bad receipt c=%d applied=%d eligible=%d", c, applied, eligible)
	}
	// Domi #8103743909: the host commits 78 (entity 10 moved), but this
	// guest's snapshot 501 is lost. It can only acknowledge 500, which stays
	// labelled as commit 77, never 78.
	world[10] = ped(10, 150)
	s.committed = 78
	s.active[10] = world[10]
	s.bindSnapshots(peers, world, h, 501, 9, now)
	if ack(guest, ackWire(2, 9, 1, 4, 2, 500, 78, 3, 10, 11, 12)) {
		t.Fatal("old snapshot credited as the newer commit")
	}
	if !ack(guest, ackWire(2, 9, 1, 4, 3, 500, 77, 3, 10, 11, 12)) {
		t.Fatal("receipt for the received snapshot refused")
	}
	if c, applied, _, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); c != 77 || applied != 3 {
		t.Fatalf("receipt c=%d applied=%d", c, applied)
	}
	// Replays and reorders are refused.
	full := ackWire(2, 9, 1, 4, 4, 501, 78, 3, 10, 11, 12)
	if !ack(guest, full) || !ack(guest, ackWire(2, 9, 1, 4, 5, 501, 78, 3)) {
		t.Fatal("sequenced receipts refused")
	}
	if ack(guest, full) || ack(guest, ackWire(2, 9, 1, 4, 6, 500, 77, 3, 10)) {
		t.Fatal("replay or older snapshot accepted")
	}
	if c, applied, _, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, now), 2); c != 78 || applied != 0 {
		t.Fatalf("replay credited: c=%d applied=%d", c, applied)
	}
	// The replay watermark outlives the receipt's display TTL.
	later := now.Add(hostWorldReceiptTTL + time.Millisecond)
	s.seen = later
	guest.seen = later
	peers["g"] = guest
	if b := s.receiptPacket(1, 9, h, peers, later); len(b) != hostWorldReceiptHeader || len(s.receipts) != 0 {
		t.Fatal("receipt did not expire")
	}
	if v, _ := parseHostWorldAck(full); s.acknowledge(guest, h, v, 9, later) {
		t.Fatal("old receipt replayed after TTL purge")
	}
	// Moving after delivery changes nothing: membership is what was sent.
	moved := peerAt(2, 2, 400, 0, 0, later)
	if v, _ := parseHostWorldAck(ackWire(2, 9, 1, 4, 9, 501, 78, 3, 10, 13)); !s.acknowledge(moved, h, v, 9, later) {
		t.Fatal("fresh receipt refused")
	}
	if _, applied, eligible, _ := receiptOf(t, s.receiptPacket(1, 9, h, peers, later), 2); applied != 1 || eligible != 3 {
		t.Fatalf("membership recalculated: %d/%d", applied, eligible)
	}
	guest.seen, s.seen = now, now
	peers["g"] = guest
	s.receipts = nil
	// Bindings expire after the kept rounds; departed peers are forgotten.
	for seq := uint32(502); seq < 502+hostWorldBindingKeep; seq++ {
		s.bindSnapshots(peers, world, h, seq, 9, now)
	}
	if _, kept := s.bindings[2][501]; kept || len(s.bindings[2]) > hostWorldBindingKeep {
		t.Fatal("bindings unbounded")
	}
	delete(peers, "g")
	s.bindSnapshots(peers, world, h, 600, 9, now)
	if _, kept := s.bindings[2]; kept {
		t.Fatal("binding of a departed peer kept")
	}
	if b := s.receiptPacket(1, 9, h, peers, now.Add(2*time.Second)); len(b) != hostWorldReceiptHeader {
		t.Fatal("stale receipt reported")
	}
	s.receipts = map[uint64]hostWorldReceipt{2: {guest: 2, seen: now}}
	if s.sync(world, storyHost{id: 1, epoch: 5, endpoint: "h"}, now); len(s.receipts) != 0 || len(s.bindings) != 0 {
		t.Fatal("receipt or binding survived an epoch change")
	}
}

// Domi #8104620606: a valid empty cut is bound (zero members) and every round
// ages older memberships, with and without a live host cut.
func TestHostWorldEmptyCutBindingAndPrune(t *testing.T) {
	now := time.Now()
	h := storyHost{id: 1, epoch: 4, endpoint: "h", seen: now}
	guest := peerAt(2, 2, 0, 0, 0, now)
	peers := map[string]nativePeer{"g": guest, "h": peerAt(1, 1, 0, 0, 0, now)}
	s := hostWorldAuthority{owner: 1, epoch: 4, endpoint: "h", seen: now, committed: 5}
	ped := WorldEntity{ID: 10, Owner: 1, Kind: worldPed, Op: worldSpawn, Flags: worldHostVisualPed, Model: 1, X: 1, Seen: now}
	s.active = map[uint64]WorldEntity{10: ped}
	s.bindSnapshots(peers, map[uint64]WorldEntity{10: ped}, h, 100, 9, now)
	ack := func(b []byte) bool {
		v, ok := parseHostWorldAck(b)
		return ok && s.acknowledge(guest, h, v, 9, now)
	}
	s.active, s.committed = map[uint64]WorldEntity{}, 6
	b := s.bindSnapshots(peers, map[uint64]WorldEntity{}, h, 101, 9, now)["g"]
	if len(b) != hostWorldBindingSize || binary.BigEndian.Uint32(b[40:44]) != 6 {
		t.Fatalf("empty cut not bound: %x", b)
	}
	if !ack(ackWire(2, 9, 1, 4, 1, 101, 6, 0)) {
		t.Fatal("receipt for an empty cut refused")
	}
	for round := uint32(102); round < 110; round++ {
		s.bindSnapshots(peers, map[uint64]WorldEntity{}, h, round, 9, now)
	}
	if _, kept := s.bindings[2][100]; kept || len(s.bindings[2]) != hostWorldBindingKeep {
		t.Fatalf("old membership kept: %d", len(s.bindings[2]))
	}
	stale := now.Add(hostWorldLease + time.Second)
	for round := uint32(110); round < 120; round++ {
		if out := s.bindSnapshots(peers, map[uint64]WorldEntity{}, h, round, 9, stale); len(out) != 0 {
			t.Fatal("expired cut was bound")
		}
	}
	if len(s.bindings[2]) != 0 {
		t.Fatal("memberships survived an expired cut")
	}
}
