package main

import "time"

const worldDriverSeatMap uint16 = 0x8000
const driverSeatTTL = time.Second

// Four bits cannot repeat a model hash: 15 means "the model of the pose that
// names the same car". Without LLV2 (instance 0) such a map is never credited.
const seatKindFromPose uint32 = 15

// A driver that names its car (LLV2) gets seats only for exactly that car, so
// another car of the same model never inherits them and early or late metadata
// is simply not valid yet or any more. instance 0: the older model-only rule.
func (m driverSeatMap) describes(car, instance uint32) bool {
	if instance != 0 && m.serial != instance {
		return false
	}
	return m.kind == car || m.kind == seatKindFromPose && car > 0xffff && instance != 0
}

type driverSeatMap struct {
	kind, serial   uint32
	count, blocked uint8
}

func parseDriverSeatMap(e WorldEntity) (driverSeatMap, bool) {
	m := driverSeatMap{uint32(e.Flags >> 12), e.Target, uint8((e.Flags >> 8) & 15), uint8(e.Flags & 255)}
	if e.Kind != worldPlayer || e.ID != e.Owner || e.State&worldDriverSeatMap == 0 || m.kind == 0 || m.kind > 12 && m.kind != seatKindFromPose || m.serial == 0 || m.count > 8 {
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
		if q.held{return driverSeatMap{}, false}
		qc, qo, qs := vehicle(q.data[:])
		if qc != kind || qo != owner || qs != 0 || q.identified && q.instance == 0 {
			return driverSeatMap{}, false
		}
		e, ok := world[owner]
		if !ok || !freshDriverSeatMap(e, now) {
			return driverSeatMap{}, false
		}
		m, valid := parseDriverSeatMap(e)
		return m, valid && m.describes(kind, q.instance)
	}
	return driverSeatMap{}, false
}

// A driver pose transition retires the last observed vehicle-instance proof.
// LLN3 pose and LLW1 metadata have independent sequence spaces: even a newer
// world packet can describe the old vehicle after the driver's exit.
func stripDriverSeatMap(e *WorldEntity) {
	if e.Kind == worldPlayer && e.State&worldDriverSeatMap != 0 {
		e.State &^= worldDriverSeatMap
		e.Flags, e.Target = 0, 0
	}
}

func retireDriverSeatOnPose(p *nativePeer, old nativePeer, world map[uint64]WorldEntity) {
	// A later legacy-format packet cannot erase negotiated identity support for
	// this same peer. An unnamed pose temporarily withholds all seat proof.
	p.identified = p.identified || old.identified
	oldCar, oldOwner, oldSeat := vehicle(old.data[:])
	car, owner, seat := vehicle(p.data[:])
	if oldCar == 0 || oldOwner != p.id || oldSeat != 0 || (car == oldCar && owner == p.id && seat == 0 && p.instance == old.instance) {
		return
	}
	if p.driverSeatSerial != 0 {
		p.driverSeatRetired = true
	}
	if e, ok := world[p.id]; ok && e.Kind == worldPlayer && e.Owner == p.id {
		stripDriverSeatMap(&e)
		world[p.id] = e // Keep original observation time and all non-seat fields.
	}
}

// Only a generation compatible with the peer's current driver pose can be
// published. A delayed retired serial may update non-seat metadata, but never
// reopen a reservation. The publisher increments serial on a real exit or
// vehicle identity change; use the same wrap-safe ordering as pose sequences.
func applyPeerSeatWorldEntity(world map[uint64]WorldEntity, e WorldEntity, p *nativePeer, now time.Time) bool {
	var serial uint32
	if e.Kind == worldPlayer && e.State&worldDriverSeatMap != 0 {
		m, valid := parseDriverSeatMap(e)
		car, owner, seat := vehicle(p.data[:])
		if !valid || e.Op == worldDespawn || p.identified && p.instance == 0 || !m.describes(car, p.instance) || owner != p.id || seat != 0 ||
			(p.instance == 0 && p.driverSeatSerial != 0 && !nativeNewer(m.serial, p.driverSeatSerial) && (p.driverSeatRetired || m.serial != p.driverSeatSerial)) {
			stripDriverSeatMap(&e)
		} else {
			serial = m.serial
		}
	}
	if !applyWorldEntity(world, e, p.id, now) {
		return false
	}
	if serial != 0 {
		p.driverSeatSerial, p.driverSeatRetired = serial, false
	}
	return true
}

// Reserve NPC/scripted seats according to the actual registered driver's own
// current metadata. On a vehicle-instance change, require a real on-foot
// packet before the old passenger can claim another seat in that owner's car.
func namesCar(driver uint64, peers map[string]nativePeer) bool {
	for _, q := range peers {
		if q.id == driver {
			return q.identified && q.instance != 0
		}
	}
	return false
}
func rejectReservedPassenger(p *nativePeer, peers map[string]nativePeer, world map[uint64]WorldEntity, host storyHost, now time.Time) {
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
	// A genuine legacy donor cannot authenticate a nonzero car incarnation.
	// Refuse this claim rather than reserve a seat which native clients cannot
	// attach to the donor's unnamed car. A first-time gen=0 retry remains valid.
	if p.identified && p.instance != 0 {
		for _, donor := range peers {
			if donor.id == owner && !donor.identified {
				p.instance = 0
				clear(p.data[36:52])
				return
			}
		}
	}
	m, ok := availableDriverSeats(owner, car, peers, world, now)
	if !ok {
		// A story host requires current generation/occupancy proof even
		// on a delayed or rejoining passenger packet. Free roam retains
		// compatibility with peers that do not publish the seat extension.
		namedDriver := false
		for _, q := range peers {
			if q.id == owner && q.identified {
				namedDriver = true
				break
			}
		}
		// Once the driver names physical cars, a missing matching map is
		// never evidence that an old same-model passenger can stay seated.
		if namedDriver || host.active && host.id == owner {
			p.seatResetRequired = true
			clear(p.data[36:52])
		}
		return
	}
	// Both name physical cars: the claim must be for the very car the driver is
	// in now. A delayed claim, even the first one from this passenger, for the
	// previous car is refused; the next claim for the right one is not.
	if p.identified && p.instance != m.serial && namesCar(owner, peers) {
		p.instance = 0
		clear(p.data[36:52])
		return
	}
	if (p.seatGeneration != 0 && p.seatGeneration != m.serial) || seat > uint32(m.count) || (m.blocked&(1<<(seat-1))) != 0 {
		p.seatResetRequired = true
		clear(p.data[36:52])
		return
	}
	p.seatGeneration = m.serial
}
func clearReservedPassengerClaims(peers map[string]nativePeer, world map[uint64]WorldEntity, host storyHost, now time.Time) {
	for key, p := range peers {
		if p.held{continue}
		_, _, seat := vehicle(p.data[:])
		if seat == 0 {
			continue
		}
		rejectReservedPassenger(&p, peers, world, host, now)
		peers[key] = p
	}
}
