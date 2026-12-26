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

func taxiFixture(id uint64, seq, epoch, model, generation uint32) []byte {
	b := cargoFixture(id, seq, epoch, model, generation)
	b[9] = 3
	if model != 0 {
		b[9] = 2
	}
	return b
}
func TestVerifiedTaxiExactGenerationAndLegacyCapability(t *testing.T) {
	for _, failure := range []string{"replacement", "clear", "expiry", "reconnect", "success"} {
		t.Run(failure, func(t *testing.T) {
			now := time.Now()
			a, b := "127.0.0.1:1001", "127.0.0.1:1002"
			peers := map[string]nativePeer{a: {id: 1, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1001}, seen: now}, b: {id: 2, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 1002}, seen: now}}
			h := storyHost{id: 1, endpoint: a, epoch: 1, seen: now}
			var m onlineModules
			m.sync(h, peers, now)
			m.mask = modJobs
			m.jobRoute = []modPoint{{0, 0, 0}, {100, 0, 0}}
			pose := func(k string, x float32, model uint32) {
				now = now.Add(100 * time.Millisecond)
				h.seen = now
				q := peers[k]
				q.seq++
				q.seen = now
				binary.BigEndian.PutUint32(q.data[20:24], math.Float32bits(x))
				binary.BigEndian.PutUint32(q.data[36:40], model)
				binary.BigEndian.PutUint64(q.data[40:48], q.id)
				peers[k] = q
				m.pose(k, q, now)
			}
			command := func(k string, action byte) {
				q := peers[k]
				c := m.clients[k]
				r, ok := parseModRequest(modSample(q.id, c.seq+1, h.epoch, action, 0, 0))
				if !ok || !m.apply(h, peers, k, r, now) {
					t.Fatal("command rejected", action)
				}
			}
			proof := func(k string, model, gen uint32) bool {
				q := peers[k]
				claim, ok := parseTaxiProof(taxiFixture(q.id, q.seq, h.epoch, model, gen))
				if !ok {
					t.Fatal("fixture parse")
				}
				return m.applyTaxiProof(h, peers, k, claim, now)
			}
			pose(a, 0, 1)
			command(a, modStartVerifiedTaxi)
			if m.job != nil {
				t.Fatal("unnegotiated host started")
			}
			pose(a, 0, 1)
			if !proof(a, 0, 0) {
				t.Fatal("capability clear rejected")
			}
			if binary.BigEndian.Uint16(m.packet(a, now, hostWaypoint{})[10:12])&modTaxiProofCapability == 0 {
				t.Fatal("capability not advertised")
			}
			if binary.BigEndian.Uint16(m.packet(b, now, hostWaypoint{})[10:12])&modTaxiProofCapability != 0 {
				t.Fatal("legacy recipient capability leaked")
			}
			command(a, modStartVerifiedTaxi)
			if m.job == nil || !m.job.verifiedTaxi || m.packet(a, now, hostWaypoint{})[14] != 3 {
				t.Fatal("verified offer absent")
			}
			pose(b, 0, 8)
			command(b, modAcceptJob)
			if m.job.snapshot().State != jobs.StateOffered {
				t.Fatal("legacy accepted verified")
			}
			pose(b, 0, 8)
			if !proof(b, cargoHash("taxi"), 1) {
				t.Fatal("valid taxi proof rejected")
			}
			if proof(b, cargoHash("taxi"), 1) {
				t.Fatal("replay accepted")
			}
			command(b, modAcceptJob)
			if m.job.snapshot().State != jobs.StateToDestination {
				t.Fatal("verified pickup not accepted")
			}
			if failure == "success" {
				for i := 1; i <= 20; i++ {
					pose(b, float32(i*5), 8)
					if !proof(b, cargoHash("taxi"), 1) {
						t.Fatal("progress proof")
					}
				}
				if m.job.snapshot().State != jobs.StateReadyToComplete {
					t.Fatal("destination missing", m.job.snapshot().State)
				}
				pose(b, 100, 8)
				command(b, modCompleteJob)
				if m.job.snapshot().State != jobs.StateReadyToComplete {
					t.Fatal("completed without exact proof")
				}
				pose(b, 100, 8)
				if !proof(b, cargoHash("taxi"), 1) {
					t.Fatal("completion proof rejected")
				}
				command(b, modCompleteJob)
				if m.job.snapshot().State != jobs.StateCompleted || m.job.snapshot().Score.Total == 0 {
					t.Fatal("completion absent")
				}
				return
			}
			switch failure {
			case "replacement":
				pose(b, 5, 8)
				if !proof(b, cargoHash("taxi"), 2) {
					t.Fatal("replacement proof rejected as packet")
				}
			case "clear":
				pose(b, 5, 8)
				if !proof(b, 0, 0) {
					t.Fatal("clear rejected")
				}
			case "expiry":
				now = now.Add(1100 * time.Millisecond)
				h.seen = now
				q := peers[b]
				q.seen = now
				peers[b] = q
				m.sync(h, peers, now)
			case "reconnect":
				now = now.Add(100 * time.Millisecond)
				h.seen = now
				q := peers[b]
				q.id = 3
				q.seen = now
				peers[b] = q
				m.sync(h, peers, now)
			}
			if m.job.snapshot().State != jobs.StateAborted || m.job.snapshot().Score.Total != 0 {
				t.Fatal("invalid taxi scored", failure, m.job.snapshot().State)
			}
		})
	}
}
func TestTaxiProofParserIsolation(t *testing.T) {
	for _, p := range [][]byte{taxiFixture(1, 1, 1, cargoHash("taxi"), 1), taxiFixture(1, 1, 1, 0, 0)} {
		if _, ok := parseTaxiProof(p); !ok {
			t.Fatal("taxi parser")
		}
		if _, ok := parseCargoProof(p); ok {
			t.Fatal("taxi reused cargo")
		}
	}
	for _, p := range [][]byte{taxiFixture(1, 1, 1, cargoHash("mule"), 1), taxiFixture(1, 1, 1, cargoHash("taxi"), 0), taxiFixture(1, 1, 1, 0, 1)} {
		if _, ok := parseTaxiProof(p); ok {
			t.Fatal("invalid taxi accepted")
		}
	}
}
