package main

import (
	"encoding/binary"
	"math"
	"time"
)

const missionRouteSize = 40
const missionRouteVerifiedSize = 44

type routeSample struct {
	id                uint64
	epoch, seq        uint32
	present           bool
	xyz               [3]float32
	verified          bool
	candidate         byte
	candidateRevision uint32
	ageReply bool
}
type hostMissionRoute struct {
	routeSample
	revision     uint32
	sequenceSeen bool
	seen         time.Time
}

func parseMissionRoute(b []byte) (routeSample, bool) {
	var s routeSample
	s.ageReply = len(b) == missionRouteVerifiedSize && string(b[:8]) == "LLS6UP02"
	verified := s.ageReply || len(b) == missionRouteVerifiedSize && string(b[:8]) == "LLS6UP01"
	if !verified && (len(b) != missionRouteSize || string(b[:8]) != "LLS6UP00") {
		return s, false
	}
	if b[24] > 1 || (!verified && b[25] != 0) || b[26] != 0 || b[27] != 0 {
		return s, false
	}
	s.id = binary.BigEndian.Uint64(b[8:16])
	s.epoch = binary.BigEndian.Uint32(b[16:20])
	s.seq = binary.BigEndian.Uint32(b[20:24])
	s.present = b[24] == 1
	s.verified = verified
	if verified {
		s.candidate = b[25]
		s.candidateRevision = binary.BigEndian.Uint32(b[40:44])
		if s.seq == 0 || s.candidate > maxMissionCandidate || (s.present && (s.candidate == 0 || s.candidateRevision == 0)) || (!s.present && (s.candidate != 0 || s.candidateRevision != 0)) {
			return s, false
		}
	}
	for i := range s.xyz {
		v := math.Float32frombits(binary.BigEndian.Uint32(b[28+4*i : 32+4*i]))
		if math.IsNaN(float64(v)) || math.IsInf(float64(v), 0) || math.Abs(float64(v)) > 10000 || (!s.present && v != 0) {
			return s, false
		}
		s.xyz[i] = v
	}
	return s, s.id != 0 && s.epoch != 0
}
func (r *hostMissionRoute) advance() {
	r.revision++
	if r.revision == 0 {
		r.revision = 1
	}
}
func syncMissionRoute(r *hostMissionRoute, h storyHost, now time.Time) {
	if !h.active || h.id == 0 {
		*r = hostMissionRoute{}
		return
	}
	if r.id != h.id || r.epoch != h.epoch {
		*r = hostMissionRoute{routeSample: routeSample{id: h.id, epoch: h.epoch}}
		return
	}
	if r.present && now.Sub(r.seen) > nativeTTL {
		r.present = false
		r.xyz = [3]float32{}
		r.candidate, r.candidateRevision = 0, 0
		r.advance()
	}
}
func routeCandidateMatches(s routeSample, h storyHost, m hostMissionCandidate, now time.Time) bool {
	return !s.verified || !s.present || (m.id == h.id && m.epoch == h.epoch && m.candidate == s.candidate && m.revision == s.candidateRevision && !m.seen.IsZero() && !now.Before(m.seen) && now.Sub(m.seen) <= nativeTTL)
}
func syncVerifiedMissionRoute(r *hostMissionRoute, h storyHost, m hostMissionCandidate, now time.Time) {
	syncMissionRoute(r, h, now)
	if !routeCandidateMatches(r.routeSample, h, m, now) {
		r.present = false
		r.xyz = [3]float32{}
		r.candidate, r.candidateRevision = 0, 0
		r.advance()
	}
}
func applyMissionRoute(r *hostMissionRoute, h storyHost, p nativePeer, s routeSample, now time.Time) bool {
	return applyVerifiedMissionRoute(r, h, hostMissionCandidate{}, p, s, now)
}
func applyVerifiedMissionRoute(r *hostMissionRoute, h storyHost, m hostMissionCandidate, p nativePeer, s routeSample, now time.Time) bool {
	syncVerifiedMissionRoute(r, h, m, now)
	if !h.active || h.id == 0 || h.id != p.id || s.id != p.id || s.epoch != h.epoch || p.address == nil || p.address.String() != h.endpoint || now.Before(h.seen) || now.Before(p.seen) || now.Sub(h.seen) > nativeTTL || now.Sub(p.seen) > nativeTTL {
		return false
	}
	// Validate before consuming a sequence, including direct callers.
	if s.verified && (s.seq == 0 || s.candidate > maxMissionCandidate || (s.present && (s.candidate == 0 || s.candidateRevision == 0)) || (!s.present && (s.candidate != 0 || s.candidateRevision != 0))) { return false }
	for _,v:=range s.xyz { if math.IsNaN(float64(v))||math.IsInf(float64(v),0)||math.Abs(float64(v))>10000||(!s.present&&v!=0){return false} }
	if (r.verified && !s.verified) || (r.sequenceSeen && !nativeNewer(s.seq, r.seq)) { return false }
	matches := routeCandidateMatches(s, h, m, now)
	if r.sequenceSeen && now.Sub(r.seen)<250*time.Millisecond {
		if !s.verified { return false } // retain old legacy throttling/ordering behavior
		// A validated newer verified observation is the watermark even if
		// publication is throttled. Retire changed/cleared destinations now;
		// an unchanged heartbeat must not refresh the original source age.
		r.seq=s.seq
		upgrade:=!r.verified
		if upgrade || (r.present&&(!matches||!s.present||s.xyz!=r.xyz||s.candidate!=r.candidate||s.candidateRevision!=r.candidateRevision)) {
			r.verified=true;r.present=false;r.xyz=[3]float32{};r.candidate=0;r.candidateRevision=0;r.advance()
		}
		return false
	}
	if !matches {
		s.present = false
		s.xyz = [3]float32{}
		s.candidate, s.candidateRevision = 0, 0
	}
	// Verified positive heartbeats carry a new observation revision even
	// when the coordinate is unchanged. Polling/replay never refreshes it.
	// Legacy change-only revision behavior remains byte compatible.
	if s.verified || !r.sequenceSeen || s.present != r.present || s.xyz != r.xyz || s.verified != r.verified || s.candidate != r.candidate || s.candidateRevision != r.candidateRevision {
		r.advance()
	}
	r.routeSample = s
	r.sequenceSeen = true
	r.seen = now
	return matches
}
func missionRoutePacket(r hostMissionRoute) []byte {
	b := make([]byte, missionRouteSize)
	copy(b, "LLS6DN00")
	binary.BigEndian.PutUint64(b[8:16], r.id)
	binary.BigEndian.PutUint32(b[16:20], r.epoch)
	binary.BigEndian.PutUint32(b[20:24], r.revision)
	if r.present {
		b[24] = 1
	}
	for i, v := range r.xyz {
		binary.BigEndian.PutUint32(b[28+4*i:32+4*i], math.Float32bits(v))
	}
	return b
}

// A new client never treats an old, unbound route as a verified observation.
func verifiedMissionRoutePacket(r hostMissionRoute) []byte {
	if !r.verified {
		r.present = false
		r.xyz = [3]float32{}
		r.candidate, r.candidateRevision = 0, 0
	}
	b := make([]byte, missionRouteVerifiedSize)
	copy(b, missionRoutePacket(r))
	copy(b, "LLS6DN01")
	if r.present {
		b[25] = r.candidate
		binary.BigEndian.PutUint32(b[40:44], r.candidateRevision)
	}
	return b
}

// UP02 preserves the verified uplink. DN02 echoes member/sequence and
// includes ceil age of the relay's last accepted verified observation.
// Aged route guides use the same 1500ms bound as the native marker.
func agedMissionRoutePacket(r hostMissionRoute,requester uint64,request uint32,now time.Time)[]byte{
 age:=uint16(0)
 if r.present{
  elapsed:=now.Sub(r.seen)
  if !r.verified||r.seen.IsZero()||elapsed<0||elapsed>=1500*time.Millisecond{r.present=false;r.xyz=[3]float32{};r.candidate=0;r.candidateRevision=0}else{
   age=uint16((elapsed+time.Millisecond-1)/time.Millisecond)
   if age>=1500{r.present=false;r.xyz=[3]float32{};r.candidate=0;r.candidateRevision=0;age=0}
  }
 }
 verified:=verifiedMissionRoutePacket(r);b:=make([]byte,len(verified)+12);copy(b[:44],verified);copy(b,"LLS6DN02")
 binary.BigEndian.PutUint16(b[26:28],age);binary.BigEndian.PutUint32(b[44:48],request);binary.BigEndian.PutUint64(b[48:56],requester);return b
}
