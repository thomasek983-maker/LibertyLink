// SPDX-License-Identifier: GPL-3.0-only
package main

import (
	"encoding/binary"
	"libertylink/dedicated-server/jobs"
	"math"
	"time"
)

// LLM1 v7 is a closed, typed module API; it never loads arbitrary guest code.
// Legacy clients keep LLN3/LLS2 unchanged. Module clients explicitly poll.
const (
	modPacket                     = 128
	modVersion                    = 7
	modGPS                 uint16 = 1
	modParty               uint16 = 2
	modRace                uint16 = 4
	modTrial               uint16 = 8
	modCops                uint16 = 16
	modVIP                 uint16 = 32
	modZombie              uint16 = 64
	modJobs                uint16 = 128
	modCargo               uint16 = 256
	modTaxiProofCapability uint16 = 512 // recipient-only; not configurable
	modHumanTaxiCapability uint16 = 1024
	modSupported                  = modGPS | modParty | modRace | modTrial | modCops | modVIP | modZombie | modJobs | modCargo
	modPoll                byte   = 0
	modConfigure           byte   = 1
	modStart               byte   = 2
	modStop                byte   = 3
	modJoin                byte   = 4
	modStartTrial          byte   = 5
	modRolePolice          byte   = 6
	modRoleRunner          byte   = 7
	modRoleLeave           byte   = 8
	modStartCops           byte   = 9
	modRoleVIP             byte   = 10
	modRoleEscort          byte   = 11
	modStartVIP            byte   = 12
	modStartZombie         byte   = 13
	modObserveZombie       byte   = 14
	modZombieReport        byte   = 15
	modStartJob            byte   = 16
	modAcceptJob           byte   = 17
	modCompleteJob         byte   = 18
	modAbortJob            byte   = 19
	modJobPoint            byte   = 20
	modJobClear            byte   = 21
	modStartCargo          byte   = 22
	modStartVerifiedTaxi   byte   = 23
	modStartHumanTaxi      byte   = 24
	modJoinHumanTaxi       byte   = 25
	modZombieTotal                = 18
	modZombieDuration             = 180 * time.Second
	modVIPDuration                = 180 * time.Second
	modVIPRadius                  = 24.0
	modCopsDuration               = 90 * time.Second
	modCopsHold                   = 2 * time.Second
	modCopsFresh                  = 500 * time.Millisecond
	modCopsRadius                 = 8.0
	modMaxPoints                  = 8
	modMaxLaps                    = 3
	modCheckpointRadius           = 12.0
	modTimeout                    = 10 * time.Minute
	modTrialResultHold            = 8 * time.Second
)

type modPoint struct{ x, y, z float32 }
type modRequest struct {
	id         uint64
	seq, epoch uint32
	action     byte
	mask       uint16
	laps       byte
	points     []modPoint
}
type modClient struct {
	id                  uint64
	seq                 uint32
	seen                time.Time
	joined              bool
	checkpoint, lap     byte
	finish              time.Duration
	role                byte
	captured            bool
	holdKey             string
	holdSince, holdLast time.Time
}
type onlineModules struct {
	host              uint64
	epoch             uint32
	revision          uint32
	mask              uint16
	clients           map[string]modClient
	points            []modPoint
	laps              byte
	start             time.Time
	raceHost          string // exact host endpoint of the current race
	raceFinished      time.Time
	raceElapsed       time.Duration
	trialKey          string // exact host endpoint; empty for multiplayer races
	trialFinished     time.Time
	cops              bool
	copsFinished      time.Time
	copsElapsed       time.Duration
	copsPlayers       map[string]bool
	copsBodySeen      map[uint64]bool // session identity latch: no fallback after owner metadata
	copsBodyStrictAll bool            // bounded-map overflow fails closed, not downgrade
	vipPlayers        map[string]bool
	vipGateOpened     time.Time // accepted samples must be newer than this gate boundary
	vipKey            string
	vipFinished       time.Time
	vipElapsed        time.Duration
	vipWon            bool
	zombieKey         string
	zombieToken       uint32
	zombieCount       byte
	zombieFinished    time.Time
	zombieElapsed     time.Duration
	zombieObservers   map[string]bool
	job               *onlineJob
	jobRoute          []modPoint
	cargoProofs       map[string]cargoProof
	taxiProofs        map[string]cargoProof
	humanTaxiProofs   map[string]humanTaxiProof
}

func parseModRequest(b []byte) (modRequest, bool) {
	var r modRequest
	if len(b) != modPacket || string(b[:8]) != "LLM1UP00" || b[8] != modVersion || b[9] > modJoinHumanTaxi {
		return r, false
	}
	r.action = b[9]
	r.mask = binary.BigEndian.Uint16(b[10:12])
	r.id = binary.BigEndian.Uint64(b[12:20])
	r.seq = binary.BigEndian.Uint32(b[20:24])
	r.epoch = binary.BigEndian.Uint32(b[24:28])
	r.laps = b[28]
	n := int(b[29])
	if r.id == 0 || r.seq == 0 || r.mask & ^modSupported != 0 || n > modMaxPoints || b[30] != 0 || b[31] != 0 {
		return r, false
	}
	if r.action == modStart || r.action == modStartTrial || r.action == modStartVIP {
		if r.mask != 0 || r.laps < 1 || r.laps > modMaxLaps || n < 2 || r.action == modStartVIP && r.laps != 1 {
			return r, false
		}
	} else if r.action == modZombieReport {
		if n != 0 || r.mask != 0 || r.laps == 0 || r.laps > modZombieTotal {
			return r, false
		}
	} else if n != 0 || r.laps != 0 || r.action != modConfigure && r.mask != 0 {
		return r, false
	}
	for i := 0; i < n; i++ {
		p := modPoint{math.Float32frombits(binary.BigEndian.Uint32(b[32+i*12 : 36+i*12])), math.Float32frombits(binary.BigEndian.Uint32(b[36+i*12 : 40+i*12])), math.Float32frombits(binary.BigEndian.Uint32(b[40+i*12 : 44+i*12]))}
		for _, v := range []float32{p.x, p.y, p.z} {
			if math.IsNaN(float64(v)) || math.IsInf(float64(v), 0) || math.Abs(float64(v)) > 10000 {
				return r, false
			}
		}
		// Only separated checkpoints, including the lap transition.
		for _, q := range r.points {
			if modDistance(p, q) < 3*modCheckpointRadius {
				return r, false
			}
		}
		r.points = append(r.points, p)
	}
	for _, v := range b[32+n*12:] {
		if v != 0 {
			return r, false
		}
	}
	return r, true
}
func modDistance(a, b modPoint) float64 {
	x, y, z := float64(a.x-b.x), float64(a.y-b.y), float64(a.z-b.z)
	return math.Sqrt(x*x + y*y + z*z)
}
func (m *onlineModules) bump() {
	m.revision++
	if m.revision == 0 {
		m.revision = 1
	}
}
func (m *onlineModules) stop() {
	if !m.start.IsZero() {
		m.bump()
	}
	m.start = time.Time{}
	m.job = nil
	m.cops = false
	m.copsFinished = time.Time{}
	m.copsElapsed = 0
	m.copsPlayers = nil
	m.zombieKey = ""
	m.zombieToken = 0
	m.zombieCount = 0
	m.zombieFinished = time.Time{}
	m.zombieElapsed = 0
	m.zombieObservers = nil
	m.vipPlayers = nil
	m.vipKey = ""
	m.vipGateOpened = time.Time{}
	m.vipFinished = time.Time{}
	m.vipElapsed = 0
	m.vipGateOpened = time.Time{}
	m.vipWon = false
	m.raceHost = ""
	m.raceFinished = time.Time{}
	m.raceElapsed = 0
	m.trialKey = ""
	m.trialFinished = time.Time{}
	m.points = nil
	m.laps = 0
	for k, c := range m.clients {
		c.checkpoint = 0
		c.lap = 0
		c.finish = 0
		c.captured = false
		c.holdKey = ""
		c.holdSince, c.holdLast = time.Time{}, time.Time{}
		m.clients[k] = c
	}
}

// Race results are held only while the exact host and two enrolled racers survive.
// Party membership is frozen during a round; departures cannot be replaced by spectators.
func (m *onlineModules) syncPartyRace(now time.Time) {
	if m.raceHost == "" {
		return
	}
	host := m.clients[m.raceHost]
	racers, unfinished := 0, 0
	var latest time.Duration
	for _, c := range m.clients {
		if !c.joined {
			continue
		}
		racers++
		if c.finish == 0 {
			unfinished++
		} else if c.finish > latest {
			latest = c.finish
		}
	}
	if host.id != m.host || !host.joined || racers < 2 {
		m.stop()
		return
	}
	if unfinished == 0 && m.raceFinished.IsZero() {
		m.raceFinished, m.raceElapsed = now, latest
		m.bump()
	}
	if !m.raceFinished.IsZero() && now.Sub(m.raceFinished) >= modTrialResultHold {
		m.stop()
	}
}

func (m *onlineModules) sync(h storyHost, peers map[string]nativePeer, now time.Time) {
	if m.clients == nil {
		m.clients = map[string]modClient{}
	}
	if m.host != h.id || m.epoch != h.epoch {
		if m.host != h.id {
			m.copsBodySeen = nil
			m.copsBodyStrictAll = false
		}
		m.stop()
		m.mask = 0
		m.jobRoute = nil
		m.cargoProofs = nil
		m.taxiProofs = nil
		m.humanTaxiProofs = nil
		m.host = h.id
		m.epoch = h.epoch
		m.bump()
		// Keep the per-endpoint sequence watermark until disconnection even when
		// a mission changes the epoch, so replayed controls cannot re-open modes.
		for k, c := range m.clients {
			c.joined = false
			c.role = 0
			m.clients[k] = c
		}
	}
	for k, c := range m.clients {
		p, ok := peers[k]
		if !ok || p.id != c.id || now.Sub(p.seen) > nativeTTL {
			delete(m.clients, k)
			m.bump()
			continue
		}
		if now.Sub(c.seen) > nativeTTL && (c.joined || c.role != 0) {
			c.joined = false
			c.role = 0
			c.checkpoint, c.lap, c.finish = 0, 0, 0
			m.clients[k] = c
			m.bump()
		}
	}
	if h.id == 0 || h.active || now.Sub(h.seen) > nativeTTL {
		m.jobRoute = nil
		m.cargoProofs = nil
		m.taxiProofs = nil
		m.humanTaxiProofs = nil
	}
	if h.id == 0 || h.active || now.Sub(h.seen) > nativeTTL || !m.start.IsZero() && now.Sub(m.start) > modTimeout {
		m.stop()
	}
	if m.raceHost != "" && m.raceHost != h.endpoint {
		m.stop()
	}
	m.syncPartyRace(now)
	for k, q := range m.cargoProofs {
		p, ok := peers[k]
		if !ok || p.id != q.id || now.Sub(p.seen) > nativeTTL {
			delete(m.cargoProofs, k)
		}
	}
	for k, q := range m.taxiProofs {
		p, ok := peers[k]
		if !ok || p.id != q.id || now.Sub(p.seen) > nativeTTL {
			delete(m.taxiProofs, k)
		}
	}
	for k, q := range m.humanTaxiProofs {
		p, ok := peers[k]
		if !ok || p.id != q.id || now.Sub(p.seen) > nativeTTL {
			delete(m.humanTaxiProofs, k)
		}
	}
	if m.job != nil {
		changed, remove := m.job.sync(peers, now)
		if changed {
			m.bump()
		}
		if remove {
			m.stop()
		}
	}
	if m.zombieKey != "" {
		c, ok := m.clients[m.zombieKey]
		if !ok || c.id != h.id || m.zombieKey != h.endpoint || now.Sub(c.seen) > nativeTTL {
			m.stop()
		} else if !m.zombieFinished.IsZero() && now.Sub(m.zombieFinished) >= modTrialResultHold {
			m.stop()
		} else if m.zombieFinished.IsZero() && now.Sub(m.start) >= modZombieDuration {
			m.zombieFinished = now
			m.zombieElapsed = modZombieDuration
			m.bump()
		}
		for k := range m.zombieObservers {
			q, ok := m.clients[k]
			if !ok || now.Sub(q.seen) > nativeTTL {
				delete(m.zombieObservers, k)
				m.bump()
			}
		}
	}
	if m.vipKey != "" {
		for k := range m.vipPlayers {
			c, ok := m.clients[k]
			if !ok || c.role < 3 || now.Sub(c.seen) > nativeTTL {
				m.stop()
				break
			}
		}
		if m.vipKey != "" && !m.vipFinished.IsZero() && now.Sub(m.vipFinished) >= modTrialResultHold {
			m.stop()
		} else if m.vipKey != "" && m.vipFinished.IsZero() && now.Sub(m.start) >= modVIPDuration {
			m.vipFinished = now
			m.vipElapsed = modVIPDuration
			m.bump()
		}
	}
	if m.cops {
		for k := range m.copsPlayers {
			c, ok := m.clients[k]
			if !ok || c.role == 0 || now.Sub(c.seen) > nativeTTL {
				m.stop()
				break
			}
		}
		if m.cops && !m.copsFinished.IsZero() && now.Sub(m.copsFinished) >= modTrialResultHold {
			m.stop()
		} else if m.cops && m.copsFinished.IsZero() && now.Sub(m.start) >= modCopsDuration {
			m.copsFinished = now
			m.copsElapsed = modCopsDuration
			m.bump()
		}
	}
	if m.trialKey != "" {
		c, ok := m.clients[m.trialKey]
		// No abandoned result can retain the active trainer lock forever.
		if !ok || c.id != h.id || m.trialKey != h.endpoint || now.Sub(c.seen) > nativeTTL || !m.trialFinished.IsZero() && now.Sub(m.trialFinished) >= modTrialResultHold {
			m.stop()
		}
	}
}

// A trial is solo even when LAN Party had enrolled other players beforehand.
// Preserve party membership across a trial; only its exact host endpoint is a racer.
func (m *onlineModules) participating(key string, c modClient) bool {
	if m.zombieKey != "" {
		return key == m.zombieKey || m.zombieObservers[key]
	}
	if m.vipKey != "" {
		return m.vipPlayers[key]
	}
	if m.cops {
		return m.copsPlayers[key]
	}
	if m.trialKey != "" {
		return key == m.trialKey && c.id == m.host
	}
	return c.joined
}
func (m *onlineModules) apply(h storyHost, peers map[string]nativePeer, key string, r modRequest, now time.Time) bool {
	m.sync(h, peers, now)
	p, ok := peers[key]
	if !ok || p.id != r.id || p.address == nil || p.address.String() != key || now.Sub(p.seen) > nativeTTL {
		return false
	}
	c, found := m.clients[key]
	if found && (!nativeNewer(r.seq, c.seq) || now.Sub(c.seen) < 80*time.Millisecond) {
		return false
	}
	if !found {
		c = modClient{id: r.id}
	}
	c.seq = r.seq
	c.seen = now
	m.clients[key] = c
	if r.action == modPoll {
		return true
	}
	if h.id == 0 || h.active || r.epoch != h.epoch || now.Sub(h.seen) > nativeTTL {
		return true
	}
	if r.action == modRolePolice || r.action == modRoleRunner || r.action == modRoleLeave || r.action == modRoleVIP || r.action == modRoleEscort {
		if m.start.IsZero() && ((r.action == modRoleLeave) || (r.action == modRoleVIP || r.action == modRoleEscort) && m.mask&modVIP != 0 || (r.action == modRolePolice || r.action == modRoleRunner) && m.mask&modCops != 0) {
			role := byte(0)
			if r.action == modRolePolice {
				role = 1
			}
			if r.action == modRoleRunner {
				role = 2
			}
			if r.action == modRoleVIP {
				if key != h.endpoint || p.id != h.id {
					return true
				}
				role = 3
			}
			if r.action == modRoleEscort {
				if key == h.endpoint {
					return true
				}
				role = 4
			}
			if c.role != role {
				c.role = role
				m.clients[key] = c
				m.bump()
			}
		}
		return true
	}
	if r.action == modJoinHumanTaxi {
		j := m.job
		if j != nil && j.humanTaxi && j.snapshot().State == jobs.StateToPickup && j.driver != "" && j.driver != key && j.passenger == "" && m.humanCapability(key, p, now) {
			j.passenger = key
			j.passengerID = p.id
			m.bump()
		}
		return true
	}
	if r.action == modAcceptJob || r.action == modCompleteJob || r.action == modAbortJob {
		if m.job != nil {
			if m.job.humanTaxi {
				if r.action == modAcceptJob && !m.humanCapability(key, p, now) {
					return true
				}
				if r.action == modCompleteJob && (!m.job.passengerDropped || !m.currentHumanTaxiPair(peers, now, 2)) {
					return true
				}
				if r.action == modAbortJob && key == m.job.passenger {
					events, _ := m.job.engine.InvalidateDriver(m.job.snapshot().DriverID, now)
					if len(events) > 0 {
						m.bump()
					}
					return true
				}
			}
			proof := m.cargoProofs[key]
			if m.job.verifiedTaxi {
				proof = m.taxiProofs[key]
			}
			if m.job.command(key, p, proof, r.action, now) {
				m.bump()
			}
		}
		return true
	}
	if r.action == modObserveZombie {
		if m.zombieKey != "" && key != m.zombieKey {
			if m.zombieObservers[key] {
				delete(m.zombieObservers, key)
			} else {
				m.zombieObservers[key] = true
			}
			m.bump()
		}
		return true
	}
	if r.action == modJoin {
		if m.start.IsZero() && m.mask&modParty != 0 && !c.joined {
			c.joined = true
			m.clients[key] = c
			m.bump()
		}
		return true
	}
	if p.id != h.id || key != h.endpoint {
		return true
	}
	switch r.action {
	case modConfigure:
		if m.mask != r.mask {
			m.stop()
			m.mask = r.mask
			m.bump()
			if m.mask&modJobs == 0 {
				m.jobRoute = nil
				m.taxiProofs = nil
				m.humanTaxiProofs = nil
			}
			if m.mask&(modJobs|modCargo) != (modJobs | modCargo) {
				m.cargoProofs = nil
			}
			for k, q := range m.clients {
				if q.role > 0 && (q.role <= 2 && m.mask&modCops == 0 || q.role >= 3 && m.mask&modVIP == 0) {
					q.role = 0
					m.clients[k] = q
				}
			}
			if m.mask&modParty == 0 {
				for k, q := range m.clients {
					q.joined = false
					m.clients[k] = q
				}
			}
		}
	case modStart:
		if !m.start.IsZero() || m.mask&(modRace|modParty) != (modRace|modParty) {
			return true
		}
		joined := 0
		for _, q := range m.clients {
			if q.joined && now.Sub(q.seen) <= nativeTTL {
				joined++
			}
		}
		if !c.joined || joined < 2 {
			return true
		}
		m.points = append([]modPoint(nil), r.points...)
		m.laps = r.laps
		m.raceHost = key
		m.start = now
		m.bump()
	case modStartTrial:
		car, owner, seat := vehicle(p.data[:])
		if !m.start.IsZero() || m.mask&modTrial == 0 || car == 0 || owner != p.id || seat != 0 {
			return true
		}
		// Host authorization, a valid parsed course and the latest accepted
		// local-driver pose are required.
		// Solo trials do not require another player or party enrollment.
		m.points = append([]modPoint(nil), r.points...)
		m.laps = r.laps
		m.trialKey = key
		m.trialFinished = time.Time{}
		m.start = now
		m.bump()
	case modStartCops:
		if !m.start.IsZero() || m.mask&modCops == 0 || c.role == 0 || c.role > 2 {
			return true
		}
		team := map[string]bool{}
		police, runners := 0, 0
		for k, q := range m.clients {
			p, ok := peers[k]
			if !ok || q.role == 0 || q.role > 2 || now.Sub(q.seen) > nativeTTL || now.Sub(p.seen) > modCopsFresh {
				continue
			}
			team[k] = true
			if q.role == 1 {
				police++
			} else {
				runners++
			}
		}
		if !team[key] || police == 0 || runners == 0 {
			return true
		}
		m.cops = true
		m.copsPlayers = team
		m.start = now
		m.bump()
	case modStartVIP:
		if !m.start.IsZero() || m.mask&modVIP == 0 || c.role != 3 {
			return true
		}
		team := map[string]bool{}
		for k, q := range m.clients {
			p, ok := peers[k]
			if q.role < 3 {
				continue
			}
			if !ok || now.Sub(q.seen) > nativeTTL || now.Sub(p.seen) > modCopsFresh {
				return true
			}
			if _, ok := modDriverPosition(p); !ok {
				return true
			}
			team[k] = true
		}
		if !team[key] || len(team) < 2 {
			return true
		}
		m.vipPlayers = team
		m.vipKey = key
		m.vipGateOpened = now
		m.points = append([]modPoint(nil), r.points...)
		m.laps = 1
		m.start = now
		m.bump()
	case modStartZombie:
		if !m.start.IsZero() || m.mask&modZombie == 0 {
			return true
		}
		car, _, _ := vehicle(p.data[:])
		if car != 0 {
			return true
		}
		m.zombieKey = key
		m.zombieObservers = map[string]bool{}
		m.start = now
		m.bump()
		m.zombieToken = m.revision
	case modZombieReport:
		if key != m.zombieKey || !m.zombieFinished.IsZero() || r.laps != m.zombieCount+1 {
			return true
		}
		m.zombieCount = r.laps
		m.bump()
		if m.zombieCount == modZombieTotal {
			m.zombieFinished = now
			m.zombieElapsed = now.Sub(m.start)
		}
	case modJobPoint:
		if !m.start.IsZero() || m.mask&modJobs == 0 || len(m.jobRoute) >= 2 || now.Sub(p.seen) > modCopsFresh {
			return true
		}
		point, ok := modDriverPosition(p)
		if !ok {
			sample, proof := jobCargoSample(p, m.cargoProofs[key], now)
			if !proof {
				return true
			}
			point = modPoint{float32(sample.Pos.X), float32(sample.Pos.Y), float32(sample.Pos.Z)}
		}
		if len(m.jobRoute) == 1 {
			distance := modDistance(point, m.jobRoute[0])
			if distance < 50 || distance > 6000 {
				return true
			}
		}
		m.jobRoute = append(m.jobRoute, point)
		m.bump()
	case modJobClear:
		if m.start.IsZero() && m.mask&modJobs != 0 {
			m.jobRoute = nil
			m.bump()
		}
	case modStartJob, modStartCargo, modStartVerifiedTaxi, modStartHumanTaxi:
		if !m.start.IsZero() || m.mask&modJobs == 0 || len(m.jobRoute) != 2 {
			return true
		}
		token := m.revision + 1
		if token == 0 {
			token = 1
		}
		kind := jobs.KindTaxi
		if (r.action == modStartVerifiedTaxi || r.action == modStartHumanTaxi) && !m.taxiCapability(key, p, now) {
			return true
		}
		if r.action == modStartCargo {
			if m.mask&(modJobs|modCargo) != (modJobs | modCargo) {
				return true
			}
			kind = jobs.KindCargo
		}
		if r.action == modStartHumanTaxi && !m.humanCapability(key, p, now) {
			return true
		}
		job, ok := newOnlineJobMode(key, p, m.jobRoute, token, kind, r.action == modStartHumanTaxi, now)
		if ok {
			job.verifiedTaxi = r.action == modStartVerifiedTaxi || r.action == modStartHumanTaxi
			job.verifiedTaxiEpoch = h.epoch
			m.job = job
			m.start = now
			m.bump()
		}
	case modStop:
		m.stop()
	}
	return true
}

// Progress is measured only from newer LLN3 poses accepted by the relay.
// This is authoritative ordering for a trusted LAN, not an anti-cheat claim.
func (m *onlineModules) pose(key string, p nativePeer, now time.Time) {
	if m.job != nil {
		if m.job.humanPassengerPose(key, p, now) || m.job.pose(key, p, now) {
			m.bump()
		}
		return
	}
	if m.vipKey != "" || m.start.IsZero() || len(m.points) == 0 {
		return
	}
	c, ok := m.clients[key]
	if !ok || !m.participating(key, c) || c.id != p.id || c.finish > 0 || now.Sub(c.seen) > nativeTTL || int(c.checkpoint) >= len(m.points) {
		return
	}
	car, owner, seat := vehicle(p.data[:])
	if car == 0 || owner != p.id || seat != 0 {
		return
	}
	pos := modPoint{math.Float32frombits(binary.BigEndian.Uint32(p.data[20:24])), math.Float32frombits(binary.BigEndian.Uint32(p.data[24:28])), math.Float32frombits(binary.BigEndian.Uint32(p.data[28:32]))}
	if modDistance(pos, m.points[c.checkpoint]) > modCheckpointRadius {
		return
	}
	c.checkpoint++
	if int(c.checkpoint) == len(m.points) {
		c.checkpoint = 0
		c.lap++
		if c.lap >= m.laps {
			c.finish = now.Sub(m.start)
			if c.finish <= 0 {
				c.finish = time.Millisecond
			}
			if m.trialKey != "" {
				m.trialFinished = now
			}
		}
	}
	m.clients[key] = c
	m.bump()
	if c.finish > 0 {
		m.syncPartyRace(now)
	}
}

// Only exact accepted self WorldPlayer metadata is eligible. Once observed,
// that identity cannot downgrade to legacy pose-only mode during the same
// host session, even after its peer endpoint disappears and reconnects.
func copsBodyReady(e WorldEntity, id uint64, now time.Time) bool {
	return id != 0 && e.ID == id && e.Owner == id && e.Kind == worldPlayer &&
		e.Op != worldDespawn && e.Health != 0 && !e.Seen.IsZero() && !now.Before(e.Seen) &&
		now.Sub(e.Seen) <= modCopsFresh &&
		e.State&(128|worldParticipationUnavailable|worldPlayerMotionStale) == 0
}

func (m *onlineModules) clearCopsBodyHold(id uint64) {
	if !m.cops || !m.copsFinished.IsZero() {
		return
	}
	for key := range m.copsPlayers {
		r := m.clients[key]
		if r.role != 2 || r.captured {
			continue
		}
		if id == 0 || r.id == id || (r.holdKey != "" && m.clients[r.holdKey].id == id) {
			r.holdKey = ""
			r.holdSince, r.holdLast = time.Time{}, time.Time{}
			m.clients[key] = r
		}
	}
}

func (m *onlineModules) noteCopsBody(id uint64) {
	if !m.copsBodyStrictAll && !m.copsBodySeen[id] {
		// Bound identity memory even if a trusted-LAN participant churns IDs.
		// Never evict a latched identity to silently regain the legacy path.
		if len(m.copsBodySeen) >= 64 {
			m.copsBodyStrictAll = true
			m.clearCopsBodyHold(0)
			return
		}
		if m.copsBodySeen == nil {
			m.copsBodySeen = make(map[uint64]bool)
		}
		m.copsBodySeen[id] = true
		m.clearCopsBodyHold(id) // prior pose-only time is not verified time
	}
}

// Called only after accepted owner body metadata. Invalid or interrupted
// readiness clears the current hold immediately, including when a short
// death/control loss occurred between two valid LLN3 packets.
func (m *onlineModules) observeCopsBody(previous, current WorldEntity, now time.Time) {
	if current.ID == 0 || current.ID != current.Owner || current.Kind != worldPlayer {
		return
	}
	m.noteCopsBody(current.ID)
	if !copsBodyReady(previous, current.ID, now) || !copsBodyReady(current, current.ID, now) {
		m.clearCopsBodyHold(current.ID)
	}
}

// Cops & Robbers uses accepted fresh poses only; no client-supplied scores.
// A captured runner contributes one point. If a team leaves, the round aborts.
// Continuous proximity to the same police player is required (no stale hold).
func (m *onlineModules) copsPose(peers map[string]nativePeer, world map[uint64]WorldEntity, now time.Time) {
	if !m.cops || !m.copsFinished.IsZero() {
		return
	}
	// An existing exact-owner observation can predate Cops configuration or
	// the host assignment. Latch it before taking a copy of any runner hold.
	for k := range m.copsPlayers {
		if p, ok := peers[k]; ok && p.id == m.clients[k].id {
			if body, found := world[p.id]; found && body.ID == p.id && body.Owner == p.id && body.Kind == worldPlayer {
				m.noteCopsBody(p.id)
			}
		}
	}
	position := func(k string) (modPoint, bool) {
		p, ok := peers[k]
		if !ok || p.id != m.clients[k].id || p.seen.Before(m.start) || p.seen.After(now) || now.Sub(p.seen) > modCopsFresh {
			return modPoint{}, false
		}
		if (m.copsBodyStrictAll || m.copsBodySeen[p.id]) && !copsBodyReady(world[p.id], p.id, now) {
			return modPoint{}, false
		}
		return modPoint{math.Float32frombits(binary.BigEndian.Uint32(p.data[20:24])), math.Float32frombits(binary.BigEndian.Uint32(p.data[24:28])), math.Float32frombits(binary.BigEndian.Uint32(p.data[28:32]))}, true
	}
	remaining := 0
	for k := range m.copsPlayers {
		r := m.clients[k]
		if r.role != 2 || r.captured {
			continue
		}
		remaining++
		pos, valid := position(k)
		candidate := ""
		if valid {
			for q := range m.copsPlayers {
				if m.clients[q].role != 1 {
					continue
				}
				other, ok := position(q)
				if ok && modDistance(pos, other) <= modCopsRadius && (candidate == "" || q == r.holdKey || candidate != r.holdKey && q < candidate) {
					candidate = q
				}
			}
		}
		if candidate == "" {
			r.holdSince, r.holdLast = time.Time{}, time.Time{}
			r.holdKey = ""
		} else {
			// Only paired accepted samples earn hold time. Spectators and one-sided
			// updates cannot extend it; a returning participant cannot hide a gap.
			through := peers[k].seen
			if police := peers[candidate].seen; police.Before(through) {
				through = police
			}
			if candidate != r.holdKey || now.Sub(r.holdLast) > modCopsFresh || through.Before(r.holdLast) {
				r.holdKey = candidate
				r.holdSince = now
			} else if through.Sub(r.holdSince) >= modCopsHold {
				r.captured = true
				remaining--
				m.bump()
			}
			r.holdLast = through
		}
		m.clients[k] = r
	}
	if remaining == 0 {
		m.copsFinished = now
		m.copsElapsed = now.Sub(m.start)
		m.bump()
	}
}
func modDriverPosition(p nativePeer) (modPoint, bool) {
	car, owner, seat := vehicle(p.data[:])
	if car == 0 || owner != p.id || seat != 0 {
		return modPoint{}, false
	}
	return modPoint{math.Float32frombits(binary.BigEndian.Uint32(p.data[20:24])), math.Float32frombits(binary.BigEndian.Uint32(p.data[24:28])), math.Float32frombits(binary.BigEndian.Uint32(p.data[28:32]))}, true
}

// Cooperative arcade checkpoint convoy. No NPCs, damage or mission mutation.
// All enrolled drivers must reach each shared gate together.
func (m *onlineModules) vipPose(peers map[string]nativePeer, now time.Time) {
	if m.vipKey == "" || !m.vipFinished.IsZero() {
		return
	}
	leader := m.clients[m.vipKey]
	if int(leader.checkpoint) >= len(m.points) {
		return
	}
	target := m.points[leader.checkpoint]
	for k := range m.vipPlayers {
		p, ok := peers[k]
		// Only fresh accepted poses after the current gate opened can advance it.
		if !ok || p.id != m.clients[k].id || !p.seen.After(m.vipGateOpened) || p.seen.After(now) || now.Sub(p.seen) > modCopsFresh {
			return
		}
		pos, ok := modDriverPosition(p)
		if !ok {
			return
		}
		radius := modVIPRadius
		if k == m.vipKey {
			radius = modCheckpointRadius
		}
		if modDistance(pos, target) > radius {
			return
		}
	}
	m.vipGateOpened = now
	next := leader.checkpoint + 1
	done := int(next) == len(m.points)
	elapsed := now.Sub(m.start)
	for k := range m.vipPlayers {
		c := m.clients[k]
		if done {
			c.checkpoint = 0
			c.lap = 1
			c.finish = elapsed
			if c.finish <= 0 {
				c.finish = time.Millisecond
			}
		} else {
			c.checkpoint = next
		}
		m.clients[k] = c
	}
	if done {
		m.vipWon = true
		m.vipFinished = now
		m.vipElapsed = elapsed
	}
	m.bump()
}
func (m *onlineModules) packet(key string, now time.Time, waypoint hostWaypoint) []byte {
	b := make([]byte, modPacket)
	copy(b, "LLM1DN00")
	b[8] = modVersion
	if !m.start.IsZero() {
		b[9] = 1
		if m.trialKey != "" {
			b[9] = 2
		}
		if m.zombieKey != "" {
			b[9] = 5
			b[46] = 1
			if !m.zombieFinished.IsZero() {
				if m.zombieCount == modZombieTotal {
					b[46] = 2
				} else {
					b[46] = 3
				}
			}
			binary.BigEndian.PutUint32(b[60:64], m.zombieToken)
			b[33] = m.zombieCount
		}
		if m.vipKey != "" {
			b[9] = 4
			b[46] = 1
			if !m.vipFinished.IsZero() {
				if m.vipWon {
					b[46] = 2
				} else {
					b[46] = 3
				}
			}
		}
		if m.cops {
			b[9] = 3
			if m.copsFinished.IsZero() {
				b[46] = 1
			} else {
				b[46] = 2
			}
		}
	}
	supported := modSupported
	if q, ok := m.taxiProofs[key]; ok && q.epoch == m.epoch && !q.seen.IsZero() && !now.Before(q.seen) && now.Sub(q.seen) <= cargoProofLoss {
		supported |= modTaxiProofCapability
	}
	if q, ok := m.humanTaxiProofs[key]; ok && q.epoch == m.epoch && !q.seen.IsZero() && !now.Before(q.seen) && now.Sub(q.seen) <= cargoProofLoss {
		supported |= modHumanTaxiCapability
	}
	binary.BigEndian.PutUint16(b[10:12], supported)
	binary.BigEndian.PutUint16(b[12:14], m.mask)
	binary.BigEndian.PutUint64(b[16:24], m.host)
	binary.BigEndian.PutUint32(b[24:28], m.epoch)
	binary.BigEndian.PutUint32(b[28:32], m.revision)
	if m.job != nil {
		m.job.packet(b, key, now)
		return b
	}
	if m.start.IsZero() && m.mask&modJobs != 0 {
		binary.BigEndian.PutUint32(b[60:64], uint32(len(m.jobRoute)))
	}
	c := m.clients[key]
	participant := m.participating(key, c)
	b[47] = c.role
	if participant {
		b[32] = 1
		b[33] = c.checkpoint
		b[34] = c.lap
		binary.BigEndian.PutUint32(b[36:40], uint32(c.finish/time.Millisecond))
	}
	b[35] = m.laps
	if m.zombieKey != "" {
		b[33] = m.zombieCount
	}
	if !m.start.IsZero() {
		elapsed := now.Sub(m.start)
		if !m.raceFinished.IsZero() {
			elapsed = m.raceElapsed
		}
		if !m.trialFinished.IsZero() {
			elapsed = m.clients[m.trialKey].finish
		}
		if m.zombieKey != "" && !m.zombieFinished.IsZero() {
			elapsed = m.zombieElapsed
		}
		if m.vipKey != "" && !m.vipFinished.IsZero() {
			elapsed = m.vipElapsed
		}
		if m.cops && !m.copsFinished.IsZero() {
			elapsed = m.copsElapsed
		}
		binary.BigEndian.PutUint32(b[40:44], uint32(elapsed/time.Millisecond))
	}
	if !m.start.IsZero() && participant && c.finish == 0 && (m.vipKey == "" || m.vipFinished.IsZero()) && int(c.checkpoint) < len(m.points) {
		b[44] = 1
		p := m.points[c.checkpoint]
		for i, v := range []float32{p.x, p.y, p.z} {
			binary.BigEndian.PutUint32(b[48+i*4:52+i*4], math.Float32bits(v))
		}
	}
	if b[44] == 0 && m.mask&modGPS != 0 && waypoint.present && waypoint.id == m.host && now.Sub(waypoint.seen) <= nativeTTL {
		b[44] = 2
		for i, v := range []float32{waypoint.x, waypoint.y, waypoint.z} {
			binary.BigEndian.PutUint32(b[48+i*4:52+i*4], math.Float32bits(v))
		}
	}
	// Stable per-recipient sorted standings, max four, numeric peer IDs only.
	type row struct {
		id              uint64
		lap, checkpoint byte
		finish          time.Duration
		role            byte
		captured        bool
	}
	rows := make([]row, 0, nativeCap)
	for k, q := range m.clients {
		if m.participating(k, q) || m.start.IsZero() && q.role != 0 {
			role := q.role
			if m.zombieKey != "" {
				if k == m.zombieKey {
					role = 5
				} else {
					role = 6
				}
			}
			rows = append(rows, row{q.id, q.lap, q.checkpoint, q.finish, role, q.captured})
		}
	}
	for i := 1; i < len(rows); i++ {
		for j := i; j > 0 && rows[j].id < rows[j-1].id; j-- {
			rows[j], rows[j-1] = rows[j-1], rows[j]
		}
	}
	if len(rows) > nativeCap {
		rows = rows[:nativeCap]
	}
	b[45] = byte(len(rows))
	for i, r := range rows {
		o := 64 + i*16
		binary.BigEndian.PutUint64(b[o:o+8], r.id)
		b[o+8], b[o+9], b[o+10] = r.lap, r.checkpoint, r.role
		if r.captured {
			b[o+11] = 1
		}
		binary.BigEndian.PutUint32(b[o+12:o+16], uint32(r.finish/time.Millisecond))
	}
	return b
}
