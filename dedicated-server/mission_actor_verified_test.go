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

// A rate-limited newer actor observation may remove an attacking target or
// change its actual identity. It must not leave the old actor eligible to a
// delayed packet, guest replica or queued hit while the candidate is unchanged.
func TestMissionActorRateLimitedAuthorityWatermark(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123};h:=storyHost{id:100,epoch:3,active:true,seen:now,endpoint:addr.String()};host:=nativePeer{id:h.id,address:addr,seen:now};m:=hostMissionCandidate{id:h.id,epoch:h.epoch,seen:now,candidate:1,revision:10,sequenceSeen:true}
 a,b:=actorRecord(17,1,7),actorRecord(18,1,7);dead:=a;dead[5]=0;binary.BigEndian.PutUint16(dead[12:14],0);var state hostMissionActors
 sample:=func(seq uint32,records ...missionActorRecordBytes)missionActorSample{v:=missionActorSample{id:h.id,epoch:h.epoch,seq:seq,actors:records,verified:true};if len(records)>0{v.candidateRevision=m.revision};return v}
 if !applyMissionActors(&state,h,m,host,sample(1,a,b),now){t.Fatal("initial actors")};rev:=state.revision
 guest:=nativePeer{id:77,address:&net.UDPAddr{IP:addr.IP,Port:124},seen:now};copy(guest.data[:],sampleNative(guest.id,1,123));binary.BigEndian.PutUint32(guest.data[20:24],0x41200000);binary.BigEndian.PutUint32(guest.data[24:28],0x41700000);binary.BigEndian.PutUint32(guest.data[28:32],0x40800000)
 world:=map[uint64]WorldEntity{guest.id:{ID:guest.id,Owner:guest.id,Kind:worldPlayer,Op:worldSpawn,Health:100,Seen:now},host.id:{ID:host.id,Owner:host.id,Kind:worldPlayer,Op:worldSpawn,Health:100,Seen:now}};peers:=map[string]nativePeer{"g":guest,"h":host};var hits missionHitState;event:=missionHit{sender:guest.id,host:h.id,epoch:h.epoch,seq:1,serial:17,damage:20,candidate:1,candidateRevision:m.revision}
 if !applyMissionHit(&hits,h,state,world,guest,event,now){t.Fatal("initial hit denied")}
 if applyMissionActors(&state,h,m,host,sample(3,dead,b),now.Add(50*time.Millisecond)){t.Fatal("rate window unexpectedly published dead A")}
 retired:=state.sequence==3&&len(state.actors)==1&&state.actors[0]==b&&state.revision!=rev&&state.seen.Equal(now)
 // The old relay accepts this delayed A at t200 because seq3 was not consumed.
 if applyMissionActors(&state,h,m,host,sample(2,a,b),now.Add(200*time.Millisecond)){t.Fatal("delayed living/combat actor A resurrected after newest dead observation")}
 if !retired||len(state.actors)!=1||state.actors[0]!=b{t.Fatal("only changed actor should be retired; unchanged B remains")}
 pruneMissionHits(&hits,h,state,world,peers,now.Add(201*time.Millisecond));if _,ok:=nextMissionHitVersion(&hits,h,state,world,peers,now.Add(201*time.Millisecond),true);ok{t.Fatal("retired actor still authorizes outstanding hit")}
 event.seq++;if applyMissionHit(&hits,h,state,world,guest,event,now.Add(300*time.Millisecond)){t.Fatal("new hit on retired actor accepted")}
 at:=now.Add(310*time.Millisecond);if !applyMissionActors(&state,h,m,host,sample(4,dead,b),at)||len(state.actors)!=2||state.actors[0]!=dead{t.Fatal("fresh terminal actor snapshot denied")};rev=state.revision
 if applyMissionActors(&state,h,m,host,sample(5,b,dead),at.Add(30*time.Millisecond))||state.sequence!=5||state.revision!=rev||!state.seen.Equal(at)||len(state.actors)!=2{t.Fatal("identical unordered heartbeat renewed or retired actors")}
 foreign:=host;foreign.id++;if applyMissionActors(&state,h,m,foreign,sample(6,a),at.Add(40*time.Millisecond))||state.sequence!=5{t.Fatal("foreign watermark")}
 bad:=a;bad[7]=1;if applyMissionActors(&state,h,m,host,sample(6,bad),at.Add(40*time.Millisecond))||state.sequence!=5{t.Fatal("malformed watermark")}
 if applyMissionActors(&state,h,m,host,sample(6,a,a),at.Add(40*time.Millisecond))||state.sequence!=5{t.Fatal("duplicate record watermark")}
 // Valid newest model replacement retires just that actor while preserving B.
 changed:=dead;binary.BigEndian.PutUint32(changed[8:12],99)
 if applyMissionActors(&state,h,m,host,sample(6,changed,b),at.Add(60*time.Millisecond))||len(state.actors)!=1||state.actors[0]!=b||state.sequence!=6{t.Fatal("changed identity retained")}
 // Legacy compatibility and sticky verified upgrade during a rate window.
 var legacy hostMissionActors;old:=sample(0xfffffffe,a,b);old.verified=false;old.candidateRevision=0
 if !applyMissionActors(&legacy,h,m,host,old,at){t.Fatal("legacy baseline denied")}
 if applyMissionActors(&legacy,h,m,host,sample(1,a,b),at.Add(50*time.Millisecond))||!legacy.verified||legacy.sequence!=1||len(legacy.actors)!=0{t.Fatal("rate-limited verified upgrade retained legacy actors")}
 old.seq=2;if applyMissionActors(&legacy,h,m,host,old,at.Add(200*time.Millisecond)){t.Fatal("verified downgraded")};if !applyMissionActors(&legacy,h,m,host,sample(2,a,b),at.Add(200*time.Millisecond)){t.Fatal("fresh verified heartbeat denied")}
 h.epoch++;m.epoch=h.epoch;m.revision++;if !applyMissionActors(&legacy,h,m,host,sample(1,b),at.Add(300*time.Millisecond))||legacy.epoch!=h.epoch||len(legacy.actors)!=1{t.Fatal("new epoch denied")}
}

func TestMissionActorAgeReply(t *testing.T){
 now:=time.Now();r:=actorRecord(17,1,7);a:=hostMissionActors{id:100,epoch:3,revision:7,seen:now,actors:[]missionActorRecordBytes{r},verified:true,candidateRevision:5}
 b:=agedMissionActorsPacket(a,99,4,now.Add(800*time.Millisecond+time.Nanosecond))
 if len(b)!=44+missionActorRecord||string(b[:8])!="LLS8DN02"||b[24]!=1||binary.BigEndian.Uint16(b[25:27])!=801||b[27]!=0||binary.BigEndian.Uint32(b[28:32])!=5||binary.BigEndian.Uint32(b[32:36])!=4||binary.BigEndian.Uint64(b[36:44])!=99||string(b[44:])!=string(r[:]){t.Fatal("wrong source age/echo or record")}
 for _,at:=range []time.Time{now.Add(-time.Millisecond),now.Add(missionActorTTL-time.Nanosecond),now.Add(missionActorTTL)}{b=agedMissionActorsPacket(a,99,4,at);if len(b)!=44||b[24]!=0||binary.BigEndian.Uint16(b[25:27])!=0||binary.BigEndian.Uint32(b[28:32])!=0{t.Fatal("stale or future actor not withdrawn")}}
 a.verified=false;b=agedMissionActorsPacket(a,99,4,now);if b[24]!=0||missionActorsPacket(a)[24]!=1{t.Fatal("legacy promoted or projection lost")}
 upload:=verifiedMissionActorsPacket(hostMissionActors{id:100,epoch:3,revision:7,actors:[]missionActorRecordBytes{r},verified:true,candidateRevision:5});copy(upload,"LLS8UP02");sample,ok:=parseMissionActors(upload);if !ok||!sample.verified||!sample.ageReply||sample.seq!=7{t.Fatal("UP02 upload incompatible")};upload[25]=1;if _,ok:=parseMissionActors(upload);ok{t.Fatal("client supplied age accepted")}
}
