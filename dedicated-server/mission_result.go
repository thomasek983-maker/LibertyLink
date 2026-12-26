package main

import (
	"encoding/binary"
	"time"
)

// LLS7 is explicit post-native host result telemetry, not a save or reward.
// Once accepted an attempt's result cannot be replaced or refreshed by a replay.
const missionResultSize = 32
const resultTTL = 8 * time.Second

type missionResultSample struct {
	id                uint64
	epoch, seq        uint32
	candidate, status byte
}
type hostMissionResult struct {
	missionResultSample
	seen        time.Time
	activeID    uint64
	activeEpoch uint32
}

func nextStoryEpoch(e uint32) uint32 {
	e++
	if e == 0 {
		e = 1
	}
	return e
}
func resultEpochMatches(h storyHost, e uint32) bool {
	return h.id != 0 && e != 0 && ((h.active && h.epoch == e) || (!h.active && h.epoch == nextStoryEpoch(e)))
}
func parseMissionResult(b []byte) (missionResultSample, bool) {
	var s missionResultSample
	if len(b) != missionResultSize || string(b[:8]) != "LLS7UP00" || b[24] > maxMissionCandidate || b[25] > 3 {
		return s, false
	}
	for _, v := range b[26:] {
		if v != 0 {
			return s, false
		}
	}
	s.id = binary.BigEndian.Uint64(b[8:16])
	s.epoch = binary.BigEndian.Uint32(b[16:20])
	s.seq = binary.BigEndian.Uint32(b[20:24])
	s.candidate = b[24]
	s.status = b[25]
	return s, s.id != 0 && ((s.status == 0 && s.epoch == 0 && s.seq == 0 && s.candidate == 0) || (s.status != 0 && s.epoch != 0 && s.seq != 0 && s.candidate != 0))
}
func syncMissionResult(r *hostMissionResult, h storyHost) {
	if r.activeID != h.id || h.id == 0 {
		*r = hostMissionResult{activeID: h.id}
	}
	if h.active && r.activeEpoch != h.epoch {
		*r = hostMissionResult{activeID: h.id, activeEpoch: h.epoch}
	}
	if !resultEpochMatches(h, r.activeEpoch) {
		*r = hostMissionResult{activeID: h.id}
	}
}
func applyMissionResult(r *hostMissionResult, h storyHost, p nativePeer, s missionResultSample, now time.Time) bool {
	syncMissionResult(r, h)
	if s.status == 0 || s.candidate == 0 || s.candidate > maxMissionCandidate || s.status > 3 || s.seq == 0 || !resultEpochMatches(h, s.epoch) || s.epoch != r.activeEpoch || r.activeID != h.id || r.status != 0 ||
		h.id != s.id || p.id != s.id || p.address == nil || p.address.String() != h.endpoint || now.Sub(h.seen) > nativeTTL || now.Sub(p.seen) > nativeTTL {
		return false
	}
	r.missionResultSample = s
	r.seen = now
	return true
}
func missionResultPacket(r hostMissionResult, now time.Time) []byte {
	b := make([]byte, missionResultSize)
	copy(b, "LLS7DN00")
	if r.status == 0 || now.Before(r.seen) || now.Sub(r.seen) >= resultTTL {
		return b
	}
	binary.BigEndian.PutUint64(b[8:16], r.id)
	binary.BigEndian.PutUint32(b[16:20], r.epoch)
	binary.BigEndian.PutUint32(b[20:24], r.seq)
	b[24] = r.candidate
	b[25] = r.status
	return b
}

// A terminal native closes the network-owned objective slice until the relay
// observes a new active mission epoch. It is not permission to change scripts.
func missionAttemptTerminal(r hostMissionResult, h storyHost) bool {
	return h.active && h.id != 0 && r.id == h.id && r.epoch == h.epoch && r.status != 0
}

// Retain the event's replay barrier for late joiners while its attempt is
// current, including the immediately following inactive epoch. LLS7DN01
// contains the same event without a fresh UI cue. Returning an empty packet
// after expiry would let a delayed LLS7DN00 appear new to a rejoining client.
func missionResultPacketForStory(r hostMissionResult, h storyHost, now time.Time) []byte {
	b := missionResultPacket(r, now)
	if b[25] != 0 || r.status == 0 || r.id != h.id || !resultEpochMatches(h, r.epoch) {
		return b
	}
	copy(b, "LLS7DN01")
	binary.BigEndian.PutUint64(b[8:16], r.id)
	binary.BigEndian.PutUint32(b[16:20], r.epoch)
	binary.BigEndian.PutUint32(b[20:24], r.seq)
	b[24] = r.candidate
	b[25] = r.status
	return b
}
