// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"testing"
	"time"
)

func TestRaceLifecycleExactHostAndFrozenResults(t *testing.T) {
	for _, scenario := range []string{"finish", "host-endpoint", "host-lost", "second-lost", "spectator", "mission"} {
		t.Run(scenario, func(t *testing.T) {
			start := time.Unix(1700000000, 0)
			now := start
			h := storyHost{id: 1, endpoint: "host", epoch: 1, seen: start}
			p := map[string]nativePeer{"host": {id: 1, seen: start}, "guest": {id: 2, seen: start}, "spectator": {id: 3, seen: start}}
			m := onlineModules{host: 1, epoch: 1, mask: modParty | modRace, start: start, raceHost: "host", points: []modPoint{{}, {100, 0, 0}}, laps: 1,
				clients: map[string]modClient{"host": {id: 1, seen: start, joined: true}, "guest": {id: 2, seen: start, joined: true}, "spectator": {id: 3, seen: start, role: 1}}}
			refresh := func(d time.Duration) {
				now = start.Add(d)
				h.seen = now
				for k, q := range p {
					q.seen = now
					p[k] = q
				}
				for k, q := range m.clients {
					q.seen = now
					m.clients[k] = q
				}
			}
			finish := func(key string, d time.Duration) {
				refresh(d)
				q := p[key]
				for i, x := range []float32{0, 100} {
					pkt := sampleNative(q.id, uint32(i+1), x)
					binary.BigEndian.PutUint32(pkt[36:40], 1)
					binary.BigEndian.PutUint64(pkt[40:48], q.id)
					copy(q.data[:], pkt)
					m.pose(key, q, now)
				}
			}
			finish("host", time.Second)
			if !m.raceFinished.IsZero() {
				t.Fatal("premature finish")
			}
			switch scenario {
			case "finish":
				finish("guest", 2*time.Second)
				if m.raceFinished != now || m.raceElapsed != 2*time.Second {
					t.Fatal("result not frozen")
				}
				refresh(5 * time.Second)
				m.sync(h, p, now)
				if elapsed := binary.BigEndian.Uint32(m.packet("host", now, hostWaypoint{})[40:44]); elapsed != 2000 {
					t.Fatalf("elapsed moved: %d", elapsed)
				}
				refresh(10 * time.Second)
			case "host-endpoint":
				h.endpoint = "spectator"
			case "host-lost":
				delete(p, "host")
			case "second-lost":
				delete(p, "guest")
			case "spectator":
				finish("spectator", 2*time.Second)
				if m.clients["spectator"].finish != 0 || !m.raceFinished.IsZero() {
					t.Fatal("spectator progress")
				}
				delete(p, "guest")
			case "mission":
				h.active = true
				h.epoch++
			}
			m.sync(h, p, now)
			if !m.start.IsZero() || m.raceHost != "" || !m.raceFinished.IsZero() || m.raceElapsed != 0 || m.clients["host"].finish != 0 {
				t.Fatal("race state leaked")
			}
		})
	}
}

func TestCopsHoldRequiresBothAcceptedParticipants(t *testing.T) {
	for _, silent := range []string{"runner", "police"} {
		for _, scenario := range []string{"one-sided", "spectator", "hidden-gap", "boundary", "wrong-id", "pre-start"} {
			t.Run(silent+"/"+scenario, func(t *testing.T) {
				start := time.Unix(1700000000, 0)
				m := onlineModules{cops: true, start: start, mask: modCops, copsPlayers: map[string]bool{"police": true, "runner": true}, clients: map[string]modClient{"police": {id: 1, role: 1}, "runner": {id: 2, role: 2}}}
				peers := map[string]nativePeer{"police": {id: 1}, "runner": {id: 2}, "spectator": {id: 3}}
				other := "police"
				if silent == other {
					other = "runner"
				}
				sample := func(ms int, keys ...string) {
					now := start.Add(time.Duration(ms) * time.Millisecond)
					for _, key := range keys {
						p := peers[key]
						p.seen = now
						p.seq++
						copy(p.data[:], sampleNative(p.id, p.seq, 1))
						peers[key] = p
						m.copsPose(peers, nil, now)
					}
				}
				check := func(want bool) {
					t.Helper()
					if m.clients["runner"].captured != want || (!m.copsFinished.IsZero()) != want {
						t.Fatalf("capture=%v want %v", m.clients["runner"].captured, want)
					}
				}
				for ms := 0; ms <= 1600; ms += 200 {
					sample(ms, other, silent)
				}
				check(false)
				switch scenario {
				case "hidden-gap":
					sample(1900, other)
					sample(2101, silent)
					sample(2102, other)
					check(false)
					for ms := 2301; ms < 4101; ms += 200 {
						sample(ms, other, silent)
						check(false)
					}
					sample(4101, other, silent)
				case "boundary":
					sample(1900, other)
					sample(2100, silent)
					check(false)
					sample(2100, other)
				case "wrong-id", "pre-start":
					p := peers[silent]
					if scenario == "wrong-id" {
						p.id = 99
					} else {
						p.seen = start.Add(-time.Millisecond)
					}
					peers[silent] = p
					sample(2000, other)
					check(false)
					return
				default:
					if scenario == "spectator" {
						sample(2000, "spectator")
					} else {
						sample(2000, other)
					}
					check(false)
					sample(2001, other, silent)
				}
				check(true)
				revision := m.revision
				sample(4400, other, silent, "spectator")
				if m.revision != revision {
					t.Fatal("captured twice")
				}
			})
		}
	}
}
