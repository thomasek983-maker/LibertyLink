// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"testing"
	"time"
)

func TestLLV2NamedSeatGapRejectsCachedPassenger(t *testing.T) {
	now := time.Now()
	for _, kind := range []uint32{5, 0x9b909c94} {
		driver := seatFrame(nativePeer{id: 1, seen: now, instance: 41, identified: true}, 1, kind, 0)
		code := uint16(kind)
		if kind > 0xffff {
			code = 15
		}
		e := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, State: worldDriverSeatMap, Flags: code<<12 | 3<<8, Target: 41, Seen: now}
		world := map[uint64]WorldEntity{1: e}
		peers := map[string]nativePeer{"driver": driver}
		guest := seatFrame(nativePeer{id: 2}, 1, kind, 2)
		rejectReservedPassenger(&guest, peers, world, storyHost{}, now)
		if guest.seatGeneration != 41 {
			t.Fatal("wanted initial accepted exact seat")
		}
		peers["guest"] = guest
		next := driver
		next.instance = 42
		next.driverSeatSerial = 41
		retireDriverSeatOnPose(&next, driver, world)
		peers["driver"] = next
		clearReservedPassengerClaims(peers, world, storyHost{}, now)
		guest = peers["guest"]
		if _, _, seat := vehicle(guest.data[:]); seat != 0 || !guest.seatResetRequired {
			t.Fatalf("same-model named car %x replaced; previous passenger survived gap: seat=%d reset=%v", kind, seat, guest.seatResetRequired)
		}
		// Old claim remains rejected until actual on-foot, even with new map.
		e.Target = 42
		world[1] = e
		guest = seatFrame(guest, 1, kind, 2)
		rejectReservedPassenger(&guest, peers, world, storyHost{}, now)
		if _, _, seat := vehicle(guest.data[:]); seat != 0 {
			t.Fatal("retired generation regained")
		}
		guest = seatFrame(guest, 0, 0, 0)
		rejectReservedPassenger(&guest, peers, world, storyHost{}, now)
		guest = seatFrame(guest, 1, kind, 2)
		rejectReservedPassenger(&guest, peers, world, storyHost{}, now)
		if _, _, seat := vehicle(guest.data[:]); seat != 2 || guest.seatGeneration != 42 {
			t.Fatal("fresh reentry failed")
		}
	}
}

func TestLLV2NamedPeerDowngradeDoesNotRegrantLegacySeat(t *testing.T) {
	now := time.Now()
	old := seatFrame(nativePeer{id: 1, seen: now, instance: 41, identified: true, driverSeatSerial: 41}, 1, 5, 0)
	legacy := old
	legacy.instance = 0
	legacy.identified = false
	world := map[uint64]WorldEntity{}
	retireDriverSeatOnPose(&legacy, old, world)
	if !legacy.identified {
		t.Fatal("named support lost on legacy packet")
	}
	e := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, State: worldDriverSeatMap, Flags: 5<<12 | 3<<8, Target: 42, Seen: now}
	if !applyPeerSeatWorldEntity(world, e, &legacy, now) || world[1].State&worldDriverSeatMap != 0 {
		t.Fatal("unnamed listed-seat map granted")
	}
	guest := seatFrame(nativePeer{id: 2}, 1, 5, 2)
	rejectReservedPassenger(&guest, map[string]nativePeer{"driver": legacy}, world, storyHost{}, now)
	if _, _, seat := vehicle(guest.data[:]); seat != 0 || !guest.seatResetRequired {
		t.Fatal("downgrade enabled unproved seat")
	}
	// Truly legacy identity retains the old free-roam behavior.
	legacy.identified = false
	guest = seatFrame(nativePeer{id: 2}, 1, 5, 2)
	rejectReservedPassenger(&guest, map[string]nativePeer{"driver": legacy}, world, storyHost{}, now)
	if _, _, seat := vehicle(guest.data[:]); seat != 2 {
		t.Fatal("legacy behavior regressed")
	}
}
