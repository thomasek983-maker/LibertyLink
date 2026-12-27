package main
import("encoding/binary";"math";"net";"testing";"time")
func TestMissionCheckpointsScopeAndExpiry(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123};h:=storyHost{id:100,epoch:3,active:true,seen:now,endpoint:addr.String()};p:=nativePeer{id:h.id,address:addr,seen:now};m:=hostMissionCandidate{id:h.id,epoch:h.epoch,seen:now,candidate:1,revision:10}
 var rec checkpointDrawRecord;for i,v:=range []float32{10,20,3,2}{binary.BigEndian.PutUint32(rec[i*4:],math.Float32bits(v))};rec[16]=20;rec[17]=40;rec[18]=60
 frame:=missionCheckpointSample{id:h.id,epoch:h.epoch,seq:1,candidate:1,candidateRevision:10,points:[]checkpointDrawRecord{rec}};var s hostMissionCheckpoints
 if !applyMissionCheckpoints(&s,h,m,p,frame,now){t.Fatal("A refused")};b:=missionCheckpointsPacket(s);copy(b,"LLSKUP00");v,ok:=parseMissionCheckpoints(b);if !ok||v.points[0]!=rec{t.Fatal("wire")};b[51]=1;if _,ok:=parseMissionCheckpoints(b);ok{t.Fatal("reserved")}
 now=now.Add(100*time.Millisecond);m.candidate=2;m.revision=11;m.seen=now;syncMissionCheckpoints(&s,h,m,now);if len(s.points)!=0{t.Fatal("B retained A")};now=now.Add(100*time.Millisecond);m.candidate=1;m.revision=12;m.seen=now;frame.seq=2;if applyMissionCheckpoints(&s,h,m,p,frame,now)||len(s.points)!=0{t.Fatal("delayed A revived")};frame.seq=3;frame.candidateRevision=12;if !applyMissionCheckpoints(&s,h,m,p,frame,now){t.Fatal("fresh A retry")};other:=p;other.id++;frame.seq=4;if applyMissionCheckpoints(&s,h,m,other,frame,now){t.Fatal("foreign host")};syncMissionCheckpoints(&s,h,m,now.Add(missionCheckpointTTL));if len(s.points)!=0{t.Fatal("stale draw retained")}
}

// A valid newest host update must retire older observations even when the
// relay cannot publish it inside the rate window. No stale draw may revive.
func TestMissionCheckpointsRateLimitedTransitionWatermark(t *testing.T) {
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:123};h:=storyHost{id:100,epoch:3,active:true,seen:now,endpoint:addr.String()};p:=nativePeer{id:h.id,address:addr,seen:now};m:=hostMissionCandidate{id:h.id,epoch:h.epoch,seen:now,candidate:1,revision:10}
 point:=func(x float32)checkpointDrawRecord{var v checkpointDrawRecord;for i,f:=range []float32{x,20,3,2}{binary.BigEndian.PutUint32(v[i*4:],math.Float32bits(f))};v[16]=20;v[17]=40;v[18]=60;return v};a,b:=point(10),point(50)
 sample:=func(seq uint32,points ...checkpointDrawRecord)missionCheckpointSample{v:=missionCheckpointSample{id:h.id,epoch:h.epoch,seq:seq,points:points};if len(points)>0{v.candidate=m.candidate;v.candidateRevision=m.revision};return v}
 var s hostMissionCheckpoints
 if !applyMissionCheckpoints(&s,h,m,p,sample(1,a),now){t.Fatal("initial A")};rev:=s.revision
 if applyMissionCheckpoints(&s,h,m,p,sample(3,b),now.Add(30*time.Millisecond)){t.Fatal("rate window unexpectedly published B")}
 changedRetired:=s.seq==3&&len(s.points)==0&&s.revision!=rev&&s.seen.Equal(now)
 if applyMissionCheckpoints(&s,h,m,p,sample(2,a),now.Add(100*time.Millisecond)){t.Fatal("delayed A revived after newer B was rate-limited")}
 if !changedRetired||len(s.points)!=0{t.Fatal("newer changed checkpoint was not immediately withdrawn/watermarked")}
 at:=now.Add(110*time.Millisecond);if !applyMissionCheckpoints(&s,h,m,p,sample(4,b),at)||len(s.points)!=1||s.points[0]!=b{t.Fatal("current B heartbeat denied")};rev=s.revision
 if applyMissionCheckpoints(&s,h,m,p,sample(5,b),at.Add(30*time.Millisecond))||s.seq!=5||s.revision!=rev||len(s.points)!=1||!s.seen.Equal(at){t.Fatal("identical rate-limited heartbeat cleared B or renewed freshness")}
 if applyMissionCheckpoints(&s,h,m,p,sample(4,a),at.Add(100*time.Millisecond)){t.Fatal("old same-candidate update accepted")}
 foreign:=p;foreign.id++;if applyMissionCheckpoints(&s,h,m,foreign,sample(6,a),at.Add(120*time.Millisecond))||s.seq!=5{t.Fatal("foreign watermark")}
 invalid:=a;invalid[19]=1;if applyMissionCheckpoints(&s,h,m,p,sample(6,invalid),at.Add(130*time.Millisecond))||s.seq!=5{t.Fatal("malformed watermark")}
 syncMissionCheckpoints(&s,h,m,at.Add(missionCheckpointTTL));if len(s.points)!=0{t.Fatal("rate-limited heartbeat revived freshness")}
 // The ordinary wrap direction still holds; epoch transitions reset scope.
 h.epoch++;m.epoch=h.epoch;m.revision++;h.seen=at;m.seen=at; p.seen=at;at=at.Add(time.Second)
 if !applyMissionCheckpoints(&s,h,m,p,sample(0xfffffffe,a),at){t.Fatal("new epoch baseline")}
 if applyMissionCheckpoints(&s,h,m,p,sample(1,b),at.Add(30*time.Millisecond))||s.seq!=1||len(s.points)!=0{t.Fatal("wrapped newest not retired")}
 if applyMissionCheckpoints(&s,h,m,p,sample(0xffffffff,a),at.Add(100*time.Millisecond)){t.Fatal("wrapped delayed A revived")}
 if !applyMissionCheckpoints(&s,h,m,p,sample(2,b),at.Add(110*time.Millisecond)){t.Fatal("wrapped B heartbeat denied")}
}
