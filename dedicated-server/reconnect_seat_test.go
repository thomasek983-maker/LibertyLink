package main

import (
	"testing"
	"time"
)

// An active host's seat claim needs fresh generation/occupancy evidence;
// a delayed/rejoining guest must not get legacy free-roam fallback.
func TestReconnectStoryHostSeatMapMustRemainFresh(t *testing.T) {
	now := time.Now()
	host := storyHost{id: 1, epoch: 3, active: true, seen: now}
	driver := seatFrame(nativePeer{id: 1}, 1, 2, 0)
	peers := map[string]nativePeer{"host": driver}
	world := map[uint64]WorldEntity{}
	passenger := seatFrame(nativePeer{id: 2}, 1, 2, 2)
	rejectReservedPassenger(&passenger, peers, world, host, now)
	if _, _, seat := vehicle(passenger.data[:]); seat != 0 || !passenger.seatResetRequired {
		t.Fatalf("unverified rejoin seat accepted or not latched: %d", seat)
	}
	e := WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, State: worldDriverSeatMap, Flags: 2<<12 | 3<<8 | 1, Target: 7, Seen: now}
	world[1] = e
	passenger = seatFrame(passenger, 1, 2, 2)
	rejectReservedPassenger(&passenger, peers, world, host, now)
	if _, _, seat := vehicle(passenger.data[:]); seat != 0 {
		t.Fatal("fresh map alone revived denied claim")
	}
	passenger = seatFrame(passenger, 0, 0, 0)
	rejectReservedPassenger(&passenger, peers, world, host, now)
	passenger = seatFrame(passenger, 1, 2, 2)
	rejectReservedPassenger(&passenger, peers, world, host, now)
	if _, _, seat := vehicle(passenger.data[:]); seat != 2 || passenger.seatGeneration != 7 {
		t.Fatal("genuine on-foot reset followed by fresh free-seat claim denied")
	}
	peers["guest"] = passenger
	// No new guest pose, but its cached reservation must be retired on expiry.
	later := now.Add(driverSeatTTL + time.Millisecond)
	clearReservedPassengerClaims(peers, world, host, later)
	cached := peers["guest"]
	if _, _, seat := vehicle(cached.data[:]); seat != 0 || !cached.seatResetRequired {
		t.Fatal("expired mission-host seat claim survived")
	}
	// Same car model, a newly observed generation does not resurrect it.
	e.Target = 8
	e.Seen = later
	world[1] = e
	cached = seatFrame(cached, 1, 2, 2)
	rejectReservedPassenger(&cached, peers, world, host, later)
	if _, _, seat := vehicle(cached.data[:]); seat != 0 {
		t.Fatal("new generation revived original passenger claim")
	}
	// Old free-roam clients without extension retain the prior behavior.
	legacy := seatFrame(nativePeer{id: 3}, 1, 2, 2)
	delete(world, 1)
	host.active = false
	rejectReservedPassenger(&legacy, peers, world, host, later)
	if _, _, seat := vehicle(legacy.data[:]); seat != 2 || legacy.seatResetRequired {
		t.Fatal("legacy free-roam seat compatibility broken")
	}
	// Other non-host drivers also retain prior behavior in story sessions.
	host.active = true
	host.id = 99
	rejectReservedPassenger(&legacy, peers, world, host, later)
	if _, _, seat := vehicle(legacy.data[:]); seat != 2 {
		t.Fatal("unrelated driver incorrectly treated as mission host")
	}
}
