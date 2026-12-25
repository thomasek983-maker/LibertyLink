// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "encoding/binary"
 "math"
 "net"
 "testing"
 "time"
)

func TestWorldRecordRoundTrip(t *testing.T){
 in:=WorldEntity{ID:0x100000001,Owner:0x100000001,Kind:worldPlayer,Op:worldSpawn,Model:0x1234,X:12.5,Y:-4.25,Z:7,Heading:90,VX:1,VY:2,VZ:0.5,Health:100,State:3,Animation:0x5678}
 b:=encodeWorldRecord(in);out,ok:=decodeWorldRecord(b)
 if !ok||out.ID!=in.ID||out.Owner!=in.Owner||out.Model!=in.Model||out.X!=in.X||out.VX!=in.VX||out.State!=in.State{t.Fatalf("round trip failed: %+v %v",out,ok)}
}

func TestWorldPacketValidatesPeerAndChunks(t *testing.T){
 peer:=uint64(0x123456789);e:=WorldEntity{ID:peer,Owner:peer,Kind:worldPlayer,Op:worldSpawn,Model:1}
 packet:=make([]byte,worldHeaderSize+worldRecordSize);copy(packet,worldMagic)
 binary.BigEndian.PutUint64(packet[8:16],peer);binary.BigEndian.PutUint32(packet[16:20],1)
 binary.BigEndian.PutUint16(packet[20:22],1);binary.BigEndian.PutUint16(packet[24:26],1)
 copy(packet[worldHeaderSize:],encodeWorldRecord(e))
 _,chunk,chunks,records,ok:=parseWorldPacket(packet,peer)
 if !ok||chunk!=0||chunks!=1||len(records)!=1{t.Fatal("valid world packet rejected")}
 if _,_,_,_,ok=parseWorldPacket(packet,peer+1);ok{t.Fatal("packet from another peer accepted")}
 packet[24]=0;packet[25]=0
 if _,_,_,_,ok=parseWorldPacket(packet,peer);!ok{t.Fatal("one-chunk packet invalid")}
 packet[24]=0;packet[25]=0;packet[22]=0;packet[23]=1
 if _,_,_,_,ok=parseWorldPacket(packet,peer);ok{t.Fatal("invalid chunk index accepted")}
}

func TestWorldEntityOwnershipLifecycle(t *testing.T){
 now:=time.Now();world:=map[uint64]WorldEntity{}
 e:=WorldEntity{ID:11,Owner:7,Kind:worldPed,Op:worldSpawn,Model:0x1234,X:10}
 if !applyWorldEntity(world,e,7,now){t.Fatal("owner spawn rejected")}
 update:=e;update.Op=worldUpdate;update.X=12
 if !applyWorldEntity(world,update,7,now.Add(time.Millisecond)){t.Fatal("owner update rejected")}
 if applyWorldEntity(world,update,8,now){t.Fatal("foreign owner update accepted")}
 if applyWorldEntity(world,WorldEntity{ID:99,Owner:8,Kind:worldPed,Op:worldUpdate,Model:1},8,now){t.Fatal("implicit spawn/update accepted")}
 despawn:=update;despawn.Op=worldDespawn
 if !applyWorldEntity(world,despawn,7,now.Add(2*time.Millisecond)){t.Fatal("owner despawn rejected")}
 if world[11].Op!=worldDespawn{t.Fatal("despawn tombstone missing")}
 expireWorldEntities(world,now.Add(worldEntityTTL+time.Second))
 if _,ok:=world[11];ok{t.Fatal("expired tombstone retained")}
}

func TestWorldInterestManagement(t *testing.T){
 now:=time.Now();world:=map[uint64]WorldEntity{
  1:{ID:1,Owner:2,Kind:worldPed,Op:worldUpdate,Model:1,X:20,Seen:now},
  2:{ID:2,Owner:2,Kind:worldVehicle,Op:worldUpdate,Model:2,X:400,Seen:now},
 }
 p:=nativePeer{id:1}
 binary.BigEndian.PutUint32(p.data[20:24],math.Float32bits(0))
 binary.BigEndian.PutUint32(p.data[24:28],math.Float32bits(0))
 binary.BigEndian.PutUint32(p.data[28:32],math.Float32bits(0))
 out:=worldSnapshotForPeer(world,p,1)
 if len(out)!=1||out[0].ID!=1{t.Fatalf("interest filter returned %+v",out)}
}

func TestWorldSnapshotsAreChunkedAndTargeted(t *testing.T){
 c,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 defer c.Close()
 receiver,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 defer receiver.Close()
 peer:=uint64(99);p:=nativePeer{id:peer,address:receiver.LocalAddr().(*net.UDPAddr)}
 world:=map[uint64]WorldEntity{}
 for i:=uint64(1);i<=worldMaxRecords+1;i++{world[i]=WorldEntity{ID:i,Owner:2,Kind:worldPed,Op:worldUpdate,Model:1,X:float32(i)}}
 seq:=uint32(0);sendWorldSnapshots(c,map[string]nativePeer{"peer":p},world,&seq)
 _=receiver.SetReadDeadline(time.Now().Add(time.Second))
 seen:=0
 for i:=0;i<2;i++{b:=make([]byte,1200);n,_,e:=receiver.ReadFromUDP(b);if e!=nil{t.Fatal(e)}
  if n<worldHeaderSize||string(b[:8])!=worldSnapshotMagic||binary.BigEndian.Uint64(b[8:16])!=peer{t.Fatal("snapshot magic or recipient mismatch")}
  seen+=int(binary.BigEndian.Uint16(b[20:22]))
 }
 if seen!=worldMaxRecords+1{t.Fatalf("expected chunked 15-entity snapshot, got %d",seen)}
}

func TestDuplicateAmbientPedIsOwnedOnlyOnce(t *testing.T){
 now:=time.Now();world:=map[uint64]WorldEntity{}
 first:=WorldEntity{ID:101,Owner:1,Kind:worldPed,Op:worldSpawn,Model:0x1234,X:20,Y:30}
 if !applyWorldEntity(world,first,1,now){t.Fatal("first ambient ped spawn rejected")}
 duplicate:=WorldEntity{ID:202,Owner:2,Kind:worldPed,Op:worldSpawn,Model:0x1234,X:20.5,Y:30.2}
 if applyWorldEntity(world,duplicate,2,now){t.Fatal("near-identical ambient ped accepted from second owner")}
 distinct:=duplicate;distinct.ID=203;distinct.X=24
 if !applyWorldEntity(world,distinct,2,now){t.Fatal("distinct pedestrian should have independent ownership")}
}
