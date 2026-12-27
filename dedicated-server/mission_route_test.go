package main

import (
	"encoding/binary"
	"math"
	"net"
	"testing"
	"time"
)

func TestMissionRouteAuthority(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	peer := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	r := hostMissionRoute{}
	s := routeSample{id: 1, epoch: 3, seq: 1, present: true, xyz: [3]float32{10, 20, 3}}
	if !applyMissionRoute(&r, h, peer, s, now) || !r.present {
		t.Fatal("host rejected")
	}
	guest := peer
	guest.address = &net.UDPAddr{IP: addr.IP, Port: 23456}
	s.seq = 2
	if applyMissionRoute(&r, h, guest, s, now.Add(time.Second)) {
		t.Fatal("wrong endpoint accepted")
	}
	s.seq = 1
	if applyMissionRoute(&r, h, peer, s, now.Add(time.Second)) {
		t.Fatal("duplicate accepted")
	}
	s.seq = 2
	s.epoch = 2
	if applyMissionRoute(&r, h, peer, s, now.Add(time.Second)) {
		t.Fatal("wrong epoch accepted")
	}
	s.epoch = 3
	syncMissionRoute(&r, h, now.Add(4*time.Second))
	if r.present || r.revision != 2 {
		t.Fatal("TTL did not clear")
	}
	h.active = false
	syncMissionRoute(&r, h, now)
	if r.id != 0 {
		t.Fatal("mission end not cleared")
	}
	b := make([]byte, 40)
	copy(b, "LLS6UP00")
	binary.BigEndian.PutUint64(b[8:16], 1)
	binary.BigEndian.PutUint32(b[16:20], 3)
	b[24] = 1
	binary.BigEndian.PutUint32(b[28:32], math.Float32bits(float32(math.Inf(1))))
	if _, ok := parseMissionRoute(b); ok {
		t.Fatal("nonfinite coordinate accepted")
	}
}

func TestVerifiedMissionRouteCandidateLifecycle(t *testing.T) {
	now := time.Now()
	addr := &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 12345}
	peer := nativePeer{id: 1, address: addr, seen: now}
	h := storyHost{id: 1, epoch: 3, active: true, seen: now, endpoint: addr.String()}
	m := hostMissionCandidate{id: 1, epoch: 3, candidate: 1, revision: 7, seen: now}
	r := hostMissionRoute{}
	s := routeSample{id: 1, epoch: 3, seq: 1, present: true, verified: true, candidate: 1, candidateRevision: 7, xyz: [3]float32{10, 20, 3}}
	if !applyVerifiedMissionRoute(&r, h, m, peer, s, now) || !r.present {
		t.Fatal("verified host route rejected")
	}
	b := verifiedMissionRoutePacket(r)
	if len(b) != 44 || string(b[:8]) != "LLS6DN01" || b[24] != 1 || b[25] != 1 || binary.BigEndian.Uint32(b[40:]) != 7 {
		t.Fatal("candidate/revision missing")
	}
	copy(b, "LLS6UP01")
	if parsed, ok := parseMissionRoute(b); !ok || !parsed.verified || parsed.candidateRevision != 7 {
		t.Fatal("roundtrip failed")
	}
	b[43] = 0
	if _, ok := parseMissionRoute(b); ok {
		t.Fatal("zero candidate revision accepted")
	}
	tick := func() { now = now.Add(500 * time.Millisecond); h.seen = now; peer.seen = now; m.seen = now }
	tick()
	m.candidate = 2
	m.revision = 8
	syncVerifiedMissionRoute(&r, h, m, now)
	if r.present || r.revision != 2 || r.seq != 1 {
		t.Fatal("candidate change did not withdraw preserving watermark")
	}
	tick()
	m.candidate = 1
	m.revision = 9
	s.seq = 2
	if applyVerifiedMissionRoute(&r, h, m, peer, s, now) || r.present || r.seq != 2 {
		t.Fatal("delayed prior revision revived after A-B-A")
	}
	tick()
	s.seq = 3
	s.candidateRevision = 9
	if !applyVerifiedMissionRoute(&r, h, m, peer, s, now) || !r.present {
		t.Fatal("fresh exact revision rejected")
	}
	legacy := s
	legacy.verified = false
	legacy.candidate = 0
	legacy.candidateRevision = 0
	legacy.seq = 4
	tick()
	if applyVerifiedMissionRoute(&r, h, m, peer, legacy, now) || !r.present || !r.verified {
		t.Fatal("legacy downgrade accepted")
	}
	guest := peer
	guest.address = &net.UDPAddr{IP: addr.IP, Port: 23456}
	s.seq = 4
	if applyVerifiedMissionRoute(&r, h, m, guest, s, now) {
		t.Fatal("guest update accepted")
	}
	// New guest never receives unbound legacy data, while old guest compatibility remains.
	old := hostMissionRoute{}
	if !applyMissionRoute(&old, h, peer, legacy, now) {
		t.Fatal("legacy host rejected")
	}
	if missionRoutePacket(old)[24] != 1 || verifiedMissionRoutePacket(old)[24] != 0 {
		t.Fatal("unbound route incorrectly promoted")
	}
	tick()
	m.candidate = 0
	m.revision = 10
	syncVerifiedMissionRoute(&r, h, m, now)
	if r.present || verifiedMissionRoutePacket(r)[24] != 0 {
		t.Fatal("ambiguous candidate not cleared")
	}
}

func TestVerifiedMissionRouteRateWatermark(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:12345};peer:=nativePeer{id:1,address:addr,seen:now};h:=storyHost{id:1,epoch:3,active:true,seen:now,endpoint:addr.String()};m:=hostMissionCandidate{id:1,epoch:3,candidate:2,revision:7,seen:now};var r hostMissionRoute
 a:=routeSample{id:1,epoch:3,seq:1,present:true,verified:true,candidate:2,candidateRevision:7,xyz:[3]float32{10,20,3}}
 if !applyVerifiedMissionRoute(&r,h,m,peer,a,now){t.Fatal("initial route")};initial:=r.revision
 b:=a;b.seq=3;b.xyz[0]=40;if applyVerifiedMissionRoute(&r,h,m,peer,b,now.Add(50*time.Millisecond))||r.seq!=3||r.present||r.revision==initial||!r.seen.Equal(now){t.Fatal("changed newest route retained")};rev:=r.revision
 a.seq=2;if applyVerifiedMissionRoute(&r,h,m,peer,a,now.Add(300*time.Millisecond))||r.present||r.revision!=rev{t.Fatal("older route revived")}
 at:=now.Add(350*time.Millisecond);b.seq=4;if !applyVerifiedMissionRoute(&r,h,m,peer,b,at)||!r.present{t.Fatal("fresh update")};rev=r.revision
 b.seq=5;if applyVerifiedMissionRoute(&r,h,m,peer,b,at.Add(30*time.Millisecond))||r.seq!=5||r.revision!=rev||!r.seen.Equal(at){t.Fatal("unchanged throttled heartbeat renewed")}
 bad:=b;bad.seq=6;bad.xyz[0]=float32(math.NaN());if applyVerifiedMissionRoute(&r,h,m,peer,bad,at.Add(40*time.Millisecond))||r.seq!=5{t.Fatal("malformed watermark")}
 foreign:=peer;foreign.id++;bad=b;bad.seq=6;if applyVerifiedMissionRoute(&r,h,m,foreign,bad,at.Add(45*time.Millisecond))||r.seq!=5{t.Fatal("foreign watermark")}
 clear:=routeSample{id:1,epoch:3,seq:6,verified:true};if applyVerifiedMissionRoute(&r,h,m,peer,clear,at.Add(50*time.Millisecond))||r.seq!=6||r.present||r.revision==rev||!r.seen.Equal(at){t.Fatal("new clear throttled")}
 if applyVerifiedMissionRoute(&r,h,m,peer,b,at.Add(300*time.Millisecond))||r.present{t.Fatal("older after clear")}
 var legacy hostMissionRoute;old:=a;old.verified=false;old.candidate=0;old.candidateRevision=0;old.seq=0xfffffffe;if !applyMissionRoute(&legacy,h,peer,old,at){t.Fatal("legacy baseline")};b.seq=1;if applyVerifiedMissionRoute(&legacy,h,m,peer,b,at.Add(50*time.Millisecond))||!legacy.verified||legacy.present||legacy.seq!=1{t.Fatal("verified upgrade retained legacy destination")}
 old.seq=2;if applyMissionRoute(&legacy,h,peer,old,at.Add(300*time.Millisecond)){t.Fatal("downgrade")};b.seq=2;if !applyVerifiedMissionRoute(&legacy,h,m,peer,b,at.Add(350*time.Millisecond)){t.Fatal("verified fresh after upgrade")}
 h.epoch++;m.epoch=h.epoch;m.revision++;b.epoch=h.epoch;b.candidateRevision=m.revision;b.seq=1;if !applyVerifiedMissionRoute(&legacy,h,m,peer,b,at.Add(400*time.Millisecond)){t.Fatal("epoch reset")}
}
func TestMissionRouteAgeReply(t *testing.T){
 now:=time.Now();r:=hostMissionRoute{routeSample:routeSample{id:100,epoch:3,seq:7,present:true,verified:true,candidate:2,candidateRevision:5,xyz:[3]float32{10,20,3}},revision:9,seen:now}
 b:=agedMissionRoutePacket(r,99,4,now.Add(900*time.Millisecond+time.Nanosecond));if len(b)!=56||string(b[:8])!="LLS6DN02"||b[24]!=1||b[25]!=2||binary.BigEndian.Uint16(b[26:28])!=901||binary.BigEndian.Uint32(b[40:44])!=5||binary.BigEndian.Uint32(b[44:48])!=4||binary.BigEndian.Uint64(b[48:56])!=99{t.Fatal("wrong source age/echo")}
 for _,at:=range []time.Time{now.Add(-time.Millisecond),now.Add(1500*time.Millisecond-time.Nanosecond),now.Add(1500*time.Millisecond)}{b=agedMissionRoutePacket(r,99,4,at);if b[24]!=0||b[25]!=0||binary.BigEndian.Uint16(b[26:28])!=0||binary.BigEndian.Uint32(b[40:44])!=0||binary.BigEndian.Uint32(b[20:24])!=9{t.Fatal("expired route not withdrawn preserving revision")}}
 old:=verifiedMissionRoutePacket(r);if len(old)!=44||old[26]!=0||old[27]!=0{t.Fatal("old verified layout changed")};copy(old,"LLS6UP02");sample,ok:=parseMissionRoute(old);if !ok||!sample.verified||!sample.ageReply||sample.seq!=9{t.Fatal("new request rejected")};old[26]=1;if _,ok:=parseMissionRoute(old);ok{t.Fatal("client supplied age accepted")}
}
