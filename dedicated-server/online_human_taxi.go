// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"libertylink/dedicated-server/jobs"
	"math"
	"time"
)

const humanTaxiSize = 56

type humanTaxiProof struct {
	id, driver, passenger               uint64
	seq, epoch, token, seatMap, taxiGen uint32
	phase, role, seat                   byte
	seen                                time.Time
}

func parseHumanTaxiProof(b []byte) (humanTaxiProof, bool) {
	var q humanTaxiProof
	if len(b) != humanTaxiSize || string(b[:8]) != "LLJ2UP00" || b[8] != 1 {
		return q, false
	}
	q.phase = b[9]
	q.role = b[10]
	q.seat = b[11]
	q.id = binary.BigEndian.Uint64(b[12:20])
	q.seq = binary.BigEndian.Uint32(b[20:24])
	q.epoch = binary.BigEndian.Uint32(b[24:28])
	q.token = binary.BigEndian.Uint32(b[28:32])
	q.driver = binary.BigEndian.Uint64(b[32:40])
	q.passenger = binary.BigEndian.Uint64(b[40:48])
	q.seatMap = binary.BigEndian.Uint32(b[48:52])
	q.taxiGen = binary.BigEndian.Uint32(b[52:56])
	if q.id == 0 || q.seq == 0 || q.epoch == 0 {
		return q, false
	}
	if q.phase == 0 {
		return q, q.role == 0 && q.seat == 0 && q.token == 0 && q.driver == 0 && q.passenger == 0 && q.seatMap == 0 && q.taxiGen == 0
	}
	return q, (q.phase == 1 || q.phase == 2) && q.seat >= 1 && q.seat <= 8 && q.token != 0 && q.driver != 0 && q.passenger != 0 && q.driver != q.passenger && q.seatMap != 0 && ((q.role == 1 && q.id == q.driver && q.taxiGen != 0) || (q.role == 2 && q.id == q.passenger && q.taxiGen == 0))
}
func (m *onlineModules) humanCapability(key string, p nativePeer, now time.Time) bool {
	q, ok := m.humanTaxiProofs[key]
	return ok && q.id == p.id && q.epoch == m.epoch && q.seq == p.seq && !q.seen.IsZero() && !now.Before(q.seen) && now.Sub(q.seen) <= cargoProofFresh
}
func humanCurrent(q humanTaxiProof, p nativePeer, now time.Time) bool {
	return q.id == p.id && q.seq == p.seq && !q.seen.IsZero() && !p.seen.IsZero() && !now.Before(p.seen) && now.Sub(p.seen) <= cargoProofFresh && !now.Before(q.seen) && now.Sub(q.seen) <= cargoProofFresh
}
func (m *onlineModules) currentHumanTaxiPair(peers map[string]nativePeer, now time.Time, phase byte) bool {
	j := m.job
	if j == nil || !j.humanTaxi || j.passenger == "" {
		return false
	}
	d, ok := peers[j.driver]
	p, ok2 := peers[j.passenger]
	a, ok3 := m.humanTaxiProofs[j.driver]
	b, ok4 := m.humanTaxiProofs[j.passenger]
	if !ok || !ok2 || !ok3 || !ok4 || !humanCurrent(a, d, now) || !humanCurrent(b, p, now) || a.phase != phase || b.phase != phase || a.role != 1 || b.role != 2 || a.epoch != m.epoch || b.epoch != m.epoch || a.token != j.token || b.token != j.token || a.driver != d.id || b.driver != d.id || a.passenger != p.id || b.passenger != p.id || p.id != j.passengerID || a.seat != b.seat || a.seatMap != b.seatMap {
		return false
	}
	proof := m.taxiProofs[j.driver]
	sample, ok := jobVerifiedTaxiSample(d, proof, now)
	if !ok || proof.epoch != m.epoch || a.taxiGen != proof.generation || sample.VehicleID != j.latest.VehicleID || sample.Seq != j.latest.Seq || j.passengerSeat != 0 && (a.seat != j.passengerSeat || a.seatMap != j.passengerSeatMap) {
		return false
	}
	c, o, s := vehicle(p.data[:])
	if phase == 1 {
		return c == jobTaxiModel && o == d.id && s == uint32(a.seat) && p.seatOwner == d.id && p.seatGeneration == a.seatMap && !p.seatResetRequired
	}
	return j.passengerSeat != 0 && c == 0 && o == 0 && s == 0 && !p.seatResetRequired
}
func (m *onlineModules) advanceHumanTaxiPair(peers map[string]nativePeer, now time.Time) {
	j := m.job
	if j == nil || !j.humanTaxi || !j.snapshot().State.Active() {
		return
	}
	driver := peers[j.driver]
	q := j.snapshot()
	if m.currentHumanTaxiPair(peers, now, 1) {
		a := m.humanTaxiProofs[j.driver]
		if j.passengerDropped {
			ev, _ := j.engine.InvalidateDriver(q.DriverID, now)
			if len(ev) > 0 {
				m.bump()
			}
			return
		}
		if q.State == jobs.StateToPickup {
			ev, err := j.engine.ConfirmPassengerCheckpoint(jobActor(j.driver, driver), 1, j.latest, jobs.CheckpointPickup, now)
			if err != nil {
				return
			}
			j.passengerSeat = a.seat
			j.passengerSeatMap = a.seatMap
			if len(ev) > 0 {
				m.bump()
			}
		}
		if j.passengerSeat != 0 {
			j.lastPassengerPair = now
		}
	} else if m.currentHumanTaxiPair(peers, now, 2) {
		passenger := peers[j.passenger]
		pos := modPoint{math.Float32frombits(binary.BigEndian.Uint32(passenger.data[20:24])), math.Float32frombits(binary.BigEndian.Uint32(passenger.data[24:28])), math.Float32frombits(binary.BigEndian.Uint32(passenger.data[28:32]))}
		target := modPoint{float32(q.Route.Destination.X), float32(q.Route.Destination.Y), float32(q.Route.Destination.Z)}
		if modDistance(pos, target) > 12 {
			ev, _ := j.engine.InvalidateDriver(q.DriverID, now)
			if len(ev) > 0 {
				m.bump()
			}
			return
		}
		if q.State == jobs.StateToDestination {
			ev, err := j.engine.ConfirmPassengerCheckpoint(jobActor(j.driver, driver), 1, j.latest, jobs.CheckpointDestination, now)
			if err != nil {
				ev, _ = j.engine.InvalidateDriver(q.DriverID, now)
				if len(ev) > 0 {
					m.bump()
				}
				return
			}
			j.passengerDropped = true
			if len(ev) > 0 {
				m.bump()
			}
		}
		if j.passengerDropped {
			j.lastPassengerPair = now
		}
	}
}
func (m *onlineModules) applyHumanTaxiProof(h storyHost, peers map[string]nativePeer, world map[uint64]WorldEntity, key string, q humanTaxiProof, now time.Time) bool {
	m.sync(h, peers, now)
	p, ok := peers[key]
	if !ok || p.address == nil || p.address.String() != key || p.id != q.id || p.seq != q.seq || h.id == 0 || h.active || q.epoch != h.epoch || m.mask&modJobs == 0 || p.seen.IsZero() || now.Before(p.seen) || now.Sub(p.seen) > cargoProofFresh {
		return false
	}
	if old, ok := m.humanTaxiProofs[key]; ok && old.id == q.id && !nativeNewer(q.seq, old.seq) {
		return false
	}
	if q.phase != 0 {
		j := m.job
		if j == nil || !j.humanTaxi || !j.snapshot().State.Active() || j.token != q.token || uint64(j.snapshot().DriverID) != q.driver || j.passengerID != q.passenger || j.passenger == "" || q.role == 1 && key != j.driver || q.role == 2 && key != j.passenger {
			return false
		}
		seats, ok := availableDriverSeats(q.driver, jobTaxiModel, peers, world, now)
		if !ok || seats.serial != q.seatMap || q.seat > seats.count || (seats.blocked&(1<<(q.seat-1))) != 0 {
			return false
		}
		if j.passengerSeat != 0 && (q.seat != j.passengerSeat || q.seatMap != j.passengerSeatMap) {
			ev, _ := j.engine.InvalidateDriver(j.snapshot().DriverID, now)
			if len(ev) > 0 {
				m.bump()
			}
			return false
		}
	}
	if m.humanTaxiProofs == nil {
		m.humanTaxiProofs = map[string]humanTaxiProof{}
	}
	q.seen = now
	m.humanTaxiProofs[key] = q
	if q.phase != 0 {
		m.advanceHumanTaxiPair(peers, now)
	}
	return true
}

// A real passenger leaving the accepted seat before destination cannot score
// even if they re-enter quickly. Only an on-foot departure at the destination
// can wait for the dual native empty/exit proof.
func (j *onlineJob) humanPassengerPose(key string, p nativePeer, now time.Time) bool {
	if !j.humanTaxi || key != j.passenger || j.passengerSeat == 0 || !j.snapshot().State.Active() {
		return false
	}
	c, o, s := vehicle(p.data[:])
	if !j.passengerDropped && c == jobTaxiModel && o == uint64(j.snapshot().DriverID) && s == uint32(j.passengerSeat) && p.seatOwner == o && p.seatGeneration == j.passengerSeatMap && !p.seatResetRequired {
		return false
	}
	if c == 0 && o == 0 && s == 0 && !p.seatResetRequired {
		dest := j.snapshot().Route.Destination
		pos := jobs.Vec3{X: float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[20:24]))), Y: float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[24:28]))), Z: float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[28:32])))}
		if pos.Distance(dest) <= 12 && j.latest.Pos.Distance(dest) <= 12 {
			return false
		}
	}
	ev, _ := j.engine.InvalidateDriver(j.snapshot().DriverID, now)
	return len(ev) > 0
}
