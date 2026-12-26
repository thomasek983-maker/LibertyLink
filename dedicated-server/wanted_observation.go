// SPDX-License-Identifier: GPL-3.0-only
package main

import (
 "encoding/binary"
 "time"
)

// Read-only host telemetry, not a wanted command or police sync protocol.
const wantedSize = 32
const wantedUp = "LLPWUP00"
const wantedDown = "LLPWDN00"
const wantedTTL = 1500*time.Millisecond
const wantedMinInterval = 200*time.Millisecond

type wantedObservation struct {
 id uint64
 epoch,seq uint32
 present bool
 level uint8
 seen time.Time
 sequenceSeen bool
}

func parseWantedUp(b []byte)(wantedObservation,bool){
 var v wantedObservation
 if len(b)!=wantedSize||string(b[:8])!=wantedUp||b[24]>1{return v,false}
 for _,x:=range b[26:]{if x!=0{return v,false}}
 v.id=binary.BigEndian.Uint64(b[8:16]);v.epoch=binary.BigEndian.Uint32(b[16:20]);v.seq=binary.BigEndian.Uint32(b[20:24]);v.present=b[24]==1;v.level=b[25]
 return v,v.id!=0&&v.epoch!=0&&v.level<=6&&(v.present||v.level==0)
}

func syncWanted(v *wantedObservation,host storyHost,now time.Time){
 if host.id==0||host.active||v.id!=host.id||v.epoch!=host.epoch||host.seen.IsZero()||now.Before(host.seen)||now.Sub(host.seen)>nativeTTL{
  *v=wantedObservation{id:host.id,epoch:host.epoch};return
 }
 if !v.seen.IsZero()&&(now.Before(v.seen)||now.Sub(v.seen)>=wantedTTL){v.present=false;v.level=0}
}

// A non-host may only poll. Even an absent guest packet cannot clear the
// host's observation. Only the exact registered current host endpoint can
// publish/withdraw; source sequence and epoch cannot be replayed.
func applyWanted(v *wantedObservation,host storyHost,p nativePeer,s wantedObservation,now time.Time)bool{
 syncWanted(v,host,now)
 if host.id==0||host.active||s.epoch!=host.epoch||s.id!=p.id||p.address==nil||p.seen.IsZero()||now.Before(p.seen)||now.Sub(p.seen)>nativeTTL{return false}
 if p.id!=host.id||p.address.String()!=host.endpoint{return !s.present&&s.level==0}
 if host.seen.IsZero()||now.Before(host.seen)||now.Sub(host.seen)>nativeTTL||s.level>6||!s.present&&s.level!=0{return false}
 if v.sequenceSeen&&(!nativeNewer(s.seq,v.seq)||((s.present||!v.present)&&now.Sub(v.seen)<wantedMinInterval)){return false}
 s.seen=now;s.sequenceSeen=true;*v=s;return true
}

func wantedPacket(v wantedObservation,now time.Time)[]byte{
 b:=make([]byte,wantedSize);copy(b,wantedDown)
 binary.BigEndian.PutUint64(b[8:16],v.id);binary.BigEndian.PutUint32(b[16:20],v.epoch);binary.BigEndian.PutUint32(b[20:24],v.seq)
 if v.present&&!v.seen.IsZero()&&!now.Before(v.seen)&&now.Sub(v.seen)<wantedTTL{
  b[24]=1;b[25]=v.level;binary.BigEndian.PutUint16(b[26:28],uint16(now.Sub(v.seen)/time.Millisecond))
 }
 return b
}
