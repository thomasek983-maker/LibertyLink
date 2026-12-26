// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

// Real LLW2 traffic must not preempt a registered LLN3 identity before its
// first LLW1 model/body upload. The complete-cut path bypassed LLW1 admission.
func TestLLW2RegisteredBodyIDReserveActualUDP(t *testing.T) {
	f := newBodyRelayFixture(t)
	story := make([]byte, storyPacketSize)
	copy(story, "LLS1UP01")
	binary.BigEndian.PutUint64(story[8:16], 1)
	binary.BigEndian.PutUint32(story[17:21], 1)
	f.send(f.host, story)
	read := func(want string, match func([]byte) bool) []byte {
		t.Helper()
		_ = f.host.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			var b [1200]byte
			n, e := f.host.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n >= 8 && string(b[:8]) == want && (match == nil || match(b[:n])) {
				return b[:n]
			}
		}
	}
	inc := binary.BigEndian.Uint64(read("LLR1DN00", nil)[20:28])
	epoch := binary.BigEndian.Uint32(read("LLS1DN00", nil)[16:20])
	query := func(req uint32) []byte {
		b := make([]byte, hostWorldPollSize)
		copy(b, hostWorldPoll)
		binary.BigEndian.PutUint64(b[8:16], 1)
		binary.BigEndian.PutUint64(b[16:24], inc)
		binary.BigEndian.PutUint32(b[24:28], req)
		f.send(f.host, b)
		return read(hostWorldDown, func(b []byte) bool { return len(b) == hostWorldStatusSize && binary.BigEndian.Uint32(b[36:40]) == req })
	}
	// Guest 2 has a pose ACK, but has not yet uploaded model metadata.
	bad := hostWorldRecords(1, 1)
	bad[0].ID = 2
	f.send(f.host, hostWorldWire(1, inc, epoch, 1, hostWorldPed, 0, 1, bad))
	if status := query(1); status[50] != 0 || status[51] != 0 {
		t.Fatal("LLW2 claimed a registered player's unseen body ID")
	}
	body := WorldEntity{ID: 2, Owner: 2, Kind: worldPlayer, Op: worldSpawn, Model: 100, X: 2}
	f.send(f.guest, sampleWorldUp(2, 1, 0, 1, body))
	f.wait(time.Second, func(s bodySnapshot) bool {
		e, ok := bodyRow(s, 2)
		return ok && e.Kind == worldPlayer && e.Owner == 2 && e.Model == 100
	})

	// Reserve against the peer set at COMMIT, not at the first fragment:
	// a new player can register while a reordered LLW2 cut remains incomplete.
	records := hostWorldRecords(1, 15)
	records[14].ID = 3
	f.send(f.host, hostWorldWire(1, inc, epoch, 2, hostWorldPed, 1, 2, records[14:]))
	late, err := net.DialUDP("udp4", nil, f.host.RemoteAddr().(*net.UDPAddr))
	if err != nil {
		t.Fatal(err)
	}
	defer late.Close()
	f.send(late, sampleNative(3, 1, 3))
	_ = late.SetReadDeadline(time.Now().Add(time.Second))
	for {
		var b [1200]byte
		n, e := late.Read(b[:])
		if e != nil {
			t.Fatal(e)
		}
		if n == nativePacket && string(b[:8]) == nativeDown && binary.BigEndian.Uint64(b[8:16]) == 3 {
			break
		}
	}
	f.send(f.host, hostWorldWire(1, inc, epoch, 2, hostWorldPed, 0, 2, records[:14]))
	if status := query(2); status[50] != 0 || status[51] != 0 {
		t.Fatal("LLW2 committed a body ID registered between chunks")
	}
	// A subsequent valid cut still works, and leaves player records independent.
	records[14].ID = 114
	f.send(f.host, hostWorldWire(1, inc, epoch, 3, hostWorldPed, 0, 2, records[:14]))
	f.send(f.host, hostWorldWire(1, inc, epoch, 3, hostWorldPed, 1, 2, records[14:]))
	if status := query(3); status[50] != 1 || status[51] != 1 || binary.BigEndian.Uint16(status[46:48]) != 15 {
		t.Fatal("valid host cut refused after rejected collisions")
	}
	lateBody := body
	lateBody.ID = 3
	lateBody.Owner = 3
	lateBody.X = 3
	f.send(late, sampleWorldUp(3, 1, 0, 1, lateBody))
	f.wait(time.Second, func(s bodySnapshot) bool { e, ok := bodyRow(s, 3); return ok && e.Kind == worldPlayer && e.Owner == 3 })
}

func TestLLW2AmbientCapacityCannotConsumeBodyReserve(t *testing.T) {
	now := time.Unix(100, 0)
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	s := hostWorldAuthority{}
	w := map[uint64]WorldEntity{}
	s.sync(w, h, now)
	for i := 0; i < worldEntityCap-nativeCap; i++ {
		id := uint64(2000 + i)
		w[id] = WorldEntity{ID: id, Owner: 2, Kind: worldObject, Op: worldDespawn, Seen: now}
	}
	records := hostWorldRecords(1, 1)
	apply := func(seq uint32) bool {
		v, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, seq, hostWorldPed, 0, 1, records))
		if !ok {
			t.Fatal("fixture")
		}
		return s.apply(w, nil, h, p, v, 9, false, now)
	}
	if apply(1) || s.latched || len(w) != worldEntityCap-nativeCap {
		t.Fatal("LLW2 consumed global body reserve")
	}
	delete(w, 2000)
	if !apply(2) || len(w) != worldEntityCap-nativeCap {
		t.Fatal("bounded host cut denied")
	}
	for id := uint64(1); id <= nativeCap; id++ {
		body := WorldEntity{ID: id, Owner: id, Kind: worldPlayer, Op: worldSpawn, Model: 100}
		if !applyWorldEntity(w, body, id, now) {
			t.Fatalf("body %d starved after LLW2 cut", id)
		}
	}
	// A full registry must not block updates or withdrawal of existing cut IDs.
	records[0].X++
	if !apply(3) || len(w) != worldEntityCap || w[records[0].ID].X != records[0].X {
		t.Fatal("full registry blocked in-place cut refresh")
	}
}

func TestLLW2OwnerCapacityIncludesLegacyObjects(t *testing.T) {
	now := time.Unix(100, 0)
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	s := hostWorldAuthority{}
	w := map[uint64]WorldEntity{}
	s.sync(w, h, now)
	for i := 0; i < worldPeerEntityCap-1; i++ {
		id := uint64(2000 + i)
		if !applyWorldEntity(w, WorldEntity{ID: id, Owner: 1, Kind: worldObject, Op: worldSpawn, Model: 1}, 1, now) {
			t.Fatal("fixture")
		}
	}
	records := hostWorldRecords(1, 1)
	v, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, 1, hostWorldPed, 0, 1, records))
	if !ok {
		t.Fatal("fixture")
	}
	if s.apply(w, nil, h, p, v, 9, false, now) || s.latched || len(w) != worldPeerEntityCap-1 {
		t.Fatal("LLW2 consumed owner's reserved body slot")
	}
}

// Once LLW2 is latched, its independent observation expiry must neither
// resume legacy ambient uploads nor tombstone live LLW1 player identities.
func TestLLW2StrictLeaseAndDormantLLW1BodyCoexistUDP(t *testing.T) {
	f := newBodyRelayFixture(t)
	story := make([]byte, storyPacketSize)
	copy(story, "LLS1UP01")
	binary.BigEndian.PutUint64(story[8:16], 1)
	binary.BigEndian.PutUint32(story[17:21], 1)
	f.send(f.host, story)
	read := func(want string, match func([]byte) bool) []byte {
		t.Helper()
		_ = f.host.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			var b [1200]byte
			n, e := f.host.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n >= 8 && string(b[:8]) == want && (match == nil || match(b[:n])) {
				return b[:n]
			}
		}
	}
	inc := binary.BigEndian.Uint64(read("LLR1DN00", nil)[20:28])
	epoch := binary.BigEndian.Uint32(read("LLS1DN00", nil)[16:20])
	query := func(req uint32) []byte {
		b := make([]byte, hostWorldPollSize)
		copy(b, hostWorldPoll)
		binary.BigEndian.PutUint64(b[8:16], 1)
		binary.BigEndian.PutUint64(b[16:24], inc)
		binary.BigEndian.PutUint32(b[24:28], req)
		f.send(f.host, b)
		return read(hostWorldDown, func(b []byte) bool { return len(b) == hostWorldStatusSize && binary.BigEndian.Uint32(b[36:40]) == req })
	}
	ped := hostWorldRecords(1, 1)[0]
	guestBody := WorldEntity{ID: 2, Owner: 2, Kind: worldPlayer, Op: worldSpawn, Model: 100, X: 2}
	f.send(f.host, hostWorldWire(1, inc, epoch, 1, hostWorldPed, 0, 1, []WorldEntity{ped}))
	if status := query(1); status[50] != 1 || status[51] != 1 {
		t.Fatal("initial LLW2 commit absent")
	}
	f.send(f.guest, sampleWorldUp(2, 1, 0, 1, guestBody))
	f.wait(time.Second, func(s bodySnapshot) bool {
		b, bok := bodyRow(s, 2)
		v, vok := bodyRow(s, ped.ID)
		return bok && b.Op == worldSpawn && vok && v.Op == worldSpawn
	})
	start := time.Now()
	seq := uint32(2)
	for time.Since(start) < worldEntityTTL+250*time.Millisecond {
		f.send(f.host, sampleNative(1, seq, 1))
		f.send(f.guest, sampleNative(2, seq, 2))
		seq++
		// Keep the actual story host alive; only LLW2 and guest LLW1 body stop.
		binary.BigEndian.PutUint32(story[17:21], seq)
		f.send(f.host, story)
		time.Sleep(100 * time.Millisecond)
	}
	// Lease expired, strict latch stays; a stale guest metadata sample is
	// omitted without the terminal tombstone that would prevent resumption.
	if status := query(2); status[50] != 0 || status[51] != 1 {
		t.Fatal("expired LLW2 scope not strict/unavailable")
	}
	f.wait(time.Second, func(s bodySnapshot) bool {
		if s.at.Before(start.Add(worldEntityTTL + 30*time.Millisecond)) {
			return false
		}
		if b, ok := bodyRow(s, 2); ok && b.Op == worldDespawn {
			t.Fatal("LLW2 expiry caused live guest body tombstone")
		}
		_, bok := bodyRow(s, 2)
		return !bok
	})
	legacy := ped
	legacy.ID = 999
	f.send(f.host, sampleWorldUp(1, 2, 0, 1, legacy))
	guestBody.Model = 101
	f.send(f.guest, sampleWorldUp(2, 2, 0, 1, guestBody))
	f.wait(time.Second, func(s bodySnapshot) bool {
		if _, ok := bodyRow(s, legacy.ID); ok {
			t.Fatal("LLW2 latch downgraded to legacy ambient")
		}
		b, ok := bodyRow(s, 2)
		return ok && b.Op == worldSpawn && b.Model == 101
	})
}
