// SPDX-License-Identifier: GPL-3.0-only
// LLN3 native LAN relay extracted from the LibertyLink 0.3.0 launcher.
package main
import (
 "crypto/rand"
 "encoding/binary"
 "encoding/json"
 "errors"
 "flag"
 "fmt"
 "io"
 "math"
 "net"
 "os"
 "sync/atomic"
 "time"
)
const nativePort = 27890
const nativeDiscoveryPort = 27891
const nativePacket = 52
const nativeCap = 4
const nativeTTL = 3*time.Second
const nativeUp = "LLN3UP00"
const nativeDown = "LLN3DN00"
const ndQuery = "LLN3FIND"
const ndReply = "LLN3HERE"
type nativePeer struct {
 address *net.UDPAddr
 id uint64
 seq uint32
 data [nativePacket]byte
 seen time.Time // current real pose; zero while held, never renewed by lease
 leaseSeen time.Time
 held bool
 heldPoseSeq,leaseSeq uint32
 worldSeq uint32
 worldSeqSeen bool
 worldChunkCount uint16
 worldChunkMask uint64
 nickname string
 nicknameSeen time.Time
 storySeq uint32
 storySeqSeen bool
 storySeqReceived time.Time
 seatOwner uint64
 seatGeneration uint32
 seatResetRequired bool
 driverSeatSerial uint32
 driverSeatRetired bool
 // LLV2: the driver's physical car as named in its latest pose (0: not
 // stated), whether that peer speaks LLN3UP01, and its last capability query.
 instance uint32
 crime crimeState // newest report for the shared law
 worldHit worldHitState // newest hit on one of the host's people
 reportedVehicle bool // raw accepted LLN3 claim, before seat arbitration
 returnPose rawCarReturnPose // actual accepted pre-arbitration wire pose, never sanitized
 returnCap hostCarReturnCapability
 transferOpt identityTransferOpt
 identified bool
 extensionsSeen time.Time
}
// A held membership reserves the registered ID/endpoint but is not a pose.
func peerLeaseLive(p nativePeer, now time.Time) bool {
 t:=p.seen;if p.held{t=p.leaseSeen};return !t.IsZero()&&!now.Before(t)&&now.Sub(t)<=nativeTTL
}
const nativeLeaseSize=32
const nativeLeaseUp="LLN3KU00"
const nativeLeaseDown="LLN3KD00"
func acceptNativeLease(p *nativePeer,b []byte,inc uint64,now time.Time)bool{
 if len(b)!=nativeLeaseSize||string(b[:8])!=nativeLeaseUp||!peerLeaseLive(*p,now)||p.id!=binary.BigEndian.Uint64(b[8:16])||inc==0||inc!=binary.BigEndian.Uint64(b[16:24]){return false}
 poseSeq,leaseSeq:=binary.BigEndian.Uint32(b[24:28]),binary.BigEndian.Uint32(b[28:32]);if leaseSeq==0||p.leaseSeq!=0&&!nativeNewer(leaseSeq,p.leaseSeq){return false}
 watermark:=p.seq;if p.held{watermark=p.heldPoseSeq}
 if poseSeq!=watermark&&!nativeNewer(poseSeq,watermark){return false}
 if p.held&&now.Sub(p.leaseSeen)<100*time.Millisecond{return false}
 p.held=true;p.heldPoseSeq=poseSeq;p.leaseSeq=leaseSeq;p.leaseSeen=now;p.seen=time.Time{}
 return true
}
func localIP(s string) bool {
 ip:=net.ParseIP(s)
 return ip!=nil && ip.To4()!=nil && (ip.IsPrivate() || ip.IsLoopback() || ip.IsLinkLocalUnicast() || (ip.To4()[0]==100 && ip.To4()[1]>=64 && ip.To4()[1]<=127))
}
func validNativePacket(b []byte,magic string) bool {
 if len(b)!=nativePacket || string(b[:8])!=magic || binary.BigEndian.Uint64(b[8:16])==0 {return false}
 for i:=20;i<36;i+=4 {
  v:=float64(math.Float32frombits(binary.BigEndian.Uint32(b[i:i+4])))
  limit:=10000.0; if i==32 {limit=360}
  if math.IsNaN(v)||math.IsInf(v,0)||math.Abs(v)>limit {return false}
 }
 car, owner, seat := vehicle(b)
 id:=binary.BigEndian.Uint64(b[8:16])
 if car==0{return owner==0&&seat==0}
 // 1..12: the original list. Any other vehicle is its model hash.
 if car>12&&car<=0xffff||seat>8||owner==0{return false}
 if seat==0{return owner==id}
 return owner!=id
}
func vehicle(b []byte)(uint32,uint64,uint32){
 return binary.BigEndian.Uint32(b[36:40]),binary.BigEndian.Uint64(b[40:48]),binary.BigEndian.Uint32(b[48:52])
}
// A passenger can only claim a seat of an active driver using the same model.
// Preserve the first claim until that peer changes seat or expires.
func acceptPassenger(p *nativePeer, peers map[string]nativePeer){
 car,owner,seat:=vehicle(p.data[:])
 if car==0||seat==0{return}
 driver:=false
 conflict:=false
 for _,q:=range peers{
  if q.id==p.id||q.held{continue}
  qc,qo,qs:=vehicle(q.data[:])
  if q.id==owner&&qo==owner&&qc==car&&qs==0{driver=true}
  if qo==owner&&qs==seat&&qc==car{conflict=true}
 }
 if !driver||conflict{clear(p.data[36:52])}
}
// Revalidate cached passengers whenever the driver's pose changes or a peer
// expires. Otherwise a disconnected driver, or an exit/re-entry into the
// same model, can retain a ghost seat claim in the relay and reject another
// legitimate passenger. Retire the orphaned owner's claim until the passenger
// actually reports leaving it (the same reset gate used for seat generations).
// Preserve original pose/sequence; never fabricate a client sequence.
func clearOrphanPassengerClaims(peers map[string]nativePeer) {
 for key,p:=range peers{
  if p.held{continue}
  car,owner,seat:=vehicle(p.data[:])
  if car==0||seat==0{continue}
  validDriver:=false
  for _,q:=range peers{
   if q.id!=owner||q.held{continue}
   qc,qo,qs:=vehicle(q.data[:])
   if qc==car&&qo==owner&&qs==0{validDriver=true}
   break
  }
  if !validDriver{
   // Prevent a delayed claim of the same model/owner after replacement.
   p.seatOwner=owner;p.seatResetRequired=true
   clear(p.data[36:52]);peers[key]=p
  }
 }
}
// LLP1 is optional and backward-compatible with existing LLN3 peers.
const nicknameMax = 24
const nicknamePacketSize = 17 + nicknameMax
func validNickname(s string) bool {
 if len(s)>nicknameMax{return false}
 if len(s)==0{return true}
 if s[0]==' '||s[len(s)-1]==' '{return false}
 for i:=0;i<len(s);i++{c:=s[i];if !(c>='A'&&c<='Z'||c>='a'&&c<='z'||c>='0'&&c<='9'||c=='_'||c=='-'||c==' '){return false}}
 return true
}
func parseNickname(b []byte,magic string)(uint64,string,bool){
 if len(b)!=nicknamePacketSize||string(b[:8])!=magic||b[16]>nicknameMax{return 0,"",false}
 id:=binary.BigEndian.Uint64(b[8:16]);n:=int(b[16])
 if id==0{return 0,"",false}
 for _,v:=range b[17+n:]{if v!=0{return 0,"",false}}
 name:=string(b[17:17+n]);if !validNickname(name){return 0,"",false}
 return id,name,true
}
func nicknamePacket(id uint64,name string,magic string)[]byte{
 if id==0||!validNickname(name){return nil}
 b:=make([]byte,nicknamePacketSize);copy(b,magic);binary.BigEndian.PutUint64(b[8:16],id);b[16]=byte(len(name));copy(b[17:],name);return b
}
// A nickname can only be updated by its currently registered source endpoint.
// Receiving a nickname never registers/refreshes a gameplay peer. Old clients
// never receive extra packets unless they request the optional roster.
func applyNickname(peers map[string]nativePeer,key string,b []byte,now time.Time)bool{
 id,name,ok:=parseNickname(b,"LLP1NAMU");if !ok{return false}
 p,ok:=peers[key];if !ok||p.id!=id||now.Sub(p.seen)>nativeTTL||(!p.nicknameSeen.IsZero()&&now.Sub(p.nicknameSeen)<500*time.Millisecond){return false}
 p.nickname=name;p.nicknameSeen=now;peers[key]=p;return true
}
func nativeNewer(a,b uint32)bool{return int32(a-b)>0}
// Within a world batch, each chunk may be received out of order exactly once.
// A stale batch never gets to mutate entity ownership or resurrect a tombstone.
func acceptWorldChunk(p *nativePeer,seq uint32,chunk,chunks uint16)bool{
 if chunks==0||chunks>worldMaxChunks||chunk>=chunks{return false}
 if !p.worldSeqSeen||nativeNewer(seq,p.worldSeq){
  p.worldSeq,p.worldSeqSeen=seq,true
  p.worldChunkCount,p.worldChunkMask=chunks,0
 }else if seq!=p.worldSeq||chunks!=p.worldChunkCount{return false}
 bit:=uint64(1)<<chunk
 if p.worldChunkMask&bit!=0{return false}
 p.worldChunkMask|=bit
 return true
}
// Optional host story telemetry. The game peer on the relay's bound IPv4
// address is the only candidate host; joining clients cannot claim authority.
// This transports an observed mission-active flag, not a save or script state.
const storyPacketSize=24
type storyHost struct {
 id uint64
 epoch uint32
 active bool
 seen time.Time
 endpoint string
}

func (h *storyHost) advanceEpoch() {
 h.epoch++
 if h.epoch == 0 { h.epoch = 1 }
}

func expireStoryHost(h *storyHost, peers map[string]nativePeer, now time.Time) {
 if h.id == 0 { return }
 peer, present := peers[h.endpoint]
 if present && peer.id == h.id && now.Sub(h.seen) <= nativeTTL { return }
 h.advanceEpoch()
 *h = storyHost{epoch:h.epoch}
}
func parseStoryUp(b []byte)(uint64,bool,bool){
 if len(b)!=storyPacketSize||string(b[:8])!="LLS1UP00"||b[16]>1{return 0,false,false}
 for _,v:=range b[17:]{if v!=0{return 0,false,false}}
 id:=binary.BigEndian.Uint64(b[8:16]);return id,b[16]==1,id!=0
}
// LLS1UP01 carries a sequence while UP00 remains a legacy fallback.
func parseStorySequencedUp(b []byte)(uint64,bool,uint32,bool){
 if len(b)!=storyPacketSize||string(b[:8])!="LLS1UP01"||b[16]>1||b[21]!=0||b[22]!=0||b[23]!=0{return 0,false,0,false}
 id:=binary.BigEndian.Uint64(b[8:16]);return id,b[16]==1,binary.BigEndian.Uint32(b[17:21]),id!=0
}
// Optional receipt for a sequenced story poll. The random incarnation is
// local to this relay lifetime, never an authority grant or account identity.
// Old clients ignore this distinct datagram; all LLS1/LLA1 fields are unchanged.
const relayIncarnationSize=32
func relayIncarnationPacket(id uint64,sequence uint32,incarnation uint64)[]byte{
 b:=make([]byte,relayIncarnationSize);copy(b,"LLR1DN00")
 binary.BigEndian.PutUint64(b[8:16],id);binary.BigEndian.PutUint32(b[16:20],sequence)
 binary.BigEndian.PutUint64(b[20:28],incarnation);return b
}
func storyStatePacket(h storyHost)[]byte{
 b:=make([]byte,storyPacketSize);copy(b,"LLS1DN00");binary.BigEndian.PutUint64(b[8:16],h.id)
 binary.BigEndian.PutUint32(b[16:20],h.epoch)
 if h.active{b[20]=1};return b
}
func updateStoryHost(h *storyHost,local net.IP,p nativePeer,id uint64,active bool,now time.Time)bool{
 if id==0||p.id!=id||p.address==nil||!p.address.IP.Equal(local)||now.Sub(p.seen)>nativeTTL{return false}
 if h.id!=0&&h.id!=id&&now.Sub(h.seen)<=nativeTTL{return false}
 if h.id==id&&!h.seen.IsZero()&&now.Sub(h.seen)<250*time.Millisecond{return false}
 if h.id!=id||h.active!=active{h.advanceEpoch()}
 h.id,h.active,h.seen,h.endpoint=id,active,now,p.address.String();return true
}
// Keep the sequence watermark on the registered peer, not the ephemeral
// story state. A stale packet cannot revive an expired host heartbeat.
func applyStorySample(h *storyHost,local net.IP,p *nativePeer,id uint64,active bool,sequence uint32,sequenced bool,now time.Time)bool{
 if id==0||p.id!=id||p.address==nil||!p.address.IP.Equal(local)||!peerLeaseLive(*p,now)||p.held&&(!sequenced||h.id!=p.id||h.endpoint!=p.address.String()){return false}
 if !sequenced{if p.storySeqSeen{return false};return updateStoryHost(h,local,*p,id,active,now)}
 if h.id!=0&&h.id!=id&&now.Sub(h.seen)<=nativeTTL{return false}
 // A verified registered host edge is not rounded down to heartbeat spacing.
 spacing:=250*time.Millisecond
 if h.id==id&&h.endpoint==p.address.String()&&h.active!=active{spacing=25*time.Millisecond}
 if p.storySeqSeen&&(!nativeNewer(sequence,p.storySeq)||now.Sub(p.storySeqReceived)<spacing){return false}
 // The first sequenced packet may supersede a legacy fallback which raced it.
 if h.id!=id||h.active!=active{h.advanceEpoch()}
 h.id,h.active,h.seen,h.endpoint=id,active,now,p.address.String()
 p.storySeq,p.storySeqSeen,p.storySeqReceived=sequence,true,now
 return true
}
// LLS3 is an optional read-only observation of one audited base-game mission script (append-only candidate catalog).
// It carries numeric candidate IDs only, never raw script data or a game pointer.
const missionCandidateSize=32
const maxMissionCandidate=85
type missionCandidateSample struct {id uint64;epoch,seq uint32;candidate byte}
type hostMissionCandidate struct {id uint64;epoch,revision,sequence uint32;sequenceSeen bool;candidate byte;seen time.Time}
func parseMissionCandidate(b []byte)(missionCandidateSample,bool){
 var m missionCandidateSample
 if len(b)!=missionCandidateSize||string(b[:8])!="LLS3UP00"||b[24]>maxMissionCandidate{return m,false}
 for _,v:=range b[25:]{if v!=0{return m,false}}
 m.id=binary.BigEndian.Uint64(b[8:16]);m.epoch=binary.BigEndian.Uint32(b[16:20]);m.seq=binary.BigEndian.Uint32(b[20:24]);m.candidate=b[24]
 return m,m.id!=0&&m.epoch!=0
}
func (m *hostMissionCandidate) advanceRevision(){m.revision++;if m.revision==0{m.revision=1}}
func syncMissionCandidate(m *hostMissionCandidate,host storyHost,now time.Time){
 if !host.active||host.id==0{*m=hostMissionCandidate{};return}
 if m.id!=host.id||m.epoch!=host.epoch{*m=hostMissionCandidate{id:host.id,epoch:host.epoch};return}
 if m.candidate!=0&&now.Sub(m.seen)>nativeTTL{m.candidate=0;m.advanceRevision()}
}
func applyMissionCandidate(m *hostMissionCandidate,host storyHost,p nativePeer,s missionCandidateSample,now time.Time)bool{
 syncMissionCandidate(m,host,now)
 if !host.active||host.id==0||host.id!=p.id||s.id!=p.id||s.epoch!=host.epoch||p.address==nil||p.address.String()!=host.endpoint||now.Sub(host.seen)>nativeTTL||!peerLeaseLive(p,now)||s.candidate>maxMissionCandidate{return false}
 if m.sequenceSeen&&(!nativeNewer(s.seq,m.sequence)||now.Sub(m.seen)<250*time.Millisecond){return false}
 if !m.sequenceSeen||m.candidate!=s.candidate{m.advanceRevision()}
 m.sequence,m.sequenceSeen,m.candidate,m.seen=s.seq,true,s.candidate,now
 return true
}
func missionCandidatePacket(m hostMissionCandidate)[]byte{
 b:=make([]byte,missionCandidateSize);copy(b,"LLS3DN00");binary.BigEndian.PutUint64(b[8:16],m.id);binary.BigEndian.PutUint32(b[16:20],m.epoch);binary.BigEndian.PutUint32(b[20:24],m.revision);b[24]=m.candidate;return b
}
// LLS5 optionally reports the host's read-only completion presentation cue,
// including after the mission-active flag falls. It is not a mission result.
const missionCueSize=32
const cueUnknown byte=0
const cueIdle byte=1
const cuePlaying byte=2
type missionCueSample struct {id uint64;epoch,seq uint32;status byte}
type hostMissionCue struct {id uint64;epoch,revision,sequence uint32;sequenceSeen bool;status byte;seen time.Time}
func parseMissionCue(b []byte)(missionCueSample,bool){
 var m missionCueSample
 if len(b)!=missionCueSize||string(b[:8])!="LLS5UP00"||b[24]>cuePlaying{return m,false}
 for _,v:=range b[25:]{if v!=0{return m,false}}
 m.id=binary.BigEndian.Uint64(b[8:16]);m.epoch=binary.BigEndian.Uint32(b[16:20]);m.seq=binary.BigEndian.Uint32(b[20:24]);m.status=b[24]
 return m,m.id!=0&&m.epoch!=0
}
func (m *hostMissionCue) advanceRevision(){m.revision++;if m.revision==0{m.revision=1}}
func syncMissionCue(m *hostMissionCue,host storyHost,now time.Time){
 if host.id==0{*m=hostMissionCue{};return}
 if m.id!=host.id||m.epoch!=host.epoch{*m=hostMissionCue{id:host.id,epoch:host.epoch};return}
 if m.status!=cueUnknown&&now.Sub(m.seen)>nativeTTL{m.status=cueUnknown;m.advanceRevision()}
}
func applyMissionCue(m *hostMissionCue,host storyHost,p nativePeer,s missionCueSample,now time.Time)bool{
 syncMissionCue(m,host,now)
 if host.id==0||host.id!=p.id||s.id!=p.id||s.epoch!=host.epoch||p.address==nil||p.address.String()!=host.endpoint||now.Sub(host.seen)>nativeTTL||now.Sub(p.seen)>nativeTTL||s.status>cuePlaying{return false}
 if m.sequenceSeen&&(!nativeNewer(s.seq,m.sequence)||now.Sub(m.seen)<250*time.Millisecond){return false}
 if !m.sequenceSeen||m.status!=s.status{m.advanceRevision()}
 m.sequence,m.sequenceSeen,m.status,m.seen=s.seq,true,s.status,now
 return true
}
func missionCuePacket(m hostMissionCue)[]byte{
 b:=make([]byte,missionCueSize);copy(b,"LLS5DN00");binary.BigEndian.PutUint64(b[8:16],m.id);binary.BigEndian.PutUint32(b[16:20],m.epoch);binary.BigEndian.PutUint32(b[20:24],m.revision);b[24]=m.status;return b
}
// Free-roam environment snapshots use the same host epoch as the story state.
// Only the registered host may publish, with a retained sequence watermark.
const environmentSize=32
const environmentTTL=1500*time.Millisecond
const environmentPollVerified="LLS4QY01"
const environmentDownVerified="LLS4DN01"
type environmentState struct {id uint64;epoch,seq uint32;present bool;hour,minute,weather byte;seen time.Time;sequenceSeen bool}
func parseEnvironment(b []byte,magic string)(environmentState,bool){
 var v environmentState
 if len(b)!=environmentSize||string(b[:8])!=magic||b[24]>1{return v,false}
 for _,x:=range b[28:]{if x!=0{return v,false}}
 v.id=binary.BigEndian.Uint64(b[8:16]);v.epoch=binary.BigEndian.Uint32(b[16:20]);v.seq=binary.BigEndian.Uint32(b[20:24])
 v.present=b[24]==1;v.hour,v.minute,v.weather=b[25],b[26],b[27]
 if v.present&&(v.id==0||v.epoch==0||v.hour>23||v.minute>59||v.weather>9){return v,false}
 if !v.present&&(v.hour!=0||v.minute!=0||v.weather!=0){return v,false}
 return v,magic!="LLS4UP00"||(v.id!=0&&v.epoch!=0)
}
func environmentPacket(v environmentState,magic string)[]byte{
 b:=make([]byte,environmentSize);copy(b,magic);binary.BigEndian.PutUint64(b[8:16],v.id)
 binary.BigEndian.PutUint32(b[16:20],v.epoch);binary.BigEndian.PutUint32(b[20:24],v.seq)
 if v.present{b[24],b[25],b[26],b[27]=1,v.hour,v.minute,v.weather}
 return b
}
func syncEnvironment(v *environmentState,h storyHost,now time.Time){
 if h.id==0||h.active||v.id!=h.id||v.epoch!=h.epoch{*v=environmentState{id:h.id,epoch:h.epoch};return}
 if !v.seen.IsZero()&&(now.Before(v.seen)||now.Sub(v.seen)>=environmentTTL){v.present=false;v.hour,v.minute,v.weather=0,0,0}
}
// A verified read-only request carries a nonzero 16-bit nonce in seq.
// Respond only to the registered requester; age is source age at relay send,
// never fabricated from the guest receipt time.
func verifiedEnvironmentPacket(v environmentState,nonce uint16,now time.Time)[]byte{
 if v.present&&(v.seen.IsZero()||now.Before(v.seen)||now.Sub(v.seen)>=environmentTTL){v.present=false;v.hour,v.minute,v.weather=0,0,0}
 b:=environmentPacket(v,environmentDownVerified)
 if v.present{binary.BigEndian.PutUint16(b[28:30],uint16(now.Sub(v.seen)/time.Millisecond))}
 binary.BigEndian.PutUint16(b[30:32],nonce)
 return b
}
func applyEnvironment(v *environmentState,h storyHost,p nativePeer,s environmentState,now time.Time)bool{
 syncEnvironment(v,h,now)
 if h.active||h.id==0||h.id!=p.id||s.id!=p.id||s.epoch!=h.epoch||p.address==nil||p.address.String()!=h.endpoint||now.Sub(h.seen)>nativeTTL||now.Sub(p.seen)>nativeTTL{return false}
 if v.sequenceSeen&&(!nativeNewer(s.seq,v.seq)||((s.present||!v.present)&&now.Sub(v.seen)<250*time.Millisecond)){return false}
 if s.present&&(s.hour>23||s.minute>59||s.weather>9)||!s.present&&(s.hour!=0||s.minute!=0||s.weather!=0){return false}
 s.seen=now;s.sequenceSeen=true;*v=s;return true
}
// Host waypoint snapshots (coordinates only, never remote game handles).
const waypointSize=36
type hostWaypoint struct {id uint64;seq uint32;present bool;x,y,z float32;seen time.Time;epoch uint32;verified bool}
const waypointVerifiedUpSize=40
const waypointVerifiedDownSize=52
func parseWaypoint(b []byte,magic string)(hostWaypoint,bool){
 var w hostWaypoint
 if len(b)!=waypointSize||string(b[:8])!=magic||b[20]>1||b[21]!=0||b[22]!=0||b[23]!=0{return w,false}
 w.id=binary.BigEndian.Uint64(b[8:16]);w.seq=binary.BigEndian.Uint32(b[16:20]);w.present=b[20]==1
 w.x=math.Float32frombits(binary.BigEndian.Uint32(b[24:28]));w.y=math.Float32frombits(binary.BigEndian.Uint32(b[28:32]));w.z=math.Float32frombits(binary.BigEndian.Uint32(b[32:36]))
 if (magic=="LLS2UP00"&&w.id==0)||(w.present&&w.id==0){return w,false}
 for _,f:=range []float32{w.x,w.y,w.z}{if math.IsNaN(float64(f))||math.IsInf(float64(f),0)||math.Abs(float64(f))>10000||!w.present&&f!=0{return w,false}}
 return w,true
}
func waypointPacket(w hostWaypoint,magic string)[]byte{
 b:=make([]byte,waypointSize);copy(b,magic);binary.BigEndian.PutUint64(b[8:16],w.id);binary.BigEndian.PutUint32(b[16:20],w.seq)
 if w.present{b[20]=1}
 for i,v:=range []float32{w.x,w.y,w.z}{binary.BigEndian.PutUint32(b[24+4*i:28+4*i],math.Float32bits(v))}
 return b
}
// Expiring the marker does not expire the last accepted host sequence.
// Keep the cleared marker as a watermark while this same identity holds
// authority (including a temporary absence). A new host gets a fresh state.
func syncHostWaypoint(w *hostWaypoint,host storyHost,now time.Time){
 if host.id!=0&&w.id!=host.id{*w=hostWaypoint{};return}
 if host.id==0||(w.verified&&w.epoch!=host.epoch)||(!w.seen.IsZero()&&now.Sub(w.seen)>nativeTTL){w.present=false;w.x,w.y,w.z=0,0,0}
}
func applyHostWaypoint(w *hostWaypoint,in hostWaypoint,host storyHost,p nativePeer,now time.Time)bool{
 if host.id==0||host.id!=p.id||in.id!=p.id||now.Sub(host.seen)>nativeTTL||now.Sub(p.seen)>nativeTTL{return false}
 if w.id==in.id&&(w.verified||!w.seen.IsZero()&&(!nativeNewer(in.seq,w.seq)||now.Sub(w.seen)<250*time.Millisecond)){return false}
 in.seen=now;*w=in;return true
}
// Verified waypoints use the current authority epoch; a legacy packet cannot
// replace a verified host sample or keep it alive after a transition.
func parseVerifiedWaypoint(b []byte)(hostWaypoint,bool){
 if len(b)!=waypointVerifiedUpSize{return hostWaypoint{},false}
 w,ok:=parseWaypoint(b[:waypointSize],"LLS2UP01");w.epoch=binary.BigEndian.Uint32(b[36:]);w.verified=true
 return w,ok&&w.id!=0&&w.seq!=0&&w.epoch!=0
}
func applyVerifiedWaypoint(w *hostWaypoint,in hostWaypoint,h storyHost,p nativePeer,now time.Time)bool{
 syncHostWaypoint(w,h,now)
 if !in.verified||in.seq==0||h.id==0||h.id!=p.id||in.id!=p.id||in.epoch!=h.epoch||p.address==nil||p.address.String()!=h.endpoint||h.seen.IsZero()||p.seen.IsZero()||now.Before(h.seen)||now.Before(p.seen)||now.Sub(h.seen)>nativeTTL||now.Sub(p.seen)>nativeTTL{return false}
 if w.verified&&w.id==in.id&&w.epoch==in.epoch&&!w.seen.IsZero(){
  if !nativeNewer(in.seq,w.seq){return false}
  if now.Sub(w.seen)<250*time.Millisecond{
   // A validated newer change still consumes its sequence. Clear obsolete
   // coordinates rather than permit an older arrival to revive them.
   w.seq=in.seq
   if w.present!=in.present||w.x!=in.x||w.y!=in.y||w.z!=in.z{w.present=false;w.x,w.y,w.z=0,0,0}
   return false
  }
 }
 in.seen=now;*w=in;return true
}
func verifiedWaypointPacket(w hostWaypoint,h storyHost,requester uint64,request uint32,now time.Time)[]byte{
 age:=uint16(0)
 if !w.verified||w.id!=h.id||w.epoch!=h.epoch{w=hostWaypoint{id:h.id}}
 if w.present{
  elapsed:=now.Sub(w.seen)
  if w.seen.IsZero()||elapsed<0||elapsed>=nativeTTL{w.present=false;w.x,w.y,w.z=0,0,0}else{
   age=uint16((elapsed+time.Millisecond-1)/time.Millisecond)
   if age>=uint16(nativeTTL/time.Millisecond){w.present=false;w.x,w.y,w.z=0,0,0;age=0}
  }
 }
 b:=make([]byte,waypointVerifiedDownSize);copy(b,waypointPacket(w,"LLS2DN01"));binary.BigEndian.PutUint16(b[22:24],age);binary.BigEndian.PutUint32(b[36:40],h.epoch);binary.BigEndian.PutUint32(b[40:44],request);binary.BigEndian.PutUint64(b[44:52],requester);return b
}
func nativeServe(c *net.UDPConn)error{return nativeServeCount(c,nil)}
func nativeServeCount(c *net.UDPConn,count *atomic.Int32)error{
 // Reset per serving lifetime, including a restart on the same IP/port.
 // A zero incarnation is invalid; do not fall back to the wall clock.
 var bootBytes [8]byte;var incarnation uint64
 for incarnation==0{if _,err:=rand.Read(bootBytes[:]);err!=nil{return err};incarnation=binary.BigEndian.Uint64(bootBytes[:])}
 movingTrafficEnabled:=os.Getenv("LLMP_SYNC_MOVING_TRAFFIC")!="0" // the host decides by sending it
 peers:=map[string]nativePeer{}
 world:=map[uint64]WorldEntity{}
 var worldSnapshotSequence uint32
 var hostStory storyHost
 var hostWorld hostWorldAuthority
 var hostCars hostCarClaims
 var snapshotClock worldSnapshotClock
 flushWorld:=func(now time.Time){
  if snapshotClock.take(now){sendWorldSnapshots(c,peers,world,&worldSnapshotSequence);hostWorld.sendRegions(c,peers,hostStory,incarnation,now);sendHostWorldBindings(c,peers,hostWorld.bindSnapshots(peers,world,hostStory,worldSnapshotSequence,incarnation,now))}
 }
 var missionCandidate hostMissionCandidate
 var missionCue hostMissionCue
 var hits missionHitState
 var camera sceneCamera
 var checkpoints hostMissionCheckpoints
 var actors hostMissionActors
 var result hostMissionResult
 var route hostMissionRoute
 var coordinates hostMissionCoordinates
 var environment environmentState
 var wanted wantedObservation
 var waypoint hostWaypoint
 var modules onlineModules
 var permissions hostPermissions
 var admin sessionAdmin
 chat:=NewChatRelay(ChatConfig{DisableSelfRegistration:true,AllowKnownCapability:true,PlayerTTL:nativeTTL})
 chat.SetTransport(c)
 defer chat.Close()
 var buf [1200]byte
 for {
  deadline:=snapshotClock.deadline(time.Now())
  chatDeadline:=time.Now().Add(100*time.Millisecond)
  if deadline.IsZero()||deadline.After(chatDeadline){deadline=chatDeadline}
  _=c.SetReadDeadline(deadline)
  n,a,e:=c.ReadFromUDP(buf[:])
  now:=time.Now()
  expiredPeer:=false
  for k,p:=range peers{if !peerLeaseLive(p,now){delete(peers,k);chat.UnregisterPlayer(p.id);removeWorldOwner(world,p.id,now);expiredPeer=true}}
  if expiredPeer{clearOrphanPassengerClaims(peers);snapshotClock.request()}
  chat.Tick()
  if expireWorldEntities(world,peers,now){snapshotClock.request()}
  priorStoryHost:=hostStory.id
  expireStoryHost(&hostStory,peers,now)
  if hostWorld.sync(world,hostStory,now){snapshotClock.request()}
  hostCars.sync(peers,hostStory,now)
  hostCars.syncReturn(peers,hostStory,now)
  hostCars.pumpReturn(c,peers,hostStory,&hostWorld,incarnation,now)
  clearReservedPassengerClaims(peers,world,hostStory,now)
  if priorStoryHost!=hostStory.id{restrictParkedVehicles(world,hostStory,now);snapshotClock.request()}
  modules.sync(hostStory,peers,now)
  permissions.sync(hostStory,peers,!modules.start.IsZero(),now)
  admin.sync(hostStory,now)
  syncMissionCandidate(&missionCandidate,hostStory,now)
  syncMissionCue(&missionCue,hostStory,now)
  syncVerifiedMissionRoute(&route,hostStory,missionCandidate,now)
  syncMissionCoordinates(&coordinates,hostStory,missionCandidate,now)
  syncMissionCheckpoints(&checkpoints,hostStory,missionCandidate,now)
  observeMissionResultCandidate(&result,hostStory,missionCandidate,now)
  syncMissionActorCandidate(&actors,hostStory,missionCandidate,now)
  pruneMissionHits(&hits,hostStory,actors,world,peers,now)
  syncSceneCameraCandidate(&camera,hostStory,missionCandidate,now)
  if missionAttemptTerminal(result,hostStory){
   // Remove only LibertyLink-owned mission snapshot/interaction data, not game state.
   actors=hostMissionActors{};hits=missionHitState{};route=hostMissionRoute{};coordinates=hostMissionCoordinates{};camera=sceneCamera{};checkpoints=hostMissionCheckpoints{}
  }
  syncEnvironment(&environment,hostStory,now)
  syncWanted(&wanted,hostStory,now)
  syncHostWaypoint(&waypoint,hostStory,now)
  if count!=nil{count.Store(int32(len(peers)))}
  if e!=nil{if ne,ok:=e.(net.Error);ok&&ne.Timeout(){flushWorld(now);continue};return e}
  // Flush any pending generation before another datagram is processed
  // (including optional control traffic). Valid world/pose updates below
  // may then schedule the following generation.
  flushWorld(now)
  if !localIP(a.IP.String()){continue}
  if n==nativeLeaseSize&&string(buf[:8])==nativeLeaseUp{
   key:=a.String();p,ok:=peers[key];if !ok{continue};wasHeld:=p.held
   if !acceptNativeLease(&p,buf[:n],incarnation,now){continue}
   peers[key]=p
   if !wasHeld{
    // Do not turn old body/seat evidence into a current observation. Retain
    // its namespace slot and permit a real new body update after resume.
    if body,ok:=world[p.id];ok&&body.Kind==worldPlayer&&body.Owner==p.id&&body.Op!=worldDespawn{stripDriverSeatMap(&body);body.bodyDormant=true;body.Seen=time.Time{};world[p.id]=body}
    clearOrphanPassengerClaims(peers);clearReservedPassengerClaims(peers,world,hostStory,now);snapshotClock.request();flushWorld(now)
   }
   chat.TouchPlayer(p.id)
   reply:=append([]byte(nativeLeaseDown),buf[8:n]...);_,_=c.WriteToUDP(reply,a)
   continue
  }
  // Held membership may report the current native story flag/candidate only.
  // Delayed gameplay/body/control uploads on that endpoint are not observations.
  if p,ok:=peers[a.String()];ok&&p.held{
   magic:="";if n>=8{magic=string(buf[:8])}
   if magic!="LLS1UP01"&&magic!="LLS3UP00"&&magic!=nativeUp&&magic!=identifiedUp{continue}
  }
  if n>=4&&string(buf[:4])=="LLC1"{
   if n>ChatHeaderSize+ChatMaxMessageBytes{continue}
   hdr,valid:=llc1Parse(buf[:n]);p,registered:=peers[a.String()]
   if valid&&registered&&p.id==hdr.id&&now.Sub(p.seen)<=nativeTTL{chat.HandlePacket(buf[:n],a)}
   continue
  }
  if n==kickSize&&string(buf[:8])=="LLK1UP00"{
   request,valid:=parseKick(buf[:n],"LLK1UP00");if !valid{continue}
   key,target,ok:=admin.authorize(hostStory,peers,a.String(),request,now);if !ok{continue}
   delete(peers,key);chat.UnregisterPlayer(target.id);removeWorldOwner(world,target.id,now)
   delete(hits.guests,target.id);clearOrphanPassengerClaims(peers);clearReservedPassengerClaims(peers,world,hostStory,now)
   modules.sync(hostStory,peers,now);permissions.sync(hostStory,peers,!modules.start.IsZero(),now)
   if count!=nil{count.Store(int32(len(peers)))}
   notice:=request;notice.kind=kickNotice;_,_=c.WriteToUDP(encodeKick("LLK1DN00",notice),target.address)
   receipt:=request;receipt.kind=kickReceipt;_,_=c.WriteToUDP(encodeKick("LLK1DN00",receipt),a)
   snapshotClock.request();flushWorld(now);continue
  }
  if n==aclSize && string(buf[:8])=="LLA1UP00"{
   revision:=permissions.revision
   request,valid:=parseACL(buf[:n]); if !valid||!permissions.apply(hostStory,peers,a.String(),request,!modules.start.IsZero(),now){continue}
   _,_=c.WriteToUDP(permissions.packet(request.id,peers,now,request.version),a)
   // A changed grant/revocation is pushed to negotiated, currently registered
   // endpoints. Polls still refresh lost UDP messages, and no new endpoint or
   // untrusted player can acquire host authority through this notification.
   if revision!=permissions.revision{
    for key,client:=range permissions.clients{
     p,ok:=peers[key]
     if key==a.String()||!ok||p.id!=client.id||p.address==nil||p.address.String()!=key||now.Sub(p.seen)>nativeTTL{continue}
     _,_=c.WriteToUDP(permissions.packet(p.id,peers,now,client.version),p.address)
    }
   }
   continue
  }
  if n==humanTaxiSize && string(buf[:8])=="LLJ2UP00"{
   proof,valid:=parseHumanTaxiProof(buf[:n]);if valid{modules.applyHumanTaxiProof(hostStory,peers,world,a.String(),proof,now)};continue
  }
  if n==cargoProofSize && string(buf[:8])=="LLJ1UP00"{
   proof,valid:=parseCargoProof(buf[:n]);if valid{modules.applyCargoProof(hostStory,peers,a.String(),proof,now)}else if proof,valid:=parseTaxiProof(buf[:n]);valid{modules.applyTaxiProof(hostStory,peers,a.String(),proof,now)};continue
  }
  if n==modPacket && string(buf[:8])=="LLM1UP00"{
   request,valid:=parseModRequest(buf[:n]); if !valid||!modules.apply(hostStory,peers,a.String(),request,now){continue}
   _,_=c.WriteToUDP(modules.packet(a.String(),now,waypoint),a);continue
  }
  if n==nicknamePacketSize&&string(buf[:8])=="LLP1NAMU"{
   if !applyNickname(peers,a.String(),buf[:n],now){continue}
   for _,q:=range peers{
    if now.Sub(q.seen)<=nativeTTL&&!q.nicknameSeen.IsZero()&&now.Sub(q.nicknameSeen)<=4*time.Second{
     _,_=c.WriteToUDP(nicknamePacket(q.id,q.nickname,"LLP1NAMD"),a)
    }
   }
   continue
  }
  if n==storyPacketSize&&(string(buf[:8])=="LLS1UP00"||string(buf[:8])=="LLS1UP01"){
   sequenced:=string(buf[:8])=="LLS1UP01"
   var id uint64;var active,valid bool;var sequence uint32
   if sequenced{id,active,sequence,valid=parseStorySequencedUp(buf[:n])}else{id,active,valid=parseStoryUp(buf[:n])}
   key:=a.String();p,registered:=peers[key]
   if !valid||!registered||p.id!=id||!peerLeaseLive(p,now){continue}
   // Echo the exact request from every registered sequenced peer, including
   // guest polls. The receipt is not a substitute for the story authority check.
   if sequenced{_,_=c.WriteToUDP(relayIncarnationPacket(id,sequence,incarnation),a)}
   priorHost,priorActive:=hostStory.id,hostStory.active
   if applyStorySample(&hostStory,c.LocalAddr().(*net.UDPAddr).IP,&p,id,active,sequence,sequenced,now){peers[key]=p}
   if hostWorld.sync(world,hostStory,now){snapshotClock.request()}
   modules.sync(hostStory,peers,now)
   permissions.sync(hostStory,peers,!modules.start.IsZero(),now)
   if priorHost!=hostStory.id&&hostStory.id!=0{restrictAmbientToHost(world,hostStory.id,now)}
   if priorHost!=hostStory.id||priorActive!=hostStory.active{clearReservedPassengerClaims(peers,world,hostStory,now);restrictParkedVehicles(world,hostStory,now);snapshotClock.request();flushWorld(now)}
   _,_=c.WriteToUDP(storyStatePacket(hostStory),a)
   continue
  }
  if n==missionCandidateSize&&string(buf[:8])=="LLS3UP00"{
   sample,valid:=parseMissionCandidate(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||!peerLeaseLive(p,now){continue}
   priorRevision:=missionCandidate.revision
   if applyMissionCandidate(&missionCandidate,hostStory,p,sample,now){
    observeMissionResultCandidate(&result,hostStory,missionCandidate,now)
    if missionCandidate.revision!=priorRevision{
    fmt.Printf("Host mission candidate observed: %d (epoch %d)\n",missionCandidate.candidate,missionCandidate.epoch)
    syncMissionActorCandidate(&actors,hostStory,missionCandidate,now)
    syncSceneCameraCandidate(&camera,hostStory,missionCandidate,now)
    syncVerifiedMissionRoute(&route,hostStory,missionCandidate,now)
    syncMissionCoordinates(&coordinates,hostStory,missionCandidate,now)
  syncMissionCheckpoints(&checkpoints,hostStory,missionCandidate,now)
    pruneMissionHits(&hits,hostStory,actors,world,peers,now)
    }
   }
   _,_=c.WriteToUDP(missionCandidatePacket(missionCandidate),a)
   continue
  }
  if (n==sceneCameraSize&&string(buf[:8])=="LLSCUP01")||(n==verifiedSceneCameraSize&&(string(buf[:8])=="LLSCUP02"||string(buf[:8])=="LLSCUP03")){
   if missionAttemptTerminal(result,hostStory){continue}
   magic:=string(buf[:8]);sample,valid:=parseSceneCamera(buf[:n],magic);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Sub(p.seen)>nativeTTL||!hostStory.active||sample.epoch!=hostStory.epoch{continue}
   _=applySceneCamera(&camera,hostStory,missionCandidate,p,sample,now)
   if magic=="LLSCUP03"{
    // An expired/withdrawn observation retains its host sequence so a
    // guest can retire it immediately without fabricating a new age.
    if camera.id==hostStory.id&&camera.epoch==hostStory.epoch&&camera.seq!=0{_,_=c.WriteToUDP(agedSceneCameraPacket(camera,sample.id,sample.seq,now),a)}
   }else if currentSceneCamera(camera,now)&&verifiedSceneCameraMatches(camera,hostStory,missionCandidate,now){reply:="LLSCDN01";if magic=="LLSCUP02"{reply="LLSCDN02"};_,_=c.WriteToUDP(sceneCameraPacket(camera,reply),a)}
   continue
  }
  if (n==missionHitSize&&(string(buf[:8])=="LLS9HIT0"||string(buf[:8])=="LLS9POLL"||string(buf[:8])=="LLS9ACK0"))||(n==verifiedMissionHitSize&&(string(buf[:8])=="LLS9HIT1"||string(buf[:8])=="LLS9POL1"||string(buf[:8])=="LLS9ACK1")){
   if missionAttemptTerminal(result,hostStory){continue}
   magic:=string(buf[:8]);event,valid:=parseMissionHit(buf[:n],magic);p,registered:=peers[a.String()]
   if !valid||!registered||now.Sub(p.seen)>nativeTTL{continue}
   switch magic{
   case "LLS9HIT0","LLS9HIT1":
    if p.id!=event.sender{continue}
    _=applyMissionHit(&hits,hostStory,actors,world,p,event,now)
    reply:="LLS9RCPT";if magic=="LLS9HIT1"{reply="LLS9RCP1"};_,_=c.WriteToUDP(missionHitPacket(reply,event),a)
   case "LLS9POLL","LLS9POL1":
    if p.id!=event.host||!hitHostAuthorized(hostStory,p,event,now){continue}
    verified:=magic=="LLS9POL1"
    if pending,ok:=nextMissionHitVersion(&hits,hostStory,actors,world,peers,now,verified);ok{reply:="LLS9EVT0";if verified{reply="LLS9EVT1";pending.pollNonce=event.pollNonce};_,_=c.WriteToUDP(missionHitPacket(reply,pending),a)}
   case "LLS9ACK0","LLS9ACK1":
    if p.id!=event.host||!hitHostAuthorized(hostStory,p,event,now){continue}
    acknowledgeMissionHit(&hits,event)
   }
   continue
  }
  if n>=missionActorHeader&&(string(buf[:8])=="LLS8UP00"||string(buf[:8])=="LLS8UP01"||string(buf[:8])=="LLS8UP02"){
   if missionAttemptTerminal(result,hostStory){continue}
   sample,valid:=parseMissionActors(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Sub(p.seen)>nativeTTL{continue}
   _=applyMissionActors(&actors,hostStory,missionCandidate,p,sample,now)
   if sample.ageReply{_,_=c.WriteToUDP(agedMissionActorsPacket(actors,sample.id,sample.seq,now),a)}else if sample.verified{_,_=c.WriteToUDP(verifiedMissionActorsPacket(actors),a)}else{_,_=c.WriteToUDP(missionActorsPacket(actors),a)}
   continue
  }
  if (n==missionResultSize&&string(buf[:8])=="LLS7UP00")||(n==verifiedMissionResultSize&&string(buf[:8])=="LLS7UP02"){
   sample,valid:=parseMissionResult(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Sub(p.seen)>nativeTTL{continue}
   _=applyMissionResult(&result,hostStory,p,sample,now)
   if sample.verified{_,_=c.WriteToUDP(verifiedMissionResultPacketForStory(result,hostStory,now),a)}else{_,_=c.WriteToUDP(missionResultPacketForStory(result,hostStory,now),a)}
   continue
  }
  if (n==missionRouteSize&&string(buf[:8])=="LLS6UP00")||(n==missionRouteVerifiedSize&&(string(buf[:8])=="LLS6UP01"||string(buf[:8])=="LLS6UP02")){
   if missionAttemptTerminal(result,hostStory){continue}
   sample,valid:=parseMissionRoute(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Sub(p.seen)>nativeTTL{continue}
   _=applyVerifiedMissionRoute(&route,hostStory,missionCandidate,p,sample,now)
   response:=missionRoutePacket(route);if sample.ageReply{response=agedMissionRoutePacket(route,sample.id,sample.seq,now)}else if sample.verified{response=verifiedMissionRoutePacket(route)}
   _,_=c.WriteToUDP(response,a)
   continue
  }
  if n>=missionCheckpointHeader&&(string(buf[:8])=="LLSKUP00"||string(buf[:8])=="LLSKUP01"){
   if missionAttemptTerminal(result,hostStory){continue}
   sample,valid:=parseMissionCheckpoints(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Before(p.seen)||now.Sub(p.seen)>nativeTTL{continue}
   _=applyMissionCheckpoints(&checkpoints,hostStory,missionCandidate,p,sample,now)
   if sample.ageReply{_,_=c.WriteToUDP(agedMissionCheckpointsPacket(checkpoints,sample.id,sample.seq,now),a)}else{_,_=c.WriteToUDP(missionCheckpointsPacket(checkpoints),a)}
   continue
  }
  if n>=missionCoordinateHeader&&(string(buf[:8])=="LLSBUP00"||string(buf[:8])=="LLSBUP01"){
   if missionAttemptTerminal(result,hostStory){continue}
   sample,valid:=parseMissionCoordinates(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Sub(p.seen)>nativeTTL{continue}
   _=applyMissionCoordinates(&coordinates,hostStory,missionCandidate,p,sample,now)
   if sample.ageReply{_,_=c.WriteToUDP(agedMissionCoordinatesPacket(coordinates,sample.id,sample.seq,now),a)}else{_,_=c.WriteToUDP(missionCoordinatesPacket(coordinates),a)}
   continue
  }
  if n==missionCueSize&&string(buf[:8])=="LLS5UP00"{
   sample,valid:=parseMissionCue(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Sub(p.seen)>nativeTTL{continue}
   _=applyMissionCue(&missionCue,hostStory,p,sample,now)
   _,_=c.WriteToUDP(missionCuePacket(missionCue),a)
   continue
  }
  if n==worldHitUpSize&&string(buf[:8])==worldHitUp{
   if v,valid:=parseWorldHitUp(buf[:n]);valid{if h,v,ok:=reportWorldHit(peers,hostStory,&hostWorld,world,a.String(),v,now);ok{magic:=worldHitDown;if v.result!=0{magic=worldHitReceipt};_,_=c.WriteToUDP(worldHitPacket(magic,v),h.address)}}
   continue
  }
  if n==worldHitDownSize&&string(buf[:8])==worldHitAck{
   if v,valid:=parseWorldHitAck(buf[:n]);valid{if g,ok:=confirmWorldHit(peers,hostStory,a.String(),v,now);ok{_,_=c.WriteToUDP(worldHitPacket(worldHitReceipt,v),g.address)}}
   continue
  }
  if n==crimeUpSize&&string(buf[:8])==crimeUp{
   if v,valid:=parseCrimeUp(buf[:n]);valid{if h,v,ok:=reportCrime(peers,hostStory,a.String(),v,now);ok{_,_=c.WriteToUDP(crimePacket(crimeDown,v),h.address)}}
   continue
  }
  if n==crimeDownSize&&string(buf[:8])==crimeAck{
   if v,valid:=parseCrimeAck(buf[:n]);valid{if g,ok:=confirmCrime(peers,hostStory,a.String(),v,now);ok{_,_=c.WriteToUDP(crimePacket(crimeReceipt,v),g.address)}}
   continue
  }
  if n==wantedSize&&string(buf[:8])==wantedUp{
   sample,valid:=parseWantedUp(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id{continue}
   if applyWanted(&wanted,hostStory,p,sample,now){_,_=c.WriteToUDP(wantedPacket(wanted,now),a)}
   continue
  }
  if n==environmentSize&&string(buf[:8])==environmentPollVerified{
   sample,valid:=parseEnvironment(buf[:n],environmentPollVerified);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||sample.present||sample.seq==0||sample.seq>0xffff||sample.epoch!=hostStory.epoch||hostStory.id==0||hostStory.active||p.id==hostStory.id||p.seen.IsZero()||now.Before(p.seen)||now.Sub(p.seen)>nativeTTL{continue}
   _,_=c.WriteToUDP(verifiedEnvironmentPacket(environment,uint16(sample.seq),now),a)
   continue
  }
  if n==environmentSize&&string(buf[:8])=="LLS4UP00"{
   sample,valid:=parseEnvironment(buf[:n],"LLS4UP00");p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Sub(p.seen)>nativeTTL{continue}
   _=applyEnvironment(&environment,hostStory,p,sample,now)
   _,_=c.WriteToUDP(environmentPacket(environment,"LLS4DN00"),a)
   continue
  }
  if n==waypointVerifiedUpSize&&string(buf[:8])=="LLS2UP01"{
   sample,valid:=parseVerifiedWaypoint(buf[:n]);p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||p.address==nil||p.address.String()!=a.String()||now.Before(p.seen)||now.Sub(p.seen)>nativeTTL||sample.epoch!=hostStory.epoch{continue}
   _=applyVerifiedWaypoint(&waypoint,sample,hostStory,p,now)
   _,_=c.WriteToUDP(verifiedWaypointPacket(waypoint,hostStory,sample.id,sample.seq,now),a)
   continue
  }
  if n==waypointSize&&string(buf[:8])=="LLS2UP00"{
   sample,valid:=parseWaypoint(buf[:n],"LLS2UP00");p,registered:=peers[a.String()]
   if !valid||!registered||p.id!=sample.id||now.Sub(p.seen)>nativeTTL{continue}
   _=applyHostWaypoint(&waypoint,sample,hostStory,p,now)
   _,_=c.WriteToUDP(waypointPacket(waypoint,"LLS2DN00"),a)
   continue
  }
  // Negotiated complete host visual cut; old LLW1 clients never send this path.
  if n>=hostWorldHeader&&(string(buf[:8])==hostWorldUp||string(buf[:8])==hostWorldVitalityUp){
   p,ok:=peers[a.String()];v,valid:=parseHostWorldChunk(buf[:n]);if !ok||!valid{continue}
   if hostWorld.apply(world,peers,hostStory,p,v,incarnation,movingTrafficEnabled,now){_=hostWorld.identityPackets(0,incarnation,hostStory,now);snapshotClock.request();flushWorld(now)}
   continue
  }
  if n==hostWorldPollSize&&(string(buf[:8])==hostWorldPoll||string(buf[:8])==hostWorldVitalityPoll||string(buf[:8])==hostWorldVitalityAgePoll){
   p,ok:=peers[a.String()];if !ok||p.id!=binary.BigEndian.Uint64(buf[8:16])||incarnation!=binary.BigEndian.Uint64(buf[16:24])||now.Sub(p.seen)>nativeTTL{continue}
   reply:=hostWorld.status(p.id,incarnation,hostStory,binary.BigEndian.Uint32(buf[24:28]),now);if string(buf[:8])==hostWorldVitalityPoll{copy(reply,hostWorldVitalityDown)}else if string(buf[:8])==hostWorldVitalityAgePoll{reply=hostWorld.vitalityAgeStatus(p.id,incarnation,hostStory,binary.BigEndian.Uint32(buf[24:28]),now)};if sent,err:=c.WriteToUDP(reply,a);err==nil&&sent==len(reply){hostCars.noteReturnCutAck(p,hostStory,&hostWorld,reply,now)}
   if r:=hostWorld.receiptPacket(p.id,incarnation,hostStory,peers,now);r!=nil{_,_=c.WriteToUDP(r,a)}
   continue
  }
  if n==transferQuerySize&&string(buf[:8])==transferQuery{if p,ok:=transferQueryPeer(peers,a.String(),hostStory,buf[:n],incarnation,now);ok{for _,b:=range hostCars.transferPackets(p,peers,hostStory,incarnation,now){_,_=c.WriteToUDP(b,a)}};continue}
  if n==hostCarReturnQuerySize&&string(buf[:8])==hostCarReturnQuery{
   if reply:=updateCarReturnCapability(peers,a.String(),hostStory,buf[:n],incarnation,now);reply!=nil{_,_=c.WriteToUDP(reply,a)}
   continue
  }
  if n==hostCarUpSize&&(string(buf[:8])==hostCarReturnRequest||string(buf[:8])==hostCarReturnDecision){
   v,valid:=parseHostCarWire(buf[:n],string(buf[:8]));p,registered:=peers[a.String()];if !valid||!registered{continue}
   decision:=string(buf[:8])==hostCarReturnDecision
   if decision&&hostCars.decideReturn(p,hostStory,peers,&hostWorld,v,incarnation,now)||!decision&&hostCars.requestReturn(p,hostStory,peers,&hostWorld,v,incarnation,now){hostCars.reportReturn(c,peers,hostStory,&hostWorld,v.guest,incarnation,now)}
   continue
  }
  if n==hostCarReturnMapSize&&string(buf[:8])==hostCarReturnMap{
   v,valid:=parseCarReturnMap(buf[:n]);p,registered:=peers[a.String()];if !valid||!registered{continue}
   if hostCars.bindReturn(p,hostStory,peers,&hostWorld,v,incarnation,now){hostCars.reportReturn(c,peers,hostStory,&hostWorld,v.guest,incarnation,now)}
   continue
  }
  if n==hostCarReturnAckSize&&string(buf[:8])==hostCarReturnAck{
   v,valid:=parseCarReturnAck(buf[:n]);p,registered:=peers[a.String()];if !valid||!registered{continue}
   if hostCars.ackReturn(p,hostStory,peers,&hostWorld,v,incarnation,now){hostCars.reportReturn(c,peers,hostStory,&hostWorld,v.guest,incarnation,now)}
   continue
  }
  if n==hostCarUpSize&&(string(buf[:8])==hostCarRequest||string(buf[:8])==hostCarDecision){
   decision:=string(buf[:8])==hostCarDecision
   v,valid:=parseHostCarWire(buf[:n],string(buf[:8]));p,registered:=peers[a.String()];if !valid||!registered{continue}
   if decision&&hostCars.decide(p,hostStory,peers,v,incarnation,now)||!decision&&hostCars.request(p,hostStory,&hostWorld,v,incarnation,now){hostCars.report(c,peers,v.guest,incarnation)}
   continue
  }
  if n>=hostWorldAckSize&&string(buf[:8])==hostWorldAck{
   p,ok:=peers[a.String()];v,valid:=parseHostWorldAck(buf[:n]);if !ok||!valid{continue}
   _=hostWorld.acknowledge(p,hostStory,v,incarnation,now);continue
  }
  // LLW1 carries bounded, owner-authenticated snapshots of original-world entities.
  if n>=worldHeaderSize&&string(buf[:8])==worldMagic{
   key:=a.String();p,ok:=peers[key];if !ok{continue}
   seq,chunk,chunks,records,ok:=parseWorldPacket(buf[:n],p.id);if !ok{continue}
   if !acceptWorldChunk(&p,seq,chunk,chunks){continue}
   for _,entity:=range records{
    if hostWorld.latched&&isAmbientKind(entity){continue}
    if !worldEntityIDAvailable(entity,peers,now)||!hostAmbientAllowed(entity,hostStory.id){continue}
    if movingTraffic(entity)&&(!movingTrafficEnabled||now.Sub(p.seen)>nativeTTL||now.Sub(hostStory.seen)>nativeTTL){continue}
    if isHostVisual(entity)&&entity.Op!=worldDespawn&&hostStory.active{continue}
    previousBody:=world[entity.ID]
    if applyPeerSeatWorldEntity(world,entity,&p,now)&&entity.Kind==worldPlayer&&entity.ID==p.id{
     modules.observeCopsBody(previousBody,world[entity.ID],now)
    }
   }
   peers[key]=p
   clearReservedPassengerClaims(peers,world,hostStory,now)
   snapshotClock.request()
   flushWorld(now)
   continue
  }
  // A nonce-based round trip proves that UDP 27890 reaches the actual relay.
  // This packet is deliberately not registered as a multiplayer peer.
  if n==24&&string(buf[:8])=="LLN3PING"{
   reply:=make([]byte,24);copy(reply,"LLN3PONG");copy(reply[8:24],buf[8:24])
   _,_=c.WriteToUDP(reply,a);continue
  }
  if n==extensionQuerySize&&string(buf[:8])==extensionQuery{
   key:=a.String();p,ok:=peers[key];if !ok||p.id!=binary.BigEndian.Uint64(buf[8:16])||incarnation!=binary.BigEndian.Uint64(buf[16:24])||now.Sub(p.seen)>nativeTTL{continue}
   p.extensionsSeen=now;peers[key]=p;reply:=append([]byte(extensionReply),buf[8:24]...);_,_=c.WriteToUDP(reply,a);_,_=c.WriteToUDP(extensionFeaturesPacket(buf[:n]),a);continue
  }
  if n==hostWorldRegionUpSize&&string(buf[:8])==hostWorldRegionUp{
   if p,ok:=peers[a.String()];ok{hostWorld.observeRegion(p,hostStory,buf[:n],incarnation,now)};continue
  }
  if n>=hostIdentityHeader&&string(buf[:8])==hostIdentityUp{if p,ok:=peers[a.String()];ok{if hostWorld.observeIdentity(p,hostStory,buf[:n],incarnation,now){_=hostWorld.identityPackets(0,incarnation,hostStory,now)}};continue}
  if n==24&&string(buf[:8])==hostIdentityPoll{if p,ok:=peers[a.String()];ok&&p.id==binary.BigEndian.Uint64(buf[8:16])&&incarnation==binary.BigEndian.Uint64(buf[16:24])&&p.address!=nil&&!now.Before(p.seen)&&now.Sub(p.seen)<=nativeTTL&&!p.extensionsSeen.IsZero()&&!now.Before(p.extensionsSeen)&&now.Sub(p.extensionsSeen)<=extensionTTL&&hostWorld.identityPollAllowed(p.id,now){for _,b:=range hostWorld.identityPackets(p.id,incarnation,hostStory,now){_,_=c.WriteToUDP(b,a)}};continue}
  if n>=hostSeatUpHeader&&string(buf[:8])==hostSeatsUp{
   if p,ok:=peers[a.String()];ok&&hostWorld.observeSeats(p,hostStory,buf[:n],incarnation,now){_=hostWorld.identityPackets(0,incarnation,hostStory,now);snapshotClock.request();flushWorld(now)};continue
  }
  // LLN3UP01 is LLN3UP00 plus the driver's car incarnation.
  var instance uint32;identified:=false
  if n==identifiedPoseSize&&string(buf[:8])==identifiedUp{
   instance=binary.BigEndian.Uint32(buf[nativePacket:n]);identified=true;copy(buf[:8],nativeUp);n=nativePacket
   if car,_,_:=vehicle(buf[:n]);car==0&&instance!=0{continue}
  }
  if !validNativePacket(buf[:n],nativeUp){continue}
  key:=a.String()
  id:=binary.BigEndian.Uint64(buf[8:16])
  seq:=binary.BigEndian.Uint32(buf[16:20])
  if blocked,notice:=admin.rejectPose(key,id,now);blocked{if notice!=nil{_,_=c.WriteToUDP(notice,a)};continue}
  old,found:=peers[key]
  if found&&(id!=old.id||!nativeNewer(seq,old.seq)||old.held&&!nativeNewer(seq,old.heldPoseSeq)||!old.held&&now.Sub(old.seen)<15*time.Millisecond){continue}
  if !found{
   if len(peers)>=nativeCap{continue}
   duplicate:=false
   for _,p:=range peers{if p.id==id{duplicate=true;break}}
   if duplicate{continue}
   fmt.Printf("Native peer joined: %s (%d/%d)\n",a,len(peers)+1,nativeCap)
  }
  // Pose updates and world updates have separate sequence counters.
  p:=old
  p.address,p.id,p.seq,p.seen=a,id,seq,now;p.held=false;p.leaseSeen=time.Time{}
  rawCar,rawOwner,rawSeat:=vehicle(buf[:n]);p.reportedVehicle=rawCar!=0
  p.returnPose=rawCarReturnPose{valid:true,named:identified,car:rawCar,owner:rawOwner,seat:rawSeat,instance:instance}
  p.instance,p.identified=instance,identified
  copy(p.data[:],buf[:n]);copy(p.data[:8],nativeDown);retireDriverSeatOnPose(&p,old,world);rejectReservedPassenger(&p,peers,world,hostStory,now);acceptPassenger(&p,peers);peers[key]=p
  if !chat.TouchPlayer(id){_ = chat.RegisterPlayer(id,a,false)}
  clearOrphanPassengerClaims(peers)
  clearReservedPassengerClaims(peers,world,hostStory,now)
  // Observe every accepted raw pose before processing a subsequent datagram.
  hostCars.syncReturn(peers,hostStory,now)
  hostCars.pumpReturn(c,peers,hostStory,&hostWorld,incarnation,now)
  modules.pose(key,peers[key],now)
  modules.copsPose(peers,world,now)
  modules.vipPose(peers,now)
  if count!=nil{count.Store(int32(len(peers)))}
  for _,q:=range peers{if !q.held{_,_=c.WriteToUDP(posePacket(q,identified),a)}}
  snapshotClock.request()
  flushWorld(now)
 }
}
func nativeDiscoveryReply(q []byte,host net.IP,port,count int)[]byte{
 if len(q)!=24||string(q[:8])!=ndQuery||host.To4()==nil||!localIP(host.String())||port<1024||port>65535||count<0||count>nativeCap{return nil}
 b:=make([]byte,32);copy(b,ndReply);copy(b[8:24],q[8:]);copy(b[24:28],host.To4());binary.BigEndian.PutUint16(b[28:30],uint16(port));b[30]=byte(count);b[31]=nativeCap
 return b
}
func nativeDiscoveryServe(c *net.UDPConn,host net.IP,port int,count *atomic.Int32){
 nativeDiscoveryServeNamed(c,host,port,count,defaultLANName)
}
func nativeDiscoveryServeNamed(c *net.UDPConn,host net.IP,port int,count *atomic.Int32,name string){
 var buf [128]byte
 var last time.Time
 for{
  n,a,e:=c.ReadFromUDP(buf[:]);if e!=nil{return}
  now:=time.Now()
  if !localIP(a.IP.String())||now.Sub(last)<20*time.Millisecond{continue}
  b:=nativeDiscoveryReply(buf[:n],host,port,int(count.Load()))
  if b==nil{b=namedDiscoveryReply(buf[:n],host,port,int(count.Load()),name)}
  if b==nil{continue}
  last=now;_,_=c.WriteToUDP(b,a)
 }
}
func run(args []string)error{
 if len(args)>0&&args[0]=="discover"{return discover(args[1:])}
 if len(args)>0&&args[0]=="diagnose"{return diagnose(args[1:])}
 if len(args)==1&&args[0]=="interfaces"{a,_:=interfaceAddresses();return json.NewEncoder(os.Stdout).Encode(a)}
 fs:=flag.NewFlagSet("native-server",flag.ContinueOnError)
 bind:=fs.String("bind","127.0.0.1","explicit private IPv4 address")
 port:=fs.Int("port",nativePort,"native position UDP port")
 dp:=fs.Int("discovery-port",nativeDiscoveryPort,"LAN discovery port; 0 disables discovery")
 name:=fs.String("name",defaultLANName,"LAN display title (1–32 ASCII letters/digits, spaces, - or _; no personal info)")
 parentPipe:=fs.Bool("parent-pipe",false,"exit when the owning launcher closes its stdin pipe")
 if e:=fs.Parse(args);e!=nil{return e}
 if !validLANName(*name){return errors.New("invalid LAN display title: use 1–32 ASCII letters/digits, spaces, - or _; start and end with a letter or digit")}
 if !localIP(*bind)||*port<1024||*port>65535{return errors.New("use explicit local IPv4 and port 1024-65535")}
 if *dp!=0&&(*dp<1024||*dp>65535||*dp==*port){return errors.New("invalid discovery port")}
 if *parentPipe{info,e:=os.Stdin.Stat();if e!=nil||info.Mode()&os.ModeNamedPipe==0{return errors.New("--parent-pipe requires a launcher-owned stdin pipe")}}
 a:=&net.UDPAddr{IP:net.ParseIP(*bind).To4(),Port:*port}
 c,e:=listenRelayUDP(a);if e!=nil{return e};defer c.Close()
 fmt.Printf("LLMP LLN3 native server listening %s (trusted LAN only; no authentication)\n",c.LocalAddr())
 var count atomic.Int32
 if *dp!=0{
  d,e:=listenRelayUDP(&net.UDPAddr{IP:net.IPv4zero,Port:*dp});if e!=nil{return fmt.Errorf("discovery port: %w (use --discovery-port 0 to disable)",e)}
  defer d.Close();go nativeDiscoveryServeNamed(d,a.IP,*port,&count,*name)
  fmt.Printf("Discovery UDP %d\n",*dp)
 }
 // A launcher-owned relay must not outlive the launcher. Ordinary manual
 // servers are unaffected. EOF is local process lifetime, not a network command.
 var parentGone atomic.Bool
 if *parentPipe{go func(){_,_=io.Copy(io.Discard,os.Stdin);parentGone.Store(true);_ = c.Close()}()}
 e=nativeServeCount(c,&count)
 if parentGone.Load()&&errors.Is(e,net.ErrClosed){return nil}
 return e
}
func main(){if e:=run(os.Args[1:]);e!=nil{if errors.Is(e,flag.ErrHelp){return};fmt.Fprintln(os.Stderr,e);os.Exit(1)}}

