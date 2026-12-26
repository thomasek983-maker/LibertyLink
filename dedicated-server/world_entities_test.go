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

func sampleWorldUp(peer uint64, seq uint32, chunk, chunks uint16, record WorldEntity) []byte {
	packet := make([]byte, worldHeaderSize+worldRecordSize)
	copy(packet, worldMagic)
	binary.BigEndian.PutUint64(packet[8:16], peer)
	binary.BigEndian.PutUint32(packet[16:20], seq)
	binary.BigEndian.PutUint16(packet[20:22], 1)
	binary.BigEndian.PutUint16(packet[22:24], chunk)
	binary.BigEndian.PutUint16(packet[24:26], chunks)
	copy(packet[worldHeaderSize:], encodeWorldRecord(record))
	return packet
}

func TestWorldPacketValidatesPeerAndChunks(t *testing.T) {
	const peer = 0x123456789
	entity := WorldEntity{ID: peer, Owner: peer, Kind: worldPlayer, Op: worldSpawn, Model: 1}
	for _, tc := range []struct {
		name          string
		sender        uint64
		chunk, chunks uint16
		valid         bool
	}{
		{"one chunk", peer, 0, 1, true},
		{"last chunk", peer, 1, 2, true},
		{"zero chunk count", peer, 0, 0, false},
		{"index equals count", peer, 1, 1, false},
		{"overly many chunks", peer, 0, worldMaxChunks + 1, false},
		{"foreign peer", peer + 1, 0, 1, false},
	} {
		t.Run(tc.name, func(t *testing.T) {
			packet := sampleWorldUp(peer, 1, tc.chunk, tc.chunks, entity)
			seq, chunk, chunks, records, ok := parseWorldPacket(packet, tc.sender)
			if ok != tc.valid {
				t.Fatalf("accepted=%v, want %v", ok, tc.valid)
			}
			if ok && (seq != 1 || chunk != tc.chunk || chunks != tc.chunks || len(records) != 1 || records[0] != entity) {
				t.Fatalf("wrong header or records: %d %d/%d %+v", seq, chunk, chunks, records)
			}
		})
	}
	valid := sampleWorldUp(peer, 1, 0, 1, entity)
	if _, _, _, _, ok := parseWorldPacket(valid[:len(valid)-1], peer); ok {
		t.Fatal("truncated record accepted")
	}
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
 if applyWorldEntity(world,e,7,now.Add(3*time.Millisecond)){t.Fatal("stale spawn resurrected despawn")}
 
 expireWorldEntities(world,nil,now.Add(worldEntityTTL+time.Second))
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

func TestWorldChunkWindow(t *testing.T) {
 var p nativePeer
 if !acceptWorldChunk(&p,0xffffffff,1,2)||!acceptWorldChunk(&p,0xffffffff,0,2){t.Fatal("out of order chunks denied")}
 if acceptWorldChunk(&p,0xffffffff,1,2)||acceptWorldChunk(&p,0xffffffff,0,3){t.Fatal("duplicate/conflicting batch accepted")}
 if !acceptWorldChunk(&p,0,0,1){t.Fatal("wraparound rejected")}
 if acceptWorldChunk(&p,0xffffffff,0,2)||acceptWorldChunk(&p,1,0,worldMaxChunks+1){t.Fatal("stale/oversized batch accepted")}
 if !acceptWorldChunk(&p,1,0,1){t.Fatal("rejected header advanced generation")}
}

func TestHostOwnsAmbientPedestrians(t *testing.T){
 now:=time.Now();host:=uint64(1)
 local:=WorldEntity{ID:11,Owner:1,Kind:worldPed,Op:worldSpawn,Model:1}
 guest:=WorldEntity{ID:12,Owner:2,Kind:worldPed,Op:worldSpawn,Model:1}
 player:=WorldEntity{ID:2,Owner:2,Kind:worldPlayer,Op:worldSpawn,Model:1}
 if !hostAmbientAllowed(guest,0)||hostAmbientAllowed(guest,host)||!hostAmbientAllowed(local,host)||!hostAmbientAllowed(player,host){t.Fatal("host authority incorrectly applied")}
 world:=map[uint64]WorldEntity{11:local,12:guest,2:player}
 restrictAmbientToHost(world,host,now)
 if world[11].Op!=worldSpawn||world[12].Op!=worldDespawn||world[2].Op!=worldSpawn{t.Fatal("nonhost cleanup affected wrong records")}
}

func TestWorldSnapshotClockCoalescesAndFlushesPending(t *testing.T) {
 now:=time.Unix(100,0)
 var clock worldSnapshotClock
 if clock.take(now){t.Fatal("idle clock emitted a batch")}
 clock.request()
 if !clock.take(now){t.Fatal("first update not emitted")}
 for i:=1;i<50;i++ {
  clock.request()
  if clock.take(now.Add(time.Duration(i)*time.Millisecond)){t.Fatal("burst exceeded 20 Hz")}
 }
 if got:=clock.deadline(now.Add(49*time.Millisecond));!got.Equal(now.Add(worldSnapshotInterval)){t.Fatalf("quiet-peer deadline: %v",got)}
 if !clock.take(now.Add(worldSnapshotInterval)){t.Fatal("pending quiet-peer update not flushed")}
 if clock.take(now.Add(2*worldSnapshotInterval)){t.Fatal("idle clock generated another snapshot")}
 clock.request()
 if !clock.take(now.Add(2*worldSnapshotInterval)){t.Fatal("new generation not delivered")}
}

func TestWorldSnapshotBurstCoalescesOnRealUDP(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1)
 go func(){done<-nativeServe(relay)}()
 defer func(){relay.Close();<-done}()
 peer,err:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr))
 if err!=nil{t.Fatal(err)}
 defer peer.Close()
 const id=uint64(12345)
 if _,err=peer.Write(sampleNative(id,1,1));err!=nil{t.Fatal(err)}
 if err=peer.SetReadDeadline(time.Now().Add(2*time.Second));err!=nil{t.Fatal(err)}
 var buf [1200]byte
 for {
  n,err:=peer.Read(buf[:]);if err!=nil{t.Fatal(err)}
  if n>=worldHeaderSize&&string(buf[:8])==worldSnapshotMagic{break}
 }
 // No later pose traffic is sent. The timer must flush the last dirty world.
 for i:=uint32(1);i<=40;i++ {
  operation:=worldUpdate;if i==1{operation=worldSpawn}
  e:=WorldEntity{ID:id,Owner:id,Kind:worldPlayer,Op:operation,Model:1,X:float32(i)}
  if _,err=peer.Write(sampleWorldUp(id,i,0,1,e));err!=nil{t.Fatal(err)}
 }
 snapshots:=0
 for {
  n,err:=peer.Read(buf[:]);if err!=nil{t.Fatalf("final quiet-LAN update not delivered: %v",err)}
  if n<worldHeaderSize||string(buf[:8])!=worldSnapshotMagic{continue}
  snapshots++
  for offset:=worldHeaderSize;offset+worldRecordSize<=n;offset+=worldRecordSize {
   e,ok:=decodeWorldRecord(buf[offset:offset+worldRecordSize])
   if ok&&e.ID==id&&e.X==40{
    if snapshots>5{t.Fatalf("40-record burst replicated in %d snapshot generations; expected coalescing",snapshots)}
    return
   }
  }
 }
}

func TestParkedVehiclesRequireFreeRoamHost(t *testing.T) {
 now:=time.Now();host:=WorldEntity{ID:91,Owner:1,Kind:worldVehicle,Op:worldSpawn,Model:1}
 guest:=host;guest.ID=92;guest.Owner=2
 if hostAmbientAllowed(host,0)||hostAmbientAllowed(guest,1)||!hostAmbientAllowed(host,1){t.Fatal("parked vehicle host authority invalid")}
 world:=map[uint64]WorldEntity{91:host,92:guest,1:{ID:1,Owner:1,Kind:worldPlayer,Op:worldSpawn,Model:1}}
 restrictParkedVehicles(world,storyHost{id:1,active:false},now)
 if world[91].Op!=worldSpawn||world[92].Op!=worldDespawn{t.Fatal("foreign parked car not tombstoned")}
 restrictParkedVehicles(world,storyHost{id:1,active:true},now)
 if world[91].Op!=worldDespawn||world[1].Op!=worldSpawn{t.Fatal("mission transition affected wrong world records")}
}

func TestParkedVehiclesHostOnlyAndMissionCleanupUDP(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1);go func(){done<-nativeServe(relay)}()
 defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{
  p,err:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if err!=nil{t.Fatal(err)}
  t.Cleanup(func(){p.Close()});return p
 }
 host,guest:=dial(),dial()
 readMagic:=func(p *net.UDPConn,magic string)[]byte{
  t.Helper();_ = p.SetReadDeadline(time.Now().Add(2*time.Second))
  for {var b [1200]byte;n,err:=p.Read(b[:]);if err!=nil{t.Fatal(err)};if n>=8&&string(b[:8])==magic{return b[:n]}}
 }
 send:=func(p *net.UDPConn,b []byte){t.Helper();if _,err:=p.Write(b);err!=nil{t.Fatal(err)}}
 send(host,sampleNative(1,1,1));readMagic(host,nativeDown)
 send(guest,sampleNative(2,1,2));readMagic(guest,nativeDown)
 story:=func(seq uint32,active bool)[]byte{
  b:=make([]byte,storyPacketSize);copy(b,"LLS1UP01");binary.BigEndian.PutUint64(b[8:16],1);binary.BigEndian.PutUint32(b[17:21],seq);if active{b[16]=1};return b
 }
 send(host,story(1,false));readMagic(host,"LLS1DN00")
 remote:=WorldEntity{ID:91,Owner:2,Kind:worldVehicle,Op:worldSpawn,Model:1,X:2}
 local:=WorldEntity{ID:92,Owner:1,Kind:worldVehicle,Op:worldSpawn,Model:1,X:3}
 send(guest,sampleWorldUp(2,1,0,1,remote));send(host,sampleWorldUp(1,1,0,1,local))
 waitVehicle:=func(want uint8){
  t.Helper()
  until:=time.Now().Add(2*time.Second)
  for time.Now().Before(until){
   b:=readMagic(guest,worldSnapshotMagic)
   for offset:=worldHeaderSize;offset+worldRecordSize<=len(b);offset+=worldRecordSize{
    e,ok:=decodeWorldRecord(b[offset:offset+worldRecordSize]);if !ok{t.Fatal("invalid world entity")}
    if e.ID==91&&e.Op!=worldDespawn{t.Fatal("guest authored a parked car")}
    if e.ID==92&&e.Op==want{return}
   }
  }
  t.Fatal("missing host car generation")
 }
 waitVehicle(worldSpawn)
 time.Sleep(260*time.Millisecond)
 send(host,story(2,true));readMagic(host,"LLS1DN00")
 // No additional client pose is sent: the transition schedules the tombstone.
 waitVehicle(worldDespawn)
}

func TestHostVisualPedsHostOnlyAndMissionCleanupUDP(t *testing.T) {
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1);go func(){done<-nativeServe(relay)}()
 defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{
  p,err:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if err!=nil{t.Fatal(err)}
  t.Cleanup(func(){p.Close()});return p
 }
 host,guest:=dial(),dial()
 readMagic:=func(p *net.UDPConn,magic string)[]byte{
  t.Helper();_ = p.SetReadDeadline(time.Now().Add(2*time.Second))
  for {var b [1200]byte;n,err:=p.Read(b[:]);if err!=nil{t.Fatal(err)};if n>=8&&string(b[:8])==magic{return b[:n]}}
 }
 send:=func(p *net.UDPConn,b []byte){t.Helper();if _,err:=p.Write(b);err!=nil{t.Fatal(err)}}
 send(host,sampleNative(1,1,1));readMagic(host,nativeDown)
 send(guest,sampleNative(2,1,2));readMagic(guest,nativeDown)
 story:=func(seq uint32,active bool)[]byte{
  b:=make([]byte,storyPacketSize);copy(b,"LLS1UP01");binary.BigEndian.PutUint64(b[8:16],1);binary.BigEndian.PutUint32(b[17:21],seq);if active{b[16]=1};return b
 }
 send(host,story(1,false));readMagic(host,"LLS1DN00")
 remote:=WorldEntity{ID:91,Owner:2,Kind:worldPed,Flags:worldHostVisualPed,Op:worldSpawn,Model:1,X:2}
 local:=WorldEntity{ID:92,Owner:1,Kind:worldPed,Flags:worldHostVisualPed,Op:worldSpawn,Model:1,X:3}
 send(guest,sampleWorldUp(2,1,0,1,remote));send(host,sampleWorldUp(1,1,0,1,local))
 waitPed:=func(want uint8){
  t.Helper()
  until:=time.Now().Add(2*time.Second)
  for time.Now().Before(until){
   b:=readMagic(guest,worldSnapshotMagic)
   for offset:=worldHeaderSize;offset+worldRecordSize<=len(b);offset+=worldRecordSize{
    e,ok:=decodeWorldRecord(b[offset:offset+worldRecordSize]);if !ok{t.Fatal("invalid world entity")}
    if e.ID==91&&e.Op!=worldDespawn{t.Fatal("guest authored a visual pedestrian")}
    if e.ID==92&&e.Op==want{return}
   }
  }
  t.Fatal("missing host pedestrian generation")
 }
 waitPed(worldSpawn)
 time.Sleep(260*time.Millisecond)
 send(host,story(2,true));readMagic(host,"LLS1DN00")
 // No additional client pose is sent: the transition schedules the tombstone.
 waitPed(worldDespawn)
}

func TestMovingTrafficHostOnlyPoseAndMissionCleanupUDP(t *testing.T) {
 t.Setenv("LLMP_SYNC_MOVING_TRAFFIC","1")
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)}
 done:=make(chan error,1);go func(){done<-nativeServe(relay)}()
 defer func(){relay.Close();<-done}()
 dial:=func()*net.UDPConn{
  p,err:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if err!=nil{t.Fatal(err)}
  t.Cleanup(func(){p.Close()});return p
 }
 host,guest:=dial(),dial()
 readMagic:=func(p *net.UDPConn,magic string)[]byte{
  t.Helper();_ = p.SetReadDeadline(time.Now().Add(2*time.Second))
  for {var b [1200]byte;n,err:=p.Read(b[:]);if err!=nil{t.Fatal(err)};if n>=8&&string(b[:8])==magic{return b[:n]}}
 }
 send:=func(p *net.UDPConn,b []byte){t.Helper();if _,err:=p.Write(b);err!=nil{t.Fatal(err)}}
 send(host,sampleNative(1,1,1));readMagic(host,nativeDown)
 send(guest,sampleNative(2,1,2));readMagic(guest,nativeDown)
 story:=func(seq uint32,active bool)[]byte{
  b:=make([]byte,storyPacketSize);copy(b,"LLS1UP01");binary.BigEndian.PutUint64(b[8:16],1);binary.BigEndian.PutUint32(b[17:21],seq);if active{b[16]=1};return b
 }
 send(host,story(1,false));readMagic(host,"LLS1DN00")
 remote:=WorldEntity{ID:91,Owner:2,Kind:worldVehicle,Op:worldSpawn,Flags:worldHostMovingVehicle,Model:0x4b5c5320,X:2}
 local:=WorldEntity{ID:92,Owner:1,Kind:worldVehicle,Op:worldSpawn,Flags:worldHostMovingVehicle,Model:0x4b5c5320,X:3}
 send(guest,sampleWorldUp(2,1,0,1,remote));send(host,sampleWorldUp(1,1,0,1,local))
 waitVehicle:=func(want uint8,x float32){
  t.Helper()
  until:=time.Now().Add(2*time.Second)
  for time.Now().Before(until){
   b:=readMagic(guest,worldSnapshotMagic)
   for offset:=worldHeaderSize;offset+worldRecordSize<=len(b);offset+=worldRecordSize{
    e,ok:=decodeWorldRecord(b[offset:offset+worldRecordSize]);if !ok{t.Fatal("invalid world entity")}
    if e.ID==91&&e.Op!=worldDespawn{t.Fatal("guest authored a moving car")}
    if e.ID==92&&e.Op==want&&e.X==x{if want==worldUpdate&&(e.VX!=13||e.Heading!=45){t.Fatal("lost moving pose")};return}
   }
  }
  t.Fatal("missing host car generation")
 }
 waitVehicle(worldSpawn,3)
 local.Op=worldUpdate;local.X=7;local.Heading=45;local.VX=13
 send(host,sampleWorldUp(1,2,0,1,local))
 waitVehicle(worldUpdate,7)
 time.Sleep(260*time.Millisecond)
 send(host,story(2,true));readMagic(host,"LLS1DN00")
 // No additional client pose is sent: the transition schedules the tombstone.
 waitVehicle(worldDespawn,7)
}
func TestMovingTrafficRejectsInvalidOwnershipModelAndDuplicates(t *testing.T){
 now:=time.Now();world:=map[uint64]WorldEntity{}
 e:=WorldEntity{ID:91,Owner:1,Kind:worldVehicle,Op:worldSpawn,Flags:worldHostMovingVehicle,Model:0x4b5c5320,X:3,VX:10}
 if !validWorldEntity(e)||!applyWorldEntity(world,e,1,now){t.Fatal("valid traffic rejected")}
 for _,bad:=range []WorldEntity{
  {ID:92,Owner:1,Kind:worldVehicle,Op:worldSpawn,Flags:worldHostMovingVehicle,Model:e.Model,X:3.1,VX:10},
  {ID:93,Owner:1,Kind:worldVehicle,Op:worldSpawn,Flags:worldHostMovingVehicle,Model:1,X:30,VX:10},
  {ID:94,Owner:1,Kind:worldVehicle,Op:worldSpawn,Flags:worldHostMovingVehicle,Model:e.Model,X:30,VX:65,VY:65},
  {ID:95,Owner:1,Kind:worldVehicle,Op:worldSpawn,Flags:worldHostMovingVehicle,Model:e.Model,X:30,Health:100},
 }{if applyWorldEntity(world,bad,1,now){t.Fatalf("invalid or duplicate traffic accepted: %+v",bad)}}
 if applyWorldEntity(world,e,2,now){t.Fatal("foreign owner accepted")}
 bad:=e;bad.Flags=0;bad.Op=worldUpdate;if applyWorldEntity(world,bad,1,now){t.Fatal("dynamic identity changed kind")}
 removeWorldOwner(world,1,now);if world[e.ID].Op!=worldDespawn{t.Fatal("disconnect did not retire vehicle")}
}

func TestWorldPlayerMotionStaleSnapshotDoesNotRefresh(t *testing.T){
 now:=time.Now();const peer=uint64(1)
 e:=WorldEntity{ID:peer,Owner:peer,Kind:worldPlayer,Op:worldSpawn,Model:100,X:3,Heading:90,VX:2,VY:3,VZ:.5,State:1|2|4|8|32|64|worldDriverSeatMap,Flags:2<<12|3<<8|1,Target:123,Seen:now.Add(-800*time.Millisecond)}
 world:=map[uint64]WorldEntity{peer:e};recipient:=nativePeer{id:2};copy(recipient.data[:],sampleNative(2,1,3))
 out:=worldSnapshotForPeer(world,recipient,2);if len(out)!=1{t.Fatal("stale player disappeared")};v:=out[0]
 if v.State&worldPlayerMotionStale==0||v.State&(1|2|4|8|32)!=0||v.VX!=0||v.VY!=0||v.VZ!=0{t.Fatalf("legacy recipient could animate stale state: %+v",v)}
 if v.State&worldDriverSeatMap==0||v.Flags!=e.Flags||v.Target!=e.Target||v.State&64==0{t.Fatal("motion stamp changed independent seat metadata")}
 if world[peer]!=e{t.Fatal("snapshot changed authoritative source record")}
 spoof:=e;spoof.State|=worldPlayerMotionStale
 if _,_,_,_,ok:=parseWorldPacket(sampleWorldUp(peer,1,0,1,spoof),peer);ok{t.Fatal("client forged relay-only stale marker")}
 if applyWorldEntity(world,spoof,peer,now){t.Fatal("world registry accepted forged marker")}
 e.Seen=now;world[peer]=e;out=worldSnapshotForPeer(world,recipient,2)
 if len(out)!=1||out[0].State&worldPlayerMotionStale!=0||out[0].VX!=2{t.Fatal("fresh data not restored")}
}

func TestWorldPlayerMotionStaleRealUDP(t *testing.T){
 relay,err:=net.ListenUDP("udp4",&net.UDPAddr{IP:net.IPv4(127,0,0,1)})
 if err!=nil{t.Fatal(err)};done:=make(chan error,1);go func(){done<-nativeServe(relay)}();defer func(){relay.Close();<-done}()
 dial:=func(id uint64)*net.UDPConn{
  t.Helper();p,e:=net.DialUDP("udp4",nil,relay.LocalAddr().(*net.UDPAddr));if e!=nil{t.Fatal(e)};t.Cleanup(func(){p.Close()})
  if _,e=p.Write(sampleNative(id,1,3));e!=nil{t.Fatal(e)}
  var b [1200]byte;_ = p.SetReadDeadline(time.Now().Add(2*time.Second));for{n,e:=p.Read(b[:]);if e!=nil{t.Fatal(e)};if n>=8&&string(b[:8])==nativeDown{break}}
  return p
 }
 source,guest:=dial(1),dial(2)
 sample:=WorldEntity{ID:1,Owner:1,Kind:worldPlayer,Op:worldSpawn,Model:100,X:3,Heading:90,VX:3,State:1|2|8|32}
 other:=WorldEntity{ID:2,Owner:2,Kind:worldPlayer,Op:worldSpawn,Model:101,X:3}
 send:=func(c *net.UDPConn,b []byte){t.Helper();if _,e:=c.Write(b);e!=nil{t.Fatal(e)}}
 wait:=func(stale bool,wantVX float32){
  t.Helper();_ = guest.SetReadDeadline(time.Now().Add(2*time.Second));var b [1200]byte
  for{n,e:=guest.Read(b[:]);if e!=nil{t.Fatal(e)};if n<worldHeaderSize||string(b[:8])!=worldSnapshotMagic{continue}
   for off:=worldHeaderSize;off+worldRecordSize<=n;off+=worldRecordSize{
    v,ok:=decodeWorldRecord(b[off:off+worldRecordSize]);if !ok{t.Fatal("invalid snapshot")};if v.ID!=1||v.Op==worldDespawn||(v.State&worldPlayerMotionStale!=0)!=stale||v.VX!=wantVX{continue}
    if stale&&(v.State&(1|2|4|8|32)!=0||v.VY!=0||v.VZ!=0){t.Fatal("stale motion remained visible to old parser")}
    return
   }
  }
 }
 send(source,sampleWorldUp(1,1,0,1,sample));wait(false,3)
 time.Sleep(650*time.Millisecond)
 // Independent position traffic remains fresh but metadata is expired.
 send(source,sampleNative(1,2,4));send(guest,sampleNative(2,2,3));send(guest,sampleWorldUp(2,1,0,1,other));wait(true,0)
 sample.Op=worldUpdate;sample.X=4;sample.VX=5;send(source,sampleWorldUp(1,2,0,1,sample));wait(false,5)
}
