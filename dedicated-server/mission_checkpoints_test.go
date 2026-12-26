package main
import("encoding/binary";"math";"net";"testing";"time")
func TestMissionCheckpointsScopeAndExpiry(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123};h:=storyHost{id:100,epoch:3,active:true,seen:now,endpoint:addr.String()};p:=nativePeer{id:h.id,address:addr,seen:now};m:=hostMissionCandidate{id:h.id,epoch:h.epoch,seen:now,candidate:1,revision:10}
 var rec checkpointDrawRecord;for i,v:=range []float32{10,20,3,2}{binary.BigEndian.PutUint32(rec[i*4:],math.Float32bits(v))};rec[16]=20;rec[17]=40;rec[18]=60
 frame:=missionCheckpointSample{id:h.id,epoch:h.epoch,seq:1,candidate:1,candidateRevision:10,points:[]checkpointDrawRecord{rec}};var s hostMissionCheckpoints
 if !applyMissionCheckpoints(&s,h,m,p,frame,now){t.Fatal("A refused")};b:=missionCheckpointsPacket(s);copy(b,"LLSKUP00");v,ok:=parseMissionCheckpoints(b);if !ok||v.points[0]!=rec{t.Fatal("wire")};b[51]=1;if _,ok:=parseMissionCheckpoints(b);ok{t.Fatal("reserved")}
 now=now.Add(100*time.Millisecond);m.candidate=2;m.revision=11;m.seen=now;syncMissionCheckpoints(&s,h,m,now);if len(s.points)!=0{t.Fatal("B retained A")};now=now.Add(100*time.Millisecond);m.candidate=1;m.revision=12;m.seen=now;frame.seq=2;if applyMissionCheckpoints(&s,h,m,p,frame,now)||len(s.points)!=0{t.Fatal("delayed A revived")};frame.seq=3;frame.candidateRevision=12;if !applyMissionCheckpoints(&s,h,m,p,frame,now){t.Fatal("fresh A retry")};other:=p;other.id++;frame.seq=4;if applyMissionCheckpoints(&s,h,m,other,frame,now){t.Fatal("foreign host")};syncMissionCheckpoints(&s,h,m,now.Add(missionCheckpointTTL));if len(s.points)!=0{t.Fatal("stale draw retained")}
}
