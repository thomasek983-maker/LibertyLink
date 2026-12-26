package main

import (
	"encoding/binary"
	"time"
)

// LLS7 is explicit post-native host result telemetry, not a save or reward.
// Once accepted an attempt's result cannot be replaced or refreshed by a replay.
const missionResultSize = 32
const verifiedMissionResultSize = 36
const resultTTL = 8 * time.Second

type missionResultSample struct {
	id                uint64
	epoch, seq        uint32
	candidate, status byte
 verified bool
 candidateRevision uint32
}
type hostMissionResult struct {
	missionResultSample
	seen        time.Time
	activeID    uint64
	activeEpoch uint32
 verifiedMode bool
 witness hostMissionCandidate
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
func parseMissionResult(b []byte)(missionResultSample,bool){
 var s missionResultSample
 if len(b)!=missionResultSize&&len(b)!=verifiedMissionResultSize{return s,false}
 s.verified=len(b)==verifiedMissionResultSize
 if (!s.verified&&string(b[:8])!="LLS7UP00")||(s.verified&&string(b[:8])!="LLS7UP02")||b[24]>maxMissionCandidate||b[25]>3{return s,false}
 for _,v:=range b[26:32]{if v!=0{return s,false}}
 s.id=binary.BigEndian.Uint64(b[8:16]);s.epoch=binary.BigEndian.Uint32(b[16:20]);s.seq=binary.BigEndian.Uint32(b[20:24]);s.candidate=b[24];s.status=b[25]
 if s.verified{s.candidateRevision=binary.BigEndian.Uint32(b[32:36]);if (s.candidateRevision!=0)!=(s.status!=0){return s,false}}
 return s,s.id!=0&&((s.status==0&&s.epoch==0&&s.seq==0&&s.candidate==0)||(s.status!=0&&s.epoch!=0&&s.seq!=0&&s.candidate!=0))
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
// Keep only the last confirmed LLS3 witness in the active epoch. The
// immediately following inactive epoch may receive a genuine post-native result.
func observeMissionResultCandidate(r *hostMissionResult,h storyHost,m hostMissionCandidate,now time.Time){
 syncMissionResult(r,h)
 if !h.active{return}
 if !m.sequenceSeen||m.id!=h.id||m.epoch!=h.epoch||m.seen.IsZero()||now.Before(m.seen)||now.Sub(m.seen)>nativeTTL||m.candidate==0||m.revision==0{r.witness=hostMissionCandidate{};return}
 if r.verified&&r.status!=0&&r.candidateRevision!=m.revision{r.missionResultSample=missionResultSample{};r.seen=time.Time{}}
 r.witness=m
}
func verifiedResultScope(r hostMissionResult,h storyHost,s missionResultSample,now time.Time)bool{
 w:=r.witness;return s.candidateRevision!=0&&w.id==h.id&&w.epoch==s.epoch&&w.candidate==s.candidate&&w.revision==s.candidateRevision&&!w.seen.IsZero()&&!now.Before(w.seen)&&now.Sub(w.seen)<=nativeTTL
}
func applyMissionResult(r *hostMissionResult, h storyHost, p nativePeer, s missionResultSample, now time.Time) bool {
	syncMissionResult(r, h)
 if s.id==h.id&&p.id==h.id&&p.address!=nil&&p.address.String()==h.endpoint&&s.verified&&now.Sub(p.seen)<=nativeTTL&&now.Sub(h.seen)<=nativeTTL&&!now.Before(p.seen)&&!now.Before(h.seen){r.verifiedMode=true}
 if r.verifiedMode&&!s.verified{return false}
 if s.verified&&s.status!=0&&!verifiedResultScope(*r,h,s,now){return false}
	if s.status == 0 || s.candidate == 0 || s.candidate > maxMissionCandidate || s.status > 3 || s.seq == 0 || !resultEpochMatches(h, s.epoch) || s.epoch != r.activeEpoch || r.activeID != h.id || r.status != 0 ||
		h.id != s.id || p.id != s.id || p.address == nil || p.address.String() != h.endpoint || now.Before(h.seen)||now.Before(p.seen)||now.Sub(h.seen) > nativeTTL || now.Sub(p.seen) > nativeTTL {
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

// Keep a replay receipt for the exact accepted result after the visible
// presentation expires, including the immediately following inactive epoch.
// This is not an active terminal mission or authorization to mutate gameplay.
func missionResultPacketForStory(r hostMissionResult, h storyHost, now time.Time) []byte {
	if r.status == 0 || r.id != h.id || !resultEpochMatches(h, r.epoch) ||
		r.seen.IsZero() || now.Before(r.seen) {
		return missionResultPacket(hostMissionResult{}, now)
	}
	b := missionResultPacket(r, now)
	if b[25] != 0 {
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

func verifiedMissionResultPacketForStory(r hostMissionResult,h storyHost,now time.Time)[]byte{
 b:=make([]byte,verifiedMissionResultSize);copy(b,"LLS7DN02")
 if !r.verified||r.candidateRevision==0{return b}
 legacy:=missionResultPacketForStory(r,h,now);if legacy[25]==0{return b};copy(b[:32],legacy);if string(legacy[:8])=="LLS7DN01"{copy(b,"LLS7DN03")}else{copy(b,"LLS7DN02")};binary.BigEndian.PutUint32(b[32:36],r.candidateRevision);return b
}
