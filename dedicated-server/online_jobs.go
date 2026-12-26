// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"math"
	"time"

	"libertylink/dedicated-server/jobs"
)

// LLN3 model ID 8 is the exact taxi model (car_models[7] in both native
// adapters). Cargo uses separate LLJ1 accepted-pose claims, never LLN3 model IDs. All samples
// come from the relay's accepted driver-seat stream, never job datagrams.
// LLN3 identifies model and driver, not a particular native car handle. A
// loss of the observed taxi-driver stream aborts; an unsampled direct swap
// between identical taxis is not distinguishable on this wire.
const jobTaxiModel uint32 = 8
const jobTimeLimit = 180 * time.Second
const jobOfferTTL = 60 * time.Second
const jobResultHold = 8 * time.Second

type onlineJob struct {
	engine            *jobs.Engine
	token             uint32
	driver            string
	latest            jobs.PositionSample
	verifiedTaxi      bool
	verifiedTaxiEpoch uint32
	humanTaxi         bool
	passenger         string
	passengerID       uint64
	passengerSeat     uint8
	passengerSeatMap  uint32
	lastPassengerPair time.Time
	passengerDropped  bool
}

func jobActor(key string, p nativePeer) jobs.Actor {
	return jobs.Actor{ID: jobs.PlayerID(p.id), Endpoint: key}
}
func jobTaxiSample(p nativePeer, now time.Time) (jobs.PositionSample, bool) {
	car, owner, seat := vehicle(p.data[:])
	if p.id == 0 || car != jobTaxiModel || owner != p.id || seat != 0 || p.seen.IsZero() || now.Before(p.seen) || now.Sub(p.seen) > modCopsFresh {
		return jobs.PositionSample{}, false
	}
	pos, ok := modDriverPosition(p)
	if !ok {
		return jobs.PositionSample{}, false
	}
	return jobs.PositionSample{Pos: jobs.Vec3{X: float64(pos.x), Y: float64(pos.y), Z: float64(pos.z)}, SampledAt: p.seen, Seq: p.seq, VehicleID: p.id, VehicleKind: jobs.KindTaxi}, true
}
func newOnlineJob(key string, p nativePeer, route []modPoint, token uint32, kind jobs.Kind, now time.Time) (*onlineJob, bool) {
	return newOnlineJobMode(key, p, route, token, kind, false, now)
}
func newOnlineJobMode(key string, p nativePeer, route []modPoint, token uint32, kind jobs.Kind, human bool, now time.Time) (*onlineJob, bool) {
	if len(route) != 2 || token == 0 {
		return nil, false
	}
	e, err := jobs.NewEngine(jobs.Config{MaxJobs: 1, OfferTTL: jobOfferTTL, CheckpointRadiusM: 12})
	if err != nil {
		return nil, false
	}
	if _, err = e.RegisterPlayer(jobs.PlayerID(p.id), key, true, now); err != nil {
		return nil, false
	}
	if _, err = e.SetModeActive(true, now); err != nil {
		return nil, false
	}
	req := jobs.CreateJobRequest{ID: 1, Kind: kind, RequirePassenger: human, TimeLimit: jobTimeLimit, Route: jobs.Route{Pickup: jobs.Vec3{X: float64(route[0].x), Y: float64(route[0].y), Z: float64(route[0].z)}, Destination: jobs.Vec3{X: float64(route[1].x), Y: float64(route[1].y), Z: float64(route[1].z)}}}
	if _, err = e.CreateJob(jobActor(key, p), req, now); err != nil {
		return nil, false
	}
	return &onlineJob{engine: e, token: token, humanTaxi: human}, true
}
func (j *onlineJob) snapshot() jobs.Job { q, _ := j.engine.Job(1); return q }
func (j *onlineJob) command(key string, p nativePeer, proof cargoProof, action byte, now time.Time) bool {
	var events []jobs.Event
	q := j.snapshot()
	a := jobActor(key, p)
	switch action {
	case modAcceptJob:
		if q.State != jobs.StateOffered {
			return false
		}
		s, ok := j.sample(p, proof, now)
		if !ok {
			return false
		}
		if a.ID != q.CreatedBy {
			if _, err := j.engine.RegisterPlayer(a.ID, key, false, now); err != nil {
				return false
			}
		}
		// Registering an already-connected host as regular player must not demote
		// its authority. Existing host driver is registered at creation.
		events, _ = j.engine.AcceptJob(a, 1, s, now)
		if z := j.snapshot(); z.State.Active() && z.DriverID == a.ID {
			j.driver = key
			j.latest = s
		}
	case modCompleteJob:
		if key != j.driver {
			return false
		}
		s, ok := j.sample(p, proof, now)
		if !ok {
			return false
		}
		// Only latest accepted LLN3 sample; no arbitrary client position/reward.
		events, _ = j.engine.ReportPosition(a, 1, s, now)
		ev, _ := j.engine.CompleteJob(a, 1, s, now)
		events = append(events, ev...)
	case modAbortJob:
		if key != j.driver {
			return false
		}
		events, _ = j.engine.AbortJob(a, 1, now)
	}
	return len(events) > 0
}
func (j *onlineJob) sample(p nativePeer, proof cargoProof, now time.Time) (jobs.PositionSample, bool) {
	if j.snapshot().Kind == jobs.KindCargo {
		return jobCargoSample(p, proof, now)
	}
	if j.verifiedTaxi {
		if proof.epoch != j.verifiedTaxiEpoch {
			return jobs.PositionSample{}, false
		}
		return jobVerifiedTaxiSample(p, proof, now)
	}
	return jobTaxiSample(p, now)
}
func (j *onlineJob) cargoPose(key string, p nativePeer, proof cargoProof, now time.Time) bool {
	if key != j.driver || j.snapshot().Kind != jobs.KindCargo || !j.snapshot().State.Active() {
		return false
	}
	s, ok := jobCargoSample(p, proof, now)
	if !ok || s.VehicleID != j.latest.VehicleID {
		events, _ := j.engine.InvalidateDriver(jobs.PlayerID(p.id), now)
		return len(events) > 0
	}
	events, err := j.engine.ReportPosition(jobActor(key, p), 1, s, now)
	if err == nil {
		j.latest = s
	}
	return len(events) > 0
}
func (j *onlineJob) pose(key string, p nativePeer, now time.Time) bool {
	if key != j.driver || !j.snapshot().State.Active() {
		return false
	}
	if j.snapshot().Kind == jobs.KindCargo {
		car, owner, seat := vehicle(p.data[:])
		if car != 0 || owner != 0 || seat != 0 {
			events, _ := j.engine.InvalidateDriver(jobs.PlayerID(p.id), now)
			return len(events) > 0
		}
		return false
	}
	s, ok := jobTaxiSample(p, now)
	if j.verifiedTaxi && ok {
		return false
	} // wait for exact sequence-bound native proof before progress
	if !ok {
		events, _ := j.engine.InvalidateDriver(jobs.PlayerID(p.id), now)
		return len(events) > 0
	}
	events, err := j.engine.ReportPosition(jobActor(key, p), 1, s, now)
	if err == nil {
		j.latest = s
	}
	return len(events) > 0
}
func (j *onlineJob) sync(peers map[string]nativePeer, now time.Time) (changed, remove bool) {
	q := j.snapshot()
	if q.State.Active() {
		if j.humanTaxi && j.passengerID != 0 {
			r, ok := peers[j.passenger]
			if !ok || r.id != j.passengerID || now.Before(r.seen) || now.Sub(r.seen) > cargoProofLoss ||
				(j.passengerSeat != 0 && !j.lastPassengerPair.IsZero() && now.Sub(j.lastPassengerPair) > cargoProofLoss) {
				events, _ := j.engine.InvalidateDriver(q.DriverID, now)
				changed = len(events) > 0
			}
		}
		p, ok := peers[j.driver]
		if !ok || p.id != uint64(q.DriverID) || now.Sub(p.seen) > 2*time.Second || (q.Kind == jobs.KindCargo || j.verifiedTaxi) && now.Sub(j.latest.SampledAt) > cargoProofLoss {
			events, _ := j.engine.InvalidateDriver(q.DriverID, now)
			changed = changed || len(events) > 0
		}
	}
	events, _ := j.engine.Tick(now)
	changed = changed || len(events) > 0
	q = j.snapshot()
	return changed, q.State.Terminal() && !q.FinishedAt.IsZero() && now.Sub(q.FinishedAt) >= jobResultHold
}

// Dedicated LLM1 mode payload, existing packet size unchanged. No reward or
// point fields supplied by client; temporary score from the pure engine.
func (j *onlineJob) packet(b []byte, key string, now time.Time) {
	q := j.snapshot()
	b[9] = 6
	b[14] = byte(q.Kind)
	if j.humanTaxi {
		b[14] = 4
	} else if j.verifiedTaxi {
		b[14] = 3
	} // old parser refuses rather than silently accepting a legacy job
	b[46] = byte(q.State)
	binary.BigEndian.PutUint32(b[60:64], j.token)
	if q.DriverID != 0 {
		b[45] = 1
		binary.BigEndian.PutUint64(b[64:72], uint64(q.DriverID))
		b[74] = 7
	}
	if j.humanTaxi && j.passengerID != 0 && q.DriverID != 0 {
		b[45] = 2
		first, second := uint64(q.DriverID), j.passengerID
		firstRole, secondRole := byte(7), byte(8)
		if first > second {
			first, second = second, first
			firstRole, secondRole = secondRole, firstRole
		}
		binary.BigEndian.PutUint64(b[64:72], first)
		b[74] = firstRole
		binary.BigEndian.PutUint64(b[80:88], second)
		b[90] = secondRole
	}
	if j.driver != "" && key == j.driver || j.humanTaxi && j.passenger != "" && key == j.passenger {
		b[32] = 1
	}
	if q.State == jobs.StateCompleted {
		binary.BigEndian.PutUint32(b[36:40], uint32(q.Score.Total))
	}
	started := q.CreatedAt
	limit := jobOfferTTL
	if !q.AcceptedAt.IsZero() {
		started = q.AcceptedAt
		limit = jobTimeLimit
	}
	end := now
	if !q.FinishedAt.IsZero() {
		end = q.FinishedAt
	}
	elapsed := end.Sub(started)
	if elapsed < 0 {
		elapsed = 0
	}
	if elapsed > limit {
		elapsed = limit
	}
	binary.BigEndian.PutUint32(b[40:44], uint32(elapsed/time.Millisecond))
	if key == j.driver && q.State.Active() {
		point := q.Route.Pickup
		if q.State != jobs.StateToPickup {
			point = q.Route.Destination
		}
		b[44] = 1
		for i, v := range []float32{float32(point.X), float32(point.Y), float32(point.Z)} {
			binary.BigEndian.PutUint32(b[48+i*4:52+i*4], math.Float32bits(v))
		}
	}
}
