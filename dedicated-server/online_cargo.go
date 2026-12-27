// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"math"
	"time"

	"libertylink/dedicated-server/jobs"
)

// LLJ1 is a narrow, optional local-native classification claim. Existing
// LLN3 vehicle model codes and replicas are unchanged. The relay verifies
// endpoint, epoch, current accepted LLN3 pose sequence and model allowlist;
// it cannot independently inspect a trusted LAN peer's game memory.
const cargoProofSize = 40
const cargoProofFresh = 500 * time.Millisecond
const cargoProofLoss = time.Second

func cargoHash(s string) uint32 {
	var h uint32
	for _, c := range []byte(s) {
		h += uint32(c)
		h += h << 10
		h ^= h >> 6
	}
	h += h << 3
	h ^= h >> 11
	h += h << 15
	return h
}
func cargoModelAllowed(h uint32) bool {
	return h == cargoHash("mule") || h == cargoHash("yankee") || h == cargoHash("boxville")
}

type cargoProof struct {
	id                            uint64
	seq, epoch, model, generation uint32
	seen                          time.Time
}

func parseCargoProof(b []byte) (cargoProof, bool) {
	var q cargoProof
	if len(b) != cargoProofSize || string(b[:8]) != "LLJ1UP00" || b[8] != 1 || b[9] > 1 || b[10] != 0 || b[11] != 0 || binary.BigEndian.Uint32(b[36:40]) != 0 {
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
	if b[9] == 0 {
		return q, q.model == 0 && q.generation == 0
	}
	return q, q.generation != 0 && cargoModelAllowed(q.model)
}
// The truck itself is the driver's vehicle now; clients before 0.5 reported it
// as being on foot.
func cargoDriverPose(p nativePeer, model uint32) bool {
	car, owner, seat := vehicle(p.data[:])
	return car == 0 && owner == 0 && seat == 0 || model > 0xffff && car == model && owner == p.id && seat == 0
}
func jobCargoSample(p nativePeer, q cargoProof, now time.Time) (jobs.PositionSample, bool) {
	if !cargoModelAllowed(q.model) || q.generation == 0 || p.id != q.id || p.seq != q.seq || !cargoDriverPose(p, q.model) || p.seen.IsZero() || q.seen.IsZero() || now.Before(p.seen) || now.Before(q.seen) || now.Sub(p.seen) > cargoProofFresh || now.Sub(q.seen) > cargoProofFresh {
		return jobs.PositionSample{}, false
	}
	pos := jobs.Vec3{X: float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[20:24]))), Y: float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[24:28]))), Z: float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[28:32])))}
	return jobs.PositionSample{Pos: pos, SampledAt: p.seen, Seq: p.seq, VehicleID: uint64(q.model)<<32 | uint64(q.generation), VehicleKind: jobs.KindCargo}, true
}
func (m *onlineModules) applyCargoProof(h storyHost, peers map[string]nativePeer, key string, q cargoProof, now time.Time) bool {
	m.sync(h, peers, now)
	p, ok := peers[key]
	if !ok || p.address == nil || p.address.String() != key || p.id != q.id || p.seq != q.seq || h.id == 0 || h.active || q.epoch != h.epoch || m.mask&(modJobs|modCargo) != (modJobs|modCargo) || now.Sub(p.seen) > cargoProofFresh || now.Before(p.seen) {
		return false
	}
	if old, ok := m.cargoProofs[key]; ok && old.id == q.id && !nativeNewer(q.seq, old.seq) {
		return false
	}
	if q.model != 0 && (!cargoModelAllowed(q.model) || q.generation == 0) || q.model == 0 && q.generation != 0 {
		return false
	}
	if q.model != 0 {
		if !cargoDriverPose(p, q.model) {
			return false
		}
	}
	if m.cargoProofs == nil {
		m.cargoProofs = map[string]cargoProof{}
	}
	q.seen = now
	m.cargoProofs[key] = q
	if m.job != nil && m.job.cargoPose(key, p, q, now) {
		m.bump()
	}
	return true
}
