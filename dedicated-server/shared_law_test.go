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

// A report only authorizes a transfer while its exact participants are still
// together. Entering a different region must not clear a guest's local stars.
func TestSharedLawConfirmationCurrentScope(t *testing.T){
 now:=time.Now();const H,G,L="127.0.0.1:1001","127.0.0.1:1002","127.0.0.1:1003"
 at:=func(id uint64,port int,x float32)nativePeer{p:=nativePeer{id:id,seen:now,address:&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:port}};binary.BigEndian.PutUint32(p.data[20:],math.Float32bits(x));return p}
 fresh:=func()(map[string]nativePeer,storyHost,crimeWire){peers:=map[string]nativePeer{H:at(1,1001,0),G:at(2,1002,100),L:at(3,1003,100)};host:=storyHost{id:1,epoch:7,seen:now,endpoint:H};_,ack,ok:=reportCrime(peers,host,G,crimeWire{guest:2,epoch:7,incident:5,level:3},now);if !ok{t.Fatal("report refused")};return peers,host,ack}
 move:=func(p map[string]nativePeer,k string,x float32){q:=p[k];binary.BigEndian.PutUint32(q.data[20:],math.Float32bits(x));p[k]=q}
 for name,edit:=range map[string]func(map[string]nativePeer,*storyHost){
  "guest moved":func(p map[string]nativePeer,_ *storyHost){move(p,G,151)},
  "host moved":func(p map[string]nativePeer,_ *storyHost){move(p,H,-51)},
  "nonfinite guest":func(p map[string]nativePeer,_ *storyHost){move(p,G,float32(math.NaN()))},
  "nonfinite host":func(p map[string]nativePeer,_ *storyHost){move(p,H,float32(math.Inf(1)))},
  "host endpoint mismatch":func(p map[string]nativePeer,_ *storyHost){q:=p[H];q.address=p[L].address;p[H]=q},
  "guest endpoint mismatch":func(p map[string]nativePeer,_ *storyHost){q:=p[G];q.address=p[L].address;p[G]=q},
  "guest replaced":func(p map[string]nativePeer,_ *storyHost){p[G]=at(2,1002,100)},
  "host epoch changed":func(_ map[string]nativePeer,h *storyHost){h.epoch++},
  "host starts mission":func(_ map[string]nativePeer,h *storyHost){h.active=true},
  "future report":func(p map[string]nativePeer,_ *storyHost){q:=p[G];q.crime.seen=now.Add(time.Second);p[G]=q},
 }{t.Run(name,func(t *testing.T){p,h,a:=fresh();edit(p,&h);if _,ok:=confirmCrime(p,h,H,a,now.Add(time.Millisecond));ok{t.Fatal("out-of-scope confirmation")}})}
 for _,key:=range []string{H,G}{p,h,a:=fresh();q:=p[key];q.address=p[L].address;p[key]=q;if _,_,ok:=reportCrime(p,h,G,a,now.Add(200*time.Millisecond));ok{t.Fatal("misbound report endpoint",key)}}
 {p,h,a:=fresh();later:=now.Add(crimeTTL+time.Millisecond);h.seen=later;for _,key:=range []string{H,G}{q:=p[key];q.seen=later;p[key]=q};if _,ok:=confirmCrime(p,h,H,a,later);ok{t.Fatal("expired report with live poses confirmed")};if _,_,ok:=reportCrime(p,h,G,a,later);!ok{t.Fatal("legitimate late retry refused")};if _,ok:=confirmCrime(p,h,H,a,later);!ok{t.Fatal("late retry confirmation refused")}}
 p,h,a:=fresh();move(p,G,150);if _,ok:=confirmCrime(p,h,H,a,now.Add(time.Millisecond));!ok{t.Fatal("inclusive boundary denied")}
 move(p,G,151);if _,ok:=confirmCrime(p,h,H,a,now.Add(time.Millisecond));ok{t.Fatal("guest left")}
 move(p,G,100);retry:=a;retry.host=0;if _,_,ok:=reportCrime(p,h,G,retry,now.Add(200*time.Millisecond));!ok{t.Fatal("fresh retry refused")};if _,ok:=confirmCrime(p,h,H,a,now.Add(201*time.Millisecond));!ok{t.Fatal("fresh retry confirmation refused")}
 retry.incident++;if _,_,ok:=reportCrime(p,h,G,retry,now.Add(250*time.Millisecond));!ok{t.Fatal("new incident refused")};if _,ok:=confirmCrime(p,h,H,a,now.Add(251*time.Millisecond));ok{t.Fatal("old incident confirmed")}
 if _,_,ok:=reportCrime(p,h,G,a,now.Add(500*time.Millisecond));ok{t.Fatal("old incident replay accepted")}
 // The native sequence rule is half-range, including a nonzero wrap.
 p,h,a=fresh();q:=p[G];q.crime.incident=^uint32(0);p[G]=q;retry=a;retry.incident=1;if _,_,ok:=reportCrime(p,h,G,retry,now.Add(200*time.Millisecond));!ok{t.Fatal("wrap refused")};a.incident=^uint32(0);if _,ok:=confirmCrime(p,h,H,a,now.Add(201*time.Millisecond));ok{t.Fatal("pre-wrap replay confirmed")}
}

func TestSharedLawActualRelayMovingConfirmation(t *testing.T){
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)});if err!=nil{t.Fatal(err)};done:=make(chan error,1);go func(){done<-nativeServe(relay)}();defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{c,e:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)};t.Cleanup(func(){c.Close()});return c}
 hc,gc,other:=dial(),dial(),dial();write:=func(c *net.UDPConn,b []byte){if _,e:=c.Write(b);e!=nil{t.Fatal(e)}}
 receive:=func(c *net.UDPConn,magic string,wait time.Duration,match func([]byte)bool)bool{if e:=c.SetReadDeadline(time.Now().Add(wait));e!=nil{t.Fatal(e)};buf:=make([]byte,65536);for{n,e:=c.Read(buf);if e!=nil{if ne,ok:=e.(net.Error);ok&&ne.Timeout(){return false};t.Fatal(e)};if n>=8&&string(buf[:8])==magic&&match(buf[:n]){return true}}}
 pose:=func(c *net.UDPConn,id uint64,seq uint32,x float32){write(c,sampleNative(id,seq,x));if !receive(c,nativeDown,time.Second,func(b []byte)bool{return len(b)==nativePacket&&binary.BigEndian.Uint64(b[8:])==id&&binary.BigEndian.Uint32(b[16:])==seq}){t.Fatal("pose ack")}}
 pose(hc,1,1,10);story:=make([]byte,storyPacketSize);copy(story,"LLS1UP01");binary.BigEndian.PutUint64(story[8:],1);binary.BigEndian.PutUint32(story[17:],1);write(hc,story);var epoch uint32;if !receive(hc,"LLS1DN00",time.Second,func(b []byte)bool{if len(b)!=storyPacketSize||binary.BigEndian.Uint64(b[8:])!=1||b[20]!=0{return false};epoch=binary.BigEndian.Uint32(b[16:]);return epoch!=0}){t.Fatal("host authority")}
 pose(gc,2,1,110);pose(other,3,1,110);v:=crimeWire{guest:2,host:1,epoch:epoch,incident:5,level:3}
 up:=make([]byte,crimeUpSize);copy(up,crimeUp);binary.BigEndian.PutUint64(up[8:],v.guest);binary.BigEndian.PutUint32(up[16:],epoch);binary.BigEndian.PutUint32(up[20:],v.incident);up[24]=v.level
 same:=func(magic string,w crimeWire)func([]byte)bool{return func(b []byte)bool{return string(b)==string(crimePacket(magic,w))}}
 write(gc,up);if !receive(hc,crimeDown,time.Second,same(crimeDown,v)){t.Fatal("report down")}
 time.Sleep(20*time.Millisecond);pose(gc,2,2,400);write(hc,crimePacket(crimeAck,v));if receive(gc,crimeReceipt,90*time.Millisecond,same(crimeReceipt,v)){t.Fatal("out-of-range ACK delivered")}
 pose(gc,2,3,110);time.Sleep(160*time.Millisecond);write(gc,up);if !receive(hc,crimeDown,time.Second,same(crimeDown,v)){t.Fatal("fresh retry down")}
 write(other,crimePacket(crimeAck,v));if receive(gc,crimeReceipt,60*time.Millisecond,same(crimeReceipt,v)){t.Fatal("foreign ACK delivered")}
 write(hc,crimePacket(crimeAck,v));if !receive(gc,crimeReceipt,time.Second,same(crimeReceipt,v)){t.Fatal("fresh retry receipt missing")}
 v.incident++;binary.BigEndian.PutUint32(up[20:],v.incident);write(gc,up);if !receive(hc,crimeDown,time.Second,same(crimeDown,v)){t.Fatal("new report missing")}
 old:=v;old.incident--;write(hc,crimePacket(crimeAck,old));if receive(gc,crimeReceipt,60*time.Millisecond,same(crimeReceipt,old)){t.Fatal("older ACK delivered")};write(hc,crimePacket(crimeAck,v));if !receive(gc,crimeReceipt,time.Second,same(crimeReceipt,v)){t.Fatal("new receipt missing")}
}
