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

func TestMissionCoordinatesRateLimitedAuthorityWatermark(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:12345};peer:=nativePeer{id:1,address:addr,seen:now};h:=storyHost{id:1,epoch:3,active:true,seen:now,endpoint:addr.String()};m:=hostMissionCandidate{id:1,epoch:3,candidate:1,revision:7,seen:now};var state hostMissionCoordinates
 a,b,moved:=coordFixture(1,10),coordFixture(2,20),coordFixture(1,40)
 sample:=func(seq uint32,points ...coordinateRecord)missionCoordinateSample{s:=missionCoordinateSample{id:1,epoch:h.epoch,seq:seq,points:points};if len(points)>0{s.candidate=m.candidate;s.candidateRevision=m.revision};return s}
 if !applyMissionCoordinates(&state,h,m,peer,sample(1,a,b),now){t.Fatal("initial markers")};initial:=state.revision
 if applyMissionCoordinates(&state,h,m,peer,sample(3,moved,b),now.Add(50*time.Millisecond))||state.seq!=3||len(state.points)!=1||state.points[0]!=b||state.revision==initial||!state.seen.Equal(now){t.Fatal("newer throttled update did not withdraw changed marker")};rev:=state.revision
 if applyMissionCoordinates(&state,h,m,peer,sample(2,a,b),now.Add(200*time.Millisecond))||state.revision!=rev||len(state.points)!=1||state.points[0]!=b{t.Fatal("delayed marker revived")}
 at:=now.Add(300*time.Millisecond);if !applyMissionCoordinates(&state,h,m,peer,sample(4,moved,b),at)||len(state.points)!=2{t.Fatal("fresh update denied")};rev=state.revision
 if applyMissionCoordinates(&state,h,m,peer,sample(5,b,moved),at.Add(30*time.Millisecond))||state.seq!=5||state.revision!=rev||!state.seen.Equal(at){t.Fatal("identical unordered heartbeat refreshed")}
 foreign:=peer;foreign.id++;if applyMissionCoordinates(&state,h,m,foreign,sample(6),at.Add(35*time.Millisecond))||state.seq!=5{t.Fatal("foreign watermark")}
 if applyMissionCoordinates(&state,h,m,peer,sample(6,b,b),at.Add(40*time.Millisecond))||state.seq!=5{t.Fatal("malformed watermark")}
 if applyMissionCoordinates(&state,h,m,peer,sample(6),at.Add(50*time.Millisecond))||state.seq!=6||len(state.points)!=0||state.candidateRevision!=0||state.revision==rev||!state.seen.Equal(at){t.Fatal("new clear was throttled")}
 if applyMissionCoordinates(&state,h,m,peer,sample(5,a),at.Add(180*time.Millisecond))||len(state.points)!=0{t.Fatal("old marker after clear")}
 if !applyMissionCoordinates(&state,h,m,peer,sample(7,moved),at.Add(200*time.Millisecond)){t.Fatal("new observation denied")};m.candidate=2;m.revision++;syncMissionCoordinates(&state,h,m,at.Add(250*time.Millisecond));if len(state.points)!=0||state.seq!=7{t.Fatal("candidate change")}
 h.epoch++;m.epoch=h.epoch;m.revision++;if !applyMissionCoordinates(&state,h,m,peer,sample(0xfffffffe,b),at.Add(300*time.Millisecond)){t.Fatal("new epoch")}
 if applyMissionCoordinates(&state,h,m,peer,sample(1),at.Add(350*time.Millisecond))||state.seq!=1||len(state.points)!=0{t.Fatal("wrap watermark")}
 if applyMissionCoordinates(&state,h,m,peer,sample(0xffffffff,a),at.Add(600*time.Millisecond))||len(state.points)!=0{t.Fatal("old pre-wrap replay")}
}

func TestMissionCoordinatesAgeReply(t *testing.T){
 now:=time.Now();r:=coordFixture(7,12);s:=hostMissionCoordinates{missionCoordinateSample:missionCoordinateSample{id:100,epoch:3,candidate:2,candidateRevision:5,points:[]coordinateRecord{r}},revision:7,seen:now}
 b:=agedMissionCoordinatesPacket(s,99,4,now.Add(800*time.Millisecond+time.Nanosecond));if len(b)!=44+missionCoordinateRecord||string(b[:8])!="LLSBDN01"||b[24]!=1||b[25]!=2||binary.BigEndian.Uint16(b[26:28])!=801||binary.BigEndian.Uint32(b[28:32])!=5||binary.BigEndian.Uint32(b[32:36])!=4||binary.BigEndian.Uint64(b[36:44])!=99||string(b[44:])!=string(r[:]){t.Fatal("wrong source age/echo or record")}
 for _,at:=range []time.Time{now.Add(-time.Millisecond),now.Add(missionCoordinateTTL-time.Nanosecond),now.Add(missionCoordinateTTL)}{b=agedMissionCoordinatesPacket(s,99,4,at);if len(b)!=44||b[24]!=0||b[25]!=0||binary.BigEndian.Uint16(b[26:28])!=0||binary.BigEndian.Uint32(b[28:32])!=0{t.Fatal("stale/future not withdrawn")}}
 legacy:=missionCoordinatesPacket(s);if len(legacy)!=32+missionCoordinateRecord||string(legacy[:8])!="LLSBDN00"||legacy[26]!=0||legacy[27]!=0{t.Fatal("legacy changed")};copy(legacy,"LLSBUP01");sample,ok:=parseMissionCoordinates(legacy);if !ok||!sample.ageReply||sample.seq!=7{t.Fatal("new request rejected")};legacy[26]=1;if _,ok:=parseMissionCoordinates(legacy);ok{t.Fatal("client supplied age accepted")}
}
