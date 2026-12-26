// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"testing"
	"time"
)

func TestSceneClock(t *testing.T) {
	start := time.Now()
	clk := newSceneClock(start)
	for _, row := range []struct {
		delta   time.Duration
		tick    uint64
		minute  uint16
		weather byte
	}{
		{-time.Second, 0, 480, 0},
		{0, 0, 480, 0},
		{1999 * time.Millisecond, 1, 480, 0},
		{2 * time.Second, 2, 481, 0},
		{359 * time.Second, 359, 659, 0},
		{360 * time.Second, 360, 660, 1},
		{720 * time.Second, 720, 840, 2},
		{1080 * time.Second, 1080, 1020, 0},
		{1920 * time.Second, 1920, 0, 2},
		{2880 * time.Second, 2880, 480, 2},
	} {
		tick, minute, weather := clk.at(start.Add(row.delta))
		if tick != row.tick || minute != row.minute || weather != row.weather {
			t.Fatalf("offset %v: got %d,%d,%d want %d,%d,%d", row.delta, tick, minute, weather, row.tick, row.minute, row.weather)
		}
	}
}

func TestSceneRefusesInvalidSeat(t *testing.T) {
	r := &room{scene: newSceneClock(time.Now()), generationOnly: true}
	s := &seat{generationWire: true, deadline: time.Now().Add(time.Minute)}
	r.seats[0] = s
	if r.sceneFrame(-1, s) != nil || r.sceneFrame(4, s) != nil ||
		r.sceneFrame(0, nil) != nil || r.sceneFrame(0, s) != nil {
		t.Fatal("scene served without exact registered handle")
	}
}
