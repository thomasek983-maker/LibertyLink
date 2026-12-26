// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"testing"
	"time"
)

func parkedAppearanceFixture() WorldEntity {
	return WorldEntity{ID: 91, Owner: 1, Kind: worldVehicle, Op: worldSpawn, Model: 0x4b5c5320, X: 10, Y: 20, Z: 3, Heading: 4,
		State: worldParkedAppearanceSource, Animation: worldParkedPaintTag | 7<<8 | 133, Target: worldParkedDirtTag | 50<<8 | 150}
}

func TestParkedAppearanceValidatedAndAgeStamped(t *testing.T) {
	now := time.Now()
	e := parkedAppearanceFixture()
	if !validParkedAppearanceSource(e) || !validWorldEntity(e) || !hostAmbientAllowed(e, 1) || hostAmbientAllowed(e, 2) {
		t.Fatal("valid parked source / actual host gate")
	}
	world := map[uint64]WorldEntity{}
	if !applyWorldEntity(world, e, 1, now) {
		t.Fatal("valid source rejected")
	}
	stamped := world[e.ID]
	stampParkedAppearance(&stamped, now.Add(101*time.Millisecond))
	if stamped.State != worldParkedAppearanceRelay || uint8(stamped.Target>>8) != 76 || uint8(stamped.Target) != 150 {
		t.Fatalf("age not rounded up: %+v", stamped)
	}
	if world[e.ID].State != worldParkedAppearanceSource {
		t.Fatal("owner record mutated")
	}
	snapshot := marshalWorldSnapshot(2, 7, 0, 1, []WorldEntity{stamped})
	if binary.BigEndian.Uint16(snapshot[26:28]) != worldParkedAppearanceCap {
		t.Fatal("relay capability missing")
	}
	s, ok := decodeWorldRecord(snapshot[worldHeaderSize:])
	if !ok || s.State != worldParkedAppearanceRelay || s.X != e.X {
		t.Fatal("legacy pose record rejected")
	}
	stale := world[e.ID]
	stampParkedAppearance(&stale, now.Add(401*time.Millisecond))
	if stale.State != 0 || stale.Target != 0 || stale.Animation != 0 || stale.X != e.X {
		t.Fatal("stale optional data not stripped / pose lost")
	}
	later := world[e.ID]
	stampParkedAppearance(&later, now.Add(-time.Millisecond))
	if later.State != 0 {
		t.Fatal("future observation stamped")
	}
	// An old relay would leave exactly the source tag and header reserved zero.
	// New client tests enforce absence of authority for that legacy shape.
	forged := e
	forged.State = worldParkedAppearanceRelay
	if !applyWorldEntity(world, forged, 1, now) || world[e.ID].State != 0 || world[e.ID].X != e.X {
		t.Fatal("client forged relay stamp accepted or pose dropped")
	}
}

func TestParkedAppearanceMalformedAndMovingRemainIndependent(t *testing.T) {
	now := time.Now()
	for _, mutate := range []func(*WorldEntity){
		func(e *WorldEntity) { e.Animation = worldParkedPaintTag | 134<<8 },
		func(e *WorldEntity) { e.Animation = worldParkedPaintTag | 134 },
		func(e *WorldEntity) { e.Animation ^= 0x10000 },
		func(e *WorldEntity) { e.Target = worldParkedDirtTag | 151<<8 | 1 },
		func(e *WorldEntity) { e.Target = worldParkedDirtTag | 151 },
		func(e *WorldEntity) { e.Target ^= 0x10000 },
		func(e *WorldEntity) { e.Health = 1 },
		func(e *WorldEntity) { e.Model = 1 },
	} {
		e := parkedAppearanceFixture()
		mutate(&e)
		world := map[uint64]WorldEntity{}
		if validParkedAppearanceSource(e) || !applyWorldEntity(world, e, 1, now) || world[e.ID].State != 0 || world[e.ID].X != e.X {
			t.Fatalf("malformed optional appearance affected regular pose: %+v", e)
		}
	}
	moving := parkedAppearanceFixture()
	moving.Flags = worldHostMovingVehicle
	if validWorldEntity(moving) {
		t.Fatal("appearance accepted on moving traffic")
	}
	moving.State = 0
	moving.Animation = 0
	moving.Target = 0
	moving.VX = 2
	if !validWorldEntity(moving) {
		t.Fatal("normal moving traffic rejected")
	}
	world := map[uint64]WorldEntity{}
	if !applyWorldEntity(world, moving, 1, now) {
		t.Fatal("moving traffic source rejected")
	}
	out := worldSnapshotForPeer(world, nativePeer{id: 2}, 2)
	if len(out) != 1 || out[0].Flags != worldHostMovingVehicle || out[0].State != 0 || out[0].VX != 2 {
		t.Fatal("moving traffic snapshot altered")
	}
}

func TestParkedAppearanceActualSnapshotFromOwnerOnly(t *testing.T) {
	now := time.Now()
	e := parkedAppearanceFixture()
	world := map[uint64]WorldEntity{}
	if applyWorldEntity(world, e, 2, now) {
		t.Fatal("foreign owner accepted")
	}
	if !applyWorldEntity(world, e, 1, now) {
		t.Fatal("actual owner rejected")
	}
	out := worldSnapshotForPeer(world, nativePeer{id: 2}, 2)
	if len(out) != 1 || out[0].State != worldParkedAppearanceRelay {
		t.Fatal("fresh relay appearance absent")
	}
	old := world[e.ID]
	old.Seen = now.Add(-time.Second)
	world[e.ID] = old
	out = worldSnapshotForPeer(world, nativePeer{id: 2}, 2)
	if len(out) != 1 || out[0].State != 0 || out[0].X != e.X {
		t.Fatal("stale appearance affected regular pose")
	}
	restrictParkedVehicles(world, storyHost{id: 1, active: true}, now)
	out = worldSnapshotForPeer(world, nativePeer{id: 2}, 2)
	if len(out) != 1 || out[0].Op != worldDespawn || out[0].State != 0 {
		t.Fatal("mission teardown retained appearance")
	}
}
