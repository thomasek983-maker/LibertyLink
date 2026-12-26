// SPDX-License-Identifier: GPL-3.0-only
package main
import("encoding/binary";"net";"testing";"time")
func wantedTestUp(id uint64,epoch,seq uint32,present bool,level byte)[]byte{
 b:=make([]byte,wantedSize);copy(b,wantedUp);binary.BigEndian.PutUint64(b[8:16],id);binary.BigEndian.PutUint32(b[16:20],epoch);binary.BigEndian.PutUint32(b[20:24],seq);if present{b[24]=1};b[25]=level;return b
}
func TestWantedObservationCodecAuthorityExpiry(t *testing.T){
 now:=time.Now();addr:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:9931};other:=&net.UDPAddr{IP:net.IPv4(127,0,0,1),Port:9932}
 h:=storyHost{id:7,epoch:3,endpoint:addr.String(),seen:now};p:=nativePeer{id:7,address:addr,seen:now};guest:=nativePeer{id:8,address:other,seen:now}
 v:=wantedObservation{};sample,ok:=parseWantedUp(wantedTestUp(7,3,1,true,0));if !ok||!sample.present||sample.level!=0{t.Fatal("observed zero malformed")}
 for _,packet:=range [][]byte{wantedTestUp(7,3,1,true,7),wantedTestUp(7,3,1,false,3),wantedTestUp(0,3,1,true,2),wantedTestUp(7,0,1,true,2)}{if _,ok:=parseWantedUp(packet);ok{t.Fatal("malformed wanted accepted")}}
 bad:=wantedTestUp(7,3,1,true,2);bad[27]=1;if _,ok:=parseWantedUp(bad);ok{t.Fatal("uplink age forged")}
 if !applyWanted(&v,h,p,sample,now)||!v.present||v.level!=0{t.Fatal("host rejected")}
 if applyWanted(&v,h,guest,wantedObservation{id:8,epoch:3,seq:1,present:true,level:6},now){t.Fatal("guest published")}
 if !applyWanted(&v,h,guest,wantedObservation{id:8,epoch:3,seq:1},now)||!v.present{t.Fatal("guest poll cleared host")}
 forged:=p;forged.address=other;if applyWanted(&v,h,forged,wantedObservation{id:7,epoch:3,seq:2,present:true,level:6},now){t.Fatal("wrong host endpoint published")}
 if applyWanted(&v,h,p,sample,now.Add(time.Second)){t.Fatal("duplicate accepted")}
 if !applyWanted(&v,h,p,wantedObservation{id:7,epoch:3,seq:2},now.Add(50*time.Millisecond))||v.present{t.Fatal("host withdrawal was throttled")}
 sample.seq=3;sample.level=4;if !applyWanted(&v,h,p,sample,now.Add(260*time.Millisecond))||!v.present{t.Fatal("new level rejected")}
 b:=wantedPacket(v,now.Add(560*time.Millisecond));if b[24]!=1||b[25]!=4||binary.BigEndian.Uint16(b[26:28])!=300{t.Fatal("downlink original sample age missing")}
 late:=now.Add(2*time.Second);h.seen=late;p.seen=late;syncWanted(&v,h,late);if v.present||!v.sequenceSeen{t.Fatal("expiry watermark")}
 if applyWanted(&v,h,p,sample,late){t.Fatal("expired sample replayed")}
 h.active=true;h.epoch++;syncWanted(&v,h,late);if v.present||v.epoch!=h.epoch{t.Fatal("mission retained wanted")}
 sample.epoch=h.epoch;sample.seq=4;if applyWanted(&v,h,p,sample,late){t.Fatal("mission publish accepted")}
 h.id=8;h.epoch++;h.active=false;h.endpoint=other.String();syncWanted(&v,h,late);if v.id!=8||v.present{t.Fatal("host departure did not clear")}
}
func TestWantedObservationRealUDP(t *testing.T){
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)});if err!=nil{t.Fatal(err)};done:=make(chan error,1);go func(){done<-nativeServe(relay)}();defer func(){relay.Close();<-done}()
 readMagic:=func(p *net.UDPConn,magic string)[]byte{t.Helper();_ = p.SetReadDeadline(time.Now().Add(2*time.Second));for{var b [1200]byte;n,e:=p.Read(b[:]);if e!=nil{t.Fatal(e)};if n>=8&&string(b[:8])==magic{return b[:n]}}}
 write:=func(p *net.UDPConn,b []byte){t.Helper();if _,e:=p.Write(b);e!=nil{t.Fatal(e)}}
 dial:=func(id uint64)*net.UDPConn{t.Helper();p,e:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)};t.Cleanup(func(){p.Close()});write(p,sampleNative(id,1,1));readMagic(p,nativeDown);return p}
 host,guest,legacy:=dial(1),dial(2),dial(3)
 story:=func(seq uint32,active bool)uint32{t.Helper();b:=make([]byte,storyPacketSize);copy(b,"LLS1UP01");binary.BigEndian.PutUint64(b[8:16],1);binary.BigEndian.PutUint32(b[17:21],seq);if active{b[16]=1};write(host,b);return binary.BigEndian.Uint32(readMagic(host,"LLS1DN00")[16:20])}
 epoch:=story(1,false)
 check:=func(conn *net.UDPConn,b []byte,want bool,level byte){t.Helper();write(conn,b);r:=readMagic(conn,wantedDown);if len(r)!=wantedSize||(r[24]==1)!=want||r[25]!=level{t.Fatalf("unexpected wanted observation %+v",r)}}
 check(host,wantedTestUp(1,epoch,1,true,0),true,0);check(guest,wantedTestUp(2,epoch,1,false,0),true,0)
 // The old LLN3 peer does not send LLPW packets; ordinary traffic continues.
 write(legacy,sampleNative(3,2,2));readMagic(legacy,nativeDown)
 // A forged guest publication is ignored; the subsequent valid poll still sees the host.
 write(guest,wantedTestUp(2,epoch,2,true,6));check(guest,wantedTestUp(2,epoch,3,false,0),true,0)
 check(host,wantedTestUp(1,epoch,2,false,0),false,0);check(guest,wantedTestUp(2,epoch,4,false,0),false,0)
 time.Sleep(260*time.Millisecond);check(host,wantedTestUp(1,epoch,3,true,5),true,5);check(guest,wantedTestUp(2,epoch,5,false,0),true,5)
 time.Sleep(260*time.Millisecond);_ = story(2,true)
 // Host observation channel is suspended during a mission (no action packet).
 write(legacy,sampleNative(3,3,3));readMagic(legacy,nativeDown)
 time.Sleep(260*time.Millisecond);epoch=story(3,false);check(guest,wantedTestUp(2,epoch,6,false,0),false,0)
}
