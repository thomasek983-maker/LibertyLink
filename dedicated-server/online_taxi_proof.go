// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"libertylink/dedicated-server/jobs"
	"time"
)

// Distinct LLJ1 type 2 native taxi driver proof and type 3 explicit
// capability/clear. Same exact legacy LLN3 accepted sequence and epoch;
// never sends game-local handle. Older relays ignore these packet types.
func parseTaxiProof(b []byte) (cargoProof, bool) {
	var q cargoProof
	if len(b) != cargoProofSize || string(b[:8]) != "LLJ1UP00" || b[8] != 1 || (b[9] != 2 && b[9] != 3) || b[10] != 0 || b[11] != 0 || binary.BigEndian.Uint32(b[36:40]) != 0 {
		return q, false
	}
	q.id = binary.BigEndian.Uint64(b[12:20])
	q.seq = binary.BigEndian.Uint32(b[20:24])
	q.epoch = binary.BigEndian.Uint32(b[24:28])
	q.model = binary.BigEndian.Uint32(b[28:32])
	q.generation = binary.BigEndian.Uint32(b[32:36])
	if q.id == 0 || q.seq == 0 || q.epoch == 0 {
		return q, false
	}
	if b[9] == 3 {
		return q, q.model == 0 && q.generation == 0
	}
	return q, q.model == cargoHash("taxi") && q.generation != 0
}
func jobVerifiedTaxiSample(p nativePeer, q cargoProof, now time.Time) (jobs.PositionSample, bool) {
	s, ok := jobTaxiSample(p, now)
	if !ok || q.model != cargoHash("taxi") || q.generation == 0 || q.id != p.id || q.seq != p.seq || q.seen.IsZero() || now.Before(q.seen) || now.Sub(q.seen) > cargoProofFresh {
		return jobs.PositionSample{}, false
	}
	s.VehicleID = uint64(q.model)<<32 | uint64(q.generation)
	return s, true
}
func (m *onlineModules) taxiCapability(key string, p nativePeer, now time.Time) bool {
	q, ok := m.taxiProofs[key]
	return ok && q.id == p.id && q.epoch == m.epoch && q.seq == p.seq && !q.seen.IsZero() && !now.Before(q.seen) && now.Sub(q.seen) <= cargoProofFresh
}
func (j *onlineJob) taxiPose(key string, p nativePeer, q cargoProof, now time.Time) bool {
	if !j.verifiedTaxi || key != j.driver || !j.snapshot().State.Active() {
		return false
	}
	s, ok := jobVerifiedTaxiSample(p, q, now)
	if !ok || q.epoch != j.verifiedTaxiEpoch || s.VehicleID != j.latest.VehicleID {
		events, _ := j.engine.InvalidateDriver(jobs.PlayerID(p.id), now)
		return len(events) > 0
	}
	events, err := j.engine.ReportPosition(jobActor(key, p), 1, s, now)
	if err == nil {
		j.latest = s
	}
	return len(events) > 0
}
func (m *onlineModules) applyTaxiProof(h storyHost, peers map[string]nativePeer, key string, q cargoProof, now time.Time) bool {
	m.sync(h, peers, now)
	p, ok := peers[key]
	if !ok || p.address == nil || p.address.String() != key || p.id != q.id || p.seq != q.seq || h.id == 0 || h.active || q.epoch != h.epoch || m.mask&modJobs == 0 || p.seen.IsZero() || now.Before(p.seen) || now.Sub(p.seen) > cargoProofFresh {
		return false
	}
	if old, ok := m.taxiProofs[key]; ok && old.id == q.id && !nativeNewer(q.seq, old.seq) {
		return false
	}
	if q.model != 0 {
		if q.model != cargoHash("taxi") || q.generation == 0 {
			return false
		}
		if _, ok := jobTaxiSample(p, now); !ok {
			return false
		}
	} else if q.generation != 0 {
		return false
	}
	if m.taxiProofs == nil {
		m.taxiProofs = map[string]cargoProof{}
	}
	q.seen = now
	m.taxiProofs[key] = q
	if m.job != nil && m.job.taxiPose(key, p, q, now) {
		m.bump()
	}
	return true
}
