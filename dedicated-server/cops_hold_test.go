// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"testing"
	"time"
)

// The relay runs copsPose after every accepted LLN3 sample, including spectators.
// Reproduce asynchronous packet delivery with a deterministic server clock.
func TestCopsHoldRequiresBothParticipants(t *testing.T) {
	for _, silent := range []string{"runner", "police"} {
		for _, scenario := range []string{"one-sided", "spectator", "hidden-gap", "boundary"} {
			t.Run(silent+"/"+scenario, func(t *testing.T) {
				start := time.Unix(1700000000, 0)
				m := onlineModules{cops: true, start: start, mask: modCops,
					copsPlayers: map[string]bool{"police": true, "runner": true},
					clients:     map[string]modClient{"police": {id: 1, role: 1}, "runner": {id: 2, role: 2}}}
				peers := map[string]nativePeer{"police": {id: 1}, "runner": {id: 2}, "spectator": {id: 3}}
				other := "police"
				if silent == other {
					other = "runner"
				}
				sample := func(ms int, keys ...string) {
					t.Helper()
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
						t.Fatalf("capture=%v, expected %v", m.clients["runner"].captured, want)
					}
				}
				for ms := 0; ms <= 1600; ms += 200 {
					sample(ms, other, silent)
				}
				check(false)
				switch scenario {
				case "hidden-gap":
					// No packet arrives while the old pose is stale. A fresh sample from
					// the missing player must not conceal a gap over 500 ms.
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
