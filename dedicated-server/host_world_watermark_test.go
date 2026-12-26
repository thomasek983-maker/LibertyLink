// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"net"
	"testing"
	"time"
)

// Long free roam: far more distinct entity generations than the former
// 4096-ID lifetime cap, with bounded relay state. Retired and never-seen
// lower IDs stay refused; a lease expiry still forces fresh IDs.
func TestHostWorldLongFreeRoamWatermark(t *testing.T) {
	now := time.Unix(100, 0)
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	s := hostWorldAuthority{}
	w := map[uint64]WorldEntity{}
	s.sync(w, h, now)
	seq := uint32(0)
	commit := func(ids ...uint64) bool {
		seq++
		recs := make([]WorldEntity, len(ids))
		for i, id := range ids {
			recs[i] = WorldEntity{ID: id, Owner: 1, Kind: worldPed, Op: worldSpawn, Flags: worldHostVisualPed, Model: 1, X: float32(i)}
		}
		v, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, seq, hostWorldPed, 0, 1, recs))
		if !ok {
			t.Fatal("bad fixture")
		}
		p.seen, h.seen = now, now
		ok = s.apply(w, nil, h, p, v, 9, false, now)
		s.sync(w, h, now)
		expireWorldEntities(w, nil, now)
		return ok
	}
	next := uint64(1000)
	// 10 entities live; one is replaced by a new generation every cut.
	live := []uint64{}
	for i := 0; i < 10; i++ {
		live = append(live, next)
		next++
	}
	for cut := 0; cut < 12000; cut++ {
		now = now.Add(100 * time.Millisecond)
		live = append(live[1:], next)
		next++
		if !commit(live...) {
			t.Fatalf("cut %d refused after %d distinct IDs", cut, next-1000)
		}
	}
	if next-1000 < 12000 || len(s.active) != 10 || len(w) > worldEntityCap {
		t.Fatalf("state grew: active=%d world=%d", len(s.active), len(w))
	}
	now = now.Add(100 * time.Millisecond)
	if commit(append([]uint64{live[0] - 1}, live[1:]...)...) {
		t.Fatal("retired ID revived")
	}
	now = now.Add(100 * time.Millisecond)
	if commit(append([]uint64{999}, live...)...) {
		t.Fatal("never-seen lower ID accepted")
	}
	// Lease expiry retires the cut; old IDs cannot return, fresh ones can.
	now = now.Add(hostWorldLease + time.Millisecond)
	s.sync(w, h, now)
	if commit(live...) {
		t.Fatal("expired cut revived")
	}
	if !commit(next, next+1) {
		t.Fatal("fresh IDs after expiry refused")
	}
	// A new epoch starts from scratch.
	h.epoch = 8
	s.sync(w, h, now)
	if s.maxID != 0 {
		t.Fatal("watermark survived epoch")
	}
}
