package main
import("encoding/binary";"net";"testing";"time")
func TestVerifiedMissionResultScope(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123};h:=storyHost{id:100,epoch:7,active:true,seen:now,endpoint:addr.String()};p:=nativePeer{id:h.id,address:addr,seen:now};var r hostMissionResult;var m hostMissionCandidate
 candidate:=func(seq uint32,id byte){h.seen=now;p.seen=now;if !applyMissionCandidate(&m,h,p,missionCandidateSample{id:h.id,epoch:h.epoch,seq:seq,candidate:id},now){t.Fatal("candidate rejected")};observeMissionResultCandidate(&r,h,m,now)}
 candidate(1,1);a:=m.revision;poll:=missionResultSample{id:h.id,verified:true};if applyMissionResult(&r,h,p,poll,now)||!r.verifiedMode{t.Fatal("host v2 poll should select verified mode without outcome")}
 event:=missionResultSample{id:h.id,epoch:h.epoch,seq:1,candidate:1,status:1,verified:true,candidateRevision:a}
 foreign:=p;foreign.id++;if applyMissionResult(&r,h,foreign,event,now){t.Fatal("foreign result accepted")};legacy:=event;legacy.verified=false;legacy.candidateRevision=0;if applyMissionResult(&r,h,p,legacy,now){t.Fatal("verified host downgraded")}
 now=now.Add(300*time.Millisecond);candidate(2,2);if applyMissionResult(&r,h,p,event,now){t.Fatal("A result accepted in B")};now=now.Add(300*time.Millisecond);candidate(3,1);if applyMissionResult(&r,h,p,event,now){t.Fatal("delayed A accepted after A-B-A")}
 // Preserve the last confirmed revision across the immediate inactive transition, not the next active attempt.
 event.candidateRevision=m.revision;event.status=2;h.active=false;h.epoch++;observeMissionResultCandidate(&r,h,hostMissionCandidate{},now);if !applyMissionResult(&r,h,p,event,now){t.Fatal("genuine result lost across inactive transition")};if missionAttemptTerminal(r,h){t.Fatal("inactive attempt terminal")};b:=verifiedMissionResultPacketForStory(r,h,now);if string(b[:8])!="LLS7DN02"||b[25]!=2||binary.BigEndian.Uint32(b[32:36])!=event.candidateRevision{t.Fatal("verified failure wire")};copy(b,"LLS7UP02");got,ok:=parseMissionResult(b);if !ok||got!=event{t.Fatal("verified wire mismatch")};binary.BigEndian.PutUint32(b[32:36],0);if _,ok:=parseMissionResult(b);ok{t.Fatal("missing witness accepted")};if applyMissionResult(&r,h,p,event,now){t.Fatal("duplicate accepted")}
 h.active=true;h.epoch++;now=now.Add(300*time.Millisecond);candidate(4,1);if applyMissionResult(&r,h,p,event,now)||r.status!=0{t.Fatal("old failure crossed retry")};fresh:=event;fresh.epoch=h.epoch;fresh.seq++;fresh.candidateRevision=m.revision;fresh.status=1;if !applyMissionResult(&r,h,p,fresh,now)||!missionAttemptTerminal(r,h){t.Fatal("fresh terminal lost")}
 if b:=verifiedMissionResultPacketForStory(r,h,now.Add(resultTTL));string(b[:8])!="LLS7DN03"||b[25]!=1{t.Fatal("late terminal wire missing")}
 now=now.Add(300*time.Millisecond);candidate(5,2);if missionAttemptTerminal(r,h)||r.status!=0{t.Fatal("old terminal inherited by confirmed different revision")}
 // Legacy result remains available to v1 only; v2 never promotes it to verified.
 var old hostMissionResult;legacy.epoch=h.epoch;legacy.candidate=2;if !applyMissionResult(&old,h,p,legacy,now){t.Fatal("legacy result rejected")};if missionResultPacketForStory(old,h,now)[25]!=1||verifiedMissionResultPacketForStory(old,h,now)[25]!=0{t.Fatal("legacy result promoted")}
}
