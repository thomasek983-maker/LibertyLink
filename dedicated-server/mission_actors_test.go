package main

import (
	"encoding/binary"
	"math"
	"net"
	"testing"
	"time"
)

func actorRecord(serial uint32, kind, flags byte) missionActorRecordBytes {
	var r missionActorRecordBytes
	binary.BigEndian.PutUint32(r[:4], serial)
	r[4] = kind
	r[5] = flags
	r[6] = 1
	binary.BigEndian.PutUint32(r[8:12], 42)
	binary.BigEndian.PutUint16(r[12:14], 100)
	for i, v := range []float32{10, 15, 4, 0} {
		binary.BigEndian.PutUint32(r[16+i*4:20+i*4], math.Float32bits(v))
	}
	return r
}
func TestMissionActorAuthorityAndLifecycle(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 123}
	h := storyHost{id: 100, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	p := nativePeer{id: 100, address: addr, seen: now}
	var a hostMissionActors
	s := missionActorSample{id: 100, epoch: 3, seq: 7, actors: []missionActorRecordBytes{actorRecord(1, 1, 3), actorRecord(2, 2, 1)}}
	guest := p
	guest.id = 99
	if applyMissionActors(&a, h, hostMissionCandidate{}, guest, s, now) {
		t.Fatal("guest publication accepted")
	}
	wrong := p
	wrong.address = &net.UDPAddr{IP: addr.IP, Port: 124}
	if applyMissionActors(&a, h, hostMissionCandidate{}, wrong, s, now) {
		t.Fatal("wrong endpoint accepted")
	}
	if !applyMissionActors(&a, h, hostMissionCandidate{}, p, s, now) || len(a.actors) != 2 {
		t.Fatal("real host rejected")
	}
	if applyMissionActors(&a, h, hostMissionCandidate{}, p, s, now.Add(time.Second)) {
		t.Fatal("replayed actor snapshot accepted")
	}
	s.seq++
	s.actors = nil
	if !applyMissionActors(&a, h, hostMissionCandidate{}, p, s, now.Add(200*time.Millisecond)) || len(a.actors) != 0 {
		t.Fatal("explicit clear lost")
	}
	s.seq++
	s.actors = []missionActorRecordBytes{actorRecord(1, 1, 3)}
	if !applyMissionActors(&a, h, hostMissionCandidate{}, p, s, now.Add(400*time.Millisecond)) {
		t.Fatal("fresh actor rejected")
	}
	syncMissionActors(&a, h, now.Add(2*time.Second))
	if len(a.actors) != 0 {
		t.Fatal("expired actors retained")
	}
	if applyMissionActors(&a, h, hostMissionCandidate{}, p, s, now.Add(2*time.Second)) {
		t.Fatal("expired replay resurrected")
	}
	h.active = false
	h.epoch++
	syncMissionActors(&a, h, now)
	if a.epoch != 0 {
		t.Fatal("actor state crossed mission end")
	}
}
func TestMissionActorWire(t *testing.T) {
	a := hostMissionActors{id: 1, epoch: 1, revision: 1, actors: []missionActorRecordBytes{actorRecord(1, 1, 3), actorRecord(2, 2, 1)}}
	b := missionActorsPacket(a)
	copy(b, "LLS8UP00")
	if s, ok := parseMissionActors(b); !ok || len(s.actors) != 2 {
		t.Fatal("actor packet rejected")
	}
	binary.BigEndian.PutUint32(b[missionActorHeader+missionActorRecord:missionActorHeader+missionActorRecord+4], 1)
	if _, ok := parseMissionActors(b); ok {
		t.Fatal("duplicate actor serial accepted")
	}
	binary.BigEndian.PutUint32(b[missionActorHeader+missionActorRecord:missionActorHeader+missionActorRecord+4], 2)
	binary.BigEndian.PutUint32(b[missionActorHeader+16:missionActorHeader+20], math.Float32bits(float32(math.NaN())))
	if _, ok := parseMissionActors(b); ok {
		t.Fatal("invalid position accepted")
	}
}
