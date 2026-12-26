package main

import (
	"encoding/binary"
	"math"
	"net"
	"testing"
	"time"
)

func TestMissionRouteAuthority(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	peer := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	r := hostMissionRoute{}
	s := routeSample{id: 1, epoch: 3, seq: 1, present: true, xyz: [3]float32{10, 20, 3}}
	if !applyMissionRoute(&r, h, peer, s, now) || !r.present {
		t.Fatal("host rejected")
	}
	guest := peer
	guest.address = &net.UDPAddr{IP: addr.IP, Port: 23456}
	s.seq = 2
	if applyMissionRoute(&r, h, guest, s, now.Add(time.Second)) {
		t.Fatal("wrong endpoint accepted")
	}
	s.seq = 1
	if applyMissionRoute(&r, h, peer, s, now.Add(time.Second)) {
		t.Fatal("duplicate accepted")
	}
	s.seq = 2
	s.epoch = 2
	if applyMissionRoute(&r, h, peer, s, now.Add(time.Second)) {
		t.Fatal("wrong epoch accepted")
	}
	s.epoch = 3
	syncMissionRoute(&r, h, now.Add(4*time.Second))
	if r.present || r.revision != 2 {
		t.Fatal("TTL did not clear")
	}
	h.active = false
	syncMissionRoute(&r, h, now)
	if r.id != 0 {
		t.Fatal("mission end not cleared")
	}
	b := make([]byte, 40)
	copy(b, "LLS6UP00")
	binary.BigEndian.PutUint64(b[8:16], 1)
	binary.BigEndian.PutUint32(b[16:20], 3)
	b[24] = 1
	binary.BigEndian.PutUint32(b[28:32], math.Float32bits(float32(math.Inf(1))))
	if _, ok := parseMissionRoute(b); ok {
		t.Fatal("nonfinite coordinate accepted")
	}
}

func TestVerifiedMissionRouteCandidateLifecycle(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	peer := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	m := hostMissionCandidate{id: 1, epoch: 3, candidate: 1, revision: 7, seen: now}
	r := hostMissionRoute{}
	s := routeSample{id: 1, epoch: 3, seq: 1, present: true, verified: true, candidate: 1, candidateRevision: 7, xyz: [3]float32{10, 20, 3}}
	if !applyVerifiedMissionRoute(&r, h, m, peer, s, now) || !r.present {
		t.Fatal("verified host route rejected")
	}
	b := verifiedMissionRoutePacket(r)
	if len(b) != 44 || string(b[:8]) != "LLS6DN01" || b[24] != 1 || b[25] != 1 || binary.BigEndian.Uint32(b[40:]) != 7 {
		t.Fatal("candidate/revision missing")
	}
	copy(b, "LLS6UP01")
	if parsed, ok := parseMissionRoute(b); !ok || !parsed.verified || parsed.candidateRevision != 7 {
		t.Fatal("roundtrip failed")
	}
	b[43] = 0
	if _, ok := parseMissionRoute(b); ok {
		t.Fatal("zero candidate revision accepted")
	}
	tick := func() { now = now.Add(500 * time.Millisecond); h.seen = now; peer.seen = now; m.seen = now }
	tick()
	m.candidate = 2
	m.revision = 8
	syncVerifiedMissionRoute(&r, h, m, now)
	if r.present || r.revision != 2 || r.seq != 1 {
		t.Fatal("candidate change did not withdraw preserving watermark")
	}
	tick()
	m.candidate = 1
	m.revision = 9
	s.seq = 2
	if applyVerifiedMissionRoute(&r, h, m, peer, s, now) || r.present || r.seq != 2 {
		t.Fatal("delayed prior revision revived after A-B-A")
	}
	tick()
	s.seq = 3
	s.candidateRevision = 9
	if !applyVerifiedMissionRoute(&r, h, m, peer, s, now) || !r.present {
		t.Fatal("fresh exact revision rejected")
	}
	legacy := s
	legacy.verified = false
	legacy.candidate = 0
	legacy.candidateRevision = 0
	legacy.seq = 4
	tick()
	if applyVerifiedMissionRoute(&r, h, m, peer, legacy, now) || !r.present || !r.verified {
		t.Fatal("legacy downgrade accepted")
	}
	guest := peer
	guest.address = &net.UDPAddr{IP: addr.IP, Port: 23456}
	s.seq = 4
	if applyVerifiedMissionRoute(&r, h, m, guest, s, now) {
		t.Fatal("guest update accepted")
	}
	// New guest never receives unbound legacy data, while old guest compatibility remains.
	old := hostMissionRoute{}
	if !applyMissionRoute(&old, h, peer, legacy, now) {
		t.Fatal("legacy host rejected")
	}
	if missionRoutePacket(old)[24] != 1 || verifiedMissionRoutePacket(old)[24] != 0 {
		t.Fatal("unbound route incorrectly promoted")
	}
	tick()
	m.candidate = 0
	m.revision = 10
	syncVerifiedMissionRoute(&r, h, m, now)
	if r.present || verifiedMissionRoutePacket(r)[24] != 0 {
		t.Fatal("ambiguous candidate not cleared")
	}
}
