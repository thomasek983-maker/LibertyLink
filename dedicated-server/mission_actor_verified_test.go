package main
import("encoding/binary";"net";"testing";"time")
func TestVerifiedMissionActorRevision(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123};h:=storyHost{id:100,epoch:3,active:true,seen:now,endpoint:addr.String()};p:=nativePeer{id:h.id,address:addr,seen:now}
 var a hostMissionActors;var m hostMissionCandidate
 candidate:=func(seq uint32,id byte){h.seen=now;p.seen=now;if !applyMissionCandidate(&m,h,p,missionCandidateSample{id:h.id,epoch:h.epoch,seq:seq,candidate:id},now){t.Fatal("candidate rejected")};syncMissionActorCandidate(&a,h,m,now)}
 candidate(1,1);s:=missionActorSample{id:h.id,epoch:h.epoch,seq:1,actors:[]missionActorRecordBytes{actorRecord(17,1,7)},verified:true,candidateRevision:m.revision}
 guest:=p;guest.id++;if applyMissionActors(&a,h,m,guest,s,now){t.Fatal("guest published actor")}
 if applyMissionActors(&a,h,hostMissionCandidate{},p,s,now){t.Fatal("unconfirmed revision accepted")};s.seq++
 if !applyMissionActors(&a,h,m,p,s,now){t.Fatal("verified host actor rejected")};legacy:=missionActorsPacket(a);if legacy[24]!=1||string(legacy[:8])!="LLS8DN00"{t.Fatal("legacy projection broken")}
 b:=verifiedMissionActorsPacket(a);copy(b,"LLS8UP01");parsed,ok:=parseMissionActors(b);if !ok||!parsed.verified||parsed.candidateRevision!=m.revision||len(parsed.actors)!=1{t.Fatal("verified wire mismatch")};binary.BigEndian.PutUint32(b[28:32],0);if _,ok:=parseMissionActors(b);ok{t.Fatal("missing candidate revision accepted")}
 first:=m.revision;now=now.Add(300*time.Millisecond);candidate(2,2);if len(a.actors)!=0{t.Fatal("A survived B")};now=now.Add(300*time.Millisecond);candidate(3,1)
 s.seq++;s.candidateRevision=first;if applyMissionActors(&a,h,m,p,s,now)||a.sequence!=s.seq||len(a.actors)!=0{t.Fatal("delayed A survived A-B-A")}
 s.seq++;s.verified=false;s.candidateRevision=0;if applyMissionActors(&a,h,m,p,s,now){t.Fatal("verified sender downgraded")};s.verified=true;s.candidateRevision=m.revision;if !applyMissionActors(&a,h,m,p,s,now){t.Fatal("new revision rejected")}
 now=now.Add(200*time.Millisecond);s.seq++;s.actors=nil;s.candidateRevision=0;if !applyMissionActors(&a,h,m,p,s,now)||verifiedMissionActorsPacket(a)[24]!=0{t.Fatal("withdrawal lost")}
 // Legacy projection is not a verified observation for a new client.
 legacyState:=hostMissionActors{id:h.id,epoch:h.epoch,revision:1,actors:[]missionActorRecordBytes{actorRecord(12,1,3)}};if verifiedMissionActorsPacket(legacyState)[24]!=0||missionActorsPacket(legacyState)[24]!=1{t.Fatal("legacy incorrectly promoted")}
 h.active=false;syncMissionActorCandidate(&a,h,m,now);if a.epoch!=0{t.Fatal("epoch teardown lost")}
}
