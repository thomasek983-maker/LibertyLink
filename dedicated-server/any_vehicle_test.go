package main

import (
	"encoding/binary"
	"testing"
	"time"
)

// Unlisted models share the four-bit kind 15, and two cars can share a model.
// Seats follow the exact car named by the pose; metadata that is early or late
// is refused without blocking the right one that follows.
func TestSeatsFollowTheNamedCar(t *testing.T) {
	const sabre, near uint32 = 0x9b909c94, 0x9b919c95 // same folded 16-bit value
	now := time.Now()
	pose := func(car, instance uint32) nativePeer {
		p := nativePeer{id: 1, seen: now, instance: instance}
		binary.BigEndian.PutUint32(p.data[36:], car)
		binary.BigEndian.PutUint64(p.data[40:], 1)
		return p
	}
	seats := func(kind uint16, serial uint32) WorldEntity {
		return WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 5, State: worldDriverSeatMap, Flags: kind<<12 | 3<<8, Target: serial, Seen: now}
	}
	for _, c := range []struct {
		name     string
		kind     uint16
		from, to uint32
	}{{"other model", 15, sabre, near}, {"same unlisted model", 15, sabre, sabre}, {"same listed model", 5, 5, 5}} {
		for _, first := range []uint32{7, 0xffffffff, 40000} { // counter wrap and long gaps do not matter
			second := first + 1
			if second == 0 {
				second = 1
			}
			world := map[uint64]WorldEntity{}
			credited := func() bool { return world[1].State&worldDriverSeatMap != 0 }
			p := pose(c.from, first)
			if !applyPeerSeatWorldEntity(world, seats(c.kind, first), &p, now) || !credited() {
				t.Fatal(c.name, "own seats refused")
			}
			if !applyPeerSeatWorldEntity(world, seats(c.kind, second), &p, now) || credited() {
				t.Fatal(c.name, "early seats of the next car credited")
			}
			_ = applyPeerSeatWorldEntity(world, seats(c.kind, first), &p, now)
			next := pose(c.to, second)
			next.driverSeatSerial, next.driverSeatRetired = p.driverSeatSerial, p.driverSeatRetired
			retireDriverSeatOnPose(&next, p, world)
			if credited() {
				t.Fatal(c.name, "old seats survived the car change")
			}
			if applyPeerSeatWorldEntity(world, seats(c.kind, first), &next, now); credited() {
				t.Fatal(c.name, "late seats of the old car credited")
			}
			if !applyPeerSeatWorldEntity(world, seats(c.kind, second), &next, now) || !credited() {
				t.Fatal(c.name, "right seats refused after the change")
			}
		}
	}
	// A driver without LLV2 has no seats for an unlisted model, never a guess.
	world, p := map[uint64]WorldEntity{}, pose(sabre, 0)
	if applyPeerSeatWorldEntity(world, seats(15, 7), &p, now); world[1].State&worldDriverSeatMap != 0 {
		t.Fatal("unnamed car credited")
	}
}

func TestIdentifiedPoseOnlyForPeersThatSpeakIt(t *testing.T) {
	q := nativePeer{id: 1, instance: 9}
	copy(q.data[:], nativeDown)
	binary.BigEndian.PutUint32(q.data[36:], 5)
	if b := posePacket(q, false); len(b) != nativePacket || string(b[:8]) != nativeDown {
		t.Fatal("legacy packet changed")
	}
	if b := posePacket(q, true); len(b) != identifiedPoseSize || string(b[:8]) != identifiedDown || binary.BigEndian.Uint32(b[nativePacket:]) != 9 {
		t.Fatal("identity lost")
	}
	clear(q.data[36:52])
	if b := posePacket(q, true); binary.BigEndian.Uint32(b[nativePacket:]) != 0 {
		t.Fatal("cleared claim still names a car")
	}
}

// A passenger's very first claim can be late: the driver has already changed to
// another car of the same model. Without the car's number it looked valid.
func TestFirstPassengerClaimNamesTheCar(t *testing.T) {
	const model uint32 = 0x9b909c94
	now := time.Now()
	driver := nativePeer{id: 1, seen: now, instance: 8, identified: true}
	binary.BigEndian.PutUint32(driver.data[36:], model)
	binary.BigEndian.PutUint64(driver.data[40:], 1)
	peers := map[string]nativePeer{"driver": driver}
	world := map[uint64]WorldEntity{1: {ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 5, State: worldDriverSeatMap, Flags: 15<<12 | 3<<8, Target: 8, Seen: now}}
	claim := func(instance, seat uint32, identified bool) (nativePeer, bool) {
		p := nativePeer{id: 2, seen: now, instance: instance, identified: identified}
		binary.BigEndian.PutUint32(p.data[36:], model)
		binary.BigEndian.PutUint64(p.data[40:], 1)
		binary.BigEndian.PutUint32(p.data[48:], seat)
		rejectReservedPassenger(&p, peers, world, storyHost{}, now)
		car, _, got := vehicle(p.data[:])
		return p, car == model && got == seat
	}
	if p, ok := claim(7, 1, true); ok || p.seatResetRequired {
		t.Fatal("claim for the previous car accepted, or the passenger locked out")
	}
	if _, ok := claim(0, 1, true); ok {
		t.Fatal("unnamed claim accepted")
	}
	if _, ok := claim(8, 4, true); ok {
		t.Fatal("seat the car does not have accepted")
	}
	if _, ok := claim(8, 2, true); !ok {
		t.Fatal("right car and seat refused")
	}
	if _, ok := claim(0, 2, false); !ok {
		t.Fatal("older passenger client refused")
	}
}
