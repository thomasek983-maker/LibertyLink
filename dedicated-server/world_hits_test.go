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
 v:=worldHit{guest:2,entity:70,epoch:7,seq:5,model:9,damage:30}
 peers,host,world:=fresh()
 h,out,ok:=reportWorldHit(peers,host,world,G,v,now);if !ok||h.id!=1||out.host!=1{t.Fatal("refused")}
 if _,_,ok=reportWorldHit(peers,host,world,G,v,now.Add(20*time.Millisecond));ok{t.Fatal("flood")}
 delete(world,70);if _,_,ok=reportWorldHit(peers,host,world,G,v,now.Add(100*time.Millisecond));!ok{t.Fatal("repeat after a kill must still find its answer")}
 if _,_,ok=reportWorldHit(peers,host,world,G,v,now.Add(2500*time.Millisecond));ok{t.Fatal("late repeat")}
 other:=v;other.damage=200;if _,_,ok=reportWorldHit(peers,host,world,G,other,now.Add(200*time.Millisecond));ok{t.Fatal("rewritten")}
 out.result=1
 if g,ok:=confirmWorldHit(peers,host,H,out,now);!ok||g.id!=2{t.Fatal("answer refused")}
 if _,ok:=confirmWorldHit(peers,host,L,out,now);ok{t.Fatal("answer by a guest")}
 bad:=out;bad.damage++;if _,ok:=confirmWorldHit(peers,host,H,bad,now);ok{t.Fatal("altered answer")}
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
  peers,host,world:=fresh();c:=v;edit(peers,&host,world,&c);if _,_,ok:=reportWorldHit(peers,host,world,G,c,now);ok{t.Fatal(name)}
 }
 if got,ok:=parseWorldHitAck(worldHitPacket(worldHitAck,out));!ok||got!=out{t.Fatal("wire")}
}
