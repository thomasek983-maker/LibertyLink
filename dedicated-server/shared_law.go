// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "encoding/binary"
 "math"
 "time"
)

// One law for the shared world. A guest beside the host reports the stars it
// earned; the host raises its own wanted level and confirms what it read back.
// The relay only carries both statements between the two exact endpoints. It
// never decides a level, and nobody but the host can confirm.
const (
 crimeUpSize   = 32
 crimeDownSize = 36
 crimeUp       = "LLPCUP00" // guest: id, epoch, incident, level
 crimeDown     = "LLPCDN00" // to the host: guest, host, epoch, incident, level
 crimeAck      = "LLPCAK00" // host: the same layout, level read back
 crimeReceipt  = "LLPCRC00" // to the guest
 crimeInterval = 150 * time.Millisecond
 crimeTTL      = 3 * time.Second
 crimeRange    = 150.0 // metres between both players
)

type crimeState struct {
 incident, epoch uint32
 level uint8
 seen, first time.Time
}

type crimeWire struct {
 guest, host uint64
 epoch, incident uint32
 level uint8
}

func parseCrimeUp(b []byte)(crimeWire,bool){
 var v crimeWire
 if len(b)!=crimeUpSize||string(b[:8])!=crimeUp{return v,false}
 for _,x:=range b[25:]{if x!=0{return v,false}}
 v.guest=binary.BigEndian.Uint64(b[8:]);v.epoch=binary.BigEndian.Uint32(b[16:]);v.incident=binary.BigEndian.Uint32(b[20:]);v.level=b[24]
 return v,v.guest!=0&&v.epoch!=0&&v.incident!=0&&v.level>=1&&v.level<=6
}

func parseCrimeAck(b []byte)(crimeWire,bool){
 var v crimeWire
 if len(b)!=crimeDownSize||string(b[:8])!=crimeAck||b[33]|b[34]|b[35]!=0{return v,false}
 v.guest=binary.BigEndian.Uint64(b[8:]);v.host=binary.BigEndian.Uint64(b[16:]);v.epoch=binary.BigEndian.Uint32(b[24:]);v.incident=binary.BigEndian.Uint32(b[28:]);v.level=b[32]
 return v,v.guest!=0&&v.host!=0&&v.guest!=v.host&&v.epoch!=0&&v.incident!=0&&v.level>=1&&v.level<=6
}

func crimePacket(magic string,v crimeWire)[]byte{
 b:=make([]byte,crimeDownSize);copy(b,magic)
 binary.BigEndian.PutUint64(b[8:],v.guest);binary.BigEndian.PutUint64(b[16:],v.host)
 binary.BigEndian.PutUint32(b[24:],v.epoch);binary.BigEndian.PutUint32(b[28:],v.incident);b[32]=v.level
 return b
}

func lawPeerFresh(p nativePeer,now time.Time)bool{return p.address!=nil&&p.id!=0&&!p.seen.IsZero()&&!now.Before(p.seen)&&now.Sub(p.seen)<=nativeTTL}
func lawHostFresh(h storyHost,now time.Time)bool{return h.id!=0&&!h.active&&!h.seen.IsZero()&&!now.Before(h.seen)&&now.Sub(h.seen)<=nativeTTL}

func crimeTogether(a,b nativePeer)bool{
 sum:=0.0
 for i:=20;i<32;i+=4{
  d:=float64(math.Float32frombits(binary.BigEndian.Uint32(a.data[i:])))-float64(math.Float32frombits(binary.BigEndian.Uint32(b.data[i:])))
  sum+=d*d
 }
 return sum<=crimeRange*crimeRange // NaN compares false
}

// reportCrime returns the host peer that must hear it.
func reportCrime(peers map[string]nativePeer,host storyHost,from string,v crimeWire,now time.Time)(nativePeer,crimeWire,bool){
 p,ok:=peers[from];h,hosted:=peers[host.endpoint]
 if !ok||!hosted||!lawHostFresh(host,now)||!lawPeerFresh(p,now)||!lawPeerFresh(h,now)||p.address.String()!=from||h.address.String()!=host.endpoint||h.id!=host.id||p.id!=v.guest||p.id==host.id||v.epoch!=host.epoch||!crimeTogether(p,h){return h,v,false}
 c:=p.crime
 if c.epoch==v.epoch{
  if c.incident==v.incident{
   if c.level!=v.level||c.seen.IsZero()||now.Before(c.seen)||now.Sub(c.seen)<crimeInterval{return h,v,false}
  }else if !nativeNewer(v.incident,c.incident){return h,v,false}
 }
 if c.epoch!=v.epoch||c.incident!=v.incident{c.first=now}
 p.crime=crimeState{incident:v.incident,epoch:v.epoch,level:v.level,seen:now,first:c.first};peers[from]=p
 v.host=host.id
 return h,v,true
}

// confirmCrime returns the guest that must hear it: only for its newest open
// report, only from the host, and never for fewer stars than were reported.
func confirmCrime(peers map[string]nativePeer,host storyHost,from string,v crimeWire,now time.Time)(nativePeer,bool){
 h,ok:=peers[from]
 if !ok||from!=host.endpoint||!lawHostFresh(host,now)||!lawPeerFresh(h,now)||h.address.String()!=from||h.id!=host.id||v.host!=host.id||v.epoch!=host.epoch{return h,false}
 for endpoint,p:=range peers{
  if p.id!=v.guest{continue}
  c:=p.crime
  if !lawPeerFresh(p,now)||p.address.String()!=endpoint||!crimeTogether(p,h)||c.epoch!=v.epoch||c.incident!=v.incident||v.level<c.level||c.seen.IsZero()||now.Before(c.seen)||now.Sub(c.seen)>crimeTTL{return p,false}
  return p,true
 }
 return h,false
}
