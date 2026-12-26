package main

import (
 "encoding/binary"
 "math"
 "net"
 "testing"
 "time"
)
func coordFixture(id uint32,x float32)coordinateRecord{var r coordinateRecord;binary.BigEndian.PutUint32(r[:4],id);binary.BigEndian.PutUint32(r[4:8],math.Float32bits(x));return r}
func TestMissionCoordinatesAuthorityAndRevision(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:12345};peer:=nativePeer{id:1,address:addr,seen:now};h:=storyHost{id:1,epoch:3,active:true,seen:now,endpoint:addr.String()};m:=hostMissionCandidate{id:1,epoch:3,candidate:1,revision:7,seen:now};var state hostMissionCoordinates
 s:=missionCoordinateSample{id:1,epoch:3,seq:1,candidate:1,candidateRevision:7,points:[]coordinateRecord{coordFixture(1,10),coordFixture(2,20)}}
 if !applyMissionCoordinates(&state,h,m,peer,s,now)||len(state.points)!=2{t.Fatal("authoritative coordinate sample rejected")}
 b:=missionCoordinatesPacket(state);copy(b,"LLSBUP00");if parsed,ok:=parseMissionCoordinates(b);!ok||len(parsed.points)!=2||parsed.candidateRevision!=7{t.Fatal("parse failed")}
 b[25]=0;if _,ok:=parseMissionCoordinates(b);ok{t.Fatal("missing candidate accepted")};b[25]=1
 b[31]=0;if _,ok:=parseMissionCoordinates(b);ok{t.Fatal("missing revision accepted")};b[31]=7
 binary.BigEndian.PutUint32(b[48:52],1);if _,ok:=parseMissionCoordinates(b);ok{t.Fatal("duplicate accepted")};binary.BigEndian.PutUint32(b[48:52],2)
 binary.BigEndian.PutUint32(b[52:56],0x7fc00000);if _,ok:=parseMissionCoordinates(b);ok{t.Fatal("nonfinite accepted")}
 tick:=func(){now=now.Add(500*time.Millisecond);h.seen=now;peer.seen=now;m.seen=now}
 tick();s.seq=2;guest:=peer;guest.address=&net.UDPAddr{IP:addr.IP,Port:23456};if applyMissionCoordinates(&state,h,m,guest,s,now){t.Fatal("guest accepted")}
 if applyMissionCoordinates(&state,h,m,peer,missionCoordinateSample{id:1,epoch:3,seq:2,candidate:1,candidateRevision:7,points:[]coordinateRecord{coordFixture(1,10),coordFixture(1,11)}},now){t.Fatal("direct duplicate accepted")}
 m.candidate=2;m.revision=8;syncMissionCoordinates(&state,h,m,now);if len(state.points)!=0||state.seq!=1||state.revision!=2{t.Fatal("candidate change not withdrawn")}
 tick();m.candidate=1;m.revision=9;if applyMissionCoordinates(&state,h,m,peer,s,now)||len(state.points)!=0||state.seq!=2{t.Fatal("delayed old revision became visible")}
 tick();s.seq=3;s.candidateRevision=9;if !applyMissionCoordinates(&state,h,m,peer,s,now)||len(state.points)!=2{t.Fatal("current revision rejected")}
 tick();s.seq=4;s.points=nil;s.candidate=0;s.candidateRevision=0;if !applyMissionCoordinates(&state,h,m,peer,s,now)||len(state.points)!=0{t.Fatal("explicit hidden/removal withdrawal failed")}
 tick();s.seq=5;s.candidate=1;s.candidateRevision=9;s.points=[]coordinateRecord{coordFixture(3,30)};if !applyMissionCoordinates(&state,h,m,peer,s,now){t.Fatal("fresh coordinate rejected")};now=now.Add(2*time.Second);syncMissionCoordinates(&state,h,m,now);if len(state.points)!=0||state.seq!=5{t.Fatal("TTL not withdrawn")}
 h.active=false;syncMissionCoordinates(&state,h,m,now);if state.id!=0{t.Fatal("epoch retirement failed")}
}
