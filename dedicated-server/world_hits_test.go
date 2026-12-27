// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "encoding/binary"
 "math"
 "net"
 "testing"
 "time"
)

func TestWorldHitReachesOnlyTheHostsLivingPeople(t *testing.T){
 now:=time.Now();const H,G,L="127.0.0.1:1001","127.0.0.1:1002","127.0.0.1:1003"
 at:=func(id uint64,port int)nativePeer{return nativePeer{id:id,seen:now,address:&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:port}}}
 fresh:=func()(map[string]nativePeer,storyHost,map[uint64]WorldEntity){
  body:=func(id uint64)WorldEntity{return WorldEntity{ID:id,Owner:id,Kind:worldPlayer,Op:worldSpawn,Health:100,Seen:now}}
  return map[string]nativePeer{H:at(1,1001),G:at(2,1002),L:at(3,1003)},storyHost{id:1,epoch:7,seen:now,endpoint:H},map[uint64]WorldEntity{2:body(2),3:body(3),
   70:{ID:70,Owner:1,Kind:worldPed,Op:worldSpawn,Flags:worldHostVisualPed,Model:9,X:20,Seen:now},71:{ID:71,Owner:1,Kind:worldVehicle,Op:worldSpawn,Model:9,X:20,Seen:now},72:{ID:72,Owner:3,Kind:worldPed,Op:worldSpawn,Flags:worldHostVisualPed,Model:9,X:20,Seen:now}}}
 cutFor:=func(host storyHost,world map[uint64]WorldEntity)*hostWorldAuthority{return &hostWorldAuthority{latched:true,owner:host.id,epoch:host.epoch,endpoint:host.endpoint,seen:now,flags:hostWorldPed,active:map[uint64]WorldEntity{70:world[70]}}}
 v:=worldHit{guest:2,entity:70,epoch:7,seq:5,model:9,damage:30}
 peers,host,world:=fresh();cut:=cutFor(host,world)
 h,out,ok:=reportWorldHit(peers,host,cut,world,G,v,now);if !ok||h.id!=1||out.host!=1{t.Fatal("refused")}
 if _,_,ok=reportWorldHit(peers,host,cut,world,G,v,now.Add(20*time.Millisecond));ok{t.Fatal("flood")}
 if h,again,ok:=reportWorldHit(peers,host,cut,world,G,v,now.Add(100*time.Millisecond));!ok||h.id!=1||again!=out{t.Fatal("pending fresh repeat")}
 delete(world,70);delete(cut.active,70);if _,_,ok=reportWorldHit(peers,host,cut,world,G,v,now.Add(200*time.Millisecond));ok{t.Fatal("unconfirmed retired retry")}
 other:=v;other.damage=200;if _,_,ok=reportWorldHit(peers,host,cut,world,G,other,now.Add(200*time.Millisecond));ok{t.Fatal("rewritten")}
 out.result=1
 if g,ok:=confirmWorldHit(peers,host,H,out,now.Add(210*time.Millisecond));!ok||g.id!=2{t.Fatal("answer refused")}
 if g,again,ok:=reportWorldHit(peers,host,cut,world,G,v,now.Add(220*time.Millisecond));!ok||g.id!=2||again!=out{t.Fatal("confirmed retry after kill must receive cached answer")}
 if _,_,ok=reportWorldHit(peers,host,cut,world,G,v,now.Add(2500*time.Millisecond));ok{t.Fatal("late repeat")}
 if _,ok:=confirmWorldHit(peers,host,L,out,now);ok{t.Fatal("answer by a guest")}
 bad:=out;bad.damage++;if _,ok:=confirmWorldHit(peers,host,H,bad,now);ok{t.Fatal("altered answer")}
 bad=out;bad.result=2;if _,ok:=confirmWorldHit(peers,host,H,bad,now.Add(250*time.Millisecond));ok{t.Fatal("contradictory answer")}
 if _,ok:=confirmWorldHit(peers,host,H,out,now.Add(2500*time.Millisecond));ok{t.Fatal("late answer")}
 for name,edit:=range map[string]func(map[string]nativePeer,*storyHost,map[uint64]WorldEntity,*worldHit){
  "mission":func(_ map[string]nativePeer,h *storyHost,_ map[uint64]WorldEntity,_ *worldHit){h.active=true},
  "epoch":func(_ map[string]nativePeer,_ *storyHost,_ map[uint64]WorldEntity,v *worldHit){v.epoch++},
  "forged":func(_ map[string]nativePeer,_ *storyHost,_ map[uint64]WorldEntity,v *worldHit){v.guest=3},
  "model":func(_ map[string]nativePeer,_ *storyHost,_ map[uint64]WorldEntity,v *worldHit){v.model++},
  "a car":func(_ map[string]nativePeer,_ *storyHost,_ map[uint64]WorldEntity,v *worldHit){v.entity=71},
  "a player":func(_ map[string]nativePeer,_ *storyHost,_ map[uint64]WorldEntity,v *worldHit){v.entity=3},
  "another owner":func(_ map[string]nativePeer,_ *storyHost,_ map[uint64]WorldEntity,v *worldHit){v.entity=72},
  "already dead":func(_ map[string]nativePeer,_ *storyHost,w map[uint64]WorldEntity,_ *worldHit){e:=w[70];e.State=pedVitalityDeadRelay;w[70]=e},
  "stale person":func(_ map[string]nativePeer,_ *storyHost,w map[uint64]WorldEntity,_ *worldHit){e:=w[70];e.Seen=now.Add(-3*time.Second);w[70]=e},
  "far":func(_ map[string]nativePeer,_ *storyHost,w map[uint64]WorldEntity,_ *worldHit){e:=w[70];e.X=61;w[70]=e},
  "NaN":func(p map[string]nativePeer,_ *storyHost,_ map[uint64]WorldEntity,_ *worldHit){g:=p[G];binary.BigEndian.PutUint32(g.data[20:],math.Float32bits(float32(math.NaN())));p[G]=g},
  "dead guest":func(_ map[string]nativePeer,_ *storyHost,w map[uint64]WorldEntity,_ *worldHit){e:=w[2];e.Health=0;w[2]=e},
  "driving guest":func(p map[string]nativePeer,_ *storyHost,_ map[uint64]WorldEntity,_ *worldHit){g:=p[G];binary.BigEndian.PutUint32(g.data[36:],5);p[G]=g},
 }{
  peers,host,world:=fresh();c:=v;edit(peers,&host,world,&c);if _,_,ok:=reportWorldHit(peers,host,cutFor(host,world),world,G,c,now);ok{t.Fatal(name)}
 }
 if got,ok:=parseWorldHitAck(worldHitPacket(worldHitAck,out));!ok||got!=out{t.Fatal("wire")}
}

// Real relay, exact accepted LLN3/LLW1 and LLW2 publication boundaries. No game.
func TestWorldHitActualCurrentCutAndReceipt(t *testing.T){
 for _,scenario:=range []string{"legacy target","retired pending retry","moved pending retry","raw rejected passenger","stale pose live body","conflicting and cached receipt"}{t.Run(scenario,func(t *testing.T){
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)});if err!=nil{t.Fatal(err)};if relay.LocalAddr().(*net.UDPAddr).Port==27890||relay.LocalAddr().(*net.UDPAddr).Port==27891{relay.Close();t.Fatal("fixed port refused")};done:=make(chan error,1);go func(){done<-nativeServe(relay)}();defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{c,e:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)};t.Cleanup(func(){c.Close()});return c};hc,gc:=dial(),dial()
 write:=func(c *net.UDPConn,b []byte){if _,e:=c.Write(b);e!=nil{t.Fatal(e)}}
 read:=func(c *net.UDPConn,magic string,wait time.Duration,match func([]byte)bool)[]byte{_ = c.SetReadDeadline(time.Now().Add(wait));var b [65536]byte;for{n,e:=c.Read(b[:]);if e!=nil{if ne,ok:=e.(net.Error);ok&&ne.Timeout(){return nil};t.Fatal(e)};if n>=8&&string(b[:8])==magic&&(match==nil||match(b[:n])){return append([]byte(nil),b[:n]...)}}}
 pose:=func(c *net.UDPConn,id uint64,seq uint32,x float32,passenger bool){b:=sampleNative(id,seq,x);if passenger{binary.BigEndian.PutUint32(b[36:],1);binary.BigEndian.PutUint64(b[40:],999);binary.BigEndian.PutUint32(b[48:],1)};write(c,b);ack:=read(c,nativeDown,time.Second,func(b []byte)bool{return len(b)==nativePacket&&binary.BigEndian.Uint64(b[8:])==id&&binary.BigEndian.Uint32(b[16:])==seq});if ack==nil{t.Fatal("pose ack")};if passenger&&binary.BigEndian.Uint32(ack[36:])!=0{t.Fatal("expected orphan seat sanitized by relay")}}
 pose(hc,1,1,10,false);pose(gc,2,1,20,false);story:=make([]byte,storyPacketSize);copy(story,"LLS1UP01");binary.BigEndian.PutUint64(story[8:],1);binary.BigEndian.PutUint32(story[17:],1);write(hc,story);receipt:=read(hc,"LLR1DN00",time.Second,nil);state:=read(hc,"LLS1DN00",time.Second,nil);if receipt==nil||state==nil{t.Fatal("authority")};inc:=binary.BigEndian.Uint64(receipt[20:]);epoch:=binary.BigEndian.Uint32(state[16:]);if inc==0||epoch==0||binary.BigEndian.Uint64(state[8:])!=1{t.Fatal("authority scope")}
 legacy:=func(c *net.UDPConn,id uint64,seq uint32,e WorldEntity){b:=marshalWorldSnapshot(id,seq,0,1,[]WorldEntity{e});copy(b,worldMagic);write(c,b)}
 target:=WorldEntity{ID:100,Owner:1,Kind:worldPed,Op:worldSpawn,Flags:worldHostVisualPed,Model:9,X:20};body:=WorldEntity{ID:2,Owner:2,Kind:worldPlayer,Op:worldSpawn,Model:5,Health:100,X:20};legacy(gc,2,1,body)
 cut:=func(seq uint32,recs []WorldEntity){write(hc,hostWorldWire(1,inc,epoch,seq,hostWorldPed,0,1,recs));q:=make([]byte,hostWorldPollSize);copy(q,hostWorldPoll);binary.BigEndian.PutUint64(q[8:],1);binary.BigEndian.PutUint64(q[16:],inc);binary.BigEndian.PutUint32(q[24:],seq);write(hc,q);b:=read(hc,hostWorldDown,time.Second,func(b []byte)bool{return binary.BigEndian.Uint32(b[36:])==seq});if b==nil||binary.BigEndian.Uint32(b[40:])!=seq{t.Fatal("complete cut missing")}}
 v:=worldHit{guest:2,host:1,entity:100,epoch:epoch,seq:5,model:9,damage:30};up:=make([]byte,worldHitUpSize);copy(up,worldHitUp);binary.BigEndian.PutUint64(up[8:],v.guest);binary.BigEndian.PutUint64(up[16:],v.entity);binary.BigEndian.PutUint32(up[24:],v.epoch);binary.BigEndian.PutUint32(up[28:],v.seq);binary.BigEndian.PutUint32(up[32:],v.model);binary.BigEndian.PutUint16(up[36:],v.damage)
 down:=func(wait time.Duration)bool{return read(hc,worldHitDown,wait,func(b []byte)bool{return string(b)==string(worldHitPacket(worldHitDown,v))})!=nil}
 answer:=func(result uint8,wait time.Duration)bool{a:=v;a.result=result;return read(gc,worldHitReceipt,wait,func(b []byte)bool{return string(b)==string(worldHitPacket(worldHitReceipt,a))})!=nil}
 if scenario=="legacy target"{legacy(hc,1,1,target);time.Sleep(40*time.Millisecond);write(gc,up);if down(100*time.Millisecond){t.Fatal("legacy-only target authorized")};return}
 cut(1,[]WorldEntity{target});if scenario=="stale pose live body"{time.Sleep(800*time.Millisecond);pose(hc,1,2,10,false);cut(2,[]WorldEntity{target});legacy(gc,2,2,body);write(gc,up);if down(100*time.Millisecond){t.Fatal("stale pose with live body authorized")};return};if scenario=="raw rejected passenger"{time.Sleep(20*time.Millisecond);pose(gc,2,2,20,true);write(gc,up);if down(100*time.Millisecond){t.Fatal("sanitized raw passenger authorized as foot")};return}
 write(gc,up);if !down(time.Second){t.Fatal("current target refused")};time.Sleep(100*time.Millisecond)
 switch scenario{
 case "retired pending retry":cut(2,nil);write(gc,up);if down(100*time.Millisecond){t.Fatal("retired unacknowledged event forwarded")}
 case "moved pending retry":pose(gc,2,2,400,false);write(gc,up);if down(100*time.Millisecond){t.Fatal("out-of-range unacknowledged retry forwarded")}
 case "conflicting and cached receipt":a:=v;a.result=1;write(hc,worldHitPacket(worldHitAck,a));if !answer(1,time.Second){t.Fatal("first receipt missing")};a.result=2;write(hc,worldHitPacket(worldHitAck,a));if answer(2,100*time.Millisecond){t.Error("contradictory host receipt forwarded")};cut(2,nil);write(gc,up);if !answer(1,200*time.Millisecond){t.Error("immutable cached receipt absent after target retirement")};if down(100*time.Millisecond){t.Error("already confirmed damage forwarded again")}
 }
 })}
}

func TestWorldHitExactCutPoseAndReplay(t *testing.T){
 now:=time.Now();const H,G="127.0.0.1:1001","127.0.0.1:1002"
 at:=func(id uint64,port int)nativePeer{return nativePeer{id:id,seen:now,address:&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:port}}}
 fresh:=func()(map[string]nativePeer,storyHost,*hostWorldAuthority,map[uint64]WorldEntity,worldHit){h:=storyHost{id:1,epoch:7,seen:now,endpoint:H};e:=WorldEntity{ID:70,Owner:1,Kind:worldPed,Op:worldSpawn,Flags:worldHostVisualPed,Model:9,X:20,Seen:now};w:=map[uint64]WorldEntity{2:{ID:2,Owner:2,Kind:worldPlayer,Op:worldSpawn,Health:100,Seen:now},70:e};cut:=&hostWorldAuthority{latched:true,owner:1,epoch:7,endpoint:H,seen:now,flags:hostWorldPed,active:map[uint64]WorldEntity{70:e}};return map[string]nativePeer{H:at(1,1001),G:at(2,1002)},h,cut,w,worldHit{guest:2,entity:70,epoch:7,seq:5,model:9,damage:30}}
 for name,edit:=range map[string]func(map[string]nativePeer,*storyHost,*hostWorldAuthority,map[uint64]WorldEntity){
  "stale guest pose with fresh body":func(p map[string]nativePeer,_ *storyHost,_ *hostWorldAuthority,_ map[uint64]WorldEntity){q:=p[G];q.seen=now.Add(-751*time.Millisecond);p[G]=q},
  "stale host pose with live heartbeat":func(p map[string]nativePeer,_ *storyHost,_ *hostWorldAuthority,_ map[uint64]WorldEntity){q:=p[H];q.seen=now.Add(-751*time.Millisecond);p[H]=q},
  "stale body with fresh pose":func(_ map[string]nativePeer,_ *storyHost,_ *hostWorldAuthority,w map[uint64]WorldEntity){e:=w[2];e.Seen=now.Add(-751*time.Millisecond);w[2]=e},
  "wrong cut owner":func(_ map[string]nativePeer,_ *storyHost,c *hostWorldAuthority,_ map[uint64]WorldEntity){c.owner++},
  "wrong cut epoch":func(_ map[string]nativePeer,_ *storyHost,c *hostWorldAuthority,_ map[uint64]WorldEntity){c.epoch++},
  "wrong cut endpoint":func(_ map[string]nativePeer,_ *storyHost,c *hostWorldAuthority,_ map[uint64]WorldEntity){c.endpoint=G},
  "expired cut":func(_ map[string]nativePeer,_ *storyHost,c *hostWorldAuthority,_ map[uint64]WorldEntity){c.seen=now.Add(-hostWorldLease-time.Millisecond)},
  "future cut":func(_ map[string]nativePeer,_ *storyHost,c *hostWorldAuthority,_ map[uint64]WorldEntity){c.seen=now.Add(time.Millisecond)},
  "no committed membership":func(_ map[string]nativePeer,_ *storyHost,c *hostWorldAuthority,_ map[uint64]WorldEntity){delete(c.active,70)},
  "canonical world differs from current cut":func(_ map[string]nativePeer,_ *storyHost,_ *hostWorldAuthority,w map[uint64]WorldEntity){e:=w[70];e.X++;w[70]=e},
  "misbound host address":func(p map[string]nativePeer,_ *storyHost,_ *hostWorldAuthority,_ map[uint64]WorldEntity){q:=p[H];q.address=p[G].address;p[H]=q},
  "misbound guest address":func(p map[string]nativePeer,_ *storyHost,_ *hostWorldAuthority,_ map[uint64]WorldEntity){q:=p[G];q.address=p[H].address;p[G]=q},
 }{t.Run(name,func(t *testing.T){p,h,c,w,v:=fresh();edit(p,&h,c,w);if _,_,ok:=reportWorldHit(p,h,c,w,G,v,now);ok{t.Fatal("out-of-scope hit forwarded")}})}
 p,h,c,w,v:=fresh();v.seq=^uint32(0);_,out,ok:=reportWorldHit(p,h,c,w,G,v,now);if !ok{t.Fatal("wrap baseline")};out.result=1;if _,ok=confirmWorldHit(p,h,H,out,now.Add(time.Millisecond));!ok{t.Fatal("first receipt")};v.seq=1;if _,_,ok=reportWorldHit(p,h,c,w,G,v,now.Add(100*time.Millisecond));!ok{t.Fatal("fresh wrap")};v.seq=^uint32(0);if _,_,ok=reportWorldHit(p,h,c,w,G,v,now.Add(200*time.Millisecond));ok{t.Fatal("pre-wrap replay")};if _,ok=confirmWorldHit(p,h,H,out,now.Add(200*time.Millisecond));ok{t.Fatal("old receipt matched new incident")};h.epoch++;if _,ok=confirmWorldHit(p,h,H,out,now.Add(200*time.Millisecond));ok{t.Fatal("prior epoch receipt")}
}
