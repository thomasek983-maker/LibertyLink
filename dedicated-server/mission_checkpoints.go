package main

import (
 "encoding/binary"
 "math"
 "time"
)

// Frame-local native draw commands only. No handle or progression operation.
const missionCheckpointHeader=32
const missionCheckpointRecord=20
const missionCheckpointCap=6
const missionCheckpointTTL=400*time.Millisecond

type checkpointDrawRecord [missionCheckpointRecord]byte
type missionCheckpointSample struct { id uint64; epoch,seq,candidateRevision uint32; candidate byte; points []checkpointDrawRecord; ageReply bool }
type hostMissionCheckpoints struct { missionCheckpointSample; revision uint32; seen time.Time; sequenceSeen bool }
func validCheckpointDraw(r []byte)bool{
 if len(r)!=missionCheckpointRecord||r[19]!=0{return false}
 for i:=0;i<16;i+=4{v:=float64(math.Float32frombits(binary.BigEndian.Uint32(r[i:i+4])));if math.IsNaN(v)||math.IsInf(v,0)||(i<12&&math.Abs(v)>10000)||(i==12&&(v<0.1||v>100)){return false}}
 return true
}
func parseMissionCheckpoints(b []byte)(missionCheckpointSample,bool){
 var s missionCheckpointSample
 if len(b)<missionCheckpointHeader{return s,false}
 s.ageReply=string(b[:8])=="LLSKUP01"
 if (!s.ageReply&&string(b[:8])!="LLSKUP00")||b[24]>missionCheckpointCap||b[25]>maxMissionCandidate||b[26]!=0||b[27]!=0||len(b)!=missionCheckpointHeader+int(b[24])*missionCheckpointRecord{return s,false}
 s.id=binary.BigEndian.Uint64(b[8:16]);s.epoch=binary.BigEndian.Uint32(b[16:20]);s.seq=binary.BigEndian.Uint32(b[20:24]);s.candidate=b[25];s.candidateRevision=binary.BigEndian.Uint32(b[28:32])
 if s.id==0||s.epoch==0||s.seq==0||b[24]!=0&&(s.candidate==0||s.candidateRevision==0)||b[24]==0&&(s.candidate!=0||s.candidateRevision!=0){return s,false}
 seen:=map[checkpointDrawRecord]bool{}
 for i:=0;i<int(b[24]);i++{d:=b[missionCheckpointHeader+i*missionCheckpointRecord:missionCheckpointHeader+(i+1)*missionCheckpointRecord];if !validCheckpointDraw(d){return s,false};var rec checkpointDrawRecord;copy(rec[:],d);if seen[rec]{return s,false};seen[rec]=true;s.points=append(s.points,rec)}
 return s,true
}
func checkpointCandidateAllows(s missionCheckpointSample,h storyHost,m hostMissionCandidate,now time.Time)bool{return len(s.points)==0||(m.id==h.id&&m.epoch==h.epoch&&m.candidate==s.candidate&&m.revision==s.candidateRevision&&!m.seen.IsZero()&&!now.Before(m.seen)&&now.Sub(m.seen)<=nativeTTL)}
func (s *hostMissionCheckpoints) advance(){s.revision++;if s.revision==0{s.revision=1}}
func (s *hostMissionCheckpoints) withdraw(){if len(s.points)>0{s.points=nil;s.candidate=0;s.candidateRevision=0;s.advance()}}
func syncMissionCheckpoints(s *hostMissionCheckpoints,h storyHost,m hostMissionCandidate,now time.Time){
 if !h.active||h.id==0{*s=hostMissionCheckpoints{};return}
 if s.id!=h.id||s.epoch!=h.epoch{*s=hostMissionCheckpoints{missionCheckpointSample:missionCheckpointSample{id:h.id,epoch:h.epoch}};return}
 if !checkpointCandidateAllows(s.missionCheckpointSample,h,m,now)||(!s.seen.IsZero()&&(now.Before(s.seen)||now.Sub(s.seen)>=missionCheckpointTTL)){s.withdraw()}
}
func applyMissionCheckpoints(s *hostMissionCheckpoints,h storyHost,m hostMissionCandidate,p nativePeer,next missionCheckpointSample,now time.Time)bool{
 syncMissionCheckpoints(s,h,m,now)
 if !h.active||h.id==0||p.id!=h.id||next.id!=h.id||next.epoch!=h.epoch||next.seq==0||p.address==nil||p.address.String()!=h.endpoint||now.Before(h.seen)||now.Sub(h.seen)>nativeTTL||now.Before(p.seen)||now.Sub(p.seen)>nativeTTL||len(next.points)>missionCheckpointCap{return false}
 if next.candidate>maxMissionCandidate||len(next.points)>0&&(next.candidate==0||next.candidateRevision==0)||len(next.points)==0&&(next.candidate!=0||next.candidateRevision!=0){return false}
 unique:=map[checkpointDrawRecord]bool{};for _,p:=range next.points{if !validCheckpointDraw(p[:])||unique[p]{return false};unique[p]=true}
 if s.sequenceSeen&&!nativeNewer(next.seq,s.seq){return false}
 if !checkpointCandidateAllows(next,h,m,now){s.seq=next.seq;s.sequenceSeen=true;return false}
 if s.sequenceSeen&&!s.seen.IsZero()&&now.Sub(s.seen)<70*time.Millisecond{
  // A validated newer host observation is still the sequence watermark even
  // when publication is rate-limited. Never let a delayed older packet draw
  // a retired checkpoint. Identical sets retain the original observation
  // time; a changed set withdraws the obsolete draw until a fresh heartbeat.
  s.seq=next.seq
  same:=len(s.points)==len(next.points)
  if same{for _,point:=range s.points{if !unique[point]{same=false;break}}}
  if !same{s.withdraw()}
  return false
 }
 s.missionCheckpointSample=next;s.sequenceSeen=true;s.seen=now;s.advance();return true
}
func missionCheckpointsPacket(s hostMissionCheckpoints)[]byte{
 b:=make([]byte,missionCheckpointHeader+len(s.points)*missionCheckpointRecord);copy(b,"LLSKDN00");binary.BigEndian.PutUint64(b[8:16],s.id);binary.BigEndian.PutUint32(b[16:20],s.epoch);binary.BigEndian.PutUint32(b[20:24],s.revision);b[24]=byte(len(s.points))
 if len(s.points)>0{b[25]=s.candidate;binary.BigEndian.PutUint32(b[28:32],s.candidateRevision)}
 for i,rec:=range s.points{copy(b[missionCheckpointHeader+i*missionCheckpointRecord:],rec[:])};return b
}

// The aged response echoes the querying member/sequence and reports conservative
// relay observation age. Never restamp a cached checkpoint on a new guest scene.
func agedMissionCheckpointsPacket(s hostMissionCheckpoints,requester uint64,request uint32,now time.Time)[]byte{
 age:=uint16(0)
 if len(s.points)>0{
  elapsed:=now.Sub(s.seen)
  if s.seen.IsZero()||elapsed<0||elapsed>=missionCheckpointTTL{s.points=nil;s.candidate=0;s.candidateRevision=0}else{
   age=uint16((elapsed+time.Millisecond-1)/time.Millisecond)
   if age>=uint16(missionCheckpointTTL/time.Millisecond){s.points=nil;s.candidate=0;s.candidateRevision=0;age=0}
  }
 }
 legacy:=missionCheckpointsPacket(s);b:=make([]byte,len(legacy)+12);copy(b[:32],legacy[:32]);copy(b,"LLSKDN01")
 binary.BigEndian.PutUint16(b[26:28],age);binary.BigEndian.PutUint32(b[32:36],request);binary.BigEndian.PutUint64(b[36:44],requester)
 copy(b[44:],legacy[32:]);return b
}
