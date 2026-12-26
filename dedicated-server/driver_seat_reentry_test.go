package main

import (
	"testing"
	"time"
)

func TestDriverSeatProofRetiredOnPoseReentry(t *testing.T) {
	now := time.Now()
	host := storyHost{id: 1, epoch: 3, active: true, seen: now}
	driver := seatFrame(nativePeer{id: 1}, 1, 2, 0)
	world := map[uint64]WorldEntity{}
	e := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, State: worldDriverSeatMap | 64, Flags: 2<<12 | 3<<8 | 1, Target: 0xffffffff, Health: 43, Animation: 9, VX: 2}
	if !applyPeerSeatWorldEntity(world, e, &driver, now) {
		t.Fatal("first proof rejected")
	}
	peers := map[string]nativePeer{"host": driver}
	p := seatFrame(nativePeer{id: 2}, 1, 2, 2)
	rejectReservedPassenger(&p, peers, world, host, now)
	if _, _, seat := vehicle(p.data[:]); seat != 2 {
		t.Fatal("initial free seat denied")
	}
	old := driver
	driver = seatFrame(driver, 0, 0, 0)
	retireDriverSeatOnPose(&driver, old, world)
	if !driver.driverSeatRetired || world[1].State&worldDriverSeatMap != 0 || !world[1].Seen.Equal(now) || world[1].Health != 43 || world[1].Animation != 9 || world[1].VX != 2 || world[1].State != 64 {
		t.Fatal("retirement corrupts non-seat state")
	}
	peers["host"] = driver
	peers["guest"] = p
	clearOrphanPassengerClaims(peers)
	if !peers["guest"].seatResetRequired {
		t.Fatal("old guest not retired")
	}
	// Delayed world packet before and after the driver's same-model reentry.
	if !applyPeerSeatWorldEntity(world, e, &driver, now.Add(time.Millisecond)) || world[1].State&worldDriverSeatMap != 0 {
		t.Fatal("old map restored during exit")
	}
	old = driver
	driver = seatFrame(driver, 1, 2, 0)
	retireDriverSeatOnPose(&driver, old, world)
	if !applyPeerSeatWorldEntity(world, e, &driver, now.Add(2*time.Millisecond)) || world[1].State&worldDriverSeatMap != 0 {
		t.Fatal("old map restored after reentry")
	}
	peers["host"] = driver
	newGuest := seatFrame(nativePeer{id: 3}, 1, 2, 2)
	rejectReservedPassenger(&newGuest, peers, world, host, now.Add(3*time.Millisecond))
	if _, _, seat := vehicle(newGuest.data[:]); seat != 0 || !newGuest.seatResetRequired {
		t.Fatal("late guest used retired proof")
	}
	// Genuine generation wrap skips zero, and actual new occupancy is honored.
	e.Target = 1
	e.Flags = 2<<12 | 3<<8 | 2
	if !applyPeerSeatWorldEntity(world, e, &driver, now.Add(4*time.Millisecond)) || world[1].State&worldDriverSeatMap == 0 || driver.driverSeatRetired || driver.driverSeatSerial != 1 {
		t.Fatal("new wrapped generation denied")
	}
	peers["host"] = driver
	p = seatFrame(newGuest, 0, 0, 0)
	rejectReservedPassenger(&p, peers, world, host, now.Add(5*time.Millisecond))
	p = seatFrame(p, 1, 2, 2)
	rejectReservedPassenger(&p, peers, world, host, now.Add(5*time.Millisecond))
	if _, _, seat := vehicle(p.data[:]); seat != 0 {
		t.Fatal("new scripted NPC seat accepted")
	}
	p = seatFrame(p, 0, 0, 0)
	rejectReservedPassenger(&p, peers, world, host, now.Add(6*time.Millisecond))
	p = seatFrame(p, 1, 2, 3)
	rejectReservedPassenger(&p, peers, world, host, now.Add(6*time.Millisecond))
	if _, _, seat := vehicle(p.data[:]); seat != 3 {
		t.Fatal("new free seat denied")
	}
	// Unchanged current generation heartbeat stays valid.
	if !applyPeerSeatWorldEntity(world, e, &driver, now.Add(7*time.Millisecond)) || world[1].State&worldDriverSeatMap == 0 {
		t.Fatal("current heartbeat denied")
	}
	// Older serial cannot be accepted after the new generation, even if sent freshly.
	e.Target = 0xffffffff
	if !applyPeerSeatWorldEntity(world, e, &driver, now.Add(8*time.Millisecond)) || world[1].State&worldDriverSeatMap != 0 || driver.driverSeatSerial != 1 {
		t.Fatal("earlier generation restored")
	}
	// Free-roam legacy fallback stays available without a map.
	legacy := seatFrame(nativePeer{id: 4}, 1, 2, 3)
	rejectReservedPassenger(&legacy, peers, world, storyHost{}, now.Add(9*time.Millisecond))
	if _, _, seat := vehicle(legacy.data[:]); seat != 3 {
		t.Fatal("legacy free roam blocked")
	}
}
