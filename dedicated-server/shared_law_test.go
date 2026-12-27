// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "encoding/binary"
 "math"
 "net"
 "testing"
 "time"
)

func TestSharedLawCarriesOnlyTheTwoExactPeers(t *testing.T){
 now:=time.Now();at:=func(id uint64,port int,x float32)nativePeer{p:=nativePeer{id:id,seen:now,address:&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:port}};binary.BigEndian.PutUint32(p.data[20:],math.Float32bits(x));return p}
 fresh:=func()(map[string]nativePeer,storyHost){h,g,l:=at(1,1001,0),at(2,1002,100),at(3,1003,100)
  return map[string]nativePeer{h.address.String():h,g.address.String():g,l.address.String():l},storyHost{id:1,epoch:7,seen:now,endpoint:h.address.String()}}
 const H,G,L="127.0.0.1:1001","127.0.0.1:1002","127.0.0.1:1003"
 v:=crimeWire{guest:2,epoch:7,incident:5,level:3}
 peers,host:=fresh()
 to,out,ok:=reportCrime(peers,host,G,v,now);if !ok||to.id!=1||out.host!=1{t.Fatal("report refused")}
 if _,_,ok=reportCrime(peers,host,G,v,now.Add(50*time.Millisecond));ok{t.Fatal("flood")}
 if _,_,ok=reportCrime(peers,host,G,v,now.Add(200*time.Millisecond));!ok{t.Fatal("retry refused")}
 old:=v;old.incident=4;if _,_,ok=reportCrime(peers,host,G,old,now.Add(time.Second));ok{t.Fatal("replay")}
 changed:=v;changed.level=6;if _,_,ok=reportCrime(peers,host,G,changed,now.Add(time.Second));ok{t.Fatal("rewritten incident")}
 out.level=4
 if g,ok:=confirmCrime(peers,host,H,out,now.Add(time.Second));!ok||g.id!=2{t.Fatal("confirmation refused")}
 for name,c:=range map[string]struct{from string;edit func(*crimeWire);wait time.Duration}{
  "guest confirms itself":{G,func(*crimeWire){},0},"another guest":{L,func(*crimeWire){},0},"fewer stars":{H,func(c *crimeWire){c.level=2},0},
  "other incident":{H,func(c *crimeWire){c.incident++},0},"other epoch":{H,func(c *crimeWire){c.epoch++},0},"nobody asked":{H,func(c *crimeWire){c.guest=3},0},"late":{H,func(*crimeWire){},4*time.Second},
 }{
  peers,host:=fresh();_,w,_:=reportCrime(peers,host,G,v,now);c.edit(&w)
  if _,ok:=confirmCrime(peers,host,c.from,w,now.Add(c.wait));ok{t.Fatal(name)}
 }
 for name,edit:=range map[string]func(map[string]nativePeer,*storyHost,*crimeWire){
  "mission":func(_ map[string]nativePeer,h *storyHost,_ *crimeWire){h.active=true},
  "stale host":func(_ map[string]nativePeer,h *storyHost,_ *crimeWire){h.seen=now.Add(-4*time.Second)},
  "host moved endpoint":func(_ map[string]nativePeer,h *storyHost,_ *crimeWire){h.endpoint="127.0.0.1:9"},
  "forged id":func(_ map[string]nativePeer,_ *storyHost,c *crimeWire){c.guest=3},
  "epoch":func(_ map[string]nativePeer,_ *storyHost,c *crimeWire){c.epoch++},
  "far":func(p map[string]nativePeer,_ *storyHost,_ *crimeWire){p[G]=at(2,1002,151)},
  "NaN":func(p map[string]nativePeer,_ *storyHost,_ *crimeWire){p[G]=at(2,1002,float32(math.NaN()))},
 }{
  peers,host:=fresh();c:=v;edit(peers,&host,&c);if _,_,ok:=reportCrime(peers,host,G,c,now);ok{t.Fatal(name)}
 }
 if _,_,ok:=reportCrime(peers,host,H,crimeWire{guest:1,epoch:7,incident:1,level:1},now);ok{t.Fatal("host reports to itself")}
 up:=make([]byte,crimeUpSize);copy(up,crimeUp);binary.BigEndian.PutUint64(up[8:],2);binary.BigEndian.PutUint32(up[16:],7);binary.BigEndian.PutUint32(up[20:],5);up[24]=3
 if got,ok:=parseCrimeUp(up);!ok||got!=v{t.Fatal("wire")}
 for i,b:=range map[int]byte{24:7,25:1,31:1}{bad:=append([]byte(nil),up...);bad[i]=b;if _,ok:=parseCrimeUp(bad);ok{t.Fatal("accepted",i)}}
 if got,ok:=parseCrimeAck(crimePacket(crimeAck,out));!ok||got!=out{t.Fatal("ack wire")}
}
