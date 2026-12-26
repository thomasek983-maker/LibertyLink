package main

import (
 "encoding/binary"
 "math"
 "time"
)

// Marker-only observed coordinate blips; no script, save or native handle data.
const missionCoordinateHeader=32
const missionCoordinateRecord=16
const missionCoordinateCap=6
const missionCoordinateTTL=1500*time.Millisecond

type coordinateRecord [missionCoordinateRecord]byte
type missionCoordinateSample struct {
 id uint64
 epoch,seq,candidateRevision uint32
 candidate byte
 points []coordinateRecord
}
type hostMissionCoordinates struct {
 missionCoordinateSample
 revision uint32
 seen time.Time
 sequenceSeen bool
}
func validCoordinateRecord(r []byte)bool{
 if len(r)!=missionCoordinateRecord||binary.BigEndian.Uint32(r[:4])==0{return false}
 for i:=4;i<16;i+=4{v:=float64(math.Float32frombits(binary.BigEndian.Uint32(r[i:i+4])));if math.IsNaN(v)||math.IsInf(v,0)||math.Abs(v)>10000{return false}}
 return true
}
func parseMissionCoordinates(b []byte)(missionCoordinateSample,bool){
 var s missionCoordinateSample
 if len(b)<missionCoordinateHeader||string(b[:8])!="LLSBUP00"||b[24]>missionCoordinateCap||b[25]>maxMissionCandidate||b[26]!=0||b[27]!=0||len(b)!=missionCoordinateHeader+int(b[24])*missionCoordinateRecord{return s,false}
 s.id=binary.BigEndian.Uint64(b[8:16]);s.epoch=binary.BigEndian.Uint32(b[16:20]);s.seq=binary.BigEndian.Uint32(b[20:24]);s.candidate=b[25];s.candidateRevision=binary.BigEndian.Uint32(b[28:32])
 if s.id==0||s.epoch==0||s.seq==0||b[24]!=0&&(s.candidate==0||s.candidateRevision==0)||b[24]==0&&(s.candidate!=0||s.candidateRevision!=0){return s,false}
 seen:=map[uint32]bool{}
 for i:=0;i<int(b[24]);i++{d:=b[missionCoordinateHeader+i*missionCoordinateRecord:missionCoordinateHeader+(i+1)*missionCoordinateRecord];id:=binary.BigEndian.Uint32(d[:4]);if !validCoordinateRecord(d)||seen[id]{return s,false};seen[id]=true;var rec coordinateRecord;copy(rec[:],d);s.points=append(s.points,rec)}
 return s,true
}
func coordinateCandidateAllows(s missionCoordinateSample,h storyHost,m hostMissionCandidate,now time.Time)bool{
 return len(s.points)==0||(m.id==h.id&&m.epoch==h.epoch&&m.candidate==s.candidate&&m.revision==s.candidateRevision&&!m.seen.IsZero()&&!now.Before(m.seen)&&now.Sub(m.seen)<=nativeTTL)
}
func (s *hostMissionCoordinates) advance(){s.revision++;if s.revision==0{s.revision=1}}
func (s *hostMissionCoordinates) withdraw(){if len(s.points)>0{s.points=nil;s.candidate=0;s.candidateRevision=0;s.advance()}}
func syncMissionCoordinates(s *hostMissionCoordinates,h storyHost,m hostMissionCandidate,now time.Time){
 if !h.active||h.id==0{*s=hostMissionCoordinates{};return}
 if s.id!=h.id||s.epoch!=h.epoch{*s=hostMissionCoordinates{missionCoordinateSample:missionCoordinateSample{id:h.id,epoch:h.epoch}};return}
 if !coordinateCandidateAllows(s.missionCoordinateSample,h,m,now)||(!s.seen.IsZero()&&now.Sub(s.seen)>missionCoordinateTTL){s.withdraw()}
}
func applyMissionCoordinates(s *hostMissionCoordinates,h storyHost,m hostMissionCandidate,p nativePeer,next missionCoordinateSample,now time.Time)bool{
 syncMissionCoordinates(s,h,m,now)
 if !h.active||h.id==0||p.id!=h.id||next.id!=h.id||next.epoch!=h.epoch||next.seq==0||p.address==nil||p.address.String()!=h.endpoint||now.Sub(h.seen)>nativeTTL||now.Sub(p.seen)>nativeTTL||len(next.points)>missionCoordinateCap{return false}
 if next.candidate>maxMissionCandidate||len(next.points)>0&&(next.candidate==0||next.candidateRevision==0)||len(next.points)==0&&(next.candidate!=0||next.candidateRevision!=0){return false}
 unique:=map[uint32]bool{};for _,p:=range next.points{id:=binary.BigEndian.Uint32(p[:4]);if !validCoordinateRecord(p[:])||unique[id]{return false};unique[id]=true}
 if s.sequenceSeen&&!nativeNewer(next.seq,s.seq){return false}
 // The caller parsed the packet. Candidate mismatch still consumes its sequence,
 // without refreshing the prior marker time or accepting a stale candidate after A-B-A.
 if !coordinateCandidateAllows(next,h,m,now){s.seq=next.seq;s.sequenceSeen=true;return false}
 if s.sequenceSeen&&!s.seen.IsZero()&&now.Sub(s.seen)<150*time.Millisecond{return false}
 s.missionCoordinateSample=next;s.sequenceSeen=true;s.seen=now;s.advance();return true
}
func missionCoordinatesPacket(s hostMissionCoordinates)[]byte{
 b:=make([]byte,missionCoordinateHeader+len(s.points)*missionCoordinateRecord);copy(b,"LLSBDN00");binary.BigEndian.PutUint64(b[8:16],s.id);binary.BigEndian.PutUint32(b[16:20],s.epoch);binary.BigEndian.PutUint32(b[20:24],s.revision);b[24]=byte(len(s.points))
 if len(s.points)>0{b[25]=s.candidate;binary.BigEndian.PutUint32(b[28:32],s.candidateRevision)}
 for i,rec:=range s.points{copy(b[missionCoordinateHeader+i*missionCoordinateRecord:],rec[:])}
 return b
}
