package main

import (
	"encoding/binary"
	"math"
	"time"
)

const sceneCameraSize = 56
const verifiedSceneCameraSize = 60

type sceneCamera struct {
	id         uint64
	epoch, seq uint32
	candidate  byte
	pose       [7]float32
	seen       time.Time
	verified bool
	candidateRevision uint32
}

func parseSceneCamera(b []byte, magic string) (sceneCamera, bool) {
	var s sceneCamera
	s.verified = magic == "LLSCUP02" || magic == "LLSCDN02" || magic == "LLSCUP03"
	size := sceneCameraSize
	if s.verified { size = verifiedSceneCameraSize }
	if len(b) != size || string(b[:8]) != magic || b[25] != 0 || b[26] != 0 || b[27] != 0 {
		return s, false
	}
	s.id = binary.BigEndian.Uint64(b[8:16])
	s.epoch = binary.BigEndian.Uint32(b[16:20])
	s.seq = binary.BigEndian.Uint32(b[20:24])
	s.candidate = b[24]
	if s.verified {
		s.candidateRevision = binary.BigEndian.Uint32(b[56:60])
		if (s.candidate == 0) != (s.candidateRevision == 0) { return s, false }
	}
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
	size := sceneCameraSize
	if magic == "LLSCUP02" || magic == "LLSCDN02" || magic == "LLSCUP03" {
		size = verifiedSceneCameraSize
		if !s.verified { withdrawSceneCamera(&s) }
	} else if s.verified {
		// A legacy receiver cannot verify candidate revision.
		withdrawSceneCamera(&s)
	}
	b := make([]byte, size)
	copy(b, magic)
	binary.BigEndian.PutUint64(b[8:], s.id)
	binary.BigEndian.PutUint32(b[16:], s.epoch)
	binary.BigEndian.PutUint32(b[20:], s.seq)
	b[24] = s.candidate
	for i, v := range s.pose {
		binary.BigEndian.PutUint32(b[28+4*i:], math.Float32bits(v))
	}
	if size == verifiedSceneCameraSize { binary.BigEndian.PutUint32(b[56:60], s.candidateRevision) }
	return b
}

// A retained camera is specific to the exact observed mission candidate.
// An explicit ambiguity/change/expiry is a one-way withdrawal of that
// sample, not a temporary hide that can resurrect if the ID returns.
func sceneCameraCandidateMatches(m hostMissionCandidate, h storyHost, candidate byte, now time.Time) bool {
	return candidate == 0 || (m.id == h.id && m.epoch == h.epoch && m.candidate == candidate && !m.seen.IsZero() && !now.Before(m.seen) && now.Sub(m.seen) <= 1500*time.Millisecond)
}
func verifiedSceneCameraMatches(s sceneCamera, h storyHost, m hostMissionCandidate, now time.Time) bool {
	return sceneCameraCandidateMatches(m,h,s.candidate,now) && (!s.verified || s.candidate == 0 || (s.candidateRevision != 0 && s.candidateRevision == m.revision))
}
func withdrawSceneCamera(s *sceneCamera) {
	s.candidate = 0
	s.candidateRevision = 0
	s.pose = [7]float32{}
	// Keep host sequence and timestamp. Never fabricate a new sequence or
	// refresh freshness on a relay-derived withdrawal.
}
func syncSceneCameraCandidate(s *sceneCamera, h storyHost, m hostMissionCandidate, now time.Time) {
	syncSceneCamera(s, h)
	if !verifiedSceneCameraMatches(*s,h,m,now) {
		withdrawSceneCamera(s)
	}
}
func applySceneCamera(s *sceneCamera, h storyHost, m hostMissionCandidate, p nativePeer, next sceneCamera, now time.Time) bool {
	if !h.active || h.id == 0 || p.address == nil || p.address.String() != h.endpoint || p.id != h.id || now.Before(h.seen) || now.Before(p.seen) || now.Sub(h.seen) > nativeTTL || next.id != h.id || next.epoch != h.epoch || now.Sub(p.seen) > nativeTTL {
		return false
	}
	syncSceneCameraCandidate(s, h, m, now)
	if s.id == next.id && s.epoch == next.epoch && ((s.verified && !next.verified) || int32(next.seq-s.seq) <= 0) {
		return false
	}
	if !verifiedSceneCameraMatches(next,h,m,now) {
		// Consume a validated mismatched newer sample. Do not copy stale pose
		// or make a prior camera appear fresh under the new sequence.
		s.id, s.epoch, s.seq = next.id, next.epoch, next.seq
		s.verified = next.verified
		withdrawSceneCamera(s)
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

// UP03 keeps the verified uplink layout. DN03 reserves its extension for
// the requesting member+sequence and conservative age at the relay.
func agedSceneCameraPacket(s sceneCamera,requester uint64,request uint32,now time.Time)[]byte{
 age:=uint16(0)
 if s.candidate!=0{
  elapsed:=now.Sub(s.seen)
  if !s.verified||s.seen.IsZero()||elapsed<0||elapsed>=750*time.Millisecond{withdrawSceneCamera(&s)}else{
   age=uint16((elapsed+time.Millisecond-1)/time.Millisecond)
   if age>=750{withdrawSceneCamera(&s);age=0}
  }
 }
 verified:=sceneCameraPacket(s,"LLSCDN02");b:=make([]byte,len(verified)+12);copy(b[:60],verified);copy(b,"LLSCDN03")
 binary.BigEndian.PutUint16(b[25:27],age);binary.BigEndian.PutUint32(b[60:64],request);binary.BigEndian.PutUint64(b[64:72],requester);return b
}
