// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "encoding/binary"
 "math"
 "time"
)

// A guest hurt one of the host's people. The relay checks that the person is
// in the host's current world near a living guest on foot and carries the
// report to the host, who alone applies it. Repeats are the guest's; applying
// once is the host's. Only the first exact host receipt is cached, never damage.
const (
 worldHitUpSize   = 40
 worldHitDownSize = 48
 worldHitUp       = "LLWHUP00"
 worldHitDown     = "LLWHDN00"
 worldHitAck      = "LLWHAK00"
 worldHitReceipt  = "LLWHRC00"
 worldHitMax      = 200
 worldHitInterval = 80 * time.Millisecond
 worldHitTTL      = 2 * time.Second
 worldHitRange    = 60.0
 relayWorldHits uint32 = 2
)

type worldHit struct {
 guest, host, entity uint64
 epoch, seq, model uint32
 damage uint16
 result uint8 // 1 applied, 2 refused by the host's game
}
type worldHitState struct {
 last worldHit
 seen, first time.Time
 result uint8
}

func parseWorldHitUp(b []byte)(worldHit,bool){
 var h worldHit
 if len(b)!=worldHitUpSize||string(b[:8])!=worldHitUp||b[38]|b[39]!=0{return h,false}
 h.guest=binary.BigEndian.Uint64(b[8:]);h.entity=binary.BigEndian.Uint64(b[16:]);h.epoch=binary.BigEndian.Uint32(b[24:]);h.seq=binary.BigEndian.Uint32(b[28:]);h.model=binary.BigEndian.Uint32(b[32:]);h.damage=binary.BigEndian.Uint16(b[36:])
 return h,h.guest!=0&&h.entity!=0&&h.epoch!=0&&h.seq!=0&&h.model!=0&&h.damage>=1&&h.damage<=worldHitMax
}
func parseWorldHitAck(b []byte)(worldHit,bool){
 var h worldHit
 if len(b)!=worldHitDownSize||string(b[:8])!=worldHitAck||b[47]!=0{return h,false}
 h.guest=binary.BigEndian.Uint64(b[8:]);h.host=binary.BigEndian.Uint64(b[16:]);h.entity=binary.BigEndian.Uint64(b[24:]);h.epoch=binary.BigEndian.Uint32(b[32:]);h.seq=binary.BigEndian.Uint32(b[36:]);h.model=binary.BigEndian.Uint32(b[40:]);h.damage=binary.BigEndian.Uint16(b[44:]);h.result=b[46]
 return h,h.guest!=0&&h.host!=0&&h.guest!=h.host&&h.entity!=0&&h.epoch!=0&&h.seq!=0&&h.model!=0&&h.damage>=1&&h.damage<=worldHitMax&&(h.result==1||h.result==2)
}
func worldHitPacket(magic string,h worldHit)[]byte{
 b:=make([]byte,worldHitDownSize);copy(b,magic)
 binary.BigEndian.PutUint64(b[8:],h.guest);binary.BigEndian.PutUint64(b[16:],h.host);binary.BigEndian.PutUint64(b[24:],h.entity)
 binary.BigEndian.PutUint32(b[32:],h.epoch);binary.BigEndian.PutUint32(b[36:],h.seq);binary.BigEndian.PutUint32(b[40:],h.model);binary.BigEndian.PutUint16(b[44:],h.damage);b[46]=h.result
 return b
}

func worldHitTarget(world map[uint64]WorldEntity,cut *hostWorldAuthority,host storyHost,p nativePeer,h worldHit,now time.Time)bool{
 // A legacy LLW1 visual record is not a verified current host pool member.
 // Require the exact live complete LLW2 cut and its canonical world record.
 if cut==nil||!cut.latched||cut.owner!=host.id||cut.epoch!=host.epoch||cut.endpoint!=host.endpoint||cut.flags&hostWorldPed==0||cut.seen.IsZero()||now.Before(cut.seen)||now.Sub(cut.seen)>hostWorldLease{return false}
 e,ok:=world[h.entity];entry,inCut:=cut.active[h.entity]
 if !ok||!inCut||entry!=e||e.ID!=h.entity||e.Owner!=host.id||e.Kind!=worldPed||e.Op==worldDespawn||e.Flags!=worldHostVisualPed||e.Model!=h.model||pedVitalityTerminal(e)||e.Seen.IsZero()||now.Before(e.Seen)||now.Sub(e.Seen)>worldHitTTL{return false}
 sum:=0.0
 for i,v:=range [3]float32{e.X,e.Y,e.Z}{d:=float64(math.Float32frombits(binary.BigEndian.Uint32(p.data[20+4*i:])))-float64(v);sum+=d*d}
 return sum<=worldHitRange*worldHitRange // NaN compares false
}

// A historical receipt can be retried after the person dies or leaves the
// cut, but a pending event can only reach the host while the target and both
// current endpoints remain eligible. The raw accepted pose matters: seat
// arbitration may zero an invalid passenger claim in the broadcast bytes.
func reportWorldHit(peers map[string]nativePeer,host storyHost,cut *hostWorldAuthority,world map[uint64]WorldEntity,from string,v worldHit,now time.Time)(nativePeer,worldHit,bool){
 p,ok:=peers[from];h,hosted:=peers[host.endpoint]
 if !ok||!hosted||!lawHostFresh(host,now)||!lawPeerFresh(p,now)||!lawPeerFresh(h,now)||p.address.String()!=from||h.address.String()!=host.endpoint||h.id!=host.id||p.id!=v.guest||p.id==host.id||v.epoch!=host.epoch{return h,v,false}
 v.host=host.id;v.result=0
 s:=p.worldHit;same:=s.last.epoch==v.epoch&&s.last.seq==v.seq
 if same{
  if s.last!=v||s.seen.IsZero()||s.first.IsZero()||now.Before(s.seen)||now.Before(s.first)||now.Sub(s.seen)<worldHitInterval||now.Sub(s.first)>worldHitTTL{return h,v,false}
  if s.result!=0{s.seen=now;p.worldHit=s;peers[from]=p;v.result=s.result;return p,v,true}
 }else if s.last.epoch==v.epoch&&(!nativeNewer(v.seq,s.last.seq)||now.Before(s.first)||now.Sub(s.first)<worldHitInterval){return h,v,false}
 if now.Sub(p.seen)>750*time.Millisecond||now.Sub(h.seen)>750*time.Millisecond||p.reportedVehicle||!verifiedHitParticipant(world,p.id,now){return h,v,false}
 if car,_,_:=vehicle(p.data[:]);car!=0{return h,v,false}
 if !worldHitTarget(world,cut,host,p,v,now){return h,v,false}
 if same{s.seen=now;p.worldHit=s}else{p.worldHit=worldHitState{last:v,seen:now,first:now}}
 peers[from]=p;return h,v,true
}

func confirmWorldHit(peers map[string]nativePeer,host storyHost,from string,v worldHit,now time.Time)(nativePeer,bool){
 h,ok:=peers[from]
 if !ok||from!=host.endpoint||!lawHostFresh(host,now)||!lawPeerFresh(h,now)||h.address.String()!=from||h.id!=host.id||v.host!=host.id||v.epoch!=host.epoch||(v.result!=1&&v.result!=2){return h,false}
 asked:=v;asked.result=0
 for endpoint,p:=range peers{
  if p.id!=v.guest{continue}
  s:=p.worldHit
  if !lawPeerFresh(p,now)||p.address.String()!=endpoint||s.last!=asked||s.first.IsZero()||now.Before(s.first)||now.Sub(s.first)>worldHitTTL||s.result!=0&&s.result!=v.result{return p,false}
  s.result=v.result;p.worldHit=s;peers[endpoint]=p;return p,true
 }
 return h,false
}
