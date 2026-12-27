package main

import (
	"encoding/binary"
	"math"
	"time"
)

// LLS8 captures script-selected objective actors as bounded visual state.
// No raw game handles, scripts or guest commands are accepted.
const missionActorHeader = 28
const missionActorRecord = 32
const missionActorCap = 6
const missionActorTTL = 1500 * time.Millisecond

type missionActorRecordBytes [missionActorRecord]byte
type missionActorSample struct {
	id         uint64
	epoch, seq uint32
	actors     []missionActorRecordBytes
 verified bool
 candidateRevision uint32
 ageReply bool
}
type hostMissionActors struct {
	id                        uint64
	epoch, revision, sequence uint32
	sequenceSeen              bool
	seen                      time.Time
	actors                    []missionActorRecordBytes
 verified bool
 candidateRevision uint32
}

func validMissionActorRecord(d []byte) bool {
	if len(d) != missionActorRecord || binary.BigEndian.Uint32(d[:4]) == 0 || d[4] < 1 || d[4] > 2 || d[5]&^byte(7) != 0 || d[5]&2 != 0 && d[5]&1 == 0 || d[5]&4 != 0 && (d[4] != 1 || d[5]&3 != 3) ||
		d[6] == 0 || d[6] > maxMissionCandidate || d[7] != 0 || binary.BigEndian.Uint32(d[8:12]) == 0 || d[14] != 0 || d[15] != 0 {
		return false
	}
	for i := 16; i < 32; i += 4 {
		v := float64(math.Float32frombits(binary.BigEndian.Uint32(d[i : i+4])))
		limit := 10000.0
		if i == 28 {
			limit = 360
		}
		if math.IsNaN(v) || math.IsInf(v, 0) || math.Abs(v) > limit {
			return false
		}
	}
	return true
}
func parseMissionActors(b []byte) (missionActorSample, bool) {
	var s missionActorSample
 if len(b)<missionActorHeader{return s,false}
 s.ageReply=string(b[:8])=="LLS8UP02"
 s.verified=string(b[:8])=="LLS8UP01"||s.ageReply
 header:=missionActorHeader;if s.verified{header+=4}
 if (!s.verified&&string(b[:8])!="LLS8UP00")||b[24]>missionActorCap||b[25]!=0||b[26]!=0||b[27]!=0||len(b)!=header+int(b[24])*missionActorRecord{return s,false}
 if s.verified{s.candidateRevision=binary.BigEndian.Uint32(b[28:32]);if (s.candidateRevision!=0)!=(b[24]!=0){return s,false}}
	s.id = binary.BigEndian.Uint64(b[8:16])
	s.epoch = binary.BigEndian.Uint32(b[16:20])
	s.seq = binary.BigEndian.Uint32(b[20:24])
	if s.id == 0 || s.epoch == 0 || s.verified&&s.seq==0 {
		return s, false
	}
	seen := map[uint32]bool{}
	for i := 0; i < int(b[24]); i++ {
		d := b[header+i*missionActorRecord : header+(i+1)*missionActorRecord]
		serial := binary.BigEndian.Uint32(d[:4])
		if !validMissionActorRecord(d) || seen[serial] {
			return s, false
		}
		seen[serial] = true
		var r missionActorRecordBytes
		copy(r[:], d)
		s.actors = append(s.actors, r)
	}
	return s, true
}
func (a *hostMissionActors) advance() {
	a.revision++
	if a.revision == 0 {
		a.revision = 1
	}
}
func syncMissionActors(a *hostMissionActors, h storyHost, now time.Time) {
	if !h.active || h.id == 0 {
		*a = hostMissionActors{}
		return
	}
	if a.id != h.id || a.epoch != h.epoch {
		*a = hostMissionActors{id: h.id, epoch: h.epoch}
		return
	}
	if len(a.actors) > 0 && now.Sub(a.seen) > missionActorTTL {
		a.actors = nil
    a.candidateRevision=0
		a.advance()
	}
}

// A current LLS3 observation makes the candidate part of actor authority
// even while the engine's coarse mission-active epoch is unchanged. Legacy
// clients that never published LLS3 retain the old actor-only path.
func missionActorCandidateAllows(m hostMissionCandidate, h storyHost, records []missionActorRecordBytes, now time.Time) bool {
	if len(records) == 0 || !m.sequenceSeen || m.id != h.id || m.epoch != h.epoch {
		return true
	}
	if m.candidate == 0 || m.seen.IsZero() || now.Before(m.seen) || now.Sub(m.seen) > nativeTTL {
		return false
	}
	for _, r := range records {
		if r[6] != m.candidate {
			return false
		}
	}
	return true
}
func verifiedActorCandidateAllows(m hostMissionCandidate,h storyHost,revision uint32,records []missionActorRecordBytes,now time.Time)bool{
 if len(records)==0{return true}
 return revision!=0&&m.sequenceSeen&&m.id==h.id&&m.epoch==h.epoch&&m.revision==revision&&m.candidate!=0&&!m.seen.IsZero()&&!now.Before(m.seen)&&now.Sub(m.seen)<=nativeTTL&&missionActorCandidateAllows(m,h,records,now)
}
func syncMissionActorCandidate(a *hostMissionActors, h storyHost, m hostMissionCandidate, now time.Time) {
	syncMissionActors(a, h, now)
	if !missionActorCandidateAllows(m, h, a.actors, now)||a.verified&&!verifiedActorCandidateAllows(m,h,a.candidateRevision,a.actors,now) {
		a.actors = nil
    a.candidateRevision=0
		a.advance() // explicit empty snapshot; preserve uplink sequence watermark
	}
}
func applyMissionActors(a *hostMissionActors, h storyHost, m hostMissionCandidate, p nativePeer, s missionActorSample, now time.Time) bool {
	syncMissionActorCandidate(a, h, m, now)
	if !h.active || h.id == 0 || s.id != h.id || p.id != h.id || s.epoch != h.epoch || p.address == nil || p.address.String() != h.endpoint ||
		now.Before(h.seen) || now.Before(p.seen) || now.Sub(h.seen) > nativeTTL || now.Sub(p.seen) > nativeTTL || len(s.actors) > missionActorCap {
		return false
	}
	if a.verified&&!s.verified{return false}
 if s.verified&&(s.seq==0||(s.candidateRevision!=0)!=(len(s.actors)!=0)){return false}
 if a.sequenceSeen && !nativeNewer(s.seq, a.sequence) {
		return false
	}
	validated := make(map[uint32]missionActorRecordBytes, len(s.actors))
	for _, r := range s.actors {
		serial := binary.BigEndian.Uint32(r[:4])
		if _, duplicate := validated[serial]; !validMissionActorRecord(r[:]) || duplicate {
			return false
		}
		validated[serial] = r
	}
	// Consume a structurally valid but candidate-mismatched packet so that
	// a later candidate transition cannot replay the same actor observation.
	// Do not refresh the published actors' observation timestamp.
	if !missionActorCandidateAllows(m, h, s.actors, now)||s.verified&&!verifiedActorCandidateAllows(m,h,s.candidateRevision,s.actors,now) {
		a.sequence, a.sequenceSeen = s.seq, true
		return false
	}
	if a.sequenceSeen && now.Sub(a.seen) < 150*time.Millisecond {
		// Rate limiting may delay publishing a new observation, never its
		// ordering barrier. Keep only byte-identical still-present records;
		// a removed, moved, dead, changed-model or changed-health actor cannot
		// retain physical/hit authority until the next accepted heartbeat.
		a.sequence = s.seq
		if a.verified != s.verified {
			// A validated verified upgrade is sticky. A legacy record can
			// never be restamped as a verified observation by this path.
			a.verified = s.verified
			a.actors = nil
			a.candidateRevision = 0
			a.advance()
			return false
		}
		retained := a.actors[:0]
		for _, old := range a.actors {
			if latest, ok := validated[binary.BigEndian.Uint32(old[:4])]; ok && latest == old {
				retained = append(retained, old)
			}
		}
		if len(retained) != len(a.actors) {
			a.actors = retained
			if len(retained) == 0 { a.candidateRevision = 0 }
			a.advance()
		}
		// Do not refresh seen from a throttled or identical observation.
		return false
	}
	a.sequence, a.sequenceSeen, a.seen = s.seq, true, now
	a.actors = append(a.actors[:0], s.actors...)
 a.verified=s.verified;a.candidateRevision=s.candidateRevision
	a.advance()
	return true
}
func missionActorsPacket(a hostMissionActors) []byte {
	b := make([]byte, missionActorHeader+len(a.actors)*missionActorRecord)
	copy(b, "LLS8DN00")
	binary.BigEndian.PutUint64(b[8:16], a.id)
	binary.BigEndian.PutUint32(b[16:20], a.epoch)
	binary.BigEndian.PutUint32(b[20:24], a.revision)
	b[24] = byte(len(a.actors))
	for i, r := range a.actors {
		copy(b[missionActorHeader+i*missionActorRecord:], r[:])
	}
	return b
}

// v1 remains byte compatible. A v2 poll never treats legacy records as verified.
func verifiedMissionActorsPacket(a hostMissionActors)[]byte{
 if !a.verified{a.actors=nil;a.candidateRevision=0}
 legacy:=missionActorsPacket(a);b:=make([]byte,len(legacy)+4);copy(b[:missionActorHeader],legacy[:missionActorHeader]);copy(b,"LLS8DN01")
 if len(a.actors)>0{binary.BigEndian.PutUint32(b[28:32],a.candidateRevision)}
 copy(b[32:],legacy[28:]);return b
}

// UP02/DN02 retain the verified upload record layout, but the reply echoes
// the requesting member and sequence and carries ceil(relay source age ms).
// A new client can conservatively subtract its full measured round trip too.
func agedMissionActorsPacket(a hostMissionActors, requester uint64, request uint32, now time.Time) []byte {
 age := uint16(0)
 if len(a.actors)>0 {
  elapsed:=now.Sub(a.seen)
  if !a.verified || a.seen.IsZero() || elapsed<0 || elapsed>=missionActorTTL {
   a.actors=nil
   a.candidateRevision=0
  } else {
   age=uint16((elapsed+time.Millisecond-1)/time.Millisecond)
   if age>=uint16(missionActorTTL/time.Millisecond){a.actors=nil;a.candidateRevision=0;age=0}
  }
 }
 verified:=verifiedMissionActorsPacket(a)
 b:=make([]byte,len(verified)+12)
 copy(b[:32],verified[:32]);copy(b,"LLS8DN02")
 binary.BigEndian.PutUint16(b[25:27],age)
 binary.BigEndian.PutUint32(b[32:36],request)
 binary.BigEndian.PutUint64(b[36:44],requester)
 copy(b[44:],verified[32:]);return b
}
