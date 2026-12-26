package main

import (
	"testing"
	"time"
)

func TestCopsBodyReadinessResetsHold(t *testing.T) {
	start := time.Unix(1700000000, 0)
	m := onlineModules{host: 1, epoch: 7, cops: true, start: start, mask: modCops, copsPlayers: map[string]bool{"police": true, "runner": true}, clients: map[string]modClient{"police": {id: 1, role: 1}, "runner": {id: 2, role: 2}}}
	peers := map[string]nativePeer{"police": {id: 1}, "runner": {id: 2}}
	world := map[uint64]WorldEntity{}
	observe := func(id uint64, at time.Time, health, state uint16) {
		previous := world[id]
		e := WorldEntity{ID: id, Owner: id, Kind: worldPlayer, Op: worldSpawn, Model: 100, Health: health, State: state, Seen: at}
		world[id] = e
		m.observeCopsBody(previous, e, at)
	}
	sample := func(ms int, body bool) {
		now := start.Add(time.Duration(ms) * time.Millisecond)
		for key, p := range peers {
			p.seen = now
			p.seq++
			copy(p.data[:], sampleNative(p.id, p.seq, 1))
			peers[key] = p
			if body {
				observe(p.id, now, 100, 0)
			}
		}
		m.copsPose(peers, world, now)
	}
	for ms := 0; ms <= 1600; ms += 200 {
		sample(ms, true)
	}
	if m.clients["runner"].holdKey != "police" || m.clients["runner"].captured {
		t.Fatal("initial verified hold missing or premature capture")
	}
	// A real invalid observation between two pose packets must erase earlier
	// progress, even if the actor recovers before the next accepted pose.
	observe(2, start.Add(1650*time.Millisecond), 0, 128)
	if m.clients["runner"].holdKey != "" {
		t.Fatal("death did not immediately reset")
	}
	observe(2, start.Add(1660*time.Millisecond), 100, 0)
	for ms := 1800; ms <= 2400; ms += 200 {
		sample(ms, true)
	}
	if m.clients["runner"].captured {
		t.Fatal("death recovery inherited old hold")
	}
	observe(1, start.Add(2450*time.Millisecond), 100, worldParticipationUnavailable)
	if m.clients["runner"].holdKey != "" {
		t.Fatal("police controls unavailable did not reset runner")
	}
	sample(2600, true)
	// Continued accepted poses with body metadata omitted cannot extend a hold.
	for ms := 2800; ms <= 5600; ms += 200 {
		sample(ms, false)
	}
	if m.clients["runner"].captured || m.clients["runner"].holdKey != "" {
		t.Fatal("stale body advanced hold")
	}
	delete(world, 2)
	// Re-enter using another endpoint with the same identity; no legacy fallback.
	delete(peers, "runner")
	delete(m.clients, "runner")
	delete(m.copsPlayers, "runner")
	m.copsPlayers["rejoin"] = true
	m.clients["rejoin"] = modClient{id: 2, role: 2}
	peers["rejoin"] = nativePeer{id: 2}
	for ms := 5800; ms <= 8400; ms += 200 {
		at := start.Add(time.Duration(ms) * time.Millisecond)
		observe(1, at, 100, 0)
		sample(ms, false)
	}
	if m.clients["rejoin"].captured || !m.copsBodySeen[2] {
		t.Fatal("same identity rejoin downgraded metadata")
	}
	for ms := 8600; ms <= 10400; ms += 200 {
		sample(ms, true)
	}
	if m.clients["rejoin"].captured {
		t.Fatal("fresh recovery short hold awarded capture")
	}
	sample(10600, true)
	if !m.clients["rejoin"].captured || m.copsFinished.IsZero() {
		t.Fatal("fresh continuous recovery did not capture")
	}
}

func TestCopsBodyLatchBoundAndSessionReset(t *testing.T) {
	m := onlineModules{host: 1, epoch: 3}
	for id := uint64(1); id <= 65; id++ {
		m.noteCopsBody(id)
	}
	if len(m.copsBodySeen) != 64 || !m.copsBodyStrictAll {
		t.Fatal("overflow downgraded latch")
	}
	now := time.Unix(1700000000, 0)
	m.sync(storyHost{id: 1, epoch: 4, seen: now}, nil, now)
	if !m.copsBodyStrictAll {
		t.Fatal("same authority mission epoch downgraded latch")
	}
	m.sync(storyHost{id: 2, epoch: 5, seen: now}, nil, now)
	if m.copsBodyStrictAll || len(m.copsBodySeen) != 0 {
		t.Fatal("new session did not reset bounded latch")
	}
}
