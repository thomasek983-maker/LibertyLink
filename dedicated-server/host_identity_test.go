// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

func TestIdentityProjectionCurrentCut(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 32501}
	h := storyHost{id: 11, epoch: 3, endpoint: addr.String(), seen: now}
	p := nativePeer{id: h.id, address: addr, seen: now}
	s := hostWorldAuthority{owner: h.id, epoch: h.epoch, endpoint: h.endpoint, seen: now, committed: 7, active: map[uint64]WorldEntity{}}
	inc := uint64(77)
	row := func(token, id uint64, model, serial uint32, kind, seat byte) []byte {
		b := make([]byte, hostIdentityRow)
		binary.BigEndian.PutUint64(b, token)
		binary.BigEndian.PutUint64(b[8:], id)
		binary.BigEndian.PutUint32(b[16:], model)
		binary.BigEndian.PutUint32(b[20:], serial)
		b[24], b[25] = kind, seat
		return b
	}
	packet := func(seq uint32, index, chunks byte, rows ...[]byte) []byte {
		b := make([]byte, hostIdentityHeader)
		copy(b, hostIdentityUp)
		binary.BigEndian.PutUint64(b[8:], h.id)
		binary.BigEndian.PutUint64(b[16:], inc)
		binary.BigEndian.PutUint64(b[24:], h.id)
		binary.BigEndian.PutUint32(b[32:], h.epoch)
		binary.BigEndian.PutUint32(b[36:], seq)
		binary.BigEndian.PutUint16(b[40:], uint16(len(rows)))
		b[42], b[43] = index, chunks
		for _, r := range rows {
			b = append(b, r...)
		}
		return b
	}
	add := func(id uint64, kind byte, model uint32) {
		s.active[id] = WorldEntity{ID: id, Owner: h.id, Kind: kind, Model: model, Op: worldSpawn}
	}
	send := func(seq uint32, rows ...[]byte) bool {
		return s.observeIdentity(p, h, packet(seq, 0, 1, rows...), inc, now)
	}
	receive := func() [][]byte { return s.identityPackets(22, inc, h, now) }
	add(100, worldPed, 0x123456)
	add(200, worldVehicle, 0x987654)
	old := row(1, 100, 0x123456, 0, worldPed, 255)
	car := row(2, 200, 0x987654, 0, worldVehicle, 255)
	foreign := p
	foreign.id = 12
	if s.observeIdentity(foreign, h, packet(7, 0, 1, old, car), inc, now) {
		t.Fatal("foreign host")
	}
	if s.observeIdentity(p, h, packet(7, 0, 1, old, car), inc+1, now) {
		t.Fatal("wrong incarnation")
	}
	if !send(7, old, car) || len(receive()) != 1 {
		t.Fatal("current projection missing")
	}
	if s.observeIdentity(p, h, packet(7, 0, 1, old, car), inc, now) {
		t.Fatal("duplicate renewed")
	}
	s.committed = 8
	delete(s.active, 100)
	s.active[201] = WorldEntity{ID: 201, Owner: h.id, Kind: worldVehicle, Flags: worldHostMovingVehicle, Model: 0x987654, Op: worldSpawn}
	delete(s.active, 200)
	// Same car token across distinct projection IDs; occupant must appear in exact seat cut.
	rider := row(1, 201, 0x123456, 8, worldPed, 0)
	newCar := row(2, 201, 0x987654, 0, worldVehicle, 255)
	if !send(8, newCar, rider) || len(receive()) != 0 {
		t.Fatal("unproven seat granted")
	}
	sb := make([]byte, hostSeatRecord)
	binary.BigEndian.PutUint64(sb, 201)
	binary.BigEndian.PutUint32(sb[8:], 8)
	binary.BigEndian.PutUint32(sb[12:], 0x123456)
	s.seats[1] = hostSeats{seq: 8, chunks: 1, first: now}
	s.seats[1].parts[0] = sb
	if len(receive()) != 1 {
		t.Fatal("bound seat and class transition refused")
	}
	// New commit with no person retires the token. Same old token must not revive.
	s.committed = 9
	add(202, worldVehicle, 0x987654)
	delete(s.active, 201)
	if !send(9, row(2, 202, 0x987654, 0, worldVehicle, 255)) || len(receive()) != 1 {
		t.Fatal("withdrawal refused")
	}
	s.committed = 10
	add(101, worldPed, 0x123456)
	if !send(10, row(1, 101, 0x123456, 0, worldPed, 255), row(2, 202, 0x987654, 0, worldVehicle, 255)) || len(receive()) != 0 {
		t.Fatal("retired token revived")
	}
	s.committed = 11
	if !send(11, row(3, 101, 0x123456, 0, worldPed, 255), row(2, 202, 0x987654, 0, worldVehicle, 255)) || len(receive()) != 1 {
		t.Fatal("fresh generation refused")
	}
	// Conflicting duplicate poisons current mapping, not last-wins; rejects stale replay.
	if send(11, row(4, 101, 0x123456, 0, worldPed, 255), row(2, 202, 0x987654, 0, worldVehicle, 255)) || len(receive()) != 0 || send(10, old, car) {
		t.Fatal("conflict/replay")
	}
	if !s.identityPollAllowed(22, now) || s.identityPollAllowed(22, now.Add(time.Millisecond)) || !s.identityPollAllowed(22, now.Add(80*time.Millisecond)) {
		t.Fatal("poll rate")
	}
	// Expired or changed epoch cannot be used even if packets remain cached.
	if len(s.identityPackets(22, inc, h, now.Add(hostWorldLease+time.Millisecond))) != 0 {
		t.Fatal("expired projection")
	}
	h.epoch++
	if len(receive()) != 0 {
		t.Fatal("scope change")
	}
}

func TestIdentityProjectionFragmentsAndScope(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 32502}
	h := storyHost{id: 1, epoch: 3, endpoint: addr.String(), seen: now}
	p := nativePeer{id: h.id, address: addr, seen: now}
	s := hostWorldAuthority{owner: h.id, epoch: h.epoch, endpoint: h.endpoint, seen: now, committed: 21, active: map[uint64]WorldEntity{}}
	inc := uint64(99)
	packet := func(seq uint32, index byte, at time.Time) []byte {
		count := hostIdentityPerPacket
		if index == 1 {
			count = 1
		}
		b := make([]byte, hostIdentityHeader+count*hostIdentityRow)
		copy(b, hostIdentityUp)
		binary.BigEndian.PutUint64(b[8:], h.id)
		binary.BigEndian.PutUint64(b[16:], inc)
		binary.BigEndian.PutUint64(b[24:], h.id)
		binary.BigEndian.PutUint32(b[32:], h.epoch)
		binary.BigEndian.PutUint32(b[36:], seq)
		binary.BigEndian.PutUint16(b[40:], uint16(count))
		b[42], b[43] = index, 2
		for i := 0; i < count; i++ {
			id := uint64(100 + int(index)*hostIdentityPerPacket + i)
			r := b[hostIdentityHeader+i*hostIdentityRow:]
			binary.BigEndian.PutUint64(r, id)
			binary.BigEndian.PutUint64(r[8:], id)
			binary.BigEndian.PutUint32(r[16:], 0x123456)
			r[24], r[25] = worldVehicle, 255
			s.active[id] = WorldEntity{ID: id, Owner: h.id, Kind: worldVehicle, Model: 0x123456, Op: worldSpawn, Seen: at}
		}
		return b
	}
	a, b := packet(21, 0, now), packet(21, 1, now)
	if !s.observeIdentity(p, h, b, inc, now) || len(s.identityPackets(2, inc, h, now)) != 0 {
		t.Fatal("partial reordered roster visible")
	}
	if !s.observeIdentity(p, h, a, inc, now.Add(time.Millisecond)) || len(s.identityPackets(2, inc, h, now.Add(time.Millisecond))) != 2 {
		t.Fatal("complete reordered roster refused")
	}
	s.committed = 22
	a, b = packet(22, 0, now), packet(22, 1, now)
	if !s.observeIdentity(p, h, a, inc, now) || s.observeIdentity(p, h, b, inc, now.Add(hostWorldPendingTTL+time.Millisecond)) || len(s.identityPackets(2, inc, h, now.Add(hostWorldPendingTTL+time.Millisecond))) != 0 {
		t.Fatal("late partial recovered")
	}
	h.epoch++
	s.sync(map[uint64]WorldEntity{}, h, now)
	if len(s.identityPackets(2, inc, h, now)) != 0 || s.observeIdentity(p, h, a, inc, now) {
		t.Fatal("old epoch transferred")
	}
}
