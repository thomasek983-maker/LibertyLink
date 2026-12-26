package main

import (
    "net"
    "testing"
    "time"
)

// A poll/duplicate cannot look like a new verified host observation. The
// genuine unchanged host heartbeat advances the same wire revision, so a
// resumed guest can require a newly received authoritative update.
func TestVerifiedMissionRouteHeartbeatRevision(t *testing.T) {
    now:=time.Now()
    addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:12345}
    peer:=nativePeer{id:1,address:addr,seen:now}
    h:=storyHost{id:1,epoch:3,active:true,seen:now,endpoint:addr.String()}
    m:=hostMissionCandidate{id:1,epoch:3,candidate:2,revision:7,seen:now}
    tick:=func(){now=now.Add(500*time.Millisecond);h.seen=now;peer.seen=now;m.seen=now}
    r:=hostMissionRoute{}
    s:=routeSample{id:1,epoch:3,seq:0xfffffffe,present:true,verified:true,candidate:2,candidateRevision:7,xyz:[3]float32{10,20,3}}
    if !applyVerifiedMissionRoute(&r,h,m,peer,s,now)||r.revision!=1{t.Fatal("first accepted route missing")}
    original:=r.seen
    tick()
    if applyVerifiedMissionRoute(&r,h,m,peer,s,now)||r.revision!=1||r.seen!=original{t.Fatal("replay advanced route observation")}
    s.seq=0xffffffff
    if !applyVerifiedMissionRoute(&r,h,m,peer,s,now)||r.revision!=2||r.seen!=now{t.Fatal("genuine unchanged heartbeat did not advance")}
    r.revision=0xffffffff
    tick();s.seq=1
    if !applyVerifiedMissionRoute(&r,h,m,peer,s,now)||r.revision!=1{t.Fatal("verified revision wrap failed")}
    tick();m.revision++
    if applyVerifiedMissionRoute(&r,h,m,peer,s,now)||r.present{t.Fatal("old candidate replay revived route")}
    legacy:=routeSample{id:1,epoch:3,seq:1,present:true,xyz:[3]float32{10,20,3}}
    var old hostMissionRoute
    if !applyMissionRoute(&old,h,peer,legacy,now)||old.revision!=1{t.Fatal("legacy route rejected")}
    tick();legacy.seq++
    if !applyMissionRoute(&old,h,peer,legacy,now)||old.revision!=1{t.Fatal("legacy same-content semantics changed")}
}
