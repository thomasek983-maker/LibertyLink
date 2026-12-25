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
