package main

import (
	"math"
	"net"
	"testing"
	"time"
)

func TestSceneCameraAuthorityAndExpiry(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 123}
	h := storyHost{id: 100, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	host := nativePeer{id: 100, address: addr, seen: now}
	guest := nativePeer{id: 100, address: &net.UDPAddr{IP: addr.IP, Port: 124}, seen: now}
	mission := hostMissionCandidate{id: h.id, epoch: h.epoch, candidate: 1, seen: now}
	sample := sceneCamera{id: 100, epoch: 3, seq: 1, candidate: 1, pose: [7]float32{10, 20, 3, 1, 2, 3, 45}}
	var s sceneCamera
	if applySceneCamera(&s, h, mission, guest, sample, now) {
		t.Fatal("wrong endpoint accepted")
	}
	if !applySceneCamera(&s, h, mission, host, sample, now) {
		t.Fatal("actual host camera refused")
	}
	if applySceneCamera(&s, h, mission, host, sample, now.Add(time.Millisecond*100)) {
		t.Fatal("duplicate revived sample")
	}
	if currentSceneCamera(s, now.Add(time.Second)) {
		t.Fatal("stale camera retained")
	}
	sample.seq = 2
	sample.candidate = 2
	if applySceneCamera(&s, h, mission, host, sample, now) {
		t.Fatal("wrong script accepted")
	}
	sample.seq++ // the mismatched sequence was consumed
	sample.candidate = 0
	sample.pose = [7]float32{}
	if !applySceneCamera(&s, h, mission, host, sample, now) {
		t.Fatal("end rejected")
	}
	h.epoch++
	syncSceneCamera(&s, h)
	if s.id != 0 {
		t.Fatal("old epoch retained")
	}
}
func TestSceneCameraWire(t *testing.T) {
	s := sceneCamera{id: 1, epoch: 2, seq: 3, candidate: 1, pose: [7]float32{10, 20, 3, 1, 2, 3, 45}}
	b := sceneCameraPacket(s, "LLSCUP01")
	got, ok := parseSceneCamera(b, "LLSCUP01")
	if !ok || got != s {
		t.Fatal("wire mismatch")
	}
	s.pose[2] = float32(math.NaN())
	if _, ok := parseSceneCamera(sceneCameraPacket(s, "LLSCUP01"), "LLSCUP01"); ok {
		t.Fatal("NaN accepted")
	}
	s.pose[2] = 1
	s.pose[6] = 200
	if _, ok := parseSceneCamera(sceneCameraPacket(s, "LLSCUP01"), "LLSCUP01"); ok {
		t.Fatal("invalid FOV accepted")
	}
}
