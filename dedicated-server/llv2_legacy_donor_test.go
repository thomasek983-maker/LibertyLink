// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"testing"
	"time"
)

func TestLLV2NamedPassengerCannotInventLegacyDonorGeneration(t *testing.T) {
	now := time.Now()
	driver := seatFrame(nativePeer{id: 1, seen: now}, 1, 5, 0)
	peers := map[string]nativePeer{"driver": driver}
	e := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, State: worldDriverSeatMap, Flags: 5<<12 | 3<<8, Target: 41, Seen: now}
	for _, world := range []map[uint64]WorldEntity{{1: e}, {}} {
		p := seatFrame(nativePeer{id: 2, identified: true, instance: 41}, 1, 5, 2)
		rejectReservedPassenger(&p, peers, world, storyHost{}, now)
		if _, _, seat := vehicle(p.data[:]); seat != 0 || p.instance != 0 || p.seatResetRequired {
			t.Fatalf("unproved legacy donor generation survived or latched: seat=%d instance=%d reset=%v", seat, p.instance, p.seatResetRequired)
		}
		p = seatFrame(p, 1, 5, 2)
		rejectReservedPassenger(&p, peers, world, storyHost{}, now)
		if _, _, seat := vehicle(p.data[:]); seat != 2 {
			t.Fatal("valid gen0 retry denied")
		}
		old := seatFrame(nativePeer{id: 3}, 1, 5, 3)
		rejectReservedPassenger(&old, peers, world, storyHost{}, now)
		if _, _, seat := vehicle(old.data[:]); seat != 3 {
			t.Fatal("legacy passenger denied")
		}
	}
}

func TestLLV2NamedDonorTemporarilyUnnamedStillRequiresReset(t *testing.T) {
	now := time.Now()
	driver := seatFrame(nativePeer{id: 1, seen: now, identified: true, instance: 0}, 1, 5, 0)
	peers := map[string]nativePeer{"driver": driver}
	p := seatFrame(nativePeer{id: 2, identified: true, instance: 41, seatOwner: 1, seatGeneration: 41}, 1, 5, 2)
	rejectReservedPassenger(&p, peers, map[uint64]WorldEntity{}, storyHost{}, now)
	if _, _, seat := vehicle(p.data[:]); seat != 0 || !p.seatResetRequired {
		t.Fatal("named donor proof loss must retain on-foot reset requirement")
	}
}
