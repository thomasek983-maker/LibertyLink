package main

import (
	"net"
	"testing"
	"time"
)

// A fresh guest asks for the current full snapshot, not an earlier candidate's
// actor payload. Authority remains the same host/epoch and sequence watermark.
func TestCandidateTransitionRetiresOldObjectiveSnapshot(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 123}
	h := storyHost{id: 100, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	p := nativePeer{id: h.id, address: addr, seen: now}
	var a hostMissionActors
	var m hostMissionCandidate
	setCandidate := func(seq uint32, candidate byte) {
		h.seen = now
		p.seen = now
		if !applyMissionCandidate(&m, h, p, missionCandidateSample{id: h.id, epoch: h.epoch, seq: seq, candidate: candidate}, now) {
			t.Fatal("host candidate denied")
		}
		syncMissionActorCandidate(&a, h, m, now)
	}
	setCandidate(1, 1)
	s := missionActorSample{id: h.id, epoch: h.epoch, seq: 1, actors: []missionActorRecordBytes{actorRecord(17, 1, 7)}}
	if !applyMissionActors(&a, h, m, p, s, now) {
		t.Fatal("initial actor denied")
	}
	firstRev := a.revision
	now = now.Add(300 * time.Millisecond)
	setCandidate(2, 2)
	if missionActorsPacket(a)[24] != 0 || a.sequence != 1 || a.revision <= firstRev {
		t.Fatal("old objective still visible to late joiner or lost watermark")
	}
	s.seq = 2
	if applyMissionActors(&a, h, m, p, s, now) || a.sequence != 2 || len(a.actors) != 0 {
		t.Fatal("old-candidate delayed packet accepted or not consumed")
	}
	next := s
	next.seq = 3
	next.actors = []missionActorRecordBytes{actorRecord(18, 1, 7)}
	next.actors[0][6] = 2
	if !applyMissionActors(&a, h, m, p, next, now) || missionActorsPacket(a)[24] != 1 {
		t.Fatal("current matching candidate denied")
	}
	early := s
	early.seq = 4
	if applyMissionActors(&a, h, m, p, early, now.Add(25*time.Millisecond)) || a.sequence != 4 {
		t.Fatal("rate-limited mismatched sequence not consumed")
	}
	now = now.Add(300 * time.Millisecond)
	setCandidate(3, 0)
	if len(a.actors) != 0 || a.sequence != 4 {
		t.Fatal("explicit unknown candidate retained prior state")
	}
	s.seq = 5
	if applyMissionActors(&a, h, m, p, s, now) || a.sequence != 5 {
		t.Fatal("ambiguous candidate allowed stale actor")
	}
	now = now.Add(300 * time.Millisecond)
	setCandidate(4, 1)
	if applyMissionActors(&a, h, m, p, s, now) {
		t.Fatal("candidate recovery replayed consumed actor packet")
	}
	s.seq = 6
	if !applyMissionActors(&a, h, m, p, s, now) {
		t.Fatal("fresh actor observation after candidate recovery rejected")
	}
	// LLS3 TTL withdrawal should clear even if a stale actor sender keeps sending.
	now = now.Add(nativeTTL + time.Millisecond)
	h.seen = now
	p.seen = now
	syncMissionCandidate(&m, h, now)
	syncMissionActorCandidate(&a, h, m, now)
	s.seq = 7
	if applyMissionActors(&a, h, m, p, s, now) || len(a.actors) != 0 {
		t.Fatal("expired candidate accepted actors")
	}
	// Old peers who never published LLS3 retain the original actor protocol.
	var legacy hostMissionActors
	if !applyMissionActors(&legacy, h, hostMissionCandidate{}, p, s, now) {
		t.Fatal("legacy actor-only host denied")
	}
}
