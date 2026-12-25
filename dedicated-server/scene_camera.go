package main

import (
	"encoding/binary"
	"math"
	"time"
)

const sceneCameraSize = 56

type sceneCamera struct {
	id         uint64
	epoch, seq uint32
	candidate  byte
	pose       [7]float32
	seen       time.Time
}

func parseSceneCamera(b []byte, magic string) (sceneCamera, bool) {
	var s sceneCamera
	if len(b) != sceneCameraSize || string(b[:8]) != magic || b[25] != 0 || b[26] != 0 || b[27] != 0 {
		return s, false
	}
	s.id = binary.BigEndian.Uint64(b[8:16])
	s.epoch = binary.BigEndian.Uint32(b[16:20])
	s.seq = binary.BigEndian.Uint32(b[20:24])
	s.candidate = b[24]
	if s.id == 0 || s.epoch == 0 || s.seq == 0 || s.candidate > maxMissionCandidate {
		return s, false
	}
	for i := range s.pose {
		v := math.Float32frombits(binary.BigEndian.Uint32(b[28+4*i:]))
		s.pose[i] = v
		if math.IsNaN(float64(v)) || math.IsInf(float64(v), 0) || (s.candidate == 0 && v != 0) || (i < 3 && math.Abs(float64(v)) > 10000) || (i >= 3 && i < 6 && math.Abs(float64(v)) > 360) {
			return s, false
		}
	}
	if s.candidate != 0 && (s.pose[6] < 5 || s.pose[6] > 120) {
		return s, false
	}
	return s, true
}
func sceneCameraPacket(s sceneCamera, magic string) []byte {
	b := make([]byte, sceneCameraSize)
	copy(b, magic)
	binary.BigEndian.PutUint64(b[8:], s.id)
	binary.BigEndian.PutUint32(b[16:], s.epoch)
	binary.BigEndian.PutUint32(b[20:], s.seq)
	b[24] = s.candidate
	for i, v := range s.pose {
		binary.BigEndian.PutUint32(b[28+4*i:], math.Float32bits(v))
	}
	return b
}
func applySceneCamera(s *sceneCamera, h storyHost, m hostMissionCandidate, p nativePeer, next sceneCamera, now time.Time) bool {
	if !h.active || h.id == 0 || p.address == nil || p.address.String() != h.endpoint || p.id != h.id || now.Sub(h.seen) > nativeTTL || next.id != h.id || next.epoch != h.epoch || now.Sub(p.seen) > nativeTTL {
		return false
	}
	if next.candidate != 0 && (m.id != h.id || m.epoch != h.epoch || m.candidate != next.candidate || now.Sub(m.seen) > 1500*time.Millisecond) {
		return false
	}
	if s.id == next.id && s.epoch == next.epoch && int32(next.seq-s.seq) <= 0 {
		return false
	}
	next.seen = now
	*s = next
	return true
}
func syncSceneCamera(s *sceneCamera, h storyHost) {
	if s.id != h.id || s.epoch != h.epoch || !h.active {
		*s = sceneCamera{}
	}
}
func currentSceneCamera(s sceneCamera, now time.Time) bool {
	return s.id != 0 && !s.seen.IsZero() && !now.Before(s.seen) && now.Sub(s.seen) < 750*time.Millisecond
}
