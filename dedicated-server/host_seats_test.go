// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

// Occupants are only repeated for the exact cut with canonical, unique seats.
func TestHostSeatsBelongToOneCut(t *testing.T) {
	now := time.Now()
	host := &net.UDPAddr{IP: net.IPv4(192, 168, 1, 2), Port: 5000}
	h := storyHost{id: 1, epoch: 3, seen: now, endpoint: host.String()}
	p := nativePeer{id: 1, address: host, seen: now}
	s := hostWorldAuthority{owner: 1, epoch: 3, endpoint: host.String(), seen: now, committed: 9, flags: hostWorldAll, active: map[uint64]WorldEntity{}}
	add := func(id uint64) {
		s.active[id] = WorldEntity{ID: id, Owner: 1, Kind: worldVehicle, Op: worldSpawn, Flags: worldHostMovingVehicle, Model: 0x123456}
	}
	first := make([]uint64, hostSeatPerPacket)
	for i := range first {
		first[i] = uint64(50 + i)
		add(first[i])
	}
	add(200)
	packet := func(seq uint32, index, chunks byte, vehicles ...uint64) []byte {
		b := make([]byte, hostSeatUpHeader+len(vehicles)*hostSeatRecord)
		copy(b, hostSeatsUp)
		binary.BigEndian.PutUint64(b[8:], 1)
		binary.BigEndian.PutUint64(b[16:], 77)
		binary.BigEndian.PutUint32(b[24:], 3)
		binary.BigEndian.PutUint32(b[28:], seq)
		binary.BigEndian.PutUint16(b[32:], uint16(len(vehicles)))
		b[34], b[35] = index, chunks
		for i, v := range vehicles {
			r := b[hostSeatUpHeader+i*hostSeatRecord:]
			binary.BigEndian.PutUint64(r, v)
			binary.BigEndian.PutUint32(r[8:], uint32(v))
			binary.BigEndian.PutUint32(r[12:], 0x123456)
		}
		return b
	}
	guest := func() int { return len(s.seatPackets(2, 77, h, now)) }
	other := p
	other.id = 2
	if s.observeSeats(other, h, packet(9, 0, 1, 50), 77, now) || s.observeSeats(p, h, packet(9, 0, 1, 50), 78, now) || s.observeSeats(p, h, packet(9, 1, 1, 50), 77, now) || s.observeSeats(p, h, packet(9, 0, 2, 50), 77, now) {
		t.Fatal("foreign sender or noncanonical chunk")
	}
	part := packet(9, 0, 2, first...)
	if !s.observeSeats(p, h, part, 77, now) || guest() != 0 || s.observeSeats(p, h, part, 77, now) {
		t.Fatal("partial or duplicate")
	}
	if !s.observeSeats(p, h, packet(9, 1, 2, 200), 77, now) || guest() != 2 {
		t.Fatal("complete canonical roster missing")
	}
	// Conflicting duplicate poisons current observation, never last-wins.
	conflict := append([]byte(nil), part...)
	binary.BigEndian.PutUint32(conflict[hostSeatUpHeader+12:hostSeatUpHeader+16], 0x123457)
	if s.observeSeats(p, h, conflict, 77, now) || guest() != 0 {
		t.Fatal("conflicting duplicate retained authority")
	}
	if !s.observeSeats(p, h, packet(10, 0, 1, 201), 77, now) {
		t.Fatal("early new roster")
	}
	s.committed = 10
	if guest() != 0 {
		t.Fatal("vehicle outside current cut named")
	}
	add(201)
	if guest() != 1 {
		t.Fatal("current valid roster missing")
	}
	if !s.observeSeats(p, h, packet(11, 0, 1, 50, 50), 77, now) {
		t.Fatal("structural packet")
	}
	s.committed = 11
	if guest() != 0 {
		t.Fatal("duplicate vehicle seat forwarded")
	}
	dup := packet(12, 0, 1, 50, 51)
	binary.BigEndian.PutUint32(dup[hostSeatUpHeader+hostSeatRecord+8:], 50)
	if !s.observeSeats(p, h, dup, 77, now) {
		t.Fatal("structural duplicate person")
	}
	s.committed = 12
	if guest() != 0 {
		t.Fatal("same person in two cars forwarded")
	}
	if !s.observeSeats(p, h, packet(13, 0, 1, 51), 77, now) {
		t.Fatal("parked fixture")
	}
	s.committed = 13
	e := s.active[51]
	e.Flags = 0
	s.active[51] = e
	if guest() != 0 {
		t.Fatal("parked car roster forwarded")
	}
	if !s.observeSeats(p, h, packet(14, 0, 2, first...), 77, now) || s.observeSeats(p, h, packet(14, 1, 2, 200), 77, now.Add(hostWorldPendingTTL+time.Millisecond)) {
		t.Fatal("late partial recovered")
	}
	s.committed = 14
	if guest() != 0 {
		t.Fatal("expired partial roster forwarded")
	}
	if s.observeSeats(p, h, packet(9, 0, 1, 50), 77, now) || len(s.seatPackets(1, 77, h, now)) != 0 {
		t.Fatal("old or self accepted")
	}
	// Four kinds of seat, and nothing contradictory.
	record := func(vehicle uint64, serial, model uint32, seat, state byte) []byte {
		r := make([]byte, hostSeatRecord)
		binary.BigEndian.PutUint64(r, vehicle)
		binary.BigEndian.PutUint32(r[8:], serial)
		binary.BigEndian.PutUint32(r[12:], model)
		r[16], r[17] = seat, state
		return r
	}
	for _, r := range [][]byte{record(50, 1, 0x20000, 8, 0), record(50, 0, 0, 1, 1), record(50, 0, 0, 3, 2), record(50, 0, 0, 15, 2), record(50, 0, 0, 15, 3)} {
		if !validHostSeat(r) {
			t.Fatal("valid seat refused", r)
		}
	}
	for _, r := range [][]byte{record(50, 0, 0, 1, 0), record(50, 1, 0x20000, 1, 1), record(50, 0, 0, 0, 1), record(50, 0, 0, 15, 1), record(50, 0, 0, 0, 2), record(50, 0, 0, 1, 3), record(50, 1, 0x20000, 15, 3), record(50, 0, 0, 15, 4), record(0, 1, 0x20000, 1, 0)} {
		if validHostSeat(r) {
			t.Fatal("contradictory seat accepted", r)
		}
	}
	roster := func(seq uint32, records ...[]byte) []byte {
		b := packet(seq, 0, 1)
		binary.BigEndian.PutUint16(b[32:], uint16(len(records)))
		for _, r := range records {
			b = append(b, r...)
		}
		return b
	}
	for _, id := range []uint64{50, 51} {
		s.active[id] = WorldEntity{ID: id, Owner: 1, Kind: worldVehicle, Op: worldSpawn, Flags: worldHostMovingVehicle}
	}
	for i, c := range []struct {
		ok      bool
		records [][]byte
	}{{true, [][]byte{record(50, 1, 0x20000, 0, 0), record(50, 2, 0x20000, 1, 0), record(51, 0, 0, 15, 2)}},
		{false, [][]byte{record(50, 1, 0x20000, 1, 0), record(50, 2, 0x20000, 1, 0)}},
		{false, [][]byte{record(50, 1, 0x20000, 1, 0), record(51, 1, 0x20000, 1, 0)}}} {
		seq := uint32(20 + i)
		if !s.observeSeats(p, h, roster(seq, c.records...), 77, now) {
			t.Fatal("roster refused")
		}
		s.committed = seq
		if (guest() == 1) != c.ok {
			t.Fatal("two people in a seat or one person in two", i)
		}
	}
}
