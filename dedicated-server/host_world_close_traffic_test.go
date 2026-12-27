// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"net"
	"testing"
	"time"
)

func TestHostWorldDistinctAdjacentTraffic(t *testing.T) {
	now := time.Unix(100, 0)
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	p := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 7, endpoint: addr.String(), seen: now}
	s := hostWorldAuthority{}
	w := map[uint64]WorldEntity{}
	s.sync(w, h, now)
	a := WorldEntity{ID: 91, Owner: 1, Kind: worldVehicle, Op: worldSpawn, Flags: worldHostMovingVehicle, Model: 0x4b5c5320, X: 3}
	b := a
	b.ID = 101
	b.X = 4.25
	ped := hostWorldRecords(1, 1)[0]
	apply := func(seq uint32, records []WorldEntity, at time.Time) bool {
		c, ok := parseHostWorldChunk(hostWorldWire(1, 9, 7, seq, hostWorldAll, 0, 1, records))
		if !ok {
			t.Fatal("fixture")
		}
		return s.apply(w, nil, h, p, c, 9, true, at)
	}
	if !apply(1, []WorldEntity{a, ped}, now) || !apply(2, []WorldEntity{a, b, ped}, now.Add(200*time.Millisecond)) || len(s.active) != 3 || s.committed != 2 {
		t.Fatal("distinct adjacent handles blocked atomic cut")
	}
	before := s.seen
	if apply(3, []WorldEntity{a, a, ped}, now.Add(400*time.Millisecond)) || len(s.active) != 3 || s.committed != 2 || s.seen != before {
		t.Fatal("duplicate ID altered accepted cut")
	}
	if !apply(4, []WorldEntity{a, b, ped}, now.Add(600*time.Millisecond)) || s.committed != 4 || s.seen == before || len(s.active) != 3 {
		t.Fatal("legitimate later update did not renew cut")
	}
	for _, id := range []uint64{a.ID, b.ID, ped.ID} {
		if w[id].Op == worldDespawn {
			t.Fatal("live entity retired")
		}
	}
	legacy := map[uint64]WorldEntity{}
	if !applyWorldEntity(legacy, a, 1, now) || applyWorldEntity(legacy, b, 1, now) {
		t.Fatal("legacy duplicate heuristic changed")
	}
}
