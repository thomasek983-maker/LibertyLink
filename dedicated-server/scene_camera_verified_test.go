package main

import (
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
