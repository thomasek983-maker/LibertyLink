// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"net"
	"testing"
	"time"
)

// Occupants are only ever repeated for the exact cut they were read in.
func TestHostSeatsBelongToOneCut(t *testing.T) {
	now := time.Now()
	host := &net.UDPAddr{IP: net.IPv4(192, 168, 1, 2), Port: 5000}
	h := storyHost{id: 1, epoch: 3, seen: now, endpoint: host.String()}
	p := nativePeer{id: 1, address: host, seen: now}
	s := hostWorldAuthority{owner: 1, epoch: 3, endpoint: host.String(), seen: now, committed: 9, flags: hostWorldAll,
		active: map[uint64]WorldEntity{50: {ID: 50, Kind: worldVehicle}, 60: {ID: 60, Kind: worldPed}}}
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
			binary.BigEndian.PutUint32(r[8:], uint32(i+1))
			binary.BigEndian.PutUint32(r[12:], 0x123456)
		}
		return b
	}
	guest := func() int { return len(s.seatPackets(2, 77, h, now)) }
	other := p
	other.id = 2
	if s.observeSeats(other, h, packet(9, 0, 1, 50), 77, now) || s.observeSeats(p, h, packet(9, 0, 1, 50), 78, now) || s.observeSeats(p, h, packet(9, 1, 1, 50), 77, now) {
		t.Fatal("foreign sender, incarnation or bad chunk accepted")
	}
	if !s.observeSeats(p, h, packet(9, 0, 2, 50), 77, now) || guest() != 0 {
		t.Fatal("half a roster repeated")
	}
	if !s.observeSeats(p, h, packet(9, 1, 2), 77, now) || guest() != 2 {
		t.Fatal("complete roster missing")
	}
	// The next cut's roster is early: the committed one is still answered.
	if !s.observeSeats(p, h, packet(10, 0, 1, 51), 77, now) || guest() != 2 {
		t.Fatal("early roster replaced the current one")
	}
	s.committed = 10
	if guest() != 0 {
		t.Fatal("a vehicle outside the cut was named")
	}
	s.active[51] = WorldEntity{ID: 51, Kind: worldVehicle}
	if guest() != 1 || s.observeSeats(p, h, packet(9, 0, 1, 50), 77, now) {
		t.Fatal("current roster missing or old one accepted")
	}
	s.committed = 11
	if guest() != 0 || len(s.seatPackets(1, 77, h, now)) != 0 {
		t.Fatal("old roster or the host itself answered")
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
	for _, r := range [][]byte{record(50, 1, 0x20000, 8, 0), record(50, 0, 0, 1, 1), record(50, 0, 0, 3, 2), record(50, 0, 0, 15, 2)} {
		if !validHostSeat(r) {
			t.Fatal("valid seat refused", r)
		}
	}
	for _, r := range [][]byte{record(50, 0, 0, 1, 0), record(50, 1, 0x20000, 1, 1), record(50, 0, 0, 0, 1), record(50, 0, 0, 15, 1), record(50, 0, 0, 0, 2), record(50, 0, 0, 1, 3), record(0, 1, 0x20000, 1, 0)} {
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
