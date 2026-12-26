package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestHostBoundedMissionHits(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 123}
	h := storyHost{id: 100, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	host := nativePeer{id: 100, address: addr, seen: now}
	guest := nativePeer{id: 77, address: &net.UDPAddr{IP: addr.IP, Port: 124}, seen: now}
	copy(guest.data[:], sampleNative(guest.id, 1, 123))
	// sampleNative position may be far away; set the actual observed guest near the actor.
	binary.BigEndian.PutUint32(guest.data[20:24], 0x41200000)
	binary.BigEndian.PutUint32(guest.data[24:28], 0x41700000)
	binary.BigEndian.PutUint32(guest.data[28:32], 0x40800000)
	actors := hostMissionActors{id: h.id, epoch: h.epoch, seen: now, actors: []missionActorRecordBytes{actorRecord(5, 1, 7)}}
	world := map[uint64]WorldEntity{guest.id: {ID: guest.id, Owner: guest.id, Kind: worldPlayer, Op: worldSpawn, Model: 100, Health: 100, Seen: now}}
	var s missionHitState
	event := missionHit{sender: 77, host: 100, epoch: 3, seq: 1, serial: 5, damage: 20, candidate: 1}
	if !validMissionActorRecord(actors.actors[0][:]) {
		t.Fatal("hostile actor extension rejected")
	}
	if !applyMissionHit(&s, h, actors, world, guest, event, now) {
		t.Fatal("bounded actual guest hit rejected")
	}
	pmap := map[string]nativePeer{"g": guest, "h": host}
	poll := missionHit{sender: 100, host: 100, epoch: 3}
	if !hitHostAuthorized(h, host, poll, now) || hitHostAuthorized(h, guest, poll, now) {
		t.Fatal("poll authority broken")
	}
	if pending, ok := nextMissionHit(&s, h, actors, world, pmap, now); !ok || pending != event {
		t.Fatal("host delivery missing")
	}
	if pending, ok := nextMissionHit(&s, h, actors, world, pmap, now); !ok || pending != event {
		t.Fatal("retry not retained")
	}
	if applyMissionHit(&s, h, actors, world, guest, event, now.Add(time.Millisecond*300)) {
		t.Fatal("duplicate sequence accepted")
	}
	wrong := event
	wrong.damage++
	acknowledgeMissionHit(&s, wrong)
	if _, ok := nextMissionHit(&s, h, actors, world, pmap, now); !ok {
		t.Fatal("wrong ack removed event")
	}
	acknowledgeMissionHit(&s, event)
	if _, ok := nextMissionHit(&s, h, actors, world, pmap, now); ok {
		t.Fatal("ack did not retire event")
	}
	event.seq = 2
	actors.actors[0][5] = 3
	if applyMissionHit(&s, h, actors, world, guest, event, now.Add(300*time.Millisecond)) {
		t.Fatal("friendly actor accepted")
	}
	actors.actors[0][5] = 7
	if applyMissionHit(&s, h, actors, world, guest, event, now.Add(600*time.Millisecond)) {
		t.Fatal("previously denied replay accepted")
	}
	event.seq = 3
	bad := guest
	binary.BigEndian.PutUint32(bad.data[20:24], 0x447A0000)
	if applyMissionHit(&s, h, actors, world, bad, event, now.Add(600*time.Millisecond)) {
		t.Fatal("distant attacker accepted")
	}
	event.seq = 4
	event.damage = 41
	if applyMissionHit(&s, h, actors, world, guest, event, now.Add(700*time.Millisecond)) {
		t.Fatal("oversized damage accepted")
	}
	event.seq = 5
	event.damage = 20
	fresh := now.Add(time.Second)
	guest.seen = fresh
	actors.seen = fresh
	w := world[guest.id]
	w.Seen = fresh
	world[guest.id] = w
	if !applyMissionHit(&s, h, actors, world, guest, event, fresh) {
		t.Fatal("new valid hit rejected")
	}
	// Expiry retires the pending delivery even while the mission continues.
	// The guest cannot replay the expired sequence to create fresh damage.
	later := fresh.Add(missionHitTTL)
	syncMissionHits(&s, h, later)
	if s.guests[guest.id].pending.seq != 0 || s.guests[guest.id].seq != event.seq {
		t.Fatal("expired pending hit lost replay watermark")
	}
	guest.seen, actors.seen, w.Seen = later, later, later
	world[guest.id] = w
	if applyMissionHit(&s, h, actors, world, guest, event, later) {
		t.Fatal("expired hit replay accepted")
	}
	event.seq++
	if !applyMissionHit(&s, h, actors, world, guest, event, later) {
		t.Fatal("fresh hit denied after pending expiry")
	}
	h.active = false
	h.epoch++
	syncMissionHits(&s, h, fresh)
	if s.host != 0 || len(s.guests) != 0 {
		t.Fatal("old attempt hit survived mission end")
	}
}
func TestMissionHitWire(t *testing.T) {
	e := missionHit{sender: 1, host: 2, epoch: 1, seq: 5, serial: 42, damage: 20, candidate: 1}
	for _, magic := range []string{"LLS9HIT0", "LLS9EVT0", "LLS9ACK0", "LLS9RCPT"} {
		b := missionHitPacket(magic, e)
		got, ok := parseMissionHit(b, magic)
		if !ok || got != e {
			t.Fatal("wire mismatch", magic)
		}
		b[39] = 1
		if _, ok := parseMissionHit(b, magic); ok {
			t.Fatal("reserved garbage accepted")
		}
	}
	poll := missionHit{sender: 2, host: 2, epoch: 1}
	if _, ok := parseMissionHit(missionHitPacket("LLS9POLL", poll), "LLS9POLL"); !ok {
		t.Fatal("valid poll rejected")
	}
}
