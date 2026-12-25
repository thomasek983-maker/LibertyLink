package main

import "time"

const worldDriverSeatMap uint16 = 0x8000
const driverSeatTTL = time.Second

type driverSeatMap struct {
	kind, serial   uint32
	count, blocked uint8
}

func parseDriverSeatMap(e WorldEntity) (driverSeatMap, bool) {
	m := driverSeatMap{uint32(e.Flags >> 12), e.Target, uint8((e.Flags >> 8) & 15), uint8(e.Flags & 255)}
	if e.Kind != worldPlayer || e.ID != e.Owner || e.State&worldDriverSeatMap == 0 || m.kind == 0 || m.kind > 12 || m.serial == 0 || m.count > 8 {
		return m, false
	}
	mask := uint16(1<<m.count) - 1
	return m, uint16(m.blocked)&^mask == 0
}
func freshDriverSeatMap(e WorldEntity, now time.Time) bool {
	return e.Op != worldDespawn && !e.Seen.IsZero() && !now.Before(e.Seen) && now.Sub(e.Seen) <= driverSeatTTL
}
func availableDriverSeats(owner uint64, kind uint32, peers map[string]nativePeer, world map[uint64]WorldEntity, now time.Time) (driverSeatMap, bool) {
	for _, q := range peers {
		if q.id != owner {
			continue
		}
		qc, qo, qs := vehicle(q.data[:])
		if qc != kind || qo != owner || qs != 0 {
			return driverSeatMap{}, false
		}
		e, ok := world[owner]
		if !ok || !freshDriverSeatMap(e, now) {
			return driverSeatMap{}, false
		}
		m, valid := parseDriverSeatMap(e)
		return m, valid && m.kind == kind
	}
	return driverSeatMap{}, false
}

// Reserve NPC/scripted seats according to the actual registered driver's own
// current metadata. On a vehicle-instance change, require a real on-foot
// packet before the old passenger can claim another seat in that owner's car.
func rejectReservedPassenger(p *nativePeer, peers map[string]nativePeer, world map[uint64]WorldEntity, now time.Time) {
	car, owner, seat := vehicle(p.data[:])
	if car == 0 || seat == 0 {
		p.seatOwner = 0
		p.seatGeneration = 0
		p.seatResetRequired = false
		return
	}
	if p.seatOwner != owner {
		p.seatOwner = owner
		p.seatGeneration = 0
		p.seatResetRequired = false
	}
	if p.seatResetRequired {
		clear(p.data[36:52])
		return
	}
	m, ok := availableDriverSeats(owner, car, peers, world, now)
	if !ok {
		return
	} // legacy owner: existing seat arbitration remains authoritative
	if (p.seatGeneration != 0 && p.seatGeneration != m.serial) || seat > uint32(m.count) || (m.blocked&(1<<(seat-1))) != 0 {
		p.seatResetRequired = true
		clear(p.data[36:52])
		return
	}
	p.seatGeneration = m.serial
}
func clearReservedPassengerClaims(peers map[string]nativePeer, world map[uint64]WorldEntity, now time.Time) {
	for key, p := range peers {
		_, _, seat := vehicle(p.data[:])
		if seat == 0 {
			continue
		}
		rejectReservedPassenger(&p, peers, world, now)
		peers[key] = p
	}
}
