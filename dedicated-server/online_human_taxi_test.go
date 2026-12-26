// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"libertylink/dedicated-server/jobs"
	"math"
	"net"
	"testing"
	"time"
)

func TestHumanTaxiDualSeatProof(t *testing.T) {
	for _, caseName := range []string{"success", "replacement", "departure", "disconnect", "expiry"} {
		t.Run(caseName, func(t *testing.T) {
			now := time.Now()
			a, b := "127.0.0.1:1001", "127.0.0.1:1002"
			peers := map[string]nativePeer{a: {id: 1, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}, seen: now}, b: {id: 2, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1002}, seen: now}}
			world := map[uint64]WorldEntity{}
			h := storyHost{id: 1, endpoint: a, epoch: 1, seen: now}
			var m onlineModules
			m.sync(h, peers, now)
			m.mask = modJobs
			m.jobRoute = []modPoint{{0, 0, 0}, {100, 0, 0}}
			pose := func(k string, x float32, car uint32, owner uint64, seat uint32) {
				q := peers[k]
				q.seq++
				q.seen = now
				binary.BigEndian.PutUint32(q.data[20:24], math.Float32bits(x))
				binary.BigEndian.PutUint32(q.data[36:40], car)
				binary.BigEndian.PutUint64(q.data[40:48], owner)
				binary.BigEndian.PutUint32(q.data[48:52], seat)
				q.seatOwner = 0
				q.seatGeneration = 0
				if seat != 0 {
					q.seatOwner = owner
					q.seatGeneration = 7
				}
				peers[k] = q
				m.pose(k, q, now)
			}
			advance := func() { now = now.Add(100 * time.Millisecond); h.seen = now }
			carProof := func(gen uint32) {
				q := peers[a]
				p, _ := parseTaxiProof(taxiFixture(q.id, q.seq, h.epoch, cargoHash("taxi"), gen))
				if !m.applyTaxiProof(h, peers, a, p, now) {
					t.Fatal("taxi proof")
				}
			}
			command := func(key string, action byte) {
				q := peers[key]
				r, ok := parseModRequest(modSample(q.id, m.clients[key].seq+1, h.epoch, action, 0, 0))
				if !ok || !m.apply(h, peers, key, r, now) {
					t.Fatal("command", action)
				}
			}
			sendProof := func(k string, phase byte) bool {
				q := humanTaxiProof{id: peers[k].id, seq: peers[k].seq, epoch: h.epoch, phase: phase}
				if phase != 0 {
					q.token = m.job.token
					q.driver = 1
					q.passenger = 2
					q.seat = 1
					q.seatMap = 7
					if k == a {
						q.role = 1
						q.taxiGen = 1
					} else {
						q.role = 2
					}
				}
				return m.applyHumanTaxiProof(h, peers, world, k, q, now)
			}
			worldMap := func() {
				world[1] = WorldEntity{ID: 1, Owner: 1, Kind: worldPlayer, Op: worldSpawn, Model: 100, State: worldDriverSeatMap, Flags: 8<<12 | 3<<8, Target: 7, Seen: now}
			}
			advance()
			pose(a, 0, 8, 1, 0)
			pose(b, 0, 0, 0, 0)
			carProof(1)
			if !sendProof(a, 0) || !sendProof(b, 0) {
				t.Fatal("capability")
			}
			command(a, modStartHumanTaxi)
			if m.job == nil || !m.job.humanTaxi {
				t.Fatal("offer")
			}
			advance()
			pose(a, 0, 8, 1, 0)
			carProof(1)
			if !sendProof(a, 0) {
				t.Fatal("driver capability")
			}
			command(a, modAcceptJob)
			if m.job.snapshot().State != jobs.StateToPickup {
				t.Fatal("position alone advanced pickup")
			}
			pose(b, 0, 0, 0, 0)
			if !sendProof(b, 0) {
				t.Fatal("passenger capability")
			}
			command(b, modJoinHumanTaxi)
			if m.job.passengerID != 2 {
				t.Fatal("passenger not joined")
			}
			advance()
			pose(a, 0, 8, 1, 0)
			pose(b, 0, 8, 1, 1)
			carProof(1)
			worldMap()
			if !sendProof(a, 1) {
				t.Fatal("driver witness")
			}
			if m.job.snapshot().State != jobs.StateToPickup {
				t.Fatal("one-sided witness advanced")
			}
			bad := humanTaxiProof{id: 2, seq: peers[b].seq, epoch: 1, phase: 1, role: 2, seat: 1, token: m.job.token, driver: 1, passenger: 2, seatMap: 9}
			if m.applyHumanTaxiProof(h, peers, world, b, bad, now) {
				t.Fatal("wrong seat map")
			}
			bad.seatMap = 7
			bad.seq--
			if m.applyHumanTaxiProof(h, peers, world, b, bad, now) {
				t.Fatal("stale seq")
			}
			bad.seq++
			bad.token++
			if m.applyHumanTaxiProof(h, peers, world, b, bad, now) {
				t.Fatal("wrong token")
			}
			if !sendProof(b, 1) || m.job.snapshot().State != jobs.StateToDestination {
				t.Fatal("both witnesses did not advance")
			}
			if sendProof(b, 1) {
				t.Fatal("replay")
			}
			switch caseName {
			case "replacement":
				advance()
				pose(a, 5, 8, 1, 0)
				carProof(2)
			case "departure":
				advance()
				pose(b, 5, 0, 0, 0)
			case "disconnect":
				advance()
				delete(peers, b)
				m.sync(h, peers, now)
			case "expiry":
				now = now.Add(1100 * time.Millisecond)
				h.seen = now
				for k, q := range peers {
					q.seen = now
					peers[k] = q
				}
				m.sync(h, peers, now)
			case "success":
				for i := 1; i <= 20; i++ {
					advance()
					pose(a, float32(i*5), 8, 1, 0)
					pose(b, float32(i*5), 8, 1, 1)
					carProof(1)
					worldMap()
					if !sendProof(a, 1) || !sendProof(b, 1) {
						t.Fatal("transit witness")
					}
				}
				if m.job.snapshot().State != jobs.StateToDestination {
					t.Fatal("destination without exit proof advanced")
				}
				advance()
				pose(a, 100, 8, 1, 0)
				pose(b, 100, 0, 0, 0)
				carProof(1)
				worldMap()
				if !sendProof(a, 2) || m.job.snapshot().State != jobs.StateToDestination {
					t.Fatal("one sided exit")
				}
				if !sendProof(b, 2) || m.job.snapshot().State != jobs.StateReadyToComplete {
					t.Fatal("dual exit did not advance", m.job.snapshot().State)
				}
				command(a, modCompleteJob)
				if m.job.snapshot().State != jobs.StateCompleted || m.job.snapshot().Score.Total == 0 {
					t.Fatal("completion")
				}
				return
			}
			if m.job.snapshot().State != jobs.StateAborted || m.job.snapshot().Score.Total != 0 {
				t.Fatal("invalid passenger scored", caseName, m.job.snapshot().State)
			}
		})
	}
}
