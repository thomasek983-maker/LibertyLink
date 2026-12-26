package main

import (
    "encoding/binary"
    "net"
    "testing"
    "time"
)

// Both wire versions must answer a late/rejoining poll with a presentation-
// expired receipt, without turning an inactive epoch into a terminal mission.
func TestInactiveMissionResultReplayReceipt(t *testing.T) {
    for _, verified := range []bool{false,true} {
        name := "legacy"
        if verified { name = "verified" }
        t.Run(name,func(t *testing.T){
            now:=time.Now()
            address:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123}
            h:=storyHost{id:100,epoch:0xffffffff,active:true,seen:now,endpoint:address.String()}
            p:=nativePeer{id:h.id,address:address,seen:now}
            var r hostMissionResult
            var candidate hostMissionCandidate
            if !applyMissionCandidate(&candidate,h,p,missionCandidateSample{id:h.id,epoch:h.epoch,seq:4,candidate:2},now){t.Fatal("candidate rejected")}
            observeMissionResultCandidate(&r,h,candidate,now)
            event:=missionResultSample{id:h.id,epoch:h.epoch,seq:0xffffffff,candidate:2,status:2,verified:verified}
            if verified {event.candidateRevision=candidate.revision}
            if !applyMissionResult(&r,h,p,event,now){t.Fatal("accepted actual terminal missing")}
            packet:=func(state storyHost,at time.Time)[]byte{
                if verified{return verifiedMissionResultPacketForStory(r,state,at)}
                return missionResultPacketForStory(r,state,at)
            }
            visible,receipt:="LLS7DN00","LLS7DN01"
            if verified {visible,receipt="LLS7DN02","LLS7DN03"}
            if b:=packet(h,now);string(b[:8])!=visible||b[25]!=2{t.Fatal("fresh result missing")}
            if b:=packet(h,now.Add(-time.Millisecond));b[25]!=0{t.Fatal("future observation exposed")}
            h.active=false;h.epoch=nextStoryEpoch(h.epoch);syncMissionResult(&r,h)
            if h.epoch!=1||missionAttemptTerminal(r,h){t.Fatal("inactive wrap became active terminal")}
            expiry:=now.Add(resultTTL)
            h.seen=expiry;p.seen=expiry
            b:=packet(h,expiry)
            if string(b[:8])!=receipt||b[25]!=2||binary.BigEndian.Uint64(b[8:16])!=event.id||
                binary.BigEndian.Uint32(b[16:20])!=event.epoch||binary.BigEndian.Uint32(b[20:24])!=event.seq{
                t.Fatal("inactive replay receipt missing or altered")
            }
            if verified&&binary.BigEndian.Uint32(b[32:36])!=event.candidateRevision{t.Fatal("verified receipt lost original revision")}
            if applyMissionResult(&r,h,p,event,expiry){t.Fatal("expired replay refreshed result")}
            if b2:=packet(h,expiry.Add(time.Second));string(b2)!=string(b){t.Fatal("receipt changed on replay")}
            foreign:=h;foreign.id++
            if packet(foreign,expiry)[25]!=0||packet(foreign,now)[25]!=0{t.Fatal("old host exposed")}
            next:=h;next.epoch=nextStoryEpoch(h.epoch);next.active=true
            if packet(next,expiry)[25]!=0||packet(next,now)[25]!=0{t.Fatal("old result crossed next active attempt")}
            syncMissionResult(&r,next)
            if r.status!=0||missionAttemptTerminal(r,next){t.Fatal("retry inherited receipt")}
        })
    }
}
