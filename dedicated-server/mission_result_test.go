package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestExplicitResultEpochAndReplay(t *testing.T) {
	now := time.Now()
	host := storyHost{id: 100, epoch: 7, active: true, seen: now, endpoint: "127.0.0.1:123"}
	peer := nativePeer{id: 100, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 123}, seen: now}
	var r hostMissionResult
	s := missionResultSample{id: 100, epoch: 7, seq: 1, candidate: 2, status: 1}
	guest := peer
	guest.id = 9
	if applyMissionResult(&r, host, guest, s, now) {
		t.Fatal("guest accepted")
	}
	wrong := peer
	wrong.address = &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 789}
	if applyMissionResult(&r, host, wrong, s, now) {
		t.Fatal("wrong endpoint accepted")
	}
	host.active = false
	host.epoch = 8
	if !applyMissionResult(&r, host, peer, s, now) {
		t.Fatal("last active attempt lost at teardown")
	}
	if missionResultPacket(r, now)[25] != 1 {
		t.Fatal("missing passed result")
	}
	bad := s
	bad.status = 2
	bad.seq++
	if applyMissionResult(&r, host, peer, bad, now) {
		t.Fatal("conflicting replay accepted")
	}
	if missionResultPacket(r, now.Add(resultTTL))[25] != 0 {
		t.Fatal("expired visible")
	}
	host.seen = now.Add(resultTTL)
	peer.seen = host.seen
	if applyMissionResult(&r, host, peer, s, host.seen) {
		t.Fatal("expired replay resurrected")
	}
	host.active = true
	host.epoch = 9
	syncMissionResult(&r, host)
	if r.status != 0 || applyMissionResult(&r, host, peer, s, host.seen) {
		t.Fatal("old result crossed attempt")
	}
	next := s
	next.epoch = 9
	next.seq = 2
	next.status = 2
	if !applyMissionResult(&r, host, peer, next, host.seen) {
		t.Fatal("new result rejected")
	}
	host.id = 55
	host.active = false
	host.epoch = 10
	syncMissionResult(&r, host)
	if r.status != 0 {
		t.Fatal("old host result retained")
	}
}
func TestMissionResultWireValidation(t *testing.T) {
	b := make([]byte, missionResultSize)
	copy(b, "LLS7UP00")
	binary.BigEndian.PutUint64(b[8:16], 17)
	if _, ok := parseMissionResult(b); !ok {
		t.Fatal("poll rejected")
	}
	b[25] = 1
	if _, ok := parseMissionResult(b); ok {
		t.Fatal("result without epoch/candidate accepted")
	}
	b[24] = 2
	binary.BigEndian.PutUint32(b[16:20], 1)
	binary.BigEndian.PutUint32(b[20:24], 1)
	if _, ok := parseMissionResult(b); !ok {
		t.Fatal("valid result rejected")
	}
	b[31] = 1
	if _, ok := parseMissionResult(b); ok {
		t.Fatal("reserved bytes accepted")
	}
}

func TestTerminalAttemptPersistsAfterPresentationAndResets(t *testing.T) {
	now := time.Now()
	host := storyHost{id: 100, epoch: 7, active: true, seen: now, endpoint: "127.0.0.1:123"}
	peer := nativePeer{id: 100, address: &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 123}, seen: now}
	var r hostMissionResult
	s := missionResultSample{id: 100, epoch: 7, seq: 1, candidate: 2, status: 2}
	if !applyMissionResult(&r, host, peer, s, now) || !missionAttemptTerminal(r, host) {
		t.Fatal("actual failure did not close attempt")
	}
	if packet := missionResultPacketForStory(r, host, now); string(packet[:8]) != "LLS7DN00" || packet[25] != 2 {
		t.Fatal("fresh result lost")
	}
	later := now.Add(resultTTL + time.Second)
	if packet := missionResultPacketForStory(r, host, later); string(packet[:8]) != "LLS7DN01" || packet[25] != 2 {
		t.Fatal("late peer missed terminal barrier")
	}
	if !missionAttemptTerminal(r, host) {
		t.Fatal("UI expiry reopened gameplay")
	}
	host.epoch++
	host.active = false
	syncMissionResult(&r, host)
	if missionAttemptTerminal(r, host) {
		t.Fatal("inactive epoch unexpectedly terminal")
	}
	if packet := missionResultPacketForStory(r, host, later); string(packet[:8]) != "LLS7DN01" || packet[25] != 2 || binary.BigEndian.Uint32(packet[16:20]) != s.epoch {
		t.Fatal("inactive result expiry lost replay barrier")
	}
	host.epoch++
	host.active = true
	syncMissionResult(&r, host)
	if missionAttemptTerminal(r, host) || r.status != 0 {
		t.Fatal("real retry inherited terminal result")
	}
}
