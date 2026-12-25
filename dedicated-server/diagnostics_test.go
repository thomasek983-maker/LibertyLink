// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "net"
 "sync/atomic"
 "testing"
 "time"
)

func TestGamePortRoundTripDiagnostic(t *testing.T){
 c,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 defer c.Close()
 go func(){
  b:=make([]byte,64);_ = c.SetReadDeadline(time.Now().Add(2*time.Second))
  n,a,e:=c.ReadFromUDP(b);if e!=nil{return}
  if n!=24||string(b[:8])!="LLN3PING"{return}
  reply:=make([]byte,24);copy(reply,"LLN3PONG");copy(reply[8:],b[8:24]);_,_=c.WriteToUDP(reply,a)
 }()
 result:=probeGamePort("127.0.0.1",c.LocalAddr().(*net.UDPAddr).Port,500)
 if !result.OK||result.LatencyMS<0{t.Fatalf("expected a successful bidirectional handshake: %+v",result)}
}

func TestNativeRelayGamePortHandshake(t *testing.T){
 c,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan struct{})
 go func(){_ = nativeServe(c);close(done)}()
 result:=probeGamePort("127.0.0.1",c.LocalAddr().(*net.UDPAddr).Port,500)
 _=c.Close()
 <-done
 if !result.OK{t.Fatalf("actual native relay failed its LLN3 round trip: %+v",result)}
}

func TestDiscoveryPortRoundTripDiagnostic(t *testing.T){
 c,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 defer c.Close()
 var count atomic.Int32
 count.Store(1)
 go nativeDiscoveryServe(c,net.IPv4(127,0,0,1),27890,&count)
 result:=probeDiscoveryPort("127.0.0.1",27890,c.LocalAddr().(*net.UDPAddr).Port,500)
 if !result.OK||result.LatencyMS<0{t.Fatalf("expected a successful discovery handshake: %+v",result)}
}

func TestGamePortRejectsWrongProtocol(t *testing.T){
 c,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 defer c.Close()
 go func(){
  b:=make([]byte,64);_ = c.SetReadDeadline(time.Now().Add(2*time.Second))
  n,a,e:=c.ReadFromUDP(b);if e!=nil{return}
  if n!=24{return}
  reply:=make([]byte,24);copy(reply,"WRONGPONG");copy(reply[8:],b[8:24]);_,_=c.WriteToUDP(reply,a)
 }()
 result:=probeGamePort("127.0.0.1",c.LocalAddr().(*net.UDPAddr).Port,500)
 if result.OK{t.Fatal("incompatible protocol must fail preflight")}
}
