// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"context"
	"time"
)

// Shared, read-only scene baseline for the dedicated private QA room.
// The relay epoch already scopes a server lifetime: restart resets the clock
// and creates a new registry epoch. No client can set or persist scene data.
type sceneClock struct{ start time.Time }

const sceneInterval = 500 * time.Millisecond

func newSceneClock(start time.Time) *sceneClock { return &sceneClock{start: start} }

// Two real seconds per game minute, starting at 08:00. Weather IDs are
// semantic wire IDs, NOT native GTA weather enum values. Clear / overcast /
// rain. The renderer must use a version-specific reviewed mapping.
// time.Now and start have a monotonic component in the running process.
func (clock *sceneClock) at(now time.Time) (uint64, uint16, byte) {
	elapsed := now.Sub(clock.start)
	if elapsed < 0 {
		elapsed = 0
	}
	sec := uint64(elapsed / time.Second)
	return sec, uint16((480 + sec/2) % 1440), byte((sec / 360) % 3)
}

// W is request-only (no caller time/weather, no authority or state mutation).
// Expired/replaced/logged-out actors and legacy clients receive no scene.
// A scene request cannot renew a binding or extend the pose lease.
func (r *room) sceneFrame(i int, s *seat) []byte {
	r.Lock()
	defer r.Unlock()
	now := time.Now()
	if r.scene == nil || !r.generationOnly || i < 0 || i >= len(r.seats) ||
		r.seats[i] != s || s == nil || s.handle == nil || !s.generationWire ||
		!now.Before(s.deadline) || (!s.lastScene.IsZero() && now.Sub(s.lastScene) < sceneInterval) {
		return nil
	}
	ctx, cancel := context.WithTimeout(context.Background(), time.Second)
	defer cancel()
	_, err := r.reg.BoundActor(ctx, s.handle)
	r.retired()
	now = time.Now()
	if err != nil || r.seats[i] != s || s.handle == nil || !now.Before(s.deadline) {
		return nil
	}
	s.lastScene = now
	tick, minute, weather := r.scene.at(now)
	out := peerBytes([]byte{'w'}, s.handle.Peer())
	out = be.AppendUint64(out, tick)
	out = be.AppendUint16(out, minute)
	return append(out, weather)
}
