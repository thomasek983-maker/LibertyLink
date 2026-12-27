// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "encoding/binary"
 "math"
 "net"
 "sort"
 "time"
)

const (
 worldMagic = "LLW1ENT0"
 worldSnapshotMagic = "LLW1SNAP"
 worldHeaderSize = 28
 worldRecordSize = 64
 worldMaxRecords = 14
 worldMaxChunks = 40 // ceil(512 / 14), with a small compatibility margin
 worldInterestRadius = 220.0
 worldEntityTTL = 3*time.Second
 // Coalesce world pose/metadata changes into a bounded 20 Hz snapshot stream.
 // LLN3 player poses remain independent and are never delayed by this timer.
 worldSnapshotInterval = 50*time.Millisecond
 worldEntityCap = 512
 worldPeerEntityCap = 128
)

const (
 worldPed uint8 = 1
 worldVehicle uint8 = 2
 worldObject uint8 = 3
 worldPlayer uint8 = 4
 worldSpawn uint8 = 1
 worldUpdate uint8 = 2
 worldDespawn uint8 = 3
 worldHostMovingVehicle uint16 = 2
 worldPlayerMotionStale uint16 = 0x4000

)

type WorldEntity struct {
 ID uint64
 Owner uint64
 Kind uint8
 Op uint8
 Flags uint16
 Model uint32
 X,Y,Z,Heading float32
 VX,VY,VZ float32
 Health uint16
 State uint16
 Animation uint32
 Target uint32
 Seen time.Time
 // Relay-only: a live LLN3 identity's LLW1 body observation can go quiet
 // without ending the player's identity. Keep its registry slot/owner/seq
 // relationship, but omit the expired sample from snapshots until renewed.
 bodyDormant bool
}

func decodeWorldRecord(b []byte) (WorldEntity,bool) {
 var e WorldEntity
 if len(b)!=worldRecordSize{return e,false}
 e.ID=binary.BigEndian.Uint64(b[0:8])
 e.Owner=binary.BigEndian.Uint64(b[8:16])
 e.Kind=b[16];e.Op=b[17];e.Flags=binary.BigEndian.Uint16(b[18:20])
 e.Model=binary.BigEndian.Uint32(b[20:24])
 e.X=math.Float32frombits(binary.BigEndian.Uint32(b[24:28]))
 e.Y=math.Float32frombits(binary.BigEndian.Uint32(b[28:32]))
 e.Z=math.Float32frombits(binary.BigEndian.Uint32(b[32:36]))
 e.Heading=math.Float32frombits(binary.BigEndian.Uint32(b[36:40]))
 e.VX=math.Float32frombits(binary.BigEndian.Uint32(b[40:44]))
 e.VY=math.Float32frombits(binary.BigEndian.Uint32(b[44:48]))
 e.VZ=math.Float32frombits(binary.BigEndian.Uint32(b[48:52]))
 e.Health=binary.BigEndian.Uint16(b[52:54])
 e.State=binary.BigEndian.Uint16(b[54:56])
 e.Animation=binary.BigEndian.Uint32(b[56:60])
 e.Target=binary.BigEndian.Uint32(b[60:64])
 return e,validWorldEntity(e)
}

// Must stay the same rule as civilian_traffic_model() in llmp_native_net.h: a
// single record refused here refuses the host's whole cut. Any vehicle model
// except emergency services, whose crews the game's own scripts drive.
var emergencyModels=func()map[uint32]bool{
 m:=map[uint32]bool{}
 for _,name:=range []string{"police","police2","polpatriot","noose","nstockade","pstockade","fbi","ambulance","firetruk","predator","polmav","annihilator"}{
  var hash uint32
  for _,c:=range []byte(name){hash+=uint32(c);hash+=hash<<10;hash^=hash>>6}
  hash+=hash<<3;hash^=hash>>11;hash+=hash<<15
  m[hash]=true
 }
 return m
}()
func movingTrafficModel(model uint32)bool{return model>0xffff&&!emergencyModels[model]}
func movingTraffic(e WorldEntity)bool{return e.Kind==worldVehicle&&e.Flags==worldHostMovingVehicle}
// Ped vitality tags are used only by strict LLW2 UP01. Values stamped by
// the relay cannot be supplied by an owner or by a legacy world report.
const (
 pedVitalityUnknownSource uint16 = 0x5600
 pedVitalityAliveSource uint16 = 0x5601
 pedVitalityDeadSource uint16 = 0x5602
 pedVitalityUnknownRelay uint16 = 0x5610
 pedVitalityAliveRelay uint16 = 0x5611
 pedVitalityDeadRelay uint16 = 0x5612
)
func validPedVitalitySource(e WorldEntity) bool {
 return e.Kind == worldPed && e.Flags == worldHostVisualPed && e.Animation == 0 && e.Target == 0 && ((e.State == pedVitalityAliveSource && e.Health > 0) || ((e.State == pedVitalityUnknownSource || e.State == pedVitalityDeadSource) && e.Health == 0))
}
func pedVitalityTerminal(e WorldEntity) bool { return e.Kind == worldPed && e.State == pedVitalityDeadRelay && e.Health == 0 }
func stripPedVitality(e *WorldEntity) {
 if e.Kind == worldPed && (e.State & 0xfff0 == 0x5600 || e.State & 0xfff0 == 0x5610) { e.Health = 0; e.State = 0; e.Animation = 0; e.Target = 0 }
}
func validWorldEntity(e WorldEntity) bool {
 if e.ID==0||e.Owner==0{return false}
 if e.Kind<worldPed||e.Kind>worldPlayer||e.Op<worldSpawn||e.Op>worldDespawn{return false}
 if e.Op!=worldDespawn && e.Model==0{return false}
 if e.Kind==worldVehicle&&e.Flags!=0&&!movingTraffic(e){return false}
 if movingTraffic(e)&&e.Op!=worldDespawn&&(!movingTrafficModel(e.Model)||math.Hypot(float64(e.VX),float64(e.VY))>65||math.Abs(float64(e.VZ))>10||e.Health!=0||e.State!=0||e.Animation!=0||e.Target!=0){return false}
 for _,v:=range []float32{e.X,e.Y,e.Z,e.Heading,e.VX,e.VY,e.VZ}{
  if math.IsNaN(float64(v))||math.IsInf(float64(v),0){return false}
 }
 if math.Abs(float64(e.X))>10000||math.Abs(float64(e.Y))>10000||math.Abs(float64(e.Z))>10000||math.Abs(float64(e.Heading))>360{return false}
 if math.Abs(float64(e.VX))>150||math.Abs(float64(e.VY))>150||math.Abs(float64(e.VZ))>150{return false}
 if e.Kind==worldPlayer && e.ID!=e.Owner{return false}
 if e.Kind==worldPlayer&&e.State&worldDriverSeatMap!=0{if _,ok:=parseDriverSeatMap(e);!ok{return false}}
 return true
}

func encodeWorldRecord(e WorldEntity) []byte {
 b:=make([]byte,worldRecordSize)
 binary.BigEndian.PutUint64(b[0:8],e.ID);binary.BigEndian.PutUint64(b[8:16],e.Owner)
 b[16]=e.Kind;b[17]=e.Op;binary.BigEndian.PutUint16(b[18:20],e.Flags)
 binary.BigEndian.PutUint32(b[20:24],e.Model)
 for i,v:=range []float32{e.X,e.Y,e.Z,e.Heading,e.VX,e.VY,e.VZ}{
  binary.BigEndian.PutUint32(b[24+i*4:28+i*4],math.Float32bits(v))
 }
 binary.BigEndian.PutUint16(b[52:54],e.Health);binary.BigEndian.PutUint16(b[54:56],e.State)
 binary.BigEndian.PutUint32(b[56:60],e.Animation);binary.BigEndian.PutUint32(b[60:64],e.Target)
 return b
}

func parseWorldPacket(b []byte, peer uint64) (uint32,uint16,uint16,[]WorldEntity,bool) {
 if len(b)<worldHeaderSize||string(b[:8])!=worldMagic||binary.BigEndian.Uint64(b[8:16])!=peer{return 0,0,0,nil,false}
 seq:=binary.BigEndian.Uint32(b[16:20])
 count:=binary.BigEndian.Uint16(b[20:22])
 chunk:=binary.BigEndian.Uint16(b[22:24])
 chunks:=binary.BigEndian.Uint16(b[24:26])
 if count>worldMaxRecords||chunks==0||chunks>worldMaxChunks||chunk>=chunks||len(b)!=worldHeaderSize+int(count)*worldRecordSize{return 0,0,0,nil,false}
 records:=make([]WorldEntity,0,count)
 for i:=0;i<int(count);i++{
  e,ok:=decodeWorldRecord(b[worldHeaderSize+i*worldRecordSize:worldHeaderSize+(i+1)*worldRecordSize])
  if !ok||e.Owner!=peer||(e.Kind==worldPlayer&&e.State&worldPlayerMotionStale!=0){return 0,0,0,nil,false}
  records=append(records,e)
 }
 return seq,chunk,chunks,records,true
}

func marshalWorldSnapshot(recipient uint64,seq uint32,chunk,chunks uint16,records []WorldEntity) []byte {
 if len(records)>worldMaxRecords{records=records[:worldMaxRecords]}
 b:=make([]byte,worldHeaderSize+len(records)*worldRecordSize)
 copy(b[:8],worldSnapshotMagic);binary.BigEndian.PutUint64(b[8:16],recipient)
 binary.BigEndian.PutUint32(b[16:20],seq);binary.BigEndian.PutUint16(b[20:22],uint16(len(records)))
 binary.BigEndian.PutUint16(b[22:24],chunk);binary.BigEndian.PutUint16(b[24:26],chunks)
 binary.BigEndian.PutUint16(b[26:28],worldParkedAppearanceCap)
 for i,e:=range records{copy(b[worldHeaderSize+i*worldRecordSize:],encodeWorldRecord(e))}
 return b
}

func applyWorldEntity(world map[uint64]WorldEntity,e WorldEntity,peer uint64,now time.Time) bool {
 if !validWorldEntity(e)||e.Owner!=peer||(e.Kind==worldPlayer&&e.State&worldPlayerMotionStale!=0)||(e.Kind!=worldPlayer&&e.Op!=worldDespawn&&e.ID==e.Owner){return false}
 // A host upload is never allowed to supply a relay-stamped appearance.
 // Malformed optional appearance is ignored without losing parked position.
 if parkedAppearanceTagged(e)&&!validParkedAppearanceSource(e){stripParkedAppearance(&e)}
 stripPedVitality(&e)
 old,exists:=world[e.ID]
 // Despawn is an owner/identity operation, not a new spatial observation.
 // Preserve the last live position so recipients near the old replica see
 // its tombstone even when an older sender supplies an empty removal record.
 if e.Op==worldDespawn{
  if !exists||old.Owner!=peer||old.Kind!=e.Kind||old.Op==worldDespawn{return false}
  old.Op=worldDespawn;old.Seen=now;old.bodyDormant=false;world[e.ID]=old
  return true
 }
 if exists&&(movingTraffic(old)||movingTraffic(e))&&(old.Model!=e.Model||old.Flags!=e.Flags){return false}
 if !exists&&movingTraffic(e){
  // Prevent a second live dynamic visual with the same model nearly on top of the first.
  for _,v:=range world{if v.Op==worldDespawn||!movingTraffic(v)||v.Model!=e.Model{continue};dx,dy,dz:=float64(v.X-e.X),float64(v.Y-e.Y),float64(v.Z-e.Z);if dx*dx+dy*dy+dz*dz<4{return false}}
 }
 switch e.Op{
 case worldSpawn:
  if exists&&(old.Owner!=peer||old.Kind!=e.Kind||old.Op==worldDespawn){return false}
  if !exists{
   // Never let ambient/object churn consume the last four global slots
   // or the owner's last body slot. No cap increase or active eviction.
   limit:=worldEntityCap;if e.Kind!=worldPlayer{limit-=nativeCap}
   if len(world)>=limit{return false}
   owned,ownedNonPlayer:=0,0
   for _,v:=range world{if v.Owner==peer&&v.Op!=worldDespawn{owned++;if v.Kind!=worldPlayer{ownedNonPlayer++}}}
   if owned>=worldPeerEntityCap||(e.Kind!=worldPlayer&&ownedNonPlayer>=worldPeerEntityCap-1){return false}
   // Two clients may independently discover the same ambient pedestrian.
   // Keep the first owner for near-identical model/position candidates so
   // the shared world does not accumulate duplicate copies.
   if e.Kind==worldPed{
    for _,v:=range world{
     if v.Op==worldDespawn||v.Owner==peer||v.Kind!=worldPed||v.Model!=e.Model{continue}
     dx,dy,dz:=float64(v.X-e.X),float64(v.Y-e.Y),float64(v.Z-e.Z)
     if dx*dx+dy*dy+dz*dz<1.5625{return false}
    }
   }
  }
 case worldUpdate:
  if !exists||old.Owner!=peer||old.Kind!=e.Kind||old.Op==worldDespawn{return false}
 }
 e.Seen=now;e.bodyDormant=false
 world[e.ID]=e
 return true
}

// Unflagged WorldPed keeps legacy wire compatibility. Flagged pedestrians
// and parked WorldVehicle records are host-only, free-roam visual replicas.
const worldHostVisualPed uint16 = 1
func isHostVisual(e WorldEntity)bool{return e.Kind==worldVehicle||(e.Kind==worldPed&&e.Flags==worldHostVisualPed)}
func hostAmbientAllowed(e WorldEntity,host uint64)bool{
 if e.Op==worldDespawn{return true}
 if isHostVisual(e){return host!=0&&e.Owner==host}
 return host==0||e.Kind!=worldPed||e.Owner==host
}
func restrictParkedVehicles(world map[uint64]WorldEntity,host storyHost,now time.Time){
 for id,e:=range world{if isHostVisual(e)&&e.Op!=worldDespawn&&(host.id==0||host.active||e.Owner!=host.id){e.Op=worldDespawn;e.Seen=now;world[id]=e}}
}
func restrictAmbientToHost(world map[uint64]WorldEntity,host uint64,now time.Time){
 for id,e:=range world{if !hostAmbientAllowed(e,host){e.Op=worldDespawn;e.Seen=now;world[id]=e}}
}
// The registered LLN3 peer ID outlives an interrupted body-metadata stream.
// Only a genuine peer removal or explicit owner despawn is terminal for that
// body identity. A dormant sample cannot refresh a recipient, grant seats,
// combat readiness or pose; a newer valid body spawn/update can restore it.
func registeredWorldPlayer(peers map[string]nativePeer,id uint64,now time.Time)bool{
 for _,p:=range peers{if p.id==id&&!p.seen.IsZero()&&!now.Before(p.seen)&&now.Sub(p.seen)<=nativeTTL{return true}}
 return false
}
func worldEntityIDAvailable(e WorldEntity,peers map[string]nativePeer,now time.Time)bool{
 // LLW1 has a shared ID namespace. A non-player record may not claim
 // its owner's body ID or another currently registered body's ID.
 return e.Kind==worldPlayer||e.Op==worldDespawn||(e.ID!=e.Owner&&!registeredWorldPlayer(peers,e.ID,now))
}
func expireWorldEntities(world map[uint64]WorldEntity,peers map[string]nativePeer,now time.Time) bool {
 changed:=false
 for id,e:=range world{
  if e.Op==worldDespawn {
   if now.Sub(e.Seen)>worldEntityTTL{delete(world,id);changed=true}
  }else if now.Sub(e.Seen)>worldEntityTTL{
   if e.Kind==worldPlayer&&registeredWorldPlayer(peers,e.Owner,now){
    if !e.bodyDormant{e.bodyDormant=true;world[id]=e;changed=true}
   }else{
    e.Op=worldDespawn;e.Seen=now;e.bodyDormant=false;world[id]=e;changed=true
   }
  }
 }
 return changed
}

func removeWorldOwner(world map[uint64]WorldEntity,owner uint64,now time.Time) {
 for id,e:=range world{if e.Owner==owner&&e.Op!=worldDespawn{e.Op=worldDespawn;e.Seen=now;e.bodyDormant=false;world[id]=e}}
}

func worldSnapshotForPeer(world map[uint64]WorldEntity,p nativePeer,peerID uint64) []WorldEntity {
 px:=float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[20:24])))
 py:=float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[24:28])))
 pz:=float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[28:32])))
 out:=make([]WorldEntity,0,len(world))
 now:=time.Now()
 for _,e:=range world{
  if e.bodyDormant{continue}
  dx,dy,dz:=float64(e.X)-px,float64(e.Y)-py,float64(e.Z)-pz
  if dx*dx+dy*dy+dz*dz>worldInterestRadius*worldInterestRadius{continue}
  // Do not turn expired owner observations into fresh-looking seat grants.
  if e.Kind==worldPlayer&&e.State&worldDriverSeatMap!=0&&!freshDriverSeatMap(e,now){
   e.State &^=worldDriverSeatMap;e.Flags=0;e.Target=0
  }
  // LLW1 does not carry an original observation timestamp. Mark stale
  // player movement in the outgoing copy so another peer's fresh packet
  // cannot perpetually refresh velocity/aim/fire on every recipient.
  if e.Kind==worldPlayer&&e.Op!=worldDespawn&&(e.Seen.IsZero()||now.Before(e.Seen)||now.Sub(e.Seen)>600*time.Millisecond){
   e.VX,e.VY,e.VZ=0,0,0;e.State &^= 1|2|4|8|32;e.State|=worldPlayerMotionStale
  }
  // Ambient data is also relayed repeatedly. Clear stale movement on the
  // outgoing copy without changing the owner record or its identity/expiry.
  if isHostVisual(e)&&e.Op!=worldDespawn&&(e.Seen.IsZero()||now.Before(e.Seen)||now.Sub(e.Seen)>600*time.Millisecond){
   e.VX,e.VY,e.VZ=0,0,0
  }
  stampParkedAppearance(&e,now)
  out=append(out,e)
 }
 sort.Slice(out,func(i,j int)bool{return out[i].ID<out[j].ID})
 return out
}

// worldSnapshotClock is owned by the relay's single read loop. A valid
// update marks the world dirty; the latest complete state is sent no more
// than once per interval, even when several peers upload overlapping chunks.
// A pending batch has a read deadline so a quiet LAN still receives the
// last update. There is no queue of obsolete snapshots to drain.
type worldSnapshotClock struct {
 pending bool
 next time.Time
}
func (s *worldSnapshotClock) request() { s.pending=true }
func (s *worldSnapshotClock) take(now time.Time) bool {
 if !s.pending||now.Before(s.next){return false}
 s.pending=false
 s.next=now.Add(worldSnapshotInterval)
 return true
}
func (s *worldSnapshotClock) deadline(now time.Time) time.Time {
 deadline:=now.Add(time.Second)
 if s.pending&&s.next.Before(deadline){
  if s.next.Before(now){return now}
  return s.next
 }
 return deadline
}

func sendWorldSnapshots(c *net.UDPConn,peers map[string]nativePeer,world map[uint64]WorldEntity,sequence *uint32) {
 *sequence++
 for key,p:=range peers{
  records:=worldSnapshotForPeer(world,p,p.id)
  chunks:=(len(records)+worldMaxRecords-1)/worldMaxRecords
  if chunks==0{chunks=1}
  for chunk:=0;chunk<chunks;chunk++{
   start:=chunk*worldMaxRecords;end:=start+worldMaxRecords;if end>len(records){end=len(records)}
   packet:=marshalWorldSnapshot(p.id,*sequence,uint16(chunk),uint16(chunks),records[start:end])
   _,_=c.WriteToUDP(packet,p.address)
  }
  _=key
 }
}
