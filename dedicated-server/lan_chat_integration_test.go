// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "net"
 "testing"
 "time"
)

// Exercises actual nativeServe shared socket, not a second chat listener.
func TestLLC1NativeSharedSocket(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1)
 go func(){done<-nativeServe(relay)}()
 defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{
  c,e:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr))
  if e!=nil{t.Fatal(e)}
  t.Cleanup(func(){c.Close()});return c
 }
 a,b,legacy,foreign:=dial(),dial(),dial(),dial()
 write:=func(c *net.UDPConn,p []byte){if _,e:=c.Write(p);e!=nil{t.Fatal(e)}}
 readType:=func(c *net.UDPConn,typ byte,timeout time.Duration)(llc1Header,bool){
  end:=time.Now().Add(timeout)
  _=c.SetReadDeadline(end)
  for {
   buf:=make([]byte,1200);n,e:=c.Read(buf)
   if e!=nil{if ne,ok:=e.(net.Error);ok&&ne.Timeout(){return llc1Header{},false};t.Fatal(e)}
   h,ok:=llc1Parse(buf[:n]);if ok&&h.typ==typ{return h,true}
  }
 }
 join:=func(c *net.UDPConn,id uint64,seq uint32){
  write(c,sampleNative(id,seq,1));_ = c.SetReadDeadline(time.Now().Add(time.Second))
  for {
   buf:=make([]byte,1200);n,e:=c.Read(buf);if e!=nil{t.Fatal(e)}
   if n==nativePacket&&string(buf[:8])==nativeDown{break}
  }
 }
 ack:=func(c *net.UDPConn,id uint64){
  write(c,ChatEncodeRegister(id,true,true));h,ok:=readType(c,llc1TypeRegisterAck,time.Second)
  if !ok||h.id!=id||len(h.payload)!=1||h.payload[0]!=ChatRegisterOK{t.Fatal("missing or invalid capability ack")}
 }
 silence:=func(c *net.UDPConn,typ byte){if _,ok:=readType(c,typ,100*time.Millisecond);ok{t.Fatal("unexpected chat packet")}}
 write(foreign,ChatEncodeRegister(1,true,true));silence(foreign,llc1TypeRegisterAck)
 join(a,1,1);join(b,2,1);join(legacy,3,1)
 ack(a,1);ack(b,2)
 write(foreign,ChatEncodeRegister(1,true,true));silence(foreign,llc1TypeRegisterAck)
 write(a,ChatEncodeChat(1,1,"synthetic hello"))
 h,ok:=readType(b,llc1TypeChatRelay,time.Second);if !ok||h.id!=1||h.seq!=1||string(h.payload)!="synthetic hello"{t.Fatal("chat relay mismatch")}
 silence(legacy,llc1TypeChatRelay)
 // The same native endpoint carries social events: no story/module mutation.
 write(a,ChatEncodeInvite(1,1,7,2,InviteActivityParty,30));i,ok:=readType(b,llc1TypeInviteRelay,time.Second);if !ok||i.id!=1||i.seq!=7{t.Fatal("invite relay missing")}
 write(b,ChatEncodeInviteRespond(2,1,7,1,true));i,ok=readType(a,llc1TypeInviteAck,time.Second);if !ok||i.payload[12]!=InviteStatusPending{t.Fatal("pending ack missing")};i,ok=readType(a,llc1TypeInviteAck,time.Second);if !ok||i.payload[12]!=InviteStatusAccepted{t.Fatal("accept ack missing")}
 write(b,ChatEncodeStatsQuery(2,2,0,9));i,ok=readType(b,llc1TypeStatsResponse,time.Second);if !ok||i.seq!=9||i.id!=2||len(i.payload)!=36||i.payload[0]!=StatsStatusOK{t.Fatal("server stats missing")}
 write(b,ChatEncodeStatsQuery(2,3,3,10));i,ok=readType(b,llc1TypeStatsResponse,time.Second);if !ok||i.payload[0]!=StatsStatusNotFound{t.Fatal("legacy stats exposed")}
 write(foreign,ChatEncodeInvite(1,2,8,2,InviteActivityParty,30));silence(b,llc1TypeInviteRelay)
 write(legacy,ChatEncodeChat(3,1,"legacy"));silence(a,llc1TypeChatRelay)
 write(foreign,ChatEncodeChat(1,2,"spoof"));silence(b,llc1TypeChatRelay)
 // Replayed Register(reset) must not restart sender ordering.
 time.Sleep(250*time.Millisecond);ack(a,1)
 write(a,ChatEncodeChat(1,1,"duplicate"));silence(b,llc1TypeChatRelay)
 write(a,ChatEncodeChat(1,2,"next"));h,ok=readType(b,llc1TypeChatRelay,time.Second);if !ok||h.seq!=2{t.Fatal("sequence stalled")}
 // Fresh gameplay from Bob only; Alice's chat pings do not extend TTL.
 end:=time.Now().Add(nativeTTL+150*time.Millisecond)
 var seq uint32=2
 for time.Now().Before(end){join(b,2,seq);seq++;write(a,ChatEncodePing(1));time.Sleep(150*time.Millisecond)}
 write(a,ChatEncodeChat(1,3,"expired"));silence(b,llc1TypeChatRelay)
 write(a,ChatEncodeRegister(1,true,true));silence(a,llc1TypeRegisterAck)
 // Same id may join from a fresh endpoint only after expiration.
 join(foreign,1,1);ack(foreign,1)
 write(foreign,ChatEncodeChat(1,500,"fresh"));h,ok=readType(b,llc1TypeChatRelay,time.Second)
 if !ok||h.id!=1||h.seq!=500||string(h.payload)!="fresh"{t.Fatal("fresh session failed")}
 // Leave affects chat capability only; registration can be enabled anew.
 write(foreign,ChatEncodeLeave(1));write(foreign,ChatEncodeChat(1,2,"after leave"));silence(b,llc1TypeChatRelay)
 ack(foreign,1);write(foreign,ChatEncodeChat(1,1,"after renewed capability"));h,ok=readType(b,llc1TypeChatRelay,time.Second)
 if !ok||string(h.payload)!="after renewed capability"{t.Fatal("renewal failed")}
}

