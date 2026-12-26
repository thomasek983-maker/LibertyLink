package main

import (
	"encoding/binary"
	"testing"
	"time"
)

func seatFrame(p nativePeer, owner uint64, kind, seat uint32) nativePeer {
	copy(p.data[:], sampleNative(p.id, 1, 123))
	binary.BigEndian.PutUint32(p.data[36:40], kind)
	binary.BigEndian.PutUint64(p.data[40:48], owner)
	binary.BigEndian.PutUint32(p.data[48:52], seat)
	return p
}
func TestDriverSeatReservationsAndGeneration(t *testing.T) {
	now := time.Now()
	driver := seatFrame(nativePeer{id: 1}, 1, 2, 0)
	peers := map[string]nativePeer{"driver": driver}
	e := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, State: worldDriverSeatMap, Flags: 2<<12 | 3<<8 | 1, Target: 1, Seen: now}
	world := map[uint64]WorldEntity{1: e}
	passenger := seatFrame(nativePeer{id: 2}, 1, 2, 1)
	rejectReservedPassenger(&passenger, peers, world, storyHost{}, now)
	if _, _, seat := vehicle(passenger.data[:]); seat != 0 || !passenger.seatResetRequired {
		t.Fatal("scripted occupant seat was accepted")
	}
	passenger = seatFrame(passenger, 1, 2, 2)
	rejectReservedPassenger(&passenger, peers, world, storyHost{}, now)
	if _, _, seat := vehicle(passenger.data[:]); seat != 0 {
		t.Fatal("claim resurrected without stepping out")
	}
	passenger = seatFrame(passenger, 0, 0, 0)
	rejectReservedPassenger(&passenger, peers, world, storyHost{}, now)
	passenger = seatFrame(passenger, 1, 2, 2)
	rejectReservedPassenger(&passenger, peers, world, storyHost{}, now)
	if _, _, seat := vehicle(passenger.data[:]); seat != 2 || passenger.seatGeneration != 1 {
		t.Fatal("real free seat denied")
	}
	peers["passenger"] = passenger
	e.Target = 2
	world[1] = e
	clearReservedPassengerClaims(peers, world, storyHost{}, now)
	passenger = peers["passenger"]
	if _, _, seat := vehicle(passenger.data[:]); seat != 0 || !passenger.seatResetRequired {
		t.Fatal("old vehicle claim not retired")
	}
	passenger = seatFrame(passenger, 0, 0, 0)
	rejectReservedPassenger(&passenger, peers, world, storyHost{}, now)
	passenger = seatFrame(passenger, 1, 2, 2)
	rejectReservedPassenger(&passenger, peers, world, storyHost{}, now)
	if _, _, seat := vehicle(passenger.data[:]); seat != 2 || passenger.seatGeneration != 2 {
		t.Fatal("new vehicle claim denied")
	}
	peers["passenger"] = passenger
	e.Flags |= 2
	world[1] = e
	clearReservedPassengerClaims(peers, world, storyHost{}, now)
	if p := peers["passenger"]; !p.seatResetRequired {
		t.Fatal("new scripted occupant not protected")
	}
}
func TestDriverSeatMapValidation(t *testing.T) {
	now := time.Now()
	e := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, State: worldDriverSeatMap, Flags: 2<<12 | 3<<8 | 1, Target: 3, Seen: now}
	if !validWorldEntity(e) {
		t.Fatal("valid record rejected")
	}
	e.Flags |= 128
	if validWorldEntity(e) {
		t.Fatal("reserved seat beyond capacity accepted")
	}
	e.Flags = 2<<12 | 3<<8
	e.Target = 0
	if validWorldEntity(e) {
		t.Fatal("unidentified vehicle accepted")
	}
	e.Target = 3
	e.Seen = now.Add(-2 * time.Second)
	if freshDriverSeatMap(e, now) {
		t.Fatal("stale map accepted")
	}
	// World snapshots cannot give stale seat grants a fresh client timestamp.
	world := map[uint64]WorldEntity{1: e}
	list := worldSnapshotForPeer(world, nativePeer{}, 1)
	if len(list) != 1 || list[0].State&worldDriverSeatMap != 0 || list[0].Target != 0 {
		t.Fatal("stale seat grant leaked in snapshot")
	}
}
