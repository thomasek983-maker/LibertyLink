package main

import (
 "encoding/binary"
 "net"
 "testing"
 "time"
)

func TestAmbientMotionStaleSnapshot(t *testing.T){
 now:=time.Now();const host=uint64(1)
 ped:=WorldEntity{ID:91,Owner:host,Kind:worldPed,Flags:worldHostVisualPed,Op:worldSpawn,Model:1,X:3,Heading:10,VX:2,VY:.5,VZ:.1,Seen:now.Add(-800*time.Millisecond)}
 car:=WorldEntity{ID:92,Owner:host,Kind:worldVehicle,Flags:worldHostMovingVehicle,Op:worldSpawn,Model:0x4b5c5320,X:10,VX:10,Seen:now.Add(-800*time.Millisecond)}
 world:=map[uint64]WorldEntity{ped.ID:ped,car.ID:car};recipient:=nativePeer{id:2};copy(recipient.data[:],sampleNative(2,1,3))
 out:=worldSnapshotForPeer(world,recipient,2);if len(out)!=2{t.Fatal("ambient entity absent")}
 for _,e:=range out{if e.VX!=0||e.VY!=0||e.VZ!=0||!validWorldEntity(e){t.Fatalf("stale ambient movement leaked or malformed: %+v",e)}}
 if world[ped.ID]!=ped||world[car.ID]!=car{t.Fatal("snapshot mutated owner record")}
 ped.Seen=now;car.Seen=now;world[ped.ID]=ped;world[car.ID]=car
 out=worldSnapshotForPeer(world,recipient,2);if out[0].VX!=2||out[1].VX!=10{t.Fatal("fresh ambient motion suppressed")}
}

func TestAmbientMotionStaleRealUDP(t *testing.T){
 t.Setenv("LLMP_SYNC_MOVING_TRAFFIC","1")
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)});if err!=nil{t.Fatal(err)}
 port:=relay.LocalAddr().(*net.UDPAddr).Port;if port==27890||port==27891{relay.Close();t.Fatal("ephemeral allocation hit game port; refusing")}
 done:=make(chan error,1);go func(){done<-nativeServe(relay)}();defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{p,e:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)};t.Cleanup(func(){p.Close()});return p}
 host,guest:=dial(),dial()
 send:=func(p *net.UDPConn,b []byte){t.Helper();if _,e:=p.Write(b);e!=nil{t.Fatal(e)}}
 read:=func(p *net.UDPConn,want string)[]byte{t.Helper();_ = p.SetReadDeadline(time.Now().Add(2*time.Second));for{var b [1200]byte;n,e:=p.Read(b[:]);if e!=nil{t.Fatal(e)};if n>=8&&string(b[:8])==want{return b[:n]}}}
 send(host,sampleNative(1,1,1));read(host,nativeDown);send(guest,sampleNative(2,1,2));read(guest,nativeDown)
 story:=make([]byte,storyPacketSize);copy(story,"LLS1UP01");binary.BigEndian.PutUint64(story[8:16],1);binary.BigEndian.PutUint32(story[17:21],1);send(host,story);read(host,"LLS1DN00")
 ped:=WorldEntity{ID:91,Owner:1,Kind:worldPed,Flags:worldHostVisualPed,Op:worldSpawn,Model:1,X:3,VX:2}
 car:=WorldEntity{ID:92,Owner:1,Kind:worldVehicle,Flags:worldHostMovingVehicle,Op:worldSpawn,Model:0x4b5c5320,X:10,VX:10}
 wait:=func(wantPed,wantCar float32){t.Helper();seen:=map[uint64]bool{};for !seen[ped.ID]||!seen[car.ID]{b:=read(guest,worldSnapshotMagic);for off:=worldHeaderSize;off+worldRecordSize<=len(b);off+=worldRecordSize{e,ok:=decodeWorldRecord(b[off:off+worldRecordSize]);if !ok{t.Fatal("invalid snapshot")};if e.Op==worldDespawn{continue};if e.ID==ped.ID&&e.VX==wantPed{seen[e.ID]=true};if e.ID==car.ID&&e.VX==wantCar{seen[e.ID]=true}}}}
 send(host,sampleWorldUp(1,1,0,2,ped));send(host,sampleWorldUp(1,1,1,2,car));wait(2,10)
 time.Sleep(650*time.Millisecond)
 // Independent position traffic remains fresh but old world velocity must not.
 send(host,sampleNative(1,2,1));send(guest,sampleNative(2,2,2));wait(0,0)
 ped.Op=worldUpdate;ped.X=4;ped.VX=3;car.Op=worldUpdate;car.X=14;car.VX=12
 send(host,sampleWorldUp(1,2,0,2,ped));send(host,sampleWorldUp(1,2,1,2,car));wait(3,12)
}
