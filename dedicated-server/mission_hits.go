package main

import (
	"encoding/binary"
	"math"
	"time"
)

// LLS9 is the bounded, host-authorized guest hit observation for actual
// hostile mission peds. A receipt consumes an observation (even if dropped);
// accepted events are retried to the host until exactly acknowledged or stale.
const missionHitSize = 40
const verifiedMissionHitSize = 48
const missionHitMax = 40
const missionHitTTL = 2 * time.Second
const missionHitRate = 250 * time.Millisecond
const worldParticipationUnavailable uint16 = 0x2000

type missionHit struct {
	sender, host       uint64
	epoch, seq, serial uint32
	damage, candidate  byte
 candidateRevision,pollNonce uint32
}
type hitGuestState struct {
	seq      uint32
	seen     time.Time
	pending  missionHit
	accepted time.Time
}
type missionHitState struct {
	host   uint64
	epoch  uint32
	guests map[uint64]hitGuestState
}

func validMissionHit(h missionHit) bool {
	return h.sender != 0 && h.host != 0 && h.sender != h.host && h.epoch != 0 && h.seq != 0 && h.serial != 0 && h.damage != 0 && h.damage <= missionHitMax && h.candidate != 0 && h.candidate <= maxMissionCandidate
}
func verifiedHitMagic(magic string)bool{
 switch magic{case "LLS9HIT1","LLS9POL1","LLS9ACK1","LLS9EVT1","LLS9RCP1":return true};return false
}
func parseMissionHit(b []byte, magic string) (missionHit, bool) {
 var h missionHit
 verified:=verifiedHitMagic(magic);size:=missionHitSize;if verified{size=verifiedMissionHitSize}
 if len(b)!=size||string(b[:8])!=magic||b[38]!=0||b[39]!=0{return h,false}
 h=missionHit{sender:binary.BigEndian.Uint64(b[8:16]),host:binary.BigEndian.Uint64(b[16:24]),epoch:binary.BigEndian.Uint32(b[24:28]),seq:binary.BigEndian.Uint32(b[28:32]),serial:binary.BigEndian.Uint32(b[32:36]),damage:b[36],candidate:b[37]}
 if verified{h.candidateRevision=binary.BigEndian.Uint32(b[40:44]);h.pollNonce=binary.BigEndian.Uint32(b[44:48])}
 if magic=="LLS9POLL"||magic=="LLS9POL1"{return h,h.sender!=0&&h.sender==h.host&&h.epoch!=0&&h.seq==0&&h.serial==0&&h.damage==0&&h.candidate==0&&h.candidateRevision==0&&(!verified||h.pollNonce!=0)}
 delivery:=magic=="LLS9EVT1"||magic=="LLS9ACK1"
 return h,validMissionHit(h)&&(!verified||h.candidateRevision!=0&&(h.pollNonce!=0)==delivery)
}
func missionHitPacket(magic string,h missionHit)[]byte{
 size:=missionHitSize;if verifiedHitMagic(magic){size=verifiedMissionHitSize}
 b:=make([]byte,size);copy(b,magic)
 binary.BigEndian.PutUint64(b[8:16],h.sender);binary.BigEndian.PutUint64(b[16:24],h.host);binary.BigEndian.PutUint32(b[24:28],h.epoch);binary.BigEndian.PutUint32(b[28:32],h.seq);binary.BigEndian.PutUint32(b[32:36],h.serial);b[36]=h.damage;b[37]=h.candidate
 if size==verifiedMissionHitSize{binary.BigEndian.PutUint32(b[40:44],h.candidateRevision);binary.BigEndian.PutUint32(b[44:48],h.pollNonce)};return b
}
func syncMissionHits(s *missionHitState, h storyHost, now time.Time) {
	if !h.active || h.id == 0 {
		*s = missionHitState{}
		return
	}
	if s.host != h.id || s.epoch != h.epoch {
		*s = missionHitState{host: h.id, epoch: h.epoch, guests: make(map[uint64]hitGuestState)}
		return
	}
	for id, g := range s.guests {
		if g.pending.seq != 0 && now.Sub(g.accepted) >= missionHitTTL {
			g.pending = missionHit{}
			s.guests[id] = g
		}
	}
}
func hitHostAuthorized(h storyHost, p nativePeer, event missionHit, now time.Time) bool {
	return h.active && h.id != 0 && event.host == h.id && event.epoch == h.epoch && p.id == h.id && p.address != nil && p.address.String() == h.endpoint && now.Sub(h.seen) <= nativeTTL && now.Sub(p.seen) <= nativeTTL
}
func verifiedHitParticipant(world map[uint64]WorldEntity,id uint64,now time.Time)bool{
 v,ok:=world[id];return ok&&v.Kind==worldPlayer&&v.Owner==id&&v.ID==id&&v.Op!=worldDespawn&&v.Health!=0&&!v.Seen.IsZero()&&!now.Before(v.Seen)&&now.Sub(v.Seen)<=750*time.Millisecond&&v.State&(16|64|128|worldParticipationUnavailable|worldPlayerMotionStale)==0
}
func hitActorAllowed(h storyHost, actors hostMissionActors, world map[uint64]WorldEntity, p nativePeer, event missionHit, now time.Time) bool {
	if !h.active || h.id == 0 || event.host != h.id || event.epoch != h.epoch || event.sender == h.id || p.id != event.sender || now.Sub(p.seen) > 750*time.Millisecond || now.Before(p.seen) ||
		actors.id != h.id || actors.epoch != h.epoch || now.Before(actors.seen) || now.Sub(actors.seen) > 750*time.Millisecond {
		return false
	}
	// Legacy actors and hits stay on their original path; never mix an unscoped event with a verified actor.
 if actors.verified!=(event.candidateRevision!=0){return false}
 if event.candidateRevision!=0&&(actors.candidateRevision!=event.candidateRevision||!verifiedHitParticipant(world,h.id,now)||!verifiedHitParticipant(world,p.id,now)){return false}
 if car, _, _ := vehicle(p.data[:]); car != 0 {
		return false
	}
	self, ok := world[p.id]
	if !ok || self.Kind != worldPlayer || self.Owner != p.id || self.Op == worldDespawn || self.Seen.IsZero() || now.Before(self.Seen) || now.Sub(self.Seen) > time.Second || self.Health == 0 || self.State&(16|64|128|worldParticipationUnavailable) != 0 {
		return false
	}
	for _, actor := range actors.actors {
		if binary.BigEndian.Uint32(actor[:4]) != event.serial || actor[4] != 1 || actor[5]&7 != 7 || actor[6] != event.candidate || binary.BigEndian.Uint16(actor[12:14]) == 0 {
			continue
		}
		d2 := float64(0)
		for i := 0; i < 3; i++ {
			px := float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[20+4*i : 24+4*i])))
			ax := float64(math.Float32frombits(binary.BigEndian.Uint32(actor[16+4*i : 20+4*i])))
			delta := px - ax
			d2 += delta * delta
		}
		return !math.IsNaN(d2) && !math.IsInf(d2, 0) && d2 <= 1600
	}
	return false
}
func applyMissionHit(s *missionHitState, h storyHost, actors hostMissionActors, world map[uint64]WorldEntity, p nativePeer, event missionHit, now time.Time) bool {
	syncMissionHits(s, h, now)
	if !validMissionHit(event) || event.pollNonce!=0 || !h.active || event.host != s.host || event.epoch != s.epoch || p.id != event.sender {
		return false
	}
	g, exists := s.guests[event.sender]
	if !exists && len(s.guests) >= 16 {
		return false
	}
	if exists && !nativeNewer(event.seq, g.seq) {
		return false
	}
	// Consume even a denied event so delayed retries cannot become valid hits.
	tooSoon := exists && now.Sub(g.seen) < missionHitRate
	g.seq = event.seq
	g.seen = now
	accepted := !tooSoon && g.pending.seq == 0 && hitActorAllowed(h, actors, world, p, event, now)
	if accepted {
		g.pending = event
		g.accepted = now
	}
	s.guests[event.sender] = g
	return accepted
}

// Retire an already accepted observation as soon as the relay observes a
// blocked player state or missing/stale peer, even if the host is not polling.
// Keep the sequence watermark: recovery cannot revalidate an old hit.
func pruneMissionHits(s *missionHitState, h storyHost, actors hostMissionActors, world map[uint64]WorldEntity, peers map[string]nativePeer, now time.Time) {
	syncMissionHits(s, h, now)
	for id, g := range s.guests {
		if g.pending.seq == 0 {
			continue
		}
		valid := false
		for _, p := range peers {
			if p.id == id {
				valid = hitActorAllowed(h, actors, world, p, g.pending, now)
				break
			}
		}
		if !valid {
			g.pending = missionHit{}
			s.guests[id] = g
		}
	}
}
func nextMissionHitVersion(s *missionHitState, h storyHost, actors hostMissionActors, world map[uint64]WorldEntity, peers map[string]nativePeer, now time.Time,verified bool) (missionHit, bool) {
	pruneMissionHits(s, h, actors, world, peers, now)
	var next missionHit
	var oldest time.Time
	for _, g := range s.guests {
		if g.pending.seq != 0 && (g.pending.candidateRevision!=0)==verified && (next.seq == 0 || g.accepted.Before(oldest)) {
			next = g.pending
			oldest = g.accepted
		}
	}
	return next, next.seq != 0
}

func nextMissionHit(s *missionHitState,h storyHost,actors hostMissionActors,world map[uint64]WorldEntity,peers map[string]nativePeer,now time.Time)(missionHit,bool){return nextMissionHitVersion(s,h,actors,world,peers,now,false)}

func acknowledgeMissionHit(s *missionHitState, event missionHit) {
 event.pollNonce=0 // nonce echoes this delivery; pending identity is revision-bound
	g, ok := s.guests[event.sender]
	if ok && g.pending == event {
		g.pending = missionHit{}
		s.guests[event.sender] = g
	}
}
