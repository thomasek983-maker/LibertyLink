package main

import (
 "encoding/binary"
 "net"
 "testing"
 "time"
)

func TestVerifiedSceneCameraAttempt(t *testing.T) {
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123}
 h:=storyHost{id:100,epoch:3,active:true,seen:now,endpoint:addr.String()}
 p:=nativePeer{id:h.id,address:addr,seen:now};m:=hostMissionCandidate{id:h.id,epoch:h.epoch,seen:now,candidate:1,revision:10}
 frame:=sceneCamera{id:h.id,epoch:h.epoch,seq:1,candidate:1,pose:[7]float32{10,20,3,0,0,0,45},verified:true,candidateRevision:10}
 var s sceneCamera
 if !applySceneCamera(&s,h,m,p,frame,now){t.Fatal("verified A refused")}
 wire:=sceneCameraPacket(s,"LLSCDN02");received,ok:=parseSceneCamera(wire,"LLSCDN02");if !ok||!received.verified||received.candidateRevision!=10||received.pose!=frame.pose{t.Fatal("verified wire")}
 if v,ok:=parseSceneCamera(sceneCameraPacket(s,"LLSCDN01"),"LLSCDN01");!ok||v.candidate!=0{t.Fatal("legacy consumer sees unbound verified camera")}
 wire[56]=0;wire[57]=0;wire[58]=0;wire[59]=0;if _,ok:=parseSceneCamera(wire,"LLSCDN02");ok{t.Fatal("positive zero revision")}
 now=now.Add(100*time.Millisecond);m.candidate=2;m.revision=11;m.seen=now;syncSceneCameraCandidate(&s,h,m,now)
 if s.candidate!=0||s.candidateRevision!=0||s.seq!=1{t.Fatal("B did not retire A")}
 now=now.Add(100*time.Millisecond);m.candidate=1;m.revision=12;m.seen=now
 frame.seq=2;if applySceneCamera(&s,h,m,p,frame,now)||s.candidate!=0||s.seq!=2{t.Fatal("delayed higher seq A revived")}
 frame.seq=3;frame.candidateRevision=12;if !applySceneCamera(&s,h,m,p,frame,now){t.Fatal("fresh A retry")}
 stale:=frame;stale.seq=4;stale.verified=false;stale.candidateRevision=0;if applySceneCamera(&s,h,m,p,stale,now){t.Fatal("legacy downgraded verified attempt")}
 wrong:=p;wrong.id++;frame.seq=4;if applySceneCamera(&s,h,m,wrong,frame,now){t.Fatal("foreign host")}
 h.active=false;syncSceneCameraCandidate(&s,h,m,now);if s.id!=0{t.Fatal("inactive camera retained")}
}

func TestSceneCameraAgeReply(t *testing.T){
 now:=time.Now();s:=sceneCamera{id:100,epoch:3,seq:7,candidate:2,pose:[7]float32{10,20,3,0,0,0,45},verified:true,candidateRevision:5,seen:now}
 b:=agedSceneCameraPacket(s,99,4,now.Add(600*time.Millisecond+time.Nanosecond));if len(b)!=72||string(b[:8])!="LLSCDN03"||b[24]!=2||binary.BigEndian.Uint16(b[25:27])!=601||b[27]!=0||binary.BigEndian.Uint32(b[56:60])!=5||binary.BigEndian.Uint32(b[60:64])!=4||binary.BigEndian.Uint64(b[64:72])!=99{t.Fatal("wrong source age/echo")}
 for _,at:=range []time.Time{now.Add(-time.Millisecond),now.Add(750*time.Millisecond-time.Nanosecond),now.Add(750*time.Millisecond)}{b=agedSceneCameraPacket(s,99,4,at);if b[24]!=0||binary.BigEndian.Uint16(b[25:27])!=0||binary.BigEndian.Uint32(b[56:60])!=0||binary.BigEndian.Uint32(b[20:24])!=7{t.Fatal("expired source not withdrawn")}}
 old:=sceneCameraPacket(s,"LLSCDN02");if len(old)!=60||old[25]!=0||old[26]!=0{t.Fatal("legacy verified layout changed")};copy(old,"LLSCUP03");sample,ok:=parseSceneCamera(old,"LLSCUP03");if !ok||!sample.verified||sample.seq!=7{t.Fatal("new request rejected")};old[25]=1;if _,ok:=parseSceneCamera(old,"LLSCUP03");ok{t.Fatal("client supplied age accepted")}
}
