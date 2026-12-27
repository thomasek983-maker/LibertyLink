package main

import (
	"encoding/binary"
	"testing"
	"time"
)

// Two unlisted cars share the four-bit kind 15. The new car's metadata may
// arrive before its pose; it must neither describe the old car nor retire the
// serial that the new car needs a moment later.
func TestUnlistedVehicleSeatsFollowExactModel(t *testing.T) {
	const sabre, cogno uint32 = 0x9b909c94, 0x86fe0b60
	tag := func(m uint32) uint32 { return (m>>16 ^ m) & 0xffff }
	now := time.Now()
	pose := func(car uint32) nativePeer {
		p := nativePeer{id: 1, seen: now}
		binary.BigEndian.PutUint32(p.data[36:], car)
		binary.BigEndian.PutUint64(p.data[40:], 1)
		return p
	}
	p := pose(sabre)
	if car, owner, seat := vehicle(p.data[:]); car != sabre || owner != 1 || seat != 0 {
		t.Fatal("pose layout", car, owner, seat)
	}
	seats := func(counter, model uint32) WorldEntity {
		return WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 5, State: worldDriverSeatMap, Flags: 15<<12 | 3<<8, Target: counter<<16 | tag(model), Seen: now}
	}
	world := map[uint64]WorldEntity{}
	if !applyPeerSeatWorldEntity(world, seats(1, sabre), &p, now) || world[1].State&worldDriverSeatMap == 0 {
		t.Fatal("own model refused")
	}
	if !applyPeerSeatWorldEntity(world, seats(2, cogno), &p, now) || world[1].State&worldDriverSeatMap != 0 {
		t.Fatal("another car's seats credited")
	}
	next := pose(cogno)
	next.driverSeatSerial, next.driverSeatRetired = p.driverSeatSerial, p.driverSeatRetired
	retireDriverSeatOnPose(&next, p, world)
	if !applyPeerSeatWorldEntity(world, seats(2, cogno), &next, now) || world[1].State&worldDriverSeatMap == 0 {
		t.Fatal("new car's seats refused after its pose arrived")
	}
}
