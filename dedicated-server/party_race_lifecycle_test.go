// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestPartyRaceLifecycle(t *testing.T) {
	for _, scenario := range []string{"finish", "lost-guest", "host-stopped-polling", "spectator", "third-racer-leaves", "host-replaced"} {
		t.Run(scenario, func(t *testing.T) {
			now := time.Unix(1800000000, 0)
			var m onlineModules
			peers := map[string]nativePeer{}
			keys := []string{}
			for i := 1; i <= 3; i++ {
				addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 14000 + i}
				keys = append(keys, addr.String())
				peers[addr.String()] = nativePeer{id: uint64(i), address: addr, seen: now}
			}
			host, guest, third := keys[0], keys[1], keys[2]
			h := storyHost{id: 1, endpoint: host, epoch: 7, seen: now}
			send := func(key string, action byte) {
				t.Helper()
				q := modRequest{id: peers[key].id, epoch: h.epoch, seq: m.clients[key].seq + 1, action: action}
				if action == modConfigure {
					q.mask = modParty | modRace
				}
				if action == modStart {
					q.laps = 1
					q.points = []modPoint{{}, {100, 0, 0}}
				}
				if !m.apply(h, peers, key, q, now) {
					t.Fatal("fixture control rejected", action)
				}
			}
			advance := func(d time.Duration) {
				now = now.Add(d)
				h.seen = now
				for k, p := range peers {
					p.seen = now
					peers[k] = p
				}
				m.sync(h, peers, now)
			}
			send(host, modConfigure)
			advance(time.Second / 5)
			send(host, modJoin)
			send(guest, modJoin)
			if scenario == "third-racer-leaves" || scenario == "host-stopped-polling" {
				send(third, modJoin)
			} else {
				send(third, modPoll)
			}
			advance(time.Second / 5)
			send(host, modStart)
			if m.start.IsZero() {
				t.Fatal("start failed")
			}
			advance(time.Second / 5)
			send(guest, modStop)
			if m.start.IsZero() {
				t.Fatal("guest stopped race")
			}
			switch scenario {
			case "lost-guest":
				delete(peers, guest)
				advance(time.Millisecond)
				if !m.start.IsZero() || !m.clients[host].joined {
					t.Fatal("orphaned race or surviving membership lost")
				}
				return
			case "host-stopped-polling":
				for i := 0; i < 4; i++ {
					advance(time.Second)
					send(guest, modPoll)
					send(third, modPoll)
				}
				if !m.start.IsZero() {
					t.Fatal("two guests retained a race without host enrollment")
				}
				return
			case "host-replaced":
				h.endpoint = third
				advance(time.Millisecond)
				if !m.start.IsZero() {
					t.Fatal("race migrated to another endpoint")
				}
				return
			case "spectator":
				delete(peers, third)
				advance(time.Millisecond)
				if m.start.IsZero() {
					t.Fatal("spectator loss interrupted race")
				}
				return
			}
			finish := func(k string) {
				for i, x := range []float32{0, 100} {
					advance(100 * time.Millisecond)
					p := peers[k]
					b := sampleNative(p.id, uint32(i+1), x)
					binary.BigEndian.PutUint32(b[36:], 1)
					binary.BigEndian.PutUint64(b[40:], p.id)
					copy(p.data[:], b)
					peers[k] = p
					m.pose(k, p, now)
				}
			}
			finish(guest)
			for i := 0; i < 9; i++ {
				advance(time.Second)
				send(host, modPoll)
				send(guest, modPoll)
				send(third, modPoll)
			}
			if m.start.IsZero() || m.clients[guest].finish == 0 || m.clients[host].finish != 0 {
				t.Fatal("ended at first finisher")
			}
			if scenario == "third-racer-leaves" {
				delete(peers, third)
				advance(time.Millisecond)
			}
			finish(host)
			last := uint32(m.clients[host].finish / time.Millisecond)
			for i := 0; i < 7; i++ {
				advance(time.Second)
				send(host, modPoll)
				send(guest, modPoll)
				b := m.packet(guest, now, hostWaypoint{})
				if b[9] != 1 || b[44] == 1 || binary.BigEndian.Uint32(b[40:]) != last {
					t.Fatal("unstable result hold")
				}
			}
			advance(time.Second - time.Nanosecond)
			if m.start.IsZero() {
				t.Fatal("short hold")
			}
			advance(time.Nanosecond)
			if !m.start.IsZero() || m.mask != modParty|modRace {
				t.Fatal("race failed to reset")
			}
			for _, k := range []string{host, guest} {
				c := m.clients[k]
				if !c.joined || c.finish != 0 || c.checkpoint != 0 || c.lap != 0 {
					t.Fatal("party lost or old progress survived")
				}
			}
			send(host, modStart)
			if m.start.IsZero() {
				t.Fatal("rematch failed")
			}
		})
	}
}
