#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// LLMP experimental native position transport. POSIX and WinSock backends.
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <random>
#include <algorithm>
#include <vector>
#include <unordered_map>
#include "llmp_chat.h"
#include "llmp_social.h"
#include <initializer_list>
#include <utility>
#include <string>
#include <string_view>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
namespace llmp_native {
#ifdef _WIN32
using Socket=SOCKET; constexpr Socket invalid=INVALID_SOCKET;
inline void close_socket(Socket s){closesocket(s);}
inline bool nonblocking(Socket s){u_long one=1;return ioctlsocket(s,FIONBIO,&one)==0;}
#else
using Socket=int; constexpr Socket invalid=-1;
inline void close_socket(Socket s){close(s);}
inline bool nonblocking(Socket s){int f=fcntl(s,F_GETFL,0);return f>=0&&fcntl(s,F_SETFL,f|O_NONBLOCK)==0;}
#endif
using Clock=std::chrono::steady_clock;
// LibertyLink owns entity transport through LLN3. Visual replicas must never
// register with GTA IV's separate built-in multiplayer/network-object system.
inline constexpr bool replica_register_with_gta_network=false;
inline constexpr std::array<const char*,12> car_models={"admiral","banshee","comet","dukes","futo","infernus","sultan","taxi","police","sentinel","washington","buffalo"};
inline uint32_t model_hash(const char* s){uint32_t h=0;for(;*s;++s){h+=static_cast<unsigned char>(*s);h+=h<<10;h^=h>>6;}h+=h<<3;h^=h>>11;h+=h<<15;return h;}
inline uint32_t car_id(uint32_t hash){for(size_t i=0;i<car_models.size();++i)if(model_hash(car_models[i])==hash)return uint32_t(i+1);return 0;}
inline uint32_t car_hash(uint32_t id){return id&&id<=car_models.size()?model_hash(car_models[id-1]):0;}
struct Pose {float x=0,y=0,z=0,h=0;uint32_t car=0;uint64_t owner=0;uint32_t seat=0;};
inline bool valid(Pose p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::isfinite(p.h)&&std::abs(p.x)<=10000&&std::abs(p.y)<=10000&&std::abs(p.z)<=10000&&std::abs(p.h)<=360&&p.car<=car_models.size()&&p.seat<=8&&(!p.car?(!p.owner&&!p.seat):(!p.seat||p.owner));}
inline bool wire_valid(Pose p,uint64_t sender){return valid(p)&&(!p.car||(!p.seat?p.owner==sender:p.owner!=sender));}
inline bool driving(Pose p){return p.car!=0&&p.seat==0;}
// Existing replicas must be retired on option disable even if their remote pose
// still describes the same car. Model/hash ownership is checked independently.
inline bool retire_vehicle_replica(bool enabled,Pose goal,uint32_t kind,bool owned){
 return !enabled||!driving(goal)||goal.car!=kind||!owned;
}
using Packet=std::array<uint8_t,52>;
inline void put32(Packet& b,int i,uint32_t v){for(int j=0;j<4;++j)b[i+j]=uint8_t(v>>(24-8*j));}
inline uint32_t get32(const Packet& b,int i){uint32_t v=0;for(int j=0;j<4;++j)v=(v<<8)|b[i+j];return v;}
inline void put16(uint8_t* b,uint16_t v){b[0]=uint8_t(v>>8);b[1]=uint8_t(v);}
inline uint16_t get16(const uint8_t* b){return uint16_t(uint16_t(b[0])<<8|b[1]);}
inline void put64(uint8_t* b,uint64_t v){for(int i=0;i<8;++i)b[i]=uint8_t(v>>(56-8*i));}
inline uint64_t get64(const uint8_t* b){uint64_t v=0;for(int i=0;i<8;++i)v=(v<<8)|b[i];return v;}
inline uint32_t fbits(float f){uint32_t v;std::memcpy(&v,&f,4);return v;}
inline float unbits(uint32_t v){float f;std::memcpy(&f,&v,4);return f;}
inline uint64_t id(const Packet& b){return uint64_t(get32(b,8))<<32 | get32(b,12);}
inline Pose pose(const Packet& b){return {unbits(get32(b,20)),unbits(get32(b,24)),unbits(get32(b,28)),unbits(get32(b,32)),get32(b,36),uint64_t(get32(b,40))<<32 | get32(b,44),get32(b,48)};}
inline Packet packet(uint64_t id,uint32_t seq,Pose p){Packet b{};std::memcpy(b.data(),"LLN3UP00",8);put32(b,8,uint32_t(id>>32));put32(b,12,uint32_t(id));put32(b,16,seq);put32(b,20,fbits(p.x));put32(b,24,fbits(p.y));put32(b,28,fbits(p.z));put32(b,32,fbits(p.h));put32(b,36,p.car);if(driving(p))p.owner=id;put32(b,40,uint32_t(p.owner>>32));put32(b,44,uint32_t(p.owner));put32(b,48,p.seat);return b;}
inline bool local(uint32_t x){return (x>>24)==10||(x>>24)==127||(x>>20)==0xac1||(x>>16)==0xc0a8||(x>>16)==0xa9fe||(x>>22)==0x191;}
inline bool vehicles_enabled(){const char* v=std::getenv("LLMP_NATIVE_VEHICLES");return v&&std::strcmp(v,"1")==0;}
inline bool enabled(){const char* h=std::getenv("LLMP_NATIVE_HOST");return h&&*h;}
enum : uint8_t {WorldPed=1,WorldVehicle=2,WorldObject=3,WorldPlayer=4,WorldSpawn=1,WorldUpdate=2,WorldDespawn=3};
struct WorldEntity {
 uint64_t id=0,owner=0;
 uint8_t kind=0,op=0;
 uint16_t flags=0;
 uint32_t model=0;
 float x=0,y=0,z=0,heading=0,vx=0,vy=0,vz=0;
 uint16_t health=0,state=0;
 uint32_t animation=0,target=0;
 Clock::time_point seen{};
};

 // LLW1 WorldPlayer extension: state bit 15 advertises actual driver's
 // passenger availability. Flags: kind 12..15, count 8..11, reserved 0..7.
 // Target is a nonzero local vehicle instance generation, never a game handle.
 inline constexpr uint16_t world_driver_seat_map=0x8000;
 struct DriverSeatMap {uint32_t kind=0,serial=0;uint8_t count=0,blocked=0;};
 inline uint32_t seat_count_mask(unsigned n){return n<=8?(1u<<n)-1u:0;}
 inline bool valid_driver_seat_map(DriverSeatMap m){
  return m.kind&&m.kind<=car_models.size()&&m.serial&&m.count<=8&&!(m.blocked&~seat_count_mask(m.count));
 }
 inline void add_driver_seat_map(WorldEntity& self,DriverSeatMap m){
  if(self.kind!=WorldPlayer||self.id!=self.owner||!valid_driver_seat_map(m))return;
  self.state|=world_driver_seat_map;self.flags=uint16_t((m.kind<<12)|(m.count<<8)|m.blocked);self.target=m.serial;
 }
 inline DriverSeatMap driver_seat_map(const WorldEntity* meta,Pose goal,Clock::time_point now){
  if(!meta||meta->kind!=WorldPlayer||meta->op==WorldDespawn||meta->id!=meta->owner||!(meta->state&world_driver_seat_map)||
    meta->seen==Clock::time_point{}||now<meta->seen||now-meta->seen>std::chrono::seconds(1)||!driving(goal))return {};
  DriverSeatMap m{uint32_t(meta->flags>>12),meta->target,uint8_t((meta->flags>>8)&15),uint8_t(meta->flags&255)};
  return valid_driver_seat_map(m)&&m.kind==goal.car?m:DriverSeatMap{};
 }
 inline bool driver_seat_available(DriverSeatMap map,uint32_t seat,bool require_known){
  if(!valid_driver_seat_map(map))return !require_known&&seat<8;
  return seat<map.count&&!(map.blocked&(1u<<seat));
 }
 class DriverSeatPublisher {
  uint32_t handle_=0,kind_=0,serial_=0;
 public:
  template<class Blocked>
  DriverSeatMap observe(uint32_t handle,uint32_t kind,unsigned count,Blocked blocked){
   if(!handle||!kind||kind>car_models.size()||count>8){handle_=kind_=0;return {};}
   if(handle_!=handle||kind_!=kind){handle_=handle;kind_=kind;if(++serial_==0)++serial_;}
   DriverSeatMap m{kind,serial_,uint8_t(count),0};
   for(unsigned seat=0;seat<count;++seat)if(blocked(seat))m.blocked|=uint8_t(1u<<seat);
   return m;
  }
 };

// A short, bounded lead avoids continually tasking a replica toward a point
// already behind it. Never extrapolate height, a car, or an expired sample.
enum class RemoteMotion : uint8_t {Idle=0,Walk=2,Run=3,Sprint=4,Aim=5};
struct RemoteMotionPlan {RemoteMotion mode=RemoteMotion::Idle;Pose target{};};
inline RemoteMotionPlan remote_motion_plan(Pose goal,const WorldEntity& meta,Clock::time_point now,bool allow_aim){
 RemoteMotionPlan plan{RemoteMotion::Idle,goal};
 if(!valid(goal)||goal.car||meta.kind!=WorldPlayer||meta.op==WorldDespawn||
    meta.seen==Clock::time_point{}||now<meta.seen||now-meta.seen>std::chrono::milliseconds(600)||
    (meta.state&(16|128)))return plan;
 if(allow_aim&&(meta.state&32)){plan.mode=RemoteMotion::Aim;return plan;}
 const float speed=std::hypot(meta.vx,meta.vy);
 if(!std::isfinite(speed)||speed<=.25f)return plan;
 plan.mode=speed>4.f?RemoteMotion::Sprint:speed>2.f?RemoteMotion::Run:RemoteMotion::Walk;
 const float lead=std::min(.20f,2.f/speed);
 plan.target.x+=meta.vx*lead;plan.target.y+=meta.vy*lead;
 if(!valid(plan.target))plan.target=goal;
 return plan;
}
struct RemoteTaskCadence {
 RemoteMotion previous=RemoteMotion::Idle;Clock::time_point sent{};bool initialized=false;
 bool due(RemoteMotion next,Clock::time_point now){
  if(!initialized||next!=previous||now<sent||(next!=RemoteMotion::Idle&&now-sent>=std::chrono::milliseconds(250))){
   initialized=true;previous=next;sent=now;return true;
  }
  return false;
 }
 void reset(){initialized=false;sent={};}
};
inline constexpr uint16_t world_host_moving_vehicle=2;
inline bool civilian_traffic_model(uint32_t model){const auto id=car_id(model);return id&&id!=8&&id!=9;}
inline bool moving_traffic_record(const WorldEntity& e){return e.kind==WorldVehicle&&e.flags==world_host_moving_vehicle;}
inline bool valid_moving_traffic(const WorldEntity& e){return civilian_traffic_model(e.model)&&std::hypot(e.vx,e.vy)<=65.f&&std::abs(e.vz)<=10.f&&!e.health&&!e.state&&!e.animation&&!e.target;}
inline constexpr size_t world_header_size=28,world_record_size=64,world_max_records=14,world_max_chunks=40;
inline bool valid_world(const WorldEntity& e){
 if(!e.id||!e.owner||e.kind<WorldPed||e.kind>WorldPlayer||e.op<WorldSpawn||e.op>WorldDespawn)return false;
 if(e.op!=WorldDespawn&&!e.model)return false;
 if(e.kind==WorldVehicle&&(e.flags!=0&&!moving_traffic_record(e)))return false;
 if(moving_traffic_record(e)&&e.op!=WorldDespawn&&!valid_moving_traffic(e))return false;
 for(float v:{e.x,e.y,e.z,e.heading,e.vx,e.vy,e.vz})if(!std::isfinite(v))return false;
 return std::abs(e.x)<=10000&&std::abs(e.y)<=10000&&std::abs(e.z)<=10000&&std::abs(e.heading)<=360&&std::abs(e.vx)<=150&&std::abs(e.vy)<=150&&std::abs(e.vz)<=150&&(e.kind!=WorldPlayer||e.id==e.owner);
}
inline void encode_world_record(uint8_t* b,const WorldEntity& e){
 put64(b,e.id);put64(b+8,e.owner);b[16]=e.kind;b[17]=e.op;put16(b+18,e.flags);
 auto w32=[&](int at,uint32_t v){for(int j=0;j<4;++j)b[at+j]=uint8_t(v>>(24-8*j));};
 auto wf=[&](int at,float v){uint32_t u;std::memcpy(&u,&v,4);w32(at,u);};
 w32(20,e.model);wf(24,e.x);wf(28,e.y);wf(32,e.z);wf(36,e.heading);wf(40,e.vx);wf(44,e.vy);wf(48,e.vz);
 put16(b+52,e.health);put16(b+54,e.state);w32(56,e.animation);w32(60,e.target);
}
inline bool decode_world_record(const uint8_t* b,WorldEntity& e){
 e.id=get64(b);e.owner=get64(b+8);e.kind=b[16];e.op=b[17];e.flags=get16(b+18);
 auto r32=[&](int at){uint32_t v=0;for(int j=0;j<4;++j)v=(v<<8)|b[at+j];return v;};
 auto rf=[&](int at){uint32_t u=r32(at);float v;std::memcpy(&v,&u,4);return v;};
 e.model=r32(20);e.x=rf(24);e.y=rf(28);e.z=rf(32);e.heading=rf(36);e.vx=rf(40);e.vy=rf(44);e.vz=rf(48);
 e.health=get16(b+52);e.state=get16(b+54);e.animation=r32(56);e.target=r32(60);
 return valid_world(e);
}
// Optional LLP1 nickname side channel; legacy LLN3 peers ignore unknown packet types.
inline constexpr size_t nickname_max=24,nickname_packet_size=17+nickname_max;
using NicknamePacket=std::array<uint8_t,nickname_packet_size>;
inline bool nickname_char(char ch){
 return (ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||ch=='_'||ch=='-'||ch==' ';
}
inline bool valid_nickname(const std::string& value){
 if(value.size()>nickname_max)return false;
 if(value.empty())return true; // empty requests roster, with normal ID fallback
 if(value.front()==' '||value.back()==' ')return false;
 return std::all_of(value.begin(),value.end(),nickname_char);
}
inline NicknamePacket nickname_packet(uint64_t who,const std::string& name,bool down=false){
 NicknamePacket b{};std::memcpy(b.data(),down?"LLP1NAMD":"LLP1NAMU",8);put64(b.data()+8,who);
 if(valid_nickname(name)){b[16]=uint8_t(name.size());std::copy(name.begin(),name.end(),b.begin()+17);}
 return b;
}
inline bool parse_nickname(const uint8_t* b,size_t n,bool down,uint64_t& who,std::string& name){
 if(n!=nickname_packet_size||std::memcmp(b,down?"LLP1NAMD":"LLP1NAMU",8)||!get64(b+8)||b[16]>nickname_max)return false;
 const size_t count=b[16];for(size_t i=17+count;i<n;++i)if(b[i])return false;
 std::string value(reinterpret_cast<const char*>(b+17),count);if(!valid_nickname(value))return false;
 who=get64(b+8);name=std::move(value);return true;
}
inline std::string configured_nickname(){
 const char* raw=std::getenv("LLMP_NICKNAME");if(!raw)return {};
 std::string value(raw);return valid_nickname(value)?value:std::string{};
}
// A pending passenger may be held in place until its driver's car streams in.
// Track only freezes applied by the seating code, and release them on foot or in a seat.
struct RemotePassengerHold {
 bool waiting=false;
 template<class Freeze>
 void set(bool next, Freeze freeze) {
  if (next==waiting) return;
  freeze(next);
  waiting=next;
 }
};
struct Remote {uint64_t id=0;uint32_t seq=0;Pose goal{};Clock::time_point seen{};std::string nickname;Clock::time_point named_at{};};
// Accept each snapshot chunk once; reject stale batches (including across uint32 wrap).
struct WorldChunkWindow {
 uint32_t seq=0;uint16_t chunks=0;uint64_t mask=0;bool initialized=false;
 bool accept(uint32_t s,uint16_t chunk,uint16_t count){
  if(!count||count>world_max_chunks||chunk>=count)return false;
  if(!initialized||int32_t(s-seq)>0){seq=s;chunks=count;mask=0;initialized=true;}
  else if(s!=seq||count!=chunks)return false;
  const uint64_t bit=uint64_t(1)<<chunk;if(mask&bit)return false;mask|=bit;return true;
 }
};
inline constexpr size_t story_packet_size=24;
struct HostStoryState {uint64_t id=0;uint32_t epoch=0;bool active=false;Clock::time_point seen{};};
inline std::array<uint8_t,story_packet_size> story_sample(uint64_t id,bool active){
 std::array<uint8_t,story_packet_size> b{};std::memcpy(b.data(),"LLS1UP00",8);put64(b.data()+8,id);b[16]=active?1:0;return b;
}
inline std::array<uint8_t,story_packet_size> story_sample_sequenced(uint64_t id,bool active,uint32_t seq){
 auto b=story_sample(id,active);std::memcpy(b.data(),"LLS1UP01",8);for(size_t i=0;i<4;++i)b[17+i]=uint8_t(seq>>(24-8*i));return b;
}
// Once the relay has spoken, only its identified host may publish ambient peds.
// A missing/expired UI heartbeat is not permission to fall back to hybrid scans.
inline bool ambient_publish_authorized(uint64_t own,const HostStoryState& known){
 return own!=0&&(known.seen==Clock::time_point{}||known.id==own);
}
inline bool ambient_scan_due(bool authorized,Clock::time_point last,Clock::time_point now){
 return authorized&&(last==Clock::time_point{}||(now>=last&&now-last>=std::chrono::milliseconds(300)));
}
inline bool parse_host_story(const uint8_t* b,size_t n,HostStoryState& s){
 if(n!=story_packet_size||std::memcmp(b,"LLS1DN00",8)||b[20]>1||b[21]||b[22]||b[23])return false;
 s.id=get64(b+8);s.epoch=0;for(size_t i=16;i<20;++i)s.epoch=(s.epoch<<8)|b[i];
 s.active=b[20]==1;return (!s.id&&!s.active)||(s.id&&s.epoch);
}
// Equal epochs are heartbeats of the same state. Keep the most recent epoch
// even after its UI TTL, until this UDP transport is actually retired.
inline bool accept_host_story(HostStoryState& current, HostStoryState next, Clock::time_point now) {
 if (current.seen != Clock::time_point{}) {
  const auto difference = int32_t(next.epoch - current.epoch);
  if (difference < 0 || (difference == 0 && (next.id != current.id || next.active != current.active)))
   return false;
 }
 next.seen = now;
 current = next;
 return true;
}
// Optional LLR1 receipt accompanies a sequenced LLS1 sample. A fresh receipt
// from the same connected relay reporting a different serving lifetime is a
// reason to discard ALL cached authority with the old socket/peer identity,
// not permission to accept lower story epochs or ACL revisions.
inline constexpr size_t relay_incarnation_size=32;
struct RelayIncarnationReceipt{uint64_t recipient=0;uint32_t sequence=0;uint64_t incarnation=0;};
inline bool parse_relay_incarnation(const uint8_t* b,size_t n,RelayIncarnationReceipt& out){
 if(n!=relay_incarnation_size||std::memcmp(b,"LLR1DN00",8)||b[28]||b[29]||b[30]||b[31])return false;
 RelayIncarnationReceipt r{};r.recipient=get64(b+8);for(size_t i=16;i<20;++i)r.sequence=(r.sequence<<8)|b[i];r.incarnation=get64(b+20);
 if(!r.recipient||!r.incarnation)return false;out=r;return true;
}
class RelayIncarnation {
 struct Request{uint32_t sequence=0;Clock::time_point sent{};};
 std::array<Request,8> requests_{};uint32_t received_=0;uint64_t incarnation_=0;
 public:
 enum class Status:uint8_t {Ignored,Current,Changed};
 void sent(uint32_t request,Clock::time_point now){requests_[request%requests_.size()]={request,now};}
 Status observe(const RelayIncarnationReceipt& r,uint64_t own,Clock::time_point now){
  // A small recent-request window tolerates delayed replies across a virtual
  // LAN without allowing an older or duplicate accepted receipt to roll back.
  const auto& request=requests_[r.sequence%requests_.size()];
  if(!own||r.recipient!=own||!r.incarnation||request.sequence!=r.sequence||request.sent==Clock::time_point{}||
     now<request.sent||now-request.sent>=std::chrono::seconds(2)||
     (incarnation_&&int32_t(r.sequence-received_)<=0))return Status::Ignored;
  if(incarnation_&&r.incarnation!=incarnation_)return Status::Changed;
  received_=r.sequence;incarnation_=r.incarnation;return Status::Current;
 }
};
// Preserve observed active-state edges between ordinary heartbeats. An edge
// remains queued until the relay acknowledges a newer host epoch in that
// state, even if the local game has already restarted the mission. Only the
// relay-confirmed local host uses this queue; guests still poll normally.
// No new wire fields and no synthetic mission progression.
class StorySampleQueue {
 std::array<bool,8> pending_{};size_t count_=0;
 bool observed_=false,observed_active_=false,awaiting_=false;
 uint32_t edge_epoch_=0;Clock::time_point sent_{};
 void pop(){for(size_t i=1;i<count_;++i)pending_[i-1]=pending_[i];if(count_)--count_;awaiting_=false;}
 void discard(){count_=0;observed_=awaiting_=false;edge_epoch_=0;}
 public:
 bool next(uint64_t own,const HostStoryState& h,bool active,Clock::time_point now,bool& sample){
  using namespace std::chrono;
  if(!own|| (sent_!=Clock::time_point{}&&now<sent_))return false;
  if(h.id!=own){
   discard();
  }else{
   if(!observed_){observed_=true;observed_active_=h.active;}
   if(active!=observed_active_){
    observed_active_=active;
    if(count_<pending_.size())pending_[count_++]=active;
    else --count_; // alternating tail: coalesce only a wholly unsent opposite pair
   }
   if(awaiting_&&h.epoch!=edge_epoch_&&h.active==pending_[0])pop();
   // A preceding authority heartbeat may already have reflected this state.
   while(count_&&!awaiting_&&h.active==pending_[0])pop();
   if(count_){
    if(awaiting_&&sent_!=Clock::time_point{}&&now-sent_<milliseconds(100))return false;
    if(!awaiting_){awaiting_=true;edge_epoch_=h.epoch;}
    sample=pending_[0];sent_=now;return true;
   }
  }
  if(sent_!=Clock::time_point{}&&now-sent_<milliseconds(500))return false;
  sample=active;sent_=now;return true;
 }
};
// Append-only wire catalog. Exact audited base-game story names only.
inline constexpr std::array<std::string_view,33> mission_script_names{
 "roman1","roman2","roman3","roman4","roman5","roman6","roman7",
 "roman8m","roman9","roman10m","roman11","roman12","roman13","roman14",
 "vlad1","vlad2","vlad3","vlad4","jacob1","jacob2","jacob3m",
 "faustin1","faustin2","faustin3","faustin4","faustin5","faustin6","faustin7",
 "brucie1","brucie2","brucie4","brucie5m","michelle1"};
inline bool script_name_equal(std::string_view a,std::string_view b){
 return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin(),[](char x,char y){return (x>='A'&&x<='Z'?char(x-'A'+'a'):x)==y;});
}
inline uint8_t mission_script_id(std::string_view name){
 if(name.empty()||name.size()>23)return 0;
 for(size_t i=0;i<mission_script_names.size();++i)if(script_name_equal(name,mission_script_names[i]))return uint8_t(i+1);return 0;
}
inline std::string_view mission_script_label(uint8_t id){
 return id&&id<=mission_script_names.size()?mission_script_names[id-1]:std::string_view{};
}
class MissionObservation {
 std::array<Clock::time_point,mission_script_names.size()> seen{};
 uint8_t launched_=0;Clock::time_point launch_seen_{};
 public:
 void observe(std::string_view script,Clock::time_point now){
  if(const auto candidate=mission_script_id(script))seen[candidate-1]=now;
 }
 // Only a successful original main-thread launch may corroborate a script.
 // A launch alone is not a mission-active flag or permission to advance epoch.
 bool launched(std::string_view caller,std::string_view target,uint32_t thread,Clock::time_point now){
  if(!thread||!script_name_equal(caller,"main"))return false;
  const auto candidate=mission_script_id(target);if(!candidate)return false;
  launched_=candidate;launch_seen_=now;return true;
 }
 uint8_t candidate(bool active,Clock::time_point now){
  if(!active){seen={};if(launch_seen_!=Clock::time_point{}&&now-launch_seen_>std::chrono::seconds(2)){launched_=0;launch_seen_={};}return 0;}
  uint8_t answer=0;
  for(size_t i=0;i<seen.size();++i){
   if(seen[i]==Clock::time_point{}||now<seen[i]||now-seen[i]>std::chrono::milliseconds(1500))continue;
   if(answer)return 0;answer=uint8_t(i+1);
  }
  // An unrelated surviving WAIT must not masquerade as the newly launched
  // mission while the new script is loading. Let actual WAIT corroborate it.
  if(launched_&&launch_seen_!=Clock::time_point{}&&now>=launch_seen_&&now-launch_seen_<=std::chrono::seconds(2)&&answer!=launched_)return 0;
  return answer;
 }
};
inline MissionObservation& mission_observation(){static MissionObservation o;return o;}
// The read-only native reports whether the game's completion presentation is playing.
inline constexpr uint32_t mission_complete_playing_native=0x6C3B5917u;
enum class MissionCue { NoChange, Unavailable, Idle, Playing };

inline bool mission_diagnostics_enabled() {
 const char* option=std::getenv("LLMP_MISSION_DIAGNOSTICS");
 return option&&std::strcmp(option,"1")==0;
}

class MissionCueTrace {
 uint64_t peer_=0;
 MissionCue previous_=MissionCue::NoChange;
public:
 template<class Read>
 MissionCue sample(uint64_t own, uint64_t host, bool connected, Read read) {
  if (!own||host!=own||!connected) {
   peer_=0;
   previous_=MissionCue::NoChange;
   return MissionCue::NoChange;
  }
  if (peer_!=own) {
   peer_=own;
   previous_=MissionCue::NoChange;
  }
  const auto current=read();
  if (current==previous_) return MissionCue::NoChange;
  previous_=current;
  return current;
 }
 MissionCue current()const{return previous_;}
};

inline const char* mission_cue_message(MissionCue cue) {
 switch (cue) {
 case MissionCue::Unavailable: return "mission completion presentation native unavailable";
 case MissionCue::Idle: return "mission completion presentation idle";
 case MissionCue::Playing: return "mission completion presentation playing";
 default: return nullptr;
 }
}

// Optional LLS5 is presentation telemetry, never success/failure or progress.
inline constexpr size_t mission_cue_size=32;
inline uint8_t cue_wire_value(MissionCue cue){return cue==MissionCue::Idle?1:cue==MissionCue::Playing?2:0;}
struct HostMissionCue {uint64_t id=0;uint32_t epoch=0,revision=0;uint8_t status=0;Clock::time_point seen{};};
inline std::array<uint8_t,mission_cue_size> mission_cue_packet(uint64_t id,uint32_t epoch,uint32_t seq,uint8_t status){
 std::array<uint8_t,mission_cue_size> b{};std::memcpy(b.data(),"LLS5UP00",8);put64(b.data()+8,id);
 for(size_t i=0;i<4;++i){b[16+i]=uint8_t(epoch>>(24-8*i));b[20+i]=uint8_t(seq>>(24-8*i));}
 b[24]=status<=2?status:0;return b;
}
inline bool parse_host_mission_cue(const uint8_t* b,size_t n,HostMissionCue& value){
 if(n!=mission_cue_size||std::memcmp(b,"LLS5DN00",8)||b[24]>2)return false;
 for(size_t i=25;i<n;++i)if(b[i])return false;
 value={};value.id=get64(b+8);
 for(size_t i=0;i<4;++i){value.epoch=(value.epoch<<8)|b[16+i];value.revision=(value.revision<<8)|b[20+i];}
 value.status=b[24];return !value.status||(value.id&&value.epoch&&value.revision);
}
inline bool accept_host_mission_cue(HostMissionCue& current,HostMissionCue next,const HostStoryState& host,Clock::time_point now){
 if(!host.id||host.id!=next.id||host.epoch!=next.epoch)return false;
 if(current.seen!=Clock::time_point{}&&current.id==next.id&&current.epoch==next.epoch){
  const int32_t delta=int32_t(next.revision-current.revision);
  if(delta<0||(delta==0&&current.status!=next.status))return false;
 }
 next.seen=now;current=next;return true;
}
inline uint8_t current_mission_cue(const HostMissionCue& value,const HostStoryState& host,Clock::time_point now){
 return host.id&&host.id==value.id&&host.epoch==value.epoch&&value.seen!=Clock::time_point{}&&now>=value.seen&&now-value.seen<std::chrono::seconds(3)?value.status:0;
}
inline constexpr size_t mission_candidate_size=32;
struct HostMissionCandidate {uint64_t id=0;uint32_t epoch=0,seq=0;uint8_t candidate=0;Clock::time_point seen{};};
inline std::array<uint8_t,mission_candidate_size> mission_candidate_packet(uint64_t id,uint32_t epoch,uint32_t seq,uint8_t candidate){
 std::array<uint8_t,mission_candidate_size> b{};std::memcpy(b.data(),"LLS3UP00",8);put64(b.data()+8,id);
 for(size_t i=0;i<4;++i){b[16+i]=uint8_t(epoch>>(24-8*i));b[20+i]=uint8_t(seq>>(24-8*i));}
 b[24]=candidate<=mission_script_names.size()?candidate:0;return b;
}
inline bool parse_host_mission_candidate(const uint8_t* b,size_t n,HostMissionCandidate& value){
 if(n!=mission_candidate_size||std::memcmp(b,"LLS3DN00",8)||b[24]>mission_script_names.size())return false;
 for(size_t i=25;i<n;++i)if(b[i])return false;
 value={};value.id=get64(b+8);
 for(size_t i=0;i<4;++i){value.epoch=(value.epoch<<8)|b[16+i];value.seq=(value.seq<<8)|b[20+i];}
 value.candidate=b[24];return !value.candidate||(value.id&&value.epoch&&value.seq);
}
inline bool accept_host_mission_candidate(HostMissionCandidate& current,HostMissionCandidate next,const HostStoryState& host,Clock::time_point now){
 if(!host.active||!host.id||host.id!=next.id||host.epoch!=next.epoch)return false;
 if(current.seen!=Clock::time_point{}&&current.id==next.id&&current.epoch==next.epoch){
  const int32_t delta=int32_t(next.seq-current.seq);
  if(delta<0||(delta==0&&current.candidate!=next.candidate))return false;
 }
 next.seen=now;current=next;return true;
}
inline constexpr size_t environment_size=32;
struct EnvironmentState {uint64_t id=0;uint32_t epoch=0,seq=0;bool present=false;uint8_t hour=0,minute=0,weather=0;Clock::time_point seen{};};
inline bool valid_environment(unsigned h,unsigned m,unsigned w){return h<=23&&m<=59&&w<=9;}
inline std::array<uint8_t,environment_size> environment_sample(uint64_t id,uint32_t epoch,uint32_t seq,bool present,unsigned h,unsigned m,unsigned w){
 std::array<uint8_t,environment_size> b{};std::memcpy(b.data(),"LLS4UP00",8);put64(b.data()+8,id);
 for(size_t i=0;i<4;++i){b[16+i]=uint8_t(epoch>>(24-8*i));b[20+i]=uint8_t(seq>>(24-8*i));}
 if(present&&valid_environment(h,m,w)){b[24]=1;b[25]=uint8_t(h);b[26]=uint8_t(m);b[27]=uint8_t(w);}return b;
}
inline bool parse_host_environment(const uint8_t* b,size_t n,EnvironmentState& v){
 if(n!=environment_size||std::memcmp(b,"LLS4DN00",8)||b[24]>1)return false;
 for(size_t i=28;i<n;++i)if(b[i])return false;
 v={};v.id=get64(b+8);
 for(size_t i=0;i<4;++i){v.epoch=(v.epoch<<8)|b[16+i];v.seq=(v.seq<<8)|b[20+i];}
 v.present=b[24]==1;v.hour=b[25];v.minute=b[26];v.weather=b[27];
 return v.present?(v.id&&v.epoch&&valid_environment(v.hour,v.minute,v.weather)):(!v.hour&&!v.minute&&!v.weather);
}
inline bool accept_host_environment(EnvironmentState& old,EnvironmentState next,const HostStoryState& host,Clock::time_point now){
 if(host.active||!host.id||host.id!=next.id||host.epoch!=next.epoch)return false;
 if(old.seen!=Clock::time_point{}&&old.id==next.id&&old.epoch==next.epoch){
  const int32_t delta=int32_t(next.seq-old.seq);
  // A relay may invalidate an expired snapshot at its last sequence. Never
  // accept an equal-sequence present snapshot again, or refresh its TTL.
  if(delta<0||(delta==0&&(next.present||!old.present)))return false;
 }
 next.seen=now;old=next;return true;
}
// Parked ambient cars are an opt-in free-roam visual milestone. Player
// vehicles retain their independent LLN3 seat/driver authority.
inline bool moving_traffic_visual_test_enabled(){const char* v=std::getenv("LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST");return v&&std::strcmp(v,"1")==0;}
inline bool moving_traffic_sync_enabled(){const char* v=std::getenv("LLMP_SYNC_MOVING_TRAFFIC");return v&&std::strcmp(v,"1")==0;}
// Infer velocity from consecutive validated poses. This reads no extra game
// native and never sets velocity/controls the host's driver or vehicle.
class TrafficObservations {
 struct Sample{uint32_t model=0,driver=0;Pose pose;Clock::time_point at{};};
 std::unordered_map<uint32_t,Sample> samples;
public:
 void clear(){samples.clear();}
 bool observe(uint32_t car,uint32_t driver,uint32_t model,Pose pose,Clock::time_point now,WorldEntity& e){
  if(!car||!driver||!civilian_traffic_model(model)||!valid(pose))return false;
  for(auto it=samples.begin();it!=samples.end();){if(now<it->second.at||now-it->second.at>std::chrono::milliseconds(900))it=samples.erase(it);else ++it;}
  auto it=samples.find(car);if(it==samples.end()){if(samples.size()<24)samples[car]={model,driver,pose,now};return false;}
  const auto prev=it->second;it->second={model,driver,pose,now};
  const float dt=std::chrono::duration<float>(now-prev.at).count();
  if(prev.model!=model||prev.driver!=driver||dt<.20f||dt>.90f)return false;
  e.vx=(pose.x-prev.pose.x)/dt;e.vy=(pose.y-prev.pose.y)/dt;e.vz=(pose.z-prev.pose.z)/dt;
  e.x=pose.x;e.y=pose.y;e.z=pose.z;e.heading=pose.h;e.model=model;e.flags=world_host_moving_vehicle;e.kind=WorldVehicle;
  return valid_moving_traffic(e);
 }
};
inline WorldEntity traffic_visual_pose(WorldEntity e,Clock::time_point now){
 if(!moving_traffic_record(e)||!valid_moving_traffic(e)||now<e.seen)return e;
 // A short bounded horizontal lead on the visual only. Never extrapolate
 // height or heading; max 2 m even at maximum validated speed.
 const float speed=std::hypot(e.vx,e.vy);if(speed<.01f)return e;
 const float lead=std::min({.15f,2.f/speed,std::chrono::duration<float>(now-e.seen).count()});
 e.x+=e.vx*lead;e.y+=e.vy*lead;return e;
}
inline bool ambient_vehicle_sync_enabled(){const char* v=std::getenv("LLMP_SYNC_AMBIENT_VEHICLES");return v&&std::strcmp(v,"1")==0;}
inline bool ambient_vehicle_host_allowed(bool enabled,uint64_t own,const HostStoryState& host){return enabled&&own&&host.id==own&&!host.active;}
inline bool ambient_vehicle_guest_allowed(bool enabled,uint64_t own,const HostStoryState& host){return enabled&&own&&host.id&&host.id!=own&&!host.active;}
// Handle ownership is explicit: only handles created by this tracker may be
// moved/released. Never adopt or delete a pre-existing local car.
inline constexpr uint16_t world_host_visual_ped=1;
inline bool ambient_ped_sync_enabled(){const char* v=std::getenv("LLMP_SYNC_AMBIENT_PEDS");return v&&std::strcmp(v,"1")==0;}
template<uint8_t Kind> class AmbientVisuals {
 struct Replica {uint32_t handle=0,model=0;Clock::time_point seen{},attempt{};bool retired=false;};
 std::unordered_map<uint64_t,Replica> replicas;
 uint64_t authority=0;
 static constexpr size_t cap=9;
public:
 bool uses(uint32_t handle)const{for(const auto& item:replicas)if(item.second.handle==handle&&handle)return true;return false;}
 template<class Create,class Usable,class Move,class Release>
 void tick(bool allowed,uint64_t host,const std::vector<WorldEntity>& world,Clock::time_point now,Create create,Usable usable,Move move,Release release){
  const auto discard=[&](Replica& r){if(r.handle)release(r.handle,r.model);r.handle=0;};
  if(!allowed||!host||authority!=host){for(auto& item:replicas)discard(item.second);replicas.clear();authority=allowed?host:0;}
  if(!allowed||!host)return;
  for(const auto& e:world){
   if(e.kind!=Kind||e.owner!=host||!e.id)continue;
   if constexpr(Kind==WorldPed){if(e.flags!=world_host_visual_ped)continue;}
   if constexpr(Kind==WorldVehicle){if(moving_traffic_record(e)&&(!moving_traffic_sync_enabled()||!moving_traffic_visual_test_enabled()))continue;}
   auto found=replicas.find(e.id);
   if(e.op==WorldDespawn){if(found!=replicas.end()){discard(found->second);replicas.erase(found);}continue;}
   if(!valid_world(e)||(Kind==WorldVehicle&&!car_id(e.model))||e.seen==Clock::time_point{}||now<e.seen||now-e.seen>=std::chrono::seconds(3))continue;
   if(found==replicas.end()){
    if(replicas.size()>=cap)continue;
    found=replicas.emplace(e.id,Replica{}).first;
   }
   auto& replica=found->second;replica.seen=e.seen;
   if(replica.model&&replica.model!=e.model){discard(replica);replica=Replica{};replica.seen=e.seen;}
   replica.model=e.model;
   if(replica.retired)continue;
   if(replica.handle&&!usable(replica.handle,replica.model)){
    discard(replica);replica.retired=true;continue;
   }
   if(!replica.handle&&(replica.attempt==Clock::time_point{}||now-replica.attempt>=std::chrono::milliseconds(300))){
    replica.attempt=now;replica.handle=create(e);
    if(replica.handle&&!usable(replica.handle,replica.model)){discard(replica);replica.retired=true;continue;}
   }
   if(replica.handle){if constexpr(Kind==WorldVehicle)move(replica.handle,traffic_visual_pose(e,now));else move(replica.handle,e);}
  }
  for(auto it=replicas.begin();it!=replicas.end();){
   if(now>=it->second.seen&&now-it->second.seen>=std::chrono::seconds(3)){discard(it->second);it=replicas.erase(it);}else ++it;
  }
 }
};
using AmbientVehicleVisuals=AmbientVisuals<WorldVehicle>;
using AmbientPedVisuals=AmbientVisuals<WorldPed>;
inline bool environment_sync_enabled(){const char* v=std::getenv("LLMP_SYNC_ENVIRONMENT");return v&&std::strcmp(v,"1")==0;}
inline bool environment_weather_test_enabled(){const char* v=std::getenv("LLMP_SYNC_WEATHER_TEST");return v&&std::strcmp(v,"1")==0;}
inline int environment_clock_diff(unsigned h,unsigned m,unsigned target_h,unsigned target_m){
 int delta=std::abs(int(h*60+m)-int(target_h*60+target_m));return std::min(delta,1440-delta);
}
struct EnvironmentAccess {bool connected=false,outdoors=false,host_free_roam=false,local_free_roam=false,menu_clear=false,mini_clear=false,natives_ready=false;};
inline bool environment_allowed(const EnvironmentAccess& a){return a.connected&&a.outdoors&&a.host_free_roam&&a.local_free_roam&&a.menu_clear&&a.mini_clear&&a.natives_ready;}
// Application is bounded and never retains a global weather override. Even a
// one-frame snap is developer-only: native API cannot identify script ownership.
class EnvironmentFollower {
 Clock::time_point last{};uint64_t last_host=0;uint32_t last_epoch=0,last_seq=0;
public:
 template<class SetClock,class SetWeather,class Release>
 void tick(bool allowed,EnvironmentState target,unsigned h,unsigned m,unsigned weather,Clock::time_point now,bool weather_test,SetClock set_clock,SetWeather set_weather,Release release){
  if(!allowed||!target.present||!target.id||!target.epoch||target.seen==Clock::time_point{}||now<target.seen||now-target.seen>=std::chrono::seconds(3)||!valid_environment(h,m,weather)||!valid_environment(target.hour,target.minute,target.weather))return;
  if(last!=Clock::time_point{}&&(now<last||now-last<std::chrono::seconds(2)))return;
  if(last_host==target.id&&last_epoch==target.epoch&&last_seq==target.seq)return;
  last=now;last_host=target.id;last_epoch=target.epoch;last_seq=target.seq;
  if(environment_clock_diff(h,m,target.hour,target.minute)>2)set_clock(target.hour,target.minute);
  if(weather_test&&weather!=target.weather){set_weather(target.weather);release();}
 }
};
inline constexpr size_t waypoint_size=36;
struct HostWaypoint {uint64_t id=0;uint32_t seq=0;bool present=false;Pose pose{};Clock::time_point seen{};};
inline std::array<uint8_t,waypoint_size> waypoint_sample(uint64_t id,uint32_t seq,bool present,Pose p){
 std::array<uint8_t,waypoint_size> b{};std::memcpy(b.data(),"LLS2UP00",8);put64(b.data()+8,id);
 for(int i=0;i<4;++i)b[16+i]=uint8_t(seq>>(24-8*i));b[20]=present?1:0;
 if(present){for(int i=0;i<3;++i){uint32_t bits=fbits(i==0?p.x:i==1?p.y:p.z);for(int j=0;j<4;++j)b[24+i*4+j]=uint8_t(bits>>(24-8*j));}}
 return b;
}
inline bool parse_host_waypoint(const uint8_t* b,size_t n,HostWaypoint& w){
 if(n!=waypoint_size||std::memcmp(b,"LLS2DN00",8)||b[20]>1||b[21]||b[22]||b[23])return false;
 w={};w.id=get64(b+8);for(int i=16;i<20;++i)w.seq=(w.seq<<8)|b[i];w.present=b[20]==1;
 if(w.present&&!w.id)return false;
 float coords[3];for(int i=0;i<3;++i){uint32_t x=0;for(int j=0;j<4;++j)x=(x<<8)|b[24+i*4+j];coords[i]=unbits(x);if(!std::isfinite(coords[i])||std::abs(coords[i])>10000||(!w.present&&coords[i]!=0))return false;}
 w.pose={coords[0],coords[1],coords[2],0};return true;
}
// LLS2 has no separate epoch/revision field. Require current host identity
// and keep the sample sequence after expiry; a same-sequence withdrawal
// is valid but cannot be undone by the delayed original present packet.
inline bool accept_host_waypoint(HostWaypoint& old,HostWaypoint next,const HostStoryState& host,Clock::time_point now){
 if(!host.id||next.id!=host.id)return false;
 if(old.seen!=Clock::time_point{}&&old.id==next.id){
  const int32_t delta=int32_t(next.seq-old.seq);
  if(delta<0||(delta==0&&(next.present||!old.present)))return false;
 }
 next.seen=now;old=next;return true;
}
// LLS6: a script-authored GPS route hint, not mission execution/progress.
inline bool route_hints_enabled(){const char* v=std::getenv("LLMP_SYNC_MISSION_ROUTE");return v&&std::string_view(v)=="1";}
class MissionRouteObservation {
 uint32_t handle_=0;uint8_t candidate_=0;
 public:
 void reset(){handle_=0;candidate_=0;}
 void observe(std::string_view script,uint32_t handle,bool enabled){
  if(!handle)return;
  if(!enabled){if(handle==handle_)reset();return;}
  std::string folded(script);for(char& c:folded)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
  for(size_t i=0;i<mission_script_names.size();++i)if(folded==mission_script_names[i]){
   handle_=handle;candidate_=uint8_t(i+1);return;
  }
 }
 uint32_t current(uint8_t candidate,bool local_active){if(!local_active){reset();return 0;}return candidate&&candidate==candidate_?handle_:0;}
};
inline MissionRouteObservation& mission_route_observation(){static MissionRouteObservation value;return value;}
inline constexpr size_t mission_route_size=40;
struct HostMissionRoute {uint64_t id=0;uint32_t epoch=0,revision=0;bool present=false;Pose pose{};Clock::time_point seen{};};
inline std::array<uint8_t,mission_route_size> mission_route_sample(uint64_t id,uint32_t epoch,uint32_t seq,bool present,Pose p){
 std::array<uint8_t,mission_route_size> b{};std::memcpy(b.data(),"LLS6UP00",8);put64(b.data()+8,id);
 for(int i=0;i<4;i++){b[16+i]=uint8_t(epoch>>(24-8*i));b[20+i]=uint8_t(seq>>(24-8*i));}
 b[24]=present&&valid(p);if(b[24])for(int i=0;i<3;i++){uint32_t x=fbits(i==0?p.x:i==1?p.y:p.z);for(int j=0;j<4;j++)b[28+i*4+j]=uint8_t(x>>(24-8*j));}
 return b;
}
inline bool parse_mission_route(const uint8_t* b,size_t n,HostMissionRoute& v){
 if(n!=mission_route_size||std::memcmp(b,"LLS6DN00",8)||b[24]>1||b[25]||b[26]||b[27])return false;
 v={};v.id=get64(b+8);
 for(int i=0;i<4;i++){v.epoch=(v.epoch<<8)|b[16+i];v.revision=(v.revision<<8)|b[20+i];}
 v.present=b[24]==1;float x[3]{};
 for(int i=0;i<3;i++){uint32_t word=0;for(int j=0;j<4;j++)word=(word<<8)|b[28+4*i+j];x[i]=unbits(word);if(!std::isfinite(x[i])||std::abs(x[i])>10000||(!v.present&&x[i]!=0))return false;}
 v.pose={x[0],x[1],x[2],0};return !v.present||(v.id&&v.epoch&&v.revision);
}
inline bool accept_mission_route(HostMissionRoute& v,HostMissionRoute n,const HostStoryState& host,Clock::time_point now){
 if(!host.active||!host.id||host.id!=n.id||host.epoch!=n.epoch)return false;
 if(v.seen!=Clock::time_point{}&&v.id==n.id&&v.epoch==n.epoch){
  const int32_t delta=int32_t(n.revision-v.revision);
  if(delta<0||(!delta&&(v.present!=n.present||v.pose.x!=n.pose.x||v.pose.y!=n.pose.y||v.pose.z!=n.pose.z)))return false;
 }
 n.seen=now;v=n;return true;
}

 // LLS7: post-native host result observation, retained across the immediately
 // following inactive story epoch. No guest script execution or award.
 inline constexpr size_t mission_result_size=32;
 inline bool mission_results_enabled(){
  for(const char* key:{"LLMP_SYNC_MISSION_RESULTS","LLMP_SYNC_MISSION_COMBAT","LLMP_SYNC_MISSION_ACTORS","LLMP_SYNC_MISSION_ROUTE","LLMP_SYNC_SCENE_CAMERA"}){const char* v=std::getenv(key);if(v&&std::string_view(v)=="1")return true;}return false;
 }
 inline bool& mission_result_hooks_available(){static bool available=false;return available;}
 inline uint32_t next_story_epoch(uint32_t e){++e;return e?e:1;}
 inline bool result_epoch_matches(const HostStoryState& h,uint32_t e){return h.id&&e&&(h.active?h.epoch==e:h.epoch==next_story_epoch(e));}
 struct MissionResult {uint64_t id=0;uint32_t epoch=0,seq=0;uint8_t candidate=0,status=0;Clock::time_point seen{};bool terminal_only=false;};
 class MissionResultObservation {
  uint64_t owner_=0;uint32_t epoch_=0,seq_=0;uint8_t candidate_=0;Clock::time_point armed_{};
  MissionResult result_{};
 public:
  void frame(uint64_t own,const HostStoryState& h,bool connected,bool local_active,Clock::time_point now,uint8_t candidate){
   if(!connected||!own||h.id!=own){*this={};return;}
   if(owner_!=own){*this={};owner_=own;}
   if(h.active&&local_active){
    if(epoch_!=h.epoch){epoch_=h.epoch;result_={};armed_={};candidate_=0;}
    if(candidate&&candidate<=mission_script_names.size()){candidate_=candidate;armed_=now;}
   }else if(!result_epoch_matches(h,epoch_)){epoch_=0;result_={};armed_={};candidate_=0;}
  }
  void observe(std::string_view script,uint8_t status,Clock::time_point now){
   if(!owner_||!epoch_||armed_==Clock::time_point{}||now<armed_||now-armed_>std::chrono::seconds(2)||result_.status||status<1||status>3||script.size()>23)return;
   std::string folded(script);for(char& c:folded)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
   for(size_t i=0;i<mission_script_names.size();++i)if(folded==mission_script_names[i]&&candidate_==i+1){
    if(++seq_==0)++seq_;
    result_={owner_,epoch_,seq_,uint8_t(i+1),status,now};break;
   }
  }
  bool terminal(const HostStoryState& h)const{return h.active&&h.id==owner_&&result_.status&&h.epoch==result_.epoch;}
  MissionResult publication(const HostStoryState& h,Clock::time_point now)const{return terminal(h)?result_:current(h,now);}
  MissionResult current(const HostStoryState& h,Clock::time_point now)const {
   return h.id==owner_&&result_epoch_matches(h,result_.epoch)&&result_.seen!=Clock::time_point{}&&now>=result_.seen&&now-result_.seen<std::chrono::seconds(8)?result_:MissionResult{};
  }
 };
 inline MissionResultObservation& mission_result_observation(){static MissionResultObservation v;return v;}
 inline std::array<uint8_t,mission_result_size> mission_result_packet(uint64_t id,MissionResult result={}){
  std::array<uint8_t,mission_result_size> b{};std::memcpy(b.data(),"LLS7UP00",8);put64(b.data()+8,id);
  for(size_t i=0;i<4;++i){b[16+i]=uint8_t(result.epoch>>(24-8*i));b[20+i]=uint8_t(result.seq>>(24-8*i));}
  b[24]=result.candidate;b[25]=result.status;return b;
 }
 inline bool parse_mission_result(const uint8_t* b,size_t n,MissionResult& v){
  if(n!=mission_result_size||b[24]>mission_script_names.size()||b[25]>3)return false;
  const bool terminal_only=!std::memcmp(b,"LLS7DN01",8);
  if(!terminal_only&&std::memcmp(b,"LLS7DN00",8))return false;
  if((terminal_only&&!b[25])||b[26])return false;
  for(size_t i=27;i<n;++i)if(b[i])return false;
  v={};v.id=get64(b+8);
  for(size_t i=0;i<4;++i){v.epoch=(v.epoch<<8)|b[16+i];v.seq=(v.seq<<8)|b[20+i];}
  v.candidate=b[24];v.status=b[25];v.terminal_only=terminal_only;
  return v.status?(v.id&&v.epoch&&v.seq&&v.candidate):(!v.id&&!v.epoch&&!v.seq&&!v.candidate);
 }
 inline bool accept_mission_result(MissionResult& current,MissionResult next,const HostStoryState& h,Clock::time_point now){
  if(!next.status)return false; // no event: retain sequence watermark, local age expires it
  if(next.id!=h.id||!result_epoch_matches(h,next.epoch))return false;
  if(current.id==next.id&&current.epoch==next.epoch&&current.seq){
   if(next.terminal_only&&current.seq==next.seq&&current.status==next.status&&current.candidate==next.candidate){current.terminal_only=true;return true;}return false;
  }
  next.seen=now;current=next;return true;
 }
 inline std::string mission_result_label(const MissionResult& r,bool cz){
  if(!r.status)return {};
  std::string text= r.status==1?(cz?"Host dokoncil misi: ":"Host registered mission passed: "):r.status==2?(cz?"Host ohlasil neuspech: ":"Host reported mission failed: "):(cz?"Host zrusil misi: ":"Host reported mission cancelled: ");
  return text+std::string(mission_script_label(r.candidate));
 }

// LLM1: opt-in capability/control transport for separate online modules.
// No module action is sent automatically; only bounded read-only polls.
inline constexpr size_t modules_wire_size=128;
inline constexpr uint8_t module_version=6;
inline constexpr uint16_t module_gps=1,module_party=2,module_race=4,module_trial=8,module_cops=16,module_vip=32,module_zombie=64,module_jobs=128,module_supported=255;
enum class ModuleCommand:uint8_t { Poll=0, Configure=1, StartRace=2, StopRace=3, JoinParty=4, StartTrial=5, RolePolice=6, RoleRunner=7, RoleLeave=8, StartCops=9, RoleVIP=10, RoleEscort=11, StartVIP=12, StartZombie=13, ObserveZombie=14, ZombieReport=15, StartJob=16, AcceptJob=17, CompleteJob=18, AbortJob=19, JobPoint=20, JobClear=21 };
struct ModulePoint {float x=0,y=0,z=0;};
inline bool valid_module_point(ModulePoint p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::abs(p.x)<=10000&&std::abs(p.y)<=10000&&std::abs(p.z)<=10000;}
inline uint32_t module_get32(const uint8_t* b){uint32_t v=0;for(int i=0;i<4;i++)v=(v<<8)|b[i];return v;}
inline void module_put32(uint8_t* b,uint32_t v){for(int i=0;i<4;i++)b[i]=uint8_t(v>>(24-i*8));}
using ModulePacket=std::array<uint8_t,modules_wire_size>;
inline bool module_request(ModulePacket& out,uint64_t id,uint32_t seq,uint32_t epoch,ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){
 if(!id||!seq||uint8_t(cmd)>21||(mask&~module_supported)||(cmd!=ModuleCommand::Configure&&mask))return false;
 if(cmd==ModuleCommand::StartRace||cmd==ModuleCommand::StartTrial||cmd==ModuleCommand::StartVIP){
  if(laps<1||laps>3||(cmd==ModuleCommand::StartVIP&&laps!=1)||points.size()<2||points.size()>8)return false;
  for(size_t i=0;i<points.size();++i){auto a=points[i];if(!valid_module_point(a))return false;
   for(size_t j=0;j<i;++j){auto b=points[j];if(std::hypot(std::hypot(a.x-b.x,a.y-b.y),a.z-b.z)<36.f)return false;}}
 }else if(cmd==ModuleCommand::ZombieReport){if(!laps||laps>18||!points.empty())return false;}else if(laps||!points.empty())return false;
 out={};std::memcpy(out.data(),"LLM1UP00",8);out[8]=module_version;out[9]=uint8_t(cmd);put16(out.data()+10,mask);put64(out.data()+12,id);module_put32(out.data()+20,seq);module_put32(out.data()+24,epoch);out[28]=laps;out[29]=uint8_t(points.size());
 for(size_t i=0;i<points.size();++i){auto p=points[i];module_put32(out.data()+32+i*12,fbits(p.x));module_put32(out.data()+36+i*12,fbits(p.y));module_put32(out.data()+40+i*12,fbits(p.z));}return true;
}
struct ModuleStanding {uint64_t id=0;uint8_t lap=0,checkpoint=0;uint32_t finish_ms=0;uint8_t role=0;bool captured=false;};
struct ModuleState {
 uint16_t supported=0,enabled=0;uint64_t host=0;uint32_t epoch=0,revision=0,finish_ms=0,elapsed_ms=0;bool race_active=false,trial_active=false,joined=false,cops_active=false,cops_finished=false,vip_active=false,vip_finished=false,vip_won=false,zombie_active=false,zombie_finished=false,zombie_won=false;uint32_t zombie_token=0;uint8_t zombie_count=0;bool job_active=false;uint8_t job_state=0,job_draft=0;uint32_t job_token=0,job_points=0;
 uint8_t checkpoint=0,lap=0,laps=0,point_kind=0,count=0,role=0;ModulePoint point{};std::array<ModuleStanding,4> standings{};Clock::time_point seen{};
};
inline bool parse_module_state(const uint8_t* b,size_t n,ModuleState& out){
 if(n!=modules_wire_size||std::memcmp(b,"LLM1DN00",8)||b[8]!=module_version||b[9]>6||b[14]||b[15]||b[32]>1||(b[9]==5?b[33]>18:b[33]>7)||b[34]>3||b[35]>3||b[44]>2||b[45]>4||b[46]>8||b[47]>4||(b[9]!=5&&b[9]!=6&&b[9]!=0&&(b[60]||b[61]||b[62]||b[63])))return false;
 ModuleState s{};s.race_active=b[9]!=0;s.trial_active=b[9]==2;s.cops_active=b[9]==3;s.cops_finished=s.cops_active&&b[46]==2;s.vip_active=b[9]==4;s.vip_finished=s.vip_active&&b[46]>=2;s.vip_won=s.vip_active&&b[46]==2;s.zombie_active=b[9]==5;s.zombie_finished=s.zombie_active&&b[46]>=2;s.zombie_won=s.zombie_active&&b[46]==2;s.zombie_token=s.zombie_active?module_get32(b+60):0;s.job_active=b[9]==6;s.job_state=s.job_active?b[46]:0;s.job_token=s.job_active?module_get32(b+60):0;s.zombie_count=s.zombie_active?b[33]:0;s.role=b[47];s.supported=get16(b+10);s.enabled=get16(b+12);s.host=get64(b+16);s.epoch=module_get32(b+24);s.revision=module_get32(b+28);s.joined=b[32]!=0;s.checkpoint=s.zombie_active?0:b[33];s.lap=b[34];s.laps=b[35];s.finish_ms=s.job_active?0:module_get32(b+36);s.job_points=s.job_active?module_get32(b+36):0;s.elapsed_ms=module_get32(b+40);s.point_kind=b[44];s.count=b[45];
 const auto draft=!s.race_active?module_get32(b+60):0;if(draft>2||(draft&&!(s.enabled&module_jobs)))return false;s.job_draft=uint8_t(draft);
 if((s.supported&~module_supported)||(s.enabled&~s.supported)||(!s.host&&(s.enabled||s.race_active||s.joined||s.count))||s.finish_ms>600000||s.elapsed_ms>600000||s.lap>s.laps||
    (s.role&&!(s.enabled&(s.role<=2?module_cops:module_vip)))||(s.job_active?(!s.job_state||!(s.enabled&module_jobs)||!s.job_token||s.count>1||s.checkpoint||s.lap||s.laps||s.elapsed_ms>180000||s.job_points>10000||(s.job_state==5)!=(s.job_points>0)||(s.joined&&!s.count)||(s.job_state>=2&&s.job_state<=6&&!s.count)||(s.job_state==1&&s.count)||(s.point_kind==1&&(!s.joined||s.job_state<2||s.job_state>4))):s.zombie_active?(!b[46]||b[46]>3||!(s.enabled&module_zombie)||!s.zombie_token||!s.count||s.lap||s.laps||s.finish_ms||s.elapsed_ms>180000||s.point_kind==1||s.zombie_won!=(s.zombie_count==18)):s.vip_active?(!b[46]||!(s.enabled&module_vip)||s.count<2||s.laps!=1||s.elapsed_ms>180000||(s.vip_finished&&s.point_kind==1)||(!s.joined&&(s.checkpoint||s.lap||s.finish_ms))||(s.joined&&s.vip_won!=(s.lap==1&&s.finish_ms>0))):s.cops_active?(!b[46]||b[46]>2||!(s.enabled&module_cops)||s.count<2||s.checkpoint||s.lap||s.laps||s.finish_ms||s.elapsed_ms>90000||s.point_kind==1):b[46]!=0)||
    (!s.job_active&&!s.zombie_active&&!s.vip_active&&!s.cops_active&&(s.race_active?(!s.laps||(s.trial_active?(!(s.enabled&module_trial)||s.count!=1):((s.enabled&(module_party|module_race))!=(module_party|module_race)))):(s.checkpoint||s.lap||s.laps||s.finish_ms||s.elapsed_ms)))||
    (s.trial_active&&!s.joined&&(s.checkpoint||s.lap||s.finish_ms))||
    (s.point_kind==1&&(!s.race_active||!s.joined||s.finish_ms))||(s.point_kind==2&&!(s.enabled&module_gps)))return false;
 s.point={unbits(module_get32(b+48)),unbits(module_get32(b+52)),unbits(module_get32(b+56))};
 if(!valid_module_point(s.point)||(!s.point_kind&&(s.point.x||s.point.y||s.point.z)))return false;
 uint64_t prior=0;unsigned police=0,runners=0,vips=0,escorts=0,zhosts=0;uint8_t vipCheckpoint=0,vipLap=0;uint32_t vipFinish=0;for(size_t i=0;i<4;++i){const auto* a=b+64+i*16;if(i>=s.count){for(size_t j=0;j<16;++j)if(a[j])return false;continue;}
  auto& r=s.standings[i];r={get64(a),a[8],a[9],module_get32(a+12),a[10],a[11]!=0};
  if(!r.id||r.id<=prior||a[10]>7||a[11]>1||(r.role&&!(s.enabled&(r.role<=2?module_cops:r.role<=4?module_vip:r.role<=6?module_zombie:module_jobs)))||(r.role>=5&&r.role<=6&&!s.zombie_active)||(r.role==7&&!s.job_active)||(r.captured&&(!s.cops_active||r.role!=2))||(s.cops_active&&(!r.role||r.role>2||r.lap||r.checkpoint||r.finish_ms))||r.lap>s.laps||r.checkpoint>7||r.finish_ms>600000||(!s.race_active&&(r.lap||r.checkpoint||r.finish_ms)))return false;
  if(s.trial_active&&(r.id!=s.host||(s.joined&&(r.lap!=s.lap||r.checkpoint!=s.checkpoint||r.finish_ms!=s.finish_ms))))return false;
  if(r.role==1)++police;else if(r.role==2)++runners;else if(r.role==3)++vips;else if(r.role==4)++escorts;
  if(s.job_active&&(r.role!=7||r.lap||r.checkpoint||r.finish_ms||r.captured))return false;
  if(s.zombie_active){if(r.role<5||r.role>6||(r.role==5)!=(r.id==s.host)||r.lap||r.checkpoint||r.finish_ms||r.captured)return false;if(r.role==5)++zhosts;}
  if(s.vip_active){if(r.role<3||(r.role==3)!=(r.id==s.host)||s.vip_won!=(r.lap==1&&r.finish_ms>0))return false;
   if(i==0){vipCheckpoint=r.checkpoint;vipLap=r.lap;vipFinish=r.finish_ms;}
   else if(vipCheckpoint!=r.checkpoint||vipLap!=r.lap||vipFinish!=r.finish_ms)return false;
   if(s.joined&&(s.checkpoint!=r.checkpoint||s.lap!=r.lap||s.finish_ms!=r.finish_ms))return false;
  }
  prior=r.id;
 }if(s.zombie_active&&zhosts!=1)return false;if(s.cops_active&&(!police||!runners||(s.joined&&(!s.role||s.role>2))))return false;if(s.vip_active&&(vips!=1||!escorts||(s.joined&&s.role<3)))return false;out=s;return true;
}
inline bool accept_module_state(ModuleState& current,ModuleState next,HostStoryState host,Clock::time_point now){
 if(next.host!=host.id||next.epoch!=host.epoch||(host.active&&(next.race_active||next.enabled||next.joined)))return false;
 if(current.host==next.host&&current.epoch==next.epoch&&current.seen!=Clock::time_point{}&&
   (int32_t(next.revision-current.revision)<0||(next.revision==current.revision&&next.elapsed_ms<current.elapsed_ms)))return false;
 next.seen=now;current=next;return true;
}

// LLA1: host-controlled per-player trainer grants, trusted LAN only.
// No arbitrary code/action is transported and legacy/missing state grants nothing.
inline constexpr size_t acl_wire_size=128;
inline constexpr uint16_t aclHeal=1,aclVehicle=2,aclUnarmed=4,aclAll=7;
enum class ACLCommand:uint8_t { Poll=0,SetDefault=1,SetPlayer=2,ClearPlayer=3 };
struct ACLRow{uint64_t id=0;uint16_t configured=0,effective=0;bool override_set=false;};
struct ACLState{
 uint16_t supported=0,default_rights=0,rights=0;uint64_t host=0,recipient=0;uint32_t epoch=0,revision=0;bool suspended=true;
 uint8_t count=0;std::array<ACLRow,4> rows{};Clock::time_point seen{};
};
inline bool acl_request(ModulePacket& out,uint64_t id,uint32_t seq,uint32_t epoch,ACLCommand cmd,uint16_t mask,uint64_t target){
 if(!id||!seq||uint8_t(cmd)>3||(mask&~aclAll))return false;
 if(cmd==ACLCommand::Poll){if(mask||target)return false;}
 else if(!epoch||(cmd==ACLCommand::SetDefault?target!=0:target==0)||(cmd==ACLCommand::ClearPlayer&&mask))return false;
 out={};std::memcpy(out.data(),"LLA1UP00",8);out[8]=1;out[9]=uint8_t(cmd);put16(out.data()+10,mask);put64(out.data()+12,id);module_put32(out.data()+20,seq);module_put32(out.data()+24,epoch);put64(out.data()+28,target);return true;
}
inline bool parse_acl_state(const uint8_t* b,size_t n,ACLState& out){
 if(n!=acl_wire_size||std::memcmp(b,"LLA1DN00",8)||b[8]!=1||b[9]>1||b[40]>4)return false;
 for(size_t i=41;i<64;i++)if(b[i])return false;
 ACLState s{};s.suspended=b[9]!=0;s.supported=get16(b+10);s.default_rights=get16(b+12);s.rights=get16(b+14);s.host=get64(b+16);s.epoch=module_get32(b+24);s.revision=module_get32(b+28);s.recipient=get64(b+32);s.count=b[40];
 if(!s.recipient||(s.host&&(!s.epoch||!s.revision))||(s.supported&~aclAll)||(s.default_rights&~s.supported)||(s.rights&~s.supported)||(s.suspended&&s.rights)||(!s.host&&(!s.suspended||s.default_rights||s.rights)))return false;
 uint64_t prior=0;bool matched=false;
 for(size_t i=0;i<4;i++){const auto* a=b+64+i*16;if(i>=s.count){for(size_t j=0;j<16;j++)if(a[j])return false;continue;}
  auto& r=s.rows[i];r={get64(a),get16(a+8),get16(a+10),a[12]!=0};
  if(!r.id||r.id<=prior||(r.configured&~s.supported)||(r.effective&~s.supported)||a[12]>1||a[13]||a[14]||a[15]||(!r.override_set&&r.configured!=s.default_rights)||r.effective!=(s.suspended?0:r.configured))return false;
  if(r.id==s.recipient){if(r.effective!=s.rights)return false;matched=true;}prior=r.id;
 }if(!matched)return false;
 out=s;return true;
}
inline bool accept_acl_state(ACLState& current,ACLState next,HostStoryState host,uint64_t self,Clock::time_point now){
 if(next.recipient!=self||next.host!=host.id||next.epoch!=host.epoch||(host.active&&!next.suspended))return false;
 if(current.host==next.host&&current.epoch==next.epoch&&current.seen!=Clock::time_point{}){
  const auto delta=int32_t(next.revision-current.revision);
  if(delta<0)return false;
  if(!delta){
   // A heartbeat may add/remove a roster member without changing the ACL,
   // but it must never change permission policy at the same revision.
   if(current.supported!=next.supported||current.default_rights!=next.default_rights||current.rights!=next.rights||current.suspended!=next.suspended)return false;
   for(size_t i=0;i<current.count;i++)for(size_t j=0;j<next.count;j++){
    const auto& a=current.rows[i];const auto& b=next.rows[j];
    if(a.id==b.id&&(a.configured!=b.configured||a.effective!=b.effective||a.override_set!=b.override_set))return false;
   }
  }
 }
 next.seen=now;current=next;return true;
}

// Host controls are read-modify-write operations against a relay snapshot.
// A successful UDP send is not confirmation: wait for authoritative state
// before composing another full-mask update from it. Polls remain independent.
enum class ACLWriteStatus:uint8_t {Idle,Pending,Confirmed,Unconfirmed};
inline bool acl_matches_write(const ACLState& state,ACLCommand command,uint16_t mask,uint64_t target){
 if(command==ACLCommand::SetDefault)return state.default_rights==mask;
 for(size_t i=0;i<state.count;i++)if(state.rows[i].id==target){const auto& row=state.rows[i];
  return command==ACLCommand::ClearPlayer?!row.override_set:(row.override_set&&row.configured==mask);
 }
 return false;
}
struct ACLWrite {
 ACLWriteStatus result=ACLWriteStatus::Idle;
 uint64_t host=0,target=0;uint32_t epoch=0,base_revision=0;uint16_t mask=0;
 ACLCommand command=ACLCommand::Poll;Clock::time_point sent{};
 ACLWriteStatus status(const HostStoryState& h,uint64_t self,Clock::time_point now)const{
  if(result==ACLWriteStatus::Idle)return result;
  if(!self||host!=self||host!=h.id||epoch!=h.epoch)
   return result==ACLWriteStatus::Confirmed?ACLWriteStatus::Idle:ACLWriteStatus::Unconfirmed;
  if(result==ACLWriteStatus::Pending&&(now<sent||now-sent>=std::chrono::seconds(2)))return ACLWriteStatus::Unconfirmed;
  return result;
 }
 bool allows_edits(const HostStoryState& h,uint64_t self,Clock::time_point now)const{
  const auto current=status(h,self,now);
  return current==ACLWriteStatus::Idle||current==ACLWriteStatus::Confirmed;
 }
 void begin(const HostStoryState& h,uint32_t revision,ACLCommand cmd,uint16_t value,uint64_t id,Clock::time_point now){
  result=ACLWriteStatus::Pending;host=h.id;epoch=h.epoch;base_revision=revision;command=cmd;mask=value;target=id;sent=now;
 }
 void observe(const ACLState& state,const HostStoryState& h,uint64_t self,Clock::time_point now){
  if(result!=ACLWriteStatus::Pending&&result!=ACLWriteStatus::Unconfirmed)return;
  // A strict newer relay story epoch makes the old mutation permanently
  // ineligible. Only a fresh matching ACL snapshot for this same live
  // host may retire the obsolete write; it is not a confirmation of it.
  // A timeout, authority gap or same-epoch heartbeat still fails closed.
  if(self&&host==self&&h.id==self&&state.host==self&&state.recipient==self&&
     state.epoch==h.epoch&&state.supported&&now>=sent&&
     int32_t(h.epoch-epoch)>0&&int32_t(state.revision-base_revision)>0){*this={};return;}
  if(!self||host!=self||host!=h.id||epoch!=h.epoch||now<sent){result=ACLWriteStatus::Unconfirmed;return;}
  if(status(h,self,now)==ACLWriteStatus::Unconfirmed)result=ACLWriteStatus::Unconfirmed;
  if(state.host!=host||state.epoch!=epoch||state.recipient!=self)return;
  // A queued heartbeat can arrive much later and refresh seen without
  // witnessing a mutation. Require a newer authoritative revision and the
  // requested result before unlocking. A timeout is not write permission.
  if(int32_t(state.revision-base_revision)>0&&acl_matches_write(state,command,mask,target))
   result=ACLWriteStatus::Confirmed;
 }
};

 // LLS8: explicit script-selected objective actors, not ambient scans or script
 // execution. Entity handles stay local; a bounded serial identifies the replica.
 inline constexpr size_t mission_actor_header=28,mission_actor_record=32,mission_actor_cap=6;
 inline constexpr uint8_t ActorPed=1,ActorCar=2,ActorAlive=1,ActorVisual=2,ActorCombat=4;
 inline bool mission_combat_enabled(){const char* v=std::getenv("LLMP_SYNC_MISSION_COMBAT");return v&&std::string_view(v)=="1";}
 inline bool host_story_guard_enabled(){
  if(mission_results_enabled())return true;const char* v=std::getenv("LLMP_HOST_STORY_GUARD");return v&&std::string_view(v)=="1";
 }
 inline bool mission_actors_enabled(){const char* v=std::getenv("LLMP_SYNC_MISSION_ACTORS");return mission_combat_enabled()||(v&&std::string_view(v)=="1");}
 // The menu's explicit leave clears protection. While a session is selected,
 // a missing/stale authority is never permission to start a second story.
 class GuestMissionGate {
  bool block_=false,guest_=false,available_=false,launch_available_=false,conflict_=false;
 public:
  void set_available(bool available){available_=available;}
  void set_launch_available(bool available){launch_available_=available;}
  void frame(bool enabled,bool joined,bool connected,uint64_t own,const HostStoryState& h){
   if(!enabled||!joined)conflict_=false;
   guest_=enabled&&joined&&connected&&own&&h.id&&h.id!=own;
   block_=enabled&&joined&&(!connected||!own||h.id!=own);
  }
  bool block(std::string_view script)const{return available_&&block_&&script_name_equal(script,"main");}
  void observed_launch(std::string_view caller,std::string_view target,uint32_t thread){
   if(launch_available_&&block_&&thread&&script_name_equal(caller,"main")&&mission_script_id(target))conflict_=true;
  }
  bool independent_story_conflict()const{return conflict_;}
  bool confirmed_guest()const{return available_&&launch_available_&&guest_&&!conflict_;}
 };
 inline GuestMissionGate& guest_mission_gate(){static GuestMissionGate v;return v;}
 inline void observe_main_mission_launch(std::string_view caller,std::string_view target,uint32_t thread,Clock::time_point now){
  if(mission_observation().launched(caller,target,thread,now))guest_mission_gate().observed_launch(caller,target,thread);
 }

 struct MissionActor {uint32_t serial=0,model=0;uint8_t kind=0,flags=0,candidate=0;uint16_t health=0;Pose pose{};};
 inline bool valid_mission_actor(const MissionActor& a){return a.serial&&a.model&&(a.kind==ActorPed||a.kind==ActorCar)&&a.candidate&&a.candidate<=mission_script_names.size()&&
  !(a.flags&~(ActorAlive|ActorVisual|ActorCombat))&&(!(a.flags&ActorVisual)||(a.flags&ActorAlive))&&
 (!(a.flags&ActorCombat)||(a.kind==ActorPed&&(a.flags&(ActorAlive|ActorVisual))==(ActorAlive|ActorVisual)))&&valid(a.pose)&&!a.pose.car;}
 struct MissionActorSnapshot {uint64_t id=0;uint32_t epoch=0,revision=0;std::vector<MissionActor> actors;Clock::time_point seen{};};
 // LLS3 and LLS8 are independent snapshots. Once a host has actually
 // published a candidate (nonzero relay revision), do not expose actors
 // from a different/unknown/expired candidate in the same story epoch.
 // Preserve the LLS8 revision watermark when retiring visual records.
 inline void reconcile_mission_actor_candidate(MissionActorSnapshot& actors,const HostMissionCandidate& candidate,Clock::time_point now){
  if(!candidate.seq||candidate.id!=actors.id||candidate.epoch!=actors.epoch)return;
  const bool fresh=candidate.seen!=Clock::time_point{}&&now>=candidate.seen&&now-candidate.seen<std::chrono::seconds(3);
  auto& records=actors.actors;
  records.erase(std::remove_if(records.begin(),records.end(),[&](const MissionActor& actor){return !fresh||!candidate.candidate||actor.candidate!=candidate.candidate;}),records.end());
 }
 inline void actor_put32(uint8_t* b,uint32_t v){for(int i=0;i<4;i++)b[i]=uint8_t(v>>(24-8*i));}
 inline uint32_t actor_get32(const uint8_t* b){uint32_t v=0;for(int i=0;i<4;i++)v=(v<<8)|b[i];return v;}
 inline std::vector<uint8_t> mission_actor_packet(uint64_t id,uint32_t epoch,uint32_t seq,const std::vector<MissionActor>& actors){
  if(actors.size()>mission_actor_cap)return {};
  std::vector<uint8_t> b(mission_actor_header+actors.size()*mission_actor_record);
  std::memcpy(b.data(),"LLS8UP00",8);put64(b.data()+8,id);actor_put32(b.data()+16,epoch);actor_put32(b.data()+20,seq);b[24]=uint8_t(actors.size());
  for(size_t i=0;i<actors.size();++i){const auto& a=actors[i];if(!valid_mission_actor(a))return {};
   auto* d=b.data()+mission_actor_header+i*mission_actor_record;actor_put32(d,a.serial);d[4]=a.kind;d[5]=a.flags;d[6]=a.candidate;
   actor_put32(d+8,a.model);put16(d+12,a.health);actor_put32(d+16,fbits(a.pose.x));actor_put32(d+20,fbits(a.pose.y));actor_put32(d+24,fbits(a.pose.z));actor_put32(d+28,fbits(a.pose.h));
  }
  return b;
 }
 inline bool parse_mission_actor_snapshot(const uint8_t* b,size_t n,MissionActorSnapshot& v){
  if(n<mission_actor_header||std::memcmp(b,"LLS8DN00",8)||b[24]>mission_actor_cap||b[25]||b[26]||b[27]||n!=mission_actor_header+b[24]*mission_actor_record)return false;
  v={};v.id=get64(b+8);v.epoch=actor_get32(b+16);v.revision=actor_get32(b+20);
  if(!v.id||!v.epoch||(!v.revision&&b[24]))return false;
  for(size_t i=0;i<b[24];++i){const auto* d=b+mission_actor_header+i*mission_actor_record;MissionActor a{};
   a.serial=actor_get32(d);a.kind=d[4];a.flags=d[5];a.candidate=d[6];a.model=actor_get32(d+8);a.health=get16(d+12);
   a.pose={unbits(actor_get32(d+16)),unbits(actor_get32(d+20)),unbits(actor_get32(d+24)),unbits(actor_get32(d+28))};
   if(d[7]||d[14]||d[15]||!valid_mission_actor(a)||std::any_of(v.actors.begin(),v.actors.end(),[&](const auto& x){return x.serial==a.serial;}))return false;
   v.actors.push_back(a);
  }
  return true;
 }
 inline bool accept_mission_actors(MissionActorSnapshot& current,MissionActorSnapshot next,const HostStoryState& h,Clock::time_point now){
  if(!h.active||h.id!=next.id||h.epoch!=next.epoch)return false;
  if(current.id==next.id&&current.epoch==next.epoch&&current.seen!=Clock::time_point{}&&int32_t(next.revision-current.revision)<=0)return false;
  next.seen=now;current=std::move(next);return true;
 }
 struct MissionActorRef {uint32_t serial=0,entity=0,blip=0;uint8_t kind=0,candidate=0;};
 class MissionActorObservation {
  uint64_t owner_=0;uint32_t epoch_=0,serial_=0;bool was_active_=false;
  std::vector<MissionActorRef> refs_;
 public:
  void frame(uint64_t own,const HostStoryState& h,bool connected,bool local_active){
   if(!connected||!own||h.id!=own){*this={};return;}
   if(owner_!=own){*this={};owner_=own;}
   if(!local_active||(was_active_&&h.epoch!=epoch_))refs_.clear();
   epoch_=h.epoch;was_active_=h.active;
  }
  void observe(std::string_view script,uint8_t kind,uint32_t entity,uint32_t blip){
   if(!owner_||!entity||!blip||(kind!=ActorPed&&kind!=ActorCar)||script.empty()||script.size()>23)return;
   std::string folded(script);for(char& c:folded)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
   uint8_t candidate=0;for(size_t i=0;i<mission_script_names.size();++i)if(folded==mission_script_names[i])candidate=uint8_t(i+1);
   if(!candidate)return;
   for(auto& r:refs_)if(r.entity==entity&&r.kind==kind&&r.candidate==candidate){
    // A replacement blip denotes the same still-observed objective actor.
    r.blip=blip;return;
   }
   forget(blip);
   if(refs_.size()>=mission_actor_cap)return;
   if(++serial_==0)++serial_;refs_.push_back({serial_,entity,blip,kind,candidate});
  }
  MissionActorRef reference(uint32_t serial,uint8_t candidate)const{
   if(was_active_)for(const auto& r:refs_)if(r.serial==serial&&r.candidate==candidate)return r;return {};
  }
  void forget(uint32_t blip){refs_.erase(std::remove_if(refs_.begin(),refs_.end(),[&](const auto& r){return r.blip==blip;}),refs_.end());}
  template<class Read>
  std::vector<MissionActor> snapshot(uint8_t candidate,Read read){
   std::vector<MissionActor> out;
   if(!candidate||!was_active_)return out;
   for(auto it=refs_.begin();it!=refs_.end();){
    if(it->candidate!=candidate){++it;continue;}
    MissionActor a{};a.serial=it->serial;a.kind=it->kind;a.candidate=it->candidate;
    if(!read(*it,a)||!valid_mission_actor(a)){it=refs_.erase(it);continue;}
    out.push_back(a);++it;
   }
   return out;
  }
 };
 inline MissionActorObservation& mission_actor_observation(){static MissionActorObservation o;return o;}
 // Only actors created by this tracker are moved/released. No local NPC/car
 // adoption, and bounded request cadence; a stale frame retires visuals.
 class MissionActorReplicas {
  struct Replica {uint32_t handle=0,model=0;uint8_t kind=0;bool pending=false,retired=false,combat=false;uint16_t baseline=0;Clock::time_point moved{};};
  uint64_t authority_=0;uint32_t epoch_=0;Clock::time_point attempt_{};
  std::unordered_map<uint32_t,Replica> replicas_;
 public:
  template<class Create,class Usable,class Move,class Release,class ReleaseModel>
  void tick(bool allowed,const MissionActorSnapshot& snapshot,Pose local,Clock::time_point now,Create create,Usable usable,Move move,Release release,ReleaseModel release_model){
   auto discard=[&](Replica& r){if(r.handle)release(r.kind,r.handle,r.model);if(r.pending)release_model(r.model);r={};};
   if(!allowed||!snapshot.id||authority_!=snapshot.id||epoch_!=snapshot.epoch){
    for(auto& item:replicas_)discard(item.second);
    replicas_.clear();authority_=allowed?snapshot.id:0;epoch_=allowed?snapshot.epoch:0;
   }
   auto visible=[&](const MissionActor& a){float dx=a.pose.x-local.x,dy=a.pose.y-local.y,dz=a.pose.z-local.z;
    return (a.flags&ActorVisual)&&valid_mission_actor(a)&&valid(local)&&dx*dx+dy*dy+dz*dz<=100.f*100.f;};
   for(auto it=replicas_.begin();it!=replicas_.end();){
    auto found=std::find_if(snapshot.actors.begin(),snapshot.actors.end(),[&](const auto& a){return a.serial==it->first&&visible(a);});
    if(!allowed||found==snapshot.actors.end()){discard(it->second);it=replicas_.erase(it);}else ++it;
   }
   if(!allowed||!snapshot.id)return;
   for(const auto& a:snapshot.actors)if(visible(a)){
    if(!replicas_.contains(a.serial)&&replicas_.size()>=mission_actor_cap)continue;
    auto& r=replicas_[a.serial];const bool combat=(a.flags&ActorCombat)!=0;
    if(r.model&&(r.model!=a.model||r.kind!=a.kind||r.combat!=combat))discard(r);
    r.model=a.model;r.kind=a.kind;r.combat=combat;
    if(r.retired)continue;
    if(r.handle&&!usable(r.kind,r.handle,r.model)){discard(r);r.retired=true;continue;}
    if(!r.handle&&(attempt_==Clock::time_point{}||now-attempt_>=std::chrono::milliseconds(250))){
     attempt_=now;r.handle=create(a,r.pending);
     if(r.handle){release_model(a.model);r.pending=false;}
     if(r.handle&&!usable(r.kind,r.handle,r.model)){discard(r);r.retired=true;continue;}
    }
    if(r.handle&&(r.moved==Clock::time_point{}||now-r.moved>=std::chrono::milliseconds(100))){move(r.handle,a);r.moved=now;}
   }
  }
  template<class Inspect>
  void inspect_combat(const MissionActorSnapshot& snapshot,Inspect inspect){
   if(snapshot.id!=authority_||snapshot.epoch!=epoch_)return;
   for(const auto& a:snapshot.actors)if(a.flags&ActorCombat){
    auto it=replicas_.find(a.serial);if(it==replicas_.end())continue;auto& r=it->second;
    if(r.handle&&r.combat&&!r.retired&&r.kind==ActorPed&&r.model==a.model)inspect(r.handle,a,r.baseline);
   }
  }
 };


 // Guest hit observations use one outstanding event, retried until receipt.
 // The host processes each sender/attempt sequence at most once.
 inline constexpr size_t mission_hit_size=40;
 inline constexpr uint8_t mission_hit_max=40;
 struct MissionHit {uint64_t sender=0,host=0;uint32_t epoch=0,seq=0,serial=0;uint8_t damage=0,candidate=0;Clock::time_point seen{};};
 inline bool valid_mission_hit(const MissionHit& h){return h.sender&&h.host&&h.sender!=h.host&&h.epoch&&h.seq&&h.serial&&h.damage&&h.damage<=mission_hit_max&&h.candidate&&h.candidate<=mission_script_names.size();}
 inline std::array<uint8_t,mission_hit_size> mission_hit_packet(std::string_view magic,const MissionHit& h){
  std::array<uint8_t,mission_hit_size> b{};if(magic.size()!=8)return b;std::memcpy(b.data(),magic.data(),8);put64(b.data()+8,h.sender);put64(b.data()+16,h.host);
  actor_put32(b.data()+24,h.epoch);actor_put32(b.data()+28,h.seq);actor_put32(b.data()+32,h.serial);b[36]=h.damage;b[37]=h.candidate;return b;
 }
 inline bool parse_mission_hit(const uint8_t* b,size_t n,std::string_view magic,MissionHit& h){
  if(n!=mission_hit_size||magic.size()!=8||std::memcmp(b,magic.data(),8)||b[38]||b[39])return false;
  h={get64(b+8),get64(b+16),actor_get32(b+24),actor_get32(b+28),actor_get32(b+32),b[36],b[37],{}};
  return valid_mission_hit(h);
 }
 inline bool same_mission_hit(const MissionHit& a,const MissionHit& b){return a.sender==b.sender&&a.host==b.host&&a.epoch==b.epoch&&a.seq==b.seq&&a.serial==b.serial&&a.damage==b.damage&&a.candidate==b.candidate;}
 inline uint8_t observed_mission_hit(uint16_t baseline,uint16_t health,bool caused_by_player){
  return caused_by_player&&baseline&&health<baseline?uint8_t(std::min<unsigned>(baseline-health,mission_hit_max)):0;
 }
 inline bool hit_near_actor(Pose peer,Pose actor){if(!valid(peer)||!valid(actor)||peer.car)return false;const float dx=peer.x-actor.x,dy=peer.y-actor.y,dz=peer.z-actor.z;return dx*dx+dy*dy+dz*dz<=40.f*40.f;}

inline bool scene_camera_enabled(){const char* v=std::getenv("LLMP_SYNC_SCENE_CAMERA");return v&&std::strcmp(v,"1")==0;}
struct SceneCamera {uint64_t id=0;uint32_t epoch=0,seq=0;uint8_t candidate=0;std::array<float,7> pose{};Clock::time_point seen{};};
inline bool valid_scene_camera(const SceneCamera& c){
 if(!c.candidate)return std::all_of(c.pose.begin(),c.pose.end(),[](float f){return f==0.f;});
 if(c.candidate>mission_script_names.size())return false;
 for(size_t i=0;i<7;++i)if(!std::isfinite(c.pose[i])||(i<3&&std::abs(c.pose[i])>10000.f)||(i>=3&&i<6&&std::abs(c.pose[i])>360.f))return false;
 return c.pose[6]>=5.f&&c.pose[6]<=120.f;
}
inline constexpr size_t scene_camera_size=56;
inline std::array<uint8_t,scene_camera_size> scene_camera_packet(std::string_view magic,SceneCamera c){
 std::array<uint8_t,scene_camera_size> b{};std::memcpy(b.data(),magic.data(),8);put64(b.data()+8,c.id);actor_put32(b.data()+16,c.epoch);actor_put32(b.data()+20,c.seq);
 b[24]=c.candidate;for(size_t i=0;i<7;++i)actor_put32(b.data()+28+4*i,fbits(c.pose[i]));return b;
}
inline bool parse_scene_camera(const uint8_t* b,size_t n,std::string_view magic,SceneCamera& c){
 if(n!=scene_camera_size||std::memcmp(b,magic.data(),8)||b[25]||b[26]||b[27])return false;
 c={get64(b+8),actor_get32(b+16),actor_get32(b+20),b[24],{},{}};
 for(size_t i=0;i<7;++i)c.pose[i]=unbits(actor_get32(b+28+4*i));
 return c.id&&c.epoch&&c.seq&&valid_scene_camera(c);
}
inline bool accept_scene_camera(SceneCamera& current,SceneCamera next,const HostStoryState& h,Clock::time_point now){
 if(!h.id||!h.active||h.id!=next.id||h.epoch!=next.epoch||!valid_scene_camera(next))return false;
 if(current.id==next.id&&current.epoch==next.epoch&&int32_t(next.seq-current.seq)<=0)return false;
 next.seen=now;current=next;return true;
}
class SceneCameraObservation {
 bool hooks_=false,scripted_=false;uint32_t cam_=0;uint8_t candidate_=0,script_owner_=0;
 static uint8_t candidate(std::string_view name){return mission_script_id(name);}
public:
 void available(bool b){hooks_=b;}
 bool available()const{return hooks_;}
 bool local_scene()const{return scripted_;}
 void active(std::string_view script,uint32_t h,bool on){if(on){cam_=h;candidate_=candidate(script);}else if(cam_==h){cam_=0;candidate_=0;}}
 void scripted(std::string_view script,bool on){scripted_=on;script_owner_=on?candidate(script):0;if(!on){cam_=0;candidate_=0;}}
 void destroyed(uint32_t h){if(cam_==h){cam_=0;candidate_=0;}}
 uint32_t camera(uint8_t current)const{return hooks_&&scripted_&&candidate_&&candidate_==script_owner_&&candidate_==current?cam_:0;}
};
inline SceneCameraObservation& scene_camera_observation(){static SceneCameraObservation state;return state;}
class SceneCameraSpectator {
 uint32_t own_camera_=0;uint64_t host_=0;uint32_t epoch_=0;Clock::time_point began_{};bool spent_=false;
public:
 template<class Exists,class Create,class Apply,class Release>
 void tick(bool allowed,bool local_scene,const SceneCamera& sample,Pose local,Clock::time_point now,Exists exists,Create create,Apply apply,Release release){
  const auto dx=sample.pose[0]-local.x,dy=sample.pose[1]-local.y,dz=sample.pose[2]-local.z;
  const bool fresh=sample.id&&sample.candidate&&valid_scene_camera(sample)&&now>=sample.seen&&now-sample.seen<std::chrono::milliseconds(750);
  const bool nearby=valid(local)&&std::isfinite(dx*dx+dy*dy+dz*dz)&&dx*dx+dy*dy+dz*dz<=6400.f;
  if(sample.id!=host_||sample.epoch!=epoch_){host_=sample.id;epoch_=sample.epoch;began_={};spent_=false;allowed=false;}
  if(!fresh){began_={};spent_=false;}
  if(began_!=Clock::time_point{}&&now-began_>=std::chrono::seconds(60))spent_=true;
  if(!allowed||local_scene||!fresh||!nearby||spent_){
   if(own_camera_){if(exists(own_camera_))release(own_camera_,!local_scene);own_camera_=0;}return;
  }
  if(own_camera_&&!exists(own_camera_)){own_camera_=0;spent_=true;return;}
  if(!own_camera_){own_camera_=create(sample);if(!own_camera_){spent_=true;return;}began_=now;}
  apply(own_camera_,sample);
 }
};
inline SceneCameraSpectator& scene_camera_spectator(){static SceneCameraSpectator state;return state;}

// LLK1: one-shot removal from current LAN session; no bans or account identity.
constexpr size_t kick_wire_size=40;
struct KickPacket {uint8_t kind=0;uint64_t host=0,target=0;uint32_t sequence=0,epoch=0;};
inline bool valid_kick(const KickPacket& k){return k.kind>=1&&k.kind<=3&&k.host&&k.target&&k.host!=k.target&&k.sequence&&k.epoch;}
inline std::array<uint8_t,kick_wire_size> kick_packet(const KickPacket& k){std::array<uint8_t,kick_wire_size>b{};if(!valid_kick(k))return b;std::memcpy(b.data(),k.kind==1?"LLK1UP00":"LLK1DN00",8);b[8]=1;b[9]=k.kind;put64(b.data()+12,k.host);module_put32(b.data()+20,k.sequence);module_put32(b.data()+24,k.epoch);put64(b.data()+28,k.target);return b;}
inline bool parse_kick_notice(const uint8_t* b,size_t n,KickPacket& out){if(!b||n!=kick_wire_size||std::memcmp(b,"LLK1DN00",8)||b[8]!=1||b[9]<2||b[9]>3||b[10]||b[11]||b[36]||b[37]||b[38]||b[39])return false;KickPacket k{b[9],get64(b+12),get64(b+28),module_get32(b+20),module_get32(b+24)};if(!valid_kick(k))return false;out=k;return true;}
class Client {
 Socket fd=invalid;uint64_t own=0;
 llmp_chat::Session chat_;
 llmp_social::Session social_;
#ifdef _WIN32
 bool winsock=false;
#endif
 uint32_t seq=0,ack_seq=0,world_seq=0,story_seq=0;Clock::time_point sent{},attempt{},ack{},world_sent{},nickname_sent{},mission_sent{},waypoint_sent{},environment_sent{};
 std::string nickname_=configured_nickname();
 std::unordered_map<uint64_t,WorldEntity> world_map;
 WorldChunkWindow snapshot_window;
 HostStoryState host_story{};StorySampleQueue story_samples_{};RelayIncarnation relay_incarnation_{};
 HostMissionCandidate host_mission_candidate{};uint32_t mission_seq=0;
 HostMissionCue host_mission_cue{};uint32_t cue_seq=0;Clock::time_point cue_sent{};
 HostWaypoint host_waypoint{};uint32_t waypoint_seq=0;
 ModuleState modules_{};uint32_t modules_seq=0;Clock::time_point modules_sent{};
 bool kicked_=false;KickPacket kick_pending_{},kick_confirmed_{};Clock::time_point kick_sent_{},kick_confirmed_at_{};uint32_t kick_sequence_=0;
 ACLState acl_{};ACLWrite acl_write_{};uint32_t acl_seq=0;Clock::time_point acl_sent{};
 MissionResult host_result{};Clock::time_point result_sent{};
 MissionActorSnapshot host_actors{};uint32_t actors_seq=0;Clock::time_point actors_sent{};
 MissionHit outgoing_hit{},incoming_hit{};uint64_t hit_host=0;uint32_t hit_epoch=0,hit_seq=0;
 Clock::time_point hit_sent{},hit_poll{};std::unordered_map<uint64_t,uint32_t> hit_watermark;
 void reset_hits(){outgoing_hit={};incoming_hit={};hit_host=0;hit_epoch=hit_seq=0;hit_sent=hit_poll={};hit_watermark.clear();}
 bool sync_hits(const HostStoryState& h){if(!h.id)return false;if(!h.active){reset_hits();return false;}
  if(hit_host!=h.id||hit_epoch!=h.epoch){reset_hits();hit_host=h.id;hit_epoch=h.epoch;}return true;}
 void send_hit_packet(std::string_view magic,const MissionHit& h){auto b=mission_hit_packet(magic,h);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);}
 SceneCamera host_scene_camera{};uint32_t scene_camera_seq=0;Clock::time_point scene_camera_sent{};
 HostMissionRoute host_route{};uint32_t route_seq=0;Clock::time_point route_sent{};
 EnvironmentState host_environment{};uint32_t environment_seq=0;bool environment_published=false;
 struct LocalTrack {uint64_t id=0;uint8_t kind=0,missed=0;uint32_t handle=0;bool seen=false;WorldEntity last{};};
 std::unordered_map<uint64_t,LocalTrack> local_tracks;
 uint32_t local_entity_sequence=1;
 struct Sent {uint32_t seq=0;Clock::time_point at{};};
 std::array<Sent,64> history{};
 int rtt=-1;
 public:
 std::array<Remote,3> peers{};
 std::vector<WorldEntity> world_entities;
 Pose acknowledged{};Clock::time_point acknowledged_at{};
 uint64_t identity()const{return own;}
 int ping_ms()const{return rtt;}
 bool can_publish_ambient()const{return ambient_publish_authorized(own,host_story);}
 HostStoryState story(Clock::time_point now)const{return host_story.seen!=Clock::time_point{}&&now>=host_story.seen&&now-host_story.seen<std::chrono::seconds(3)?host_story:HostStoryState{};}
 bool terminal_attempt(Clock::time_point now)const{
  const auto h=story(now);return h.active&&h.id&&((host_result.id==h.id&&host_result.epoch==h.epoch&&host_result.status!=0)||(h.id==own&&mission_result_observation().terminal(h)));
 }
 void send_story_sample(bool active,Clock::time_point now){
  bool sample=false;if(fd==invalid||!own||!connected(now)||!story_samples_.next(own,story(now),active,now,sample))return;
  auto b=story_sample_sequenced(own,sample,++story_seq);
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))relay_incarnation_.sent(story_seq,now);
  auto legacy=story_sample(own,sample);(void)send(fd,reinterpret_cast<const char*>(legacy.data()),static_cast<int>(legacy.size()),0);
 }
 uint8_t observed_host_mission(Clock::time_point now)const {
  const auto current=story(now);const auto& m=host_mission_candidate;
  return current.active&&current.id&&m.id==current.id&&m.epoch==current.epoch&&m.seen!=Clock::time_point{}&&now>=m.seen&&now-m.seen<std::chrono::seconds(3)?m.candidate:0;
 }
 void send_mission_candidate(uint8_t candidate,Clock::time_point now){
  const auto current=story(now);
  if(fd==invalid||!own||!connected(now)||!current.id||!current.active||(mission_sent!=Clock::time_point{}&&now-mission_sent<std::chrono::milliseconds(500)))return;
  auto b=mission_candidate_packet(own,current.epoch,++mission_seq,current.id==own?candidate:0);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);mission_sent=now;
 }
 uint8_t observed_host_mission_cue(Clock::time_point now) const {return current_mission_cue(host_mission_cue,story(now),now);}
 void send_mission_cue(MissionCue cue,Clock::time_point now){
  const auto current=story(now);
  if(fd==invalid||!own||!connected(now)||!current.id||(cue_sent!=Clock::time_point{}&&now-cue_sent<std::chrono::milliseconds(500)))return;
  auto b=mission_cue_packet(own,current.epoch,++cue_seq,current.id==own?cue_wire_value(cue):0);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);cue_sent=now;
 }
 EnvironmentState environment(Clock::time_point now)const{
  const auto current=story(now);const auto& v=host_environment;
  return !current.active&&current.id&&v.id==current.id&&v.epoch==current.epoch&&v.seen!=Clock::time_point{}&&now>=v.seen&&now-v.seen<std::chrono::seconds(3)?v:EnvironmentState{};
 }
 bool environment_due(Clock::time_point now)const{return environment_sent==Clock::time_point{}||now-environment_sent>=std::chrono::milliseconds(750);}
 // Preserve the receive watermark while discarding unsafe cached samples.
 void suspend_environment(){host_environment.present=false;host_environment.hour=host_environment.minute=host_environment.weather=0;}
 void withdraw_environment(Clock::time_point now){suspend_environment();const auto h=story(now);if(h.id==own&&own&&!h.active&&(environment_published||environment_due(now)))send_environment(false,0,0,0,now);}
 void send_environment(bool present,unsigned h,unsigned m,unsigned w,Clock::time_point now){
  const auto current=story(now);
  if(fd==invalid||!own||!connected(now)||!current.id||current.active){environment_published=false;return;}
  present=present&&current.id==own&&valid_environment(h,m,w);
  const bool withdrawal=environment_published&&!present&&current.id==own;
  if(!withdrawal&&!environment_due(now))return;
  auto b=environment_sample(own,current.epoch,++environment_seq,present,h,m,w);
  (void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);environment_sent=now;environment_published=present;
 }
 SceneCamera scene_camera(Clock::time_point now)const{
  const auto h=story(now);return !terminal_attempt(now)&&(h.id==own||!guest_mission_gate().independent_story_conflict())&&h.id&&h.active&&h.id==host_scene_camera.id&&h.epoch==host_scene_camera.epoch&&(!host_scene_camera.candidate||observed_host_mission(now)==host_scene_camera.candidate)&&host_scene_camera.seen!=Clock::time_point{}&&now>=host_scene_camera.seen&&now-host_scene_camera.seen<std::chrono::milliseconds(750)?host_scene_camera:SceneCamera{};
 }
 void send_scene_camera(SceneCamera sample,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||(scene_camera_sent!=Clock::time_point{}&&now-scene_camera_sent<std::chrono::milliseconds(50)))return;
  if(h.id!=own||terminal_attempt(now)||!valid_scene_camera(sample))sample={};
  if(++scene_camera_seq==0)++scene_camera_seq;sample.id=own;sample.epoch=h.epoch;sample.seq=scene_camera_seq;
  auto b=scene_camera_packet("LLSCUP01",sample);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);scene_camera_sent=now;
 }
 bool queue_mission_hit(const MissionActor& actor,uint8_t damage,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||terminal_attempt(now)||!sync_hits(h)||h.id==own||!guest_mission_gate().confirmed_guest()||
   !valid_mission_actor(actor)||!(actor.flags&ActorCombat)||!damage||damage>mission_hit_max)return false;
  if(outgoing_hit.seq&&now-outgoing_hit.seen<std::chrono::seconds(2))return false;
  if(++hit_seq==0)++hit_seq;outgoing_hit={own,h.id,h.epoch,hit_seq,actor.serial,damage,actor.candidate,now};hit_sent={};return true;
 }
 template<class Apply>
 void pump_mission_hits(Clock::time_point now,Apply apply){
  const auto h=story(now);if(terminal_attempt(now)||(h.id!=own&&guest_mission_gate().independent_story_conflict())){reset_hits();return;}if(fd==invalid||!own||!connected(now)||!sync_hits(h))return;
  if(h.id==own){
   if(incoming_hit.seq&&incoming_hit.host==own&&incoming_hit.epoch==h.epoch){
    const auto event=incoming_hit;incoming_hit={};
    auto it=hit_watermark.find(event.sender);
    if((it==hit_watermark.end()&&hit_watermark.size()<16)||(it!=hit_watermark.end()&&int32_t(event.seq-it->second)>0)){
     // Consume even an expired delivery so a duplicate cannot become a
     // new hit after the gameplay consumer resumes. Local queue lifetime
     // follows the relay's bounded two-second pending observation lifetime.
     hit_watermark[event.sender]=event.seq; // mark before the engine call
     if(event.seen!=Clock::time_point{}&&now>=event.seen&&now-event.seen<std::chrono::seconds(2))apply(event);
    }
    send_hit_packet("LLS9ACK0",event); // retry acknowledgment even when already applied/rejected
   }
   if(hit_poll==Clock::time_point{}||now-hit_poll>=std::chrono::milliseconds(100)){
    send_hit_packet("LLS9POLL",MissionHit{own,own,h.epoch,0,0,0,0,{}});hit_poll=now;
   }
  }else if(outgoing_hit.seq){
   if(now-outgoing_hit.seen>=std::chrono::seconds(2)){outgoing_hit={};return;}
   if(hit_sent==Clock::time_point{}||now-hit_sent>=std::chrono::milliseconds(150)){
    send_hit_packet("LLS9HIT0",outgoing_hit);hit_sent=now;
   }
  }
 }
 MissionActorSnapshot mission_actors(Clock::time_point now)const{
  const auto h=story(now);
  if(terminal_attempt(now)||(h.id!=own&&guest_mission_gate().independent_story_conflict())||!h.active||!h.id||host_actors.id!=h.id||host_actors.epoch!=h.epoch||host_actors.seen==Clock::time_point{}||now<host_actors.seen||now-host_actors.seen>=std::chrono::seconds(2))return {};
  auto snapshot=host_actors;reconcile_mission_actor_candidate(snapshot,host_mission_candidate,now);return snapshot;
 }
 bool actors_due(Clock::time_point now)const{return actors_sent==Clock::time_point{}||now-actors_sent>=std::chrono::milliseconds(250);}
 void send_mission_actors(const std::vector<MissionActor>& actors,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||!actors_due(now))return;
  auto b=mission_actor_packet(own,h.epoch,++actors_seq,h.id==own&&!terminal_attempt(now)?actors:std::vector<MissionActor>{});if(b.empty())return;
  (void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);actors_sent=now;
 }
 MissionResult mission_result(Clock::time_point now)const{
  const auto h=story(now);const auto& r=host_result;return !r.terminal_only&&h.id==r.id&&result_epoch_matches(h,r.epoch)&&r.seen!=Clock::time_point{}&&now>=r.seen&&now-r.seen<std::chrono::seconds(8)?r:MissionResult{};
 }
 void send_mission_result(MissionResult r,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||(result_sent!=Clock::time_point{}&&now-result_sent<std::chrono::milliseconds(500)))return;
  auto b=mission_result_packet(own,h.id==own?r:MissionResult{});(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);result_sent=now;
 }
 HostMissionRoute mission_route(Clock::time_point now)const{
  const auto h=story(now);const auto& r=host_route;
  return !terminal_attempt(now)&&(h.id==own||!guest_mission_gate().independent_story_conflict())&&h.active&&h.id&&r.id==h.id&&r.epoch==h.epoch&&r.seen!=Clock::time_point{}&&now>=r.seen&&now-r.seen<std::chrono::seconds(3)?r:HostMissionRoute{};
 }
 bool route_due(Clock::time_point now)const{return route_sent==Clock::time_point{}||now-route_sent>=std::chrono::milliseconds(500);}
 void send_mission_route(bool present,Pose p,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||!route_due(now))return;
  auto b=mission_route_sample(own,h.epoch,++route_seq,present&&h.id==own&&!terminal_attempt(now),p);
  (void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);route_sent=now;
 }
 HostWaypoint waypoint(Clock::time_point now)const {
  const auto current=story(now);return current.id&&host_waypoint.id==current.id&&host_waypoint.seen!=Clock::time_point{}&&now>=host_waypoint.seen&&now-host_waypoint.seen<std::chrono::seconds(3)?host_waypoint:HostWaypoint{};
 }
 void send_waypoint(bool present,Pose p,Clock::time_point now){
  if(fd==invalid||!own||!connected(now)||(waypoint_sent!=Clock::time_point{}&&now-waypoint_sent<std::chrono::milliseconds(500)))return;
  if(!valid(p)||story(now).id!=own)present=false;
  auto b=waypoint_sample(own,++waypoint_seq,present,p);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);waypoint_sent=now;
 }
 bool waypoint_due(Clock::time_point now)const{return waypoint_sent==Clock::time_point{}||now-waypoint_sent>=std::chrono::milliseconds(500);}
 ModuleState modules(Clock::time_point now)const {
  const auto h=story(now);const auto& m=modules_;
  return h.id&&h.id==m.host&&h.epoch==m.epoch&&!h.active&&m.seen!=Clock::time_point{}&&now>=m.seen&&now-m.seen<std::chrono::seconds(3)?m:ModuleState{};
 }
 bool send_module(ModuleCommand cmd,Clock::time_point now,uint16_t mask=0,uint8_t laps=0,const std::vector<ModulePoint>& points={}){
  const auto h=story(now);const auto m=modules(now);
  if(fd==invalid||!own||!connected(now)||!h.id||(modules_sent!=Clock::time_point{}&&now-modules_sent<std::chrono::milliseconds(100)))return false;
  if(cmd!=ModuleCommand::Poll&&(h.active||!m.supported||((cmd==ModuleCommand::Configure||cmd==ModuleCommand::StartRace||cmd==ModuleCommand::StartTrial||cmd==ModuleCommand::StartCops||cmd==ModuleCommand::StartVIP||cmd==ModuleCommand::RoleVIP||cmd==ModuleCommand::StartZombie||cmd==ModuleCommand::ZombieReport||cmd==ModuleCommand::StartJob||cmd==ModuleCommand::JobPoint||cmd==ModuleCommand::JobClear||cmd==ModuleCommand::StopRace)&&h.id!=own)))return false;
  if(mask&~m.supported||(cmd==ModuleCommand::StartTrial&&!(m.supported&module_trial))||(uint8_t(cmd)>=6&&uint8_t(cmd)<=9&&cmd!=ModuleCommand::RoleLeave&&!(m.supported&module_cops))||(uint8_t(cmd)>=10&&uint8_t(cmd)<=12&&!(m.supported&module_vip))||(uint8_t(cmd)>=13&&uint8_t(cmd)<=15&&!(m.supported&module_zombie))||(uint8_t(cmd)>=16&&!(m.supported&module_jobs))||(cmd==ModuleCommand::RoleLeave&&!(m.supported&(module_cops|module_vip))))return false;
  ModulePacket b{};uint32_t sequence=modules_seq+1;if(!sequence)sequence=1;
  if(!module_request(b,own,sequence,h.epoch,cmd,mask,laps,points))return false;
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  modules_seq=sequence;modules_sent=now;return true;
 }
 ACLState host_permissions(Clock::time_point now)const {
  const auto h=story(now);const auto& a=acl_;
  return h.id&&h.id==a.host&&h.epoch==a.epoch&&a.recipient==own&&a.seen!=Clock::time_point{}&&now>=a.seen&&now-a.seen<std::chrono::seconds(2)&&connected(now)?a:ACLState{};
 }
 uint16_t trainer_rights(Clock::time_point now)const{
  const auto h=story(now);const auto a=host_permissions(now);const auto m=modules(now);
  return h.id&&!h.active&&!a.suspended&&!m.race_active?a.rights:0;
 }
 ACLWriteStatus acl_write_status(Clock::time_point now)const{return acl_write_.status(story(now),own,now);}
 bool send_acl(ACLCommand cmd,Clock::time_point now,uint16_t mask=0,uint64_t target=0){
  const auto h=story(now);const auto a=host_permissions(now);
  if(fd==invalid||!own||!connected(now)||!h.id||(acl_sent!=Clock::time_point{}&&now-acl_sent<std::chrono::milliseconds(100)))return false;
  if(cmd!=ACLCommand::Poll){
   if(h.id!=own||!a.supported||(mask&~a.supported)||!acl_write_.allows_edits(h,own,now))return false;
   // No-op edits cannot advance the server revision and would unnecessarily
   // lock the editor. Target edits also require an authoritative roster row.
   if(acl_matches_write(a,cmd,mask,target))return false;
   if(cmd==ACLCommand::SetPlayer||cmd==ACLCommand::ClearPlayer){
    bool found=false;for(size_t i=0;i<a.count;i++)if(a.rows[i].id==target){found=true;break;}
    if(!found)return false;
   }
  }
  ModulePacket b{};uint32_t sequence=acl_seq+1;if(!sequence)sequence=1;
  if(!acl_request(b,own,sequence,h.epoch,cmd,mask,target))return false;
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  acl_seq=sequence;acl_sent=now;if(cmd!=ACLCommand::Poll)acl_write_.begin(h,a.revision,cmd,mask,target,now);return true;
 }
 bool chat_ready(Clock::time_point now)const{return fd!=invalid&&own&&connected(now)&&chat_.ready(now);}
 const llmp_social::Session& social()const{return social_;}
 bool social_live_peer(uint64_t id,Clock::time_point now)const{for(const auto& p:peers)if(p.id==id&&now-p.seen<std::chrono::seconds(3))return true;return false;}
 bool social_send(std::vector<uint8_t> b){return fd!=invalid&&!b.empty()&&send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size());}
 bool social_invite(uint64_t id,uint8_t activity,Clock::time_point now){return chat_ready(now)&&social_live_peer(id,now)&&social_send(social_.invite(id,activity,now));}
 bool social_respond(uint64_t id,uint32_t invite,uint8_t decision,Clock::time_point now){return chat_ready(now)&&social_live_peer(id,now)&&social_send(social_.respond(id,invite,decision,now));}
 bool social_stats(Clock::time_point now){return chat_ready(now)&&social_send(social_.query(own,now));}
 const std::deque<llmp_chat::Record>& chat_records()const{return chat_.records();}
 bool send_chat(std::string_view value,Clock::time_point now){
  if(!chat_ready(now)||!chat_.may_send(now,value))return false;
  const uint32_t seq=chat_.next_sequence();const auto packet=llmp_chat::make(llmp_chat::Type::Chat,own,seq,value);
  if(packet.empty()||send(fd,reinterpret_cast<const char*>(packet.data()),static_cast<int>(packet.size()),0)!=static_cast<int>(packet.size()))return false;
  chat_.sent(own,seq,std::string(value),now);return true;
 }
 bool was_kicked()const{return kicked_;}
 bool kick_confirmed(uint64_t target,Clock::time_point now)const{return kick_confirmed_.target==target&&kick_confirmed_at_!=Clock::time_point{}&&now>=kick_confirmed_at_&&now-kick_confirmed_at_<std::chrono::seconds(10);}
 bool kick_unconfirmed(uint64_t target,Clock::time_point now)const{return kick_pending_.target==target&&kick_sent_!=Clock::time_point{}&&now>=kick_sent_&&now-kick_sent_>=std::chrono::seconds(3);}
 bool send_kick(uint64_t target,uint32_t epoch,Clock::time_point now){
  const auto h=story(now);const auto a=host_permissions(now);
  if(fd==invalid||!connected(now)||!own||h.id!=own||h.epoch!=epoch||a.host!=own||!a.supported||!target||target==own||kicked_||(kick_sent_!=Clock::time_point{}&&now-kick_sent_<std::chrono::milliseconds(600)))return false;
  bool peer=false;for(const auto& p:peers)if(p.id==target&&now>=p.seen&&now-p.seen<std::chrono::seconds(2))peer=true;if(!peer)return false;
  if(!++kick_sequence_)++kick_sequence_;KickPacket k{1,own,target,kick_sequence_,epoch};const auto b=kick_packet(k);
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  kick_pending_=k;kick_sent_=now;kick_confirmed_={};kick_confirmed_at_={};return true;
 }
 bool set_nickname(const std::string& value){if(!valid_nickname(value))return false;nickname_=value;nickname_sent={};return true;}
 const std::string& nickname()const{return nickname_;}
 std::string peer_nickname(uint64_t id)const{for(const auto& p:peers)if(p.id==id&&Clock::now()-p.named_at<std::chrono::seconds(4))return p.nickname;return {};}
 void disconnect(){
  if(fd!=invalid){
   if(own&&chat_.ever_registered()){
    const auto packet=llmp_chat::make(llmp_chat::Type::Leave,own);
    if(!packet.empty())(void)send(fd,reinterpret_cast<const char*>(packet.data()),static_cast<int>(packet.size()),0);
   }
   close_socket(fd);fd=invalid;
  }
  chat_.reset();social_.reset();
  kicked_=false;kick_pending_={};kick_confirmed_={};kick_sent_=kick_confirmed_at_={};kick_sequence_=0;
  own=0;seq=ack_seq=world_seq=story_seq=0;sent=attempt=ack=world_sent=nickname_sent=mission_sent=waypoint_sent=environment_sent={};host_environment={};environment_seq=0;environment_published=false;modules_={};modules_seq=0;modules_sent={};acl_={};acl_write_={};acl_seq=0;acl_sent={};host_story={};story_samples_={};relay_incarnation_={};host_mission_candidate={};mission_seq=0;host_mission_cue={};cue_seq=0;cue_sent={};host_waypoint={};waypoint_seq=0;host_route={};route_seq=0;route_sent={};host_result={};result_sent={};host_actors={};actors_sent={};actors_seq=0;reset_hits();host_scene_camera={};scene_camera_seq=0;scene_camera_sent={};peers={};world_map.clear();snapshot_window={};world_entities.clear();local_tracks.clear();local_entity_sequence=1;acknowledged={};acknowledged_at={};history={};rtt=-1;
 }
 Client()=default;Client(const Client&)=delete;Client& operator=(const Client&)=delete;
 ~Client(){if(fd!=invalid)close_socket(fd);
#ifdef _WIN32
 if(winsock)WSACleanup();
#endif
 }
 bool open(const char* host,unsigned port){
  if(fd!=invalid)return true;
  sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(static_cast<uint16_t>(port));
  if(!host||port<1024||port>65535||inet_pton(AF_INET,host,&a.sin_addr)!=1||!local(ntohl(a.sin_addr.s_addr)))return false;
  #ifdef _WIN32
  if(!winsock){WSADATA w{};if(WSAStartup(MAKEWORD(2,2),&w)!=0)return false;winsock=true;}
#endif
  Socket s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(s==invalid)return false;
  if(!nonblocking(s)||connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))!=0){close_socket(s);return false;}
  try {std::random_device r;own=(uint64_t(r())<<32)|r();}catch(...){close_socket(s);return false;}if(!own)own=1;
  fd=s;return true;
 }
 bool connected(Clock::time_point now)const{return ack!=Clock::time_point{}&&now-ack<std::chrono::seconds(3);}
 const WorldEntity* world_entity(uint64_t entity)const{
  for(const auto& e:world_entities)if(e.id==entity)return &e;
  return nullptr;
 }
 // Do not recycle local IDs when authority is ceded; the relay may retain tombstones.
 void forget_local_entities(uint8_t kind){for(auto it=local_tracks.begin();it!=local_tracks.end();){if(it->second.kind==kind)it=local_tracks.erase(it);else ++it;}}
 // Retire a known traffic id rather than reuse it after a driver/model
 // discontinuity. A tombstone is sent before a later fresh serial can spawn.
 void retire_local_entity(uint8_t kind,uint32_t handle,std::vector<WorldEntity>& outgoing){
  const uint64_t key=(uint64_t(kind)<<32)|handle;
  auto it=local_tracks.find(key);if(it==local_tracks.end())return;
  auto e=it->second.last;e.id=it->second.id;e.owner=own;e.kind=kind;e.op=WorldDespawn;
  outgoing.push_back(e);local_tracks.erase(it);
 }
 void begin_world_scan(){for(auto& kv:local_tracks)kv.second.seen=false;}
 uint64_t track_local_entity(uint8_t kind,uint32_t handle){
  if(!own||!handle||kind<WorldPed||kind>WorldObject)return 0;
  const uint64_t key=(uint64_t(kind)<<32)|handle;
  auto& track=local_tracks[key];
  if(!track.id){
   uint32_t serial=local_entity_sequence++;
   if(!serial)serial=local_entity_sequence++;
   track.id=(own&0xffffffff00000000ull)|serial;
   if(track.id==own){serial=local_entity_sequence++;track.id=(own&0xffffffff00000000ull)|serial;}
   track.kind=kind;track.handle=handle;
  }
  track.seen=true;track.missed=0;
  return track.id;
 }
 void remember_local_entity(uint8_t kind,uint32_t handle,const WorldEntity& snapshot){
  const uint64_t key=(uint64_t(kind)<<32)|handle;
  auto it=local_tracks.find(key);if(it==local_tracks.end())return;
  it->second.last=snapshot;it->second.last.id=it->second.id;it->second.last.owner=own;
  it->second.last.kind=kind;it->second.last.op=WorldSpawn;
 }
 std::vector<WorldEntity> end_world_scan(){
  std::vector<WorldEntity> gone;
  for(auto it=local_tracks.begin();it!=local_tracks.end();){
   auto& track=it->second;
   if(track.seen){++it;continue;}
   if(++track.missed<3){++it;continue;}
   WorldEntity e=track.last;e.id=track.id;e.owner=own;e.kind=track.kind;e.op=WorldDespawn;gone.push_back(e);
   it=local_tracks.erase(it);
  }
  return gone;
 }
 void send_world(const std::vector<WorldEntity>& records,Clock::time_point now=Clock::now()){
  if(fd==invalid||!own||!connected(now)||records.empty()||(world_sent!=Clock::time_point{}&&now-world_sent<std::chrono::milliseconds(100)))return;
  std::vector<WorldEntity> validRecords;validRecords.reserve(records.size());
  for(auto e:records)if(e.owner==own&&valid_world(e))validRecords.push_back(e);
  if(validRecords.empty())return;
  if(validRecords.size()>world_max_records*world_max_chunks)validRecords.resize(world_max_records*world_max_chunks);
  const size_t chunks=(validRecords.size()+world_max_records-1)/world_max_records;
  const uint32_t batch=++world_seq;
  for(size_t chunk=0;chunk<chunks;++chunk){
   const size_t start=chunk*world_max_records,end=std::min(start+world_max_records,validRecords.size());
   std::vector<uint8_t> b(world_header_size+(end-start)*world_record_size);
   std::memcpy(b.data(),"LLW1ENT0",8);put64(b.data()+8,own);
   for(int j=0;j<4;++j)b[16+j]=uint8_t(batch>>(24-8*j));
   put16(b.data()+20,uint16_t(end-start));put16(b.data()+22,uint16_t(chunk));put16(b.data()+24,uint16_t(chunks));
   for(size_t i=start;i<end;++i)encode_world_record(b.data()+world_header_size+(i-start)*world_record_size,validRecords[i]);
   (void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);
  }
  world_sent=now;
 }
 void tick(Pose p,Clock::time_point now=Clock::now(),const char* host=nullptr,unsigned explicit_port=0){
  using namespace std::chrono;
  if(kicked_)return;
  chat_.expire(now);social_.expire(now);
  reconcile_mission_actor_candidate(host_actors,host_mission_candidate,now);
  for(auto& q:peers)if(q.id&&now-q.seen>seconds(3))q={};
  for(auto it=world_map.begin();it!=world_map.end();){if(now-it->second.seen>seconds(3))it=world_map.erase(it);else ++it;}
  world_entities.clear();world_entities.reserve(world_map.size());for(const auto& kv:world_map)world_entities.push_back(kv.second);
  // A relay may have restarted and lost its sequence state. Discard the
  // old receive queue and use a new peer identity upon transport timeout.
  if (ack != Clock::time_point{} && !connected(now)) disconnect();
  if(fd==invalid){if(attempt!=Clock::time_point{}&&now-attempt<seconds(2))return;attempt=now;unsigned port=explicit_port?explicit_port:27890;const char* s=std::getenv("LLMP_NATIVE_PORT");if(!explicit_port&&s&&*s){char* end=nullptr;auto v=std::strtoul(s,&end,10);if(*end||v<1024||v>65535)return;port=unsigned(v);}if(!open(host?host:std::getenv("LLMP_NATIVE_HOST"),port))return;}
  if(valid(p)&&(sent==Clock::time_point{}||now-sent>=milliseconds(50))){auto b=packet(own,++seq,p);history[seq%history.size()]={seq,now};(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);sent=now;}
  // Only an acknowledged LLN3 gameplay identity may negotiate chat. This
  // is the same connected UDP socket, never a second endpoint or recipient.
  if(own&&connected(now))social_.observe(own);
  if(own&&connected(now)&&chat_.registration_due(now)){
   chat_.register_attempt(now);const auto packet=llmp_chat::make(llmp_chat::Type::Register,own);
   if(!packet.empty())(void)send(fd,reinterpret_cast<const char*>(packet.data()),static_cast<int>(packet.size()),0);
  }
  if(connected(now)&&(nickname_sent==Clock::time_point{}||now-nickname_sent>=seconds(1))){auto b=nickname_packet(own,nickname_);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);nickname_sent=now;}
  if(modules_sent==Clock::time_point{}||now-modules_sent>=milliseconds(500))send_module(ModuleCommand::Poll,now);
  if(acl_sent==Clock::time_point{}||now-acl_sent>=milliseconds(500))send_acl(ACLCommand::Poll,now);
  for(int i=0;i<32;++i){std::array<uint8_t,1200> data{};auto n=recv(fd,reinterpret_cast<char*>(data.data()),static_cast<int>(data.size()),0);if(n<0)break;
   if(n>=4&&!std::memcmp(data.data(),"LLC1",4)){if(connected(now)){if(n>=6&&data[5]>=8&&data[5]<=13){if(chat_ready(now))social_.accept(data.data(),size_t(n),now);}else chat_.accept(data.data(),size_t(n),own,now);}continue;}
   if(n==static_cast<decltype(n)>(kick_wire_size)&&!std::memcmp(data.data(),"LLK1DN00",8)){
    KickPacket k{};if(!parse_kick_notice(data.data(),size_t(n),k))continue;
    if(k.kind==3&&k.target==own&&own&&connected(now)){disconnect();kicked_=true;return;}
    if(k.kind==2&&k.host==own&&k.target==kick_pending_.target&&k.sequence==kick_pending_.sequence&&k.epoch==kick_pending_.epoch&&kick_sent_!=Clock::time_point{}&&now>=kick_sent_&&now-kick_sent_<seconds(3)){
     kick_confirmed_=k;kick_confirmed_at_=now;kick_pending_={};for(auto& p:peers)if(p.id==k.target)p={};
    }continue;
   }
   if(n==static_cast<decltype(n)>(acl_wire_size)&&!std::memcmp(data.data(),"LLA1DN00",8)){
    ACLState value{};const auto h=story(now);if(parse_acl_state(data.data(),size_t(n),value)&&accept_acl_state(acl_,value,h,own,now))acl_write_.observe(acl_,h,own,now);continue;
   }
   if(n==static_cast<decltype(n)>(modules_wire_size)&&!std::memcmp(data.data(),"LLM1DN00",8)){
    ModuleState value{};if(parse_module_state(data.data(),size_t(n),value)&&(!value.trial_active||value.joined==(value.host==own))){bool recipient_ok=true;if(value.zombie_active||value.job_active){bool found=false;for(size_t i=0;i<value.count;++i)if(value.standings[i].id==own)found=true;recipient_ok=found==value.joined;}if(value.cops_active||value.vip_active){bool found=false;for(size_t i=0;i<value.count;++i){const auto& r=value.standings[i];if(r.id==own){found=true;recipient_ok=r.role==value.role;break;}}recipient_ok=recipient_ok&&found==value.joined;}if(recipient_ok)accept_module_state(modules_,value,story(now),now);}continue;
   }
   if(n==static_cast<decltype(n)>(mission_candidate_size)&&std::memcmp(data.data(),"LLS3DN00",8)==0){
    HostMissionCandidate candidate{};if(parse_host_mission_candidate(data.data(),size_t(n),candidate)&&accept_host_mission_candidate(host_mission_candidate,candidate,story(now),now))reconcile_mission_actor_candidate(host_actors,host_mission_candidate,now);
    continue;
   }
   if(n==static_cast<decltype(n)>(mission_cue_size)&&std::memcmp(data.data(),"LLS5DN00",8)==0){
    HostMissionCue value{};if(parse_host_mission_cue(data.data(),size_t(n),value))accept_host_mission_cue(host_mission_cue,value,story(now),now);
    continue;
   }
   if(n==static_cast<decltype(n)>(environment_size)&&std::memcmp(data.data(),"LLS4DN00",8)==0){
    EnvironmentState value{};if(parse_host_environment(data.data(),size_t(n),value))accept_host_environment(host_environment,value,story(now),now);
    continue;
   }
   if(n==static_cast<decltype(n)>(scene_camera_size)&&!std::memcmp(data.data(),"LLSCDN01",8)){SceneCamera v{};if(parse_scene_camera(data.data(),size_t(n),"LLSCDN01",v))accept_scene_camera(host_scene_camera,v,story(now),now);continue;}
   if(n==static_cast<decltype(n)>(mission_hit_size)&&!std::memcmp(data.data(),"LLS9EVT0",8)){
    MissionHit v{};const auto h=story(now);if(parse_mission_hit(data.data(),size_t(n),"LLS9EVT0",v)&&!terminal_attempt(now)&&h.active&&h.id==own&&v.host==own&&v.epoch==h.epoch){
     sync_hits(h);
     // An identical retry is not a newer local observation. Keep its
     // first receipt time until consumed, acknowledged or retired.
     if(!same_mission_hit(v,incoming_hit)){v.seen=now;incoming_hit=v;}
    }continue;
   }
   if(n==static_cast<decltype(n)>(mission_hit_size)&&!std::memcmp(data.data(),"LLS9RCPT",8)){
    MissionHit v{};if(parse_mission_hit(data.data(),size_t(n),"LLS9RCPT",v)&&same_mission_hit(v,outgoing_hit))outgoing_hit={};continue;
   }
   if(n>=static_cast<decltype(n)>(mission_actor_header)&&!std::memcmp(data.data(),"LLS8DN00",8)){
    MissionActorSnapshot v{};if(parse_mission_actor_snapshot(data.data(),size_t(n),v)&&accept_mission_actors(host_actors,std::move(v),story(now),now))reconcile_mission_actor_candidate(host_actors,host_mission_candidate,now);continue;
   }
   if(n==static_cast<decltype(n)>(mission_result_size)&&(!std::memcmp(data.data(),"LLS7DN00",8)||!std::memcmp(data.data(),"LLS7DN01",8))){
    MissionResult v{};if(parse_mission_result(data.data(),size_t(n),v))accept_mission_result(host_result,v,story(now),now);continue;
   }
   if(n==static_cast<decltype(n)>(mission_route_size)&&!std::memcmp(data.data(),"LLS6DN00",8)){
    HostMissionRoute v{};if(parse_mission_route(data.data(),size_t(n),v))accept_mission_route(host_route,v,story(now),now);continue;
   }
   if(n==static_cast<decltype(n)>(waypoint_size)&&std::memcmp(data.data(),"LLS2DN00",8)==0){
    HostWaypoint w{};if(!parse_host_waypoint(data.data(),size_t(n),w))continue;
    accept_host_waypoint(host_waypoint,w,story(now),now);continue;
   }
   if(n==static_cast<decltype(n)>(relay_incarnation_size)&&!std::memcmp(data.data(),"LLR1DN00",8)){
    RelayIncarnationReceipt receipt{};
    if(connected(now)&&parse_relay_incarnation(data.data(),size_t(n),receipt)&&relay_incarnation_.observe(receipt,own,now)==RelayIncarnation::Status::Changed){disconnect();return;}
    continue;
   }
   if(n==static_cast<decltype(n)>(story_packet_size)&&std::memcmp(data.data(),"LLS1DN00",8)==0){
    HostStoryState state{};if(!parse_host_story(data.data(),size_t(n),state))continue;
    const auto previous_host = host_story.id;const auto previous_epoch=host_story.epoch;
    if (accept_host_story(host_story,state,now)){if(previous_host!=host_story.id){if(host_story.id&&host_waypoint.id!=host_story.id)host_waypoint={};else if(!host_story.id){host_waypoint.present=false;host_waypoint.pose={};}host_result={};}else if(!result_epoch_matches(host_story,host_result.epoch))host_result={};if(previous_host!=host_story.id||previous_epoch!=host_story.epoch){host_mission_candidate={};host_mission_cue={};host_environment={};host_route={};host_actors={};host_scene_camera={};}}
    continue;
   }
   if(n==static_cast<decltype(n)>(nickname_packet_size)&&std::memcmp(data.data(),"LLP1NAMD",8)==0){
    uint64_t who=0;std::string name;if(!parse_nickname(data.data(),size_t(n),true,who,name)||who==own)continue;
    for(auto& peer:peers)if(peer.id==who){peer.nickname=std::move(name);peer.named_at=now;break;}
    continue;
   }
   if(n>=static_cast<decltype(n)>(world_header_size)&&std::memcmp(data.data(),"LLW1SNAP",8)==0){
    if(get64(data.data()+8)!=own)continue;
    const uint16_t count=get16(data.data()+20),chunk=get16(data.data()+22),chunks=get16(data.data()+24);
    if(count>world_max_records||!chunks||chunks>world_max_chunks||chunk>=chunks||n!=static_cast<decltype(n)>(world_header_size+size_t(count)*world_record_size))continue;
    uint32_t snapshot_seq=0;for(size_t i=16;i<20;++i)snapshot_seq=(snapshot_seq<<8)|data[i];
    std::vector<WorldEntity> decoded;decoded.reserve(count);
    for(uint16_t j=0;j<count;++j){WorldEntity e{};if(!decode_world_record(data.data()+world_header_size+size_t(j)*world_record_size,e))break;decoded.push_back(e);}
    if(decoded.size()!=count||!snapshot_window.accept(snapshot_seq,chunk,chunks))continue;
    for(auto e:decoded){
     auto it=world_map.find(e.id);
     // A newer batch may refresh the same entity but not change its owner/kind.
     if(it!=world_map.end()&&(it->second.owner!=e.owner||it->second.kind!=e.kind||(it->second.op==WorldDespawn&&e.op!=WorldDespawn)))continue;
     if(it==world_map.end()&&world_map.size()>=512)continue;
     e.seen=now;world_map[e.id]=e;
    }
    world_entities.clear();world_entities.reserve(world_map.size());for(const auto& kv:world_map)world_entities.push_back(kv.second);
    continue;
   }
   if(n!=static_cast<decltype(n)>(Packet{}.size()))continue;Packet b{};std::copy_n(data.begin(),b.size(),b.begin());if(std::memcmp(b.data(),"LLN3DN00",8)!=0||!id(b)||!wire_valid(pose(b),id(b)))continue;
   if(id(b)==own){auto q=get32(b,16);if(int32_t(q-seq)<=0&&(ack==Clock::time_point{}||int32_t(q-ack_seq)>0)){ack=now;ack_seq=q;acknowledged=pose(b);acknowledged_at=now;const auto& stamp=history[q%history.size()];if(stamp.seq==q&&stamp.at!=Clock::time_point{})rtt=static_cast<int>(duration_cast<milliseconds>(now-stamp.at).count());}continue;}
   if(kick_confirmed(id(b),now))continue;
   Remote* q=nullptr;for(auto& x:peers)if(x.id==id(b)){q=&x;break;}if(!q)for(auto& x:peers)if(!x.id){q=&x;break;}if(!q)continue;
   auto nseq=get32(b,16);if(q->id&&int32_t(nseq-q->seq)<=0)continue;if(!q->id)*q={};q->id=id(b);q->seq=nseq;q->goal=pose(b);q->seen=now;
  }
 }
};
// Radar marker lifetime follows fresh network peer IDs, not streamed avatars.
// Keep this independent from engine natives so it can be regression-tested.
class PeerMapMarkers {
 struct Entry {uint32_t handle=0;Clock::time_point updated{};};
 std::unordered_map<uint64_t,Entry> entries;
 public:
 template<class Peers,class Create,class Update,class Remove,class Exists>
 void tick(const Peers& peers,bool connected,Clock::time_point now,Create create,Update update,Remove remove,Exists exists){
  auto fresh=[&](const Remote& p){return connected&&p.id&&valid(p.goal)&&p.seen!=Clock::time_point{}&&now>=p.seen&&now-p.seen<std::chrono::seconds(3);};
  for(auto it=entries.begin();it!=entries.end();){
   if(std::none_of(peers.begin(),peers.end(),[&](const Remote& p){return p.id==it->first&&fresh(p);})||!exists(it->second.handle)){
    if(it->second.handle&&exists(it->second.handle))remove(it->second.handle);
    it=entries.erase(it);
   }else ++it;
  }
  for(const auto& p:peers)if(fresh(p)){
   auto it=entries.find(p.id);
   if(it==entries.end()){
    const uint32_t handle=create(p.goal);
    if(handle)entries.emplace(p.id,Entry{handle,now});
   }else if(now-it->second.updated>=std::chrono::milliseconds(250)){
    update(it->second.handle,p.goal);it->second.updated=now;
   }
  }
 }
};
inline Pose approach(Pose a,Pose b,float t){t=std::clamp(t,0.0f,1.0f);float delta=std::remainder(b.h-a.h,360.f);return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,std::remainder(a.h+delta*t,360.f),b.car,b.owner,b.seat};}
}
