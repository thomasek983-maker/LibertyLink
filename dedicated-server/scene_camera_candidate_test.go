package main

import (
	"net"
	"testing"
	"time"
)

func TestSceneCameraCandidateWithdrawalKeepsSequence(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 123}
	h := storyHost{id: 100, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	p := nativePeer{id: h.id, address: addr, seen: now}
	m := hostMissionCandidate{id: h.id, epoch: h.epoch, seen: now, candidate: 1}
	cam := sceneCamera{id: h.id, epoch: h.epoch, seq: 1, candidate: 1, pose: [7]float32{10, 20, 3, 0, 0, 0, 45}}
	var s sceneCamera
	if !applySceneCamera(&s, h, m, p, cam, now) {
		t.Fatal("valid initial camera rejected")
	}
	first := s.seen
	now = now.Add(270 * time.Millisecond)
	m.candidate = 0
	m.seen = now
	syncSceneCameraCandidate(&s, h, m, now)
	if s.candidate != 0 || s.pose != ([7]float32{}) || s.seq != 1 || s.seen != first {
		t.Fatal("withdrawal changed sequence/time or retained pose")
	}
	now = now.Add(270 * time.Millisecond)
	m.candidate = 1
	m.seen = now
	h.seen = now
	p.seen = now
	syncSceneCameraCandidate(&s, h, m, now)
	if s.candidate != 0 || applySceneCamera(&s, h, m, p, cam, now) {
		t.Fatal("same-candidate return revived old sample")
	}
	bad := cam
	bad.seq = 2
	bad.candidate = 2
	if applySceneCamera(&s, h, m, p, bad, now) || s.seq != 2 || s.seen != first {
		t.Fatal("mismatch not consumed or refreshed time")
	}
	m.candidate = 2
	if applySceneCamera(&s, h, m, p, bad, now) {
		t.Fatal("consumed mismatch replayed after candidate change")
	}
	bad.seq = 3
	if !applySceneCamera(&s, h, m, p, bad, now) || s.candidate != 2 {
		t.Fatal("fresh valid candidate sample rejected")
	}
	later := now.Add(1600 * time.Millisecond)
	h.seen = later
	p.seen = later
	syncSceneCameraCandidate(&s, h, m, later)
	if s.candidate != 0 || s.seq != 3 {
		t.Fatal("expired candidate retained pose or lost watermark")
	}
}
