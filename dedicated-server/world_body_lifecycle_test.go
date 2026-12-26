// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

type bodySnapshot struct {
	at   time.Time
	seq  uint32
	rows []WorldEntity
}

type bodyRelayFixture struct {
	t           *testing.T
	host, guest *net.UDPConn
	recv        chan bodySnapshot
}

func newBodyRelayFixture(t *testing.T) *bodyRelayFixture {
	t.Helper()
	c, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- nativeServe(c) }()
	t.Cleanup(func() { c.Close(); <-done })
	dial := func() *net.UDPConn {
		p, e := net.DialUDP("udp4", nil, c.LocalAddr().(*net.UDPAddr))
		if e != nil {
			t.Fatal(e)
		}
		t.Cleanup(func() { p.Close() })
		return p
	}
	f := &bodyRelayFixture{t: t, host: dial(), guest: dial(), recv: make(chan bodySnapshot, 1024)}
	f.send(f.host, sampleNative(1, 1, 1))
	f.send(f.guest, sampleNative(2, 1, 2))
	// Only registered pose ACKs establish the two endpoint identities.
	for i, p := range []*net.UDPConn{f.host, f.guest} {
		_ = p.SetReadDeadline(time.Now().Add(time.Second))
		for {
			var b [1200]byte
			n, e := p.Read(b[:])
			if e != nil {
				t.Fatal(e)
			}
			if n == nativePacket && string(b[:8]) == nativeDown && binary.BigEndian.Uint64(b[8:16]) == uint64(i+1) {
				break
			}
		}
		_ = p.SetReadDeadline(time.Time{})
	}
	go func() {
		defer close(f.recv)
		for {
			var b [1200]byte
			n, e := f.guest.Read(b[:])
			if e != nil {
				return
			}
			if n < worldHeaderSize || string(b[:8]) != worldSnapshotMagic || binary.BigEndian.Uint64(b[8:16]) != 2 {
				continue
			}
			s := bodySnapshot{at: time.Now(), seq: binary.BigEndian.Uint32(b[16:20])}
			for off := worldHeaderSize; off+worldRecordSize <= n; off += worldRecordSize {
				v, ok := decodeWorldRecord(b[off : off+worldRecordSize])
				if ok {
					s.rows = append(s.rows, v)
				}
			}
			select {
			case f.recv <- s:
			default:
			}
		}
	}()
	return f
}

func (f *bodyRelayFixture) send(c *net.UDPConn, b []byte) {
	f.t.Helper()
	if _, e := c.Write(b); e != nil {
		f.t.Fatal(e)
	}
}
func (f *bodyRelayFixture) wait(timeout time.Duration, match func(bodySnapshot) bool) bodySnapshot {
	f.t.Helper()
	timer := time.NewTimer(timeout)
	defer timer.Stop()
	for {
		select {
		case s, ok := <-f.recv:
			if !ok {
				f.t.Fatal("recipient reader stopped")
			}
			if match(s) {
				return s
			}
		case <-timer.C:
			f.t.Fatal("recipient did not receive expected body generation")
		}
	}
}
func bodyRow(s bodySnapshot, id uint64) (WorldEntity, bool) {
	for _, e := range s.rows {
		if e.ID == id {
			return e, true
		}
	}
	return WorldEntity{}, false
}

func TestLiveWorldPlayerMetadataResumesWithoutIdentityTombstoneUDP(t *testing.T) {
	f := newBodyRelayFixture(t)
	body := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, X: 1}
	f.send(f.host, sampleWorldUp(1, 1, 0, 1, body))
	f.wait(time.Second, func(s bodySnapshot) bool { e, ok := bodyRow(s, 1); return ok && e.Op == worldSpawn })
	start := time.Now()
	seq := uint32(2)
	// Keep both endpoint registrations alive while the host body stream
	// alone stops. A fresh body must be able to reuse its stable player ID.
	for time.Since(start) < worldEntityTTL+250*time.Millisecond {
		f.send(f.host, sampleNative(1, seq, 1))
		f.send(f.guest, sampleNative(2, seq, 2))
		seq++
		time.Sleep(100 * time.Millisecond)
	}
	f.wait(time.Second, func(s bodySnapshot) bool {
		if s.at.Before(start.Add(worldEntityTTL + 30*time.Millisecond)) {
			return false
		}
		e, ok := bodyRow(s, 1)
		if ok && e.Op == worldDespawn {
			t.Fatal("live registered player metadata expiry emitted a terminal identity tombstone")
		}
		return !ok
	})
	body.X = 2
	body.Model = 101
	f.send(f.host, sampleWorldUp(1, 2, 0, 1, body))
	f.wait(time.Second, func(s bodySnapshot) bool {
		e, ok := bodyRow(s, 1)
		return ok && e.Op == worldSpawn && e.Model == 101 && e.X == 2
	})
	// Stop the owner's poses entirely; guest remains alive and sees a real
	// disconnect tombstone, distinct from the metadata-only timeout.
	start = time.Now()
	for time.Since(start) < nativeTTL+200*time.Millisecond {
		f.send(f.guest, sampleNative(2, seq, 2))
		seq++
		time.Sleep(100 * time.Millisecond)
	}
	terminated := f.wait(time.Second, func(s bodySnapshot) bool { e, ok := bodyRow(s, 1); return ok && e.Op == worldDespawn })
	replayAt := time.Now()
	f.send(f.host, sampleWorldUp(1, 3, 0, 1, body)) // old endpoint has no registered pose
	ghost := WorldEntity{ID: 333, Owner: 1, Kind: worldObject, Op: worldSpawn, Model: 1, X: 1}
	f.send(f.host, sampleWorldUp(1, 4, 0, 1, ghost))
	for i := 0; i < 3; i++ {
		f.send(f.guest, sampleNative(2, seq, 2))
		seq++
		time.Sleep(90 * time.Millisecond)
	}
	f.wait(time.Second, func(s bodySnapshot) bool {
		if !s.at.After(replayAt) || !nativeNewer(s.seq, terminated.seq) {
			return false
		}
		if _, ok := bodyRow(s, ghost.ID); ok {
			t.Fatal("expired endpoint published phantom non-player record")
		}
		e, ok := bodyRow(s, 1)
		if ok && e.Op != worldDespawn {
			t.Fatal("expired endpoint resurrected player body")
		}
		return ok && e.Op == worldDespawn && s.at.After(replayAt.Add(150*time.Millisecond))
	})
}

func TestQuietLiveBodyExpirySchedulesSnapshotUDP(t *testing.T) {
	f := newBodyRelayFixture(t)
	body := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, X: 1}
	legacyPed := WorldEntity{ID: 91, Owner: 1, Kind: worldPed, Op: worldSpawn, Model: 101, X: 1}
	f.send(f.host, sampleWorldUp(1, 1, 0, 2, body))
	f.send(f.host, sampleWorldUp(1, 1, 1, 2, legacyPed))
	f.wait(time.Second, func(s bodySnapshot) bool {
		e, ok := bodyRow(s, 1)
		p, pok := bodyRow(s, 91)
		return ok && e.Op == worldSpawn && pok && p.Op == worldSpawn
	})
	// Last poses are later than the body and ped; then both clients go completely quiet.
	time.Sleep(850 * time.Millisecond)
	f.send(f.host, sampleNative(1, 2, 1))
	f.send(f.guest, sampleNative(2, 2, 2))
	quiet := time.Now()
	f.wait(3*time.Second, func(s bodySnapshot) bool {
		if !s.at.After(quiet.Add(1700 * time.Millisecond)) {
			return false
		}
		if e, ok := bodyRow(s, 1); ok {
			t.Fatalf("quiet expired body still replicated: %+v", e)
		}
		p, ok := bodyRow(s, 91)
		return ok && p.Op == worldDespawn
	})
}

func TestDormantBodyOwnerAndUpdateRemainValidWithoutWireTombstone(t *testing.T) {
	now := time.Now()
	old := now.Add(-worldEntityTTL - time.Millisecond)
	world := map[uint64]WorldEntity{}
	body := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, X: 1}
	if !applyWorldEntity(world, body, 1, old) {
		t.Fatal("initial body")
	}
	peer := nativePeer{id: 1, seen: now}
	copy(peer.data[:], sampleNative(1, 1, 1))
	peers := map[string]nativePeer{"host": peer}
	recipient := nativePeer{id: 2}
	copy(recipient.data[:], sampleNative(2, 1, 2))
	if !expireWorldEntities(world, peers, now) || !world[1].bodyDormant || world[1].Op != worldSpawn || !world[1].Seen.Equal(old) {
		t.Fatalf("body dormancy changed identity/observation: %+v", world[1])
	}
	if expireWorldEntities(world, peers, now) {
		t.Fatal("already dormant body triggered another generation")
	}
	if len(worldSnapshotForPeer(world, recipient, 2)) != 0 {
		t.Fatal("expired body still visible")
	}
	// Dormancy is relay-only; no LLW1 field or capability change.
	wire := encodeWorldRecord(world[1])
	if len(wire) != worldRecordSize {
		t.Fatal("wire changed")
	}
	decoded, ok := decodeWorldRecord(wire)
	if !ok || decoded.bodyDormant {
		t.Fatal("relay-only flag leaked")
	}
	body.Op = worldUpdate
	body.X = 2
	if applyWorldEntity(world, body, 2, now) {
		t.Fatal("foreign body update accepted")
	}
	if !applyWorldEntity(world, body, 1, now) || world[1].bodyDormant {
		t.Fatal("new same-owner update could not resume body")
	}
	out := worldSnapshotForPeer(world, recipient, 2)
	if len(out) != 1 || out[0].Op != worldUpdate || out[0].X != 2 || out[0].State&worldPlayerMotionStale != 0 {
		t.Fatal(out)
	}
	// Real disconnect still produces a terminal tombstone at the exact owner ID.
	removeWorldOwner(world, 1, now)
	out = worldSnapshotForPeer(world, recipient, 2)
	if len(out) != 1 || out[0].Op != worldDespawn {
		t.Fatal("true disconnect must retire body")
	}
	if applyWorldEntity(world, body, 1, now) {
		t.Fatal("actual owner removal tombstone resurrected")
	}
}

func TestAmbientRegistryCannotStarveRegisteredBodySlots(t *testing.T) {
	now := time.Now()
	world := map[uint64]WorldEntity{}
	peers := map[string]nativePeer{}
	for owner := uint64(1); owner <= nativeCap; owner++ {
		// Simulate every peer's maximum allowed non-player allocation.
		peers[string(rune('a'+owner))] = nativePeer{id: owner, seen: now}
		for i := uint64(1); i < worldPeerEntityCap; i++ {
			e := WorldEntity{ID: owner*10000 + i, Owner: owner, Kind: worldObject, Op: worldSpawn, Model: 1}
			if !applyWorldEntity(world, e, owner, now) {
				t.Fatalf("ambient capacity unexpectedly denied %d/%d", owner, i)
			}
		}
		excess := WorldEntity{ID: owner*10000 + worldPeerEntityCap, Owner: owner, Kind: worldObject, Op: worldSpawn, Model: 1}
		if applyWorldEntity(world, excess, owner, now) {
			t.Fatal("non-player used reserved owner body slot")
		}
	}
	if len(world) != worldEntityCap-nativeCap {
		t.Fatalf("ambient registry %d", len(world))
	}
	for owner := uint64(1); owner <= nativeCap; owner++ {
		if !applyWorldEntity(world, WorldEntity{ID: owner, Owner: owner, Kind: worldPlayer, Op: worldSpawn, Model: 100}, owner, now) {
			t.Fatalf("ambient churn starved body %d", owner)
		}
	}
	if len(world) != worldEntityCap {
		t.Fatalf("unexpected total cap %d", len(world))
	}
	for _, id := range []uint64{1, 2} {
		fake := WorldEntity{ID: id, Owner: 1, Kind: worldPed, Op: worldSpawn, Model: 1}
		if worldEntityIDAvailable(fake, peers, now) {
			t.Fatal("non-player can claim registered body ID")
		}
	}
}

func TestOwnedDespawnUsesLastInterestPosition(t *testing.T) {
	now := time.Now()
	world := map[uint64]WorldEntity{}
	car := WorldEntity{ID: 91, Owner: 1, Kind: worldVehicle, Op: worldSpawn, Flags: worldHostMovingVehicle, Model: 0x4b5c5320, X: 500, VX: 5}
	if !applyWorldEntity(world, car, 1, now) {
		t.Fatal("initial moving car")
	}
	// A valid bare removal has no model/flag/position, but is the same entity.
	bare := WorldEntity{ID: 91, Owner: 1, Kind: worldVehicle, Op: worldDespawn}
	if applyWorldEntity(world, bare, 2, now) || !applyWorldEntity(world, bare, 1, now) {
		t.Fatal("despawn scope")
	}
	previous := nativePeer{id: 2}
	copy(previous.data[:], sampleNative(2, 1, 500))
	out := worldSnapshotForPeer(world, previous, 2)
	if len(out) != 1 || out[0].Op != worldDespawn || out[0].X != 500 || out[0].Model != car.Model {
		t.Fatal("old interest did not receive tombstone", out)
	}
	distant := nativePeer{id: 3}
	copy(distant.data[:], sampleNative(3, 1, 0))
	if len(worldSnapshotForPeer(world, distant, 3)) != 0 {
		t.Fatal("bare removal invented a tombstone at origin")
	}
}
