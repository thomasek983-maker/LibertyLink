#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// LLMP experimental native position transport. POSIX and WinSock backends.
#include <array>
#include <functional>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <random>
#include <algorithm>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <mutex>
#include <tuple>
#include "llmp_chat.h"
#include "llmp_entity_pool.h"
#include "llmp_social.h"
#include <optional>
#include <initializer_list>
#include <utility>
#include <type_traits>
#include <string>
#include <string_view>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <csignal>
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
// Pinned Win32 iv-coop player_slots.h / Puppet::ensure: only player
// slots may wear joaat("player") (Niko, Johnny, Luis); ordinary CREATE_CHAR
// on that model is known to crash. Our local-only replica path never creates
// player slots. Preserve the wire appearance but use upstream's ordinary
// default multiplayer puppet model, checked for local availability.
inline constexpr uint32_t protagonist_avatar_model=0x6F0783F5u;
inline constexpr uint32_t stock_remote_avatar_model=0x879495E2u; // joaat("m_y_multiplayer")
inline constexpr bool ordinary_ped_model_allowed(uint32_t model){return model&&model!=protagonist_avatar_model;}
inline constexpr uint32_t remote_avatar_model(uint32_t advertised){return advertised==protagonist_avatar_model?stock_remote_avatar_model:advertised;}
inline uint32_t model_hash(const char* s){uint32_t h=0;for(;*s;++s){h+=static_cast<unsigned char>(*s);h+=h<<10;h^=h>>6;}h+=h<<3;h^=h>>11;h+=h<<15;return h;}
// LLN3 vehicle field: 1..12 are the original short list; every other vehicle
// travels as its model hash (always above 0xffff here). The receiver asks its
// own game whether that model exists and is a vehicle before creating it.
inline constexpr bool vehicle_wire_id(uint32_t id){return id<=car_models.size()||id>0xffffu;}
inline uint32_t car_id(uint32_t hash){for(size_t i=0;i<car_models.size();++i)if(model_hash(car_models[i])==hash)return uint32_t(i+1);return hash>0xffffu?hash:0;}
inline uint32_t car_hash(uint32_t id){return !id?0:id<=car_models.size()?model_hash(car_models[id-1]):id>0xffffu?id:0;}
// vehicle: which physical car of the driver this is (0 = not stated). Sent only
// between peers that negotiated LLV2; LLN3 itself stays byte-identical. A
// passenger repeats the number of the car it really boarded.
struct Pose {float x=0,y=0,z=0,h=0;uint32_t car=0;uint64_t owner=0;uint32_t seat=0;uint32_t vehicle=0;};
inline bool valid(Pose p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::isfinite(p.h)&&std::abs(p.x)<=10000&&std::abs(p.y)<=10000&&std::abs(p.z)<=10000&&std::abs(p.h)<=360&&vehicle_wire_id(p.car)&&p.seat<=8&&(!p.car?(!p.owner&&!p.seat):(!p.seat||p.owner));}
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
 inline constexpr uint16_t world_participation_unavailable=0x2000;
 // Four bits cannot hold a model hash: 15 means "any other model". Such a map is
 // valid only for the pose that names the same car incarnation (serial); the
 // pose itself carries the full model. Without LLV2 on both ends an unlisted
 // model therefore has no seat map at all, never a guessed one.
 inline constexpr uint32_t world_seat_kind_from_pose=15;
 inline constexpr size_t identified_pose_size=56;
 struct DriverSeatMap {uint32_t kind=0,serial=0;uint8_t count=0,blocked=0;};
 inline uint32_t seat_count_mask(unsigned n){return n<=8?(1u<<n)-1u:0;}
 inline bool valid_driver_seat_map(DriverSeatMap m){
  return m.kind&&vehicle_wire_id(m.kind)&&m.serial&&m.count<=8&&!(m.blocked&~seat_count_mask(m.count));
 }
 inline void add_driver_seat_map(WorldEntity& self,DriverSeatMap m){
  if(self.kind!=WorldPlayer||self.id!=self.owner||!valid_driver_seat_map(m))return;
  self.state|=world_driver_seat_map;self.flags=uint16_t((std::min(m.kind,world_seat_kind_from_pose)<<12)|(m.count<<8)|m.blocked);self.target=m.serial;
 }
 inline DriverSeatMap driver_seat_map(const WorldEntity* meta,Pose goal,Clock::time_point now){
  if(!meta||meta->kind!=WorldPlayer||meta->op==WorldDespawn||meta->id!=meta->owner||!(meta->state&world_driver_seat_map)||
    meta->seen==Clock::time_point{}||now<meta->seen||now-meta->seen>std::chrono::seconds(1)||!driving(goal))return {};
  DriverSeatMap m{uint32_t(meta->flags>>12),meta->target,uint8_t((meta->flags>>8)&15),uint8_t(meta->flags&255)};
  // Pose and metadata cross on the way: also another car of the SAME model must
  // not inherit the seats of the previous one.
  if(goal.vehicle&&m.serial!=goal.vehicle)return {};
  if(m.kind==world_seat_kind_from_pose)m.kind=goal.vehicle&&goal.car>0xffffu?goal.car:0;
  return valid_driver_seat_map(m)&&m.kind==goal.car?m:DriverSeatMap{};
 }
 // LLV2 pose is the vehicle identity; LLW1 is only its independent seat map.
 inline uint32_t driver_replica_serial(Pose goal,DriverSeatMap map){return goal.vehicle?goal.vehicle:map.serial;}
 inline bool driver_replica_generation_changed(Pose goal,DriverSeatMap map,uint32_t stored){
  const auto serial=driver_replica_serial(goal,map);
  return serial&&serial!=stored&&(goal.vehicle||stored);
 }
 inline bool driver_replica_matches(Pose goal,uint32_t stored){return !goal.vehicle||goal.vehicle==stored;}
 inline bool driver_seat_available(DriverSeatMap map,uint32_t seat,bool require_known){
  if(!valid_driver_seat_map(map))return !require_known&&seat<8;
  return seat<map.count&&!(map.blocked&(1u<<seat));
 }
 struct DriverSeatSource {
  uint32_t handle=0,kind=0,count=0xffffffffu;
  friend constexpr bool operator==(const DriverSeatSource&,const DriverSeatSource&)=default;
 };
 template<class Free> bool all_passenger_seats_free(uint32_t count,Free free){
  if(count>8u)return false; // unknown is not a zero-seat car, and never clamp
  for(uint32_t seat=0;seat<count;++seat)if(!free(seat))return false;
  return true;
 }
 class DriverSeatPublisher {
  static constexpr uint32_t uncounted=0xffffffffu;
  uint32_t handle_=0,kind_=0,count_=0,serial_=0;bool entered_=false;
 public:
  // Call with the driven car (0 when not driving) before the pose is sent. The
  // returned incarnation belongs to that pose and to the seat map alike.
  uint32_t enter(uint32_t handle,uint32_t kind){
   entered_=true;if(!handle||!kind){handle_=kind_=count_=0;return 0;}
   if(handle_!=handle||kind_!=kind){handle_=handle;kind_=kind;count_=uncounted;if(++serial_==0)++serial_;}
   return serial_;
  }
  template<class Blocked>
  DriverSeatMap observe(uint32_t handle,uint32_t kind,unsigned count,Blocked blocked){
   if(!handle||!kind||!vehicle_wire_id(kind)||count>8){if(!entered_)handle_=kind_=count_=0;return {};}
   if(entered_&&(handle_!=handle||kind_!=kind))return {}; // not the car the pose names
   if(count_==uncounted)count_=count;
   if(handle_!=handle||kind_!=kind||count_!=count){handle_=handle;kind_=kind;count_=count;if(++serial_==0)++serial_;}
   DriverSeatMap m{kind,serial_,uint8_t(count),0};
   for(unsigned seat=0;seat<count;++seat)if(blocked(seat))m.blocked|=uint8_t(1u<<seat);
   return m;
  }
  template<class Identify,class Blocked>
  DriverSeatMap observe_verified(Identify identify,Blocked blocked){
   const auto before=identify();
   auto m=observe(before.handle,before.kind,before.count,[&](unsigned seat){return blocked(before.handle,seat);});
   if(!valid_driver_seat_map(m))return {};
   if(identify()!=before){observe(0,0,0,[](unsigned){return true;});return {};}
   return m;
  }
 };

// A stale relay snapshot must not turn old velocity or a held combat bit
// into a fresh movement task. The relay owns bit 14; clients never upload it.
inline constexpr uint16_t world_player_motion_stale=0x4000;
enum class RemoteMotion : uint8_t {Idle=0,Walk=2,Run=3,Sprint=4,Aim=5};
struct RemoteMotionPlan {RemoteMotion mode=RemoteMotion::Idle;Pose target{};bool follow_pose=false;};
inline bool remote_pose_fresh(Clock::time_point seen,Clock::time_point now){return seen!=Clock::time_point{}&&now>=seen&&now-seen<=std::chrono::milliseconds(600);}
// A body sample must describe the same fresh, nearby, on-foot owner pose.
// Stale or spatially mismatched metadata is not evidence that the peer
// remains incapacitated; fresh LLN3 alone permits transform correction.
inline bool remote_body_fresh(Pose goal,const WorldEntity& meta,uint64_t peer,Clock::time_point pose_seen,Clock::time_point now){
 if(!peer||meta.id!=peer||meta.owner!=peer||meta.kind!=WorldPlayer||meta.op==WorldDespawn||
    !valid(goal)||goal.car||!remote_pose_fresh(pose_seen,now)||
    !remote_pose_fresh(meta.seen,now)||(meta.state&world_player_motion_stale))return false;
 const float dx=goal.x-meta.x,dy=goal.y-meta.y,dz=goal.z-meta.z;
 return std::isfinite(dx)&&std::isfinite(dy)&&std::isfinite(dz)&&dx*dx+dy*dy<=25.f&&std::abs(dz)<=3.f;
}
inline constexpr uint16_t remote_body_inactive=16|64|128|world_participation_unavailable;
// A peer-visible model is merely an advertised appearance. Its identity
// and fresh LLN3/LLW1 pose must agree; never replace the local protagonist.
inline bool remote_avatar_source_fresh(Pose goal,const WorldEntity& meta,uint64_t peer,Clock::time_point pose_seen,Clock::time_point now){
 if(!peer||meta.id!=peer||meta.owner!=peer||meta.kind!=WorldPlayer||meta.op==WorldDespawn||!meta.model||
    !valid(goal)||!remote_pose_fresh(pose_seen,now)||!remote_pose_fresh(meta.seen,now)||(meta.state&world_player_motion_stale))return false;
 const float dx=goal.x-meta.x,dy=goal.y-meta.y,dz=goal.z-meta.z;
 return std::isfinite(dx)&&std::isfinite(dy)&&std::isfinite(dz)&&dx*dx+dy*dy<=25.f&&std::abs(dz)<=3.f;
}
inline bool remote_avatar_replace_safe(Pose goal,const WorldEntity& meta,uint64_t peer,Clock::time_point pose_seen,Clock::time_point now,
  bool old_owned,bool no_tracked_car,bool actual_foot,Pose actual,Pose last,Clock::time_point last_seen){
 if(!old_owned||!no_tracked_car||!actual_foot||!remote_pose_fresh(last_seen,now)||!valid(actual)||!valid(last)||
    !remote_avatar_source_fresh(goal,meta,peer,pose_seen,now)||goal.car||goal.seat||(meta.state&remote_body_inactive))return false;
 const float dx=actual.x-last.x,dy=actual.y-last.y,dz=actual.z-last.z;
 return dx*dx+dy*dy+dz*dz<=36.f;
}
// The pinned IV Coop player-slot interface documents that joaat("player")
// is a protagonist-only model: it must not be passed to ordinary CREATE_CHAR.
// Mac's local-only CIVMALE adapter has no audited extra player-slot allocator.
// Resolve only this special advertisement to a validated ordinary visual;
// the sender's model, permissions, local player and wire state remain intact.
inline constexpr uint32_t protagonist_player_model=0x6F0783F5u;
template<class Available> uint32_t mac_ordinary_avatar_model(uint32_t advertised,Available available){
 if(!advertised)return 0;
 if(advertised!=protagonist_player_model)return advertised;
 // Pinned Puppet defaults to M_Y_MULTIPLAYER and can ordinary-spawn it
 // when no extra player slot exists. Still require local model/ped readback.
 for(const char* name:{"m_y_multiplayer","m_y_street_01","m_y_streetpunk_02","ig_roman"}){
  const auto model=model_hash(name);if(model!=protagonist_player_model&&available(model))return model;
 }
 return 0;
}
// A successful native allocation/pose readback is not proof of drawing.
// At most three later native on-screen samples per allocation, with explicit
// unavailable status; the renderer guard remains entirely unchanged.
struct RemoteAvatarScreenProbe {
 Clock::time_point next{};uint8_t samples=0;
 void allocated(Clock::time_point now){next=now+std::chrono::milliseconds(500);samples=0;}
 bool due(Clock::time_point now){
  if(next==Clock::time_point{}||now<next||samples>=3)return false;
  ++samples;next=now+std::chrono::seconds(2);return true;
 }
};
// Requests belong to the exact session/host/epoch and current frame's needed
// model hashes, not successfully spawned ped handles. Shared hashes release
// once only after the last consumer disappears, including failed spawns.
class RemoteAvatarModels {
 std::array<uint32_t,3> previous_{},needed_{},touched_{},attempt_model_{};
 std::array<uint64_t,3> attempt_peer_{};
 std::array<Clock::time_point,3> attempted_{},request_start_{};
 uint64_t self_=0,host_=0;uint32_t epoch_=0;
 template<class Release> void release_previous(Release release){for(auto it=previous_.begin();it!=previous_.end();++it)if(*it&&std::find(previous_.begin(),it,*it)==it)release(*it);previous_={};}
 public:
 template<class Release> bool begin(uint64_t self,uint64_t host,uint32_t epoch,Release release){
  if(!self||!host||!epoch){self=host=0;epoch=0;}
  if(self_!=self||host_!=host||epoch_!=epoch){release_previous(release);attempt_model_={};attempt_peer_={};attempted_={};request_start_={};self_=self;host_=host;epoch_=epoch;}
  needed_={};touched_={};return self_&&host_&&epoch_;
 }
 template<class Request> bool need(size_t slot,uint32_t hash,Request request){
  if(!self_||!host_||!epoch_||slot>=needed_.size()||!hash||touched_[slot])return false;
  if(std::find(touched_.begin(),touched_.end(),hash)==touched_.end())request(hash);
  needed_[slot]=touched_[slot]=hash;return true;
 }
 bool request_allowed(size_t slot,uint64_t peer,uint32_t hash,Clock::time_point now){
  if(slot>=needed_.size()||!peer||!hash||!self_)return false;
  if(attempt_peer_[slot]!=peer){attempt_peer_[slot]=peer;attempt_model_[slot]=hash;attempted_[slot]={};request_start_[slot]={};}
  else if(attempt_model_[slot]!=hash){attempt_model_[slot]=hash;request_start_[slot]={};}
  if(attempted_[slot]!=Clock::time_point{}&&(now<attempted_[slot]||now-attempted_[slot]<std::chrono::seconds(1)))return false;
  if(request_start_[slot]==Clock::time_point{})request_start_[slot]=now;
  if(now<request_start_[slot]||now-request_start_[slot]>=std::chrono::seconds(5)){attempted_[slot]=now;request_start_[slot]={};return false;}
  return true;
 }
 bool may_attempt(size_t slot,uint64_t peer,uint32_t hash,Clock::time_point now){
  if(!request_allowed(slot,peer,hash,now)||needed_[slot]!=hash)return false;
  attempted_[slot]=now;return true;
 }
 void done(size_t slot){if(slot<needed_.size()){needed_[slot]=0;request_start_[slot]={};}}
 template<class Release> void finish(Release release){
  std::array<uint32_t,6> all{};std::copy(previous_.begin(),previous_.end(),all.begin());std::copy(touched_.begin(),touched_.end(),all.begin()+previous_.size());
  for(auto it=all.begin();it!=all.end();++it)if(*it&&std::find(all.begin(),it,*it)==it&&std::find(needed_.begin(),needed_.end(),*it)==needed_.end())release(*it);
  for(size_t i=0;i<needed_.size();++i)if(!needed_[i])request_start_[i]={};
  previous_=needed_;needed_={};touched_={};
 }
};
// Actual CreateChar is the allocation witness. Refuse a local/player or
// previously tracked returned handle before any setter/delete, and preserve
// the existing visual until new model and position readback are verified.
template<class Exists,class Model,class Known,class Human,class Foot,class Position>
inline bool remote_avatar_candidate(uint32_t ped,uint32_t local,uint32_t model,Pose expected,Exists exists,Model get_model,Known known,Human human,Foot foot,Position position){
 if(!ped||ped==local||!ordinary_ped_model_allowed(model)||known(ped)||!exists(ped)||human(ped)||!foot(ped)||get_model(ped)!=model)return false;
 const auto at=position(ped);if(!valid(at)||!valid(expected))return false;
 const float dx=at.x-expected.x,dy=at.y-expected.y,dz=at.z-expected.z;
 return dx*dx+dy*dy+dz*dz<=36.f;
}
template<class Spawn,class Candidate,class Retire,class Discard>
inline uint32_t create_remote_avatar(bool replacing,Spawn spawn,Candidate candidate,Retire retire,Discard discard){
 const uint32_t result=spawn();if(!candidate(result))return 0;
 if(replacing&&!retire()){
  if(candidate(result))discard(result); // discard only our freshly validated allocation
  return 0;
 }
 return candidate(result)?result:0;
}
// Health is only a cosmetic observation on an already-owned replica.
// Never apply dead/unavailable states as health damage, or unbounded values.
struct RemoteHealthObservation {
 uint16_t applied=0;
 template<class Apply> bool observe(Pose goal,const WorldEntity& meta,uint64_t peer,Clock::time_point pose_seen,Clock::time_point now,Apply apply){
  if(!remote_body_fresh(goal,meta,peer,pose_seen,now)||(meta.state&remote_body_inactive)||!meta.health||meta.health>1000)return false;
  if(meta.health==applied)return false;
  apply(meta.health);applied=meta.health;return true;
 }
};
// Only use independent LLN3 position and LLW1 movement metadata if they
// describe the same nearby on-foot state. A stale record falls back to
// bounded correction from fresh LLN3 pose, never extrapolation or AI tasks.
inline RemoteMotionPlan remote_motion_plan(Pose goal,const WorldEntity& meta,Clock::time_point pose_seen,Clock::time_point now,bool allow_aim,uint64_t expected_peer=0){
 RemoteMotionPlan plan{RemoteMotion::Idle,goal,valid(goal)&&!goal.car&&remote_pose_fresh(pose_seen,now)};
 if(!plan.follow_pose||!remote_body_fresh(goal,meta,expected_peer?expected_peer:meta.id,pose_seen,now))return plan;
 // Riding in a vehicle this peer cannot name for us (for example a cab): the
 // body still travels. Follow the position without any on-foot task.
 if((meta.state&remote_body_inactive)==64)return plan;
 if(meta.state&remote_body_inactive){plan.follow_pose=false;return plan;}
 const float speed=std::hypot(meta.vx,meta.vy);
 if(!std::isfinite(speed)||!std::isfinite(meta.vz)||speed>12.f||std::abs(meta.vz)>3.f){plan.follow_pose=false;return plan;}
 // Aim only while stationary. Moving+aiming currently uses an ordinary walk
 // task rather than pinning the replica in place with TASK_AIM_GUN_AT_COORD.
 if(speed<=.25f){if(allow_aim&&(meta.state&32))plan.mode=RemoteMotion::Aim;return plan;}
 plan.mode=speed>4.f?RemoteMotion::Sprint:speed>2.2f?RemoteMotion::Run:RemoteMotion::Walk;
 const float lead=std::min(.20f,2.f/speed);
 plan.target.x+=meta.vx*lead;plan.target.y+=meta.vy*lead;
 if(!valid(plan.target))plan.target=goal;
 return plan;
}
// GTA IV heading convention: forward=(-sin h, cos h), verified in the
// pinned Windows IV regroup adapter. This is yaw-only visual aiming; no
// target entity, camera pitch, projectile or hit is inferred.
inline bool remote_aim_target(Pose current,float owner_heading,Pose& out){
 if(!valid(current)||!std::isfinite(owner_heading)||std::abs(owner_heading)>360.f)return false;
 const float rad=owner_heading*3.14159265f/180.f;
 out={current.x-std::sin(rad)*8.f,current.y+std::cos(rad)*8.f,current.z,0};
 return valid(out);
}
// The transform-only fallback remains tied to fresh owner poses and does
// not renew itself merely because a stale network peer still occupies a slot.
inline bool remote_transform_due(Pose current,Clock::time_point seen,Clock::time_point now,Clock::time_point& last){
 if(!valid(current)||!remote_pose_fresh(seen,now)||
    (last!=Clock::time_point{}&&(now<last||now-last<std::chrono::milliseconds(100))))return false;
 last=now;return true;
}
struct RemoteTaskCadence {
 RemoteMotion previous=RemoteMotion::Idle;Clock::time_point sent{},standing_since{},standing_seen{};bool initialized=false,recovering=false;
 // Do not clear tasks or snap a physical replica while the engine is
 // ragdolling/getting up. A continuous standing observation is required
 // after losing native readback, changing seats or seeing a downed body.
 bool body_ready(bool readable,bool standing,Clock::time_point now){
  if(!readable||!standing){reset();recovering=true;standing_since=standing_seen={};return false;}
  if(!recovering)return true;
  // A paused frame loop is not proof of continuous recovery. Require
  // observations no more than 200 ms apart, including the final crossing.
  if(standing_since==Clock::time_point{}||now<standing_seen||now-standing_seen>std::chrono::milliseconds(200)){
   standing_since=standing_seen=now;return false;
  }
  standing_seen=now;
  if(now-standing_since<std::chrono::milliseconds(400))return false;
  recovering=false;standing_since=standing_seen={};return true;
 }
 bool due(RemoteMotion next,Clock::time_point now){
  // An unsafe/stale transition immediately cancels an outstanding task.
  // Moving state changes cannot bypass the 200 ms churn limit.
  if(!initialized||now<sent||(next==RemoteMotion::Idle&&next!=previous)||
     (next!=RemoteMotion::Idle&&now-sent>=(next!=previous?std::chrono::milliseconds(200):std::chrono::milliseconds(250)))){
   initialized=true;previous=next;sent=now;return true;
  }
  return false;
 }
 void reset(){initialized=false;sent={};}
};
// Dispatch only on the already-existing, owned on-foot replica task path.
// Move states 2/3/4 and the 700 ms native timeout are the pinned wrapper ABI.
template<class MoveTask,class AimTask,class ClearTask,class ReadPose,class Heading,class Correct>
void dispatch_remote_foot(RemoteMotionPlan plan,Pose current,Clock::time_point now,RemoteTaskCadence& cadence,Clock::time_point& last_visual,
 MoveTask move_task,AimTask aim_task,ClearTask clear_task,ReadPose read_pose,Heading set_heading,Correct correct){
 if(!plan.follow_pose||!valid(current)||!valid(plan.target)){plan.mode=RemoteMotion::Idle;plan.follow_pose=false;}
 Pose aim{};if(plan.mode==RemoteMotion::Aim&&!remote_aim_target(current,plan.target.h,aim))plan.mode=RemoteMotion::Idle;
 if(plan.mode!=RemoteMotion::Idle&&plan.mode!=RemoteMotion::Walk&&plan.mode!=RemoteMotion::Run&&plan.mode!=RemoteMotion::Sprint&&plan.mode!=RemoteMotion::Aim){plan.mode=RemoteMotion::Idle;plan.follow_pose=false;}
 if(cadence.due(plan.mode,now)){
  if(plan.mode==RemoteMotion::Aim)aim_task(aim,600u);
  else if(plan.mode!=RemoteMotion::Idle){move_task(plan.target,static_cast<uint32_t>(plan.mode),700u);}
  else clear_task();
 }
 if(!plan.follow_pose||!valid(current))return;
 if(last_visual!=Clock::time_point{}&&now>=last_visual&&now-last_visual<std::chrono::milliseconds(100))return;
 last_visual=now;
 const Pose here=read_pose();if(!valid(here))return;
 if(plan.mode==RemoteMotion::Idle)set_heading(current.h);
 const float dx=current.x-here.x,dy=current.y-here.y,dz=current.z-here.z;
 // A stationary sender used to leave a replica permanently 1–3 m behind.
 // Correct the already-owned idle visual at a bounded 10 Hz; no new native.
 const float max_error=plan.mode==RemoteMotion::Idle?.75f:6.f;
 if(dx*dx+dy*dy+dz*dz>max_error*max_error)correct(current);
}
inline constexpr uint16_t world_host_moving_vehicle=2;
inline bool emergency_vehicle_model(uint32_t model){
 for(const char* name:{"police","police2","polpatriot","noose","nstockade","pstockade","fbi","ambulance","firetruk","predator","polmav","annihilator"})if(model_hash(name)==model)return true;
 return false;
}
// Ordinary traffic. The guest may only ever give up its own vehicles of this
// kind: its own police and rescue services stay whatever the host shows.
inline bool civilian_traffic_model(uint32_t model){return car_id(model)&&!emergency_vehicle_model(model);}
inline bool moving_traffic_record(const WorldEntity& e){return e.kind==WorldVehicle&&e.flags==world_host_moving_vehicle;}
inline bool valid_moving_traffic(const WorldEntity& e){return car_id(e.model)&&std::hypot(e.vx,e.vy)<=65.f&&std::abs(e.vz)<=10.f&&!e.health&&!e.state&&!e.animation&&!e.target;}
inline constexpr size_t world_header_size=28,world_record_size=64,world_max_records=14,world_max_chunks=40;
inline bool valid_world(const WorldEntity& e){
 if(!e.id||!e.owner||e.kind<WorldPed||e.kind>WorldPlayer||e.op<WorldSpawn||e.op>WorldDespawn)return false;
 if(e.op!=WorldDespawn&&!e.model)return false;
 if(e.kind==WorldVehicle&&(e.flags!=0&&!moving_traffic_record(e)))return false;
 if(moving_traffic_record(e)&&e.op!=WorldDespawn&&!valid_moving_traffic(e))return false;
 for(float v:{e.x,e.y,e.z,e.heading,e.vx,e.vy,e.vz})if(!std::isfinite(v))return false;
 return std::abs(e.x)<=10000&&std::abs(e.y)<=10000&&std::abs(e.z)<=10000&&std::abs(e.heading)<=360&&std::abs(e.vx)<=150&&std::abs(e.vy)<=150&&std::abs(e.vz)<=150&&(e.kind!=WorldPlayer||e.id==e.owner);
}
// LLW1 parked-only optional appearance. The two unused snapshot header
// bytes contain relay capability 1. Old clients ignore them and these parked
// fields; old relays cannot stamp the capability in their response headers.
inline constexpr uint16_t world_parked_appearance_cap=1,world_parked_appearance_source=0x4c50,world_parked_appearance_relay=0x4c51;
inline constexpr uint32_t world_parked_paint_tag=0x50410000u,world_parked_dirt_tag=0x44520000u;
struct ParkedAppearance {
 uint8_t primary=0,secondary=0,dirt_tenths=0;
 constexpr bool valid()const{return primary<=133&&secondary<=133&&dirt_tenths<=150;}
 friend constexpr bool operator==(const ParkedAppearance&,const ParkedAppearance&)=default;
};
struct ParkedAppearanceRead {
 uint32_t primary=0xffffffffu,secondary=0xffffffffu;float dirt=-1.f;
 bool valid()const{return primary<=133&&secondary<=133&&std::isfinite(dirt)&&dirt>=0.f&&dirt<=15.f;}
 ParkedAppearance value()const{return {uint8_t(primary),uint8_t(secondary),uint8_t(std::lround(dirt*10.f))};}
};
inline bool parked_appearance_scope(const WorldEntity& e){return e.kind==WorldVehicle&&!e.flags&&civilian_traffic_model(e.model);}
inline bool parked_appearance_tagged(const WorldEntity& e){return e.kind==WorldVehicle&&!e.flags&&(e.state==world_parked_appearance_source||e.state==world_parked_appearance_relay);}
inline void strip_parked_appearance(WorldEntity& e){if(parked_appearance_tagged(e)){e.state=e.health=0;e.animation=e.target=0;}}
inline bool add_parked_appearance(WorldEntity& e,const ParkedAppearanceRead& sample){
 if(!parked_appearance_scope(e)||e.op==WorldDespawn||!sample.valid())return false;
 const auto v=sample.value();e.state=world_parked_appearance_source;e.health=0;
 e.animation=world_parked_paint_tag|(uint32_t(v.primary)<<8)|v.secondary;e.target=world_parked_dirt_tag|v.dirt_tenths;
 return true;
}
inline bool decode_parked_appearance(const WorldEntity& e,bool relay_stamped,ParkedAppearance& out,unsigned& age_ms){
 if(!parked_appearance_scope(e)||e.op==WorldDespawn||e.health||e.state!=(relay_stamped?world_parked_appearance_relay:world_parked_appearance_source)||
   (e.animation&0xffff0000u)!=world_parked_paint_tag||(e.target&0xffff0000u)!=world_parked_dirt_tag)return false;
 const auto age=(e.target>>8)&255u;const ParkedAppearance v{uint8_t(e.animation>>8),uint8_t(e.animation),uint8_t(e.target)};
 if(!v.valid()||age>150u)return false;
 out=v;age_ms=age*4u;return true;
}
// Host scan observations are retained between LLW1 sends. Carry their
// actual age (rounded up), not merely the age of the last relay receive.
inline void prepare_parked_appearance_upload(WorldEntity& e,bool capability,Clock::time_point now){
 if(!parked_appearance_tagged(e))return;
 ParkedAppearance v{};unsigned age=0;
 if(!capability||!decode_parked_appearance(e,false,v,age)||e.seen==Clock::time_point{}||now<e.seen||now-e.seen>std::chrono::milliseconds(600)){
  strip_parked_appearance(e);return;
 }
 const auto age_ms=std::chrono::ceil<std::chrono::milliseconds>(now-e.seen).count();
 e.target=world_parked_dirt_tag|(uint32_t((age_ms+3)/4)<<8)|v.dirt_tenths;
}
inline void accept_parked_appearance_snapshot(WorldEntity& e,bool capability){
 ParkedAppearance v{};unsigned age=0;
 if(parked_appearance_tagged(e)&&(!capability||!decode_parked_appearance(e,true,v,age)))strip_parked_appearance(e);
}
inline bool fresh_parked_appearance(const WorldEntity& e,bool capability,Clock::time_point now,ParkedAppearance& out){
 unsigned age=0;return capability&&e.id&&e.owner&&e.seen!=Clock::time_point{}&&now>=e.seen&&
   decode_parked_appearance(e,true,out,age)&&now-e.seen+std::chrono::milliseconds(age)<=std::chrono::milliseconds(600);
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
struct Remote {uint64_t id=0;uint32_t seq=0;Pose goal{};Clock::time_point seen{};std::string nickname;Clock::time_point named_at{};bool named_vehicle_seen=false;};
inline bool fresh_peer_visual(const Remote& p,Clock::time_point now){return p.id&&valid(p.goal)&&remote_pose_fresh(p.seen,now);}
inline std::string fresh_peer_name(const Remote& p,Clock::time_point now){
 return p.id&&valid(p.goal)&&p.seen!=Clock::time_point{}&&now>=p.seen&&now-p.seen<std::chrono::seconds(3)&&
        p.named_at!=Clock::time_point{}&&now>=p.named_at&&now-p.named_at<std::chrono::seconds(4)&&valid_nickname(p.nickname)?p.nickname:std::string{};
}
inline bool peer_tag_position(const Remote& p,uint64_t id,Pose native,Clock::time_point now){
 if(p.id!=id||!fresh_peer_visual(p,now)||!valid(native))return false;
 const float x=native.x-p.goal.x,y=native.y-p.goal.y,z=native.z-p.goal.z;
 return x*x+y*y+z*z<=225.f;
}
inline std::string peer_tag_label(const Remote& p,size_t slot,Clock::time_point now){
 if(!fresh_peer_visual(p,now))return {};
 const auto nick=fresh_peer_name(p,now);
 return nick.empty()?"PLAYER "+std::to_string(slot+1):nick;
}

// The relay can revoke a cached passenger claim without fabricating a client
// sequence. Accept precisely that monotonic same-pose downgrade, never a new
// claim or other transform at the same sequence, and never refresh its age.
inline bool passenger_revocation(Pose prior,Pose next){
 return prior.car&&prior.owner&&prior.seat&&!next.car&&!next.owner&&!next.seat&&valid(prior)&&valid(next)&&
  fbits(prior.x)==fbits(next.x)&&fbits(prior.y)==fbits(next.y)&&fbits(prior.z)==fbits(next.z)&&fbits(prior.h)==fbits(next.h);
}
inline bool fresh_remote_driver(const Remote& r,uint64_t id,uint32_t kind,Clock::time_point now){
 return id&&r.id==id&&valid(r.goal)&&driving(r.goal)&&(!r.named_vehicle_seen||r.goal.vehicle)&&r.goal.owner==id&&r.goal.car==kind&&remote_pose_fresh(r.seen,now);
}
// A fresh peer provides only a geometric sample centre; never a proof of
// interior, ownership of native entities or whole-world completeness. In-car
// centres must agree with the exact LLV2 named driver incarnation and freshly
// observed seat map. No legacy model-only seat can establish this evidence.
struct AmbientOverlap {
 std::array<Pose,3> peers{};size_t count=0;
 static bool within(Pose a,Pose b,float radius){if(!valid(a)||!valid(b))return false;const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z<=radius*radius;}
 static bool body(const Remote& peer,const WorldEntity* meta,Clock::time_point now,bool in_car){
  constexpr uint16_t in_vehicle=64;constexpr uint16_t inactive_except_car=remote_body_inactive&~in_vehicle;
  return meta&&remote_avatar_source_fresh(peer.goal,*meta,peer.id,peer.seen,now)&&meta->health&&!(meta->state&inactive_except_car)&&bool(meta->state&in_vehicle)==in_car;
 }
 static bool named_driver(const Remote& peer,const WorldEntity* meta,Clock::time_point now){
  if(!peer.named_vehicle_seen||!peer.goal.vehicle||!fresh_remote_driver(peer,peer.id,peer.goal.car,now)||!body(peer,meta,now,true))return false;
  const auto map=driver_seat_map(meta,peer.goal,now);return valid_driver_seat_map(map)&&map.serial==peer.goal.vehicle;
 }
 // The local native driver's pose is ownerless before Client::tick encodes
 // its copy. Only a matching independently observed current seat map may
 // qualify it as a donor; never normalize a remote peer's supplied owner.
 static Pose local_donor(Pose own,uint64_t self,DriverSeatMap map){
  if(!own.owner&&self&&driving(own)&&own.vehicle&&valid_driver_seat_map(map)&&map.kind==own.car&&map.serial==own.vehicle){own.owner=self;}
  return own;
 }
 template<class Peers> static bool passenger_matches(const Remote& peer,const WorldEntity* meta,Clock::time_point now,uint64_t self,Pose donor,DriverSeatMap map,const Peers& nearby){
  if(!self||!peer.id||peer.id==self||!peer.goal.seat||!peer.named_vehicle_seen||!peer.goal.vehicle||!wire_valid(peer.goal,peer.id)||!body(peer,meta,now,true)||!valid(donor)||!driving(donor)||donor.owner!=peer.goal.owner||donor.car!=peer.goal.car||donor.vehicle!=peer.goal.vehicle||!valid_driver_seat_map(map)||map.kind!=donor.car||map.serial!=donor.vehicle||!driver_seat_available(map,peer.goal.seat-1,true)||!within(donor,peer.goal,5.f))return false;
  for(const auto& r:nearby)if(r.id&&r.id!=peer.id&&remote_pose_fresh(r.seen,now)&&r.goal.owner==peer.goal.owner&&r.goal.car==peer.goal.car&&r.goal.vehicle==peer.goal.vehicle&&r.goal.seat==peer.goal.seat)return false;
  return true;
 }
 void consider(Pose own,const Remote& peer,const WorldEntity* meta,Clock::time_point now){
  if(count<peers.size()&&!peer.goal.car&&!peer.goal.seat&&!peer.goal.vehicle&&body(peer,meta,now,false)&&within(own,peer.goal,120.f))peers[count++]=peer.goal;
 }
 template<class Peers,class Metadata> void consider(Pose own,const Remote& peer,const WorldEntity* meta,Clock::time_point now,uint64_t self,DriverSeatMap local_map,const Peers& nearby,Metadata metadata){
  if(!peer.goal.car){consider(own,peer,meta,now);return;}
  if(count>=peers.size()||!self||!peer.id||peer.id==self||!peer.named_vehicle_seen||!peer.goal.vehicle||!wire_valid(peer.goal,peer.id)||!body(peer,meta,now,true)||!within(own,peer.goal,120.f))return;
  if(!peer.goal.seat){if(named_driver(peer,meta,now))peers[count++]=peer.goal;return;}
  // The actual host's current local driver-seat sample is supplied by its
  // native adapter. A remote donor needs the same independent fresh metadata.
  Pose donor{};DriverSeatMap map{};
  if(peer.goal.owner==self){donor=local_donor(own,self,local_map);map=local_map;}
  else{
   const Remote* driver=nullptr;for(const auto& r:nearby)if(r.id==peer.goal.owner){if(driver)return;driver=&r;}
   if(!driver||!named_driver(*driver,metadata(driver->id),now))return;
   donor=driver->goal;map=driver_seat_map(metadata(driver->id),donor,now);
  }
  if(passenger_matches(peer,meta,now,self,donor,map,nearby))peers[count++]=peer.goal;
 }
 bool covers(Pose own,Pose point)const{if(!within(own,point,60.f))return false;for(size_t i=0;i<count;++i)if(within(peers[i],point,60.f))return true;return false;}
};
enum class DriverMountAction : uint8_t {None,ExitTrackedPassenger,Mount};
// A native warp can fail. Retry only on an already-owned replica with a free
// actual driver slot, or exit an explicitly tracked passenger seat first.
// Calls are bounded and cannot evict NPCs, other players or unknown cars.
class DriverReplicaMount {
 uint32_t target_=0;Clock::time_point attempted_{};
public:
 void reset(){target_=0;attempted_={};}
 DriverMountAction action(bool fresh,uint32_t target,uint32_t ped,uint32_t current,uint32_t driver,bool tracked_passenger,Clock::time_point now){
  if(target_!=target){target_=target;attempted_={};}
  if(!fresh||!target||!ped||driver)return DriverMountAction::None;
  if(current&&!tracked_passenger)return DriverMountAction::None;
  if(attempted_!=Clock::time_point{}&&now-attempted_<std::chrono::milliseconds(300))return DriverMountAction::None;
  attempted_=now;return current?DriverMountAction::ExitTrackedPassenger:DriverMountAction::Mount;
 }
};
// A void native delete can clear its argument before the old entity ceases
// to resolve. Latch intent before the call; after that, only query the exact
// recorded original handle/model. Never retry a destructive operation.
enum class ReplicaIdentity:uint8_t {Unknown,Gone,Owned};
enum class ReplicaRetireAction:uint8_t {Wait,Relinquish,Delete};
struct ReplicaRetireOnce {
 bool active=false,issued=false,query_only=false;
 template<class Read,class Plan,class Delete,class Relinquish>
 bool tick(bool present,Read read,Plan plan,Delete erase,Relinquish relinquish){
  active=true;if(!present)return true;
  auto observe=[&](){const auto state=read();if(state==ReplicaIdentity::Unknown)query_only=true;return state;};
  const auto current=observe();if(current==ReplicaIdentity::Gone)return true;
  // A missing model/hook readback breaks allocation continuity. Even if the
  // same numeric handle and model return, no destructive or restore call is
  // permitted on this old record. Only observed absence/reuse can clear it.
  if(current!=ReplicaIdentity::Owned||issued||query_only)return false;
  const auto action=plan();if(action==ReplicaRetireAction::Wait)return false;
  const auto again=observe();if(again!=ReplicaIdentity::Owned)return again==ReplicaIdentity::Gone;
  if(action==ReplicaRetireAction::Relinquish){relinquish();return true;}
  // Recheck the empty/foot/transition readback after the identity probe so
  // an occupant arriving in the meantime can never be deleted on old evidence.
  if(plan()!=ReplicaRetireAction::Delete)return false;
  const auto final_identity=observe();if(final_identity!=ReplicaIdentity::Owned)return final_identity==ReplicaIdentity::Gone;
  issued=true;erase();return observe()==ReplicaIdentity::Gone;
 }
 void reset(){*this={};}
};
// A just-issued warp can be invisible in the native seat table. Keep a
// bounded, conservative observation window on the exact car and ped; an
// overflow/clock rollback blocks retirement rather than dropping evidence.
class ReplicaSeatIntents {
 struct Intent{uint32_t car=0,ped=0;Clock::time_point at{};};
 std::array<Intent,12> entries_{};Clock::time_point overflow_{};
 static bool recent(Clock::time_point at,Clock::time_point now){return at!=Clock::time_point{}&&(now<at||now-at<std::chrono::milliseconds(500));}
 public:
 void mark(uint32_t car,uint32_t ped,Clock::time_point now){if(!car||!ped)return;
  for(auto& q:entries_)if(q.car==car&&q.ped==ped){q.at=now;return;}
  for(auto& q:entries_)if(!recent(q.at,now)){q={car,ped,now};return;}
  overflow_=now;
 }
 bool car_pending(uint32_t car,Clock::time_point now)const{return car&&(recent(overflow_,now)||std::any_of(entries_.begin(),entries_.end(),[&](const auto& q){return q.car==car&&recent(q.at,now);}));}
 bool ped_pending(uint32_t ped,Clock::time_point now)const{return ped&&(recent(overflow_,now)||std::any_of(entries_.begin(),entries_.end(),[&](const auto& q){return q.ped==ped&&recent(q.at,now);}));}
};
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
inline bool parked_appearance_batch_complete(const WorldChunkWindow& window,bool all_capable){
 return all_capable&&window.initialized&&window.chunks&&window.chunks<=world_max_chunks&&window.mask==((uint64_t(1)<<window.chunks)-1);
}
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
 uint64_t value()const{return incarnation_;}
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
// LLW2 proves only a complete host visual observation committed at this relay.
// A zero/unknown status never means that the guest's own world was suppressed.
inline constexpr size_t host_world_header=40,host_world_status_size=52,host_world_age_status_size=54,host_world_poll_size=28;
inline constexpr uint16_t ped_vitality_unknown_source=0x5600,ped_vitality_alive_source=0x5601,ped_vitality_dead_source=0x5602;
inline constexpr uint16_t ped_vitality_unknown_relay=0x5610,ped_vitality_alive_relay=0x5611,ped_vitality_dead_relay=0x5612;
inline bool host_ped_vitality_enabled(){const char* v=std::getenv("LLMP_SYNC_PED_VITALITY");return v&&std::strcmp(v,"1")==0;}
inline bool valid_ped_vitality_source(const WorldEntity& e){return e.kind==WorldPed&&e.flags==1&&!e.animation&&!e.target&&((e.state==ped_vitality_alive_source&&e.health)||((e.state==ped_vitality_unknown_source||e.state==ped_vitality_dead_source)&&!e.health));}
inline bool tagged_ped_vitality_source(const WorldEntity& e){return e.kind==WorldPed&&(e.state&0xfff0u)==0x5600u;}
// Do not equate an unreadable or inconsistent living health with death.
inline bool observe_ped_vitality(WorldEntity& e,bool before,uint32_t health,bool after){e.health=0;e.state=ped_vitality_unknown_source;if(before!=after||health>65535u)return false;if(after){e.state=ped_vitality_dead_source;e.vx=e.vy=e.vz=0;return true;}if(!health)return false;e.health=uint16_t(health);e.state=ped_vitality_alive_source;return true;}
inline constexpr uint16_t host_world_peds=1,host_world_vehicles=2,host_world_all=3;
inline constexpr size_t host_world_max=112;
inline uint32_t host_world_u32(const uint8_t* b){return uint32_t(b[0])<<24|uint32_t(b[1])<<16|uint32_t(b[2])<<8|uint32_t(b[3]);}
inline void host_world_put32(uint8_t* b,uint32_t v){for(int i=0;i<4;++i)b[i]=uint8_t(v>>(24-8*i));}
struct HostWorldObservation{uint64_t recipient=0,incarnation=0,host=0;uint32_t epoch=0,request=0,committed=0;uint16_t flags=0,peds=0,cars=0;bool observation=false,strict=false;Clock::time_point seen{};bool vitality=false,age_verified=false;uint16_t age_ms=0;bool floor_known=false;uint32_t commit_floor=0;};
inline bool parse_host_world_observation(const uint8_t* b,size_t n,HostWorldObservation& out){
 const bool aged=n==host_world_age_status_size&&!std::memcmp(b,"LLW2DN02",8);
 if((!aged&&(n!=host_world_status_size||(std::memcmp(b,"LLW2DN00",8)&&std::memcmp(b,"LLW2DN01",8))))||b[50]>1||b[51]>1)return false;
 HostWorldObservation o{};o.recipient=get64(b+8);o.incarnation=get64(b+16);o.host=get64(b+24);o.epoch=host_world_u32(b+32);o.request=host_world_u32(b+36);o.committed=host_world_u32(b+40);o.flags=get16(b+44);o.peds=get16(b+46);o.cars=get16(b+48);o.observation=b[50]!=0;o.strict=b[51]!=0;
 if(!o.recipient||!o.incarnation||(o.flags&~host_world_all)||size_t(o.peds)+o.cars>host_world_max||(!o.observation&&(o.committed||o.flags||o.peds||o.cars))||(o.observation&&(!o.strict||!o.host||!o.epoch))||(o.peds&&!(o.flags&host_world_peds))||(o.cars&&!(o.flags&host_world_vehicles)))return false;
 o.vitality=aged||!std::memcmp(b,"LLW2DN01",8);if(aged){o.age_ms=get16(b+52);if((!o.observation&&o.age_ms)||o.age_ms>1200)return false;o.age_verified=o.observation;}out=o;return true;
}
inline std::array<uint8_t,host_world_poll_size> host_world_poll(uint64_t own,uint64_t incarnation,uint32_t request,bool vitality=false,bool aged=false){std::array<uint8_t,host_world_poll_size> b{};std::memcpy(b.data(),aged?"LLW2QRY2":vitality?"LLW2QRY1":"LLW2QRY0",8);put64(b.data()+8,own);put64(b.data()+16,incarnation);host_world_put32(b.data()+24,request);return b;}
inline bool host_world_scope(const HostWorldObservation& o,const HostStoryState& h,uint64_t own,uint64_t inc,Clock::time_point now){return own&&inc&&o.recipient==own&&o.incarnation==inc&&o.host==h.id&&o.epoch==h.epoch&&(!o.observation||!h.active)&&o.seen!=Clock::time_point{}&&now>=o.seen&&now-o.seen<=std::chrono::milliseconds(600);}
// QRY0/1/2 for one request can race through different host commits. Never
// trade a newer observation for an older age-bearing response. A terminal
// lease expiry retains its watermark, and a duplicate cannot renew source age.
inline bool accept_host_world_status(HostWorldObservation& current,HostWorldObservation next,uint32_t request,Clock::time_point sent,const HostStoryState& host,uint64_t own,uint64_t inc,Clock::time_point now){
 using namespace std::chrono;
 if(next.request!=request||sent==Clock::time_point{}||now<sent||now-sent>milliseconds(600))return false;
 next.seen=now;if(!host_world_scope(next,host,own,inc,now))return false;
 const bool same=current.recipient==next.recipient&&current.incarnation==next.incarnation&&current.host==next.host&&current.epoch==next.epoch;
 const bool same_request=same&&current.request==next.request;
 const bool floor=same&&(current.floor_known||current.observation);
 const uint32_t old_floor=current.floor_known?current.commit_floor:current.committed;
 const int32_t delta=floor&&next.observation?int32_t(next.committed-old_floor):0;
 if(floor&&next.observation&&(delta<0||(delta==0&&!current.observation)))return false;
 if(next.age_verified){const auto rtt=ceil<milliseconds>(now-sent).count();if(rtt<0||rtt+next.age_ms>=600)next.age_verified=false;else next.age_ms=uint16_t(next.age_ms+rtt);}
 if(same_request&&delta<=0){
  // In particular, a QRY0/1 response arriving after an accepted DN02 for
  // the same commit cannot overwrite its age or extend its local receipt.
  if(current.age_verified||(!next.age_verified&&(!next.vitality||current.vitality)))return false;
  if(!next.observation&&current.observation)return false;
 }
 next.vitality=next.vitality||(same&&current.vitality);
 next.floor_known=floor||next.observation;next.commit_floor=next.observation?next.committed:(floor?old_floor:0);
 current=next;return true;
}
// One opportunistic poll per newer independently bound cut. The marker is
// request scheduling only, not authority. Disjoint inc/host/epoch cannot
// inherit the previous commit watermark; serial ordering handles wrap.
class HostWorldPollCadence {
 uint64_t inc_=0,host_=0;uint32_t epoch_=0,commit_=0;bool marked_=false;
public:
 void clear(){*this={};}
 bool due(const HostWorldObservation& o,uint32_t commit)const{
  return o.observation&&o.strict&&o.incarnation&&o.host&&o.epoch&&int32_t(commit-o.committed)>0&&
   (!marked_||inc_!=o.incarnation||host_!=o.host||epoch_!=o.epoch||int32_t(commit-commit_)>0);
 }
 void mark(const HostWorldObservation& o,uint32_t commit){if(due(o,commit)){inc_=o.incarnation;host_=o.host;epoch_=o.epoch;commit_=commit;marked_=true;}}
};
// At the 75ms opportunistic interval, a 600ms valid response can have
// eight newer requests in flight. A bounded power-of-two ring of sixteen
// preserves that window across uint32 wrap; existing expiry, scope and
// superseded-request checks still apply.
class HostWorldPollWindow {
 struct Request {uint64_t own=0,inc=0,host=0;uint32_t epoch=0,request=0;bool active=false;Clock::time_point sent{};};
 std::array<Request,16> requests_{};
public:
 void clear(){requests_={};}
 void record(uint64_t own,uint64_t inc,const HostStoryState& h,uint32_t request,Clock::time_point sent){
  if(own&&inc&&sent!=Clock::time_point{})requests_[request%requests_.size()]={own,inc,h.id,h.epoch,request,h.active,sent};
 }
 bool accept(HostWorldObservation& current,HostWorldObservation next,const HostStoryState& h,uint64_t own,uint64_t inc,Clock::time_point now)const{
  const auto& r=requests_[next.request%requests_.size()];
  if(r.request!=next.request||!own||!inc||r.own!=own||r.inc!=inc||r.host!=h.id||r.epoch!=h.epoch||r.active!=h.active||r.sent==Clock::time_point{})return false;
  const bool same=current.recipient==own&&current.incarnation==inc&&current.host==h.id&&current.epoch==h.epoch;
  if(same&&current.seen!=Clock::time_point{}&&int32_t(next.request-current.request)<0)return false;
  return accept_host_world_status(current,next,r.request,r.sent,h,own,inc,now);
 }
};

inline std::vector<std::vector<uint8_t>> host_world_upload(uint64_t host,uint64_t inc,uint32_t epoch,uint32_t seq,uint16_t flags,const std::vector<WorldEntity>& records,bool vitality=false){
 if(!host||!inc||!epoch||(flags&~host_world_all)||records.size()>host_world_max||(!flags&&!records.empty()))return {};
 std::vector<uint64_t> ids;for(const auto& e:records){if((e.kind==WorldPed&&(vitality?!valid_ped_vitality_source(e):tagged_ped_vitality_source(e)))||!valid_world(e)||e.owner!=host||e.id==host||e.op!=WorldSpawn||!((e.kind==WorldPed&&e.flags==1&&(flags&host_world_peds))||(e.kind==WorldVehicle&&(flags&host_world_vehicles)))||std::find(ids.begin(),ids.end(),e.id)!=ids.end())return {};ids.push_back(e.id);}
 const size_t chunks=std::max<size_t>(1,(records.size()+world_max_records-1)/world_max_records);std::vector<std::vector<uint8_t>> out;
 for(size_t chunk=0;chunk<chunks;++chunk){const size_t start=chunk*world_max_records,end=std::min(start+world_max_records,records.size());std::vector<uint8_t> b(host_world_header+(end-start)*world_record_size);std::memcpy(b.data(),vitality?"LLW2UP01":"LLW2UP00",8);put64(b.data()+8,host);put64(b.data()+16,inc);host_world_put32(b.data()+24,epoch);host_world_put32(b.data()+28,seq);put16(b.data()+32,flags);put16(b.data()+34,uint16_t(end-start));put16(b.data()+36,uint16_t(chunk));put16(b.data()+38,uint16_t(chunks));for(size_t i=start;i<end;++i)encode_world_record(b.data()+host_world_header+(i-start)*world_record_size,records[i]);out.push_back(std::move(b));}return out;
}
// LLW2 region (optional datagrams, unknown to and ignored by older peers): the
// sphere a complete cut was taken in, so that "all members shown" can also mean
// "nothing else is there". omitted: live entities of the host outside the cut
// contract (police, mission, seated or player-owned), for diagnostics.
inline constexpr size_t host_world_region_up_size=52,host_world_region_down_size=60;
struct HostWorldRegion{float x=0,y=0,z=0,radius=0;uint16_t flags=0,omitted=0;uint32_t commit=0,epoch=0;uint64_t inc=0,host=0;Clock::time_point seen{};};
inline bool valid_host_world_region(const HostWorldRegion& r){return valid(Pose{r.x,r.y,r.z,0})&&std::isfinite(r.radius)&&r.radius>0&&r.radius<=500&&!(r.flags&~host_world_all);}
inline std::array<uint8_t,host_world_region_up_size> host_world_region_up(uint64_t host,uint64_t inc,uint32_t epoch,uint32_t seq,uint16_t flags,const HostWorldRegion& r){
 std::array<uint8_t,host_world_region_up_size> b{};std::memcpy(b.data(),"LLW2RG00",8);put64(b.data()+8,host);put64(b.data()+16,inc);host_world_put32(b.data()+24,epoch);host_world_put32(b.data()+28,seq);put16(b.data()+32,flags);put16(b.data()+34,r.omitted);
 const float v[]={r.x,r.y,r.z,r.radius};for(int i=0;i<4;++i)host_world_put32(b.data()+36+4*i,fbits(v[i]));return b;
}
inline bool parse_host_world_region(const uint8_t* b,size_t n,uint64_t own,HostWorldRegion& out){
 if(n!=host_world_region_down_size||std::memcmp(b,"LLW2RD00",8)||!own||get64(b+8)!=own)return false;
 HostWorldRegion r{};r.inc=get64(b+16);r.host=get64(b+24);r.epoch=host_world_u32(b+32);r.commit=host_world_u32(b+36);r.flags=get16(b+40);r.omitted=get16(b+42);
 float* v[]={&r.x,&r.y,&r.z,&r.radius};for(int i=0;i<4;++i){const uint32_t w=host_world_u32(b+44+4*i);std::memcpy(v[i],&w,4);}
 if(!r.inc||!r.host||r.host==own||!r.epoch||!r.commit||!valid_host_world_region(r))return false;out=r;return true;
}
// LLW2 seats (optional like the region): who sits in the vehicles of one cut.
// vehicle is the stable network ID of that same cut, serial the host's number
// for this very person, model their exact appearance, seat 0 the driver.
// A seat omitted from this observation is unknown, never proof of emptiness,
// unless the vehicle carries state 3: then every passenger seat was read.
// state 0: this person. 1: taken by someone the host does not share. 2: could
// not be read; with seat 15 that holds for every passenger seat of the vehicle.
// 3 (only seat 15): all passenger seats were read; an unlisted one is empty.
struct HostSeat{uint64_t vehicle=0;uint32_t serial=0,model=0;uint8_t seat=0,state=0;friend bool operator==(const HostSeat&,const HostSeat&)=default;};
inline constexpr size_t host_seat_up_header=36,host_seat_down_header=44,host_seat_record=20,host_seat_per_packet=56,host_seat_max=448;
inline constexpr uint8_t host_seat_person=0,host_seat_withheld=1,host_seat_unknown=2,host_seat_complete=3,host_seat_all_passengers=15;
struct HostSeatRoster{uint64_t inc=0,host=0;uint32_t epoch=0,commit=0;uint8_t chunks=0,mask=0;std::array<std::vector<HostSeat>,8> parts{};Clock::time_point first{},seen{};bool invalid=false;
 bool complete()const{return !invalid&&chunks&&mask==uint8_t((1u<<chunks)-1u);}};
inline bool valid_host_seat(const HostSeat& s){
 if(!s.vehicle)return false;
 if(s.state==host_seat_person)return s.serial&&s.model>0xffffu&&s.seat<=8;
 if(s.state==host_seat_complete)return !s.serial&&!s.model&&s.seat==host_seat_all_passengers;
 return !s.serial&&!s.model&&((s.state==host_seat_withheld&&s.seat>=1&&s.seat<=8)||(s.state==host_seat_unknown&&((s.seat>=1&&s.seat<=8)||s.seat==host_seat_all_passengers)));
}
inline bool unique_host_seats(const std::vector<HostSeat>& seats){for(size_t i=0;i<seats.size();++i)for(size_t j=0;j<i;++j)if((seats[i].serial&&seats[i].serial==seats[j].serial)||(seats[i].vehicle==seats[j].vehicle&&seats[i].seat==seats[j].seat))return false;return true;}
inline std::vector<std::vector<uint8_t>> host_seat_upload(uint64_t host,uint64_t inc,uint32_t epoch,uint32_t seq,const std::vector<HostSeat>& seats){
 if(!host||!inc||!epoch||!seq||seats.size()>host_seat_max||(!std::all_of(seats.begin(),seats.end(),valid_host_seat)||!unique_host_seats(seats)))return {};
 const size_t chunks=std::max<size_t>(1,(seats.size()+host_seat_per_packet-1)/host_seat_per_packet);std::vector<std::vector<uint8_t>> out;
 for(size_t c=0;c<chunks;++c){const size_t first=c*host_seat_per_packet,last=std::min(first+host_seat_per_packet,seats.size());std::vector<uint8_t> b(host_seat_up_header+(last-first)*host_seat_record);
  std::memcpy(b.data(),"LLW2ST00",8);put64(b.data()+8,host);put64(b.data()+16,inc);host_world_put32(b.data()+24,epoch);host_world_put32(b.data()+28,seq);put16(b.data()+32,uint16_t(last-first));b[34]=uint8_t(c);b[35]=uint8_t(chunks);
  for(size_t i=first;i<last;++i){auto* r=b.data()+host_seat_up_header+(i-first)*host_seat_record;put64(r,seats[i].vehicle);host_world_put32(r+8,seats[i].serial);host_world_put32(r+12,seats[i].model);r[16]=seats[i].seat;r[17]=seats[i].state;}
  out.push_back(std::move(b));}
 return out;
}
struct HostSeatPart{uint64_t inc=0,host=0;uint32_t epoch=0,commit=0;uint8_t index=0,chunks=0;std::vector<HostSeat> seats;};
inline bool parse_host_seats(const uint8_t* b,size_t n,uint64_t own,HostSeatPart& out){
 if(n<host_seat_down_header||std::memcmp(b,"LLW2SD00",8)||!own||get64(b+8)!=own||(n-host_seat_down_header)%host_seat_record)return false;
 HostSeatPart p{};p.inc=get64(b+16);p.host=get64(b+24);p.epoch=host_world_u32(b+32);p.commit=host_world_u32(b+36);const size_t count=get16(b+40);p.index=b[42];p.chunks=b[43];
 if(!p.inc||!p.host||p.host==own||!p.epoch||!p.commit||!p.chunks||p.chunks>8||p.index>=p.chunks||count!=(n-host_seat_down_header)/host_seat_record||count>host_seat_per_packet||(p.index+1<p.chunks&&count!=host_seat_per_packet)||(p.chunks>1&&!count))return false;
 for(size_t i=0;i<count;++i){const auto* r=b+host_seat_down_header+i*host_seat_record;HostSeat s{get64(r),host_world_u32(r+8),host_world_u32(r+12),r[16],r[17]};if(!valid_host_seat(s)||r[18]||r[19])return false;p.seats.push_back(s);}
 out=std::move(p);return true;
}
inline bool accept_host_seat_part(HostSeatRoster& r,HostSeatPart p,Clock::time_point now){
 if(!p.chunks||p.chunks>8||p.index>=p.chunks||p.seats.size()>host_seat_per_packet||!std::all_of(p.seats.begin(),p.seats.end(),valid_host_seat))return false;
 const bool same_scope=r.inc==p.inc&&r.host==p.host&&r.epoch==p.epoch;
 if(same_scope&&r.commit&&int32_t(p.commit-r.commit)<0)return false;
 if(!same_scope||r.commit!=p.commit){r={};r.inc=p.inc;r.host=p.host;r.epoch=p.epoch;r.commit=p.commit;r.chunks=p.chunks;r.first=now;}
 if(r.invalid)return false;if(r.chunks!=p.chunks){r.invalid=true;return false;}
 const uint8_t bit=uint8_t(1u<<p.index);
 if(r.mask&bit){if(r.parts[p.index]!=p.seats)r.invalid=true;return false;}
 if(now<r.first||now-r.first>std::chrono::milliseconds(400)){r.invalid=true;return false;}
 r.parts[p.index]=std::move(p.seats);r.mask|=bit;
 if(r.complete()){std::vector<HostSeat> all;for(const auto& part:r.parts)all.insert(all.end(),part.begin(),part.end());if(!unique_host_seats(all)){r.invalid=true;return false;}r.seen=now;}
 return true;
}
// LLW3 optional identity projection. Adapted from the architectural identity/seat
// relationship in GrandCoopIV (MIT, 04eabbbec) and diegoredi/iv-coop (MIT, 06741b5e); this is an independent
// encoding, not imported native code. These tokens are observational only.
// A seat projection uses the vehicle's LLW2 ID and its named seat serial.
// A standing ped or car uses its LLW2 entity ID, seat=255 and serial=0.
struct HostIdentityRow {uint64_t token=0,projection=0;uint32_t model=0,serial=0;uint8_t kind=0,seat=255;friend bool operator==(const HostIdentityRow&,const HostIdentityRow&)=default;};
// A token is only unique in this explicit scope, never a globally portable handle.
struct HostIdentityProjection{uint64_t incarnation=0,host=0;uint32_t epoch=0,commit=0;std::vector<HostIdentityRow> rows;};
inline constexpr size_t host_identity_row_size=28,host_identity_header=44,host_identity_per_packet=40,host_identity_max=560,host_identity_max_chunks=14;
// Optional explicit LLV3 transaction projection. Scope + claim sequence +
// named driver's vehicle instance must match; never a native authorization.
struct HostIdentityTransferReceipt{uint64_t inc=0,host=0,guest=0,old_id=0,new_id=0,token=0;uint32_t epoch=0,claim=0,model=0,instance=0,after_cut=0,nonce=0;uint8_t state=0;Clock::time_point seen{};};
inline bool parse_identity_transfer(const uint8_t* b,size_t n,uint64_t own,HostIdentityTransferReceipt& out){
 if(n!=92||std::memcmp(b,"LLW3TXDN",8)||get64(b+8)!=own||b[85]||b[86]||b[87])return false;
 HostIdentityTransferReceipt q{get64(b+16),get64(b+24),get64(b+32),get64(b+40),get64(b+48),get64(b+56),host_world_u32(b+64),host_world_u32(b+68),host_world_u32(b+72),host_world_u32(b+76),host_world_u32(b+80),host_world_u32(b+88),b[84],{}};
 if(!q.inc||!q.host||!q.guest||q.host==q.guest||(own!=q.host&&own!=q.guest)||!q.old_id||!q.token||!q.epoch||!q.claim||!q.model||!q.nonce||q.state<1||q.state>9||((q.state==4||q.state==6||q.state==7||q.state==8)&&!q.instance)||((q.state==7||q.state==8)&&q.new_id<=q.old_id)||(q.state==8)!=bool(q.after_cut))return false;
 out=q;return true;
}
inline bool valid_host_identity(const HostIdentityRow& v){return v.token&&v.projection&&v.model&&((v.kind==WorldPed&&v.serial&&v.seat<=8&&v.model>0xffff)||(v.seat==255&&!v.serial&&(v.kind==WorldPed||v.kind==WorldVehicle)));}
inline bool unique_host_identities(const std::vector<HostIdentityRow>& rows){std::unordered_set<uint64_t> tokens,entities;std::unordered_set<uint32_t> serials;for(const auto& v:rows)if(!valid_host_identity(v)||!tokens.insert(v.token).second||(v.serial?!serials.insert(v.serial).second:!entities.insert(v.projection).second))return false;return true;}
struct HostIdentityPart{uint64_t inc=0,host=0;uint32_t epoch=0,commit=0;uint8_t index=0,chunks=0;std::vector<HostIdentityRow> rows;};
inline std::vector<std::vector<uint8_t>> host_identity_upload(uint64_t host,uint64_t inc,uint32_t epoch,uint32_t seq,const std::vector<HostIdentityRow>& rows){
 if(!host||!inc||!epoch||!seq||rows.size()>host_identity_max||!unique_host_identities(rows))return {};
 const size_t chunks=std::max<size_t>(1,(rows.size()+host_identity_per_packet-1)/host_identity_per_packet);std::vector<std::vector<uint8_t>> out;
 for(size_t c=0;c<chunks;++c){const size_t first=c*host_identity_per_packet,last=std::min(first+host_identity_per_packet,rows.size());std::vector<uint8_t> b(host_identity_header+(last-first)*host_identity_row_size);
  std::memcpy(b.data(),"LLW3IDUP",8);put64(b.data()+8,host);put64(b.data()+16,inc);put64(b.data()+24,host);host_world_put32(b.data()+32,epoch);host_world_put32(b.data()+36,seq);put16(b.data()+40,uint16_t(last-first));b[42]=uint8_t(c);b[43]=uint8_t(chunks);
  for(size_t j=first;j<last;++j){const auto& v=rows[j];auto* q=b.data()+host_identity_header+(j-first)*host_identity_row_size;put64(q,v.token);put64(q+8,v.projection);host_world_put32(q+16,v.model);host_world_put32(q+20,v.serial);q[24]=v.kind;q[25]=v.seat;}
  out.push_back(std::move(b));}return out;
}
inline bool parse_host_identity(const uint8_t* b,size_t n,uint64_t own,HostIdentityPart& out){
 if(n<host_identity_header||std::memcmp(b,"LLW3IDDN",8)||get64(b+8)!=own)return false;
 HostIdentityPart p{};p.inc=get64(b+16);p.host=get64(b+24);p.epoch=host_world_u32(b+32);p.commit=host_world_u32(b+36);size_t count=get16(b+40);p.index=b[42];p.chunks=b[43];
 if(!p.inc||!p.host||p.host==own||!p.epoch||!p.commit||!p.chunks||p.chunks>host_identity_max_chunks||p.index>=p.chunks||count>host_identity_per_packet||n!=host_identity_header+count*host_identity_row_size||(p.index+1<p.chunks&&count!=host_identity_per_packet)||(p.chunks>1&&!count))return false;
 for(size_t j=0;j<count;++j){const auto* q=b+host_identity_header+j*host_identity_row_size;HostIdentityRow v{get64(q),get64(q+8),host_world_u32(q+16),host_world_u32(q+20),q[24],q[25]};if(!valid_host_identity(v)||q[26]||q[27])return false;p.rows.push_back(v);}out=std::move(p);return true;
}
struct HostIdentityRoster{uint64_t inc=0,host=0;uint32_t epoch=0,commit=0;uint16_t mask=0;uint8_t chunks=0;bool invalid=false;Clock::time_point first{},seen{};std::array<std::vector<HostIdentityRow>,host_identity_max_chunks> parts{};
 bool complete()const{return !invalid&&chunks&&mask==uint16_t((1u<<chunks)-1u);}
 bool accept(HostIdentityPart p,Clock::time_point now){const bool scope=inc==p.inc&&host==p.host&&epoch==p.epoch;if(scope&&commit&&int32_t(p.commit-commit)<0)return false;if(!scope||commit!=p.commit){*this={};inc=p.inc;host=p.host;epoch=p.epoch;commit=p.commit;chunks=p.chunks;first=now;}if(invalid)return false;if(chunks!=p.chunks){invalid=true;return false;}const uint16_t bit=uint16_t(1u<<p.index);if(mask&bit){if(parts[p.index]!=p.rows)invalid=true;return false;}if(now<first||now-first>std::chrono::milliseconds(400)){invalid=true;return false;}parts[p.index]=std::move(p.rows);mask|=bit;if(complete()){std::vector<HostIdentityRow> all;for(auto& part:parts)all.insert(all.end(),part.begin(),part.end());if(!unique_host_identities(all)){invalid=true;return false;}seen=now;}return true;}
};
// Guest: the newest host cut it holds completely, with the region it covers.
struct HostWorldCoverage{uint32_t commit=0;uint16_t flags=0;HostWorldRegion region{};std::vector<WorldEntity> records;};
#ifdef LLMP_QA_ENTITY_EVIDENCE
// Explicitly compiled QA only: no code or state in ordinary builds.
namespace qa {
struct Scope {uint64_t incarnation=0,host=0;uint32_t epoch=0,commit=0;};
inline bool valid_scope(Scope s){return s.incarnation&&s.host&&s.epoch&&s.commit;}
struct IdEvidence {Scope scope;size_t offered=0,verified=0;uint64_t offered_hash=0,verified_hash=0;std::array<uint64_t,4> missing{};size_t missing_count=0;};
// Sorted IDs, explicit little-endian bytes. Non-cryptographic correlation only.
inline uint64_t digest(const std::vector<uint64_t>& sorted){uint64_t h=14695981039346656037ull;for(uint64_t id:sorted)for(unsigned j=0;j<8;++j){h^=uint8_t(id>>(8*j));h*=1099511628211ull;}return h;}
inline bool normalize(std::vector<uint64_t>& ids){if(ids.size()>host_world_max)return false;std::sort(ids.begin(),ids.end());return (ids.empty()||ids.front()!=0)&&std::adjacent_find(ids.begin(),ids.end())==ids.end();}
inline std::optional<IdEvidence> summarize(Scope scope,std::vector<uint64_t> offered,std::vector<uint64_t> verified){
 if(!valid_scope(scope)||!normalize(offered)||!normalize(verified)||!std::includes(offered.begin(),offered.end(),verified.begin(),verified.end()))return {};
 IdEvidence e{scope,offered.size(),verified.size(),digest(offered),digest(verified)};
 for(auto id:offered)if(!std::binary_search(verified.begin(),verified.end(),id)){if(e.missing_count<e.missing.size())e.missing[e.missing_count]=id;++e.missing_count;}
 return e;
}
// Caller supplies a *current complete* coverage obtained from Client and the
// exact vectors from verified_records(), not raw/merely allocated handles.
// Matches guest_world_readback's predicate, intentionally NOT the ACK predicate.
inline std::optional<IdEvidence> readback(bool membership,const std::optional<HostWorldCoverage>& c,const std::vector<WorldEntity>& peds,const std::vector<WorldEntity>& cars){
 if(!membership||!c||c->commit!=c->region.commit||c->flags!=host_world_all||c->region.flags!=host_world_all||c->records.size()>host_world_max||peds.size()>host_world_max||cars.size()>host_world_max)return {};
 const Scope s{c->region.inc,c->region.host,c->region.epoch,c->commit};
 if(!valid_scope(s))return {};
 std::vector<uint64_t> offered,verified;
 for(const auto& r:c->records){
  if(r.owner!=s.host||(r.kind!=WorldPed&&r.kind!=WorldVehicle))return {};
  offered.push_back(r.id);const auto& got=r.kind==WorldPed?peds:cars;
  if(std::any_of(got.begin(),got.end(),[&](const WorldEntity& e){return e.id==r.id&&e.owner==r.owner&&e.kind==r.kind&&e.model==r.model&&e.flags==r.flags&&e.x==r.x&&e.y==r.y&&e.z==r.z;}))verified.push_back(r.id);
 }
 return summarize(s,std::move(offered),std::move(verified));
}
inline std::string scope_line(Scope s){return " inc="+std::to_string(s.incarnation)+" host="+std::to_string(s.host)+" epoch="+std::to_string(s.epoch)+" commit="+std::to_string(s.commit);}
// The caller names the evidence stage; no implicit equivalence of ACK IDs and readback IDs.
enum class Stage {Readback,ReceiptSent};
inline std::string line(Stage stage,const std::optional<IdEvidence>& e){
 std::string out=stage==Stage::Readback?"LLMP QA readback":"LLMP QA receipt-sent";
 if(!e)return out+" unavailable";
 out+=scope_line(e->scope)+" offered="+std::to_string(e->offered)+" matched="+std::to_string(e->verified)+" offered_hash="+std::to_string(e->offered_hash)+" matched_hash="+std::to_string(e->verified_hash)+" missing="+std::to_string(e->missing_count)+" first_missing=";
 for(size_t i=0;i<std::min(e->missing_count,e->missing.size());++i){if(i)out+=",";out+=std::to_string(e->missing[i]);}
 return out+" drawing=unverified";
}
// Only call after successful existing send(), with exact packet snapshot/seq.
inline std::string receipt_line(uint32_t snapshot,uint32_t ack_seq,const std::optional<IdEvidence>& evidence){
 if(!snapshot||!ack_seq||!evidence)return "LLMP QA receipt-sent unavailable";
 return line(Stage::ReceiptSent,evidence)+" snapshot="+std::to_string(snapshot)+" ack_seq="+std::to_string(ack_seq);
}
// Ambient NPC roster is LLW2, NOT a player-passenger LLN3 claim.
inline std::string host_seat_line(Scope s,const std::optional<HostSeat>& row){
 if(!valid_scope(s))return "LLMP QA host-seat scope-unavailable";
 std::string out="LLMP QA host-seat roster-received (sample)"+scope_line(s);
 if(!row||!valid_host_seat(*row))return out+" observation=unknown";
 return out+" vehicle="+std::to_string(row->vehicle)+" serial="+std::to_string(row->serial)+" model="+std::to_string(row->model)+" seat="+std::to_string(row->seat)+" state="+std::to_string(row->state)+" native-seat=unverified";
}
enum class SeatEvent{ClaimSent,EchoAccepted,EchoRevoked,OnFootSent,OnFootEcho,Held,Disconnect};
inline const char* seat_event_name(SeatEvent e){switch(e){case SeatEvent::ClaimSent:return "claim-sent";case SeatEvent::EchoAccepted:return "echo-accepted";case SeatEvent::EchoRevoked:return "echo-revoked";case SeatEvent::OnFootSent:return "on-foot-sent";case SeatEvent::OnFootEcho:return "on-foot-echo";case SeatEvent::Held:return "held";case SeatEvent::Disconnect:return "disconnect";}return "unknown";}
// Pose contains coordinates: intentionally permit only the numeric seat tuple.
// peer is an ephemeral gameplay identity, never an address, nickname or account.
// Event supplied by already-executed existing branch; does not decide acceptance.
inline bool echo_event(SeatEvent e){return e==SeatEvent::EchoAccepted||e==SeatEvent::EchoRevoked||e==SeatEvent::OnFootEcho;}
// LLN3 seat generation is scoped by incarnation/host/epoch; LLW2 commit is
// merely an observed world cut, and can be absent or change within that epoch.
inline bool seat_scope_known(Scope s){return s.incarnation&&s.host&&s.epoch;}
inline bool same_seat_scope(Scope a,Scope b){return seat_scope_known(a)&&seat_scope_known(b)&&a.incarnation==b.incarnation&&a.host==b.host&&a.epoch==b.epoch;}
inline std::string seat_scope_line(const char* label,Scope s){const std::string k=" "+std::string(label)+"_";return k+"inc="+std::to_string(s.incarnation)+k+"host="+std::to_string(s.host)+k+"epoch="+std::to_string(s.epoch)+k+"cut="+std::to_string(s.commit);}
inline std::string seat_tuple_line(uint64_t peer,uint32_t seq,Pose p){return " peer="+std::to_string(peer)+" pose_seq="+std::to_string(seq)+" owner="+std::to_string(p.owner)+" car_kind="+std::to_string(p.car)+" instance="+std::to_string(p.vehicle)+" seat="+std::to_string(p.seat)+" native-seat=unverified relay-reset=unverified";}
inline std::string player_seat_line(Scope s,uint64_t peer,uint32_t seq,SeatEvent event,Pose p){
 if(echo_event(event))return "LLMP QA player-seat event=unknown-echo reason=missing-send-witness native-seat=unverified relay-reset=unverified";
 const bool sent=event==SeatEvent::ClaimSent||event==SeatEvent::OnFootSent;
 std::string out="LLMP QA player-seat event="+std::string(seat_event_name(event));
 if(!seat_scope_known(s))out+=" scope=unavailable";out+=seat_scope_line(sent?"send":"observe",s);
 return out+seat_tuple_line(peer,seq,p);
}
enum class EchoClass:uint8_t {NotEcho,Current,Historical,Unknown};
struct EchoEvidence{EchoClass state=EchoClass::Unknown;bool stale=false,scope_changed=false;std::optional<int64_t> age_ms{};};
inline EchoEvidence classify_echo(Scope sent,Scope observed,Clock::time_point at,Clock::time_point now){
 EchoEvidence e{};
 if(at!=Clock::time_point{}&&now>=at){e.age_ms=std::chrono::ceil<std::chrono::milliseconds>(now-at).count();e.stale=!remote_pose_fresh(at,now);}
 const bool known=seat_scope_known(sent)&&seat_scope_known(observed);
 e.scope_changed=known&&!same_seat_scope(sent,observed);
 if(!known||!e.age_ms)return e;
 e.state=e.stale||e.scope_changed?EchoClass::Historical:EchoClass::Current;return e;
}
inline std::string player_echo_line(Scope sent,Scope observed,Clock::time_point at,Clock::time_point now,uint64_t peer,uint32_t seq,SeatEvent event,Pose p){
 const auto e=classify_echo(sent,observed,at,now);const bool current=echo_event(event)&&e.state==EchoClass::Current;
 std::string out="LLMP QA player-seat event="+std::string(current?seat_event_name(event):e.state==EchoClass::Historical?"historical-echo":"unknown-echo");
 if(!current)out+=" kind="+std::string(seat_event_name(event));
 out+=" evidence="+std::string(current?"current":e.state==EchoClass::Historical?"historical":"unknown");
 if(e.stale)out+=" stale=1";if(e.scope_changed)out+=" scope-changed=1";
 out+=seat_scope_line("send",sent)+seat_scope_line("observe",observed)+" age_ms="+(e.age_ms?std::to_string(*e.age_ms):std::string("unknown"));
 return out+seat_tuple_line(peer,seq,p);
}
// Optional QA-only log budget. One process-local instance, never exported or reset
// on reconnect. A capped run reports incomplete evidence; not a runtime gate.
struct Budget {unsigned remaining=256;bool take(){if(!remaining)return false;--remaining;return true;}};

// Local sink installed only by the explicit QA build. Never part of normal builds.
// Independent category quotas keep roster/receipt traffic from starving player events.
enum class Channel:size_t {Readback,Receipt,Roster,Player};
using Sink=void(*)(const std::string&);
struct SeatKey {
 uint64_t incarnation=0,host=0,peer=0,owner=0;uint32_t epoch=0,kind=0,instance=0,seat=0;SeatEvent event{};
 // A historical/unknown echo must never suppress later fresh same-seat proof.
 uint64_t send_inc=0,send_host=0;uint32_t send_epoch=0;EchoClass echo_class=EchoClass::NotEcho;bool stale=false,scope_changed=false;
 friend bool operator==(const SeatKey&,const SeatKey&)=default;
};
struct Trace {
 std::mutex mutex;Sink sink=nullptr;std::array<unsigned,4> remaining{64,96,32,64};
 Clock::time_point last_receipt{},last_roster{};std::optional<SeatKey> sent_key,echo_key,life_key;
};
inline Trace& trace(){static Trace t;return t;}
inline void install_sink(Sink sink) noexcept {try{auto& t=trace();std::lock_guard lock(t.mutex);t.sink=sink;}catch(...) {}}
inline Sink reserve(Channel channel,Clock::time_point now={},const SeatKey* key=nullptr,bool roster_continuation=false) noexcept {
 try{auto& t=trace();std::lock_guard lock(t.mutex);auto& left=t.remaining[size_t(channel)];if(!t.sink||!left)return nullptr;
  if(channel==Channel::Receipt){if(t.last_receipt!=Clock::time_point{}&&(now<t.last_receipt||now-t.last_receipt<std::chrono::seconds(1)))return nullptr;t.last_receipt=now;}
  if(channel==Channel::Roster&&!roster_continuation){if(t.last_roster!=Clock::time_point{}&&(now<t.last_roster||now-t.last_roster<std::chrono::seconds(5)))return nullptr;t.last_roster=now;}
  if(key){auto& prev=(key->event==SeatEvent::ClaimSent||key->event==SeatEvent::OnFootSent)?t.sent_key:(key->event==SeatEvent::Held||key->event==SeatEvent::Disconnect)?t.life_key:t.echo_key;
   if(prev&&*prev==*key)return nullptr;prev=*key;
   if(key->event==SeatEvent::ClaimSent)t.echo_key.reset();
   if(key->event==SeatEvent::Held||key->event==SeatEvent::Disconnect){t.sent_key.reset();t.echo_key.reset();}
   else t.life_key.reset();
  }
  --left;return t.sink;
 }catch(...) {return nullptr;}
}
inline void emit_readback(bool member,const std::optional<HostWorldCoverage>& c,const std::vector<WorldEntity>& peds,const std::vector<WorldEntity>& cars) noexcept {
 if(const auto sink=reserve(Channel::Readback)){try{sink(line(Stage::Readback,readback(member,c,peds,cars)));}catch(...) {}}
}
inline void emit_receipt(Scope scope,uint32_t snapshot,uint32_t ack_seq,const std::vector<uint64_t>& offered,const std::vector<uint64_t>& ids,Clock::time_point now) noexcept {
 if(const auto sink=reserve(Channel::Receipt,now)){try{sink(receipt_line(snapshot,ack_seq,summarize(scope,offered,ids)));}catch(...) {}}
}
inline void emit_roster(const HostSeatRoster& r,Clock::time_point now) noexcept {
 if(!r.complete())return;const auto first=reserve(Channel::Roster,now);if(!first)return;
 try{const Scope s{r.inc,r.host,r.epoch,r.commit};size_t count=0;for(const auto& part:r.parts)for(const auto& row:part){if(count==4)return;
   const auto sink=count?reserve(Channel::Roster,now,nullptr,true):first;if(!sink)return;sink(host_seat_line(s,row));++count;}
  if(!count)first("LLMP QA host-seat roster-received empty"+scope_line(s)+" native-seat=unverified");
 }catch(...) {}
}
inline bool named_claim(Pose p){return p.car&&p.owner&&p.seat&&p.vehicle;}
inline bool foot_tuple(Pose p){return !p.car&&!p.owner&&!p.seat&&!p.vehicle;}
inline void emit_player(Scope s,uint64_t peer,uint32_t seq,SeatEvent event,Pose p) noexcept {
 if(echo_event(event))return; // echo requires original successful-send scope and timestamp
 const SeatKey key{s.incarnation,s.host,peer,p.owner,s.epoch,p.car,p.vehicle,p.seat,event};
 if(const auto sink=reserve(Channel::Player,{},&key)){try{sink(player_seat_line(s,peer,seq,event,p));}catch(...) {}}
}
inline void emit_echo(Scope sent,Scope observed,Clock::time_point at,Clock::time_point now,uint64_t peer,uint32_t seq,SeatEvent event,Pose p) noexcept {
 if(!echo_event(event))return;
 const auto e=classify_echo(sent,observed,at,now);
 const SeatKey key{observed.incarnation,observed.host,peer,p.owner,observed.epoch,p.car,p.vehicle,p.seat,event,sent.incarnation,sent.host,sent.epoch,e.state,e.stale,e.scope_changed};
 if(const auto sink=reserve(Channel::Player,{},&key)){try{sink(player_echo_line(sent,observed,at,now,peer,seq,event,p));}catch(...) {}}
}
}
#endif

// LLW2 guest receipt: what a guest holds of the host's current cut. Only the
// host receives the relay's collected receipts; they never authorize deletion.
inline constexpr size_t host_world_ack_size=52,host_world_binding_size=48,host_world_receipt_header=28,host_world_receipt_record=18,host_world_receipt_max=8;
// applied/eligible are relay-computed for the named commit within the guest's interest.
struct HostWorldReceipt{uint64_t guest=0;uint32_t committed=0;uint16_t applied=0,eligible=0,age_ms=0;};
struct HostWorldReceipts{uint64_t incarnation=0;uint32_t epoch=0;std::vector<HostWorldReceipt> guests;Clock::time_point seen{};};
// The listed IDs are the replicas this guest actually holds; the relay counts
// only those in its current committed cut.
// committed: the relay sequence the guest observed for the cut it applied.
inline std::vector<uint8_t> host_world_ack(uint64_t guest,uint64_t inc,uint64_t host,uint32_t epoch,uint32_t seq,uint32_t snapshot,uint32_t committed,const std::vector<uint64_t>& applied,uint16_t received){
 if(!seq||!snapshot||!committed||applied.size()>host_world_max||applied.size()>received)return {};
 std::vector<uint8_t> b(host_world_ack_size+8*applied.size());std::memcpy(b.data(),"LLW2AK00",8);put64(b.data()+8,guest);put64(b.data()+16,inc);put64(b.data()+24,host);host_world_put32(b.data()+32,epoch);host_world_put32(b.data()+36,seq);host_world_put32(b.data()+40,snapshot);host_world_put32(b.data()+44,committed);put16(b.data()+48,uint16_t(applied.size()));put16(b.data()+50,received);
 for(size_t i=0;i<applied.size();++i)put64(b.data()+host_world_ack_size+8*i,applied[i]);return b;
}
inline bool parse_host_world_receipts(const uint8_t* b,size_t n,uint64_t own,HostWorldReceipts& out){
 if(n<host_world_receipt_header||std::memcmp(b,"LLW2RC00",8)||(n-host_world_receipt_header)%host_world_receipt_record||(n-host_world_receipt_header)/host_world_receipt_record>host_world_receipt_max||get64(b+8)!=own||!own)return false;
 HostWorldReceipts r{};r.incarnation=get64(b+16);r.epoch=host_world_u32(b+24);if(!r.incarnation||!r.epoch)return false;
 for(size_t o=host_world_receipt_header;o<n;o+=host_world_receipt_record){HostWorldReceipt g{get64(b+o),host_world_u32(b+o+8),get16(b+o+12),get16(b+o+14),get16(b+o+16)};
  if(!g.guest||g.guest==own||g.applied>g.eligible||g.eligible>host_world_max)return false;r.guests.push_back(g);}
 out=std::move(r);return true;
}
// LLW2SN00: relay binding of one LLW1 snapshot round to the host cut it
// carries for this recipient, with the exact member IDs.
struct HostWorldBinding{uint64_t inc=0,host=0;uint32_t epoch=0,snapshot=0,commit=0;std::vector<uint64_t> ids;Clock::time_point seen{};};
inline bool parse_host_world_binding(const uint8_t* b,size_t n,uint64_t own,HostWorldBinding& out){
 if(n<host_world_binding_size||std::memcmp(b,"LLW2SN00",8)||(n-host_world_binding_size)%8||!own||get64(b+8)!=own)return false;
 HostWorldBinding v{};v.inc=get64(b+16);v.host=get64(b+24);v.epoch=host_world_u32(b+32);v.snapshot=host_world_u32(b+36);v.commit=host_world_u32(b+40);
 const size_t count=get16(b+44);if(count!=(n-host_world_binding_size)/8||count>host_world_max||!v.inc||!v.host||v.host==own||!v.epoch||!v.snapshot||!v.commit||b[46]||b[47])return false;
 for(size_t i=0;i<count;++i){const uint64_t id=get64(b+host_world_binding_size+8*i);if(!id||(i&&id<=v.ids.back()))return false;v.ids.push_back(id);}
 out=std::move(v);return true;
}
// F10 is a local readback/transport diagnostic, not screen rendering proof.
struct SharedWorldStatus {bool enabled=false,host=false,guest=false,confirmed=false,thinned=false,current_cut=false,omitted=false;const char* cut="idle";uint32_t sent_peds=0,sent_cars=0,offered=0,shown=0,drivers=0,passengers=0;Clock::time_point at{};bool previous_frame=false;};
// Transport membership can be held while the latest region/cut is unavailable.
// Count only exact records from current complete coverage which were read back
// this frame. A native tick skipped for unavailable car natives supplies none.
inline void guest_world_readback(SharedWorldStatus& w,bool membership,const std::optional<HostWorldCoverage>& cover,
                                 const std::vector<WorldEntity>& peds,const std::vector<WorldEntity>& cars){
 w.confirmed=membership;w.current_cut=false;w.omitted=false;w.offered=w.shown=0;
 if(!membership||!cover)return;
 w.current_cut=true;w.omitted=cover->region.omitted!=0;w.offered=uint32_t(cover->records.size());
 for(const auto& record:cover->records){
  const auto& got=record.kind==WorldPed?peds:cars;
  if(std::any_of(got.begin(),got.end(),[&](const WorldEntity& e){return e.id==record.id&&e.owner==record.owner&&e.kind==record.kind&&e.model==record.model&&e.flags==record.flags&&e.x==record.x&&e.y==record.y&&e.z==record.z;}))++w.shown;
 }
}
inline SharedWorldStatus& shared_world_status(){static SharedWorldStatus s;return s;}
// Mac menu runs before this frame's scene and readback checks. It may show
// the previous completed frame only as historical, never as current proof.
// Early exits expire the entire local diagnostic (no native callbacks).
struct MacSharedWorldStatusFrame {
 SharedWorldStatus& status;bool completed=false;
 explicit MacSharedWorldStatusFrame(SharedWorldStatus& w):status(w){status.previous_frame=true;}
 MacSharedWorldStatusFrame(const MacSharedWorldStatusFrame&)=delete;
 void complete(){status.previous_frame=false;completed=true;}
 ~MacSharedWorldStatusFrame(){if(!completed){const bool enabled=status.enabled;status={};status.enabled=enabled;}}
};
// LLV1: hand-over of a parked host car to one guest; see llmp_host_car.h and
// dedicated-server/host_car_claim.go.
inline constexpr uint8_t host_car_ask=1,host_car_give_up=2;
inline constexpr uint8_t host_car_pending=1,host_car_granted=2,host_car_refused=3,host_car_taken=4,host_car_ended=5;
inline constexpr size_t host_car_up_size=56,host_car_state_size=64;
inline constexpr uint8_t host_car_returning=6,host_car_bound=7,host_car_applied=8,host_car_failed=9;
struct HostCarClaim{uint64_t inc=0,host=0,guest=0;uint32_t epoch=0,seq=0;uint64_t entity=0;uint8_t state=0;Clock::time_point seen{};bool return_capable=false;};
struct HostCarReturnScope{uint64_t inc=0,host=0,guest=0;uint32_t epoch=0,seq=0;uint64_t old_id=0;};
struct HostCarReturnBinding{uint64_t inc=0,host=0,guest=0,old_id=0,new_id=0;uint32_t epoch=0,seq=0,cut=0,model=0,driver_instance=0;uint16_t age_ms=0;uint8_t state=0;Clock::time_point seen{};};
inline bool host_car_return_opted_in(){const char* v=std::getenv("LLMP_SYNC_TAKE_HOST_CARS");return v&&std::strcmp(v,"1")==0;}
inline bool same_car_return(const HostCarReturnBinding& a,const HostCarReturnBinding& b){return a.inc==b.inc&&a.host==b.host&&a.guest==b.guest&&a.old_id==b.old_id&&a.new_id==b.new_id&&a.epoch==b.epoch&&a.seq==b.seq&&a.model==b.model&&a.driver_instance==b.driver_instance;}
inline bool valid_car_return(const HostCarReturnBinding& b){return b.inc&&b.host&&b.guest&&b.host!=b.guest&&b.old_id&&b.new_id&&b.new_id>b.old_id&&b.epoch&&b.seq&&b.cut&&car_id(b.model)&&b.driver_instance;}
inline bool fresh_car_return(const HostCarReturnBinding& b,Clock::time_point now){return b.seen!=Clock::time_point{}&&now>=b.seen&&now-b.seen+std::chrono::milliseconds(b.age_ms)<=std::chrono::milliseconds(600);}
struct HostCarReturnCaps{uint64_t recipient=0,inc=0,host=0;uint32_t epoch=0,nonce=0;uint8_t flags=0;Clock::time_point seen{};};
inline std::array<uint8_t,32> host_car_return_query(uint64_t own,uint64_t inc,uint32_t nonce){std::array<uint8_t,32>b{};std::memcpy(b.data(),"LLV3QRY0",8);put64(b.data()+8,own);put64(b.data()+16,inc);host_world_put32(b.data()+24,nonce);b[28]=1;return b;}
inline bool parse_host_car_return_caps(const uint8_t* b,size_t n,HostCarReturnCaps& out){if(n!=48||std::memcmp(b,"LLV3CAP0",8)||b[40]&~3u)return false;for(size_t i=41;i<n;++i)if(b[i])return false;HostCarReturnCaps c{get64(b+8),get64(b+16),get64(b+24),host_world_u32(b+32),host_world_u32(b+36),b[40],{}};if(!c.recipient||!c.inc||!c.host||!c.epoch||!c.nonce||((c.flags&2)&&!(c.flags&1)))return false;out=c;return true;}
inline bool accept_host_car_return_caps(HostCarReturnCaps& current,HostCarReturnCaps next,uint64_t own,uint64_t inc,const HostStoryState& h,uint32_t outstanding,Clock::time_point asked,Clock::time_point now){
 if(!own||!inc||h.active||next.recipient!=own||next.inc!=inc||next.host!=h.id||next.epoch!=h.epoch||!outstanding||next.nonce!=outstanding||asked==Clock::time_point{}||now<asked||now-asked>std::chrono::milliseconds(1500)||(current.inc==inc&&current.host==h.id&&current.epoch==h.epoch&&current.nonce==next.nonce))return false;
 next.seen=now;current=next;return true;
}
inline std::array<uint8_t,72> host_car_return_map(const HostCarReturnBinding& c,bool ack=false){std::array<uint8_t,72>b{};std::memcpy(b.data(),ack?"LLV3ACK0":"LLV3MAP0",8);put64(b.data()+8,ack?c.guest:c.host);put64(b.data()+16,c.inc);put64(b.data()+24,ack?c.host:c.guest);put64(b.data()+32,c.old_id);put64(b.data()+40,c.new_id);host_world_put32(b.data()+48,c.epoch);host_world_put32(b.data()+52,c.seq);host_world_put32(b.data()+56,c.cut);host_world_put32(b.data()+60,c.model);host_world_put32(b.data()+64,c.driver_instance);if(ack)b[68]=c.state;return b;}
inline bool parse_host_car_return(const uint8_t* b,size_t n,uint64_t own,HostCarReturnBinding& out){if(n!=80||std::memcmp(b,"LLV3RET0",8)||!own||get64(b+8)!=own||b[79])return false;HostCarReturnBinding c{get64(b+16),get64(b+24),get64(b+32),get64(b+40),get64(b+48),host_world_u32(b+56),host_world_u32(b+60),host_world_u32(b+64),host_world_u32(b+68),host_world_u32(b+72),get16(b+76),b[78],{}};if(!valid_car_return(c)||(own!=c.guest&&own!=c.host)||c.age_ms>600||c.state<host_car_bound||c.state>host_car_failed)return false;out=c;return true;}
inline bool terminal_host_car(uint8_t state){return state==host_car_refused||state==host_car_ended||state==host_car_applied||state==host_car_failed;}
inline bool accept_host_car_claim(HostCarClaim& slot,HostCarClaim c,Clock::time_point now){
 c.seen=now;if(slot.guest!=c.guest||slot.inc!=c.inc||slot.host!=c.host||slot.epoch!=c.epoch||int32_t(c.seq-slot.seq)>0){slot=c;return true;}
 if(c.seq!=slot.seq||c.return_capable!=slot.return_capable||(c.return_capable&&c.entity!=slot.entity))return false;
 if(!c.return_capable){if(c.state>=slot.state){slot=c;return true;}return false;}
 if(terminal_host_car(slot.state)||c.state<slot.state)return false;
 // A same nonterminal state is the relay heartbeat for multi-second entry;
 // it cannot renew the separate age-stamped return binding.
 slot=c;return true;
}
// Same mapping may be re-bound only to a newer coherent cut before a local
// disposition. Duplicate and terminal notices never refresh the age witness.
inline bool accept_host_car_return_binding(HostCarReturnBinding& slot,HostCarReturnBinding c,Clock::time_point now){
 if(!slot.seq){c.seen=now;slot=c;return true;}
 if(!same_car_return(slot,c)||int32_t(c.cut-slot.cut)<0||slot.state>=host_car_applied||c.state<slot.state||(c.cut==slot.cut&&c.state==slot.state))return false;
 c.seen=now;slot=c;return true;
}
inline std::array<uint8_t,host_car_up_size> host_car_packet(const char* magic,const HostCarClaim& c,uint8_t op){
 std::array<uint8_t,host_car_up_size> b{};std::memcpy(b.data(),magic,8);put64(b.data()+8,c.guest);put64(b.data()+16,c.inc);put64(b.data()+24,c.host);
 host_world_put32(b.data()+32,c.epoch);host_world_put32(b.data()+36,c.seq);put64(b.data()+40,c.entity);b[48]=op;return b;
}
inline bool parse_host_car_state(const uint8_t* b,size_t n,uint64_t own,HostCarClaim& out){
 const bool v3=n==host_car_state_size&&!std::memcmp(b,"LLV3ST00",8);if(n!=host_car_state_size||(!v3&&std::memcmp(b,"LLV1ST00",8))||!own||get64(b+8)!=own)return false;
 for(size_t i=57;i<n;++i)if(b[i])return false;
 HostCarClaim c{get64(b+16),get64(b+24),get64(b+32),host_world_u32(b+40),host_world_u32(b+44),get64(b+48),b[56],{},v3};
 if(!c.inc||!c.host||!c.guest||c.guest==c.host||(own!=c.host&&own!=c.guest)||!c.epoch||!c.seq||!c.entity||c.state<host_car_pending||c.state>(v3?host_car_failed:host_car_ended))return false;
 out=c;return true;
}
// Acknowledged local host active-state edges (public collaboration origin
// 20c5e2e27cb86b6c7c4407ff52bffce383e76abf). Keep new mission effects
// suspended until an actual relay epoch acknowledges queued transitions.
class StorySampleQueue {
 std::array<bool,8> pending_{};size_t count_=0;
 bool observed_=false,observed_active_=false,awaiting_=false,overflow_=false;
 uint32_t edge_epoch_=0;Clock::time_point sent_{};
 void pop(){for(size_t i=1;i<count_;++i)pending_[i-1]=pending_[i];if(count_)--count_;awaiting_=false;}
 void discard(){count_=0;observed_=awaiting_=overflow_=false;edge_epoch_=0;}
public:
 bool pending()const{return count_||awaiting_||overflow_;}
 bool next(uint64_t own,const HostStoryState& h,bool active,Clock::time_point now,bool& sample){
  using namespace std::chrono;
  if(!own||(sent_!=Clock::time_point{}&&now<sent_))return false;
  if(h.id!=own){discard();}
  else{
   if(!observed_){observed_=true;observed_active_=h.active;}
   if(active!=observed_active_){
    observed_active_=active;
    if(count_<pending_.size())pending_[count_++]=active;
    else overflow_=true; // cannot pretend any overflowing actual attempt was acknowledged
   }
   if(awaiting_&&count_&&int32_t(h.epoch-edge_epoch_)>0&&h.active==pending_[0])pop();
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
inline constexpr std::array<std::string_view,85> mission_script_names{
 "roman1","roman2","roman3","roman4","roman5","roman6","roman7",
 "roman8m","roman9","roman10m","roman11","roman12","roman13","roman14",
 "vlad1","vlad2","vlad3","vlad4","jacob1","jacob2","jacob3m",
 "faustin1","faustin2","faustin3","faustin4","faustin5","faustin6","faustin7",
 "brucie1","brucie2","brucie4","brucie5m","michelle1",
 "manny1","manny2","manny3","elizabeta1","elizabeta2","elizabeta3","elizabeta4",
 "playboy2","playboy3","playboy4","dwayne1","dwayne3","packie1","packie2","packie3",
 "francis1","francis3","francis4","francis5","francis6","derrick1","derrick2","derrick3",
 "gerry1","gerry2","gerry4","gerry5","ray1","ray2","ray3","ray4","ray5","ray6",
 "bernie1","bernie2","bernie3","gambetti1","gambetti2","gambetti3","jimmy1","jimmy2","jimmy3",
 "bell2","bell3m","bell5","bell6","bell7","cia1","cia2","cia3","cia4","finale2"};
static_assert(mission_script_names.size()<256,"mission wire candidate is one byte");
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
struct MissionLaunchWitness {uint32_t serial=0;uint8_t candidate=0;Clock::time_point seen{};uint32_t thread=0;};
class MissionObservation {
 std::array<Clock::time_point,mission_script_names.size()> seen{};
 uint8_t launched_=0;Clock::time_point launch_seen_{};uint32_t launch_serial_=0,launch_thread_=0;
 public:
 void observe(std::string_view script,Clock::time_point now){
  if(const auto candidate=mission_script_id(script))seen[candidate-1]=now;
 }
 // Only a successful original main-thread launch may corroborate a script.
 // A launch alone is not a mission-active flag or permission to advance epoch.
 bool launched(std::string_view caller,std::string_view target,uint32_t thread,Clock::time_point now){
  if(!thread||!script_name_equal(caller,"main"))return false;
  const auto candidate=mission_script_id(target);if(!candidate)return false;
  launched_=candidate;launch_seen_=now;launch_thread_=thread;if(++launch_serial_==0)++launch_serial_;return true;
 }
 MissionLaunchWitness launch_witness()const{return {launch_serial_,launched_,launch_seen_,launch_thread_};}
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
// One engine attempt at a mission: the exact successful launch by main (serial
// and thread), until this game itself reports the mission over. It outlives
// what says nothing about the mission: a paused or stalled frame, a lost relay,
// a new story epoch. A script creates its blips once, so whatever is dropped in
// such a moment never comes back. Zero: no such proof, or the attempt is over.
class MissionAttempt {
 uint32_t serial_=0,over_=0;bool active_=false;
public:
 uint32_t frame(bool known,bool active,bool terminal,const MissionLaunchWitness& w){
  if(!w.serial||!w.candidate||!w.thread)return 0;
  if(w.serial!=serial_){serial_=w.serial;active_=false;}
  if(terminal||(known&&!active&&active_))over_=serial_;
  if(known&&active)active_=true;
  return over_==serial_?0:serial_;
 }
};
inline MissionAttempt& mission_attempt(){static MissionAttempt v;return v;}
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
  // Zero is the initial unnegotiated state, not a later observation.
  if(current.seq&&!next.seq)return false;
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
inline constexpr auto environment_source_ttl=std::chrono::milliseconds(1500);
inline uint16_t next_environment_nonce(uint16_t previous){return previous==0xffffu?uint16_t(1):uint16_t(previous+1);}
// The v2 reply uses the four reserved bytes for relay source age + poll echo.
// Add the entire observed local poll RTT (rounded up), a conservative upper
// bound on extra network delay. No wall-clock synchronization is assumed.
inline bool parse_verified_host_environment(const uint8_t* b,size_t n,uint16_t nonce,Clock::time_point requested,Clock::time_point now,EnvironmentState& v,std::chrono::milliseconds& age){
 if(n!=environment_size||std::memcmp(b,"LLS4DN01",8)||!nonce||get16(b+30)!=nonce||requested==Clock::time_point{}||now<requested||now-requested>=environment_source_ttl)return false;
 const auto source_age=get16(b+28);std::array<uint8_t,environment_size> legacy{};std::memcpy(legacy.data(),b,n);std::memcpy(legacy.data(),"LLS4DN00",8);std::fill(legacy.begin()+28,legacy.end(),0);
 if(!parse_host_environment(legacy.data(),legacy.size(),v)||(!v.present&&source_age)||source_age>=environment_source_ttl.count())return false;
 age=std::chrono::milliseconds(source_age+1)+std::chrono::ceil<std::chrono::milliseconds>(now-requested);
 if(v.present&&age>=environment_source_ttl){v.present=false;v.hour=v.minute=v.weather=0;}
 if(!v.present)age={};
 return true;
}
inline bool accept_host_environment(EnvironmentState& old,EnvironmentState next,const HostStoryState& host,Clock::time_point now,std::chrono::milliseconds source_age={}){
 if(host.active||!host.id||host.id!=next.id||host.epoch!=next.epoch)return false;
 if(old.seen!=Clock::time_point{}&&old.id==next.id&&old.epoch==next.epoch){
  const int32_t delta=int32_t(next.seq-old.seq);
  // A relay may invalidate an expired snapshot at its last sequence. Never
  // accept an equal-sequence present snapshot again, or refresh its TTL.
  if(delta<0||(delta==0&&(next.present||!old.present)))return false;
 }
 if(source_age.count()<0||(next.present&&source_age>=environment_source_ttl))return false;
 next.seen=now-source_age;old=next;return true;
}
// Host wanted-level observation only. No wanted/AI/health setter is exposed.
inline constexpr size_t wanted_observation_size=32;
inline constexpr auto wanted_observation_ttl=std::chrono::milliseconds(1500);
struct HostWantedObservation {uint64_t id=0;uint32_t epoch=0,seq=0;bool present=false;uint8_t level=0;uint16_t age_ms=0;Clock::time_point seen{};};
// One wanted level for players who are together: see docs/SHARED-LAW.md.
inline bool shared_law_enabled(){const char* v=std::getenv("LLMP_SYNC_LAW");return v&&std::strcmp(v,"1")==0;}
inline bool wanted_hud_enabled(){const char* v=std::getenv("LLMP_SYNC_WANTED_HUD");return (v&&std::strcmp(v,"1")==0)||shared_law_enabled();}
inline bool valid_wanted_level(unsigned level){return level<=6;}
inline std::array<uint8_t,wanted_observation_size> wanted_sample(uint64_t id,uint32_t epoch,uint32_t seq,bool present,unsigned level){
 std::array<uint8_t,wanted_observation_size> b{};std::memcpy(b.data(),"LLPWUP00",8);put64(b.data()+8,id);
 for(size_t i=0;i<4;++i){b[16+i]=uint8_t(epoch>>(24-8*i));b[20+i]=uint8_t(seq>>(24-8*i));}
 if(present&&valid_wanted_level(level)){b[24]=1;b[25]=uint8_t(level);}return b;
}
inline bool parse_host_wanted(const uint8_t* b,size_t n,HostWantedObservation& v){
 if(n!=wanted_observation_size||std::memcmp(b,"LLPWDN00",8)||b[24]>1)return false;
 for(size_t i=28;i<n;++i)if(b[i])return false;
 v={};v.id=get64(b+8);for(size_t i=0;i<4;++i){v.epoch=(v.epoch<<8)|b[16+i];v.seq=(v.seq<<8)|b[20+i];}
 v.present=b[24]==1;v.level=b[25];v.age_ms=get16(b+26);
 return v.present?(v.id&&v.epoch&&valid_wanted_level(v.level)&&v.age_ms<1500):(!v.level&&!v.age_ms);
}
inline bool accept_host_wanted(HostWantedObservation& old,HostWantedObservation next,const HostStoryState& host,Clock::time_point now){
 if(!host.id||host.active||next.id!=host.id||next.epoch!=host.epoch||host.seen==Clock::time_point{}||now<host.seen||now-host.seen>=std::chrono::seconds(3))return false;
 if(next.present&&(!valid_wanted_level(next.level)||next.age_ms>=1500))return false;
 if(old.seen!=Clock::time_point{}&&old.id==next.id&&old.epoch==next.epoch){const auto d=int32_t(next.seq-old.seq);if(d<0||(d==0&&(next.present||!old.present)))return false;}
 next.seen=now-std::chrono::milliseconds(next.age_ms);old=next;return true;
}
inline bool fresh_host_wanted(const HostWantedObservation& v,const HostStoryState& host,Clock::time_point now){
 return !host.active&&host.id&&host.seen!=Clock::time_point{}&&now>=host.seen&&now-host.seen<std::chrono::seconds(3)&&v.present&&v.id==host.id&&v.epoch==host.epoch&&valid_wanted_level(v.level)&&v.seen!=Clock::time_point{}&&now>=v.seen&&now-v.seen<wanted_observation_ttl;
}
// The host's world has the only police worth sharing, so a guest's stars move
// to the host. The guest keeps its own until the host has read back at least as
// many: every loss, refusal, old relay or old host leaves the guest unchanged.
inline constexpr size_t crime_up_size=32,crime_down_size=36;
struct CrimeReport {uint64_t guest=0,host=0;uint32_t epoch=0,incident=0;uint8_t level=0;bool operator==(const CrimeReport&)const=default;};
inline bool valid_crime(const CrimeReport& c){return c.guest&&c.host&&c.guest!=c.host&&c.epoch&&c.incident&&c.level>=1&&c.level<=6;}
inline std::array<uint8_t,crime_up_size> crime_report_packet(const CrimeReport& c){
 std::array<uint8_t,crime_up_size> b{};std::memcpy(b.data(),"LLPCUP00",8);put64(b.data()+8,c.guest);host_world_put32(b.data()+16,c.epoch);host_world_put32(b.data()+20,c.incident);b[24]=c.level;return b;
}
inline std::array<uint8_t,crime_down_size> crime_packet(const char* magic,const CrimeReport& c){
 std::array<uint8_t,crime_down_size> b{};std::memcpy(b.data(),magic,8);put64(b.data()+8,c.guest);put64(b.data()+16,c.host);host_world_put32(b.data()+24,c.epoch);host_world_put32(b.data()+28,c.incident);b[32]=c.level;return b;
}
inline bool parse_crime(const uint8_t* b,size_t n,const char* magic,CrimeReport& out){
 if(!b||n!=crime_down_size||std::memcmp(b,magic,8)||b[33]||b[34]||b[35])return false;
 const CrimeReport c{get64(b+8),get64(b+16),host_world_u32(b+24),host_world_u32(b+28),b[32]};if(!valid_crime(c))return false;out=c;return true;
}
// Keep the newest incident per guest even between frame drains. A conflicting
// same-incident report and a delayed older report cannot replace it.
inline bool newer_crime_incident(uint32_t next,uint32_t old){return next&&(!old||int32_t(next-old)>0);}
class CrimeInbox {
 uint64_t host_=0;uint32_t epoch_=0;
 std::vector<CrimeReport> newest_,pending_;
public:
 void clear(){host_=0;epoch_=0;newest_.clear();pending_.clear();}
 bool accept(const CrimeReport& r){
  if(!valid_crime(r))return false;
  if(host_!=r.host||epoch_!=r.epoch){clear();host_=r.host;epoch_=r.epoch;}
  auto old=std::find_if(newest_.begin(),newest_.end(),[&](const auto& x){return x.guest==r.guest;});
  if(old==newest_.end()){if(newest_.size()>=8)return false;newest_.push_back(r);}
  else if(*old!=r){if(!newer_crime_incident(r.incident,old->incident))return false;*old=r;}
  auto pending=std::find_if(pending_.begin(),pending_.end(),[&](const auto& x){return x.guest==r.guest;});
  if(pending==pending_.end())pending_.push_back(r);else *pending=r;
  return true;
 }
 std::vector<CrimeReport> take(){return std::exchange(pending_,{});}
};
struct CrimeReceipt {CrimeReport report{};Clock::time_point seen{};};
inline bool accept_crime_receipt(std::optional<CrimeReceipt>& old,const CrimeReport& next,Clock::time_point now){
 if(!valid_crime(next))return false;
 if(old&&old->report.guest==next.guest&&old->report.host==next.host&&old->report.epoch==next.epoch&&
    !newer_crime_incident(next.incident,old->report.incident))return false; // no old or duplicate receipt freshness
 old=CrimeReceipt{next,now};return true;
}
// Guest side. allowed: free roam of the current host, playable, no mission.
// Wire receipts carry no source timestamp; bound acceptance by the first send
// (same 3s transfer window as relay) AND local receipt arrival. No automatic
// incident rotation/re-raise when the window expires: keep the guest's stars.
class GuestLaw {
 CrimeReport open_{};uint32_t last_=0;Clock::time_point sent_{},opened_{},cleared_{};
public:
 static constexpr std::chrono::milliseconds repeat{250},settle{2000},transfer_window{3000},receipt_window{1500};
 const CrimeReport& open()const{return open_;}
 // send(report) and clear() are called at most once per frame. A rejected
 // clear native has not transferred anything and does not close the incident.
 template<class Send,class Clear> bool tick(bool allowed,uint64_t own,const HostStoryState& host,std::optional<uint8_t> level,const std::optional<CrimeReceipt>& receipt,Clock::time_point now,Send send,Clear clear){
  if(!allowed||!own||!host.id||host.id==own||host.active||!host.epoch||!level||!valid_wanted_level(*level)||(open_.incident&&(open_.host!=host.id||open_.epoch!=host.epoch||open_.guest!=own))){open_={};return false;}
  if(!*level){open_={};return false;} // lost on their own, nothing to hand over
  const auto current=open_.incident&&opened_!=Clock::time_point{}&&now>=opened_&&now-opened_<transfer_window;
  if(current&&receipt&&receipt->seen>=opened_&&now>=receipt->seen&&now-receipt->seen<receipt_window){
   const auto& r=receipt->report;
   if(valid_crime(r)&&r.guest==open_.guest&&r.host==open_.host&&r.epoch==open_.epoch&&r.incident==open_.incident&&r.level>=open_.level&&*level<=open_.level){
    if(!clear())return false;
    open_={};cleared_=now;return true;
   }
  }
  if(!open_.incident||*level>open_.level){
   // Give the native clear time to show before calling anything a new crime.
   if(cleared_!=Clock::time_point{}&&now>=cleared_&&now-cleared_<settle)return false;
   if(!last_)last_=uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
   if(!++last_)++last_;
   open_={own,host.id,host.epoch,last_,*level};sent_={};opened_=now;
  }
  if(now<opened_||now-opened_>=transfer_window)return false;
  if(sent_==Clock::time_point{}||(now>=sent_&&now-sent_>=repeat)){sent_=now;send(open_);}
  return false;
 }
};
// Host side. A report attempts a raise at most once, only after the actual
// native gate accepts it. A retry may confirm only a CURRENT valid readback;
// never cached stars after loss of control, a dropped level, or expiration.
class HostLaw {
 struct Seen {CrimeReport report;Clock::time_point attempted{};bool confirmed=false,closed=false;};
 std::vector<Seen> seen_;uint64_t host_=0;uint32_t epoch_=0;
public:
 static constexpr auto wait=std::chrono::milliseconds(1500);
 template<class Raise,class Confirm> void tick(bool allowed,uint64_t own,const HostStoryState& host,std::optional<uint8_t> level,const std::vector<CrimeReport>& reports,Clock::time_point now,Raise raise,Confirm confirm){
  if(host_!=host.id||epoch_!=host.epoch){seen_.clear();host_=host.id;epoch_=host.epoch;}
  if(!own||host.id!=own||host.active)return;
  const bool playable=allowed&&level&&valid_wanted_level(*level);
  for(auto& s:seen_)if(s.attempted!=Clock::time_point{}&&
   (now<s.attempted||now-s.attempted>wait||!playable||(s.confirmed&&*level<s.report.level)))s.closed=true;
  bool raised=false;
  for(const auto& r:reports){
   if(!valid_crime(r)||r.host!=own||r.epoch!=host.epoch)continue;
   auto it=std::find_if(seen_.begin(),seen_.end(),[&](const Seen& s){return s.report.guest==r.guest;});
   if(it==seen_.end()){if(seen_.size()>=8)continue;seen_.push_back({r});it=seen_.end()-1;}
   else if(it->report!=r){if(!newer_crime_incident(r.incident,it->report.incident))continue;*it={r};}
   // A busy host or denied mutation is still eligible for a fresh retry of
   // the same incident; only an actually accepted attempt consumes it.
   if(!playable||it->closed)continue;
   if(it->attempted==Clock::time_point{}){
    if(*level<r.level){if(!raised&&raise(r.level)){raised=true;it->attempted=now;}continue;}
    it->attempted=now;
   }
   if(*level>=r.level&&now>=it->attempted&&now-it->attempted<=wait){
    it->confirmed=true;auto answer=r;answer.level=*level;confirm(answer);
   }
  }
 }
};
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
// Receiver-side interpolation tracks changed observations, not the timestamp of
// repeated relay snapshots. No new native or network fields are required.
inline Pose approach(Pose a,Pose b,float t);
class AmbientPoseFollower {
 WorldEntity raw_{};Pose current_{};Clock::time_point changed_{},frame_{};bool initialized_=false;
public:
 WorldEntity follow(const WorldEntity& e,Clock::time_point now){
  const Pose goal{e.x,e.y,e.z,e.heading};
  if(!initialized_||now<frame_){raw_=e;current_=goal;changed_=frame_=now;initialized_=true;}
  else if(raw_.x!=e.x||raw_.y!=e.y||raw_.z!=e.z||raw_.heading!=e.heading||raw_.vx!=e.vx||raw_.vy!=e.vy||raw_.vz!=e.vz){raw_=e;changed_=now;}
  WorldEntity next=e;
  if(!remote_pose_fresh(changed_,now))next.vx=next.vy=next.vz=0;
  // Avoid extrapolation from stale samples. Only horizontal lead on moving
  // vehicles, bounded by the existing traffic_visual_pose limit of 2m.
  if(moving_traffic_record(next)){next.seen=changed_;next=traffic_visual_pose(next,now);}
  Pose target{next.x,next.y,next.z,next.heading};
  const float dx=target.x-current_.x,dy=target.y-current_.y,dz=target.z-current_.z;
  const float error=std::sqrt(dx*dx+dy*dy+dz*dz);
  const float dt=std::chrono::duration<float>(now-frame_).count();
  frame_=now;
  // Never sweep a replica through a large stream/replacement discontinuity.
  // Existing position-only visuals already correct these at the new location.
  const float snap=next.kind==WorldPed?12.f:30.f;
  if(error>snap||error<.01f)current_={target.x,target.y,target.z,current_.h};
  current_=approach(current_,target,1.f-std::exp(-std::clamp(dt,0.f,.25f)*12.f));
  if(std::abs(std::remainder(target.h-current_.h,360.f))<.1f)current_.h=target.h;
  next.x=current_.x;next.y=current_.y;next.z=current_.z;next.heading=current_.h;next.seen=e.seen;
  return next;
 }
};
// Only the existing locally allocated, collision-free ambient ped replica is
// animated. The host's pedestrian/task tree is never mutated. Unsupported or
// untrusted movement falls back to the existing frozen visual transform.
// Same circular angular precision as the existing AmbientPoseFollower snap.
// This is readback of commanded stationary transform, not animation proof.
inline bool ambient_heading_matches(float actual,float expected){return std::isfinite(actual)&&std::isfinite(expected)&&std::abs(actual)<=360.f&&std::abs(expected)<=360.f&&std::abs(std::remainder(actual-expected,360.f))<=.1f;}
class AmbientFootMotion {
 RemoteTaskCadence cadence_;Clock::time_point last_visual_{};bool moving_=false,restart_=false;
public:
 // The same proven allocation may resume. Do not retain its last task or
 // cadence across the suspension boundary; no writes while suspended.
 void suspend(){restart_=moving_;cadence_.reset();last_visual_={};}
 bool heading_required()const{return !moving_;}
 template<class Freeze,class MoveTask,class ClearTask,class ReadPose,class Heading,class Correct>
 void tick(bool tasks_ready,const WorldEntity& e,Clock::time_point now,Freeze freeze,MoveTask move_task,ClearTask clear_task,ReadPose read_pose,Heading set_heading,Correct correct){
  const Pose current{e.x,e.y,e.z,e.heading};
  const float speed=std::hypot(e.vx,e.vy);
  const bool playable=tasks_ready&&e.kind==WorldPed&&e.flags==world_host_visual_ped&&e.op!=WorldDespawn&&valid_world(e)&&
    remote_pose_fresh(e.seen,now)&&std::isfinite(speed)&&speed>.25f&&speed<=12.f&&std::abs(e.vz)<=3.f;
  if(restart_){clear_task();if(!playable)freeze(true);moving_=false;restart_=false;cadence_.reset();last_visual_={};}
  if(!playable){
   if(moving_){clear_task();freeze(true);moving_=false;cadence_.reset();last_visual_={};}
   if(valid(current)){correct(current);set_heading(current.h);}return;
  }
  if(!moving_){freeze(false);moving_=true;cadence_.reset();last_visual_={};}
  RemoteMotionPlan plan{speed>4.f?RemoteMotion::Sprint:speed>2.2f?RemoteMotion::Run:RemoteMotion::Walk,current,true};
  const float lead=std::min(.2f,2.f/speed);plan.target.x+=e.vx*lead;plan.target.y+=e.vy*lead;
  if(!valid(plan.target))plan.target=current;
  dispatch_remote_foot(plan,current,now,cadence_,last_visual_,move_task,[](Pose,uint32_t){},clear_task,read_pose,set_heading,correct);
 }
};
inline bool ambient_ped_sync_enabled(){const char* v=std::getenv("LLMP_SYNC_AMBIENT_PEDS");return v&&std::strcmp(v,"1")==0;}
enum class AmbientVehicleOccupancy:uint8_t {Unknown,Occupied,Empty};
struct AmbientVehicleAllocation {uint32_t handle=0;bool abandoned=false,deferred=false;};
// Native allocation identity survives the intentional parked-car handover.
// The raw handle includes the engine slot generation; the layout and bounded
// uninterrupted observation distinguish a new pool or an unobserved lifetime.
// No actual native mutation is authorized by this registry alone: callers
// still require model, ownership, occupant and pose readback.
class AmbientVehicleAllocations {
 struct Entry{uint64_t id=0;uint32_t model=0;EntityPoolLayout pool{};Clock::time_point verified{};bool lost=false;};
 std::unordered_map<uint32_t,Entry> entries_;
 struct Uncertain {uint32_t handle=0;EntityPoolLayout pool{};};
 std::unordered_map<uint64_t,Uncertain> uncertain_ids_;
 static constexpr auto continuity=std::chrono::milliseconds(250);
 // Reserve space even for every currently live car becoming uncertain at
 // once. A limit on lost entries alone would allow cap additional losses.
 static constexpr size_t limit=64;
public:
 size_t tracked()const{return entries_.size()+uncertain_ids_.size();}
 size_t lost()const{return uncertain_ids_.size()+size_t(std::count_if(entries_.begin(),entries_.end(),[](const auto& e){return e.second.lost;}));}
 void prune(const EntityPoolCut& cut){if(!cut.complete())return;const auto pool=EntityPoolReader::identity(cut);
  for(auto it=entries_.begin();it!=entries_.end();)if(it->second.pool!=pool||!cut.contains(it->first))it=entries_.erase(it);else ++it;
  for(auto it=uncertain_ids_.begin();it!=uncertain_ids_.end();)if(it->second.pool!=pool||!cut.contains(it->second.handle))it=uncertain_ids_.erase(it);else ++it;}
 bool room()const{return tracked()<limit;}
 bool blocked(uint64_t id,uint32_t except=0)const{if(uncertain_ids_.count(id))return true;for(const auto& item:entries_)if(item.first!=except&&item.second.id==id)return true;return false;}
 // Scene cleanup cannot assume a relinquished or uncertain raw allocation
 // is ordinary. Keep it excluded until a complete cut proves disappearance
 // (or a new pool layout invalidates the old tracking).
 bool protects_handle(uint32_t h)const{
  if(!h)return false;
  if(entries_.count(h))return true;
  return std::any_of(uncertain_ids_.begin(),uncertain_ids_.end(),[&](const auto& item){return item.second.handle==h;});
 }
 uint32_t model(uint32_t h)const{const auto it=entries_.find(h);return it==entries_.end()?0:it->second.model;}
 bool birth(uint64_t id,uint32_t h,uint32_t model,const EntityPoolCut& before,const EntityPoolCut& after,Clock::time_point now){
  if(!id||!h||h==0xffffffffu||!model||!room()||blocked(id)||entries_.count(h)||!before.complete()||!after.complete()||
    EntityPoolReader::identity(before)!=EntityPoolReader::identity(after)||!after.pool||before.contains(h)||!after.contains(h))return false;
  entries_.emplace(h,Entry{id,model,EntityPoolReader::identity(after),now,false});return true;
 }
 // Any uncertain nonzero return, including a known pre-existing handle:
 // quarantine this network ID while it remains. Do not bind a foreign raw
 // handle as owned, or alter the witness for another valid network record.
 void uncertain_birth(uint64_t id,uint32_t h,const EntityPoolCut& before,const EntityPoolCut& after){
  if(!id||!h||h==0xffffffffu||!room()||blocked(id)||!before.complete())return;
  const auto pool=EntityPoolReader::identity(after.complete()?after:before);if(pool.pool)uncertain_ids_.emplace(id,Uncertain{h,pool});
 }
 bool verify(uint32_t h,uint32_t model,const EntityPoolCut& cut,Clock::time_point now){
  const auto it=entries_.find(h);if(it==entries_.end())return false;auto& e=it->second;
  if(e.lost||!model||model!=e.model||!cut.complete()||e.pool!=EntityPoolReader::identity(cut)||!cut.contains(h)||e.verified==Clock::time_point{}||now<e.verified||now-e.verified>continuity){e.lost=true;return false;}
  e.verified=now;return true;
 }
 // Read-only exact claim check: even a failed observation must not renew or
 // mark lost another allocation. Commit only after native scene/cut checks.
 bool peek_id(uint32_t h,uint64_t id,uint32_t model,const EntityPoolCut& cut,Clock::time_point now)const{
  const auto it=entries_.find(h);if(!id||it==entries_.end())return false;const auto& e=it->second;
  return e.id==id&&!e.lost&&model&&model==e.model&&cut.complete()&&e.pool==EntityPoolReader::identity(cut)&&cut.contains(h)&&e.verified!=Clock::time_point{}&&now>=e.verified&&now-e.verified<=continuity;
 }
 bool refresh_id(uint32_t h,uint64_t id,uint32_t model,const EntityPoolCut& cut,Clock::time_point now){
  if(!peek_id(h,id,model,cut,now))return false;entries_.at(h).verified=now;return true;
 }
 bool rebind_id(uint32_t h,uint64_t old_id,uint64_t new_id,uint32_t model,const EntityPoolCut& cut,Clock::time_point now){
  if(!new_id||new_id==old_id||blocked(new_id,h)||!peek_id(h,old_id,model,cut,now))return false;
  auto& e=entries_.at(h);e.id=new_id;e.verified=now;return true;
 }
 bool matches_id(uint32_t h,uint64_t id,uint32_t model,const EntityPoolCut& cut,Clock::time_point now){const auto it=entries_.find(h);return id&&it!=entries_.end()&&it->second.id==id&&verify(h,model,cut,now);}
 bool rebind(uint32_t h,uint64_t id,uint32_t model,const EntityPoolCut& cut,Clock::time_point now){
  if(!id||blocked(id,h)||!verify(h,model,cut,now))return false;entries_.at(h).id=id;return true;
 }
 void abandon(uint32_t h){const auto it=entries_.find(h);if(it!=entries_.end())it->second.lost=true;}
};
struct AmbientVehicleReleaseGuard{AmbientVehicleAllocations& allocations;uint32_t handle;~AmbientVehicleReleaseGuard(){allocations.abandon(handle);}};

enum class ParkedAppearanceEffect:uint8_t {Unavailable,Skipped,Confirmed,Unconfirmed};
// A visual allocation carries its most recent verified expected position.
// After continuity is lost it can never acquire appearance authority merely
// by seeing the same handle/model again.
class AmbientVehicleWitness {
 Pose expected_{};bool known_=false,lost_=false,attempted_=false;
 ParkedAppearance last_{};Clock::time_point attempt_{};
 static bool position_near(Pose expected,Pose actual){
  if(!valid(expected)||!valid(actual))return false;
  const float dx=expected.x-actual.x,dy=expected.y-actual.y,dz=expected.z-actual.z;
  return dx*dx+dy*dy+dz*dz<=4.f;
 }
 public:
 static bool allocation_matches(Pose expected,Pose actual){return position_near(expected,actual);}
 void allocated(Pose expected){expected_=expected;known_=valid(expected);lost_=!known_;}
 bool matches(Pose actual)const{return known_&&!lost_&&position_near(expected_,actual);}
 void abandon(){known_=false;lost_=true;}
 bool observe_move(Pose desired,Pose actual){if(lost_||!position_near(desired,actual)){abandon();return false;}expected_=actual;known_=true;return true;}
 template<class Identify,class Read,class Paint,class Dirt>
 ParkedAppearanceEffect apply(const WorldEntity& e,bool capability,Clock::time_point now,Identify identify,Read read,Paint paint,Dirt dirt){
  ParkedAppearance desired{};
  if(lost_||!known_||!fresh_parked_appearance(e,capability,now,desired)||!identify())return ParkedAppearanceEffect::Unavailable;
  if((attempted_&&last_==desired)||(attempt_!=Clock::time_point{}&&(now<attempt_||now-attempt_<std::chrono::milliseconds(500))))return ParkedAppearanceEffect::Skipped;
  const auto current=read();if(!current.valid()||!identify())return ParkedAppearanceEffect::Unavailable;
  const auto close_dirt=[&](float v){return std::isfinite(v)&&std::abs(v-float(desired.dirt_tenths)/10.f)<=.1001f;};
  attempted_=true;last_=desired;attempt_=now; // a changed observation gets one bounded attempt
  if(current.primary!=desired.primary||current.secondary!=desired.secondary){if(!identify())return ParkedAppearanceEffect::Unconfirmed;paint(desired.primary,desired.secondary);}
  if(!close_dirt(current.dirt)){if(!identify())return ParkedAppearanceEffect::Unconfirmed;dirt(float(desired.dirt_tenths)/10.f);}
  if(!identify())return ParkedAppearanceEffect::Unconfirmed;
  const auto after=read();
  return identify()&&after.valid()&&after.primary==desired.primary&&after.secondary==desired.secondary&&close_dirt(after.dirt)?ParkedAppearanceEffect::Confirmed:ParkedAppearanceEffect::Unconfirmed;
 }
};
// The person the host sees at the wheel: exact model, and replaced when the host
// reports another person (serial). Nobody is invented when that is unknown. Keep
// ownership bound to a tracked network car generation and current native
// model/seat/pose readback. A gap or uncertainty loses authority permanently
// for that allocation; an occupied unproven seat is never masked as empty.
class TrafficDrivers {
 struct Entry{EntityPoolLayout pool{};uint64_t scope=0;uint32_t ped=0,model=0,serial=0;Clock::time_point attempt{},verified{};bool abandoned=false;};
 std::unordered_map<uint32_t,Entry> cars_;
 static constexpr auto continuity=std::chrono::milliseconds(250);
 template<class Ops> bool check(uint32_t car,Entry& e,Clock::time_point now,Ops& ops){
  if(!e.ped||!e.model||!e.scope||!ops.natives()||e.verified==Clock::time_point{}||now<e.verified||now-e.verified>continuity||ops.scope(car)!=e.scope||!e.pool.pool||ops.proof(e.ped)!=e.pool)return false;
  const auto seat=ops.driver(car);if(!seat||*seat!=e.ped||ops.model(car,e.ped)!=e.model)return false;
  const auto again=ops.driver(car);if(!again||*again!=e.ped||ops.scope(car)!=e.scope||ops.proof(e.ped)!=e.pool)return false;
  e.verified=now;return true;
 }
 static void clear_ped(Entry& e){e.ped=e.model=e.serial=0;e.verified={};e.pool={};}
public:
 void forget(uint32_t car){cars_.erase(car);}
 template<class Ops> bool is(uint32_t car,uint32_t ped,Clock::time_point now,Ops& ops){
  const auto it=cars_.find(car);if(!ped||it==cars_.end()||it->second.ped!=ped)return false;
  if(check(car,it->second,now,ops))return true;clear_ped(it->second);return false;
 }
 template<class Ops> bool uses(uint32_t ped,Clock::time_point now,Ops& ops){
  if(!ped)return false;for(auto& item:cars_)if(item.second.ped==ped)return is(item.first,ped,now,ops);return false;
 }
 // Named current seat evidence, stronger than raw-handle ownership alone.
 template<class Ops> bool matches(uint32_t car,const HostSeat& who,Clock::time_point now,Ops& ops){
  const auto it=cars_.find(car);if(it==cars_.end()||who.seat||!valid_host_seat(who)||who.state!=host_seat_person)return false;
  auto& e=it->second;if(e.scope!=who.vehicle||e.model!=who.model||e.serial!=who.serial)return false;
  if(check(car,e,now,ops))return true;clear_ped(e);return false;
 }
 size_t count()const{return size_t(std::count_if(cars_.begin(),cars_.end(),[](const auto& c){return c.second.ped!=0;}));}
 // who: nullopt = unknown now, keep the present driver; serial 0 = nobody.
 template<class Ops> void seat(uint32_t car,const std::optional<HostSeat>& who,Clock::time_point now,Ops& ops){
  const auto scope=car&&ops.natives()?ops.scope(car):0;if(!scope){forget(car);return;}
  auto& e=cars_[car];if(e.scope!=scope)e={};e.scope=scope;
  if(who&&(who->vehicle!=scope||who->seat||(who->serial?!valid_host_seat(*who):who->model!=0)))return;
  if(e.ped){
   if(!check(car,e,now,ops))clear_ped(e);
   else if(!who||(who->serial==e.serial&&who->model==e.model))return;
   else{ops.drop(e.ped);clear_ped(e);e.attempt={};return;} // the next one is seated after the seat reads empty
  }
  if(!who||!who->serial||e.abandoned)return;
  if(e.attempt!=Clock::time_point{}&&now>=e.attempt&&now-e.attempt<std::chrono::seconds(2))return;
  e.attempt=now;const auto before=ops.driver(car);if(!before||*before||ops.scope(car)!=scope)return;
  const uint32_t ped=ops.make(car,who->model);if(ped==0xffffffffu){e.abandoned=true;return;}if(!ped){if(ops.streaming(who->model))e.attempt={};return;}
  const auto pool=ops.proof(ped);const auto after=ops.driver(car);uint32_t model=after&&*after==ped?ops.model(car,ped):0;if(model!=who->model)model=0;
  // An unproven/misplaced returned handle is abandoned, never deleted or
  // mutated merely because it exists. Recheck scope and seat before prepare.
  const auto again=ops.driver(car);if(!pool.pool||!model||!again||*again!=ped||ops.scope(car)!=scope||ops.proof(ped)!=pool){e.abandoned=true;return;}
  e.pool=pool;e.ped=ped;e.model=model;e.serial=who->serial;e.verified=now;
  if(!check(car,e,now,ops)){clear_ped(e);e.abandoned=true;return;}ops.prepare(ped);
  if(!check(car,e,now,ops)){clear_ped(e);e.abandoned=true;}
 }
 // Before the car itself is released or deleted. Uncertain identity is
 // abandoned without native deletion; always erase bookkeeping.
 template<class Ops> void leave(uint32_t car,Clock::time_point now,Ops& ops){
  const auto it=cars_.find(car);if(it==cars_.end())return;
  if(check(car,it->second,now,ops))ops.drop(it->second.ped);forget(car);
 }
};
struct TrafficDriverRelease{TrafficDrivers& state;uint32_t car;~TrafficDriverRelease(){state.forget(car);}};
struct AmbientPedProof {EntityPoolLayout pool{};uint32_t handle=0,model=0;Pose at{};bool mission=false;bool valid()const{return pool.pool&&handle&&model&&llmp_native::valid(at);}};
class AmbientPedWitness {
 AmbientPedProof identity_{};uint64_t id_=0;Clock::time_point verified_{},attempt_{},health_confirmed_{},retire_attempt_{};bool lost_=false;
 static constexpr auto continuity=std::chrono::milliseconds(250);
 static bool pose_near(Pose a,Pose b,float distance){if(!valid(a)||!valid(b))return false;const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z<=distance*distance;}
 bool same(const AmbientPedProof& p)const{return p.valid()&&identity_.valid()&&p.pool==identity_.pool&&p.handle==identity_.handle&&p.model==identity_.model&&p.mission==identity_.mission;}
 bool current(Clock::time_point now)const{return !lost_&&id_&&verified_!=Clock::time_point{}&&now>=verified_&&now-verified_<=continuity;}
public:
 bool allocate(uint64_t id,const EntityPoolCut& before,const EntityPoolCut& after,const AmbientPedProof& p,Pose expected,Clock::time_point now){
  if(!id||!p.valid()||!before.complete()||!after.complete()||EntityPoolReader::identity(before)!=p.pool||EntityPoolReader::identity(after)!=p.pool||before.contains(p.handle)||!after.contains(p.handle)||!pose_near(expected,p.at,2.f)){abandon();return false;}
  identity_=p;id_=id;verified_=now;lost_=false;return true;
 }
 void abandon(){lost_=true;health_confirmed_={};}
 bool continuity_current(Clock::time_point now)const{return current(now);}
 bool different_pool(const EntityPoolCut& c)const{return identity_.pool.pool&&c.complete()&&EntityPoolReader::identity(c)!=identity_.pool;}
 bool retirement_due(Clock::time_point now){if(!current(now)||(retire_attempt_!=Clock::time_point{}&&(now<retire_attempt_||now-retire_attempt_<std::chrono::milliseconds(500))))return false;retire_attempt_=now;return true;}
 bool matches(const AmbientPedProof& p,Clock::time_point now){if(!current(now)||!same(p)||!pose_near(identity_.at,p.at,4.f)){abandon();return false;}identity_.at=p.at;verified_=now;return true;}
 bool moved(uint64_t id,const AmbientPedProof& p,Pose expected,Clock::time_point now){if(!current(now)||id_!=id||!same(p)||(!pose_near(expected,p.at,3.f)&&!pose_near(identity_.at,p.at,4.f))){abandon();return false;}identity_.at=p.at;verified_=now;return true;}
 bool confirmed(Clock::time_point now)const{return !lost_&&health_confirmed_==now&&now!=Clock::time_point{};}
 template<class Identify,class Read,class Set> bool health(uint64_t id,std::optional<uint16_t> desired,Clock::time_point now,Identify identify,Read read,Set set){
  health_confirmed_={};if(id!=id_||!current(now)||identity_.mission||!desired||!*desired||*desired>2000||!identify())return false;
  const uint32_t before=read();if(!before||before>2000||!identify())return false;
  if(before==*desired){health_confirmed_=now;return true;}
  if(attempt_!=Clock::time_point{}&&(now<attempt_||now-attempt_<std::chrono::milliseconds(500)))return false;
  attempt_=now;if(!identify())return false;set(uint32_t(*desired));
  if(!identify())return false;const uint32_t after=read();if(after==*desired&&identify()){health_confirmed_=now;return true;}return false;
 }
};
struct AmbientPedAllocation {uint32_t handle=0;bool abandoned=false;AmbientPedWitness witness{};};
// Gone means exact native absence/foreign proof or successful verified removal.
// Hold is uncertainty, not permission to allocate another ped for this ID.
// Resume is a still continuously witnessed owned ped during temporary suspension.
enum class AmbientPedRetirement:uint8_t {Gone,Hold,Resume};
// A locally observed allocation is not evidence of a current remote record.
// This optional source is supplied by the actual adapters, independently of
// local readback. Missing/expired source proof means observation only.
struct AmbientPedSource {
 uint64_t self=0,inc=0,host=0;uint32_t epoch=0;
 std::optional<std::vector<uint64_t>> members;
 std::vector<uint64_t> current; // exact current complete age-qualified cut records
 bool scope()const{return self&&inc&&host&&epoch;}
 bool same_session(const AmbientPedSource& o)const{return self==o.self&&inc==o.inc;}
 bool same_scope(const AmbientPedSource& o)const{return same_session(o)&&host==o.host&&epoch==o.epoch;}
 bool applies(const WorldEntity& e,Clock::time_point now)const{return scope()&&e.owner==host&&remote_pose_fresh(e.seen,now)&&std::binary_search(current.begin(),current.end(),e.id);}
};
using AmbientVehicleSource=AmbientPedSource; // same exact source-cut scope, distinct adapter lane
template<uint8_t Kind> class AmbientVisuals {
 // verified: in the latest tick the handle passed the identity check and the
 // mover read it back at its record. Held is not applied.
 struct Replica {uint32_t handle=0,model=0;Clock::time_point seen{},attempt{},preferred_since{},preferred_frame{},preferred_sample{};unsigned failures=0;bool retired=false,verified=false,placed=false,observing=false;WorldEntity applied{};AmbientPoseFollower pose;AmbientFootMotion foot;AmbientVehicleWitness vehicle;AmbientPedWitness ped;};
 std::unordered_map<uint64_t,Replica> replicas;
 struct Quarantine{Replica replica;uint64_t owner=0;bool resumable=false;};
 std::unordered_map<uint64_t,Quarantine> quarantined_;
 uint64_t authority=0;
 size_t cap=9;
 // The guest player's own position, if known this frame. With more host
 // records than the replica cap, the nearest ones win instead of map order.
 Pose focus_{};bool focus_known_=false;
 static constexpr float focus_hysteresis=20.f;
 // A capacity swap is discretionary. Do not spend one native allocation
 // and release every render frame at a noisy ranking boundary. Preference
 // must persist over fresh observations; this never delays real vacancies.
 static constexpr auto priority_freshness=std::chrono::milliseconds(600),priority_dwell=std::chrono::milliseconds(200),capacity_probe_interval=std::chrono::milliseconds(250);
 Clock::time_point priority_frame_{},capacity_probe_at_{};
 bool bound_members_seen_=false;
 static constexpr float record_tolerance=3.f; // metres, as in the movers' readback
 std::optional<std::vector<uint64_t>> members_;
 std::optional<AmbientPedSource> ped_source_;AmbientPedSource ped_scope_;
 std::optional<AmbientVehicleSource> vehicle_source_;AmbientVehicleSource vehicle_scope_;
 // Failed allocations back off (0.3 s doubling to 4.8 s) and hold no capacity.
 // The entry bound exceeds the largest possible host cut, so it cannot starve.
 static constexpr size_t entry_cap=256;
 static Clock::duration retry_delay(unsigned failures){return std::chrono::milliseconds(300u<<std::min(failures?failures-1:0u,4u));}
 float distance(const WorldEntity& e)const{const float x=e.x-focus_.x,y=e.y-focus_.y,z=e.z-focus_.z;return std::sqrt(x*x+y*y+z*z);}
public:
 struct Stats {size_t candidates=0,live=0,evicted=0,vitality_confirmed=0,quarantined=0;};
 bool uses(uint32_t handle)const{for(const auto& item:replicas)if(item.second.handle==handle&&handle)return true;for(const auto& item:quarantined_)if(item.second.replica.handle==handle&&handle)return true;return false;}
 // A raw local handle is not an identity: expose scope only while the same
 // network record, model and verified vehicle allocation still match.
 uint64_t vehicle_scope(uint32_t handle,uint32_t model,Pose actual)const{
  if constexpr(Kind==WorldVehicle)for(const auto& item:replicas)if(handle&&item.second.handle==handle&&!item.second.retired&&item.second.model==model&&item.second.vehicle.matches(actual))return item.first;
  return 0;
 }
 // Exact membership of the current host cut, if proven this frame. Records
 // outside it are withdrawn at once instead of waiting for a tombstone/TTL.
 void members(std::optional<std::vector<uint64_t>> ids){members_=std::move(ids);}
 // Only used by strict ped callbacks; vehicle/seat ownership remains unchanged.
 void ped_source(AmbientPedSource source){if constexpr(Kind==WorldPed){members_=source.members;ped_source_=std::move(source);}}
 void vehicle_source(AmbientVehicleSource source){if constexpr(Kind==WorldVehicle){members_=source.members;vehicle_source_=std::move(source);}}
 // Optional damage-gauge inspect must not treat a held/quarantined old record
 // as current authority; this only narrows its existing eligibility.
 bool ped_record_current(uint32_t h,uint32_t model,const std::vector<WorldEntity>& world,Clock::time_point now)const{
  if constexpr(Kind==WorldPed)for(const auto& item:replicas){const auto& r=item.second;if(!h||r.handle!=h||r.model!=model||r.retired||r.observing)continue;
   if(!ped_source_)return true;
   if(!r.ped.continuity_current(now)||!ped_scope_.same_scope(*ped_source_))return false;
   return std::any_of(world.begin(),world.end(),[&](const auto& e){return e.id==item.first&&e.kind==WorldPed&&e.model==model&&e.op!=WorldDespawn&&ped_source_->applies(e,now);});}
  return false;
 }
 // Call once per frame before tick(); an invalid pose keeps legacy order.
 void capacity(size_t n){cap=std::clamp<size_t>(n,1,40);}
 void focus(Pose p){focus_=p;focus_known_=valid(p);}
 const Stats& stats()const{return stats_;}
 // Network IDs of replicas verified in the latest tick (not merely held).
 // The received records the verified replicas were placed at, latest tick.
 std::vector<WorldEntity> verified_records()const{std::vector<WorldEntity> v;for(const auto& r:replicas)if(r.second.handle&&r.second.verified)v.push_back(r.second.applied);return v;}
 // Used only for additional live native seat readback; never grants ownership.
 uint32_t verified_vehicle_handle(uint64_t id)const{
  if constexpr(Kind==WorldVehicle){const auto it=replicas.find(id);if(it!=replicas.end()&&it->second.handle&&it->second.verified&&!it->second.retired&&it->second.applied.id==id)return it->second.handle;}
  return 0;
 }
 // Read-only observation of the exact current replica, not a birth/adoption API.
 template<class Read> uint32_t verified_ped_handle(uint64_t id,uint32_t model,Clock::time_point now,Read read)const{
  if constexpr(Kind==WorldPed){const auto it=replicas.find(id);if(it!=replicas.end()&&it->second.handle&&it->second.verified&&!it->second.retired&&it->second.model==model&&it->second.applied.id==id){auto witness=it->second.ped;if(witness.matches(read(it->second.handle,model),now))return it->second.handle;}}
  return 0;
 }
 // LLV1: the nearest parked replica verified in the latest tick.
 std::optional<WorldEntity> nearest_parked(Pose at,float reach)const{
  std::optional<WorldEntity> best;float d=reach;
  if constexpr(Kind==WorldVehicle)for(const auto& r:replicas)if(r.second.handle&&r.second.verified&&!moving_traffic_record(r.second.applied)){
   const auto& e=r.second.applied;const float x=std::hypot(e.x-at.x,e.y-at.y,e.z-at.z);if(x<=d){d=x;best=e;}}
  return best;
 }
 // Give a verified replica's handle away without releasing it. Its record
 // makes no new replica until the host's cut drops it or attach() returns it.
 uint32_t detach(uint64_t id){
  const auto it=replicas.find(id);if(it==replicas.end()||!it->second.handle||!it->second.verified)return 0;
  const auto h=it->second.handle;it->second.handle=0;it->second.verified=false;it->second.retired=true;return h;
 }
 bool attach(uint64_t id,uint32_t handle,Pose at){
  const auto it=replicas.find(id);if(!handle||!valid(at)||it==replicas.end()||it->second.handle||!it->second.retired)return false;
  it->second.handle=handle;it->second.retired=false;it->second.vehicle={};it->second.vehicle.allocated(at);return true;
 }
 // Replicas whose identity and position were read back this tick. A moving car
 // follows its record with a short lag; that is still this car, here.
 std::vector<uint64_t> placed_ids()const{std::vector<uint64_t> v;for(const auto& r:replicas)if(r.second.handle&&r.second.placed)v.push_back(r.first);return v;}
 std::vector<uint64_t> live_ids()const{std::vector<uint64_t> v;for(const auto& r:replicas)if(r.second.handle&&r.second.verified)v.push_back(r.first);std::sort(v.begin(),v.end());return v;}
 template<class Create,class Usable,class Move,class Release,class Abandon=std::nullptr_t>
 void tick(bool allowed,uint64_t host,const std::vector<WorldEntity>& world,Clock::time_point now,Create create,Usable usable,Move move,Release release,Abandon abandon=nullptr){
  auto checked=[&](Replica& r){
   if constexpr(Kind==WorldVehicle&&requires{usable(r.handle,r.model,r.vehicle);})return usable(r.handle,r.model,r.vehicle);
   else if constexpr(Kind==WorldPed&&requires{usable(r.handle,r.model,r.ped);})return usable(r.handle,r.model,r.ped);
   else return usable(r.handle,r.model);
  };
  // The adapters' release callbacks are the proof point: they re-check the
  // handle (exists, same model, vehicle witness) and only then delete it, or
  // hand an occupied car back to the game (unfreeze, collision). Never skip
  // them: a car a player entered must not stay frozen.
  constexpr bool strict_ped=Kind==WorldPed&&std::is_invocable_r_v<AmbientPedRetirement,Release,uint32_t,uint32_t,AmbientPedWitness&,bool>;
  constexpr bool strict_vehicle=Kind==WorldVehicle&&std::is_invocable_v<Abandon,uint32_t>;
  // A failed held observation is NOT a cleanup opportunity. The adapter's
  // abandon callback retires bookkeeping only, without touching any native.
  const auto abandon_held_vehicle=[&](Replica& r){if constexpr(strict_vehicle){if(r.handle)abandon(r.handle);r.vehicle.abandon();r.handle=0;r.retired=true;r.verified=r.placed=false;}};

  const auto discard=[&](uint64_t id,Replica& r,bool suspend=false){if(r.handle){
   if constexpr(strict_vehicle){if(r.observing&&!checked(r)){abandon_held_vehicle(r);return;}}
   if constexpr(strict_ped){
    const auto result=release(r.handle,r.model,r.ped,suspend);
    if(result!=AmbientPedRetirement::Gone){if(suspend)r.foot.suspend();r.verified=r.placed=false;quarantined_.try_emplace(id,Quarantine{r,authority,suspend});}
   }else if constexpr(Kind==WorldVehicle&&requires{release(r.handle,r.model,r.vehicle);})release(r.handle,r.model,r.vehicle);
   else if constexpr(Kind==WorldPed&&requires{release(r.handle,r.model,r.ped);})release(r.handle,r.model,r.ped);
   else release(r.handle,r.model);
  }r.handle=0;r.verified=r.placed=false;};
  // Session or verified host epoch change is terminal, even if a raw handle
  // and a host ID happen to repeat. An unknown host in the same live session
  // can be a pause; it cannot reauthorize an allocation by itself.
  if constexpr(strict_ped)if(ped_source_){const auto& source=*ped_source_;
   const bool changed=ped_scope_.scope()&&(!source.same_session(ped_scope_)||(source.scope()&&!source.same_scope(ped_scope_)));
   if(changed){for(auto& item:quarantined_)item.second.resumable=false;for(auto& item:replicas)discard(item.first,item.second,false);replicas.clear();authority=0;priority_frame_=capacity_probe_at_={};bound_members_seen_=false;ped_scope_={};}
   if(source.scope())ped_scope_=source;
  }
  const auto current_ped_record=[&](const WorldEntity& e){return !ped_source_||(ped_scope_.same_scope(*ped_source_)&&ped_source_->applies(e,now));};
  if constexpr(strict_vehicle)if(vehicle_source_){const auto& source=*vehicle_source_;
   const bool changed=vehicle_scope_.scope()&&(!source.same_session(vehicle_scope_)||(source.scope()&&!source.same_scope(vehicle_scope_)));
   if(changed){for(auto& item:replicas)discard(item.first,item.second,false);replicas.clear();authority=0;priority_frame_=capacity_probe_at_={};bound_members_seen_=false;vehicle_scope_={};}
   if(source.scope())vehicle_scope_=source;
  }
  const auto current_vehicle_record=[&](const WorldEntity& e){return !vehicle_source_||(vehicle_scope_.same_scope(*vehicle_source_)&&vehicle_source_->applies(e,now));};
  if(!allowed||!host||authority!=host){const bool suspend=!allowed&&(!host||authority==host);for(auto& item:replicas)discard(item.first,item.second,suspend);replicas.clear();authority=allowed?host:0;priority_frame_=capacity_probe_at_={};bound_members_seen_=false;}
  if constexpr(strict_ped){
   for(auto it=quarantined_.begin();it!=quarantined_.end();){auto& q=it->second;const auto id=it->first;
    const auto record=std::find_if(world.begin(),world.end(),[&](const auto& e){return e.id==id&&e.owner==q.owner;});
    const bool present=record!=world.end();
    if((host&&host!=q.owner)||(present&&(record->op==WorldDespawn||record->model!=q.replica.model||record->kind!=WorldPed))||(host==q.owner&&members_&&!std::binary_search(members_->begin(),members_->end(),id))||(!present&&q.replica.seen!=Clock::time_point{}&&now>=q.replica.seen&&now-q.replica.seen>=std::chrono::seconds(3)))q.resumable=false;
    const auto result=release(q.replica.handle,q.replica.model,q.replica.ped,q.resumable);
    if(result==AmbientPedRetirement::Gone){replicas.erase(id);it=quarantined_.erase(it);continue;}
    if(allowed&&host==q.owner&&q.resumable&&result==AmbientPedRetirement::Resume&&present&&record->op!=WorldDespawn&&record->flags==world_host_visual_ped&&valid_world(*record)&&current_ped_record(*record)&&record->seen!=Clock::time_point{}&&now>=record->seen&&now-record->seen<std::chrono::seconds(3)){
     q.replica.retired=false;q.replica.seen=record->seen;replicas.insert_or_assign(id,std::move(q.replica));it=quarantined_.erase(it);continue;
    }
    ++it;
   }
  }
  if(!allowed||!host){stats_={};stats_.quarantined=quarantined_.size();return;}
  bound_members_seen_=bound_members_seen_||members_.has_value();
  const auto previous_priority_frame=priority_frame_;priority_frame_=now;
  const auto relevant=[&](const WorldEntity& e){
   if(e.kind!=Kind||e.owner!=host||!e.id)return false;
   if constexpr(Kind==WorldPed){if(e.flags!=world_host_visual_ped)return false;}
   if constexpr(Kind==WorldVehicle){if(moving_traffic_record(e)&&(!moving_traffic_sync_enabled()||!moving_traffic_visual_test_enabled()))return false;}
   return true;};
  const auto live_candidate=[&](const WorldEntity& e){return e.op!=WorldDespawn&&(!members_||std::binary_search(members_->begin(),members_->end(),e.id))&&valid_world(e)&&(Kind!=WorldVehicle||car_id(e.model))&&e.seen!=Clock::time_point{}&&now>=e.seen&&now-e.seen<std::chrono::seconds(3);};
  for(auto& item:replicas)item.second.verified=item.second.placed=false;
  // Removals first: a newer complete cut that retires records frees their
  // slots before any allocation of this tick.
  for(const auto& e:world)if(relevant(e)&&e.op==WorldDespawn){auto it=replicas.find(e.id);if(it!=replicas.end()){discard(it->first,it->second);replicas.erase(it);}}
  if(members_)for(auto it=replicas.begin();it!=replicas.end();){if(!std::binary_search(members_->begin(),members_->end(),it->first)){discard(it->first,it->second);it=replicas.erase(it);}else ++it;}
  std::vector<const WorldEntity*> order;order.reserve(world.size());
  for(const auto& e:world)if(relevant(e))order.push_back(&e);
  stats_.candidates=size_t(std::count_if(order.begin(),order.end(),[&](const auto* e){return live_candidate(*e);}));
  // Read only the already-owned, continuously witnessed ped. This does not
  // credit placement, renew a network stamp, move/freeze/clear a task or
  // change vitality. A failed check is permanent uncertainty for this birth;
  // quarantine retains capacity/ID until actual absence or foreign proof.
  if constexpr(strict_ped)if(ped_source_){for(auto& item:replicas){auto& r=item.second;if(!r.handle||r.retired)continue;
   const auto at=std::find_if(order.begin(),order.end(),[&](const auto* e){return e->id==item.first;});
   if(at!=order.end()&&live_candidate(**at)&&current_ped_record(**at))continue;
   if(!r.observing){r.foot.suspend();r.pose={};r.observing=true;}
   if(!checked(r)){r.ped.abandon();quarantined_.try_emplace(item.first,Quarantine{r,authority,false});r.handle=0;r.retired=true;}
  }}
  // Vehicles can preserve a continuous LOCAL readback while the remote
  // source is stale or absent. No movement, health, appearance, seating or
  // scene credit; do not renew the last valid source stamp. Any failed
  // full identity/position/occupancy check abandons rather than rereading
  // for a same-frame release. The allocation ledger retains the ID/capacity.
  if constexpr(strict_vehicle)if(vehicle_source_){for(auto& item:replicas){auto& r=item.second;if(!r.handle||r.retired)continue;
   const auto at=std::find_if(order.begin(),order.end(),[&](const auto* e){return e->id==item.first;});
   if(at!=order.end()&&live_candidate(**at)&&current_vehicle_record(**at))continue;
   if(!r.observing){r.pose={};r.observing=true;}
   if(!checked(r))abandon_held_vehicle(r);
  }}
  // Capacity is live handles only. Failed or pending allocations (no handle)
  // never hold a slot, so they cannot starve a farther valid record.
  const auto held=[&](){return quarantined_.size()+size_t(std::count_if(replicas.begin(),replicas.end(),[](const auto& r){return r.second.handle!=0;}));};
  // The host's valid moving-traffic record describes a car carrying a
  // driver. This is a ranking hint, NOT authority to create or alter any
  // entity; existing source, usability, proof and release checks still apply.
  const auto occupied_priority=[](const WorldEntity& e){if constexpr(Kind==WorldVehicle)return moving_traffic_record(e);else return false;};
  if(focus_known_){
   std::stable_sort(order.begin(),order.end(),[&](const auto* a,const auto* b){const bool la=live_candidate(*a),lb=live_candidate(*b);if(la!=lb)return la;
    if(la&&occupied_priority(*a)!=occupied_priority(*b))return occupied_priority(*a);
    const float da=distance(*a),db=distance(*b);return da!=db?da<db:a->id<b->id;});
  }
  // Only fresh live records can participate in a discretionary replacement.
  // Once a bound host cut is seen, loss of membership proof holds existing
  // replicas instead of churning them off incomplete/legacy observations.
  // The unbound legacy path keeps its existing functionality. A genuine
  // tombstone, authority change, expiry or unused slot is not a swap.
  const auto priority_record=[&](const WorldEntity& e){return live_candidate(e)&&now-e.seen<=priority_freshness&&(!strict_ped||current_ped_record(e))&&(!strict_vehicle||current_vehicle_record(e));};
  bool probed=false;
  // Reverse ranking selects a lower-priority witnessed record first, then
  // the farthest in that class. Unknown/stale records do not become victims.
  const auto farthest=[&](){for(auto it=order.rbegin();it!=order.rend();++it){const auto& e=**it;if(!priority_record(e))continue;const auto r=replicas.find(e.id);if(r!=replicas.end()&&r->second.handle&&!r->second.retired)return std::pair{r,&e};}return std::pair{replicas.end(),static_cast<const WorldEntity*>(nullptr)};};
  for(const auto* entry:order){
   const auto& e=*entry;
   auto found=replicas.find(e.id);
   if(e.op==WorldDespawn){if(found!=replicas.end()){discard(found->first,found->second);replicas.erase(found);}continue;}
   if(!live_candidate(e)||quarantined_.count(e.id))continue;
   if constexpr(strict_ped)if(ped_source_&&!current_ped_record(e))continue;
   if constexpr(strict_vehicle)if(vehicle_source_&&!current_vehicle_record(e))continue;
   if(found==replicas.end()){
    if(replicas.size()+quarantined_.size()>=entry_cap)continue;
    found=replicas.emplace(e.id,Replica{}).first;
   }
   auto& replica=found->second;replica.seen=e.seen;
   if(replica.model&&replica.model!=e.model){discard(e.id,replica);replica=Replica{};replica.seen=e.seen;if(quarantined_.count(e.id))continue;}
   replica.model=e.model;
   if(replica.retired)continue;
   if(replica.handle&&!checked(replica)){
    if constexpr(strict_vehicle){if(replica.observing){abandon_held_vehicle(replica);continue;}}
    discard(e.id,replica);replica.retired=true;continue;}
   replica.observing=false;
   const bool full=!replica.handle&&held()>=cap;
   uint64_t victim=0;
   if(!replica.handle&&full&&focus_known_&&(!bound_members_seen_||members_)&&priority_record(e)&&(!strict_ped||quarantined_.empty())){
    const auto worst=farthest();if(worst.first!=replicas.end()){
     const bool candidate_occupied=occupied_priority(e),victim_occupied=occupied_priority(*worst.second);
     // A current occupied car can replace an empty one despite distance;
     // never do the reverse. Equal classes retain the 20m hysteresis.
     if((candidate_occupied&&!victim_occupied)||(candidate_occupied==victim_occupied&&distance(*worst.second)>distance(e)+focus_hysteresis))victim=worst.first->first;
    }
   }
   if(victim){
    // Observe preference even during model streaming/backoff; a missing or
    // stale frame breaks the dwell, and a fresh vacancy always bypasses it.
    // Merely rendering one cached sample for 200 ms is not a second observation.
    if(replica.preferred_since==Clock::time_point{}||replica.preferred_frame!=previous_priority_frame||now<previous_priority_frame||now-previous_priority_frame>priority_freshness||e.seen<replica.preferred_sample){replica.preferred_since=now;replica.preferred_sample=e.seen;}
    replica.preferred_frame=now;
   }else replica.preferred_since=replica.preferred_frame=replica.preferred_sample={};
   if(!replica.handle&&(replica.attempt==Clock::time_point{}||now<replica.attempt||now-replica.attempt>=retry_delay(replica.failures))){
    const auto previous_probe=capacity_probe_at_;
    if(full){
     if(!victim||probed||e.seen<=replica.preferred_sample||now<replica.preferred_since||now-replica.preferred_since<priority_dwell||(capacity_probe_at_!=Clock::time_point{}&&(now<capacity_probe_at_||now-capacity_probe_at_<capacity_probe_interval)))continue;
     probed=true;capacity_probe_at_=now;
    }
    replica.attempt=now;
    if constexpr(Kind==WorldVehicle&&std::is_same_v<std::invoke_result_t<Create,const WorldEntity&>,AmbientVehicleAllocation>){
     const auto result=create(e);replica.handle=result.handle;
     if(result.abandoned){replica.retired=true;continue;} // never repeatedly allocate after an uncertain nonzero result
     // A deliberately deferred return binding does not represent a failed
     // native allocation. Retry per observed frame without consuming backoff
     // or a capacity probe; no game mutation has been attempted.
     if(result.deferred&&!replica.handle){replica.attempt={};if(victim){probed=false;capacity_probe_at_=previous_probe;}continue;}
    }else if constexpr(Kind==WorldPed&&std::is_same_v<std::invoke_result_t<Create,const WorldEntity&>,AmbientPedAllocation>){
     auto result=create(e);replica.handle=result.handle;replica.ped=result.witness;if(result.abandoned){discard(e.id,replica);replica.retired=true;continue;}
    }else replica.handle=create(e);
    if constexpr(Kind==WorldVehicle)if(replica.handle)replica.vehicle.allocated({e.x,e.y,e.z,e.heading});
    if(replica.handle&&!checked(replica)){discard(e.id,replica);replica.retired=true;continue;}
    if(!replica.handle){++replica.failures;continue;}
    replica.failures=0;
    if(victim){const auto it=replicas.find(victim);if(it!=replicas.end()){discard(it->first,it->second);replicas.erase(it);++stats_.evicted;}}
   }
   if(replica.handle){
    auto frame=replica.pose.follow(e,now);
    // Credited only if the move reports a post-move readback at the record
    // (a mover returning void is never credited).
    bool placed=false;
    if constexpr(Kind==WorldPed&&std::is_invocable_v<Move,uint32_t,const WorldEntity&,AmbientFootMotion&,AmbientPedWitness&>){
     if constexpr(std::is_same_v<std::invoke_result_t<Move,uint32_t,const WorldEntity&,AmbientFootMotion&,AmbientPedWitness&>,bool>)placed=move(replica.handle,frame,replica.foot,replica.ped);else move(replica.handle,frame,replica.foot,replica.ped);
    }else if constexpr(Kind==WorldPed&&std::is_invocable_v<Move,uint32_t,const WorldEntity&,AmbientFootMotion&>){
     if constexpr(std::is_same_v<std::invoke_result_t<Move,uint32_t,const WorldEntity&,AmbientFootMotion&>,bool>)placed=move(replica.handle,frame,replica.foot);else move(replica.handle,frame,replica.foot);
    }else if constexpr(Kind==WorldVehicle&&std::is_invocable_v<Move,uint32_t,const WorldEntity&,AmbientVehicleWitness&>){
     if constexpr(std::is_same_v<std::invoke_result_t<Move,uint32_t,const WorldEntity&,AmbientVehicleWitness&>,bool>)placed=move(replica.handle,frame,replica.vehicle);else move(replica.handle,frame,replica.vehicle);
    }else{
     if constexpr(std::is_same_v<std::invoke_result_t<Move,uint32_t,const WorldEntity&>,bool>)placed=move(replica.handle,frame);else move(replica.handle,frame);
    }
    // The handle can be lost during the move itself: prove identity again.
    // The mover proves the interpolated frame; the receipt names the record.
    // While the follower is still travelling the record is not yet applied.
    const float lag=std::hypot(frame.x-e.x,frame.y-e.y,frame.z-e.z);
    const bool here=placed&&checked(replica);const bool heading_aligned=!strict_ped||!replica.foot.heading_required()||ambient_heading_matches(frame.heading,e.heading);replica.placed=here&&lag<=(moving_traffic_record(e)?12.f:record_tolerance);replica.verified=here&&lag<=record_tolerance&&heading_aligned;if(replica.verified)replica.applied=e; // the received record it was verified at
   }
  }
  for(auto it=replicas.begin();it!=replicas.end();){
   if(now>=it->second.seen&&now-it->second.seen>=std::chrono::seconds(3)){discard(it->first,it->second);it=replicas.erase(it);}else ++it;
  }
  stats_.live=size_t(std::count_if(replicas.begin(),replicas.end(),[](const auto& r){return r.second.handle!=0&&r.second.verified;}));
  stats_.quarantined=quarantined_.size();stats_.vitality_confirmed=0;if constexpr(Kind==WorldPed)for(const auto& r:replicas)if(r.second.handle&&r.second.verified&&r.second.ped.confirmed(now))++stats_.vitality_confirmed;
 }
private:
 Stats stats_{};
};
using AmbientVehicleVisuals=AmbientVisuals<WorldVehicle>;
using AmbientPedVisuals=AmbientVisuals<WorldPed>;
// IS_INTERIOR_SCENE. The Mac 1.0.8.0 registry answers the first hash (as used by
// liberty-pro-max); Windows Complete Edition 1.2.0.59 does not know it and lists
// the second one (Zolika1351/iv-sdk NativeHashes.h). Requiring only the first
// silently disabled time, weather, wanted and mission markers on Windows.
template<class Has> uint32_t interior_scene_native(Has has){return has(0x01399789u)?0x01399789u:0x61DA102Eu;}
inline bool environment_sync_enabled(){const char* v=std::getenv("LLMP_SYNC_ENVIRONMENT");return v&&std::strcmp(v,"1")==0;}
inline bool environment_weather_test_enabled(){const char* v=std::getenv("LLMP_SYNC_WEATHER_TEST");return v&&std::strcmp(v,"1")==0;}
inline int environment_clock_diff(unsigned h,unsigned m,unsigned target_h,unsigned target_m){
 int delta=std::abs(int(h*60+m)-int(target_h*60+target_m));return std::min(delta,1440-delta);
}
struct EnvironmentAccess {bool connected=false,outdoors=false,host_free_roam=false,local_free_roam=false,menu_clear=false,mini_clear=false,natives_ready=false;};
inline bool environment_allowed(const EnvironmentAccess& a){return a.connected&&a.outdoors&&a.host_free_roam&&a.local_free_roam&&a.menu_clear&&a.mini_clear&&a.natives_ready;}
// Validate the exact same source-age-bearing sample again after native reads.
inline bool environment_target_matches(const EnvironmentState& target,const EnvironmentState& current,Clock::time_point now){
 return target.present&&current.present&&target.id==current.id&&target.epoch==current.epoch&&target.seq==current.seq&&
  target.seen==current.seen&&target.hour==current.hour&&target.minute==current.minute&&target.weather==current.weather&&
  target.seen!=Clock::time_point{}&&now>=target.seen&&now-target.seen<environment_source_ttl&&valid_environment(target.hour,target.minute,target.weather);
}
// Application is bounded and never retains a global weather override. Even a
// one-frame snap is developer-only: native API cannot identify script ownership.
class EnvironmentFollower {
 Clock::time_point last{},last_poll{},last_weather{};
 uint64_t last_host=0;uint32_t last_epoch=0,last_seq=0;
 bool due(bool allowed,const EnvironmentState& target,Clock::time_point now)const{
  if(!allowed||!target.present||!target.id||!target.epoch||target.seen==Clock::time_point{}||
     now<target.seen||now-target.seen>=std::chrono::milliseconds(1500)||!valid_environment(target.hour,target.minute,target.weather))return false;
  if(last!=Clock::time_point{}&&(now<last||now-last<std::chrono::seconds(2)))return false;
  return !(last_host==target.id&&last_epoch==target.epoch&&last_seq==target.seq);
 }
public:
 // Do not read game natives on every frame or on a guest without a fresh
 // authorized host sample. Failed local native reads can retry after 750 ms.
 bool sample_due(bool allowed,const EnvironmentState& target,Clock::time_point now){
  if(!due(allowed,target,now)||(last_poll!=Clock::time_point{}&&(now<last_poll||now-last_poll<std::chrono::milliseconds(750))))return false;
  last_poll=now;return true;
 }
 template<class SetClock,class SetWeather,class Release>
 void tick(bool allowed,EnvironmentState target,unsigned h,unsigned m,unsigned weather,Clock::time_point now,bool weather_test,SetClock set_clock,SetWeather set_weather,Release release){
  tick_guarded(allowed,target,h,m,weather,now,weather_test,[](bool){return true;},set_clock,set_weather,release);
 }
 // Revalidate the actual authority/scene before each mutation. False means
 // no native was attempted; do not credit it or spend the weather cooldown.
 template<class Ready,class SetClock,class SetWeather,class Release>
 void tick_guarded(bool allowed,EnvironmentState target,unsigned h,unsigned m,unsigned weather,Clock::time_point now,bool weather_test,Ready ready,SetClock set_clock,SetWeather set_weather,Release release){
  if(!due(allowed,target,now)||h>23||m>59)return;
  if(!ready(false))return;
  last=now;last_host=target.id;last_epoch=target.epoch;last_seq=target.seq;
  if(environment_clock_diff(h,m,target.hour,target.minute)>2)set_clock(target.hour,target.minute);
  // A weather read failure does not invalidate a locally valid clock.
  // Never retain an override or rapidly re-force a snap the engine refused
  // to retain; the independently opted-in test may try at most every 10 s.
  if(weather_test&&weather<=9&&weather!=target.weather&&
     (last_weather==Clock::time_point{}||(now>=last_weather&&now-last_weather>=std::chrono::seconds(10)))&&ready(true)){
   // Both handlers and authority were checked together; release immediately
   // only after our own attempted setter, never clear a foreign override.
   set_weather(target.weather);release();last_weather=now;
  }
 }
};
inline constexpr size_t waypoint_size=36;
inline constexpr size_t waypoint_verified_up_size=40,waypoint_verified_down_size=52;
struct HostWaypoint {uint64_t id=0;uint32_t seq=0;bool present=false;Pose pose{};Clock::time_point seen{};uint32_t epoch=0,request=0;uint64_t requester=0;uint16_t source_age_ms=0;bool age_stamped=false;};
inline std::array<uint8_t,waypoint_size> waypoint_sample(uint64_t id,uint32_t seq,bool present,Pose p){
 std::array<uint8_t,waypoint_size> b{};std::memcpy(b.data(),"LLS2UP00",8);put64(b.data()+8,id);
 for(int i=0;i<4;++i)b[16+i]=uint8_t(seq>>(24-8*i));b[20]=present?1:0;
 if(present){for(int i=0;i<3;++i){uint32_t bits=fbits(i==0?p.x:i==1?p.y:p.z);for(int j=0;j<4;++j)b[24+i*4+j]=uint8_t(bits>>(24-8*j));}}
 return b;
}
inline void waypoint_put32(uint8_t* b,uint32_t v){for(int i=0;i<4;++i)b[i]=uint8_t(v>>(24-8*i));}
inline uint32_t waypoint_get32(const uint8_t* b){uint32_t v=0;for(int i=0;i<4;++i)v=(v<<8)|b[i];return v;}
inline std::array<uint8_t,waypoint_verified_up_size> verified_waypoint_sample(uint64_t id,uint32_t epoch,uint32_t seq,bool present,Pose p){
 std::array<uint8_t,waypoint_verified_up_size> b{};auto legacy=waypoint_sample(id,seq,present,p);std::copy(legacy.begin(),legacy.end(),b.begin());std::memcpy(b.data(),"LLS2UP01",8);waypoint_put32(b.data()+36,epoch);return b;
}
inline bool parse_host_waypoint(const uint8_t* b,size_t n,HostWaypoint& w){
 const bool aged=n==waypoint_verified_down_size&&!std::memcmp(b,"LLS2DN01",8);
 if((!aged&&(n!=waypoint_size||std::memcmp(b,"LLS2DN00",8)))||b[20]>1||b[21]||(!aged&&(b[22]||b[23])))return false;
 w={};w.id=get64(b+8);for(int i=16;i<20;++i)w.seq=(w.seq<<8)|b[i];w.present=b[20]==1;
 if(w.present&&!w.id)return false;
 float coords[3];for(int i=0;i<3;++i){uint32_t x=0;for(int j=0;j<4;++j)x=(x<<8)|b[24+i*4+j];coords[i]=unbits(x);if(!std::isfinite(coords[i])||std::abs(coords[i])>10000||(!w.present&&coords[i]!=0))return false;}
 w.pose={coords[0],coords[1],coords[2],0};
 if(aged){w.age_stamped=true;w.epoch=waypoint_get32(b+36);w.request=waypoint_get32(b+40);w.requester=get64(b+44);w.source_age_ms=get16(b+22);if(!w.id||!w.epoch||!w.request||!w.requester||(w.present&&!w.seq)||w.source_age_ms>=3000||(!w.present&&w.source_age_ms))return false;}
 return true;
}
// LLS2 has no separate epoch/revision field. Require current host identity
// and keep the sample sequence after expiry; a same-sequence withdrawal
// is valid but cannot be undone by the delayed original present packet.
inline bool accept_host_waypoint(HostWaypoint& old,HostWaypoint next,const HostStoryState& host,Clock::time_point now){
 if(next.age_stamped||!host.id||next.id!=host.id)return false;
 if(old.seen!=Clock::time_point{}&&old.id==next.id){
  const int32_t delta=int32_t(next.seq-old.seq);
  if(delta<0||(delta==0&&(next.present||!old.present)))return false;
 }
 next.seen=now;old=next;return true;
}
// New Clients accept only a current epoch and an exact one-shot reply. The
// full measured RTT conservatively includes all reply transit, without clocks
// shared between the two machines. Equal revisions never renew freshness.
struct WaypointAgeRequest {
 uint64_t requester=0,host=0;uint32_t epoch=0,sequence=0;Clock::time_point sent{};
 void begin(uint64_t own,const HostStoryState& h,uint32_t seq,Clock::time_point now){requester=own;host=h.id;epoch=h.epoch;sequence=seq;sent=now;}
 bool accept(HostWaypoint& current,HostWaypoint next,const HostStoryState& h,Clock::time_point now){
  if(!next.age_stamped||!sequence||next.request!=sequence||next.requester!=requester||next.id!=host||next.epoch!=epoch||h.id!=host||h.epoch!=epoch||sent==Clock::time_point{}||now<sent||now-sent>=std::chrono::seconds(3))return false;
  const auto bound=std::chrono::milliseconds(next.source_age_ms)+std::chrono::ceil<std::chrono::milliseconds>(now-sent);sequence=0;sent={};
  if(bound>=std::chrono::seconds(3)){next.present=false;next.pose={};}
  if(current.id==next.id&&current.epoch==next.epoch&&current.seen!=Clock::time_point{}&&current.seq){
   if(!next.seq)return false;
   const auto order=int32_t(next.seq-current.seq);
   if(order<0||(order==0&&(next.present||!current.present)))return false;
   if(order==0){current.present=false;current.pose={};return true;}
  }
  next.seen=now-(next.present?bound:std::chrono::milliseconds{});current=next;return true;
 }
};
// LLS6: a script-authored GPS route hint, not mission execution/progress.
inline bool route_hints_enabled(){const char* v=std::getenv("LLMP_SYNC_MISSION_ROUTE");return v&&std::string_view(v)=="1";}
// Keep only a current script-authored route; any authority/candidate change,
// frame interruption or native removal requires a new actual SET_ROUTE call.
class MissionRouteObservation {
 uint64_t host_=0;uint32_t epoch_=0,handle_=0,revision_=0;uint8_t candidate_=0;
 Clock::time_point frame_{};bool hooks_=false,hold_=false;uint32_t attempt_=0;uint8_t held_candidate_=0;
 void park(){host_=0;epoch_=revision_=0;candidate_=0;frame_={};}
 void lose(){if(attempt_)park();else reset();}
 public:
 void hold(bool on){hold_=on;if(!on)attempt_=0;}
 void reset(){park();handle_=attempt_=0;held_candidate_=0;}
 void available(bool b){hooks_=b;if(!b)reset();}
 uint32_t frame(bool allowed,const HostStoryState& h,uint8_t candidate,uint32_t revision,Clock::time_point now,uint32_t attempt=0){
  if(hold_&&attempt!=attempt_){reset();attempt_=attempt;}
  if(!hooks_||!allowed||!h.id||!h.active||!h.epoch||!candidate){lose();return 0;}
  if(host_!=h.id||epoch_!=h.epoch||candidate_!=candidate||
    (revision_&&revision_!=revision)||frame_==Clock::time_point{}||now<frame_||now-frame_>std::chrono::milliseconds(500))lose();
  if(attempt_&&handle_&&held_candidate_!=candidate)handle_=0;
  host_=h.id;epoch_=h.epoch;candidate_=candidate;revision_=revision;frame_=now;
  return revision_?handle_:0;
 }
 void forget(uint32_t handle){if(handle&&handle==handle_)handle_=0;}
 void observe(std::string_view script,uint32_t handle,bool enabled,Clock::time_point now,MissionLaunchWitness launch=mission_observation().launch_witness(),uint32_t caller_thread=0){
  if(!handle)return;
  if(!enabled){forget(handle);return;}
  if(hooks_&&hold_&&launch.serial&&launch.thread&&launch.candidate){
   if(launch.serial!=attempt_){reset();attempt_=launch.serial;}
   const auto id=mission_script_id(script);handle_=id==launch.candidate&&caller_thread==launch.thread?handle:0;held_candidate_=id;return;
  }
  if(!hooks_||!host_||!candidate_||frame_==Clock::time_point{}||now<frame_||now-frame_>std::chrono::milliseconds(500)){handle_=0;return;}
  // An unrelated SET_ROUTE may supersede this route. Never guess its owner.
  handle_=mission_script_id(script)==candidate_?handle:0;
 }
};
inline MissionRouteObservation& mission_route_observation(){static MissionRouteObservation value;return value;}
inline constexpr size_t mission_route_size=40,mission_route_verified_size=44;
struct HostMissionRoute {uint64_t id=0;uint32_t epoch=0,revision=0;bool present=false;Pose pose{};Clock::time_point seen{};bool verified=false;uint8_t candidate=0;uint32_t candidate_revision=0;uint16_t source_age_ms=0;uint32_t request=0;uint64_t requester=0;bool age_stamped=false;};
inline std::array<uint8_t,mission_route_size> mission_route_sample(uint64_t id,uint32_t epoch,uint32_t seq,bool present,Pose p){
 std::array<uint8_t,mission_route_size> b{};std::memcpy(b.data(),"LLS6UP00",8);put64(b.data()+8,id);
 for(int i=0;i<4;i++){b[16+i]=uint8_t(epoch>>(24-8*i));b[20+i]=uint8_t(seq>>(24-8*i));}
 b[24]=present&&valid(p);if(b[24])for(int i=0;i<3;i++){uint32_t x=fbits(i==0?p.x:i==1?p.y:p.z);for(int j=0;j<4;j++)b[28+i*4+j]=uint8_t(x>>(24-8*j));}
 return b;
}
inline std::array<uint8_t,mission_route_verified_size> verified_mission_route_sample(uint64_t id,uint32_t epoch,uint32_t seq,uint8_t candidate,uint32_t revision,Pose p,bool age_reply=false){
 auto legacy=mission_route_sample(id,epoch,seq,candidate&&candidate<=mission_script_names.size()&&revision,p);
 std::array<uint8_t,mission_route_verified_size> b{};std::copy(legacy.begin(),legacy.end(),b.begin());std::memcpy(b.data(),age_reply?"LLS6UP02":"LLS6UP01",8);
 if(b[24]){b[25]=candidate;for(int i=0;i<4;++i)b[40+i]=uint8_t(revision>>(24-8*i));}return b;
}
inline bool parse_mission_route(const uint8_t* b,size_t n,HostMissionRoute& v){
 const bool aged=n==mission_route_verified_size+12&&!std::memcmp(b,"LLS6DN02",8);
 const bool verified=aged||(n==mission_route_verified_size&&!std::memcmp(b,"LLS6DN01",8));
 if(!verified&&(n!=mission_route_size||std::memcmp(b,"LLS6DN00",8)))return false;
 if(b[24]>1||(!aged&&(b[26]||b[27]))||(!verified&&b[25])||(verified&&b[25]>mission_script_names.size()))return false;
 v={};v.id=get64(b+8);v.verified=verified;
 for(int i=0;i<4;i++){v.epoch=(v.epoch<<8)|b[16+i];v.revision=(v.revision<<8)|b[20+i];}
 v.present=b[24]==1;if(verified){v.candidate=b[25];for(int i=40;i<44;++i)v.candidate_revision=(v.candidate_revision<<8)|b[i];if(v.present?(!v.candidate||!v.candidate_revision):(v.candidate||v.candidate_revision))return false;}
 if(aged){v.age_stamped=true;v.source_age_ms=get16(b+26);for(int i=44;i<48;++i)v.request=(v.request<<8)|b[i];v.requester=get64(b+48);if(!v.request||!v.requester||v.source_age_ms>=1500||(!v.present&&v.source_age_ms))return false;}
 float x[3]{};
 for(int i=0;i<3;i++){uint32_t word=0;for(int j=0;j<4;j++)word=(word<<8)|b[28+4*i+j];x[i]=unbits(word);if(!std::isfinite(x[i])||std::abs(x[i])>10000||(!v.present&&x[i]!=0))return false;}
 v.pose={x[0],x[1],x[2],0};return !v.present||(v.id&&v.epoch&&v.revision);
}
inline bool accept_mission_route(HostMissionRoute& v,HostMissionRoute n,const HostStoryState& host,Clock::time_point now,std::optional<std::chrono::milliseconds> age={}){
 if(n.age_stamped&&!age)return false;
 if(!host.active||!host.id||host.id!=n.id||host.epoch!=n.epoch)return false;
 if(v.seen!=Clock::time_point{}&&v.id==n.id&&v.epoch==n.epoch){
  if(v.verified&&!n.verified)return false;
  const int32_t delta=int32_t(n.revision-v.revision);
  // A verified relay advances revision on every actual host observation.
  // Never rejuvenate an equal verified response; legacy compatibility is unchanged.
  if(delta==0&&n.age_stamped&&v.present&&!n.present){n.seen=v.seen;v=n;return true;} // same-source expiry is a one-way withdrawal
  if(delta<0||(!delta&&(n.verified||v.present!=n.present||v.pose.x!=n.pose.x||v.pose.y!=n.pose.y||v.pose.z!=n.pose.z||v.candidate!=n.candidate||v.candidate_revision!=n.candidate_revision)))return false;
 }
 n.seen=now-age.value_or(std::chrono::milliseconds{});v=n;return true;
}
struct MissionRouteAgeRequest {
 uint64_t requester=0,host=0;uint32_t epoch=0,sequence=0;Clock::time_point sent{};bool mode=false;
 void begin(uint64_t own,const HostStoryState& h,uint32_t seq,Clock::time_point now){requester=own;host=h.id;epoch=h.epoch;sequence=seq;sent=now;mode=true;}
 bool accept(HostMissionRoute& current,HostMissionRoute next,const HostStoryState& h,Clock::time_point now){
  if(!mode||!next.age_stamped||!sequence||next.request!=sequence||next.requester!=requester||next.id!=host||next.epoch!=epoch||h.id!=host||h.epoch!=epoch||!h.active||sent==Clock::time_point{}||now<sent||now-sent>=std::chrono::milliseconds(1500))return false;
  const auto bound=std::chrono::milliseconds(next.source_age_ms)+std::chrono::ceil<std::chrono::milliseconds>(now-sent);sequence=0;sent={};
  if(bound>=std::chrono::milliseconds(1500)){next.present=false;next.pose={};next.candidate=0;next.candidate_revision=0;return accept_mission_route(current,next,h,now,std::chrono::milliseconds{});}
  return accept_mission_route(current,next,h,now,bound);
 }
};
inline bool verified_route_candidate_matches(const HostMissionRoute& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){
 return !v.verified||!v.present||(m.id==h.id&&m.epoch==h.epoch&&m.candidate==v.candidate&&m.seq==v.candidate_revision&&m.seen!=Clock::time_point{}&&now>=m.seen&&now-m.seen<std::chrono::seconds(3));
}
inline void restrict_verified_route(HostMissionRoute& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){
 if(!verified_route_candidate_matches(v,h,m,now)){v.present=false;v.pose={};v.candidate=0;v.candidate_revision=0;}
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
 struct MissionResult {uint64_t id=0;uint32_t epoch=0,seq=0;uint8_t candidate=0,status=0;Clock::time_point seen{};bool terminal_only=false;uint32_t candidate_revision=0;};
 class MissionResultObservation {
  uint64_t owner_=0;uint32_t epoch_=0,seq_=0,revision_=0;uint8_t candidate_=0;Clock::time_point armed_{};bool scoped_=false;
  MissionResult result_{};
  // This is a local engine-attempt hold, not a network event. A fresh
  // socket/peer ID/relay epoch cannot prove the original mission was retried.
  bool local_terminal_=false;
  void reset_transport(){const bool hold=local_terminal_;*this={};local_terminal_=hold;}
 public:
  void frame(uint64_t own,const HostStoryState& h,bool connected,bool local_active,Clock::time_point now,uint8_t candidate,bool local_state_known=true,uint32_t revision=0,bool scoped=false){
   if(local_state_known&&!local_active)local_terminal_=false;
   if(!connected||!own||h.id!=own){reset_transport();return;}
   if(owner_!=own){reset_transport();owner_=own;}
   scoped_=scoped;
   if(h.active&&local_active&&local_state_known){
    if(epoch_!=h.epoch){epoch_=h.epoch;result_={};armed_={};candidate_=0;revision_=0;}
    if(candidate&&candidate<=mission_script_names.size()&&(!scoped||revision)){candidate_=candidate;revision_=revision;armed_=now;}
    else{candidate_=0;revision_=0;armed_={};}
   }else{
    // Never arm a terminal result from a stale/unknown local mission. An
    // already observed result still survives the immediate inactive transition.
    candidate_=0;revision_=0;armed_={};
    if(!result_epoch_matches(h,epoch_)){epoch_=0;result_={};}
   }
  }
  void observe(std::string_view script,uint8_t status,Clock::time_point now,uint8_t live_candidate=0){
   if(local_terminal_||!owner_||!epoch_||armed_==Clock::time_point{}||now<armed_||now-armed_>std::chrono::milliseconds(scoped_?500:2000)||(scoped_&&(!revision_||live_candidate!=candidate_))||result_.status||status<1||status>3||script.size()>23)return;
   std::string folded(script);for(char& c:folded)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
   for(size_t i=0;i<mission_script_names.size();++i)if(folded==mission_script_names[i]&&candidate_==i+1){
    if(++seq_==0)++seq_;
    result_={owner_,epoch_,seq_,uint8_t(i+1),status,now,false,revision_};local_terminal_=true;break;
   }
  }
  bool local_attempt_terminal()const{return local_terminal_;}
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
 inline constexpr size_t verified_mission_result_size=36;
 inline std::array<uint8_t,verified_mission_result_size> verified_mission_result_packet(uint64_t id,MissionResult result={}){
  if(!result.candidate_revision)result={};auto legacy=mission_result_packet(id,result);std::array<uint8_t,verified_mission_result_size> b{};std::copy(legacy.begin(),legacy.end(),b.begin());std::memcpy(b.data(),"LLS7UP02",8);
  for(size_t i=0;i<4;++i)b[32+i]=uint8_t(result.candidate_revision>>(24-8*i));return b;
 }
 inline bool parse_mission_result(const uint8_t* b,size_t n,MissionResult& v){
  if((n!=mission_result_size&&n!=verified_mission_result_size)||b[24]>mission_script_names.size()||b[25]>3)return false;
  const bool verified=n==verified_mission_result_size;
  const bool terminal_only=!std::memcmp(b,verified?"LLS7DN03":"LLS7DN01",8);
  if(!terminal_only&&std::memcmp(b,verified?"LLS7DN02":"LLS7DN00",8))return false;
  if((terminal_only&&!b[25])||b[26])return false;
  for(size_t i=27;i<mission_result_size;++i)if(b[i])return false;
  v={};v.id=get64(b+8);
  for(size_t i=0;i<4;++i){v.epoch=(v.epoch<<8)|b[16+i];v.seq=(v.seq<<8)|b[20+i];}
  v.candidate=b[24];v.status=b[25];v.terminal_only=terminal_only;
  if(verified){for(size_t i=32;i<36;++i)v.candidate_revision=(v.candidate_revision<<8)|b[i];if(bool(v.candidate_revision)!=bool(v.status))return false;}
  return v.status?(v.id&&v.epoch&&v.seq&&v.candidate):(!v.id&&!v.epoch&&!v.seq&&!v.candidate);
 }
 inline bool verified_result_candidate_matches(const MissionResult& r,const HostStoryState& h,const HostMissionCandidate& w,Clock::time_point now){
  return r.candidate_revision&&result_epoch_matches(h,r.epoch)&&w.id==h.id&&w.epoch==r.epoch&&w.candidate==r.candidate&&w.seq==r.candidate_revision&&w.seen!=Clock::time_point{}&&now>=w.seen&&now-w.seen<std::chrono::seconds(8);
 }
 inline bool accept_mission_result(MissionResult& current,MissionResult next,const HostStoryState& h,Clock::time_point now){
  if(!next.status)return false; // no event: retain sequence watermark, local age expires it
  if(next.id!=h.id||!result_epoch_matches(h,next.epoch))return false;
  if(current.id==next.id&&current.epoch==next.epoch&&current.seq){
   if(next.terminal_only&&current.seq==next.seq&&current.status==next.status&&current.candidate==next.candidate&&current.candidate_revision==next.candidate_revision){current.terminal_only=true;return true;}return false;
  }
  next.seen=now;current=next;return true;
 }
 // The selected relay's expired V2 receipt is a replay watermark only.
 // A late guest has no active candidate witness after the mission ends.
 // Accept that receipt only in the exact immediately following inactive
 // epoch; never use this exception for a fresh banner or active terminal gate.
 inline bool accept_relay_mission_result(MissionResult& current,MissionResult next,const HostStoryState& h,const HostMissionCandidate& w,Clock::time_point now){
  if(!h.id||h.seen==Clock::time_point{}||now<h.seen||now-h.seen>=std::chrono::seconds(3))return false;
  if(next.candidate_revision&&!verified_result_candidate_matches(next,h,w,now)){
   if(h.active||!next.terminal_only||next.id!=h.id||!result_epoch_matches(h,next.epoch))return false;
  }
  return accept_mission_result(current,next,h,now);
 }
 inline std::string mission_result_label(const MissionResult& r,bool cz){
  if(!r.status)return {};
  std::string text= r.status==1?(cz?"Host nahlasil splneni mise: ":"Host registered mission passed: "):r.status==2?(cz?"Host ohlasil neuspech: ":"Host reported mission failed: "):(cz?"Host zrusil misi: ":"Host reported mission cancelled: ");
  return text+std::string(mission_script_label(r.candidate));
 }

// LLM1: opt-in capability/control transport for separate online modules.
// No module action is sent automatically; only bounded read-only polls.
inline constexpr size_t modules_wire_size=128;
inline constexpr uint8_t module_version=7;
inline constexpr uint16_t module_gps=1,module_party=2,module_race=4,module_trial=8,module_cops=16,module_vip=32,module_zombie=64,module_jobs=128,module_cargo=256,module_supported=511,module_taxi_proof=512,module_human_taxi_proof=1024,module_capabilities=module_supported|module_taxi_proof|module_human_taxi_proof;
enum class ModuleCommand:uint8_t { Poll=0, Configure=1, StartRace=2, StopRace=3, JoinParty=4, StartTrial=5, RolePolice=6, RoleRunner=7, RoleLeave=8, StartCops=9, RoleVIP=10, RoleEscort=11, StartVIP=12, StartZombie=13, ObserveZombie=14, ZombieReport=15, StartJob=16, AcceptJob=17, CompleteJob=18, AbortJob=19, JobPoint=20, JobClear=21, StartCargo=22, StartVerifiedTaxi=23, StartHumanTaxi=24, JoinHumanTaxi=25 };
struct ModulePoint {float x=0,y=0,z=0;};
inline bool valid_module_point(ModulePoint p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::abs(p.x)<=10000&&std::abs(p.y)<=10000&&std::abs(p.z)<=10000;}
inline uint32_t module_get32(const uint8_t* b){uint32_t v=0;for(int i=0;i<4;i++)v=(v<<8)|b[i];return v;}
inline void module_put32(uint8_t* b,uint32_t v){for(int i=0;i<4;i++)b[i]=uint8_t(v>>(24-i*8));}
using ModulePacket=std::array<uint8_t,modules_wire_size>;
inline constexpr size_t cargo_proof_wire_size=40;
using CargoProofPacket=std::array<uint8_t,cargo_proof_wire_size>;
inline bool cargo_model_allowed(uint32_t hash){return hash==model_hash("mule")||hash==model_hash("yankee")||hash==model_hash("boxville");}
inline bool cargo_proof_packet(CargoProofPacket& out,uint64_t sender,uint32_t pose_seq,uint32_t epoch,uint32_t hash,uint32_t generation){
 if(!sender||!pose_seq||!epoch||(hash?(!cargo_model_allowed(hash)||!generation):generation!=0))return false;
 out={};std::memcpy(out.data(),"LLJ1UP00",8);out[8]=1;out[9]=hash?1:0;put64(out.data()+12,sender);module_put32(out.data()+20,pose_seq);module_put32(out.data()+24,epoch);module_put32(out.data()+28,hash);module_put32(out.data()+32,generation);return true;
}
inline bool taxi_proof_packet(CargoProofPacket& out,uint64_t sender,uint32_t pose_seq,uint32_t epoch,uint32_t hash,uint32_t generation){
 if(!sender||!pose_seq||!epoch||(hash?(hash!=model_hash("taxi")||!generation):generation!=0))return false;
 out={};std::memcpy(out.data(),"LLJ1UP00",8);out[8]=1;out[9]=hash?2:3;put64(out.data()+12,sender);module_put32(out.data()+20,pose_seq);module_put32(out.data()+24,epoch);module_put32(out.data()+28,hash);module_put32(out.data()+32,generation);return true;
}
struct TaxiGeneration {
 uint32_t handle=0,generation=0;
 void observe(uint32_t next){if(next!=handle){handle=next;if(++generation==0)++generation;}}
 void reset(){handle=generation=0;}
};
inline bool module_request(ModulePacket& out,uint64_t id,uint32_t seq,uint32_t epoch,ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){
 if(!id||!seq||uint8_t(cmd)>25||(mask&~module_supported)||(cmd!=ModuleCommand::Configure&&mask))return false;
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
 uint16_t supported=0,enabled=0;uint64_t host=0;uint32_t epoch=0,revision=0,finish_ms=0,elapsed_ms=0;bool race_active=false,trial_active=false,joined=false,cops_active=false,cops_finished=false,vip_active=false,vip_finished=false,vip_won=false,zombie_active=false,zombie_finished=false,zombie_won=false;uint32_t zombie_token=0;uint8_t zombie_count=0;bool job_active=false;uint8_t job_state=0,job_draft=0,job_kind=0;uint32_t job_token=0,job_points=0;
 uint8_t checkpoint=0,lap=0,laps=0,point_kind=0,count=0,role=0;ModulePoint point{};std::array<ModuleStanding,4> standings{};Clock::time_point seen{};
};
inline bool environment_module_clear(const ModuleState& m){
 // race_active is the legacy aggregate wire flag; explicit checks keep the
 // safety gate intact if a newer module is represented independently.
 return !(m.race_active||m.trial_active||m.cops_active||m.vip_active||m.zombie_active||m.job_active||m.job_draft);
}
inline bool parse_module_state(const uint8_t* b,size_t n,ModuleState& out){
 if(n!=modules_wire_size||std::memcmp(b,"LLM1DN00",8)||b[8]!=module_version||b[9]>6||(b[9]==6?(b[14]<1||b[14]>4):b[14]!=0)||b[15]||b[32]>1||(b[9]==5?b[33]>18:b[33]>7)||b[34]>3||b[35]>3||b[44]>2||b[45]>4||b[46]>8||b[47]>4||(b[9]!=5&&b[9]!=6&&b[9]!=0&&(b[60]||b[61]||b[62]||b[63])))return false;
 ModuleState s{};s.race_active=b[9]!=0;s.trial_active=b[9]==2;s.cops_active=b[9]==3;s.cops_finished=s.cops_active&&b[46]==2;s.vip_active=b[9]==4;s.vip_finished=s.vip_active&&b[46]>=2;s.vip_won=s.vip_active&&b[46]==2;s.zombie_active=b[9]==5;s.zombie_finished=s.zombie_active&&b[46]>=2;s.zombie_won=s.zombie_active&&b[46]==2;s.zombie_token=s.zombie_active?module_get32(b+60):0;s.job_active=b[9]==6;s.job_state=s.job_active?b[46]:0;s.job_kind=s.job_active?b[14]:0;s.job_token=s.job_active?module_get32(b+60):0;s.zombie_count=s.zombie_active?b[33]:0;s.role=b[47];s.supported=get16(b+10);s.enabled=get16(b+12);s.host=get64(b+16);s.epoch=module_get32(b+24);s.revision=module_get32(b+28);s.joined=b[32]!=0;s.checkpoint=s.zombie_active?0:b[33];s.lap=b[34];s.laps=b[35];s.finish_ms=s.job_active?0:module_get32(b+36);s.job_points=s.job_active?module_get32(b+36):0;s.elapsed_ms=module_get32(b+40);s.point_kind=b[44];s.count=b[45];
 const auto draft=!s.race_active?module_get32(b+60):0;if(draft>2||(draft&&!(s.enabled&module_jobs)))return false;s.job_draft=uint8_t(draft);
 if((s.supported&~module_capabilities)||(s.enabled&~module_supported)||(s.enabled&~s.supported)||(!s.host&&(s.enabled||s.race_active||s.joined||s.count))||s.finish_ms>600000||s.elapsed_ms>600000||s.lap>s.laps||
    (s.role&&!(s.enabled&(s.role<=2?module_cops:module_vip)))||(s.job_active?(!s.job_state||!(s.enabled&module_jobs)||(s.job_kind==2&&!(s.enabled&module_cargo))||!s.job_token||s.count>(s.job_kind==4?2:1)||s.checkpoint||s.lap||s.laps||s.elapsed_ms>180000||s.job_points>10000||(s.job_state==5)!=(s.job_points>0)||(s.joined&&!s.count)||(s.job_state>=2&&s.job_state<=6&&!s.count)||(s.job_state==1&&s.count)||(s.point_kind==1&&(!s.joined||s.job_state<2||s.job_state>4))):s.zombie_active?(!b[46]||b[46]>3||!(s.enabled&module_zombie)||!s.zombie_token||!s.count||s.lap||s.laps||s.finish_ms||s.elapsed_ms>180000||s.point_kind==1||s.zombie_won!=(s.zombie_count==18)):s.vip_active?(!b[46]||!(s.enabled&module_vip)||s.count<2||s.laps!=1||s.elapsed_ms>180000||(s.vip_finished&&s.point_kind==1)||(!s.joined&&(s.checkpoint||s.lap||s.finish_ms))||(s.joined&&s.vip_won!=(s.lap==1&&s.finish_ms>0))):s.cops_active?(!b[46]||b[46]>2||!(s.enabled&module_cops)||s.count<2||s.checkpoint||s.lap||s.laps||s.finish_ms||s.elapsed_ms>90000||s.point_kind==1):b[46]!=0)||
    (!s.job_active&&!s.zombie_active&&!s.vip_active&&!s.cops_active&&(s.race_active?(!s.laps||(s.trial_active?(!(s.enabled&module_trial)||s.count!=1):((s.enabled&(module_party|module_race))!=(module_party|module_race)))):(s.checkpoint||s.lap||s.laps||s.finish_ms||s.elapsed_ms)))||
    (s.trial_active&&!s.joined&&(s.checkpoint||s.lap||s.finish_ms))||
    (s.point_kind==1&&(!s.race_active||!s.joined||s.finish_ms))||(s.point_kind==2&&!(s.enabled&module_gps)))return false;
 s.point={unbits(module_get32(b+48)),unbits(module_get32(b+52)),unbits(module_get32(b+56))};
 if(!valid_module_point(s.point)||(!s.point_kind&&(s.point.x||s.point.y||s.point.z)))return false;
 uint64_t prior=0;unsigned police=0,runners=0,vips=0,escorts=0,zhosts=0,jobDrivers=0,jobPassengers=0;uint8_t vipCheckpoint=0,vipLap=0;uint32_t vipFinish=0;for(size_t i=0;i<4;++i){const auto* a=b+64+i*16;if(i>=s.count){for(size_t j=0;j<16;++j)if(a[j])return false;continue;}
  auto& r=s.standings[i];r={get64(a),a[8],a[9],module_get32(a+12),a[10],a[11]!=0};
  if(!r.id||r.id<=prior||a[10]>8||a[11]>1||(r.role&&!(s.enabled&(r.role<=2?module_cops:r.role<=4?module_vip:r.role<=6?module_zombie:module_jobs)))||(r.role>=5&&r.role<=6&&!s.zombie_active)||(r.role>=7&&(!s.job_active||(r.role==8&&s.job_kind!=4)))||(r.captured&&(!s.cops_active||r.role!=2))||(s.cops_active&&(!r.role||r.role>2||r.lap||r.checkpoint||r.finish_ms))||r.lap>s.laps||r.checkpoint>7||r.finish_ms>600000||(!s.race_active&&(r.lap||r.checkpoint||r.finish_ms)))return false;
  if(s.trial_active&&(r.id!=s.host||(s.joined&&(r.lap!=s.lap||r.checkpoint!=s.checkpoint||r.finish_ms!=s.finish_ms))))return false;
  if(r.role==1)++police;else if(r.role==2)++runners;else if(r.role==3)++vips;else if(r.role==4)++escorts;
  if(s.job_active){if((r.role!=7&&(s.job_kind!=4||r.role!=8))||r.lap||r.checkpoint||r.finish_ms||r.captured)return false;if(r.role==7)++jobDrivers;else ++jobPassengers;}
  if(s.zombie_active){if(r.role<5||r.role>6||(r.role==5)!=(r.id==s.host)||r.lap||r.checkpoint||r.finish_ms||r.captured)return false;if(r.role==5)++zhosts;}
  if(s.vip_active){if(r.role<3||(r.role==3)!=(r.id==s.host)||s.vip_won!=(r.lap==1&&r.finish_ms>0))return false;
   if(i==0){vipCheckpoint=r.checkpoint;vipLap=r.lap;vipFinish=r.finish_ms;}
   else if(vipCheckpoint!=r.checkpoint||vipLap!=r.lap||vipFinish!=r.finish_ms)return false;
   if(s.joined&&(s.checkpoint!=r.checkpoint||s.lap!=r.lap||s.finish_ms!=r.finish_ms))return false;
  }
  prior=r.id;
 }if(s.job_active&&(jobDrivers!=(s.count?1u:0u)||jobPassengers>1))return false;if(s.zombie_active&&zhosts!=1)return false;if(s.cops_active&&(!police||!runners||(s.joined&&(!s.role||s.role>2))))return false;if(s.vip_active&&(vips!=1||!escorts||(s.joined&&s.role<3)))return false;out=s;return true;
}
// LLJ2 dual human witness: exact reporter pose seq, epoch, job token,
// named driver/passenger and driver's seat-map generation. No local handle.
inline constexpr size_t human_taxi_wire_size=56;
using HumanTaxiPacket=std::array<uint8_t,human_taxi_wire_size>;
struct HumanTaxiWitness {
 uint64_t driver=0,passenger=0;uint32_t token=0,seat_map=0,taxi_gen=0;uint8_t phase=0,role=0,seat=0;
 bool scope_equal(HumanTaxiWitness q)const{return token&&token==q.token&&driver==q.driver&&passenger==q.passenger&&role==q.role;}
};
inline HumanTaxiWitness human_taxi_scope(const ModuleState& s,uint64_t self){
 HumanTaxiWitness q{};
 if(!self||!s.job_active||s.job_kind!=4||s.job_state<2||s.job_state>4||!s.job_token||s.count!=2||!s.joined)return q;
 for(size_t i=0;i<s.count;++i){const auto& r=s.standings[i];if(r.role==7)q.driver=r.id;if(r.role==8)q.passenger=r.id;}
 if(!q.driver||!q.passenger||q.driver==q.passenger||(self!=q.driver&&self!=q.passenger))return {};
 q.token=s.job_token;q.role=self==q.driver?1:2;return q;
}
inline bool human_taxi_packet(HumanTaxiPacket& out,uint64_t sender,uint32_t seq,uint32_t epoch,HumanTaxiWitness q){
 if(!sender||!seq||!epoch)return false;
 if(q.phase==0){if(q.role||q.seat||q.token||q.driver||q.passenger||q.seat_map||q.taxi_gen)return false;}
 else if((q.phase!=1&&q.phase!=2)||!q.seat||q.seat>8||!q.token||!q.driver||!q.passenger||q.driver==q.passenger||!q.seat_map||
   !((q.role==1&&q.driver==sender&&q.taxi_gen)||(q.role==2&&q.passenger==sender&&!q.taxi_gen)))return false;
 out={};std::memcpy(out.data(),"LLJ2UP00",8);out[8]=1;out[9]=q.phase;out[10]=q.role;out[11]=q.seat;put64(out.data()+12,sender);module_put32(out.data()+20,seq);module_put32(out.data()+24,epoch);module_put32(out.data()+28,q.token);put64(out.data()+32,q.driver);put64(out.data()+40,q.passenger);module_put32(out.data()+48,q.seat_map);module_put32(out.data()+52,q.taxi_gen);return true;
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
inline constexpr uint16_t aclHeal=1,aclVehicle=2,aclUnarmed=4,aclAvatar=8,aclLegacy=7,aclAll=15;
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
 out={};std::memcpy(out.data(),"LLA1UP00",8);out[8]=2;out[9]=uint8_t(cmd);put16(out.data()+10,mask);put64(out.data()+12,id);module_put32(out.data()+20,seq);module_put32(out.data()+24,epoch);put64(out.data()+28,target);return true;
}
inline bool parse_acl_state(const uint8_t* b,size_t n,ACLState& out){
 if(n!=acl_wire_size||std::memcmp(b,"LLA1DN00",8)||(b[8]!=1&&b[8]!=2)||b[9]>1||b[40]>4)return false;
 for(size_t i=41;i<64;i++)if(b[i])return false;
 ACLState s{};s.suspended=b[9]!=0;s.supported=get16(b+10);s.default_rights=get16(b+12);s.rights=get16(b+14);s.host=get64(b+16);s.epoch=module_get32(b+24);s.revision=module_get32(b+28);s.recipient=get64(b+32);s.count=b[40];
 if(!s.recipient||(s.host&&(!s.epoch||!s.revision))||(s.supported&~(b[8]==1?aclLegacy:aclAll))||(s.default_rights&~s.supported)||(s.rights&~s.supported)||(s.suspended&&s.rights)||(!s.host&&(!s.suspended||s.default_rights||s.rights)))return false;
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
struct ACLWrite {
 ACLWriteStatus result=ACLWriteStatus::Idle;
 uint64_t host=0,target=0;uint32_t epoch=0,baseline=0;uint16_t mask=0;
 ACLCommand command=ACLCommand::Poll;Clock::time_point sent{};
 bool same_authority(const HostStoryState& h,uint64_t self)const{
  return self&&host==self&&host==h.id&&epoch==h.epoch;
 }
 ACLWriteStatus status(const HostStoryState& h,uint64_t self,Clock::time_point now)const{
  if(result==ACLWriteStatus::Idle)return result;
  if(!same_authority(h,self))return ACLWriteStatus::Unconfirmed;
  if(result==ACLWriteStatus::Pending&&(now<sent||now-sent>=std::chrono::seconds(2)))return ACLWriteStatus::Unconfirmed;
  return result;
 }
 bool blocks(const HostStoryState& h,uint64_t self)const{
  // Timeout is uncertainty, not permission to compose another full mask.
  return same_authority(h,self)&&(result==ACLWriteStatus::Pending||result==ACLWriteStatus::Unconfirmed);
 }
 static bool matches(const ACLState& state,ACLCommand cmd,uint16_t value,uint64_t id){
  if(cmd==ACLCommand::SetDefault)return state.default_rights==value;
  if(cmd!=ACLCommand::SetPlayer&&cmd!=ACLCommand::ClearPlayer)return false;
  for(size_t i=0;i<state.count;++i)if(state.rows[i].id==id){
   const auto& row=state.rows[i];
   return cmd==ACLCommand::ClearPlayer?!row.override_set:(row.override_set&&row.configured==value);
  }
  return false;
 }
 static bool target_present(const ACLState& state,ACLCommand cmd,uint64_t id){
  if(cmd==ACLCommand::SetDefault)return !id;
  for(size_t i=0;i<state.count;++i)if(state.rows[i].id==id)return id!=0;
  return false;
 }
 void begin(const HostStoryState& h,uint32_t revision,ACLCommand cmd,uint16_t value,uint64_t id,Clock::time_point now){
  result=ACLWriteStatus::Pending;host=h.id;epoch=h.epoch;baseline=revision;command=cmd;mask=value;target=id;sent=now;
 }
 bool retryable(const ACLState& state,const HostStoryState& h,uint64_t self,Clock::time_point now)const{
  // Only retry the exact unresolved intent, not another toggle or an edit
  // based on an intervening authoritative revision. One LAN host endpoint
  // owns the request sequence; no other authority inherits this retry.
  return blocks(h,self)&&status(h,self,now)==ACLWriteStatus::Unconfirmed&&now>=sent&&
   state.host==host&&state.epoch==epoch&&state.recipient==self&&state.supported&&
   state.revision==baseline&&!(mask&~state.supported)&&target_present(state,command,target);
 }
 void retried(Clock::time_point now){result=ACLWriteStatus::Pending;sent=now;}
 void observe(const ACLState& state,const HostStoryState& h,uint64_t self,Clock::time_point now){
  if((result==ACLWriteStatus::Pending||result==ACLWriteStatus::Unconfirmed)&&self&&host==self&&h.id==self&&state.host==self&&state.recipient==self&&state.epoch==h.epoch&&state.supported&&now>=sent&&int32_t(h.epoch-epoch)>0&&int32_t(state.revision-baseline)>0){*this={};return;}
  if(!blocks(h,self)||now<sent||state.host!=host||state.epoch!=epoch||state.recipient!=self)return;
  // A queued heartbeat may arrive after the write or after its timeout.
  // Never unlock on the pre-write revision, regardless of receipt time.
  if(int32_t(state.revision-baseline)<=0)return;
  result=matches(state,command,mask,target)?ACLWriteStatus::Confirmed:ACLWriteStatus::Unconfirmed;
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
 enum class GuestGuardStatus {Disabled,Idle,HooksUnconfirmed,AwaitingAuthority,LocalHost,Conflict,GuestGateReady};
 class GuestMissionGate {
  // Display witness only: binds the last evaluated guard frame to the
  // current authority. No changes to mission policy or native hook activation.
  uint64_t status_own_=0,status_host_=0;uint32_t status_epoch_=0;
  bool status_frame_=false;
  bool block_=false,guest_=false,available_=false,launch_available_=false,conflict_=false;
 public:
  void set_available(bool available){available_=available;}
  void set_launch_available(bool available){launch_available_=available;}
  void frame(bool enabled,bool joined,bool connected,uint64_t own,const HostStoryState& h){
   status_frame_=enabled&&joined&&connected&&own&&h.id&&h.epoch;
   status_own_=own;status_host_=h.id;status_epoch_=h.epoch;
   if(!enabled||!joined)conflict_=false;
   guest_=enabled&&joined&&connected&&own&&h.id&&h.id!=own;
   block_=enabled&&joined&&(!connected||!own||h.id!=own);
  }
  bool block(std::string_view script)const{return available_&&block_&&script_name_equal(script,"main");}
  void observed_launch(std::string_view caller,std::string_view target,uint32_t thread){
   if(launch_available_&&block_&&thread&&script_name_equal(caller,"main")&&mission_script_id(target))conflict_=true;
  }
  void observe_local_story(bool known,bool active){if(guest_&&known&&active)conflict_=true;}
  bool independent_story_conflict()const{return conflict_;}
  bool confirmed_guest()const{return available_&&launch_available_&&guest_&&!conflict_;}
  GuestGuardStatus status(bool enabled,bool joined,bool connected,uint64_t own,const HostStoryState& h)const{
   if(!enabled)return GuestGuardStatus::Disabled;
   if(!joined)return GuestGuardStatus::Idle;
   if(!available_||!launch_available_)return GuestGuardStatus::HooksUnconfirmed;
   if(!connected||!own||!h.id||!h.epoch||!status_frame_||status_own_!=own||status_host_!=h.id||status_epoch_!=h.epoch)
    return GuestGuardStatus::AwaitingAuthority;
   if(h.id==own)return !guest_&&!block_?GuestGuardStatus::LocalHost:GuestGuardStatus::AwaitingAuthority;
   if(conflict_)return GuestGuardStatus::Conflict;
   // Readiness of the local script gate is not proof of actual suppression,
   // host campaign completion, filesystem isolation, or remote hook readiness.
   return confirmed_guest()&&block_?GuestGuardStatus::GuestGateReady:GuestGuardStatus::AwaitingAuthority;
  }
 };
 inline GuestMissionGate& guest_mission_gate(){static GuestMissionGate v;return v;}
 inline void observe_main_mission_launch(std::string_view caller,std::string_view target,uint32_t thread,Clock::time_point now){
  if(mission_observation().launched(caller,target,thread,now))guest_mission_gate().observed_launch(caller,target,thread);
 }

 struct MissionActor {uint32_t serial=0,model=0;uint8_t kind=0,flags=0,candidate=0;uint16_t health=0;Pose pose{};};
 inline bool valid_mission_actor(const MissionActor& a){return a.serial&&a.model&&(a.kind==ActorPed||a.kind==ActorCar)&&a.candidate&&a.candidate<=mission_script_names.size()&&
  !(a.flags&~(ActorAlive|ActorVisual|ActorCombat))&&(!(a.flags&ActorVisual)||(a.flags&ActorAlive))&&
 (!(a.flags&ActorCombat)||(a.kind==ActorPed&&(a.flags&(ActorAlive|ActorVisual))==(ActorAlive|ActorVisual)))&&valid(a.pose)&&!a.pose.car;}
 struct MissionActorSnapshot {uint64_t id=0;uint32_t epoch=0,revision=0;std::vector<MissionActor> actors;Clock::time_point seen{};uint32_t candidate_revision=0;uint16_t source_age_ms=0;uint32_t request=0;uint64_t requester=0;bool age_stamped=false;};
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
 inline std::vector<uint8_t> verified_mission_actor_packet(uint64_t id,uint32_t epoch,uint32_t seq,uint32_t candidate_revision,const std::vector<MissionActor>& actors,bool age_reply=false){
  if(!id||!epoch||!seq||(!actors.empty()&&!candidate_revision))return {};
  auto b=mission_actor_packet(id,epoch,seq,actors);if(b.empty())return {};
  b.insert(b.begin()+mission_actor_header,4,0);std::memcpy(b.data(),age_reply?"LLS8UP02":"LLS8UP01",8);actor_put32(b.data()+mission_actor_header,actors.empty()?0:candidate_revision);return b;
 }
 inline bool parse_mission_actor_snapshot(const uint8_t* b,size_t n,MissionActorSnapshot& v){
  if(n<mission_actor_header)return false;
  const bool aged=!std::memcmp(b,"LLS8DN02",8);const bool verified=aged||!std::memcmp(b,"LLS8DN01",8);const size_t header=mission_actor_header+(verified?4:0)+(aged?12:0);
  if((!verified&&std::memcmp(b,"LLS8DN00",8))||b[24]>mission_actor_cap||(!aged&&(b[25]||b[26]))||b[27]||n!=header+b[24]*mission_actor_record)return false;
  v={};v.id=get64(b+8);v.epoch=actor_get32(b+16);v.revision=actor_get32(b+20);
  if(!v.id||!v.epoch||(!v.revision&&b[24]))return false;
  if(verified){v.candidate_revision=actor_get32(b+mission_actor_header);if(bool(v.candidate_revision)!=bool(b[24]))return false;}
  if(aged){v.age_stamped=true;v.source_age_ms=get16(b+25);v.request=actor_get32(b+32);v.requester=get64(b+36);if(!v.request||!v.requester||v.source_age_ms>=1500||(!b[24]&&v.source_age_ms))return false;}
  for(size_t i=0;i<b[24];++i){const auto* d=b+header+i*mission_actor_record;MissionActor a{};
   a.serial=actor_get32(d);a.kind=d[4];a.flags=d[5];a.candidate=d[6];a.model=actor_get32(d+8);a.health=get16(d+12);
   a.pose={unbits(actor_get32(d+16)),unbits(actor_get32(d+20)),unbits(actor_get32(d+24)),unbits(actor_get32(d+28))};
   if(d[7]||d[14]||d[15]||!valid_mission_actor(a)||std::any_of(v.actors.begin(),v.actors.end(),[&](const auto& x){return x.serial==a.serial;}))return false;
   v.actors.push_back(a);
  }
  return true;
 }
 inline bool accept_mission_actors(MissionActorSnapshot& current,MissionActorSnapshot next,const HostStoryState& h,Clock::time_point now,std::optional<std::chrono::milliseconds> age={}){
  if(next.age_stamped&&!age)return false;
  if(!h.active||h.id!=next.id||h.epoch!=next.epoch)return false;
  if(current.id==next.id&&current.epoch==next.epoch&&current.seen!=Clock::time_point{}&&int32_t(next.revision-current.revision)<=0)return false;
  next.seen=now-age.value_or(std::chrono::milliseconds{});current=std::move(next);return true;
 }
 // A response must belong to this connection and one actual current query.
 struct MissionActorAgeRequest {
  uint64_t requester=0,host=0;uint32_t epoch=0,sequence=0;Clock::time_point sent{};bool mode=false;
  void begin(uint64_t own,const HostStoryState& h,uint32_t seq,Clock::time_point now){requester=own;host=h.id;epoch=h.epoch;sequence=seq;sent=now;mode=true;}
  bool accept(MissionActorSnapshot& current,MissionActorSnapshot next,const HostStoryState& h,Clock::time_point now){
   if(!mode||!next.age_stamped||!sequence||next.request!=sequence||next.requester!=requester||next.id!=host||next.epoch!=epoch||h.id!=host||h.epoch!=epoch||!h.active||sent==Clock::time_point{}||now<sent||now-sent>=std::chrono::milliseconds(1500))return false;
   const auto bound=std::chrono::milliseconds(next.source_age_ms)+std::chrono::ceil<std::chrono::milliseconds>(now-sent);sequence=0;sent={};
   if(bound>=std::chrono::milliseconds(1500)){next.actors.clear();next.candidate_revision=0;return accept_mission_actors(current,std::move(next),h,now,std::chrono::milliseconds{});}
   return accept_mission_actors(current,std::move(next),h,now,bound);
  }
 };
 // Once LLS3 is observed in this epoch, an old-candidate actor snapshot
 // cannot remain visible or become interactive on a rejoining guest.
 inline bool mission_actor_candidate_matches(const MissionActorSnapshot& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){
  if(v.actors.empty())return true;
  if(v.candidate_revision&&(m.id!=h.id||m.epoch!=h.epoch||m.seq!=v.candidate_revision||m.seen==Clock::time_point{}))return false;
  // Initial LLS3 revision zero has no host publication yet. Only legacy
  // records may use it; verified records require nonzero exact revision above.
  if(!m.seq||m.seen==Clock::time_point{}||m.id!=h.id||m.epoch!=h.epoch)return true;
  if(!m.candidate||now<m.seen||now-m.seen>=std::chrono::seconds(3))return false;
  return std::all_of(v.actors.begin(),v.actors.end(),[&](const auto& a){return a.candidate==m.candidate;});
 }
 inline void restrict_mission_actor_candidate(MissionActorSnapshot& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){
  if(!mission_actor_candidate_matches(v,h,m,now))v.actors.clear(); // keep revision watermark
 }
 struct MissionActorRef {uint32_t serial=0,entity=0,blip=0;uint8_t kind=0,candidate=0;bool startup_visual_only=false;};
 enum class ActorVisibility {Gone,Hidden,Visible};
 class MissionActorObservation {
  uint64_t owner_=0;uint32_t epoch_=0,serial_=0,revision_=0;uint8_t candidate_=0;bool hooks_=false;
  Clock::time_point frame_{};std::vector<MissionActorRef> refs_;
  uint64_t staged_owner_=0;uint32_t staged_epoch_=0,baseline_=0,baseline_thread_=0;MissionLaunchWitness staged_launch_{};
  Clock::time_point staged_frame_{};bool staged_local_active_=false,staged_host_active_=false;std::vector<MissionActorRef> staged_;
  void clear_startup(){staged_owner_=0;staged_epoch_=baseline_=baseline_thread_=0;staged_launch_={};staged_frame_={};staged_local_active_=staged_host_active_=false;staged_.clear();}
  bool track_launch(MissionLaunchWitness w,Clock::time_point now){
   if(!staged_owner_||staged_frame_==Clock::time_point{}||now<staged_frame_||now-staged_frame_>std::chrono::milliseconds(500)){clear_startup();return false;}
   if(!staged_launch_.serial){
    if(w.serial==baseline_)return false;
    if(!w.serial||!w.candidate||!w.thread||w.thread==baseline_thread_||w.seen==Clock::time_point{}||w.seen<staged_frame_||now<w.seen){clear_startup();return false;}
    staged_launch_=w;
   }
   if(w.serial!=staged_launch_.serial||w.candidate!=staged_launch_.candidate||w.thread!=staged_launch_.thread||w.seen!=staged_launch_.seen||now<staged_launch_.seen||now-staged_launch_.seen>std::chrono::seconds(2)){clear_startup();return false;}
   return true;
  }
  bool hold_=false,bound_=false;uint32_t attempt_=0;
  void park(){owner_=0;epoch_=revision_=0;candidate_=0;frame_={};}
  void clear(){park();refs_.clear();attempt_=0;bound_=false;}
  void lose(){if(attempt_)park();else clear();}
 public:
  // Keep what the current attempt's own script created while nothing may be
  // published; frame() exposes it again only under fresh authority.
  void hold(bool on){hold_=on;if(!on)attempt_=0;}
  void available(bool b){hooks_=b;if(!b){clear();clear_startup();}}
  void frame(uint64_t own,const HostStoryState& h,bool allowed,uint8_t candidate,uint32_t revision,Clock::time_point now,uint32_t attempt=0){
   if(hold_&&attempt!=attempt_){clear();attempt_=attempt;}
   if(!hooks_||!allowed||!own||h.id!=own||!h.active||!h.epoch||!candidate){lose();return;}
   if(owner_!=own||epoch_!=h.epoch||candidate_!=candidate||(revision_&&revision_!=revision)||frame_==Clock::time_point{}||now<frame_||now-frame_>std::chrono::milliseconds(500))lose();
   if(attempt_){refs_.erase(std::remove_if(refs_.begin(),refs_.end(),[&](const auto& r){return r.candidate!=candidate;}),refs_.end());bound_|=revision!=0;}
   owner_=own;epoch_=h.epoch;candidate_=candidate;revision_=revision;frame_=now;
  }
  // Initial script blips can be allocated before its first WAIT and before
  // the relay confirms the active candidate. Retain only the exact successful
  // main-launch witness from a fresh, already-authoritative idle host frame.
  // Promotion remains readback-checked and visual-only; never authorizes hits.
  void startup_frame(uint64_t own,const HostStoryState& h,bool permitted,bool local_active,uint8_t candidate,uint32_t revision,MissionLaunchWitness launch,Clock::time_point now){
   if(!hooks_||!permitted||!own||h.id!=own||!h.epoch){clear_startup();return;}
   if(staged_owner_){
    const uint32_t next=staged_epoch_==0xffffffffu?1u:staged_epoch_+1u;
    if(staged_owner_!=own||(!h.active&&h.epoch!=staged_epoch_)||(h.active&&h.epoch!=next)||
       (staged_local_active_&&!local_active)||(staged_host_active_&&!h.active)){clear_startup();}
    else{
     const bool witnessed=track_launch(launch,now);
     if(staged_owner_&&(!witnessed&&(local_active||h.active))){clear_startup();}
     if(staged_owner_&&witnessed&&candidate&&candidate!=staged_launch_.candidate){clear_startup();}
     if(staged_owner_){
      staged_frame_=now;staged_local_active_|=local_active;staged_host_active_|=h.active;
      if(witnessed&&local_active&&h.active&&candidate&&revision&&owner_==own&&epoch_==h.epoch&&candidate_==candidate&&revision_==revision){
       for(const auto& r:staged_){
        if(refs_.size()>=mission_actor_cap)break;
        if(std::none_of(refs_.begin(),refs_.end(),[&](const auto& a){return a.blip==r.blip||(a.entity==r.entity&&a.kind==r.kind);}))refs_.push_back(r);
       }
       clear_startup();return;
      }
      return;
     }
    }
   }
   if(!local_active&&!h.active){staged_owner_=own;staged_epoch_=h.epoch;baseline_=launch.serial;baseline_thread_=launch.thread;staged_frame_=now;}
  }
  void observe(std::string_view script,uint8_t kind,uint32_t entity,uint32_t blip,Clock::time_point now,MissionLaunchWitness launch=mission_observation().launch_witness(),uint32_t caller_thread=0){
   if(!blip)return;
   // A recycled handle never inherits an identity, including an unrelated script.
   forget(blip);
   if(!hooks_||!entity||(kind!=ActorPed&&kind!=ActorCar))return;
   const auto script_id=mission_script_id(script);
   if(hold_&&launch.serial&&launch.thread&&launch.candidate){
    if(launch.serial!=attempt_){clear();clear_startup();attempt_=launch.serial;}
    // The launched script's own thread, whatever the network is doing.
    if(script_id!=launch.candidate||caller_thread!=launch.thread)return;
    refs_.erase(std::remove_if(refs_.begin(),refs_.end(),[&](const auto& r){return r.entity==entity&&r.kind==kind;}),refs_.end());
    if(refs_.size()>=mission_actor_cap)return;
    if(++serial_==0)++serial_;
    // Created before the relay ever confirmed this attempt: visual only.
    refs_.push_back({serial_,entity,blip,kind,script_id,!bound_});return;
   }
   if(!owner_||script_id!=candidate_||frame_==Clock::time_point{}||now<frame_||now-frame_>std::chrono::milliseconds(500)){
    if(!track_launch(launch,now)||!script_id||script_id!=staged_launch_.candidate||!caller_thread||caller_thread!=staged_launch_.thread)return;
    staged_.erase(std::remove_if(staged_.begin(),staged_.end(),[&](const auto& r){return r.entity==entity&&r.kind==kind;}),staged_.end());
    if(staged_.size()>=mission_actor_cap)return;
    if(++serial_==0)++serial_;
    staged_.push_back({serial_,entity,blip,kind,script_id,true});return;
   }
   refs_.erase(std::remove_if(refs_.begin(),refs_.end(),[&](const auto& r){return r.entity==entity&&r.kind==kind;}),refs_.end());
   if(refs_.size()>=mission_actor_cap)return;
   if(++serial_==0)++serial_;
   refs_.push_back({serial_,entity,blip,kind,candidate_});
  }
  MissionActorRef reference(uint32_t serial,uint8_t candidate,Clock::time_point now)const{
   if(hooks_&&owner_&&revision_&&candidate==candidate_&&frame_!=Clock::time_point{}&&now>=frame_&&now-frame_<=std::chrono::milliseconds(500))for(const auto& r:refs_)if(r.serial==serial&&r.candidate==candidate&&!r.startup_visual_only)return r;
   return {};
  }
  void forget(uint32_t blip){staged_.erase(std::remove_if(staged_.begin(),staged_.end(),[&](const auto& r){return r.blip==blip;}),staged_.end());refs_.erase(std::remove_if(refs_.begin(),refs_.end(),[&](const auto& r){return r.blip==blip;}),refs_.end());}
  template<class Read> std::vector<MissionActor> snapshot(uint8_t candidate,Read read){
   std::vector<MissionActor> out;if(!hooks_||!owner_||!revision_||candidate!=candidate_)return out;
   for(auto it=refs_.begin();it!=refs_.end();){MissionActor a{};a.serial=it->serial;a.kind=it->kind;a.candidate=it->candidate;
    const auto state=read(*it,a);
    if(it->startup_visual_only)a.flags&=~ActorCombat;
    if(state==ActorVisibility::Gone||(state==ActorVisibility::Visible&&!valid_mission_actor(a))){it=refs_.erase(it);continue;}
    if(state==ActorVisibility::Visible)out.push_back(a);
    ++it;
   }return out;
  }
 };
 inline MissionActorObservation& mission_actor_observation(){static MissionActorObservation o;return o;}
 // Only actors created by this tracker are moved/released. No local NPC/car
 // adoption, and bounded request cadence; a stale frame retires visuals.
 // The local native allocation lifetime is not available. On retirement,
 // require a finite nearby last-applied pose as an additional readback
 // witness. Uncertain handles are abandoned, not deleted or repositioned.
 inline bool mission_replica_position_matches(Pose expected,Pose actual){
  if(!valid(expected)||!valid(actual))return false;
  const auto dx=expected.x-actual.x,dy=expected.y-actual.y,dz=expected.z-actual.z;
  return dx*dx+dy*dy+dz*dz<=4.f;
 }
 enum class MissionActorContinuity:uint8_t {Unproven,Blocked,Ready};
 class MissionActorReplicas {
  struct Replica {uint32_t handle=0,model=0;uint8_t kind=0;bool pending=false,retired=false,combat=false;uint16_t baseline=0;Clock::time_point moved{},create_attempt{};Pose expected{};bool expected_known=false;};
  uint64_t authority_=0;uint32_t epoch_=0,candidate_revision_=0,snapshot_revision_=0;
  Clock::time_point attempt_{},snapshot_seen_{};
  std::unordered_map<uint32_t,Replica> replicas_;
 public:
  bool uses_ped(uint32_t handle)const{for(const auto& item:replicas_)if(handle&&item.second.handle==handle&&item.second.kind==ActorPed)return true;return false;}
  bool uses_vehicle(uint32_t handle)const{for(const auto& item:replicas_)if(handle&&item.second.handle==handle&&item.second.kind==ActorCar)return true;return false;}
  template<class Create,class Usable,class Move,class Release,class ReleaseModel>
  void tick(bool allowed,const MissionActorSnapshot& snapshot,Pose local,Clock::time_point now,Create create,Usable usable,Move move,Release release,ReleaseModel release_model){
   // Position-aware consumers can reject an unprovable allocation without
   // invoking cleanup against a potentially recycled native handle. Retain
   // its number only as a local exclusion until this exact actor scope ends.
   constexpr bool continuity=requires(Replica& r){usable(r.kind,r.handle,r.model,r.expected,r.expected_known);};
   auto discard=[&](Replica& r){
    if(r.handle&&!r.retired){if constexpr(requires{release(r.kind,r.handle,r.model,r.expected,r.expected_known);})release(r.kind,r.handle,r.model,r.expected,r.expected_known);else release(r.kind,r.handle,r.model);}
    if(r.pending)release_model(r.model);r={};
   };
   auto retire_unproven=[&](Replica& r){
    if constexpr(continuity){if(r.pending)release_model(r.model);r.pending=false;r.retired=true;r.baseline=0;}
    else{discard(r);r.retired=true;}
   };
   auto proven=[&](Replica& r){
    if constexpr(continuity){
     auto observed=usable(r.kind,r.handle,r.model,r.expected,r.expected_known);
     if constexpr(std::is_same_v<decltype(observed),MissionActorContinuity>){
      // A known allocation blocked by occupancy can use the existing
      // proof-aware relinquish path. Unproved identity must never do so.
      if(observed==MissionActorContinuity::Blocked){discard(r);r.retired=true;return false;}
      return observed==MissionActorContinuity::Ready;
     }else return bool(observed);
    }else return usable(r.kind,r.handle,r.model);
   };
   allowed=allowed&&snapshot.id&&snapshot.epoch&&snapshot.seen!=Clock::time_point{}&&now>=snapshot.seen&&now-snapshot.seen<std::chrono::seconds(2);
   if(!allowed||authority_!=snapshot.id||epoch_!=snapshot.epoch||candidate_revision_!=snapshot.candidate_revision){
    for(auto& item:replicas_)discard(item.second);
    replicas_.clear();authority_=allowed?snapshot.id:0;epoch_=allowed?snapshot.epoch:0;candidate_revision_=allowed?snapshot.candidate_revision:0;
   }
   snapshot_revision_=allowed?snapshot.revision:0;snapshot_seen_=allowed?snapshot.seen:Clock::time_point{};
   auto visible=[&](const MissionActor& a){float dx=a.pose.x-local.x,dy=a.pose.y-local.y,dz=a.pose.z-local.z;
    return (a.flags&ActorVisual)&&valid_mission_actor(a)&&valid(local)&&dx*dx+dy*dy+dz*dz<=100.f*100.f;};
   for(auto it=replicas_.begin();it!=replicas_.end();){
    auto found=std::find_if(snapshot.actors.begin(),snapshot.actors.end(),[&](const auto& a){return a.serial==it->first&&visible(a);});
    if(!allowed||found==snapshot.actors.end()){discard(it->second);it=replicas_.erase(it);}else ++it;
   }
   if(!allowed||!snapshot.id)return;
   // Existing replicas are refreshed first. Select at most one eligible
   // allocation by oldest attempt (unattempted first), so an unavailable
   // model cannot consume every global creation slot.
   const MissionActor* next=nullptr;
   const bool creation_due=attempt_==Clock::time_point{}||now-attempt_>=std::chrono::milliseconds(250);
   auto move_current=[&](Replica& r,const MissionActor& a){
    if(r.handle&&(r.moved==Clock::time_point{}||now-r.moved>=std::chrono::milliseconds(100))){
     if constexpr(continuity){if(!proven(r)){if(!r.retired)retire_unproven(r);return;}}
     move(r.handle,a);r.expected=a.pose;r.expected_known=true;r.moved=now;
    }
   };
   for(const auto& a:snapshot.actors)if(visible(a)){
    if(!replicas_.contains(a.serial)&&replicas_.size()>=mission_actor_cap)continue;
    auto& r=replicas_[a.serial];const bool combat=(a.flags&ActorCombat)!=0;
    if constexpr(continuity){if(r.retired)continue;}
    if(r.model&&(r.model!=a.model||r.kind!=a.kind||r.combat!=combat))discard(r);
    r.model=a.model;r.kind=a.kind;r.combat=combat;
    if(r.retired)continue;
    if(r.handle&&!proven(r)){if(!r.retired)retire_unproven(r);continue;}
    if(!r.handle){
     if(creation_due&&(!next||r.create_attempt<replicas_.at(next->serial).create_attempt))next=&a;
    }else move_current(r,a);
   }
   if(next){
    const auto& a=*next;auto& r=replicas_.at(a.serial);attempt_=r.create_attempt=now;bool invalid=false;
    if constexpr(requires{create(a,r.pending,invalid);})r.handle=create(a,r.pending,invalid);
    else r.handle=create(a,r.pending);
    if(r.handle){r.expected=a.pose;r.expected_known=true;release_model(a.model);r.pending=false;}
    if(invalid){retire_unproven(r);return;}
    if(r.handle&&!proven(r)){if(!r.retired)retire_unproven(r);return;}
    move_current(r,a);
   }
  }
  template<class Inspect>
  void inspect_combat(const MissionActorSnapshot& snapshot,Inspect inspect){
   if(!authority_||snapshot.id!=authority_||snapshot.epoch!=epoch_||snapshot.candidate_revision!=candidate_revision_||
      snapshot.revision!=snapshot_revision_||snapshot.seen!=snapshot_seen_)return;
   for(const auto& a:snapshot.actors)if(a.flags&ActorCombat){
    auto it=replicas_.find(a.serial);if(it==replicas_.end())continue;auto& r=it->second;
    if(r.handle&&r.combat&&!r.retired&&r.kind==ActorPed&&r.model==a.model){
     if constexpr(requires{inspect(r.handle,a,r.baseline,r.expected,r.expected_known);}){
      // A late local native witness failure retires this exact allocation;
      // never resume its combat effects when the numeric handle returns.
      if(!inspect(r.handle,a,r.baseline,r.expected,r.expected_known)){r.retired=true;r.baseline=0;}
     }else inspect(r.handle,a,r.baseline);
    }
   }
  }
 };


 // Actual visible coordinate objective blips, separate from actor/combat and route state.
 // Local guest-world visual eligibility only. The interior handle is a
 // local continuity stamp, never compared with the host's interior or used
 // as evidence of shared mission state. A skipped/unsafe frame requalifies
 // before consuming any newly accepted candidate-bound visual snapshot.
 struct GuestMissionVisualStamp {
  uint64_t own=0,host=0;uint32_t epoch=0,candidate_revision=0,ped=0,interior=0xffffffffu;
  bool operator==(const GuestMissionVisualStamp&)const=default;
  bool valid()const{return own&&host&&own!=host&&epoch&&candidate_revision&&ped&&ped!=0xffffffffu&&interior!=0xffffffffu;}
 };
 class GuestMissionVisualGate {
  GuestMissionVisualStamp stamp_{};
  Clock::time_point frame_{},qualified_{},highwater_{};
 public:
  void suspend(){stamp_={};frame_=qualified_={};}
  void frame(bool allowed,GuestMissionVisualStamp next,Clock::time_point now){
   if(now==Clock::time_point{}||(highwater_!=Clock::time_point{}&&now<=highwater_)){suspend();return;}
   highwater_=now;
   if(!allowed||!next.valid()){suspend();return;}
   if(frame_==Clock::time_point{}||now-frame_>std::chrono::milliseconds(250)||stamp_!=next){
    stamp_=next;frame_=now;qualified_={};return;
   }
   frame_=now;if(qualified_==Clock::time_point{})qualified_=now;
  }
  bool allows(uint64_t host,uint32_t epoch,uint32_t revision,Clock::time_point seen,Clock::time_point now)const{
   return qualified_!=Clock::time_point{}&&stamp_.valid()&&host==stamp_.host&&epoch==stamp_.epoch&&revision==stamp_.candidate_revision&&
    now>=frame_&&now-frame_<=std::chrono::milliseconds(250)&&seen!=Clock::time_point{}&&seen>=qualified_&&now>=seen;
  }
 };
 inline GuestMissionVisualGate& guest_mission_visual_gate(){static GuestMissionVisualGate gate;return gate;}
 struct GuestMissionVisualFrameGuard {
  bool refreshed=false;
  ~GuestMissionVisualFrameGuard(){if(!refreshed)guest_mission_visual_gate().suspend();}
 };
 inline bool mission_coordinates_enabled(){return mission_actors_enabled()||route_hints_enabled();}
 inline constexpr size_t mission_coordinate_header=32,mission_coordinate_record=16,mission_coordinate_cap=6;
 struct MissionCoordinate {uint32_t serial=0;Pose pose{};};
 inline bool valid_mission_coordinate(const MissionCoordinate& p){return p.serial&&valid(p.pose)&&p.pose.h==0&&!p.pose.car&&!p.pose.owner&&!p.pose.seat;}
 struct MissionCoordinateSnapshot {uint64_t id=0;uint32_t epoch=0,revision=0,candidate_revision=0;uint8_t candidate=0;std::vector<MissionCoordinate> points;Clock::time_point seen{};uint16_t source_age_ms=0;uint32_t request=0;uint64_t requester=0;bool age_stamped=false;};
 inline MissionCoordinateSnapshot route_marker_snapshot(const HostMissionRoute& route){
  MissionCoordinateSnapshot out{};
  if(!route.verified||!route.present||!route.id||!route.epoch||!route.revision||!route.candidate||!route.candidate_revision||!valid(route.pose))return out;
  out.id=route.id;out.epoch=route.epoch;out.revision=route.revision;out.candidate_revision=route.candidate_revision;out.candidate=route.candidate;out.seen=route.seen;
  out.points.push_back({1,{route.pose.x,route.pose.y,route.pose.z,0}});return out;
 }
 inline bool near_coordinate(Pose a,Pose b){const auto x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return valid(a)&&valid(b)&&x*x+y*y+z*z<=.25f*.25f;}
 inline std::vector<uint8_t> mission_coordinate_packet(uint64_t id,uint32_t epoch,uint32_t seq,uint8_t candidate,uint32_t revision,const std::vector<MissionCoordinate>& points,bool age_reply=false){
  if(!id||!epoch||!seq||points.size()>mission_coordinate_cap||(!points.empty()&&(!candidate||candidate>mission_script_names.size()||!revision)))return {};
  std::vector<uint8_t> b(mission_coordinate_header+points.size()*mission_coordinate_record);std::memcpy(b.data(),age_reply?"LLSBUP01":"LLSBUP00",8);put64(b.data()+8,id);
  actor_put32(b.data()+16,epoch);actor_put32(b.data()+20,seq);b[24]=uint8_t(points.size());
  if(!points.empty()){b[25]=candidate;actor_put32(b.data()+28,revision);}
  for(size_t i=0;i<points.size();++i){const auto& p=points[i];if(!valid_mission_coordinate(p))return {};
   if(std::any_of(points.begin(),points.begin()+i,[&](const auto& x){return x.serial==p.serial;}))return {};
   auto* d=b.data()+mission_coordinate_header+i*mission_coordinate_record;actor_put32(d,p.serial);actor_put32(d+4,fbits(p.pose.x));actor_put32(d+8,fbits(p.pose.y));actor_put32(d+12,fbits(p.pose.z));
  }return b;
 }
 inline bool parse_mission_coordinates(const uint8_t* b,size_t n,MissionCoordinateSnapshot& out){
  if(n<mission_coordinate_header)return false;
  const bool aged=!std::memcmp(b,"LLSBDN01",8);const size_t header=mission_coordinate_header+(aged?12:0);
  if((!aged&&std::memcmp(b,"LLSBDN00",8))||b[24]>mission_coordinate_cap||b[25]>mission_script_names.size()||(!aged&&(b[26]||b[27]))||n!=header+b[24]*mission_coordinate_record)return false;
  MissionCoordinateSnapshot v{};v.id=get64(b+8);v.epoch=actor_get32(b+16);v.revision=actor_get32(b+20);v.candidate_revision=actor_get32(b+28);v.candidate=b[25];
  if(!v.id||!v.epoch||(b[24]?(!v.revision||!v.candidate||!v.candidate_revision):(v.candidate||v.candidate_revision)))return false;
  if(aged){v.age_stamped=true;v.source_age_ms=get16(b+26);v.request=actor_get32(b+32);v.requester=get64(b+36);if(!v.request||!v.requester||v.source_age_ms>=1500||(!b[24]&&v.source_age_ms))return false;}
  for(size_t i=0;i<b[24];++i){const auto* d=b+header+i*mission_coordinate_record;MissionCoordinate p{actor_get32(d),{unbits(actor_get32(d+4)),unbits(actor_get32(d+8)),unbits(actor_get32(d+12)),0}};
   if(!valid_mission_coordinate(p)||std::any_of(v.points.begin(),v.points.end(),[&](const auto& x){return x.serial==p.serial;}))return false;
   v.points.push_back(p);
  }out=std::move(v);return true;
 }
 inline bool coordinate_candidate_matches(const MissionCoordinateSnapshot& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){
  return v.points.empty()||(h.id==v.id&&h.epoch==v.epoch&&m.id==h.id&&m.epoch==h.epoch&&m.candidate==v.candidate&&m.seq==v.candidate_revision&&m.seen!=Clock::time_point{}&&now>=m.seen&&now-m.seen<std::chrono::seconds(3));
 }
 inline void restrict_coordinates(MissionCoordinateSnapshot& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){if(!coordinate_candidate_matches(v,h,m,now)){v.points.clear();v.candidate=0;v.candidate_revision=0;}}
 inline bool accept_mission_coordinates(MissionCoordinateSnapshot& cur,MissionCoordinateSnapshot next,const HostStoryState& h,Clock::time_point now,std::optional<std::chrono::milliseconds> age={}){
  if(next.age_stamped&&!age)return false;
  if(!h.id||!h.active||h.id!=next.id||h.epoch!=next.epoch)return false;
  if(cur.id==next.id&&cur.epoch==next.epoch&&cur.seen!=Clock::time_point{}&&int32_t(next.revision-cur.revision)<=0)return false;
  next.seen=now-age.value_or(std::chrono::milliseconds{});cur=std::move(next);return true;
 }
 struct MissionCoordinateAgeRequest {
  uint64_t requester=0,host=0;uint32_t epoch=0,sequence=0;Clock::time_point sent{};
  void begin(uint64_t own,const HostStoryState& h,uint32_t seq,Clock::time_point now){requester=own;host=h.id;epoch=h.epoch;sequence=seq;sent=now;}
  bool accept(MissionCoordinateSnapshot& current,MissionCoordinateSnapshot next,const HostStoryState& h,Clock::time_point now){
   if(!next.age_stamped||!sequence||next.request!=sequence||next.requester!=requester||next.id!=host||next.epoch!=epoch||h.id!=host||h.epoch!=epoch||!h.active||sent==Clock::time_point{}||now<sent||now-sent>=std::chrono::milliseconds(1500))return false;
   const auto bound=std::chrono::milliseconds(next.source_age_ms)+std::chrono::ceil<std::chrono::milliseconds>(now-sent);sequence=0;sent={};
   if(bound>=std::chrono::milliseconds(1500)){next.points.clear();next.candidate=0;next.candidate_revision=0;return accept_mission_coordinates(current,std::move(next),h,now,std::chrono::milliseconds{});}
   return accept_mission_coordinates(current,std::move(next),h,now,bound);
  }
 };
 enum class CoordinateVisibility {Gone,Hidden,Visible};
 class MissionCoordinateObservation {
  struct Ref {uint32_t handle=0,serial=0;Pose expected{};};
  uint64_t host_=0;uint32_t epoch_=0,revision_=0,serial_=0;uint8_t candidate_=0;bool hooks_=false;
  Clock::time_point frame_{};std::vector<Ref> refs_;bool hold_=false;uint32_t attempt_=0;uint8_t held_candidate_=0;
  void park(){host_=0;epoch_=revision_=0;candidate_=0;frame_={};}
  void clear(){park();refs_.clear();attempt_=0;held_candidate_=0;}
  void lose(){if(attempt_)park();else clear();}
 public:
  void hold(bool on){hold_=on;if(!on)attempt_=0;}
  void available(bool b){hooks_=b;if(!b)clear();}
  void frame(bool allowed,const HostStoryState& h,uint8_t candidate,uint32_t revision,Clock::time_point now,uint32_t attempt=0){
   if(hold_&&attempt!=attempt_){clear();attempt_=attempt;}
   if(!hooks_||!allowed||!h.id||!h.epoch||!h.active||!candidate){lose();return;}
   if(host_!=h.id||epoch_!=h.epoch||candidate_!=candidate||(revision_&&revision_!=revision)||frame_==Clock::time_point{}||now<frame_||now-frame_>std::chrono::milliseconds(500))lose();
   if(attempt_&&held_candidate_!=candidate)refs_.clear();
   host_=h.id;epoch_=h.epoch;candidate_=candidate;revision_=revision;frame_=now;
  }
  void forget(uint32_t h){if(h)refs_.erase(std::remove_if(refs_.begin(),refs_.end(),[&](const auto& x){return x.handle==h;}),refs_.end());}
  void observe(std::string_view script,uint32_t handle,Pose expected,Clock::time_point now,MissionLaunchWitness launch=mission_observation().launch_witness(),uint32_t caller_thread=0){
   if(!handle)return;
   // A reused native handle must never retain old mission identity, even if the new script is unrelated.
   forget(handle);
   if(hooks_&&hold_&&launch.serial&&launch.thread&&launch.candidate){
    if(launch.serial!=attempt_){clear();attempt_=launch.serial;}
    if(mission_script_id(script)!=launch.candidate||caller_thread!=launch.thread||!valid(expected)||expected.h!=0||expected.car||expected.owner||expected.seat||refs_.size()>=mission_coordinate_cap)return;
    held_candidate_=launch.candidate;if(++serial_==0)++serial_;refs_.push_back({handle,serial_,expected});return;
   }
   if(!hooks_||!host_||!candidate_||mission_script_id(script)!=candidate_||frame_==Clock::time_point{}||now<frame_||now-frame_>std::chrono::milliseconds(500)||!valid(expected)||expected.h!=0||expected.car||expected.owner||expected.seat||refs_.size()>=mission_coordinate_cap)return;
   if(++serial_==0)++serial_;
   refs_.push_back({handle,serial_,expected});
  }
  template<class Read> std::vector<MissionCoordinate> snapshot(Read read){
   std::vector<MissionCoordinate> out;if(!hooks_||!host_||!candidate_||!revision_)return out;
   for(auto it=refs_.begin();it!=refs_.end();){MissionCoordinate p{it->serial,{}};const auto state=read(it->handle,p.pose);
    if(state==CoordinateVisibility::Gone){it=refs_.erase(it);continue;}
    if(state==CoordinateVisibility::Visible){
     // Exact returned native handle and finite script-requested coordinates
     // must still match. Do not follow an unrelated or moved/reused blip.
     if(!valid_mission_coordinate(p)||!near_coordinate(p.pose,it->expected)){it=refs_.erase(it);continue;}
     out.push_back(p);
    }
    ++it;
   }return out;
  }
 };
 inline MissionCoordinateObservation& mission_coordinate_observation(){static MissionCoordinateObservation state;return state;}
 // Local-only markers: never adopt ordinary blips, and abandon a native handle
 // if a fresh read no longer matches our last known position/display.
 struct MissionMarkerHandle {uint32_t handle=0,type=0;};
 inline MissionMarkerHandle mission_marker_handle(uint32_t legacy){return {legacy,0};}
 inline MissionMarkerHandle mission_marker_handle(MissionMarkerHandle current){return current;}
 class MissionCoordinateMarkers {
  struct Entry {uint32_t handle=0,type=0;Pose last{};Clock::time_point updated{};bool retired=false;};
  template<class Owned> static bool matches(const Entry& e,Owned owned){
   if(!e.handle)return false;
   if constexpr(requires{owned(e.handle,e.last,e.type);})return e.type&&owned(e.handle,e.last,e.type);
   else return owned(e.handle,e.last);
  }
  uint64_t host_=0;uint32_t epoch_=0,candidate_revision_=0;std::unordered_map<uint32_t,Entry> entries_;
 public:
  bool tracks(uint32_t h)const{return h&&std::any_of(entries_.begin(),entries_.end(),[&](const auto& x){return x.second.handle==h;});}
  template<class Owned> bool owns_serial(uint32_t serial,Owned owned)const{
   const auto it=entries_.find(serial);return it!=entries_.end()&&!it->second.retired&&matches(it->second,owned);
  }
  template<class Create,class Owned,class Update,class Remove>
  void tick(bool allowed,const MissionCoordinateSnapshot& v,const HostMissionRoute& route,Clock::time_point now,Create create,Owned owned,Update update,Remove remove){
   const bool fresh=allowed&&v.id&&v.epoch&&v.candidate_revision&&v.seen!=Clock::time_point{}&&now>=v.seen&&now-v.seen<std::chrono::milliseconds(1500);
   const bool same=fresh&&host_==v.id&&epoch_==v.epoch&&candidate_revision_==v.candidate_revision;
   if(!same){for(const auto& item:entries_)if(matches(item.second,owned))remove(item.second.handle);entries_.clear();host_=fresh?v.id:0;epoch_=fresh?v.epoch:0;candidate_revision_=fresh?v.candidate_revision:0;}
   auto needed=[&](const MissionCoordinate& p){return fresh&&valid_mission_coordinate(p)&&!(route.verified&&route.present&&route.id==v.id&&route.epoch==v.epoch&&route.candidate_revision==v.candidate_revision&&near_coordinate(route.pose,p.pose));};
   for(auto it=entries_.begin();it!=entries_.end();){
    const bool own=matches(it->second,owned);const bool retained=std::any_of(v.points.begin(),v.points.end(),[&](const auto& p){return p.serial==it->first&&needed(p);});
    if(!retained){
     // A route may temporarily mask a coordinate. Keep an uncertain/failed
     // serial retired until the underlying source observation disappears.
     if(it->second.retired&&fresh&&std::any_of(v.points.begin(),v.points.end(),[&](const auto& p){return p.serial==it->first;})){++it;continue;}
     if(own)remove(it->second.handle);it=entries_.erase(it);continue;
    }
    if(!own){it->second.handle=0;it->second.retired=true;}
    ++it;
   }
   if(!fresh)return;
   for(const auto& p:v.points)if(needed(p)){
    auto it=entries_.find(p.serial);
    if(it==entries_.end()){
     if(entries_.size()>=mission_coordinate_cap)continue;
     const auto h=mission_marker_handle(create(p.pose));const Entry entry{h.handle,h.type,p.pose,now,false};
     if(matches(entry,owned)&&std::none_of(entries_.begin(),entries_.end(),[&](const auto& item){return item.second.handle==h.handle;}))entries_.emplace(p.serial,entry);
     else entries_.emplace(p.serial,Entry{0,0,p.pose,now,true}); // no repeated native create on failed/ambiguous ownership
    }else if(!it->second.retired&&!near_coordinate(it->second.last,p.pose)&&now-it->second.updated>=std::chrono::milliseconds(250)){update(it->second.handle,p.pose);it->second.last=p.pose;it->second.updated=now;}
   }
  }
 };

 inline MissionCoordinateSnapshot actor_marker_snapshot(const MissionActorSnapshot& v){
  MissionCoordinateSnapshot result{};result.id=v.id;result.epoch=v.epoch;result.revision=v.revision;result.candidate_revision=v.candidate_revision;result.seen=v.seen;
  if(!v.candidate_revision)return result;
  for(const auto& a:v.actors)if(valid_mission_actor(a)&&(a.flags&ActorAlive))result.points.push_back({a.serial,{a.pose.x,a.pose.y,a.pose.z,0}});
  return result;
 }

 // Guest hit observations use one outstanding event, retried until receipt.
 // The host processes each sender/attempt sequence at most once.
 inline constexpr size_t mission_hit_size=40;
 inline constexpr uint8_t mission_hit_max=40;
 struct MissionHit {uint64_t sender=0,host=0;uint32_t epoch=0,seq=0,serial=0;uint8_t damage=0,candidate=0;Clock::time_point seen{};uint32_t candidate_revision=0,poll_nonce=0;};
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
 inline constexpr size_t verified_mission_hit_size=48;
 inline std::array<uint8_t,verified_mission_hit_size> verified_mission_hit_packet(std::string_view magic,const MissionHit& h){
  std::array<uint8_t,verified_mission_hit_size> b{};auto legacy=mission_hit_packet(magic,h);std::copy(legacy.begin(),legacy.end(),b.begin());actor_put32(b.data()+40,h.candidate_revision);actor_put32(b.data()+44,h.poll_nonce);return b;
 }
 inline bool parse_verified_mission_hit(const uint8_t* b,size_t n,std::string_view magic,MissionHit& h){
  if(n!=verified_mission_hit_size||!parse_mission_hit(b,mission_hit_size,magic,h))return false;
  h.candidate_revision=actor_get32(b+40);h.poll_nonce=actor_get32(b+44);const bool delivery=magic=="LLS9EVT1"||magic=="LLS9ACK1";return h.candidate_revision!=0&&bool(h.poll_nonce)==delivery;
 }
 inline bool verified_hit_poll_matches(const MissionHit& hit,uint32_t nonce,Clock::time_point sent,Clock::time_point now){
  return nonce&&hit.poll_nonce==nonce&&sent!=Clock::time_point{}&&now>=sent&&now-sent<=std::chrono::milliseconds(250);
 }
 inline MissionActor verified_actor_hit_target(const MissionHit& hit,const MissionActorSnapshot& v,Clock::time_point now){
  if(!hit.candidate_revision||v.id!=hit.host||v.epoch!=hit.epoch||v.candidate_revision!=hit.candidate_revision||v.seen==Clock::time_point{}||now<v.seen||now-v.seen>std::chrono::milliseconds(750))return {};
  for(const auto& a:v.actors)if(a.serial==hit.serial&&a.candidate==hit.candidate&&a.kind==ActorPed&&a.health&&(a.flags&(ActorAlive|ActorVisual|ActorCombat))==(ActorAlive|ActorVisual|ActorCombat))return a;
  return {};
 }
 inline bool verified_actor_hit_matches(const MissionHit& hit,const MissionActorSnapshot& v,Clock::time_point now){return verified_actor_hit_target(hit,v,now).serial!=0;}
 enum class MissionHitEffect {NoAttempt,ObservedDecrease,NoObservedDecrease,ReadbackUnavailable};
 struct MissionHitReadback {MissionHitEffect effect=MissionHitEffect::NoAttempt;uint32_t before=0,after=0;};
 inline const char* mission_hit_effect_label(MissionHitEffect v){switch(v){case MissionHitEffect::ObservedDecrease:return "health_decreased_during_call";case MissionHitEffect::NoObservedDecrease:return "no_immediate_health_decrease";case MissionHitEffect::ReadbackUnavailable:return "post_readback_unavailable";default:return "not_attempted";}}
 template<class Read,class Apply> MissionHitReadback apply_observed_mission_hit(uint8_t damage,Read read,Apply apply){
  if(!damage||damage>mission_hit_max)return {};
  const uint32_t before=read();if(!before||before>65535)return {};
  apply(damage);const uint32_t after=read();if(after>65535)return {MissionHitEffect::ReadbackUnavailable,before,0};
  return {after<before?MissionHitEffect::ObservedDecrease:MissionHitEffect::NoObservedDecrease,before,after};
 }
 // Native target proof is checked again after the pre-health read and before
 // the single damage call. An uncertain target cannot produce a success claim.
 template<class Witness,class Read,class Apply> MissionHitReadback apply_guarded_mission_hit(uint8_t damage,Witness witness,Read read,Apply apply){
  if(!damage||damage>mission_hit_max||!witness(true))return {};
  const uint32_t before=read();if(!before||before>65535||!witness(true))return {};
  apply(damage);
  if(!witness(false))return {MissionHitEffect::ReadbackUnavailable,before,0};
  const uint32_t after=read();if(after>65535||!witness(false))return {MissionHitEffect::ReadbackUnavailable,before,0};
  return {after<before?MissionHitEffect::ObservedDecrease:MissionHitEffect::NoObservedDecrease,before,after};
 }
 inline bool same_mission_hit(const MissionHit& a,const MissionHit& b){return a.sender==b.sender&&a.host==b.host&&a.epoch==b.epoch&&a.seq==b.seq&&a.serial==b.serial&&a.damage==b.damage&&a.candidate==b.candidate&&a.candidate_revision==b.candidate_revision&&a.poll_nonce==b.poll_nonce;}
 inline uint8_t observed_mission_hit(uint16_t baseline,uint16_t health,bool caused_by_player){
  return caused_by_player&&baseline&&health<baseline?uint8_t(std::min<unsigned>(baseline-health,mission_hit_max)):0;
 }
 // One unsent, independently observed verified hit may wait behind the
 // immutable in-flight sequence. The receipt only confirms transport, never
 // host damage. Never merge damage, reuse a sequence or extend its original age.
 inline bool same_verified_hit_scope(const MissionHit& a,const MissionHit& b){
  return a.candidate_revision&&a.sender==b.sender&&a.host==b.host&&a.epoch==b.epoch&&a.serial==b.serial&&a.candidate==b.candidate&&a.candidate_revision==b.candidate_revision;
 }
 struct VerifiedHitBacklog {
  MissionHit waiting{};uint32_t model=0;Clock::time_point last_dispatch{};
  bool can_dispatch(Clock::time_point now)const{return last_dispatch==Clock::time_point{}||(now>=last_dispatch&&now-last_dispatch>=std::chrono::milliseconds(250));}
  bool fresh(Clock::time_point now)const{return waiting.serial&&waiting.seen!=Clock::time_point{}&&now>=waiting.seen&&now-waiting.seen<=std::chrono::milliseconds(500);}
  void clear(){waiting={};model=0;}
  bool offer(MissionHit event,uint32_t observed_model,const MissionHit& flight,uint32_t flight_model,Clock::time_point now){
   if(waiting.serial||!observed_model||!event.candidate_revision||!event.serial||!event.damage||event.damage>mission_hit_max||event.seen!=now||now==Clock::time_point{}||
      (flight.seq&&(!same_verified_hit_scope(event,flight)||flight_model!=observed_model)))return false;
   event.seq=0;event.poll_nonce=0;waiting=event;model=observed_model;return true;
  }
  MissionHit take(Clock::time_point now){if(!fresh(now)||!can_dispatch(now))return {};auto event=waiting;clear();return event;}
 };
 inline bool hit_near_actor(Pose peer,Pose actor){if(!valid(peer)||!valid(actor)||peer.car)return false;const float dx=peer.x-actor.x,dy=peer.y-actor.y,dz=peer.z-actor.z;return dx*dx+dy*dy+dz*dz<=40.f*40.f;}

// The guest's hits on the host's people. The replica is only a target: the
// guest measures what its own shot took, the host hurts the real person once
// and the result comes back as the host's world.
inline bool world_damage_enabled(){const char* v=std::getenv("LLMP_SYNC_WORLD_DAMAGE");return v&&std::strcmp(v,"1")==0;}
inline constexpr size_t world_hit_up_size=40,world_hit_down_size=48;
inline constexpr uint16_t world_hit_max=200,world_target_health=1000;
struct WorldHit {uint64_t guest=0,host=0,entity=0;uint32_t epoch=0,seq=0,model=0;uint16_t damage=0;uint8_t result=0;bool operator==(const WorldHit&)const=default;};
inline bool valid_world_hit(const WorldHit& h){return h.guest&&h.host&&h.guest!=h.host&&h.entity&&h.epoch&&h.seq&&h.model&&h.damage&&h.damage<=world_hit_max&&h.result<=2;}
inline std::array<uint8_t,world_hit_up_size> world_hit_report(const WorldHit& h){
 std::array<uint8_t,world_hit_up_size> b{};std::memcpy(b.data(),"LLWHUP00",8);put64(b.data()+8,h.guest);put64(b.data()+16,h.entity);host_world_put32(b.data()+24,h.epoch);host_world_put32(b.data()+28,h.seq);host_world_put32(b.data()+32,h.model);b[36]=uint8_t(h.damage>>8);b[37]=uint8_t(h.damage);return b;
}
inline std::array<uint8_t,world_hit_down_size> world_hit_packet(const char* magic,const WorldHit& h){
 std::array<uint8_t,world_hit_down_size> b{};std::memcpy(b.data(),magic,8);put64(b.data()+8,h.guest);put64(b.data()+16,h.host);put64(b.data()+24,h.entity);host_world_put32(b.data()+32,h.epoch);host_world_put32(b.data()+36,h.seq);host_world_put32(b.data()+40,h.model);b[44]=uint8_t(h.damage>>8);b[45]=uint8_t(h.damage);b[46]=h.result;return b;
}
inline bool parse_world_hit(const uint8_t* b,size_t n,const char* magic,WorldHit& out){
 if(!b||n!=world_hit_down_size||std::memcmp(b,magic,8)||b[47])return false;
 const WorldHit h{get64(b+8),get64(b+16),get64(b+24),host_world_u32(b+32),host_world_u32(b+36),host_world_u32(b+40),get16(b+44),b[46]};if(!valid_world_hit(h))return false;out=h;return true;
}
// Guest side: which replicas can be hurt, what they lost, one report in flight.
class GuestWorldHits {
 struct Target {uint32_t handle=0,model=0;Clock::time_point placed{};};
 struct Loss {uint64_t entity=0;uint32_t model=0;unsigned damage=0;Clock::time_point at{};};
 std::map<uint64_t,Target> targets_;std::vector<Loss> losses_;WorldHit flight_{};Clock::time_point begun_{},sent_{};uint32_t seq_=0;
public:
 static constexpr std::chrono::milliseconds repeat{120},give_up{1500},fresh{300};
 struct Seen {uint32_t health=0;bool dead=false,mine=false;};
 unsigned applied=0,refused=0,lost=0;
 const WorldHit& flight()const{return flight_;}
 // Only a full health gauge witnessed on the same live replica can be a
 // baseline. Restoring health is a request, not proof the native succeeded.
 // Remove an old baseline before any uncertain read, including a failed reset.
 template<class Identify,class Read,class Forget,class Set> void placed(uint64_t id,uint32_t h,uint32_t model,Clock::time_point now,Identify identify,Read read,Forget forget,Set set){
  const auto old=targets_.find(id);const bool changed=old==targets_.end()||old->second.handle!=h||old->second.model!=model;
  targets_.erase(id);
  if(!id||!h||!model||!identify())return;
  const uint32_t health=read();if(!health||health>65535u||!identify())return;
  if(changed){forget();if(!identify())return;}
  if(health!=world_target_health){set(world_target_health);if(!identify())return;}
  const uint32_t actual=read();if(actual!=world_target_health||!identify())return;
  targets_[id]={h,model,now};
 }
 // Before any replica is moved. read(): nullopt when the handle is not proven
 // to be the same replica; then the target is simply dropped.
 template<class Read,class Forget> void inspect(bool allowed,Clock::time_point now,Read read,Forget forget){
  if(!allowed){targets_.clear();losses_.clear();return;}
  for(auto it=targets_.begin();it!=targets_.end();){
   const auto& t=it->second;std::optional<Seen> got;if(now>=t.placed&&now-t.placed<=fresh)got=read(t.handle,t.model);
   if(!got||got->health>65535u){it=targets_.erase(it);continue;}
   const unsigned lost_health=got->dead?world_hit_max:got->health<world_target_health?world_target_health-got->health:0;
   if(lost_health&&got->mine){
    auto l=std::find_if(losses_.begin(),losses_.end(),[&](const Loss& x){return x.entity==it->first&&x.model==t.model;});
    if(l!=losses_.end())l->damage=std::min<unsigned>(l->damage+lost_health,world_hit_max);
    else if(losses_.size()<16)losses_.push_back({it->first,t.model,std::min<unsigned>(lost_health,world_hit_max),now});
   }
   if(lost_health)forget(t.handle);
   if(got->dead)it=targets_.erase(it);else ++it;
  }
 }
 template<class Send> void pump(uint64_t own,const HostStoryState& host,const std::optional<WorldHit>& receipt,Clock::time_point now,Send send){
  if(!own||!host.id||host.id==own||host.active||!host.epoch||(flight_.seq&&(flight_.host!=host.id||flight_.epoch!=host.epoch||flight_.guest!=own))){flight_={};losses_.clear();if(!own||!host.id||host.id==own||host.active||!host.epoch)return;}
  if(flight_.seq){
   if(receipt&&receipt->result){auto asked=*receipt;asked.result=0;if(asked==flight_){++(receipt->result==1?applied:refused);flight_={};}}
   if(flight_.seq&&now-begun_>give_up){++lost;flight_={};} // never delivered late
  }
  losses_.erase(std::remove_if(losses_.begin(),losses_.end(),[&](const Loss& l){return now-l.at>give_up;}),losses_.end());
  if(!flight_.seq&&!losses_.empty()&&(begun_==Clock::time_point{}||now-begun_>=repeat)){
   if(!seq_)seq_=uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
   if(!++seq_)++seq_;
   const auto l=losses_.front();losses_.erase(losses_.begin());flight_={own,host.id,l.entity,host.epoch,seq_,l.model,uint16_t(l.damage),0};begun_=now;sent_={};
  }
  if(flight_.seq&&(sent_==Clock::time_point{}||now-sent_>=repeat)){sent_=now;send(flight_);}
 }
};
// The guest that claims a hit stands on foot near that person right now.
template<class Peers> bool world_hit_in_reach(const Peers& peers,uint64_t guest,Pose target,Clock::time_point now){
 if(!guest||!valid(target))return false;
 for(const auto& r:peers)if(r.id==guest&&now>=r.seen&&now-r.seen<std::chrono::milliseconds(750)&&valid(r.goal)&&!r.goal.car){const float dx=r.goal.x-target.x,dy=r.goal.y-target.y,dz=r.goal.z-target.z;return dx*dx+dy*dy+dz*dz<=60.f*60.f;}
 return false;
}
// Host side: every report is tried at most once, repeats get the same answer.
class HostWorldHits {
 struct Done {WorldHit hit;uint8_t result=0;};std::vector<Done> done_;
public:
 template<class Apply,class Answer> void tick(bool allowed,uint64_t own,const HostStoryState& host,const std::vector<WorldHit>& reports,Apply apply,Answer answer){
  if(!allowed||!own||host.id!=own||host.active)return; // unanswered: the guest gives up by itself
  for(const auto& r:reports){
   if(!valid_world_hit(r)||r.result||r.host!=own||r.epoch!=host.epoch)continue;
   auto it=std::find_if(done_.begin(),done_.end(),[&](const Done& d){return d.hit.guest==r.guest;});
   if(it==done_.end()){if(done_.size()>=16)done_.erase(done_.begin());done_.push_back({});it=done_.end()-1;}
   if(it->hit!=r){
    if(it->hit.epoch==r.epoch&&it->hit.seq&&int32_t(r.seq-it->hit.seq)<=0)continue; // an older or altered one
    it->hit=r;it->result=2;it->result=apply(r)?1:2;
   }
   auto a=r;a.result=it->result;answer(a);
  }
 }
};

// Actual script-owned ephemeral DRAW_CHECKPOINT, not a progression command.
inline bool mission_checkpoints_enabled(){const char* v=std::getenv("LLMP_SYNC_MISSION_CHECKPOINTS");return v&&std::strcmp(v,"1")==0;}
inline constexpr size_t mission_checkpoint_header=32,mission_checkpoint_record=20,mission_checkpoint_cap=6;
struct MissionCheckpoint {Pose pose{};float radius=0;uint8_t r=0,g=0,b=0;};
inline bool valid_mission_checkpoint(const MissionCheckpoint& p){return valid(p.pose)&&p.pose.h==0&&!p.pose.car&&!p.pose.owner&&!p.pose.seat&&std::isfinite(p.radius)&&p.radius>=.1f&&p.radius<=100.f;}
inline bool same_checkpoint(const MissionCheckpoint& a,const MissionCheckpoint& b){return a.pose.x==b.pose.x&&a.pose.y==b.pose.y&&a.pose.z==b.pose.z&&a.radius==b.radius&&a.r==b.r&&a.g==b.g&&a.b==b.b;}
struct MissionCheckpointSnapshot {uint64_t id=0;uint32_t epoch=0,revision=0,candidate_revision=0;uint8_t candidate=0;std::vector<MissionCheckpoint> points;Clock::time_point seen{};uint16_t source_age_ms=0;uint32_t request=0;uint64_t requester=0;bool age_stamped=false;};
inline std::vector<uint8_t> mission_checkpoint_packet(uint64_t id,uint32_t epoch,uint32_t seq,uint8_t candidate,uint32_t revision,const std::vector<MissionCheckpoint>& points,bool age_reply=false){
 if(!id||!epoch||!seq||points.size()>mission_checkpoint_cap||(!points.empty()&&(!candidate||candidate>mission_script_names.size()||!revision)))return {};
 std::vector<uint8_t> b(mission_checkpoint_header+mission_checkpoint_record*points.size());std::memcpy(b.data(),age_reply?"LLSKUP01":"LLSKUP00",8);put64(b.data()+8,id);actor_put32(b.data()+16,epoch);actor_put32(b.data()+20,seq);b[24]=uint8_t(points.size());
 if(!points.empty()){b[25]=candidate;actor_put32(b.data()+28,revision);}
 for(size_t i=0;i<points.size();++i){const auto& p=points[i];if(!valid_mission_checkpoint(p)||std::any_of(points.begin(),points.begin()+i,[&](const auto& a){return same_checkpoint(a,p);}))return {};
  auto* d=b.data()+mission_checkpoint_header+i*mission_checkpoint_record;actor_put32(d,fbits(p.pose.x));actor_put32(d+4,fbits(p.pose.y));actor_put32(d+8,fbits(p.pose.z));actor_put32(d+12,fbits(p.radius));d[16]=p.r;d[17]=p.g;d[18]=p.b;
 }return b;
}
inline bool parse_mission_checkpoints(const uint8_t* b,size_t n,MissionCheckpointSnapshot& out){
 if(n<mission_checkpoint_header)return false;
 const bool aged=!std::memcmp(b,"LLSKDN01",8);const size_t header=mission_checkpoint_header+(aged?12:0);
 if((!aged&&std::memcmp(b,"LLSKDN00",8))||b[24]>mission_checkpoint_cap||b[25]>mission_script_names.size()||(!aged&&(b[26]||b[27]))||n!=header+b[24]*mission_checkpoint_record)return false;
 MissionCheckpointSnapshot v{};v.id=get64(b+8);v.epoch=actor_get32(b+16);v.revision=actor_get32(b+20);v.candidate_revision=actor_get32(b+28);v.candidate=b[25];
 if(!v.id||!v.epoch||(b[24]?(!v.revision||!v.candidate||!v.candidate_revision):(v.candidate||v.candidate_revision)))return false;
 if(aged){v.age_stamped=true;v.source_age_ms=get16(b+26);v.request=actor_get32(b+32);v.requester=get64(b+36);if(!v.request||!v.requester||v.source_age_ms>=400||(!b[24]&&v.source_age_ms))return false;}
 for(size_t i=0;i<b[24];++i){const auto* d=b+header+i*mission_checkpoint_record;MissionCheckpoint p{{unbits(actor_get32(d)),unbits(actor_get32(d+4)),unbits(actor_get32(d+8)),0},unbits(actor_get32(d+12)),d[16],d[17],d[18]};
  if(d[19]||!valid_mission_checkpoint(p)||std::any_of(v.points.begin(),v.points.end(),[&](const auto& a){return same_checkpoint(a,p);}))return false;
  v.points.push_back(p);
 }out=std::move(v);return true;
}
inline bool checkpoint_candidate_matches(const MissionCheckpointSnapshot& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){return v.points.empty()||(h.id==v.id&&h.epoch==v.epoch&&m.id==h.id&&m.epoch==h.epoch&&m.candidate==v.candidate&&m.seq==v.candidate_revision&&m.seen!=Clock::time_point{}&&now>=m.seen&&now-m.seen<std::chrono::seconds(3));}
inline void restrict_checkpoints(MissionCheckpointSnapshot& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){if(!checkpoint_candidate_matches(v,h,m,now)){v.points.clear();v.candidate=0;v.candidate_revision=0;}}
inline bool accept_mission_checkpoints(MissionCheckpointSnapshot& cur,MissionCheckpointSnapshot next,const HostStoryState& h,Clock::time_point now,std::optional<std::chrono::milliseconds> age={}){
 if(next.age_stamped&&!age)return false;
 if(!h.id||!h.active||h.id!=next.id||h.epoch!=next.epoch||!next.revision)return false;
 if(cur.id==next.id&&cur.epoch==next.epoch&&cur.seen!=Clock::time_point{}){
  const auto order=int32_t(next.revision-cur.revision);
  if(order<=0){
   // A conservative aged reply can withdraw the same source revision; it
   // can never refresh an equal revision or resurrect it after withdrawal.
   if(order==0&&next.age_stamped&&next.points.empty()&&!cur.points.empty()){cur.points.clear();cur.candidate=0;cur.candidate_revision=0;return true;}
   return false;
  }
 }
 next.seen=now-age.value_or(std::chrono::milliseconds{});cur=std::move(next);return true;
}
struct MissionCheckpointAgeRequest {
 uint64_t requester=0,host=0;uint32_t epoch=0,sequence=0;Clock::time_point sent{};
 void begin(uint64_t own,const HostStoryState& h,uint32_t seq,Clock::time_point now){requester=own;host=h.id;epoch=h.epoch;sequence=seq;sent=now;}
 bool accept(MissionCheckpointSnapshot& current,MissionCheckpointSnapshot next,const HostStoryState& h,Clock::time_point now){
  if(!next.age_stamped||!sequence||next.request!=sequence||next.requester!=requester||next.id!=host||next.epoch!=epoch||h.id!=host||h.epoch!=epoch||!h.active||sent==Clock::time_point{}||now<sent||now-sent>=std::chrono::milliseconds(400))return false;
  const auto bound=std::chrono::milliseconds(next.source_age_ms)+std::chrono::ceil<std::chrono::milliseconds>(now-sent);sequence=0;sent={};
  if(bound>=std::chrono::milliseconds(400)){next.points.clear();next.candidate=0;next.candidate_revision=0;return accept_mission_checkpoints(current,std::move(next),h,now,std::chrono::milliseconds{});}
  return accept_mission_checkpoints(current,std::move(next),h,now,bound);
 }
};
class MissionCheckpointObservation {
 struct Seen {MissionCheckpoint point;Clock::time_point time;};
 uint64_t host_=0;uint32_t epoch_=0,revision_=0;uint8_t candidate_=0;bool hooks_=false;
 Clock::time_point frame_{};std::vector<Seen> points_;
 void clear(){host_=0;epoch_=revision_=0;candidate_=0;frame_={};points_.clear();}
 void expire(Clock::time_point now){points_.erase(std::remove_if(points_.begin(),points_.end(),[&](const auto& x){return now<x.time||now-x.time>=std::chrono::milliseconds(200);}),points_.end());}
public:
 void available(bool b){hooks_=b;if(!b)clear();}
 void frame(bool allowed,const HostStoryState& h,uint8_t candidate,uint32_t revision,Clock::time_point now){
  if(!hooks_||!allowed||!h.id||!h.epoch||!h.active||!candidate||!revision){clear();return;}
  if(host_!=h.id||epoch_!=h.epoch||candidate_!=candidate||revision_!=revision||frame_==Clock::time_point{}||now<frame_||now-frame_>std::chrono::milliseconds(300))clear();
  host_=h.id;epoch_=h.epoch;candidate_=candidate;revision_=revision;frame_=now;expire(now);
 }
 void observe(std::string_view script,Pose pose,float radius,uint32_t r,uint32_t g,uint32_t b,Clock::time_point now){
  if(!hooks_||!host_||!candidate_||mission_script_id(script)!=candidate_||frame_==Clock::time_point{}||now<frame_||now-frame_>std::chrono::milliseconds(300)||r>255||g>255||b>255)return;
  MissionCheckpoint p{pose,radius,uint8_t(r),uint8_t(g),uint8_t(b)};if(!valid_mission_checkpoint(p))return;expire(now);
  for(auto& q:points_)if(same_checkpoint(q.point,p)){q.time=now;return;}
  if(points_.size()<mission_checkpoint_cap)points_.push_back({p,now});
 }
 std::vector<MissionCheckpoint> snapshot(Clock::time_point now){expire(now);std::vector<MissionCheckpoint> out;for(const auto& x:points_)out.push_back(x.point);return out;}
};
inline MissionCheckpointObservation& mission_checkpoint_observation(){static MissionCheckpointObservation state;return state;}
template<class Draw> inline void draw_mission_checkpoints(bool allowed,const MissionCheckpointSnapshot& sample,Pose local,Clock::time_point now,Draw draw){
 if(!allowed||!sample.id||!sample.epoch||!sample.candidate_revision||!valid(local)||now<sample.seen||now-sample.seen>=std::chrono::milliseconds(400))return;
 for(const auto& point:sample.points){const auto dx=point.pose.x-local.x,dy=point.pose.y-local.y,dz=point.pose.z-local.z;if(valid_mission_checkpoint(point)&&dx*dx+dy*dy+dz*dz<=40000.f)draw(point);}
}

inline bool scene_camera_enabled(){const char* v=std::getenv("LLMP_SYNC_SCENE_CAMERA");return v&&std::strcmp(v,"1")==0;}
struct SceneCamera {uint64_t id=0;uint32_t epoch=0,seq=0;uint8_t candidate=0;std::array<float,7> pose{};Clock::time_point seen{};uint32_t candidate_revision=0;bool verified=false;uint16_t source_age_ms=0;uint32_t request=0;uint64_t requester=0;bool age_stamped=false;};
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
inline constexpr size_t verified_scene_camera_size=60;
inline std::array<uint8_t,verified_scene_camera_size> verified_scene_camera_packet(std::string_view magic,SceneCamera c){
 if(!c.candidate_revision||!valid_scene_camera(c)){c.candidate=0;c.candidate_revision=0;c.pose={};}
 if(!c.candidate)c.candidate_revision=0;
 auto legacy=scene_camera_packet(magic,c);std::array<uint8_t,verified_scene_camera_size> b{};std::copy(legacy.begin(),legacy.end(),b.begin());actor_put32(b.data()+56,c.candidate_revision);return b;
}
inline bool parse_scene_camera(const uint8_t* b,size_t n,std::string_view magic,SceneCamera& c){
 const bool aged=magic=="LLSCDN03";const bool verified=aged||magic=="LLSCUP02"||magic=="LLSCDN02"||magic=="LLSCUP03";
 if(n!=(verified?verified_scene_camera_size:scene_camera_size)+(aged?12:0)||std::memcmp(b,magic.data(),8)||(!aged&&(b[25]||b[26]))||b[27])return false;
 c={get64(b+8),actor_get32(b+16),actor_get32(b+20),b[24],{},{}};
 for(size_t i=0;i<7;++i)c.pose[i]=unbits(actor_get32(b+28+4*i));
 c.verified=verified;if(verified)c.candidate_revision=actor_get32(b+56);
 if(aged){c.age_stamped=true;c.source_age_ms=get16(b+25);c.request=actor_get32(b+60);c.requester=get64(b+64);if(!c.request||!c.requester||c.source_age_ms>=750||(!c.candidate&&c.source_age_ms))return false;}
 return c.id&&c.epoch&&c.seq&&valid_scene_camera(c)&&(!verified||(bool(c.candidate)==bool(c.candidate_revision)));
}
inline bool accept_scene_camera(SceneCamera& current,SceneCamera next,const HostStoryState& h,Clock::time_point now,std::optional<std::chrono::milliseconds> age={}){
 if(next.age_stamped&&!age)return false;
 if(!h.id||!h.active||h.id!=next.id||h.epoch!=next.epoch||!valid_scene_camera(next))return false;
 if(current.id==next.id&&current.epoch==next.epoch){
  if(current.verified&&!next.verified)return false;
  const int32_t delta=int32_t(next.seq-current.seq);
  // Relay may withdraw the existing pose using its same host sequence;
  // only positive -> zero is accepted at equal seq, never reverse/replay.
  if(delta<0||(delta==0&&(!current.candidate||next.candidate)))return false;
  if(delta==0){next.seen=current.seen;current=next;return true;}
 }
 next.seen=now-age.value_or(std::chrono::milliseconds{});current=next;return true;
}
inline void withdraw_scene_camera(SceneCamera& v){v.candidate=0;v.candidate_revision=0;v.pose={};} // keep watermark and age
struct SceneCameraAgeRequest {
 uint64_t requester=0,host=0;uint32_t epoch=0,sequence=0;Clock::time_point sent{};bool mode=false;
 void begin(uint64_t own,const HostStoryState& h,uint32_t seq,Clock::time_point now){requester=own;host=h.id;epoch=h.epoch;sequence=seq;sent=now;mode=true;}
 bool accept(SceneCamera& current,SceneCamera next,const HostStoryState& h,Clock::time_point now){
  if(!mode||!next.age_stamped||!sequence||next.request!=sequence||next.requester!=requester||next.id!=host||next.epoch!=epoch||h.id!=host||h.epoch!=epoch||!h.active||sent==Clock::time_point{}||now<sent||now-sent>=std::chrono::milliseconds(750))return false;
  const auto bound=std::chrono::milliseconds(next.source_age_ms)+std::chrono::ceil<std::chrono::milliseconds>(now-sent);sequence=0;sent={};
  if(bound>=std::chrono::milliseconds(750)){withdraw_scene_camera(next);return accept_scene_camera(current,next,h,now,std::chrono::milliseconds{});}
  return accept_scene_camera(current,next,h,now,bound);
 }
};
inline bool verified_scene_camera_matches(const SceneCamera& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){
 return !v.verified||!v.candidate||(v.candidate_revision&&m.id==h.id&&m.epoch==h.epoch&&m.candidate==v.candidate&&m.seq==v.candidate_revision&&m.seen!=Clock::time_point{}&&now>=m.seen&&now-m.seen<std::chrono::seconds(3));
}
inline void restrict_scene_camera_candidate(SceneCamera& v,const HostStoryState& h,const HostMissionCandidate& m,Clock::time_point now){
 if(!verified_scene_camera_matches(v,h,m,now)){withdraw_scene_camera(v);return;}
 if(v.candidate&&m.id==h.id&&m.epoch==h.epoch&&m.seen!=Clock::time_point{}&&
   (v.candidate!=m.candidate||now<m.seen||now-m.seen>=std::chrono::seconds(3)))withdraw_scene_camera(v);
}
class SceneCameraObservation {
 bool hooks_=false,scripted_=false;uint32_t cam_=0;uint8_t candidate_=0,script_owner_=0;uint64_t scope_host_=0;uint32_t scope_epoch_=0,scope_revision_=0;
 static uint8_t candidate(std::string_view name){return mission_script_id(name);}
public:
 void available(bool b){hooks_=b;}
 bool available()const{return hooks_;}
 bool local_scene()const{return scripted_;}
 void scope(uint64_t host,uint32_t epoch,uint32_t revision){
  if(!host||!epoch||!revision){host=0;epoch=revision=0;}
  if(host!=scope_host_||epoch!=scope_epoch_||revision!=scope_revision_){scope_host_=host;scope_epoch_=epoch;scope_revision_=revision;cam_=0;candidate_=0;script_owner_=0;}
 }
 uint32_t verified_camera(uint8_t current,uint32_t revision)const{return revision&&scope_revision_==revision?camera(current):0;}
 void active(std::string_view script,uint32_t h,bool on){if(on){cam_=h;candidate_=candidate(script);}else if(cam_==h){cam_=0;candidate_=0;}}
 void scripted(std::string_view script,bool on){scripted_=on;script_owner_=on?candidate(script):0;if(!on){cam_=0;candidate_=0;}}
 void destroyed(uint32_t h){if(cam_==h){cam_=0;candidate_=0;}}
 uint32_t camera(uint8_t current)const{return hooks_&&scripted_&&candidate_&&candidate_==script_owner_&&candidate_==current?cam_:0;}
};
inline SceneCameraObservation& scene_camera_observation(){static SceneCameraObservation state;return state;}
// Observed camera transform must match the last locally applied values.
inline bool scene_camera_pose_matches(const SceneCamera& expected,const SceneCamera& observed){
 if(!expected.candidate||!valid_scene_camera(expected)||!valid_scene_camera(observed))return false;
 const float dx=expected.pose[0]-observed.pose[0],dy=expected.pose[1]-observed.pose[1],dz=expected.pose[2]-observed.pose[2];
 if(dx*dx+dy*dy+dz*dz>.25f*.25f||std::abs(expected.pose[6]-observed.pose[6])>.5f)return false;
 for(size_t i=3;i<6;++i)if(std::abs(std::remainder(expected.pose[i]-observed.pose[i],360.f))>2.f)return false;
 return true;
}
class SceneCameraSpectator {
 uint32_t own_camera_=0;uint64_t host_=0;uint32_t epoch_=0,revision_=0;Clock::time_point began_{};bool spent_=false,suspended_=false;SceneCamera applied_{};
public:
 void suspend(){suspended_=true;}
 template<class Exists,class Create,class Apply,class Release>
 void tick(bool allowed,bool local_scene,const SceneCamera& sample,Pose local,Clock::time_point now,Exists exists,Create create,Apply apply,Release release,bool native_scene_safe=true){
  // Unknown local fade/load/interior state: defer mutation until a later
  // safe frame. Known local scripted scenes may release only a proven
  // own object and must never disable script rendering globally.
  if(!native_scene_safe){suspend();return;}
  if(suspended_){allowed=false;suspended_=false;}
  auto owned=[&](){if constexpr(requires{exists(own_camera_,applied_);})return own_camera_&&exists(own_camera_,applied_);else return own_camera_&&exists(own_camera_);};
  const auto dx=sample.pose[0]-local.x,dy=sample.pose[1]-local.y,dz=sample.pose[2]-local.z;
  const bool fresh=sample.id&&sample.candidate&&valid_scene_camera(sample)&&now>=sample.seen&&now-sample.seen<std::chrono::milliseconds(750);
  const bool nearby=valid(local)&&std::isfinite(dx*dx+dy*dy+dz*dz)&&dx*dx+dy*dy+dz*dz<=6400.f;
  if(sample.id!=host_||sample.epoch!=epoch_||sample.candidate_revision!=revision_){host_=sample.id;epoch_=sample.epoch;revision_=sample.candidate_revision;began_={};spent_=false;allowed=false;}
  if(!fresh){began_={};spent_=false;}
  if(began_!=Clock::time_point{}&&now-began_>=std::chrono::seconds(60))spent_=true;
  if(!allowed||local_scene||!fresh||!nearby||spent_){
   if(own_camera_){if(owned())release(own_camera_,!local_scene);else spent_=true;own_camera_=0;applied_={};}return;
  }
  if(own_camera_&&!owned()){own_camera_=0;applied_={};spent_=true;return;}
  if(!own_camera_){own_camera_=create(sample);if(!own_camera_){spent_=true;return;}applied_=sample;began_=now;}
  if(!owned()){own_camera_=0;applied_={};spent_=true;return;}
  apply(own_camera_,sample);applied_=sample;
 }
};
inline SceneCameraSpectator& scene_camera_spectator(){static SceneCameraSpectator state;return state;}

// LLK1: one-shot removal from current LAN session; no bans or account identity.
constexpr size_t kick_wire_size=40;
struct KickPacket {uint8_t kind=0;uint64_t host=0,target=0;uint32_t sequence=0,epoch=0;};
inline bool valid_kick(const KickPacket& k){return k.kind>=1&&k.kind<=3&&k.host&&k.target&&k.host!=k.target&&k.sequence&&k.epoch;}
inline std::array<uint8_t,kick_wire_size> kick_packet(const KickPacket& k){std::array<uint8_t,kick_wire_size>b{};if(!valid_kick(k))return b;std::memcpy(b.data(),k.kind==1?"LLK1UP00":"LLK1DN00",8);b[8]=1;b[9]=k.kind;put64(b.data()+12,k.host);module_put32(b.data()+20,k.sequence);module_put32(b.data()+24,k.epoch);put64(b.data()+28,k.target);return b;}
inline bool parse_kick_notice(const uint8_t* b,size_t n,KickPacket& out){if(!b||n!=kick_wire_size||std::memcmp(b,"LLK1DN00",8)||b[8]!=1||b[9]<2||b[9]>3||b[10]||b[11]||b[36]||b[37]||b[38]||b[39])return false;KickPacket k{b[9],get64(b+12),get64(b+28),module_get32(b+20),module_get32(b+24)};if(!valid_kick(k))return false;out=k;return true;}

// Observation only: the actual game's own autosave natives, never invoked by LLMP.
// No file path or progression assertion is produced by these events.
inline bool save_event_audit_enabled(){const char* v=std::getenv("LLMP_SAVE_AUDIT");return v&&std::strcmp(v,"1")==0;}
enum class SaveAuditRole { Unknown, Host, Guest };
enum class SaveAuditStage { None, Requested, Busy, EngineSuccess, EngineFailure, Incomplete };
struct SaveAuditEvent {SaveAuditRole role=SaveAuditRole::Unknown;SaveAuditStage stage=SaveAuditStage::None;};
inline const char* save_audit_role(SaveAuditRole role){return role==SaveAuditRole::Host?"host":role==SaveAuditRole::Guest?"guest":"unknown";}
inline const char* save_audit_stage(SaveAuditStage stage){
 switch(stage){case SaveAuditStage::Requested:return "native-requested";case SaveAuditStage::Busy:return "native-busy";case SaveAuditStage::EngineSuccess:return "engine-reported-success";case SaveAuditStage::EngineFailure:return "engine-reported-failure";case SaveAuditStage::Incomplete:return "unverified-incomplete";default:return "none";}
}
class SaveEventObservation {
 enum class Phase {Idle,Requested,Busy,AwaitResult,Ambiguous};
 uint64_t host_=0,own_=0;uint32_t epoch_=0;SaveAuditRole role_=SaveAuditRole::Unknown;Phase phase_=Phase::Idle;uint8_t script_=0;
 Clock::time_point started_{},frame_{};bool available_=false;
 SaveAuditEvent emit(SaveAuditStage s)const{return {role_,s};}
 void reset(){phase_=Phase::Idle;started_={};script_=0;}
 bool expired(Clock::time_point now)const{return started_!=Clock::time_point{}&&(now<started_||now-started_>=std::chrono::seconds(30));}
 bool fresh(Clock::time_point now)const{return available_&&role_!=SaveAuditRole::Unknown&&frame_!=Clock::time_point{}&&now>=frame_&&now-frame_<=std::chrono::milliseconds(500);}
 static uint8_t script_id(std::string_view script){return script_name_equal(script,"main")?255:mission_script_id(script);}
public:
 void available(bool a){available_=a;}
 SaveAuditEvent frame(bool enabled,bool joined,uint64_t own,const HostStoryState& h,Clock::time_point now){
  const auto role=enabled&&available_&&joined&&own&&h.id?(h.id==own?SaveAuditRole::Host:SaveAuditRole::Guest):SaveAuditRole::Unknown;
  const bool scope_change=role!=role_||host_!=h.id||own_!=own||(epoch_&&h.epoch!=epoch_&&h.active);
  const bool interrupted=phase_!=Phase::Idle&&(scope_change||!fresh(now)||expired(now));
  const auto event=interrupted?emit(SaveAuditStage::Incomplete):SaveAuditEvent{};
  if(scope_change||interrupted)reset();
  role_=role;host_=h.id;own_=own;epoch_=h.epoch;frame_=now;
  return event;
 }
 SaveAuditEvent request(std::string_view script,Clock::time_point now){
  const auto id=script_id(script);if(!fresh(now)||!id)return {};
  // Two overlapping requests cannot be independently attributed by these natives.
  if(phase_==Phase::Ambiguous)return {};
  if(phase_!=Phase::Idle){phase_=Phase::Ambiguous;return emit(SaveAuditStage::Incomplete);}
  phase_=Phase::Requested;script_=id;started_=now;return emit(SaveAuditStage::Requested);
 }
 SaveAuditEvent progress(std::string_view script,bool busy,Clock::time_point now){
  if(!fresh(now)||expired(now)||!script_||script_id(script)!=script_)return {};
  if(busy&&phase_==Phase::Requested){phase_=Phase::Busy;return emit(SaveAuditStage::Busy);}
  if(!busy&&phase_==Phase::Busy)phase_=Phase::AwaitResult;
  else if(!busy&&phase_==Phase::Ambiguous)reset();return {};
 }
 SaveAuditEvent result(std::string_view script,bool success,Clock::time_point now){
  if(!fresh(now)||phase_!=Phase::AwaitResult||expired(now)||!script_||script_id(script)!=script_)return {};
  reset();return emit(success?SaveAuditStage::EngineSuccess:SaveAuditStage::EngineFailure);
 }
};
inline SaveEventObservation& save_event_observation(){static SaveEventObservation s;return s;}

// At most 12 lease sends fit in the 3s acceptance window (250ms cadence).
// Keep 16 exact receipts so a delayed/reordered ACK cannot be lost merely
// because a newer heartbeat was sent. Receipts confer membership only.
class HeldLeaseReceipts {
 struct Entry {uint64_t id=0,inc=0;uint32_t pose=0,lease=0;Clock::time_point sent{};};
 std::array<Entry,16> entries_{};
 static bool fresh(const Entry& e,uint64_t id,uint64_t inc,uint32_t pose,Clock::time_point now){
  return id&&inc&&e.id==id&&e.inc==inc&&e.pose==pose&&e.lease&&e.sent!=Clock::time_point{}&&now>=e.sent&&now-e.sent<std::chrono::seconds(3);
 }
public:
 void clear(){entries_={};}
 void record(uint64_t id,uint64_t inc,uint32_t pose,uint32_t lease,Clock::time_point sent){
  if(id&&inc&&lease&&sent!=Clock::time_point{})entries_[lease%entries_.size()]={id,inc,pose,lease,sent};
 }
 bool pending(uint64_t id,uint64_t inc,uint32_t pose,Clock::time_point now)const{
  for(const auto& e:entries_)if(fresh(e,id,inc,pose,now))return true;return false;
 }
 bool accept(uint64_t id,uint64_t inc,uint32_t pose,uint32_t lease,Clock::time_point now,Clock::time_point& ack){
  auto& e=entries_[lease%entries_.size()];if(e.lease!=lease||!fresh(e,id,inc,pose,now))return false;
  const auto sent=e.sent;e={}; // one receipt, never rejuvenate at receive time
  if(sent<=ack)return false;ack=sent;return true;
 }
};

class Client {
 Socket fd=invalid;uint64_t own=0;
#ifdef LLMP_QA_ENTITY_EVIDENCE
 qa::Scope qa_scope(Clock::time_point now)const noexcept {const auto o=host_world_status(now);if(o.observation)return {o.incarnation,o.host,o.epoch,o.committed};const auto h=story(now);return {relay_incarnation_.value(),h.id,h.epoch,0};}
#endif
 llmp_chat::Session chat_;
 llmp_social::Session social_;
#ifdef _WIN32
 bool winsock=false;
#endif
 uint32_t seq=0,ack_seq=0,world_seq=0,story_seq=0;Clock::time_point sent{},attempt{},ack{},world_sent{},nickname_sent{},mission_sent{},waypoint_sent{},environment_sent{},environment_requested{};
 std::string nickname_=configured_nickname();
 std::unordered_map<uint64_t,WorldEntity> world_map;
 WorldChunkWindow snapshot_window;Clock::time_point parked_appearance_cap_seen{};bool parked_appearance_cap_batch=false;
 HostStoryState host_story{};StorySampleQueue story_samples_{};RelayIncarnation relay_incarnation_{};
 HostWorldObservation host_world_{};HostWorldPollWindow host_world_polls_{};HostWorldPollCadence host_world_cadence_{};uint32_t host_world_request_=0,host_world_upload_seq_=0;Clock::time_point host_world_polled_{},host_world_uploaded_{};
 bool holding_=false,held_pose_barrier_valid_=false;uint32_t lease_seq_=0,held_pose_barrier_=0;Clock::time_point lease_sent_{},lease_ack_{};HeldLeaseReceipts lease_receipts_{};Clock::time_point vehicle_identity_{},vehicle_identity_asked_{};uint32_t relay_features_=0;
 HostWorldReceipts host_world_receipts_{};Clock::time_point host_world_acked_{};uint32_t host_world_ack_seq_=0;
 std::array<HostCarClaim,8> host_cars_{};uint32_t host_car_seq_=0;
 HostCarReturnCaps return_caps_{};uint32_t return_nonce_=0;Clock::time_point return_asked_{};HostCarClaim return_out_{};
 HostCarReturnBinding return_binding_{},return_disposition_{};Clock::time_point return_disposition_at_{},return_ack_sent_{};
 struct ReturnUpload {uint64_t inc=0;uint32_t epoch=0,cut=0;Clock::time_point at{};std::vector<WorldEntity> parked;};
 std::array<ReturnUpload,8> return_uploads_{};
 // QRY0 has no host or epoch on the wire. Keep its process-local nonce
 // monotonic across authority changes; only the scoped receipt is reset.
 // A new registered peer/relay also accepts a nonzero starting nonce.
 void reset_car_return_scope(){return_caps_={};return_asked_={};return_out_={};return_binding_={};return_disposition_={};return_disposition_at_=return_ack_sent_={};return_uploads_={};}
 bool return_scope(const HostCarReturnBinding& b,Clock::time_point now)const{const auto h=story(now);return host_car_return_capable(now)&&b.inc==relay_incarnation_.value()&&b.host==h.id&&b.epoch==h.epoch&&(own==b.guest||own==b.host);}
 bool send_return_ack(const HostCarReturnBinding& b,Clock::time_point now){if(fd==invalid||!return_scope(b,now)||b.guest!=own)return false;const auto packet=host_car_return_map(b,true);return_ack_sent_=now;return send(fd,reinterpret_cast<const char*>(packet.data()),static_cast<int>(packet.size()),0)==static_cast<int>(packet.size());}
 // Complete LLW1 snapshots (every chunk received) and their relay bindings,
 // kept for the last few rounds. Only a complete snapshot with a binding
 // naming exactly its records can be acknowledged.
 struct CompleteSnapshot{uint32_t seq=0;std::unordered_map<uint64_t,WorldEntity> records;};
 // LLW2 host ambient data is a roster cut, not independent per-chunk updates.
 // Keep the last complete ambient view while a newer batch is incomplete.
 // A changed identity already observed in a partial batch invalidates that
 // ID's old mutation/coverage proof until a new complete batch arrives.
 std::vector<WorldEntity> snapshot_batch_;Clock::time_point snapshot_batch_started_{};bool snapshot_batch_invalid_=false;
 struct AmbientConflict {uint64_t id=0,inc=0,host=0;uint32_t epoch=0,snapshot=0;};
 std::vector<AmbientConflict> ambient_pending_conflicts_;bool ambient_conflict_overflow_=false;
 static bool ambient_snapshot_record(const WorldEntity& e){return e.kind==WorldVehicle||(e.kind==WorldPed&&e.flags==world_host_visual_ped);}
 // A record cannot escape staging by changing its flags within an existing
 // ambient ID. Legacy nonambient records with no such identity remain live.
 bool staged_ambient_record(const WorldEntity& e)const{
  const auto cached=world_map.find(e.id);
  return ambient_snapshot_record(e)||(cached!=world_map.end()&&ambient_snapshot_record(cached->second));
 }
 bool ambient_pending_conflict(uint64_t id)const{return ambient_conflict_overflow_||std::any_of(ambient_pending_conflicts_.begin(),ambient_pending_conflicts_.end(),[&](const AmbientConflict& c){return c.id==id;});}
 void note_ambient_conflict(const WorldEntity& e,uint32_t snapshot,Clock::time_point now){
  const auto it=world_map.find(e.id);if(it==world_map.end()||!ambient_snapshot_record(it->second)||ambient_conflict_overflow_)return;
  std::array<uint8_t,world_record_size> a{},b{};encode_world_record(a.data(),e);encode_world_record(b.data(),it->second);
  if(a==b)return;
  const auto h=story(now);const auto inc=relay_incarnation_.value();
  auto conflict=std::find_if(ambient_pending_conflicts_.begin(),ambient_pending_conflicts_.end(),[&](const AmbientConflict& c){return c.id==e.id;});
  if(conflict!=ambient_pending_conflicts_.end()){
   if(int32_t(snapshot-conflict->snapshot)>0)*conflict={e.id,inc,h.id,h.epoch,snapshot};
   return;
  }
  if(ambient_pending_conflicts_.size()>=512)ambient_conflict_overflow_=true;
  else ambient_pending_conflicts_.push_back({e.id,inc,h.id,h.epoch,snapshot});
 }
 void apply_snapshot_record(WorldEntity e,bool appearance_cap){
  accept_parked_appearance_snapshot(e,appearance_cap);auto it=world_map.find(e.id);
  if(it!=world_map.end()&&(it->second.owner!=e.owner||it->second.kind!=e.kind||(it->second.op==WorldDespawn&&e.op!=WorldDespawn)))return;
  if(it==world_map.end()&&world_map.size()>=512)return;
  world_map[e.id]=e;
 }
 std::array<CompleteSnapshot,4> complete_snapshots_{};std::array<HostWorldBinding,8> host_world_bindings_{};std::array<HostWorldRegion,8> host_world_regions_{};std::array<HostSeatRoster,8> host_seat_rosters_{};std::vector<HostSeat> host_seats_out_;HostIdentityRoster host_identity_in_{};HostIdentityProjection host_identity_barrier_{};std::array<HostIdentityTransferReceipt,4> host_identity_transfers_{};uint32_t host_identity_transfer_nonce_=0;Clock::time_point host_identity_transfer_poll_{};std::vector<HostIdentityRow> host_identity_out_;Clock::time_point host_identity_poll_{};
 HostMissionCandidate host_mission_candidate{},result_candidate_witness{};uint32_t mission_seq=0;
 HostMissionCue host_mission_cue{};uint32_t cue_seq=0;Clock::time_point cue_sent{};
 HostWaypoint host_waypoint{};WaypointAgeRequest waypoint_age_request{};uint32_t waypoint_seq=0;
 ModuleState modules_{};uint32_t modules_seq=0;Clock::time_point modules_sent{};
 bool kicked_=false;KickPacket kick_pending_{},kick_confirmed_{};Clock::time_point kick_sent_{},kick_confirmed_at_{};uint32_t kick_sequence_=0;
 uint32_t cargo_handle_=0,cargo_model_=0,cargo_generation_=0,cargo_sent_seq_=0;bool cargo_announced_=false; TaxiGeneration taxi_generation_{};uint32_t taxi_sent_seq_=0;HumanTaxiWitness human_previous_{};uint32_t human_sent_seq_=0;
 ACLState acl_{};ACLWrite acl_write_{};uint32_t acl_seq=0;Clock::time_point acl_sent{};
 MissionResult host_result{};Clock::time_point result_sent{};uint32_t verified_result_epoch_sent_=0,verified_result_seq_sent_=0;
 MissionActorSnapshot host_actors{};MissionActorAgeRequest actor_age_request{};uint32_t actors_seq=0;Clock::time_point actors_sent{};
 MissionHit outgoing_hit{},incoming_hit{};VerifiedHitBacklog hit_backlog{};uint32_t outgoing_hit_model=0;uint64_t hit_host=0;uint32_t hit_epoch=0,hit_seq=0;
 Clock::time_point participation_frame{},participation_block_until{},hit_sent{},hit_poll{};bool participation_ready_=false;uint32_t hit_poll_nonce=0;std::unordered_map<uint64_t,uint32_t> hit_watermark;
 void reset_hits(){outgoing_hit={};incoming_hit={};hit_backlog={};outgoing_hit_model=0;hit_host=0;hit_epoch=hit_seq=hit_poll_nonce=0;hit_sent=hit_poll={};hit_watermark.clear();}
 bool sync_hits(const HostStoryState& h){if(!h.id)return false;if(!h.active){reset_hits();return false;}
  if(hit_host!=h.id||hit_epoch!=h.epoch){reset_hits();hit_host=h.id;hit_epoch=h.epoch;}return true;}
 void send_hit_packet(std::string_view magic,const MissionHit& h,bool verified=false){
  if(verified){auto b=verified_mission_hit_packet(magic,h);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);}
  else{auto b=mission_hit_packet(magic,h);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);}
 }
 SceneCamera host_scene_camera{};SceneCameraAgeRequest scene_camera_age_request{};uint32_t scene_camera_seq=0;Clock::time_point scene_camera_sent{};
 HostMissionRoute host_route{};MissionRouteAgeRequest route_age_request{};uint32_t route_seq=0;Clock::time_point route_sent{};
 MissionCoordinateSnapshot host_coordinates{};MissionCoordinateAgeRequest coordinate_age_request{};uint32_t coordinate_seq=0;Clock::time_point coordinate_sent{};
 MissionCheckpointSnapshot host_checkpoints{};MissionCheckpointAgeRequest checkpoint_age_request{};uint32_t checkpoint_seq=0;Clock::time_point checkpoint_sent{};
 EnvironmentState host_environment{};uint32_t environment_seq=0;uint16_t environment_nonce_=0;bool environment_published=false;
 std::vector<WorldHit> world_hits_;std::optional<WorldHit> world_hit_receipt_;
 CrimeInbox crimes_;std::optional<CrimeReceipt> crime_receipt_;
 HostWantedObservation observed_wanted{};uint32_t wanted_seq=0;Clock::time_point wanted_sent{};bool wanted_published=false;
 struct LocalTrack {uint64_t id=0;uint8_t kind=0,missed=0;uint32_t handle=0;bool seen=false;WorldEntity last{};};
 std::unordered_map<uint64_t,LocalTrack> local_tracks;
 uint32_t local_entity_sequence=1;
 struct Sent {uint32_t seq=0;Clock::time_point at{};Pose named_ride{};
#ifdef LLMP_QA_ENTITY_EVIDENCE
  bool qa_foot=false; // only the matching successfully sent pose, never reset authority
  qa::Scope qa_sent_scope{}; // actual send-time observation; existing `at` is the send timestamp
#endif
 };
 Pose acknowledged_ride_{}; // actual named seat claim on a successfully sent packet
 static bool same_named_ride(Pose a,Pose b){return a.car&&a.owner&&a.seat&&a.vehicle&&a.car==b.car&&a.owner==b.owner&&a.seat==b.seat&&a.vehicle==b.vehicle;}
 std::array<Sent,64> history{};
 int rtt=-1;
 public:
 std::array<Remote,3> peers{};
 std::vector<WorldEntity> world_entities;
 // acknowledged_at: when the answered pose was sent, not when its echo was
 // read. seat_revoked_at: when a later answer to that same pose was read.
 Pose acknowledged{};Clock::time_point acknowledged_at{},seat_revoked_at{};
 bool passenger_denied(Pose p,Clock::time_point ride_started,Clock::time_point now)const{
  // A local warp is never justified by a legacy/model-only seat, contact
  // alone, or a stale reply. Match the precise named claim sent in this ride.
  if(!connected(now)||!vehicle_identity_ready(now)||!same_named_ride(acknowledged_ride_,p)||ride_started==Clock::time_point{}||now<ride_started+std::chrono::milliseconds(400)||
     !remote_pose_fresh(acknowledged_at,now)||acknowledged_at<ride_started)return false;
  const bool observed=acknowledged_at>ride_started+std::chrono::milliseconds(400)||
    (seat_revoked_at!=Clock::time_point{}&&seat_revoked_at>=ride_started&&now>=seat_revoked_at);
  // The actual relay refuses/revokes by clearing the seat, not assigning a
  // different car. Malformed mismatches are not permission to move a player.
  return observed&&!acknowledged.car&&!acknowledged.owner&&!acknowledged.seat&&!acknowledged.vehicle;
 }
 uint64_t identity()const{return own;}
 int ping_ms()const{return rtt;}
 bool can_publish_ambient()const{return ambient_publish_authorized(own,host_story);}
 HostStoryState story(Clock::time_point now)const{return host_story.seen!=Clock::time_point{}&&now>=host_story.seen&&now-host_story.seen<std::chrono::seconds(3)?host_story:HostStoryState{};}
 bool terminal_attempt(Clock::time_point now)const{
  const auto h=story(now);return h.active&&h.id&&((host_result.id==h.id&&host_result.epoch==h.epoch&&host_result.status!=0)||(h.id==own&&(mission_result_observation().terminal(h)||mission_result_observation().local_attempt_terminal())));
 }
 bool story_transition_pending()const{return host_story.id==own&&own&&story_samples_.pending();}
 void send_story_sample(bool active,Clock::time_point now){
  bool sample=false;if(fd==invalid||!own||!connected(now)||!story_samples_.next(own,host_story,active,now,sample))return;
  auto b=story_sample_sequenced(own,sample,++story_seq);if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))relay_incarnation_.sent(story_seq,now);
  auto legacy=story_sample(own,sample);(void)send(fd,reinterpret_cast<const char*>(legacy.data()),static_cast<int>(legacy.size()),0);
 }
 uint8_t observed_host_mission(Clock::time_point now)const {
  const auto current=story(now);const auto& m=host_mission_candidate;
  return current.active&&current.id&&m.id==current.id&&m.epoch==current.epoch&&m.seen!=Clock::time_point{}&&now>=m.seen&&now-m.seen<std::chrono::seconds(3)?m.candidate:0;
 }
 HostMissionCandidate observed_mission_scope(Clock::time_point now)const{
  return observed_host_mission(now)&&host_mission_candidate.seq?host_mission_candidate:HostMissionCandidate{};
 }
 void send_mission_candidate(uint8_t candidate,Clock::time_point now){
  const auto current=story(now);
  if(fd==invalid||!own||!connected(now)||!current.id||!current.active||story_transition_pending()||(mission_sent!=Clock::time_point{}&&now-mission_sent<std::chrono::milliseconds(500)))return;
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
  return !current.active&&current.id&&v.id==current.id&&v.epoch==current.epoch&&v.seen!=Clock::time_point{}&&now>=v.seen&&now-v.seen<environment_source_ttl?v:EnvironmentState{};
 }
 bool environment_due(Clock::time_point now)const{return environment_sent==Clock::time_point{}||now-environment_sent>=std::chrono::milliseconds(750);}
 // Read-only, age-verified LLS4 poll. Legacy host upload remains unchanged;
 // an old relay cannot answer this poll, so a new guest does not apply an
 // age-unverified legacy response. No guest clock/weather is uploaded.
 void request_environment(Clock::time_point now){
  const auto current=story(now);
  if(fd==invalid||!own||!connected(now)||!current.id||current.id==own||current.active||
     (environment_requested!=Clock::time_point{}&&(now<environment_requested||now-environment_requested<std::chrono::milliseconds(750))))return;
  environment_nonce_=next_environment_nonce(environment_nonce_);
  auto b=environment_sample(own,current.epoch,environment_nonce_,false,0,0,0);std::memcpy(b.data(),"LLS4QY01",8);
  (void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);environment_requested=now;
 }
 // Preserve the receive watermark while discarding unsafe cached samples.
 void suspend_environment(){host_environment.present=false;host_environment.hour=host_environment.minute=host_environment.weather=0;}
 void withdraw_environment(Clock::time_point now){suspend_environment();const auto h=story(now);if(h.id==own&&own&&!h.active&&(environment_published||environment_due(now)))send_environment(false,0,0,0,now);}
 void send_environment(bool present,unsigned h,unsigned m,unsigned w,Clock::time_point now){
  const auto current=story(now);
  if(fd==invalid||!own||!connected(now)||current.id!=own||current.active){environment_published=false;return;}
  present=present&&valid_environment(h,m,w);
  const bool withdrawal=environment_published&&!present&&current.id==own;
  if(!withdrawal&&!environment_due(now))return;
  auto b=environment_sample(own,current.epoch,++environment_seq,present,h,m,w);
  (void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);environment_sent=now;environment_published=present;
 }
 SceneCamera scene_camera(Clock::time_point now)const{
  const auto h=story(now);return !terminal_attempt(now)&&(h.id==own||!guest_mission_gate().independent_story_conflict())&&h.id&&h.active&&h.id==host_scene_camera.id&&h.epoch==host_scene_camera.epoch&&(!host_scene_camera.candidate||observed_host_mission(now)==host_scene_camera.candidate)&&verified_scene_camera_matches(host_scene_camera,h,host_mission_candidate,now)&&host_scene_camera.seen!=Clock::time_point{}&&now>=host_scene_camera.seen&&now-host_scene_camera.seen<std::chrono::milliseconds(750)?host_scene_camera:SceneCamera{};
 }
 void send_scene_camera(SceneCamera sample,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||(scene_camera_sent!=Clock::time_point{}&&now-scene_camera_sent<std::chrono::milliseconds(50)))return;
  if(h.id!=own||terminal_attempt(now)||!valid_scene_camera(sample))sample={};
  if(++scene_camera_seq==0)++scene_camera_seq;sample.id=own;sample.epoch=h.epoch;sample.seq=scene_camera_seq;
  auto b=scene_camera_packet("LLSCUP01",sample);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);scene_camera_sent=now;
 }
 SceneCamera verified_scene_camera(Clock::time_point now)const{const auto v=scene_camera(now);return v.verified&&v.age_stamped?v:SceneCamera{};}
 void send_verified_scene_camera(SceneCamera sample,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||(scene_camera_sent!=Clock::time_point{}&&now-scene_camera_sent<std::chrono::milliseconds(50)))return;
  const auto revision=route_candidate_revision(sample.candidate,now);
  if(h.id!=own||terminal_attempt(now)||!valid_scene_camera(sample)||!revision||sample.candidate_revision!=revision)sample={};
  if(++scene_camera_seq==0)++scene_camera_seq;
  sample.id=own;sample.epoch=h.epoch;sample.seq=scene_camera_seq;sample.verified=true;
  const auto b=verified_scene_camera_packet("LLSCUP03",sample);if(!scene_camera_age_request.mode)host_scene_camera={};
  scene_camera_age_request.mode=true;scene_camera_age_request.sequence=0;scene_camera_age_request.sent={};
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))scene_camera_age_request.begin(own,h,scene_camera_seq,now);
  scene_camera_sent=now;
 }
 HostWantedObservation host_wanted(Clock::time_point now)const{
  const auto current=story(now);return connected(now)&&fresh_host_wanted(observed_wanted,current,now)?observed_wanted:HostWantedObservation{};
 }
 // Shared law: reports heard by the host since the last frame, the guest's
 // newest receipt, and both ways out.
 std::vector<WorldHit> take_world_hits(){return std::exchange(world_hits_,{});}
 std::optional<WorldHit> world_hit_receipt()const{return world_hit_receipt_;}
 bool relay_carries_world_hits(Clock::time_point now)const{return vehicle_identity_ready(now)&&(relay_features_&2u);}
 void send_world_hit(const WorldHit& h,Clock::time_point now){if(fd==invalid||!connected(now)||!valid_world_hit(h)||h.guest!=own||h.result)return;const auto b=world_hit_report(h);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);}
 void answer_world_hit(const WorldHit& h,Clock::time_point now){if(fd==invalid||!connected(now)||!valid_world_hit(h)||h.host!=own||!h.result)return;const auto b=world_hit_packet("LLWHAK00",h);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);}
 std::vector<CrimeReport> take_crimes(){return crimes_.take();}
 std::optional<CrimeReceipt> crime_receipt()const{return crime_receipt_;}
 void send_crime(const CrimeReport& c,Clock::time_point now){if(fd==invalid||!connected(now)||!valid_crime(c)||c.guest!=own)return;const auto b=crime_report_packet(c);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);}
 void confirm_crime(const CrimeReport& c,Clock::time_point now){if(fd==invalid||!connected(now)||!valid_crime(c)||c.host!=own)return;const auto b=crime_packet("LLPCAK00",c);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);}
 bool wanted_due(Clock::time_point now)const{return wanted_sent==Clock::time_point{}||now-wanted_sent>=std::chrono::milliseconds(500);}
 void send_wanted(bool present,unsigned level,Clock::time_point now){
  const auto h=story(now);
  if(fd==invalid||!own||!connected(now)||!h.id||h.active){wanted_published=false;return;}
  present=present&&h.id==own&&valid_wanted_level(level);
  const bool withdrawal=wanted_published&&!present&&h.id==own;
  if(!withdrawal&&!wanted_due(now))return;
  auto b=wanted_sample(own,h.epoch,++wanted_seq,present,level);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);
  wanted_sent=now;wanted_published=present;
 }
 void withdraw_wanted(Clock::time_point now){observed_wanted.present=false;observed_wanted.level=0;
  const auto h=story(now);if(h.id==own&&own&&!h.active&&(wanted_published||wanted_due(now)))send_wanted(false,0,now);
 }
 // Preserve the per-epoch sequence watermark; an incapacitated guest must
 // never retry a queued hit on their next playable frame.
 void discard_outgoing_mission_hit(){outgoing_hit={};hit_backlog.clear();outgoing_hit_model=0;hit_sent={};}
 void observe_mission_participation(bool ready,Clock::time_point now){
  const bool interrupted=participation_frame!=Clock::time_point{}&&(!participation_ready_||now<participation_frame||now-participation_frame>std::chrono::milliseconds(250));
  if(!ready||interrupted){discard_outgoing_mission_hit();participation_block_until=now+std::chrono::seconds(2);}
  else if(participation_frame==Clock::time_point{})discard_outgoing_mission_hit();
  participation_frame=now;participation_ready_=ready;
 }
 bool mission_participation_fresh(Clock::time_point now)const{return participation_ready_&&now>=participation_block_until&&participation_frame!=Clock::time_point{}&&now>=participation_frame&&now-participation_frame<=std::chrono::milliseconds(250);}
 bool queue_mission_hit(const MissionActor& actor,uint8_t damage,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||terminal_attempt(now)||!sync_hits(h)||h.id==own||!guest_mission_gate().confirmed_guest()||
   !valid_mission_actor(actor)||!(actor.flags&ActorCombat)||!damage||damage>mission_hit_max)return false;
  if(outgoing_hit.seq&&now-outgoing_hit.seen<std::chrono::seconds(2))return false;
  if(++hit_seq==0)++hit_seq;outgoing_hit={own,h.id,h.epoch,hit_seq,actor.serial,damage,actor.candidate,now};outgoing_hit_model=0;hit_sent={};return true;
 }
 bool queue_verified_mission_hit(const MissionActor& actor,uint8_t damage,Clock::time_point now){
  const auto h=story(now);
  if(fd==invalid||!own||!connected(now)||terminal_attempt(now)||!sync_hits(h)||h.id==own||!guest_mission_gate().confirmed_guest()||!mission_participation_fresh(now)){
   discard_outgoing_mission_hit();return false;
  }
  const auto v=verified_mission_actors(now);
  MissionHit witness{own,h.id,h.epoch,1,actor.serial,damage,actor.candidate,now,v.candidate_revision};
  if(!valid_mission_actor(actor)||!(actor.flags&ActorCombat)||!damage||damage>mission_hit_max||verified_actor_hit_target(witness,v,now).model!=actor.model)return false;
  if(outgoing_hit.seq&&(now<outgoing_hit.seen||now-outgoing_hit.seen>=std::chrono::seconds(2)||(!outgoing_hit_model||verified_actor_hit_target(outgoing_hit,v,now).model!=outgoing_hit_model))){discard_outgoing_mission_hit();return false;}
  if(!hit_backlog.fresh(now)||verified_actor_hit_target(hit_backlog.waiting,v,now).model!=hit_backlog.model)hit_backlog.clear();
  if(hit_backlog.waiting.serial)return false;
  if(outgoing_hit.seq||!hit_backlog.can_dispatch(now))return hit_backlog.offer(witness,actor.model,outgoing_hit,outgoing_hit_model,now);
  if(++hit_seq==0)++hit_seq;witness.seq=hit_seq;outgoing_hit=witness;outgoing_hit_model=actor.model;hit_sent={};return true;
 }
 template<class Apply>
 void pump_mission_hits(Clock::time_point now,Apply apply,bool verified=false){
  const auto h=story(now);if(terminal_attempt(now)||(h.id!=own&&guest_mission_gate().independent_story_conflict())){discard_outgoing_mission_hit();incoming_hit={};return;}
  if(fd==invalid||!own||!connected(now)||!sync_hits(h)){if(verified)discard_outgoing_mission_hit();return;}
  if(h.id==own){
   if(incoming_hit.seq&&incoming_hit.host==own&&incoming_hit.epoch==h.epoch){
    const auto event=incoming_hit;incoming_hit={};
    auto it=hit_watermark.find(event.sender);
    if((it==hit_watermark.end()&&hit_watermark.size()<16)||(it!=hit_watermark.end()&&int32_t(event.seq-it->second)>0)){
     hit_watermark[event.sender]=event.seq; // mark before any engine call
     if(!verified?(!event.candidate_revision&&event.seen!=Clock::time_point{}&&now>=event.seen&&now-event.seen<std::chrono::seconds(2)):(mission_participation_fresh(now)&&event.seen!=Clock::time_point{}&&now>=event.seen&&now-event.seen<=std::chrono::milliseconds(250)&&route_candidate_revision(event.candidate,now)==event.candidate_revision&&verified_actor_hit_matches(event,verified_mission_actors(now),now)))apply(event);
    }
    send_hit_packet(event.candidate_revision?"LLS9ACK1":"LLS9ACK0",event,event.candidate_revision!=0); // retry acknowledgment even when already applied/rejected
   }
   if(hit_poll==Clock::time_point{}||now-hit_poll>=std::chrono::milliseconds(100)){
    MissionHit poll{own,own,h.epoch,0,0,0,0,{}};if(verified){if(++hit_poll_nonce==0)++hit_poll_nonce;poll.poll_nonce=hit_poll_nonce;}
    send_hit_packet(verified?"LLS9POL1":"LLS9POLL",poll,verified);hit_poll=now;
   }
  }else{
   if(verified){
    const auto v=verified_mission_actors(now);
    if(!mission_participation_fresh(now)||!guest_mission_gate().confirmed_guest()||(outgoing_hit.seq&&(now<outgoing_hit.seen||now-outgoing_hit.seen>=std::chrono::seconds(2)||(!outgoing_hit_model||verified_actor_hit_target(outgoing_hit,v,now).model!=outgoing_hit_model)))){discard_outgoing_mission_hit();return;}
    if(!hit_backlog.fresh(now)||verified_actor_hit_target(hit_backlog.waiting,v,now).model!=hit_backlog.model)hit_backlog.clear();
    if(!outgoing_hit.seq){
     const auto model=hit_backlog.model;auto next=hit_backlog.take(now);
     if(next.serial){if(++hit_seq==0)++hit_seq;next.seq=hit_seq;outgoing_hit=next;outgoing_hit_model=model;hit_sent={};}
    }
   }else hit_backlog.clear();
   if(!outgoing_hit.seq)return;
   if(now<outgoing_hit.seen||now-outgoing_hit.seen>=std::chrono::seconds(2)||bool(outgoing_hit.candidate_revision)!=verified){discard_outgoing_mission_hit();return;}
   if(hit_sent==Clock::time_point{}||now-hit_sent>=std::chrono::milliseconds(150)){
    send_hit_packet(verified?"LLS9HIT1":"LLS9HIT0",outgoing_hit,verified);hit_sent=now;if(verified)hit_backlog.last_dispatch=now;
   }
  }
 }
 MissionActorSnapshot mission_actors(Clock::time_point now)const{
  const auto h=story(now);return !terminal_attempt(now)&&(h.id==own||!guest_mission_gate().independent_story_conflict())&&h.active&&h.id&&host_actors.id==h.id&&host_actors.epoch==h.epoch&&host_actors.seen!=Clock::time_point{}&&now>=host_actors.seen&&now-host_actors.seen<std::chrono::seconds(2)&&mission_actor_candidate_matches(host_actors,h,host_mission_candidate,now)?host_actors:MissionActorSnapshot{};
 }
 bool actors_due(Clock::time_point now)const{return actors_sent==Clock::time_point{}||now-actors_sent>=std::chrono::milliseconds(250);}
 void send_mission_actors(const std::vector<MissionActor>& actors,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||!actors_due(now))return;
  auto b=mission_actor_packet(own,h.epoch,++actors_seq,h.id==own&&!terminal_attempt(now)?actors:std::vector<MissionActor>{});if(b.empty())return;
  (void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);actors_sent=now;
 }
 MissionActorSnapshot verified_mission_actors(Clock::time_point now)const{
  const auto v=mission_actors(now);return v.age_stamped&&v.candidate_revision&&now>=v.seen&&now-v.seen<std::chrono::milliseconds(1500)?v:MissionActorSnapshot{};
 }
 void send_verified_mission_actors(const std::vector<MissionActor>& actors,uint8_t candidate,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||!actors_due(now))return;
  const auto revision=h.id==own&&!terminal_attempt(now)?route_candidate_revision(candidate,now):0;
  if(++actors_seq==0)++actors_seq;
  auto b=verified_mission_actor_packet(own,h.epoch,actors_seq,revision,revision?actors:std::vector<MissionActor>{},true);if(b.empty())return;
  if(!actor_age_request.mode)host_actors={};
  actor_age_request.mode=true;actor_age_request.sequence=0;actor_age_request.sent={};
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))actor_age_request.begin(own,h,actors_seq,now);
  actors_sent=now;
 }
 MissionResult mission_result(Clock::time_point now)const{
  const auto h=story(now);const auto& r=host_result;return !r.terminal_only&&h.id==r.id&&result_epoch_matches(h,r.epoch)&&r.seen!=Clock::time_point{}&&now>=r.seen&&now-r.seen<std::chrono::seconds(8)?r:MissionResult{};
 }
 void send_mission_result(MissionResult r,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||(result_sent!=Clock::time_point{}&&now-result_sent<std::chrono::milliseconds(500)))return;
  auto b=mission_result_packet(own,h.id==own?r:MissionResult{});(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);result_sent=now;
 }
 MissionResult verified_mission_result(Clock::time_point now)const{const auto v=mission_result(now);return v.candidate_revision?v:MissionResult{};}
 void send_verified_mission_result(MissionResult r,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id)return;
  // The actual terminal callback may arrive just before a queued rapid retry.
  // Send its first verified observation now, never delay it behind a poll.
  const bool first=h.id==own&&r.id==own&&r.status&&r.candidate_revision&&result_epoch_matches(h,r.epoch)&&(verified_result_epoch_sent_!=r.epoch||verified_result_seq_sent_!=r.seq);
  if(!first&&result_sent!=Clock::time_point{}&&now-result_sent<std::chrono::milliseconds(500))return;
  auto b=verified_mission_result_packet(own,h.id==own?r:MissionResult{});(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);result_sent=now;
  if(first){verified_result_epoch_sent_=r.epoch;verified_result_seq_sent_=r.seq;}
 }
 HostMissionRoute mission_route(Clock::time_point now)const{
  const auto h=story(now);const auto& r=host_route;
  return !terminal_attempt(now)&&(h.id==own||!guest_mission_gate().independent_story_conflict())&&h.active&&h.id&&r.id==h.id&&r.epoch==h.epoch&&r.seen!=Clock::time_point{}&&now>=r.seen&&now-r.seen<(r.age_stamped?std::chrono::milliseconds(1500):std::chrono::milliseconds(3000))&&(!route_age_request.mode||r.age_stamped)&&verified_route_candidate_matches(r,h,host_mission_candidate,now)?r:HostMissionRoute{};
 }
 uint32_t route_candidate_revision(uint8_t local,Clock::time_point now)const{
  const auto h=story(now);return local&&h.id==own&&h.active&&!story_transition_pending()&&observed_host_mission(now)==local?host_mission_candidate.seq:0;
 }
 void send_verified_mission_route(bool present,uint8_t candidate,Pose p,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||!route_due(now))return;
  const auto revision=present&&!terminal_attempt(now)?route_candidate_revision(candidate,now):0;
  if(++route_seq==0)++route_seq;
  auto b=verified_mission_route_sample(own,h.epoch,route_seq,revision?candidate:0,revision,p,true);
  if(!route_age_request.mode)host_route={};
  route_age_request.mode=true;route_age_request.sequence=0;route_age_request.sent={};
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))route_age_request.begin(own,h,route_seq,now);
  route_sent=now;
 }
 MissionCheckpointSnapshot mission_checkpoints(Clock::time_point now)const{
  const auto h=story(now);const auto& v=host_checkpoints;return !terminal_attempt(now)&&(h.id==own||!guest_mission_gate().independent_story_conflict())&&h.active&&h.id&&v.id==h.id&&v.epoch==h.epoch&&v.age_stamped&&v.seen!=Clock::time_point{}&&now>=v.seen&&now-v.seen<std::chrono::milliseconds(400)&&checkpoint_candidate_matches(v,h,host_mission_candidate,now)?v:MissionCheckpointSnapshot{};
 }
 void send_mission_checkpoints(uint8_t candidate,const std::vector<MissionCheckpoint>& points,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||(checkpoint_sent!=Clock::time_point{}&&now-checkpoint_sent<std::chrono::milliseconds(100)))return;
  const auto rev=!terminal_attempt(now)?route_candidate_revision(candidate,now):0;if(++checkpoint_seq==0)++checkpoint_seq;
  const auto b=mission_checkpoint_packet(own,h.epoch,checkpoint_seq,rev?candidate:0,rev,rev?points:std::vector<MissionCheckpoint>{},true);if(b.empty())return;
  checkpoint_age_request={};
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))checkpoint_age_request.begin(own,h,checkpoint_seq,now);
  checkpoint_sent=now;
 }
 MissionCoordinateSnapshot mission_coordinates(Clock::time_point now)const{
  const auto h=story(now);const auto& v=host_coordinates;
  return !terminal_attempt(now)&&(h.id==own||!guest_mission_gate().independent_story_conflict())&&h.active&&h.id&&v.id==h.id&&v.epoch==h.epoch&&v.age_stamped&&v.seen!=Clock::time_point{}&&now>=v.seen&&now-v.seen<std::chrono::milliseconds(1500)&&coordinate_candidate_matches(v,h,host_mission_candidate,now)?v:MissionCoordinateSnapshot{};
 }
 bool coordinates_due(Clock::time_point now)const{return coordinate_sent==Clock::time_point{}||now-coordinate_sent>=std::chrono::milliseconds(250);}
 void send_mission_coordinates(uint8_t candidate,const std::vector<MissionCoordinate>& points,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||!coordinates_due(now))return;
  const auto rev=h.id==own&&!terminal_attempt(now)?route_candidate_revision(candidate,now):0;
  if(++coordinate_seq==0)++coordinate_seq;
  auto b=mission_coordinate_packet(own,h.epoch,coordinate_seq,rev?candidate:0,rev,rev?points:std::vector<MissionCoordinate>{},true);if(b.empty())return;
  coordinate_age_request={};
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))coordinate_age_request.begin(own,h,coordinate_seq,now);
  coordinate_sent=now;
 }
 bool route_due(Clock::time_point now)const{return route_sent==Clock::time_point{}||now-route_sent>=std::chrono::milliseconds(500);}
 void send_mission_route(bool present,Pose p,Clock::time_point now){
  const auto h=story(now);if(fd==invalid||!own||!connected(now)||!h.id||!h.active||!route_due(now))return;
  auto b=mission_route_sample(own,h.epoch,++route_seq,present&&h.id==own&&!terminal_attempt(now),p);
  (void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);route_sent=now;
 }
 HostWaypoint waypoint(Clock::time_point now)const {
  const auto current=story(now);return current.id&&host_waypoint.id==current.id&&host_waypoint.epoch==current.epoch&&host_waypoint.age_stamped&&host_waypoint.seen!=Clock::time_point{}&&now>=host_waypoint.seen&&now-host_waypoint.seen<std::chrono::seconds(3)?host_waypoint:HostWaypoint{};
 }
 void send_waypoint(bool present,Pose p,Clock::time_point now){
  if(fd==invalid||!own||!connected(now)||(waypoint_sent!=Clock::time_point{}&&now-waypoint_sent<std::chrono::milliseconds(500)))return;
  const auto h=story(now);if(!h.id||!h.epoch)return;
  if(!valid(p)||h.id!=own)present=false;
  if(++waypoint_seq==0)++waypoint_seq;
  const auto b=verified_waypoint_sample(own,h.epoch,waypoint_seq,present,p);waypoint_age_request={};
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))waypoint_age_request.begin(own,h,waypoint_seq,now);
  waypoint_sent=now;
 }
 bool waypoint_due(Clock::time_point now)const{return waypoint_sent==Clock::time_point{}||now-waypoint_sent>=std::chrono::milliseconds(500);}
 ModuleState modules(Clock::time_point now)const {
  const auto h=story(now);const auto& m=modules_;
  return h.id&&h.id==m.host&&h.epoch==m.epoch&&!h.active&&m.seen!=Clock::time_point{}&&now>=m.seen&&now-m.seen<std::chrono::seconds(3)?m:ModuleState{};
 }
 bool send_module(ModuleCommand cmd,Clock::time_point now,uint16_t mask=0,uint8_t laps=0,const std::vector<ModulePoint>& points={}){
  const auto h=story(now);const auto m=modules(now);
  if(fd==invalid||!own||!connected(now)||!h.id||(modules_sent!=Clock::time_point{}&&now-modules_sent<std::chrono::milliseconds(100)))return false;
  if(cmd!=ModuleCommand::Poll&&(h.active||!m.supported||((cmd==ModuleCommand::Configure||cmd==ModuleCommand::StartRace||cmd==ModuleCommand::StartTrial||cmd==ModuleCommand::StartCops||cmd==ModuleCommand::StartVIP||cmd==ModuleCommand::RoleVIP||cmd==ModuleCommand::StartZombie||cmd==ModuleCommand::ZombieReport||cmd==ModuleCommand::StartJob||cmd==ModuleCommand::StartCargo||cmd==ModuleCommand::StartVerifiedTaxi||cmd==ModuleCommand::StartHumanTaxi||cmd==ModuleCommand::JobPoint||cmd==ModuleCommand::JobClear||cmd==ModuleCommand::StopRace)&&h.id!=own)))return false;
  if(mask&~m.supported||(cmd==ModuleCommand::StartTrial&&!(m.supported&module_trial))||(uint8_t(cmd)>=6&&uint8_t(cmd)<=9&&cmd!=ModuleCommand::RoleLeave&&!(m.supported&module_cops))||(uint8_t(cmd)>=10&&uint8_t(cmd)<=12&&!(m.supported&module_vip))||(uint8_t(cmd)>=13&&uint8_t(cmd)<=15&&!(m.supported&module_zombie))||(uint8_t(cmd)>=16&&!(m.supported&module_jobs))||(cmd==ModuleCommand::StartCargo&&!(m.supported&module_cargo))||(cmd==ModuleCommand::StartVerifiedTaxi&&!(m.supported&module_taxi_proof))||((cmd==ModuleCommand::StartHumanTaxi||cmd==ModuleCommand::JoinHumanTaxi)&&!(m.supported&module_human_taxi_proof))||(cmd==ModuleCommand::RoleLeave&&!(m.supported&(module_cops|module_vip))))return false;
  ModulePacket b{};uint32_t sequence=modules_seq+1;if(!sequence)sequence=1;
  if(!module_request(b,own,sequence,h.epoch,cmd,mask,laps,points))return false;
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  modules_seq=sequence;modules_sent=now;return true;
 }
 // Input is from the guarded native read-only driver proof. The actual
 // native handle is never transmitted. New generations distinguish observed
 // handle/model changes; no new legacy vehicle replication IDs are created.
 bool send_cargo_driver(uint32_t handle,uint32_t model,Clock::time_point now){
  if(!handle||!cargo_model_allowed(model)){handle=0;model=0;}
  if(handle!=cargo_handle_||model!=cargo_model_){cargo_handle_=handle;cargo_model_=model;if(++cargo_generation_==0)++cargo_generation_;}
  const auto h=story(now);const auto m=modules(now);
  if(fd==invalid||!own||!connected(now)||!h.id||h.active||(m.enabled&(module_jobs|module_cargo))!=(module_jobs|module_cargo)||!seq||seq==cargo_sent_seq_||sent==Clock::time_point{}||now<sent||now-sent>=std::chrono::milliseconds(500))return false;
  if(!model&&!cargo_announced_)return false;
  CargoProofPacket b{};if(!cargo_proof_packet(b,own,seq,h.epoch,model,model?cargo_generation_:0))return false;
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  cargo_sent_seq_=seq;cargo_announced_=model!=0;return true;
 }
 // Capability/clear is intentional and recipient-only. A taxi proof
 // may refer only to a LLN3 pose sent in this same game frame (no stale
 // pairing with a different native handle/model). The relay verifies exact seq.
 bool send_taxi_driver(uint32_t handle,uint32_t model,Pose pose,Clock::time_point now){
  if(!handle||model!=model_hash("taxi")||pose.car!=8||!driving(pose)||!valid(pose))handle=0;
  taxi_generation_.observe(handle);
  const auto h=story(now);const auto m=modules(now);
  if(fd==invalid||!own||!connected(now)||!h.id||h.active||!(m.enabled&module_jobs)||!seq||seq==taxi_sent_seq_||sent!=now)return false;
  CargoProofPacket b{};if(!taxi_proof_packet(b,own,seq,h.epoch,handle?model:0,handle?taxi_generation_.generation:0))return false;
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  taxi_sent_seq_=seq;return true;
 }
 uint32_t taxi_generation()const{return taxi_generation_.generation;}
 HumanTaxiWitness human_previous(HumanTaxiWitness scope)const{return scope.scope_equal(human_previous_)?human_previous_:HumanTaxiWitness{};}
 bool send_human_taxi(bool ready,HumanTaxiWitness q,Clock::time_point now){
  const auto h=story(now);const auto m=modules(now);const auto scope=human_taxi_scope(m,own);
  if(!ready||!scope.scope_equal(human_previous_))human_previous_={};
  if(!ready||fd==invalid||!own||!connected(now)||!h.id||h.active||!(m.enabled&module_jobs)||!seq||seq==human_sent_seq_||sent!=now)return false;
  if(q.phase&&!scope.scope_equal(q))return false;
  if(q.phase==1)human_previous_=q;
  if(q.phase==2&&(!scope.scope_equal(human_previous_)||q.seat!=human_previous_.seat||q.seat_map!=human_previous_.seat_map))return false;
  HumanTaxiPacket b{};if(!human_taxi_packet(b,own,seq,h.epoch,q))return false;
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  human_sent_seq_=seq;return true;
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
 bool acl_edit_blocked(Clock::time_point now)const{return acl_write_.blocks(story(now),own);}
 bool acl_retry_available(Clock::time_point now)const{return acl_write_.retryable(host_permissions(now),story(now),own,now);}
 bool send_acl(ACLCommand cmd,Clock::time_point now,uint16_t mask=0,uint64_t target=0){
  const auto h=story(now);const auto a=host_permissions(now);
  if(fd==invalid||!own||!connected(now)||!h.id||(acl_sent!=Clock::time_point{}&&now-acl_sent<std::chrono::milliseconds(100)))return false;
  if(cmd!=ACLCommand::Poll&&(h.id!=own||!a.supported||(mask&~a.supported)||acl_edit_blocked(now)||!ACLWrite::target_present(a,cmd,target)))return false;
  ModulePacket b{};uint32_t sequence=acl_seq+1;if(!sequence)sequence=1;
  if(!acl_request(b,own,sequence,h.epoch,cmd,mask,target))return false;
  // An exact already-observed policy needs no mutation or new revision.
  if(cmd!=ACLCommand::Poll&&ACLWrite::matches(a,cmd,mask,target)){
   acl_write_.begin(h,a.revision,cmd,mask,target,now);acl_write_.result=ACLWriteStatus::Confirmed;return true;
  }
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  acl_seq=sequence;acl_sent=now;if(cmd!=ACLCommand::Poll)acl_write_.begin(h,a.revision,cmd,mask,target,now);return true;
 }
 bool retry_acl(Clock::time_point now){
  const auto h=story(now);
  if(fd==invalid||!own||!connected(now)||!acl_retry_available(now)||(acl_sent!=Clock::time_point{}&&now-acl_sent<std::chrono::milliseconds(100)))return false;
  ModulePacket b{};uint32_t sequence=acl_seq+1;if(!sequence)sequence=1;
  if(!acl_request(b,own,sequence,h.epoch,acl_write_.command,acl_write_.mask,acl_write_.target))return false;
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  acl_seq=sequence;acl_sent=now;acl_write_.retried(now);return true;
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
 std::string peer_nickname(uint64_t id,Clock::time_point now=Clock::now())const{for(const auto& p:peers)if(p.id==id)return fresh_peer_name(p,now);return {};}
 void disconnect(){
#ifdef LLMP_QA_ENTITY_EVIDENCE
  if(own)qa::emit_player(qa_scope(Clock::now()),own,ack_seq,qa::SeatEvent::Disconnect,acknowledged);
#endif
  if(fd!=invalid){
   if(own&&chat_.ever_registered()){
    const auto packet=llmp_chat::make(llmp_chat::Type::Leave,own);
    if(!packet.empty())(void)send(fd,reinterpret_cast<const char*>(packet.data()),static_cast<int>(packet.size()),0);
   }
   close_socket(fd);fd=invalid;
  }
  chat_.reset();social_.reset();
  holding_=held_pose_barrier_valid_=false;lease_seq_=held_pose_barrier_=0;lease_sent_=lease_ack_={};lease_receipts_.clear();
  kicked_=false;kick_pending_={};kick_confirmed_={};kick_sent_=kick_confirmed_at_={};kick_sequence_=0;
  world_hits_.clear();world_hit_receipt_.reset();own=0;seq=ack_seq=world_seq=story_seq=0;sent=attempt=ack=world_sent=nickname_sent=mission_sent=waypoint_sent=environment_sent=environment_requested={};host_environment={};environment_seq=0;environment_nonce_=0;environment_published=false;observed_wanted={};wanted_seq=0;wanted_sent={};wanted_published=false;modules_={};modules_seq=0;modules_sent={};cargo_handle_=cargo_model_=cargo_generation_=cargo_sent_seq_=0;cargo_announced_=false;taxi_generation_.reset();taxi_sent_seq_=0;human_previous_={};human_sent_seq_=0;acl_={};acl_write_={};acl_seq=0;acl_sent={};host_story={};story_samples_={};relay_incarnation_={};host_world_={};host_world_polls_.clear();host_world_cadence_.clear();host_world_regions_={};host_seat_rosters_={};host_seats_out_.clear();host_identity_in_={};host_identity_barrier_={};host_identity_transfers_={};host_identity_transfer_poll_={};host_identity_out_.clear();host_identity_poll_={};vehicle_identity_={};vehicle_identity_asked_={};relay_features_=0;crimes_.clear();crime_receipt_.reset();host_world_receipts_={};host_world_acked_={};host_world_ack_seq_=0;host_cars_={};reset_car_return_scope();snapshot_batch_.clear();snapshot_batch_started_={};snapshot_batch_invalid_=false;ambient_pending_conflicts_.clear();ambient_conflict_overflow_=false;complete_snapshots_={};host_world_bindings_={};host_world_request_=host_world_upload_seq_=0;host_world_polled_=host_world_uploaded_={};host_mission_candidate={};result_candidate_witness={};mission_seq=0;host_mission_cue={};cue_seq=0;cue_sent={};host_waypoint={};waypoint_age_request={};waypoint_seq=0;host_route={};route_age_request={};route_seq=0;route_sent={};host_coordinates={};coordinate_age_request={};coordinate_seq=0;coordinate_sent={};host_checkpoints={};checkpoint_age_request={};checkpoint_seq=0;checkpoint_sent={};host_result={};result_sent={};verified_result_epoch_sent_=verified_result_seq_sent_=0;host_actors={};actor_age_request={};actors_sent={};actors_seq=0;reset_hits();host_scene_camera={};scene_camera_age_request={};scene_camera_seq=0;scene_camera_sent={};peers={};world_map.clear();snapshot_window={};parked_appearance_cap_seen={};parked_appearance_cap_batch=false;world_entities.clear();local_tracks.clear();local_entity_sequence=1;acknowledged={};acknowledged_ride_={};acknowledged_at=seat_revoked_at={};history={};rtt=-1;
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
#ifdef SO_NOSIGPIPE
  {const int on=1;(void)setsockopt(s,SOL_SOCKET,SO_NOSIGPIPE,&on,sizeof(on));}
#endif
  if(!nonblocking(s)||connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))!=0){close_socket(s);return false;}
  try {std::random_device r;own=(uint64_t(r())<<32)|r();}catch(...){close_socket(s);return false;}if(!own)own=1;
  fd=s;return true;
 }
 bool connected(Clock::time_point now)const{const auto last=std::max(ack,lease_ack_);return last!=Clock::time_point{}&&now>=last&&now-last<std::chrono::seconds(3);}
 // False: behave as a client from before LLV2 (compatibility tests).
 bool negotiate_extensions=true;
 // The negotiated pose format remains valid for this connection/incarnation.
 // A missing feature heartbeat must not erase the identity of a moving car.
 bool vehicle_identity_ready(Clock::time_point now)const{return connected(now)&&vehicle_identity_!=Clock::time_point{}&&now>=vehicle_identity_;}
 HostWorldObservation host_world_status(Clock::time_point now=Clock::now())const{return connected(now)&&host_world_scope(host_world_,story(now),own,relay_incarnation_.value(),now)?host_world_:HostWorldObservation{};}
 // A relay without this feature would refuse the whole cut over one police car.
 bool relay_shares_emergency_vehicles(Clock::time_point now)const{return vehicle_identity_ready(now)&&(relay_features_&1u);}
 // Host: occupants of the vehicles in the cut sent next, and only in that one.
 void host_seats(std::vector<HostSeat> seats){host_seats_out_=std::move(seats);}
 bool host_identity_supported(Clock::time_point now)const{return !holding_&&vehicle_identity_ready(now)&&(relay_features_&4u);}
 bool host_identity_transfer_supported(Clock::time_point now)const{return host_identity_supported(now)&&(relay_features_&8u)&&host_car_return_capable(now);}
 // Both parties must explicitly poll before the existing LLV3 request. The
 // relay binds the old canonical token at that accepted claim, never retroactively.
 void poll_host_identity_transfer(Clock::time_point now){const auto h=story(now);if(!host_identity_transfer_supported(now)||!h.id||!h.epoch||fd==invalid||(host_identity_transfer_poll_!=Clock::time_point{}&&now>=host_identity_transfer_poll_&&now-host_identity_transfer_poll_<std::chrono::milliseconds(120)))return;if(!++host_identity_transfer_nonce_)++host_identity_transfer_nonce_;std::array<uint8_t,40>b{};std::memcpy(b.data(),"LLW3TXQ0",8);put64(b.data()+8,own);put64(b.data()+16,relay_incarnation_.value());put64(b.data()+24,h.id);host_world_put32(b.data()+32,h.epoch);host_world_put32(b.data()+36,host_identity_transfer_nonce_);if(send(fd,reinterpret_cast<const char*>(b.data()),int(b.size()),0)==int(b.size()))host_identity_transfer_poll_=now;}
 std::optional<HostIdentityTransferReceipt> host_identity_transfer(uint64_t guest,uint64_t old_id,uint32_t claim,Clock::time_point now)const{const auto h=story(now);if(!host_identity_transfer_supported(now)||!guest||!old_id||!claim||(own==guest&&(!return_out_.return_capable||return_out_.seq!=claim||return_out_.entity!=old_id)))return {};for(const auto& q:host_identity_transfers_)if(q.guest==guest&&q.old_id==old_id&&q.claim==claim&&q.inc==relay_incarnation_.value()&&q.host==h.id&&q.epoch==h.epoch&&q.seen!=Clock::time_point{}&&now>=q.seen&&now-q.seen<=std::chrono::milliseconds(600))return q;return {};}

 void host_identity(std::vector<HostIdentityRow> rows){host_identity_out_=std::move(rows);}
 // Explicit read-only query; old clients never request this optional lane.
 void poll_host_identity(Clock::time_point now){const auto h=story(now);if(!host_identity_supported(now)||!h.id||h.id==own||h.active||fd==invalid||(host_identity_poll_!=Clock::time_point{}&&now>=host_identity_poll_&&now-host_identity_poll_<std::chrono::milliseconds(100)))return;std::array<uint8_t,24>b{};std::memcpy(b.data(),"LLW3IDQ0",8);put64(b.data()+8,own);put64(b.data()+16,relay_incarnation_.value());if(send(fd,reinterpret_cast<const char*>(b.data()),int(b.size()),0)==int(b.size()))host_identity_poll_=now;}
 // Only current bound membership, with independently validated seat evidence.
 // No native action or population/ownership authority is granted here.
 std::optional<HostIdentityProjection> host_identity_projection(Clock::time_point now)const{
  const auto o=host_world_status(now);const auto h=story(now);const auto& r=host_identity_in_;if(!host_identity_supported(now)||!o.observation||h.active||h.id==own||r.inc!=o.incarnation||r.host!=o.host||r.epoch!=o.epoch||r.commit!=o.committed||!r.complete()||r.seen==Clock::time_point{}||now<r.seen||now-r.seen>std::chrono::milliseconds(600))return {};
  const auto& barrier=host_identity_barrier_;if(barrier.commit&&barrier.incarnation==o.incarnation&&barrier.host==o.host&&barrier.epoch==o.epoch&&int32_t(o.committed-barrier.commit)<=0)return {};
  const auto b=newest_bound_snapshot(o,now);if(!b.first||b.second->commit!=o.committed)return {};std::vector<HostIdentityRow> out;std::unordered_set<uint64_t> present;
  for(const auto& part:r.parts)for(const auto& row:part){if(!std::binary_search(b.second->ids.begin(),b.second->ids.end(),row.projection))continue;if(ambient_pending_conflict(row.projection))return {};const auto& e=b.first->records.at(row.projection);if(row.serial){const auto s=host_seat(row.projection,row.seat,now);if(!s||s->serial!=row.serial||s->model!=row.model)return {};}else{if(e.kind!=row.kind||e.model!=row.model||e.op==WorldDespawn)return {};present.insert(row.projection);}out.push_back(row);}
  if(present.size()!=b.second->ids.size())return {};
  return HostIdentityProjection{o.incarnation,o.host,o.epoch,o.committed,std::move(out)};
 }
 // Guest: nullopt = this current cut has no proven seat observation. Missing is not empty.
 std::optional<HostSeat> host_seat(uint64_t vehicle,uint8_t seat,Clock::time_point now=Clock::now())const{
  const auto s=host_seat_record_of(vehicle,seat,now);return s&&seat<=8&&s->state==host_seat_person?s:std::nullopt;
 }
 std::optional<HostSeat> host_seat_record_of(uint64_t vehicle,uint8_t seat,Clock::time_point now)const{
  const auto o=host_world_status(now);if(ambient_pending_conflict(vehicle)||!vehicle||(seat>8&&seat!=host_seat_all_passengers)||!own||!o.observation||!o.incarnation||!o.host||o.host==own)return std::nullopt;
  const auto bound=newest_bound_snapshot(o,now);if(!bound.first||bound.second->commit!=o.committed||!std::binary_search(bound.second->ids.begin(),bound.second->ids.end(),vehicle))return std::nullopt;
  const auto& e=bound.first->records.at(vehicle);const auto it=world_map.find(vehicle);
  if(!moving_traffic_record(e)||e.owner!=o.host||e.op==WorldDespawn||it==world_map.end())return std::nullopt;
  const auto& current=it->second;if(current.owner!=e.owner||current.kind!=e.kind||current.model!=e.model||current.flags!=e.flags||current.op!=e.op||current.x!=e.x||current.y!=e.y||current.z!=e.z||current.heading!=e.heading)return std::nullopt;
  const auto& roster=host_seat_rosters_[o.committed%host_seat_rosters_.size()];
  if(!roster.complete()||roster.commit!=o.committed||roster.inc!=o.incarnation||roster.host!=o.host||roster.epoch!=o.epoch||roster.seen==Clock::time_point{}||now<roster.seen||now-roster.seen>std::chrono::seconds(1))return std::nullopt;
  for(const auto& part:roster.parts)for(const auto& s:part)if(s.vehicle==vehicle&&s.seat==seat)return s;
  return std::nullopt;
 }
 // Guest, passenger seats 1..8. nullopt = not known in this current cut. An
 // answer without a serial is either a withheld seat (state 1) or one proven
 // empty, which needs the host's statement that it read the whole vehicle.
 std::optional<HostSeat> host_passenger(uint64_t vehicle,uint8_t seat,Clock::time_point now=Clock::now())const{
  if(!seat||seat>8)return std::nullopt;
  const auto all=host_seat_record_of(vehicle,host_seat_all_passengers,now);if(!all||all->state!=host_seat_complete)return std::nullopt;
  const auto s=host_seat_record_of(vehicle,seat,now);if(!s)return HostSeat{vehicle,0,0,seat};
  return s->state==host_seat_unknown?std::nullopt:s;
 }
 // Deliberately not invoked by legacy local scanners. A platform adapter must
 // supply a complete, verified host observation rather than infer it from flags.
 bool send_host_world(uint16_t flags,const std::vector<WorldEntity>& records,Clock::time_point now=Clock::now(),const HostWorldRegion& region={}){
  auto identity_rows=std::move(host_identity_out_);host_identity_out_.clear();
  const auto h=story(now);const auto inc=relay_incarnation_.value();if(!connected(now)||fd==invalid||!inc||host_world_status(now).incarnation!=inc||h.id!=own||h.active||!h.epoch||(host_world_uploaded_!=Clock::time_point{}&&(now<host_world_uploaded_||now-host_world_uploaded_<std::chrono::milliseconds(100))))return false;
  const bool vitality=std::any_of(records.begin(),records.end(),tagged_ped_vitality_source);if(vitality&&!host_world_status(now).vitality)return false;
  auto batch=host_world_upload(own,inc,h.epoch,host_world_upload_seq_+1,flags,records,vitality);if(batch.empty())return false;++host_world_upload_seq_;host_world_uploaded_=now;bool ok=true;
  if(vehicle_identity_ready(now))for(const auto& b:host_seat_upload(own,inc,h.epoch,host_world_upload_seq_,host_seats_out_))(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);
  host_seats_out_.clear();
  if(host_identity_supported(now))for(const auto& b:host_identity_upload(own,inc,h.epoch,host_world_upload_seq_,identity_rows))(void)send(fd,reinterpret_cast<const char*>(b.data()),int(b.size()),0);
  host_identity_out_.clear();
  if(flags&&valid_host_world_region(region)){const auto g=host_world_region_up(own,inc,h.epoch,host_world_upload_seq_,flags,region);(void)send(fd,reinterpret_cast<const char*>(g.data()),static_cast<int>(g.size()),0);}
  for(const auto& b:batch)if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))ok=false;
  if(ok&&host_car_return_capable(now)){auto& proof=return_uploads_[host_world_upload_seq_%return_uploads_.size()];proof={inc,h.epoch,host_world_upload_seq_,now,{}};for(const auto& e:records)if(e.kind==WorldVehicle&&!e.flags&&e.op==WorldSpawn)proof.parked.push_back(e);}return ok;
 }
private:
 std::pair<const CompleteSnapshot*,const HostWorldBinding*> newest_bound_snapshot(const HostWorldObservation& o,Clock::time_point now)const{
  std::pair<const CompleteSnapshot*,const HostWorldBinding*> best{};
  for(const auto& c:complete_snapshots_){
   if(!c.seq)continue;
   const auto& bi=host_world_bindings_[c.seq%host_world_bindings_.size()];
   if(bi.snapshot!=c.seq||bi.host!=o.host||bi.epoch!=o.epoch||bi.inc!=o.incarnation||bi.seen==Clock::time_point{}||now<bi.seen||now-bi.seen>std::chrono::seconds(1))continue;
   if(!std::all_of(bi.ids.begin(),bi.ids.end(),[&](uint64_t id){const auto it=c.records.find(id);return it!=c.records.end()&&it->second.owner==o.host&&it->second.op!=WorldDespawn;}))continue;
   if(!best.first||int32_t(c.seq-best.first->seq)>0)best={&c,&bi};
  }
  return best;
 }
 // A conflicting partial record cannot be reconciled by raw LLW1 bytes
 // alone. Require a complete matching snapshot AND a relay binding no
 // older than the conflict, in the same live authority scope. Reconcile
 // after the full receive pass to tolerate either binding/chunk ordering.
 void reconcile_ambient_conflicts(Clock::time_point now){
  if(ambient_pending_conflicts_.empty()||ambient_conflict_overflow_)return;
  const auto o=host_world_status(now);const auto h=story(now);
  if(!own||!o.observation||!o.incarnation||!o.host||o.host==own||h.id!=o.host||h.active||!o.age_verified||now<o.seen||std::chrono::ceil<std::chrono::milliseconds>(now-o.seen).count()+o.age_ms>=600)return;
  const auto best=newest_bound_snapshot(o,now);if(!best.first||best.second->commit!=o.committed)return;
  std::erase_if(ambient_pending_conflicts_,[&](const AmbientConflict& conflict){
   const bool same_scope=conflict.inc==o.incarnation&&conflict.host==o.host&&conflict.epoch==o.epoch;
   const auto advance=int32_t(best.first->seq-conflict.snapshot);
   // Unknown or changed scope cannot use even the same snapshot number.
   // A strictly newer, independently bound cut of the current epoch may
   // establish a new observation; old adapter scope witnesses stay retired.
   if(advance<0||(!same_scope&&advance==0))return false;
   if(!std::binary_search(best.second->ids.begin(),best.second->ids.end(),conflict.id))return false;
   const auto received=best.first->records.find(conflict.id);const auto cached=world_map.find(conflict.id);
   if(received==best.first->records.end()||cached==world_map.end()||!ambient_snapshot_record(received->second))return false;
   std::array<uint8_t,world_record_size> a{},b{};encode_world_record(a.data(),received->second);encode_world_record(b.data(),cached->second);
   return a==b&&remote_pose_fresh(cached->second.seen,now);
  });
 }
public:
 // Read-only roster diagnostic (not a visual/seat/coverage authority).
 // A complete binding can arrive before the next status poll; show the
 // newer roster in that case, never the older roster after a newer commit
 // is known. Native adapter movement uses host_ped/vehicle_visual_source,
 // and population clearance uses host_world_coverage, not this function.
 std::optional<std::vector<uint64_t>> host_world_members(Clock::time_point now=Clock::now())const{
  const auto o=host_world_status(now);const auto h=story(now);
  if(!own||!o.observation||!o.incarnation||!o.host||o.host==own||h.id!=o.host||h.active)return std::nullopt;
  const auto best=newest_bound_snapshot(o,now);if(!best.first||int32_t(best.second->commit-o.committed)<0)return std::nullopt;
  return best.second->ids;
 }
 // The same server-owned age proof is useful for visual movement too. No
 // health option is enabled: just reuse the existing QRY2 status format.
 AmbientPedSource host_ped_visual_source(Clock::time_point now)const{
  const auto o=host_world_status(now);const auto h=story(now);AmbientPedSource source{own,relay_incarnation_.value(),h.id,h.epoch};
  if(!source.scope()||h.id==own||h.active||!o.observation||!(o.flags&host_world_peds)||!o.age_verified||now<o.seen||std::chrono::ceil<std::chrono::milliseconds>(now-o.seen).count()+o.age_ms>=600)return source;
  const auto best=newest_bound_snapshot(o,now);if(!best.first||best.second->commit!=o.committed)return source;
  source.members=best.second->ids;
  for(const auto id:*source.members){const auto& expected=best.first->records.at(id);const auto found=world_map.find(id);if(ambient_pending_conflict(id)||expected.kind!=WorldPed||expected.flags!=world_host_visual_ped||found==world_map.end())continue;
   std::array<uint8_t,world_record_size> a{},b{};encode_world_record(a.data(),expected);encode_world_record(b.data(),found->second);
   if(a==b&&remote_pose_fresh(found->second.seen,now))source.current.push_back(id);
  }
  return source;
 }
 AmbientVehicleSource host_vehicle_visual_source(Clock::time_point now)const{
  const auto o=host_world_status(now);const auto h=story(now);AmbientVehicleSource source{own,relay_incarnation_.value(),h.id,h.epoch};
  if(!source.scope()||h.id==own||h.active||!o.observation||!(o.flags&host_world_vehicles)||!o.age_verified||now<o.seen||std::chrono::ceil<std::chrono::milliseconds>(now-o.seen).count()+o.age_ms>=600)return source;
  const auto best=newest_bound_snapshot(o,now);if(!best.first||best.second->commit!=o.committed)return source;
  source.members=best.second->ids;
  for(const auto id:*source.members){const auto& expected=best.first->records.at(id);const auto found=world_map.find(id);if(ambient_pending_conflict(id)||expected.kind!=WorldVehicle||found==world_map.end())continue;
   std::array<uint8_t,world_record_size> a{},b{};encode_world_record(a.data(),expected);encode_world_record(b.data(),found->second);
   if(a==b&&remote_pose_fresh(found->second.seen,now))source.current.push_back(id);
  }
  return source;
 }
 // Source-age-corrected alive vitality from the exact complete current cut.
 std::optional<uint16_t> host_ped_health(uint64_t id,uint32_t model,Clock::time_point now)const{
  const auto o=host_world_status(now);const auto h=story(now);
  if(ambient_pending_conflict(id)||!host_ped_vitality_enabled()||!o.vitality||!o.age_verified||!o.observation||!o.host||o.host==own||h.active||h.id!=o.host||now<o.seen||std::chrono::ceil<std::chrono::milliseconds>(now-o.seen).count()+o.age_ms>=600)return {};
  const auto best=newest_bound_snapshot(o,now);if(!best.first||best.second->commit!=o.committed||!std::binary_search(best.second->ids.begin(),best.second->ids.end(),id))return {};
  const auto& e=best.first->records.at(id);const auto it=world_map.find(id);
  if(e.kind!=WorldPed||e.flags!=world_host_visual_ped||e.owner!=o.host||e.model!=model||e.op==WorldDespawn||e.state!=ped_vitality_alive_relay||!e.health||e.animation||e.target||it==world_map.end())return {};
  const auto& current=it->second;if(current.kind!=e.kind||current.owner!=e.owner||current.model!=e.model||current.flags!=e.flags||current.op!=e.op||current.state!=e.state||current.health!=e.health||current.x!=e.x||current.y!=e.y||current.z!=e.z)return {};
  return e.health;
 }
 // Guest: the same cut with its records and region, but only while no newer
 // cut is known to exist and both categories were observed. Nothing otherwise.
 std::optional<HostWorldCoverage> host_world_coverage(Clock::time_point now=Clock::now())const{
  const auto o=host_world_status(now);const auto h=story(now);
  if(!own||!o.observation||!o.incarnation||!o.host||o.host==own||h.id!=o.host||h.active||o.flags!=host_world_all)return std::nullopt;
  const auto best=newest_bound_snapshot(o,now);if(!best.first||o.committed!=best.second->commit||std::any_of(best.second->ids.begin(),best.second->ids.end(),[&](uint64_t id){return ambient_pending_conflict(id);}))return std::nullopt;
  const auto& r=host_world_regions_[best.second->commit%host_world_regions_.size()];
  if(r.commit!=best.second->commit||r.inc!=o.incarnation||r.host!=o.host||r.epoch!=o.epoch||r.flags!=host_world_all||r.seen==Clock::time_point{}||now<r.seen||now-r.seen>std::chrono::seconds(1))return std::nullopt;
  HostWorldCoverage c{r.commit,r.flags,r,{}};c.records.reserve(best.second->ids.size());
  for(uint64_t id:best.second->ids)c.records.push_back(best.first->records.at(id));return c;
 }
 // Guest: acknowledge the newest complete snapshot that has a binding for this
 // host/epoch/relay and holds every bound record. applied: the records the
 // replicas were verified at in the latest tick; only those equal to that
 // snapshot's record of the same ID are listed. Never stamps a newer commit.
 bool send_host_world_receipt(const std::vector<WorldEntity>& applied,Clock::time_point now=Clock::now()){
  const auto o=host_world_status(now);const auto h=story(now);
  if(fd==invalid||!own||!o.incarnation||!o.host||o.host==own||h.id!=o.host||h.active||
     (host_world_acked_!=Clock::time_point{}&&now>=host_world_acked_&&now-host_world_acked_<std::chrono::milliseconds(500)))return false;
  const auto newest=newest_bound_snapshot(o,now);const auto* best=newest.first;const auto* bound=newest.second;
  if(!best)return false;
  std::vector<uint64_t> ids;
  for(const auto& e:applied){
   if(ambient_pending_conflict(e.id)||!std::binary_search(bound->ids.begin(),bound->ids.end(),e.id))continue;
   const auto& r=best->records.at(e.id);
   if(r.model==e.model&&r.kind==e.kind&&r.x==e.x&&r.y==e.y&&r.z==e.z)ids.push_back(e.id);
  }
  std::sort(ids.begin(),ids.end());ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
  if(!++host_world_ack_seq_)++host_world_ack_seq_; // fresh per send; the relay refuses replays
  const auto b=host_world_ack(own,o.incarnation,o.host,o.epoch,host_world_ack_seq_,best->seq,bound->commit,ids,uint16_t(bound->ids.size()));if(b.empty())return false;
  if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)!=static_cast<int>(b.size()))return false;
  host_world_acked_=now;
#ifdef LLMP_QA_ENTITY_EVIDENCE
  // Existing ACK was sent successfully; these are its exact bound snapshot IDs.
  qa::emit_receipt({o.incarnation,o.host,o.epoch,bound->commit},best->seq,host_world_ack_seq_,bound->ids,ids,now);
#endif
  return true;
 }
 // Host: fresh receipts for its own current epoch, else empty.
 std::vector<HostWorldReceipt> host_world_receipts(Clock::time_point now=Clock::now())const{
  const auto h=story(now);const auto& r=host_world_receipts_;
  if(!connected(now)||h.id!=own||h.active||r.epoch!=h.epoch||!r.incarnation||r.incarnation!=relay_incarnation_.value()||r.seen==Clock::time_point{}||now<r.seen||now-r.seen>std::chrono::milliseconds(600))return {};
  // Only fresh receipts naming a recent commit of our current status; each
  // keeps its own commit (older than current is labelled by that field).
  const auto o=host_world_status(now);std::vector<HostWorldReceipt> out;
  for(const auto& g:r.guests)if(g.age_ms<=1000&&o.observation&&int32_t(o.committed-g.committed)>=0&&int32_t(o.committed-g.committed)<8)out.push_back(g);
  return out;
 }
 uint32_t host_world_upload_sequence()const{return host_world_upload_seq_;}
 // Guest side of LLV1. The sequence never restarts while the process lives.
 uint32_t next_host_car_seq(){if(!++host_car_seq_)++host_car_seq_;return host_car_seq_;}
 bool host_car_return_capable(Clock::time_point now=Clock::now())const{const auto h=story(now);return negotiate_extensions&&host_car_return_opted_in()&&vehicle_identity_ready(now)&&!h.active&&return_caps_.recipient==own&&return_caps_.inc==relay_incarnation_.value()&&return_caps_.host==h.id&&return_caps_.epoch==h.epoch&&return_caps_.flags==3&&return_caps_.seen!=Clock::time_point{}&&now>=return_caps_.seen&&now-return_caps_.seen<=std::chrono::milliseconds(1500);}
 bool send_host_car(uint64_t entity,uint32_t sequence,uint8_t op,Clock::time_point now=Clock::now(),bool return_capable=false){
  const auto h=story(now);const auto inc=relay_incarnation_.value();
  if(!connected(now)||fd==invalid||!own||!inc||!h.id||h.id==own||h.active||!h.epoch||!entity||!sequence)return false;
  if(return_capable&&!host_car_return_capable(now))return false;
  const HostCarClaim c{inc,h.id,own,h.epoch,sequence,entity,host_car_pending,now,return_capable};
  if(return_out_.seq&&return_out_.inc==inc&&return_out_.host==h.id&&return_out_.epoch==h.epoch){if(int32_t(sequence-return_out_.seq)<0||(sequence==return_out_.seq&&(return_out_.entity!=entity||return_out_.return_capable!=return_capable)))return false;}
  if(sequence!=return_out_.seq||return_out_.inc!=inc||return_out_.host!=h.id||return_out_.epoch!=h.epoch){return_out_=c;return_binding_={};return_disposition_={};return_disposition_at_=return_ack_sent_={};}
  const auto b=host_car_packet(return_capable?"LLV3RQ00":"LLV1RQ00",c,op);
  return send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size());
 }
 // 0: no current answer for exactly this request.
 uint8_t host_car_answer(uint64_t entity,uint32_t sequence,Clock::time_point now=Clock::now(),bool return_capable=false)const{
  const auto h=story(now);if(return_capable&&!host_car_return_capable(now))return 0;
  for(const auto& c:host_cars_)if(own&&c.guest==own&&c.entity==entity&&c.seq==sequence&&c.return_capable==return_capable&&(!return_capable||(c.inc==relay_incarnation_.value()&&c.host==h.id&&c.epoch==h.epoch))&&now>=c.seen&&now-c.seen<=std::chrono::milliseconds(1500))return c.state;
  return 0;
 }
 // Host side: every guest's newest claim, fresh ones only.
 std::vector<HostCarClaim> host_car_requests(Clock::time_point now=Clock::now())const{
  std::vector<HostCarClaim> v;const auto h=story(now);if(!connected(now)||!own||h.id!=own||h.active)return v;
  for(const auto& c:host_cars_)if(c.guest&&c.host==own&&c.epoch==h.epoch&&(!c.return_capable||(c.inc==relay_incarnation_.value()&&host_car_return_capable(now)))&&now>=c.seen&&now-c.seen<=std::chrono::milliseconds(600))v.push_back(c);
  return v;
 }
 bool send_host_car_decision(const HostCarClaim& c,uint8_t op){
  if(fd==invalid||c.host!=own||(c.return_capable&&(!host_car_return_capable(Clock::now())||c.inc!=relay_incarnation_.value()||c.epoch!=story(Clock::now()).epoch)))return false;const auto b=host_car_packet(c.return_capable?"LLV3GR00":"LLV1GR00",c,op);
  return send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size());
 }
 bool send_host_car_return(const HostCarReturnBinding& b,Clock::time_point now=Clock::now()){
  if(fd==invalid||!valid_car_return(b)||!return_scope(b,now)||b.host!=own||std::none_of(host_cars_.begin(),host_cars_.end(),[&](const HostCarClaim& c){return c.return_capable&&c.inc==b.inc&&c.host==b.host&&c.guest==b.guest&&c.epoch==b.epoch&&c.seq==b.seq&&c.entity==b.old_id&&(c.state==host_car_returning||c.state==host_car_bound)&&now>=c.seen&&now-c.seen<=std::chrono::milliseconds(600);}))return false;
  const auto o=host_world_status(now);if(!o.age_verified||!o.observation||o.committed!=b.cut||now-o.seen+std::chrono::milliseconds(o.age_ms)>std::chrono::milliseconds(600))return false;
  const auto& proof=return_uploads_[b.cut%return_uploads_.size()];if(proof.inc!=b.inc||proof.epoch!=b.epoch||proof.cut!=b.cut||now<proof.at||now-proof.at>std::chrono::milliseconds(600)||std::none_of(proof.parked.begin(),proof.parked.end(),[&](const WorldEntity& e){return e.id==b.new_id&&e.owner==b.host&&e.model==b.model;}))return false;
  const auto packet=host_car_return_map(b);return send(fd,reinterpret_cast<const char*>(packet.data()),static_cast<int>(packet.size()),0)==static_cast<int>(packet.size());
 }
 std::optional<HostCarReturnBinding> host_car_return_binding(uint64_t old_id,uint32_t sequence,Clock::time_point now=Clock::now())const{
  const auto& b=return_binding_;if(std::none_of(host_cars_.begin(),host_cars_.end(),[&](const HostCarClaim& c){return c.return_capable&&c.guest==own&&c.inc==b.inc&&c.host==b.host&&c.epoch==b.epoch&&c.seq==b.seq&&c.entity==b.old_id&&(c.state==host_car_returning||c.state==host_car_bound)&&now>=c.seen&&now-c.seen<=std::chrono::milliseconds(600);}))return std::nullopt;if(b.guest!=own||b.old_id!=old_id||b.seq!=sequence||b.state!=host_car_bound||!return_scope(b,now)||!fresh_car_return(b,now)||return_disposition_.seq)return std::nullopt;return b;
 }
 std::optional<WorldEntity> host_car_return_record(const HostCarReturnBinding& b,Clock::time_point now=Clock::now())const{
  const auto current=host_car_return_binding(b.old_id,b.seq,now);if(ambient_pending_conflict(b.new_id)||!current||!same_car_return(*current,b)||current->cut!=b.cut)return std::nullopt;
  const auto o=host_world_status(now);if(!o.age_verified||!o.observation||o.committed!=b.cut||now-o.seen+std::chrono::milliseconds(o.age_ms)>std::chrono::milliseconds(600))return std::nullopt;
  const auto best=newest_bound_snapshot(o,now);if(!best.first||best.second->commit!=b.cut||!std::binary_search(best.second->ids.begin(),best.second->ids.end(),b.new_id)||std::binary_search(best.second->ids.begin(),best.second->ids.end(),b.old_id))return std::nullopt;
  const auto& e=best.first->records.at(b.new_id);const auto it=world_map.find(b.new_id);if(e.owner!=b.host||e.kind!=WorldVehicle||e.flags||e.model!=b.model||e.op==WorldDespawn||!valid_world(e)||it==world_map.end())return std::nullopt;
  const auto& r=it->second;if(r.owner!=e.owner||r.kind!=e.kind||r.flags!=e.flags||r.model!=e.model||r.op!=e.op||r.x!=e.x||r.y!=e.y||r.z!=e.z||r.heading!=e.heading)return std::nullopt;return e;
 }
 bool acknowledge_host_car_return(const HostCarReturnBinding& b,bool applied,Clock::time_point now=Clock::now()){
  const auto state=applied?host_car_applied:host_car_failed;
  if(return_disposition_.seq){if(!same_car_return(return_disposition_,b)||return_disposition_.cut!=b.cut||return_disposition_.state!=state||now<return_disposition_at_||now-return_disposition_at_>std::chrono::seconds(1))return false;return send_return_ack(return_disposition_,now);}
  const auto current=host_car_return_binding(b.old_id,b.seq,now);if(!current||!same_car_return(*current,b)||current->cut!=b.cut||(applied&&!host_car_return_record(b,now)))return false;
  // Retire locally before the first send: packet loss cannot reapply native work.
  return_disposition_=b;return_disposition_.state=state;return_disposition_at_=now;return send_return_ack(return_disposition_,now);
 }
 bool parked_appearance_capable(Clock::time_point now)const{return connected(now)&&parked_appearance_cap_seen!=Clock::time_point{}&&now>=parked_appearance_cap_seen&&now-parked_appearance_cap_seen<=std::chrono::milliseconds(600);}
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
 // A fresh network ID not bound to any local handle (LLW2 host cuts). Shares
 // the monotonic serial with track_local_entity, so neither reuses the other's.
 uint64_t reserve_entity_id(){
  if(!own)return 0;
  for(;;){uint32_t serial=local_entity_sequence++;if(!serial)continue;const uint64_t id=(own&0xffffffff00000000ull)|serial;if(id!=own)return id;}
 }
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
  for(auto e:records)if(e.owner==own&&valid_world(e)){
   prepare_parked_appearance_upload(e,parked_appearance_capable(now),now);
   validRecords.push_back(e);
  }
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
 // Held membership is distinct from a real position or seat observation.
 // Older relays ignore this packet and expire the session; no fake pose fallback.
 void keep_alive(std::optional<bool> mission,uint8_t candidate,Clock::time_point now){
  if(fd==invalid||!own||kicked_)return;
  // A queued receipt can still be fresh by its send time even when the last
  // processed ACK has expired. Inspect it before deciding the link is lost.
  if(!connected(now)&&!(holding_&&lease_receipts_.pending(own,relay_incarnation_.value(),seq,now)))return;
  observe_mission_participation(false,now);if(!holding_){
#ifdef LLMP_QA_ENTITY_EVIDENCE
   qa::emit_player(qa_scope(now),own,ack_seq,qa::SeatEvent::Held,acknowledged);
#endif
   held_pose_barrier_valid_=true;held_pose_barrier_=seq;acknowledged_ride_={};acknowledged_at=seat_revoked_at={};const auto o=host_world_status(now);if(o.observation)host_identity_barrier_={o.incarnation,o.host,o.epoch,o.committed,{}};host_identity_in_={};host_identity_transfers_={};host_identity_out_.clear();}holding_=true;
  tick({std::nanf(""),0,0,0},now);
  if(fd==invalid||!own||kicked_||!connected(now))return;
  const auto inc=relay_incarnation_.value();
  if(inc&&(lease_sent_==Clock::time_point{}||now-lease_sent_>=std::chrono::milliseconds(250))){
   std::array<uint8_t,32> b{};std::memcpy(b.data(),"LLN3KU00",8);put64(b.data()+8,own);put64(b.data()+16,inc);actor_put32(b.data()+24,seq);if(++lease_seq_==0)++lease_seq_;actor_put32(b.data()+28,lease_seq_);
   if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))lease_receipts_.record(own,inc,seq,lease_seq_,now);
   lease_sent_=now;
  }
  if(mission){send_story_sample(*mission,now);send_mission_candidate(*mission?candidate:0,now);}
 }
 void tick(Pose p,Clock::time_point now=Clock::now(),const char* host=nullptr,unsigned explicit_port=0){
  using namespace std::chrono;
  if(kicked_)return;
  const bool held_poll=holding_&&!valid(p);
  if(valid(p)){holding_=false;lease_receipts_.clear();lease_sent_={};}
  chat_.expire(now);social_.expire(now);
  restrict_mission_actor_candidate(host_actors,story(now),host_mission_candidate,now);
  for(auto& q:peers)if(q.id&&now-q.seen>seconds(3))q={};
  for(auto it=world_map.begin();it!=world_map.end();){if(now-it->second.seen>seconds(3))it=world_map.erase(it);else ++it;}
  std::erase_if(ambient_pending_conflicts_,[&](const AmbientConflict& c){return world_map.find(c.id)==world_map.end();});
  if(ambient_conflict_overflow_&&std::none_of(world_map.begin(),world_map.end(),[](const auto& pair){return ambient_snapshot_record(pair.second);}))ambient_conflict_overflow_=false;
  world_entities.clear();world_entities.reserve(world_map.size());for(const auto& kv:world_map)world_entities.push_back(kv.second);
  // A relay may have restarted and lost its sequence state. Discard the
  // old receive queue and use a new peer identity upon transport timeout.
  if (ack != Clock::time_point{} && !connected(now) && !held_poll) disconnect();
  if(fd==invalid){if(held_poll)return;if(attempt!=Clock::time_point{}&&now-attempt<seconds(2))return;attempt=now;unsigned port=explicit_port?explicit_port:27890;const char* s=std::getenv("LLMP_NATIVE_PORT");if(!explicit_port&&s&&*s){char* end=nullptr;auto v=std::strtoul(s,&end,10);if(*end||v<1024||v>65535)return;port=unsigned(v);}if(!open(host?host:std::getenv("LLMP_NATIVE_HOST"),port))return;}
  if(valid(p)&&(sent==Clock::time_point{}||now-sent>=milliseconds(50))){const auto legacy=packet(own,++seq,p);
   const bool named=vehicle_identity_ready(now);std::array<uint8_t,identified_pose_size> b{};std::copy(legacy.begin(),legacy.end(),b.begin());
   if(named){std::memcpy(b.data(),"LLN3UP01",8);host_world_put32(b.data()+legacy.size(),p.car?p.vehicle:0);}
   const auto size=static_cast<int>(named?b.size():legacy.size());
#ifdef LLMP_QA_ENTITY_EVIDENCE
   if(send(fd,reinterpret_cast<const char*>(b.data()),size,0)==size){const auto qa_sent_scope=qa_scope(now);history[seq%history.size()]={seq,now,named&&p.seat&&p.vehicle?p:Pose{},qa::foot_tuple(p),qa_sent_scope};
    if(named&&qa::named_claim(p))qa::emit_player(qa_sent_scope,own,seq,qa::SeatEvent::ClaimSent,p);
    else if(qa::foot_tuple(p))qa::emit_player(qa_sent_scope,own,seq,qa::SeatEvent::OnFootSent,p);
   }
#else
   if(send(fd,reinterpret_cast<const char*>(b.data()),size,0)==size)history[seq%history.size()]={seq,now,named&&p.seat&&p.vehicle?p:Pose{}};
#endif
   sent=now;}
  if(!holding_){
  // Only an acknowledged LLN3 gameplay identity may negotiate chat. This
  // is the same connected UDP socket, never a second endpoint or recipient.
  if(own&&connected(now))social_.observe(own);
  if(own&&connected(now)&&chat_.registration_due(now)){
   chat_.register_attempt(now);const auto packet=llmp_chat::make(llmp_chat::Type::Register,own);
   if(!packet.empty())(void)send(fd,reinterpret_cast<const char*>(packet.data()),static_cast<int>(packet.size()),0);
  }
  if(connected(now)&&(nickname_sent==Clock::time_point{}||now-nickname_sent>=seconds(1))){auto b=nickname_packet(own,nickname_);(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);nickname_sent=now;}
  if(negotiate_extensions&&connected(now)&&relay_incarnation_.value()&&(vehicle_identity_asked_==Clock::time_point{}||now-vehicle_identity_asked_>=seconds(1))){
   // One optional query for both newer relay features; an old relay ignores it.
   std::array<uint8_t,24> b{};std::memcpy(b.data(),"LLV2QRY0",8);put64(b.data()+8,own);put64(b.data()+16,relay_incarnation_.value());
   if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))vehicle_identity_asked_=now;
  }
  {const auto h=story(now);if(negotiate_extensions&&host_car_return_opted_in()&&connected(now)&&relay_incarnation_.value()&&h.id&&h.epoch&&!h.active&&(return_asked_==Clock::time_point{}||now-return_asked_>=seconds(1))){if(!++return_nonce_)++return_nonce_;const auto b=host_car_return_query(own,relay_incarnation_.value(),return_nonce_);if(send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size()))return_asked_=now;}}
  if(return_disposition_.seq&&now>=return_disposition_at_&&now-return_disposition_at_<=seconds(1)&&now-return_ack_sent_>=milliseconds(150)&&return_binding_.state==host_car_bound)send_return_ack(return_disposition_,now);
  if(modules_sent==Clock::time_point{}||now-modules_sent>=milliseconds(500))send_module(ModuleCommand::Poll,now);
  if(acl_sent==Clock::time_point{}||now-acl_sent>=milliseconds(500))send_acl(ACLCommand::Poll,now);
  }
  for(int i=0;i<32;++i){std::array<uint8_t,1200> data{};auto n=recv(fd,reinterpret_cast<char*>(data.data()),static_cast<int>(data.size()),0);if(n<0)break;
   if(n==32&&!std::memcmp(data.data(),"LLN3KD00",8)){
    if(holding_&&get64(data.data()+8)==own&&get64(data.data()+16)==relay_incarnation_.value()&&actor_get32(data.data()+24)==seq)lease_receipts_.accept(own,relay_incarnation_.value(),seq,actor_get32(data.data()+28),now,lease_ack_);
    continue;
   }
   if(n>=4&&!std::memcmp(data.data(),"LLC1",4)){if(connected(now)){if(n>=6&&data[5]>=8&&data[5]<=13){if(chat_ready(now))social_.accept(data.data(),size_t(n),now);}else chat_.accept(data.data(),size_t(n),own,now);}continue;}
   if(n>=static_cast<decltype(n)>(host_world_binding_size)&&!std::memcmp(data.data(),"LLW2SN00",8)){
    HostWorldBinding v{};if(connected(now)&&parse_host_world_binding(data.data(),size_t(n),own,v)){v.seen=now;host_world_bindings_[v.snapshot%host_world_bindings_.size()]=std::move(v);}continue;
   }
   if(n==static_cast<decltype(n)>(host_world_region_down_size)&&!std::memcmp(data.data(),"LLW2RD00",8)){
    HostWorldRegion r{};if(connected(now)&&parse_host_world_region(data.data(),size_t(n),own,r)&&r.inc==relay_incarnation_.value()){r.seen=now;host_world_regions_[r.commit%host_world_regions_.size()]=r;}continue;
   }
   if(n==92&&!std::memcmp(data.data(),"LLW3TXDN",8)){
    HostIdentityTransferReceipt q{};const auto h=story(now);if(host_identity_transfer_supported(now)&&parse_identity_transfer(data.data(),size_t(n),own,q)&&q.inc==relay_incarnation_.value()&&q.host==h.id&&q.epoch==h.epoch&&q.nonce==host_identity_transfer_nonce_&&host_identity_transfer_poll_!=Clock::time_point{}&&now>=host_identity_transfer_poll_&&now-host_identity_transfer_poll_<=std::chrono::milliseconds(600)&&(own!=q.guest||(return_out_.return_capable&&return_out_.seq==q.claim&&return_out_.entity==q.old_id))){
     auto it=std::find_if(host_identity_transfers_.begin(),host_identity_transfers_.end(),[&](const auto& a){return a.guest==q.guest&&a.host==q.host&&a.inc==q.inc&&a.epoch==q.epoch;});if(it==host_identity_transfers_.end())it=std::find_if(host_identity_transfers_.begin(),host_identity_transfers_.end(),[&](const auto& a){return !a.guest||now<a.seen||now-a.seen>std::chrono::milliseconds(600);});
     if(it!=host_identity_transfers_.end()&&(!it->guest||it->guest!=q.guest||it->inc!=q.inc||it->host!=q.host||it->epoch!=q.epoch||int32_t(q.claim-it->claim)>0||(q.claim==it->claim&&q.old_id==it->old_id&&q.token==it->token&&q.model==it->model&&(!it->instance||it->instance==q.instance)&&(!it->new_id||it->new_id==q.new_id)&&(!it->after_cut||it->after_cut==q.after_cut)&&(!terminal_host_car(it->state)||q.state==it->state)&&q.state>=it->state&&q.nonce!=it->nonce))){q.seen=now;*it=q;}
    }continue;
   }
   if(n>=static_cast<decltype(n)>(host_identity_header)&&!std::memcmp(data.data(),"LLW3IDDN",8)){HostIdentityPart v{};const auto h=story(now);if(host_identity_supported(now)&&parse_host_identity(data.data(),size_t(n),own,v)&&v.inc==relay_incarnation_.value()&&v.host==h.id&&v.epoch==h.epoch&&!h.active)host_identity_in_.accept(std::move(v),now);continue;}
   if(n>=static_cast<decltype(n)>(host_seat_down_header)&&!std::memcmp(data.data(),"LLW2SD00",8)){
    HostSeatPart p{};if(connected(now)&&parse_host_seats(data.data(),size_t(n),own,p)&&p.inc==relay_incarnation_.value()){
#ifdef LLMP_QA_ENTITY_EVIDENCE
     const auto h=story(now);if(h.id==p.host&&h.epoch==p.epoch&&!h.active){auto& roster=host_seat_rosters_[p.commit%host_seat_rosters_.size()];if(accept_host_seat_part(roster,std::move(p),now)&&roster.complete())qa::emit_roster(roster,now);}
#else
     const auto h=story(now);if(h.id==p.host&&h.epoch==p.epoch&&!h.active)accept_host_seat_part(host_seat_rosters_[p.commit%host_seat_rosters_.size()],std::move(p),now);
#endif
    }continue;
   }
   if(n==static_cast<decltype(n)>(crime_down_size)&&!std::memcmp(data.data(),"LLPC",4)){
    CrimeReport c{};const auto h=story(now);if(!connected(now)||!shared_law_enabled()||h.active)continue;
    if(parse_crime(data.data(),size_t(n),"LLPCDN00",c)&&c.host==own&&h.id==own&&c.epoch==h.epoch){
     crimes_.accept(c);
    }else if(parse_crime(data.data(),size_t(n),"LLPCRC00",c)&&c.guest==own&&h.id==c.host&&c.epoch==h.epoch)accept_crime_receipt(crime_receipt_,c,now);
    continue;
   }
   if(n==static_cast<decltype(n)>(world_hit_down_size)&&!std::memcmp(data.data(),"LLWH",4)){
    WorldHit h{};const auto s=story(now);if(!connected(now)||!world_damage_enabled()||s.active)continue;
    if(parse_world_hit(data.data(),size_t(n),"LLWHDN00",h)&&!h.result&&h.host==own&&s.id==own&&h.epoch==s.epoch){if(world_hits_.size()<32)world_hits_.push_back(h);}
    else if(parse_world_hit(data.data(),size_t(n),"LLWHRC00",h)&&h.result&&h.guest==own&&h.host==s.id&&h.epoch==s.epoch)world_hit_receipt_=h;
    continue;
   }
   if(n==28&&!std::memcmp(data.data(),"LLV2CAPS",8)){
    if(connected(now)&&get64(data.data()+8)==own&&get64(data.data()+16)==relay_incarnation_.value()&&relay_incarnation_.value())relay_features_=host_world_u32(data.data()+24);continue;
   }
   if(n==24&&!std::memcmp(data.data(),"LLV2CAP0",8)){
    if(connected(now)&&get64(data.data()+8)==own&&get64(data.data()+16)==relay_incarnation_.value()&&relay_incarnation_.value())vehicle_identity_=now;continue;
   }
   if(n==48&&!std::memcmp(data.data(),"LLV3CAP0",8)){HostCarReturnCaps c{};if(connected(now)&&host_car_return_opted_in()&&parse_host_car_return_caps(data.data(),size_t(n),c))accept_host_car_return_caps(return_caps_,c,own,relay_incarnation_.value(),story(now),return_nonce_,return_asked_,now);continue;}
   if(n==80&&!std::memcmp(data.data(),"LLV3RET0",8)){HostCarReturnBinding b{};if(parse_host_car_return(data.data(),size_t(n),own,b)&&return_scope(b,now)&&b.guest==own&&return_out_.return_capable&&return_out_.seq==b.seq&&return_out_.entity==b.old_id&&return_out_.host==b.host&&return_out_.epoch==b.epoch&&(!return_disposition_.seq||(same_car_return(return_disposition_,b)&&b.cut==return_disposition_.cut)))accept_host_car_return_binding(return_binding_,b,now);continue;}
   if(n==static_cast<decltype(n)>(host_car_state_size)&&(!std::memcmp(data.data(),"LLV1ST00",8)||!std::memcmp(data.data(),"LLV3ST00",8))){
    HostCarClaim c{};const auto h=story(now);
    if(connected(now)&&parse_host_car_state(data.data(),size_t(n),own,c)&&c.inc==relay_incarnation_.value()&&c.host==h.id&&c.epoch==h.epoch&&(!c.return_capable||host_car_return_capable(now))&&(!(c.guest==own&&return_out_.seq==c.seq)||return_out_.return_capable==c.return_capable)&&(!c.return_capable||c.guest!=own||(return_out_.seq==c.seq&&return_out_.entity==c.entity&&return_out_.return_capable))){
     // One slot per guest; a delayed state of an older request never wins,
     // and within one request the state only moves forward.
     c.seen=now;auto slot=std::find_if(host_cars_.begin(),host_cars_.end(),[&](const auto& q){return q.guest==c.guest;});
     if(slot==host_cars_.end())slot=std::min_element(host_cars_.begin(),host_cars_.end(),[](const auto& a,const auto& b){return a.seen<b.seen;});
     accept_host_car_claim(*slot,c,now);
    }continue;
   }
   if(n>=static_cast<decltype(n)>(host_world_receipt_header)&&!std::memcmp(data.data(),"LLW2RC00",8)){
    HostWorldReceipts r{};if(connected(now)&&parse_host_world_receipts(data.data(),size_t(n),own,r)){r.seen=now;host_world_receipts_=std::move(r);}continue;
   }
   if((n==static_cast<decltype(n)>(host_world_status_size)&&(!std::memcmp(data.data(),"LLW2DN00",8)||!std::memcmp(data.data(),"LLW2DN01",8)))||(n==static_cast<decltype(n)>(host_world_age_status_size)&&!std::memcmp(data.data(),"LLW2DN02",8))){
    HostWorldObservation o{};if(connected(now)&&parse_host_world_observation(data.data(),size_t(n),o))host_world_polls_.accept(host_world_,o,story(now),own,relay_incarnation_.value(),now);continue;
   }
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
    HostMissionCandidate candidate{};const auto h=story(now);const auto prior=host_mission_candidate;
    if(parse_host_mission_candidate(data.data(),size_t(n),candidate)&&accept_host_mission_candidate(host_mission_candidate,candidate,h,now)){
     result_candidate_witness=host_mission_candidate;
     if(host_result.candidate_revision&&candidate.candidate&&candidate.seq!=host_result.candidate_revision)host_result={};
     if(prior.id==h.id&&prior.epoch==h.epoch&&prior.seen!=Clock::time_point{}&&(prior.candidate!=candidate.candidate||now<prior.seen||now-prior.seen>=std::chrono::seconds(3))){host_actors.actors.clear();withdraw_scene_camera(host_scene_camera);}
     restrict_mission_actor_candidate(host_actors,h,host_mission_candidate,now);
     restrict_scene_camera_candidate(host_scene_camera,h,host_mission_candidate,now);
     restrict_verified_route(host_route,h,host_mission_candidate,now);
     restrict_coordinates(host_coordinates,h,host_mission_candidate,now);
     restrict_checkpoints(host_checkpoints,h,host_mission_candidate,now);
    }
    continue;
   }
   if(n==static_cast<decltype(n)>(mission_cue_size)&&std::memcmp(data.data(),"LLS5DN00",8)==0){
    HostMissionCue value{};if(parse_host_mission_cue(data.data(),size_t(n),value))accept_host_mission_cue(host_mission_cue,value,story(now),now);
    continue;
   }
   if(n==static_cast<decltype(n)>(wanted_observation_size)&&std::memcmp(data.data(),"LLPWDN00",8)==0){
    HostWantedObservation value{};if(parse_host_wanted(data.data(),size_t(n),value))accept_host_wanted(observed_wanted,value,story(now),now);continue;
   }
   if(n==static_cast<decltype(n)>(environment_size)&&std::memcmp(data.data(),"LLS4DN01",8)==0){
    EnvironmentState value{};std::chrono::milliseconds age{};const auto h=story(now);
    if(h.id&&h.id!=own&&parse_verified_host_environment(data.data(),size_t(n),environment_nonce_,environment_requested,now,value,age))accept_host_environment(host_environment,value,h,now,age);
    continue;
   }
   if(n==static_cast<decltype(n)>(environment_size)&&std::memcmp(data.data(),"LLS4DN00",8)==0){
    // Legacy publication acknowledgement belongs only to the local host.
    EnvironmentState value{};const auto h=story(now);if(h.id==own&&parse_host_environment(data.data(),size_t(n),value))accept_host_environment(host_environment,value,h,now);
    continue;
   }
   if((n==static_cast<decltype(n)>(scene_camera_size)&&!std::memcmp(data.data(),"LLSCDN01",8))||(n==static_cast<decltype(n)>(verified_scene_camera_size)&&!std::memcmp(data.data(),"LLSCDN02",8))||(n==static_cast<decltype(n)>(verified_scene_camera_size+12)&&!std::memcmp(data.data(),"LLSCDN03",8))){SceneCamera v{};const auto h=story(now);const auto magic=std::string_view(reinterpret_cast<const char*>(data.data()),8);if(parse_scene_camera(data.data(),size_t(n),magic,v)&&(scene_camera_age_request.mode?scene_camera_age_request.accept(host_scene_camera,v,h,Clock::now()):!v.age_stamped&&!v.verified&&accept_scene_camera(host_scene_camera,v,h,now)))restrict_scene_camera_candidate(host_scene_camera,h,host_mission_candidate,now);continue;}
   if((n==static_cast<decltype(n)>(mission_hit_size)&&!std::memcmp(data.data(),"LLS9EVT0",8))||(n==static_cast<decltype(n)>(verified_mission_hit_size)&&!std::memcmp(data.data(),"LLS9EVT1",8))){
    const bool verified=n==static_cast<decltype(n)>(verified_mission_hit_size);MissionHit v{};const auto h=story(now);
    if((verified?parse_verified_mission_hit(data.data(),size_t(n),"LLS9EVT1",v):parse_mission_hit(data.data(),size_t(n),"LLS9EVT0",v))&&!terminal_attempt(now)&&h.active&&h.id==own&&v.host==own&&v.epoch==h.epoch&&(!verified||verified_hit_poll_matches(v,hit_poll_nonce,hit_poll,now))){sync_hits(h);if(!same_mission_hit(v,incoming_hit)){v.seen=now;incoming_hit=v;}}continue;
   }
   if((n==static_cast<decltype(n)>(mission_hit_size)&&!std::memcmp(data.data(),"LLS9RCPT",8))||(n==static_cast<decltype(n)>(verified_mission_hit_size)&&!std::memcmp(data.data(),"LLS9RCP1",8))){
    const bool verified=n==static_cast<decltype(n)>(verified_mission_hit_size);MissionHit v{};if((verified?parse_verified_mission_hit(data.data(),size_t(n),"LLS9RCP1",v):parse_mission_hit(data.data(),size_t(n),"LLS9RCPT",v))&&same_mission_hit(v,outgoing_hit)){outgoing_hit={};outgoing_hit_model=0;}continue;
   }
   if(n>=static_cast<decltype(n)>(mission_actor_header)&&(!std::memcmp(data.data(),"LLS8DN00",8)||!std::memcmp(data.data(),"LLS8DN01",8)||!std::memcmp(data.data(),"LLS8DN02",8))){
    MissionActorSnapshot v{};const auto h=story(now);if(parse_mission_actor_snapshot(data.data(),size_t(n),v)&&(actor_age_request.mode?actor_age_request.accept(host_actors,std::move(v),h,Clock::now()):!v.age_stamped&&!v.candidate_revision&&accept_mission_actors(host_actors,std::move(v),h,now)))restrict_mission_actor_candidate(host_actors,h,host_mission_candidate,now);continue;
   }
   if((n==static_cast<decltype(n)>(mission_result_size)&&(!std::memcmp(data.data(),"LLS7DN00",8)||!std::memcmp(data.data(),"LLS7DN01",8)))||(n==static_cast<decltype(n)>(verified_mission_result_size)&&(!std::memcmp(data.data(),"LLS7DN02",8)||!std::memcmp(data.data(),"LLS7DN03",8)))){
    MissionResult v{};const auto h=story(now);if(parse_mission_result(data.data(),size_t(n),v))accept_relay_mission_result(host_result,v,h,result_candidate_witness,now);continue;
   }
   if((n==static_cast<decltype(n)>(mission_route_size)&&!std::memcmp(data.data(),"LLS6DN00",8))||(n==static_cast<decltype(n)>(mission_route_verified_size)&&!std::memcmp(data.data(),"LLS6DN01",8))||(n==static_cast<decltype(n)>(mission_route_verified_size+12)&&!std::memcmp(data.data(),"LLS6DN02",8))){
    HostMissionRoute v{};const auto h=story(now);if(parse_mission_route(data.data(),size_t(n),v)&&(route_age_request.mode?route_age_request.accept(host_route,v,h,Clock::now()):!v.age_stamped&&!v.verified&&accept_mission_route(host_route,v,h,now)))restrict_verified_route(host_route,h,host_mission_candidate,now);continue;
   }
   if(n>=static_cast<decltype(n)>(mission_checkpoint_header)&&!std::memcmp(data.data(),"LLSKDN01",8)){MissionCheckpointSnapshot v{};const auto h=story(now);if(parse_mission_checkpoints(data.data(),size_t(n),v)&&checkpoint_age_request.accept(host_checkpoints,std::move(v),h,Clock::now()))restrict_checkpoints(host_checkpoints,h,host_mission_candidate,now);continue;}
   if(n>=static_cast<decltype(n)>(mission_coordinate_header)&&!std::memcmp(data.data(),"LLSBDN01",8)){
    MissionCoordinateSnapshot v{};const auto h=story(now);if(parse_mission_coordinates(data.data(),size_t(n),v)&&coordinate_age_request.accept(host_coordinates,std::move(v),h,Clock::now()))restrict_coordinates(host_coordinates,h,host_mission_candidate,now);
     restrict_checkpoints(host_checkpoints,h,host_mission_candidate,now);continue;
   }
   if(n==static_cast<decltype(n)>(waypoint_verified_down_size)&&std::memcmp(data.data(),"LLS2DN01",8)==0){
    HostWaypoint w{};if(!parse_host_waypoint(data.data(),size_t(n),w))continue;
    waypoint_age_request.accept(host_waypoint,w,story(now),Clock::now());continue;
   }
   if(n==static_cast<decltype(n)>(relay_incarnation_size)&&!std::memcmp(data.data(),"LLR1DN00",8)){
    RelayIncarnationReceipt receipt{};
    if(connected(now)&&parse_relay_incarnation(data.data(),size_t(n),receipt)&&relay_incarnation_.observe(receipt,own,now)==RelayIncarnation::Status::Changed){disconnect();return;}
    continue;
   }
   if(n==static_cast<decltype(n)>(story_packet_size)&&std::memcmp(data.data(),"LLS1DN00",8)==0){
    HostStoryState state{};if(!parse_host_story(data.data(),size_t(n),state))continue;
    const auto previous_host = host_story.id;const auto previous_epoch=host_story.epoch;
    if (accept_host_story(host_story,state,now)){if(previous_host!=host_story.id){host_result={};result_candidate_witness={};}else if(!result_epoch_matches(host_story,host_result.epoch))host_result={};if(previous_host!=host_story.id||previous_epoch!=host_story.epoch){snapshot_batch_invalid_=true;reset_car_return_scope();host_waypoint={};waypoint_age_request={};if(host_story.active||previous_host!=host_story.id)result_candidate_witness={};host_mission_candidate={};host_mission_cue={};host_environment={};observed_wanted={};wanted_published=false;host_route={};host_coordinates={};host_checkpoints={};host_actors={};host_scene_camera={};}}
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
    const bool new_batch=!snapshot_window.initialized||int32_t(snapshot_seq-snapshot_window.seq)>0;
    if(decoded.size()!=count||!snapshot_window.accept(snapshot_seq,chunk,chunks))continue;
    if(new_batch){snapshot_batch_.clear();snapshot_batch_started_=now;snapshot_batch_invalid_=false;}
    const bool chunk_cap=get16(data.data()+26)==world_parked_appearance_cap;
    parked_appearance_cap_batch=new_batch?chunk_cap:(parked_appearance_cap_batch&&chunk_cap);
    const bool appearance_cap=parked_appearance_cap_batch;
    // The full cut has one identity per ID. An incomplete/contradictory
    // roster must neither spawn nor retire ambient replicas. Retain the
    // original receive time of each chunk, not the last piece's time.
    if(now<snapshot_batch_started_||now-snapshot_batch_started_>=milliseconds(600)||snapshot_batch_.size()+decoded.size()>512)snapshot_batch_invalid_=true;
    for(auto& e:decoded){
     e.seen=now;
     if(staged_ambient_record(e))note_ambient_conflict(e,snapshot_seq,now);
     else apply_snapshot_record(e,appearance_cap); // player bodies/legacy LLW1 stay independent
     if(!snapshot_batch_invalid_){
      if(std::any_of(snapshot_batch_.begin(),snapshot_batch_.end(),[&](const WorldEntity& prior){return prior.id==e.id;}))snapshot_batch_invalid_=true;
      else snapshot_batch_.push_back(e);
     }
    }
    const bool complete=snapshot_window.mask==((uint64_t(1)<<snapshot_window.chunks)-1)&&!snapshot_batch_invalid_;
    // Never use an appearance from a partially received capability batch.
    parked_appearance_cap_seen=complete&&appearance_cap?now:Clock::time_point{};
    if(!appearance_cap)for(auto& item:world_map)strip_parked_appearance(item.second);
    if(complete){
     auto& slot=complete_snapshots_[snapshot_seq%complete_snapshots_.size()];slot.seq=snapshot_seq;slot.records.clear();
     for(const auto& e:snapshot_batch_){
      slot.records.emplace(e.id,e);
      if(staged_ambient_record(e))apply_snapshot_record(e,appearance_cap);
     }

    }
    world_entities.clear();world_entities.reserve(world_map.size());for(const auto& kv:world_map)world_entities.push_back(kv.second);
    continue;
   }
   const bool named=n==static_cast<decltype(n)>(identified_pose_size)&&!std::memcmp(data.data(),"LLN3DN01",8);
   if(!named&&n!=static_cast<decltype(n)>(Packet{}.size()))continue;Packet b{};std::copy_n(data.begin(),b.size(),b.begin());if((!named&&std::memcmp(b.data(),"LLN3DN00",8)!=0)||!id(b)||!wire_valid(pose(b),id(b)))continue;
   const uint32_t vehicle=named?host_world_u32(data.data()+Packet{}.size()):0;
   if(id(b)==own){auto q=get32(b,16);if(holding_||(held_pose_barrier_valid_&&int32_t(q-held_pose_barrier_)<=0))continue;auto next=pose(b);const auto& stamp=history[q%history.size()];
    if(named&&!next.car&&vehicle)continue;
    if(named&&next.car)next.vehicle=vehicle;
    // Contact/seat information belongs to the actual sent sequence, not when
    // its answer is drained; the named claim is separately retained for denial.
    const bool sent_stamp=stamp.seq==q&&stamp.at!=Clock::time_point{}&&now>=stamp.at&&int32_t(q-seq)<=0;
    if(sent_stamp&&(ack==Clock::time_point{}||int32_t(q-ack_seq)>0)){ack=stamp.at;ack_seq=q;held_pose_barrier_valid_=false;acknowledged=next;acknowledged_ride_=named&&(passenger_revocation(stamp.named_ride,next)||(same_named_ride(stamp.named_ride,next)&&fbits(stamp.named_ride.x)==fbits(next.x)&&fbits(stamp.named_ride.y)==fbits(next.y)&&fbits(stamp.named_ride.z)==fbits(next.z)&&fbits(stamp.named_ride.h)==fbits(next.h)))?stamp.named_ride:Pose{};acknowledged_at=stamp.at;seat_revoked_at={};rtt=static_cast<int>(duration_cast<milliseconds>(now-stamp.at).count());
#ifdef LLMP_QA_ENTITY_EVIDENCE
     if(named&&same_named_ride(acknowledged_ride_,next))qa::emit_echo(stamp.qa_sent_scope,qa_scope(now),stamp.at,now,own,q,qa::SeatEvent::EchoAccepted,next);
     else if(named&&passenger_revocation(acknowledged_ride_,next))qa::emit_echo(stamp.qa_sent_scope,qa_scope(now),stamp.at,now,own,q,qa::SeatEvent::EchoRevoked,acknowledged_ride_);
     else if(stamp.qa_foot&&qa::foot_tuple(next))qa::emit_echo(stamp.qa_sent_scope,qa_scope(now),stamp.at,now,own,q,qa::SeatEvent::OnFootEcho,next); // exact foot pose echo, not proof of relay reset latch
#endif
    }
    else if(sent_stamp&&ack!=Clock::time_point{}&&q==ack_seq&&acknowledged_at==stamp.at&&remote_pose_fresh(stamp.at,now)&&(!acknowledged_ride_.vehicle||named)&&passenger_revocation(acknowledged,next)){
#ifdef LLMP_QA_ENTITY_EVIDENCE
     qa::emit_echo(stamp.qa_sent_scope,qa_scope(now),stamp.at,now,own,q,qa::SeatEvent::EchoRevoked,acknowledged);
#endif
     acknowledged=next;seat_revoked_at=now;}continue;}
   if(kick_confirmed(id(b),now))continue;
   Remote* q=nullptr;for(auto& x:peers)if(x.id==id(b)){q=&x;break;}if(!q)for(auto& x:peers)if(!x.id){q=&x;break;}if(!q)continue;
   auto nseq=get32(b,16);auto next=pose(b);if(next.car)next.vehicle=vehicle;
   if(q->id&&int32_t(nseq-q->seq)<=0){if(nseq==q->seq&&passenger_revocation(q->goal,next))q->goal=next;continue;}
   if(!q->id)*q={};q->id=id(b);q->seq=nseq;q->goal=next;q->seen=now;q->named_vehicle_seen=q->named_vehicle_seen||next.vehicle!=0;
  }
  reconcile_ambient_conflicts(now);
  if(!holding_){
  // A complete, independently bound newer host snapshot may have arrived
  // between the regular status polls. Ask for its current authoritative age
  // promptly, never adopt it without the existing exact status/age gates.
  // Limit extra polls to one per 75ms and only for a live guest.
  bool host_cut_advanced=false;uint32_t host_cut_candidate=0;HostWorldObservation host_cut_scope{};
  // host_world_polled_ records the last attempt (even if no UDP send worked),
  // so a transient send failure also cannot cause an every-frame burst.
  if(connected(now)&&relay_incarnation_.value()&&host_world_polled_!=Clock::time_point{}&&now>=host_world_polled_&&now-host_world_polled_>=milliseconds(75)){
   const auto o=host_world_status(now);
   if(o.observation&&o.host!=own&&(ambient_ped_sync_enabled()||ambient_vehicle_sync_enabled()||moving_traffic_sync_enabled())){
    const auto b=newest_bound_snapshot(o,now);
    if(b.first&&host_world_cadence_.due(o,b.second->commit)){host_cut_advanced=true;host_cut_candidate=b.second->commit;host_cut_scope=o;}
   }
  }
  if(connected(now)&&relay_incarnation_.value()&&(host_cut_advanced||host_world_polled_==Clock::time_point{}||now-host_world_polled_>=milliseconds(250))){
   const auto inc=relay_incarnation_.value();const auto h=story(now);const auto request=++host_world_request_;
   auto poll=[&](bool vitality,bool aged){const auto b=host_world_poll(own,inc,request,vitality,aged);return send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0)==static_cast<int>(b.size());};
   bool sent=poll(false,false);if(host_ped_vitality_enabled())sent=poll(true,false)||sent;
   // Even a diagnostic-only LLW2 guest must be able to reconcile a
   // conflicting partial roster against an exact age-verified bound cut.
   // Request the existing read-only age proof only when a strict current
   // observation has a pending conflict; no visual feature is enabled.
   const auto observation=host_world_status(now);
   const bool pending_reconciliation=!ambient_pending_conflicts_.empty()&&!ambient_conflict_overflow_&&observation.observation&&observation.strict&&h.id&&h.id!=own&&!h.active;
   if(pending_reconciliation||ambient_ped_sync_enabled()||ambient_vehicle_sync_enabled()||moving_traffic_sync_enabled()||host_ped_vitality_enabled()||host_car_return_capable(now))sent=poll(true,true)||sent;
   host_world_polled_=now;
   if(sent){host_world_polls_.record(own,inc,h,request,now);if(host_cut_advanced)host_world_cadence_.mark(host_cut_scope,host_cut_candidate);}
  }
  }
 }
};
// Player-only radar markers. Verify both the expected private marker colour
// and its last position before touching a handle that might have been recycled
// by the game. A failed proof suppresses that peer until the observation ends.
// Create contract (both adapters): create() returns the raw handle it just
// allocated (0 only if allocation failed), never a filtered 0; this class
// proves it and removes an unproven one at once, so no arrow is orphaned.
inline bool peer_marker_matches(Pose expected,Pose actual,int colour){
 if(colour!=6||!valid(expected)||!valid(actual))return false;
 const float x=expected.x-actual.x,y=expected.y-actual.y,z=expected.z-actual.z;
 return x*x+y*y+z*z<=.25f;
}
enum class PeerMarkerProof:uint8_t {Owned,Gone,Foreign,Ambiguous};

// Alternative entity-bound player radar, initially a direct-native opt-in.
// One slot holds at most one handle. It follows an already witnessed remote
// avatar through the engine rather than writing coordinates every packet.
// A fresh out-of-stream peer may use a coordinate marker instead, but the
// same slot ledger retires/readbacks the old marker before changing mode.
// Never use SET_BLIP_COORDINATES, which can partially move a blip and leave
// the previous expected coordinate permanently ambiguous.
struct AttachedRadarTarget {
 uint64_t peer=0;uint32_t ped=0;bool coordinate=false;Pose point{};
 bool valid()const{return peer&&(coordinate?(!ped&&llmp_native::valid(point)):ped!=0);}
 bool operator==(const AttachedRadarTarget& other)const{return peer==other.peer&&ped==other.ped&&coordinate==other.coordinate;}
};
struct AttachedRadarRead {bool readable=false,exists=false;uint32_t ped=0,type=0;uint32_t display=0xffffffffu,colour=0xffffffffu;Pose point{NAN,NAN,NAN,0};};
// A native allocation is not its own proof. A platform observer must expose a
// complete bounded cut and an independent generation token for each live blip.
// Tokens are scoped to one observer lifetime; no type/coordinate/handle guess.
struct AttachedRadarBirthCut {
 bool complete=false;uint64_t scope=0;std::map<uint32_t,uint64_t> live;std::unordered_set<uint32_t> owned;
 bool valid()const{return complete&&scope&&live.size()<=4096&&owned.size()<=live.size()&&std::all_of(live.begin(),live.end(),[](auto const& x){return x.first&&x.second;})&&std::all_of(owned.begin(),owned.end(),[&](uint32_t h){return live.contains(h);});}
 uint64_t generation(uint32_t h)const{auto it=live.find(h);return it==live.end()?0:it->second;}
 bool own(uint32_t h)const{return owned.contains(h);}
};
inline uint64_t attached_radar_birth(const AttachedRadarBirthCut& before,const AttachedRadarBirthCut& after,uint32_t h){
 if(!h||!before.valid()||!after.valid()||before.scope!=after.scope||before.generation(h)||after.live.size()!=before.live.size()+1||!after.generation(h)||!after.own(h))return 0;
 for(const auto& [id,gen]:before.live)if(after.generation(id)!=gen||after.own(id)!=before.own(id))return 0;
 return after.generation(h);
}
// Adapted directly from the native observer registration and host blip map
// in DanOSG/iv-coop, c81bc1e01d70d6a92242d4b91237d253c4058317,
// src/story/story_sync.cpp lines 282–308 (MIT, full notice in
// docs/third-party/DanOSG-iv-coop-MIT.txt). Preserve the exact known native
// hash/argument dispatch and returned-blip map assign/erase operations. A
// returned handle or REMOVE attempt alone is deliberately only telemetry,
// not proof of actual birth or retirement. No upstream hook installation.
struct RadarNativeSpec {bool add=false;uint8_t argc=0,out_index=0;};
inline std::optional<RadarNativeSpec> radar_native_spec(uint32_t hash){
 switch(hash){
 case 0x3E7D3074u:case 0x7C671162u:case 0x4CA708B9u:return RadarNativeSpec{true,4,3}; // documented Mac coord alias
 case 0x19A64C5Du:case 0x6D21564Du:case 0x70CC1487u:case 0x04F567FBu:return RadarNativeSpec{true,2,1};
 case 0x7BBF3625u:return RadarNativeSpec{false,1,0};
 default:return {};
 }
}
struct RadarCoverageAttestation {
 bool full_inventory=false,all_native_paths=false,all_engine_and_reset_paths=false,ordered_no_gaps=false,one_scope=false;
 bool valid()const{return full_inventory&&all_native_paths&&all_engine_and_reset_paths&&ordered_no_gaps&&one_scope;}
};
enum class RadarBirthOrigin:uint8_t {Foreign,ExactRadarRequest};
enum class RadarBirthEffect:uint8_t {Unknown,NoChange,Born,Replaced,Removed,Reset};
struct RadarObserverStats {uint32_t adds=0,removes=0,reused=0,unknown=0,adapter_calls=0;size_t observed_handles=0;bool complete=false;};
class RadarNativeBirthObserver {
 static constexpr size_t limit=4096;
 uint64_t scope_=0,generation_=0,seq_=0;bool complete_=false;
 std::map<uint32_t,uint64_t> live_;std::unordered_set<uint32_t> owned_;
 RadarObserverStats stats_{};
 static void bump(uint32_t& n){if(n!=UINT32_MAX)++n;}
 void lose(){complete_=false;owned_.clear();}
 uint64_t next(){if(generation_==UINT64_MAX){lose();return 0;}return ++generation_;}
 bool record_birth(uint32_t h,RadarBirthOrigin origin){
  if(!h||h==0xffffffffu||(!live_.contains(h)&&live_.size()>=limit)){lose();return false;}
  const auto gen=next();if(!gen)return false;
  if(live_.contains(h))bump(stats_.reused);
  live_[h]=gen; // direct upstream map update, now invalidates the old generation
  if(origin==RadarBirthOrigin::ExactRadarRequest)owned_.insert(h);else owned_.erase(h);
  return true;
 }
public:
 // Only an independently established complete census and continuous event
 // source may open a fresh scope. No current platform caller has that proof.
 bool begin_verified(uint64_t scope,uint64_t sequence,const std::vector<uint32_t>& inventory,RadarCoverageAttestation proof){
  if(!scope||scope<=scope_||!sequence||!proof.valid()||inventory.size()>limit){lose();return false;}
  std::map<uint32_t,uint64_t> fresh;uint64_t generation=0;
  for(uint32_t h:inventory){if(!h||h==0xffffffffu||!fresh.emplace(h,++generation).second){lose();return false;}}
  scope_=scope;seq_=sequence;generation_=generation;live_=std::move(fresh);owned_.clear();complete_=true;return true;
 }
 // Future independently confirmed allocation/retirement events (including
 // engine-only events). Never infer Born or Removed from a native out value.
 bool verified(uint64_t sequence,RadarBirthEffect effect,uint32_t h,RadarBirthOrigin origin){
  if(!complete_||seq_==UINT64_MAX||sequence!=seq_+1){lose();return false;}seq_=sequence;
  if(effect==RadarBirthEffect::Reset){lose();live_.clear();return false;}
  if(effect==RadarBirthEffect::Unknown){lose();return false;}
  if(effect==RadarBirthEffect::NoChange)return true;
  if(effect==RadarBirthEffect::Removed){if(!h||!live_.erase(h)){lose();return false;}owned_.erase(h);return true;}
  if(effect==RadarBirthEffect::Born||effect==RadarBirthEffect::Replaced){
   if(live_.contains(h)!=(effect==RadarBirthEffect::Replaced)){lose();return false;}return record_birth(h,origin);
  }
  lose();return false;
 }
 // Production today: existing native hooks give partial call return values
 // and REMOVE attempts only. Even apparently matching own calls cannot
 // open a scope or credit ownership; any foreign same-handle event revokes
 // all complete proof. No native reads/writes are dispatched by this ledger.
 void partial(uint32_t hash,uint32_t h,bool adapter_call){
  lose();if(adapter_call)bump(stats_.adapter_calls);const auto spec=radar_native_spec(hash);
  if(!spec||!h||h==0xffffffffu){bump(stats_.unknown);return;}
  if(spec->add){bump(stats_.adds);if(!record_birth(h,RadarBirthOrigin::Foreign))bump(stats_.unknown);}
  else{bump(stats_.removes);live_.erase(h);} // attempt only; this map is NOT a complete census
 }
 AttachedRadarBirthCut cut()const{return complete_?AttachedRadarBirthCut{true,scope_,live_,owned_}:AttachedRadarBirthCut{};}
 RadarObserverStats stats()const{auto s=stats_;s.observed_handles=live_.size();s.complete=complete_;return s;}
};
inline bool radar_native_observer_enabled(){static const bool on=[](){const char* flag=std::getenv("LLMP_TEST_RADAR_OBSERVER");return flag&&std::strcmp(flag,"1")==0;}();return on;}
// Actual adapters only call this synchronized partial entry. Do not expose a
// production complete-attestation setter; a verified backend remains missing.
class RadarNativePartialObserver {
 RadarNativeBirthObserver observer_;std::mutex lock_;
public:
 void record(uint32_t hash,uint32_t h,bool adapter_call){std::lock_guard lock(lock_);observer_.partial(hash,h,adapter_call);}
 RadarObserverStats stats(){std::lock_guard lock(lock_);return observer_.stats();}
 AttachedRadarBirthCut cut()const{return {};}
};
inline RadarNativePartialObserver& radar_native_partial_ledger(){static RadarNativePartialObserver observer;return observer;}
inline void radar_native_observe_partial(uint32_t hash,uint32_t h,bool adapter_call=false){if(radar_native_observer_enabled())radar_native_partial_ledger().record(hash,h,adapter_call);}
inline AttachedRadarBirthCut radar_native_partial_cut(){return radar_native_partial_ledger().cut();}
inline RadarObserverStats radar_native_partial_stats(){return radar_native_partial_ledger().stats();}
class AttachedPeerRadar {
 struct Entry {AttachedRadarTarget target{};uint32_t handle=0,type=0;uint64_t scope=0,generation=0;bool styled=false,retiring=false;Clock::time_point retry{},updated{};};
 std::array<Entry,3> entries_{};
 template<class Observe,class Known> static PeerMarkerProof binding(Entry const& e,AttachedRadarRead const& read,Observe observe,Known known){
  if(known(e.handle))return PeerMarkerProof::Foreign;
  if(!read.readable)return PeerMarkerProof::Ambiguous;
  const auto cut=observe();if(!cut.valid())return PeerMarkerProof::Ambiguous;
  const auto gen=cut.generation(e.handle);
  if(!read.exists)return gen?PeerMarkerProof::Ambiguous:PeerMarkerProof::Gone;
  if(!gen||!e.generation||cut.scope!=e.scope)return PeerMarkerProof::Ambiguous;
  if(gen!=e.generation||!cut.own(e.handle))return PeerMarkerProof::Foreign;
  if(!read.type||read.type==0xffffffffu)return PeerMarkerProof::Ambiguous;
  if(e.type&&read.type!=e.type)return PeerMarkerProof::Foreign;
  if(e.target.coordinate)return peer_marker_matches(e.target.point,read.point,6)?PeerMarkerProof::Owned:PeerMarkerProof::Ambiguous;
  if(!read.ped||read.ped==0xffffffffu)return PeerMarkerProof::Ambiguous;
  return read.ped==e.target.ped?PeerMarkerProof::Owned:PeerMarkerProof::Foreign;
 }
 static bool style_matches(AttachedRadarRead const& read){return read.display==2&&read.colour==6;}
 static bool detached(PeerMarkerProof p){return p==PeerMarkerProof::Gone||p==PeerMarkerProof::Foreign;}
 template<class Witness,class Read,class Remove,class Observe,class Known> bool retire(Entry& e,Witness witness,Read read,Remove remove,Observe observe,Known known,bool immediate_raw=false){
  if(!e.handle){e={};return true;}
  e.retiring=true;
  const auto observed=read(e.handle,e.target.coordinate);const auto status=binding(e,observed,observe,known);
  if(detached(status)){e={};return true;}
  // Synchronous partial-style cleanup also requires the independent exact
  // marker generation. The ped witness alone does not establish blip birth.
  if(status!=PeerMarkerProof::Owned||!e.type||(!e.styled&&!immediate_raw)||(!e.target.coordinate&&!witness(e.target))||(e.styled&&!style_matches(observed)))return false;
  const auto again=read(e.handle,e.target.coordinate);
  if(binding(e,again,observe,known)!=PeerMarkerProof::Owned||(e.styled&&!style_matches(again)))return false;
  remove(e.handle);
  if(detached(binding(e,read(e.handle,e.target.coordinate),observe,known))){e={};return true;}
  return false;
 }
public:
 bool tracks(uint32_t h)const{return h&&std::any_of(entries_.begin(),entries_.end(),[&](const auto& e){return e.handle==h;});}
 size_t held()const{return size_t(std::count_if(entries_.begin(),entries_.end(),[](const auto& e){return e.handle!=0;}));}
 void request_clear(){for(auto& e:entries_)if(e.handle)e.retiring=true;}
 template<class Witness,class Read,class Remove,class Observe,class Known> void clear_body(size_t slot,AttachedRadarTarget body,Witness witness,Read read,Remove remove,Observe observe,Known known){
  if(slot<entries_.size()&&body.ped&&!entries_[slot].target.coordinate&&entries_[slot].target==body)
   retire(entries_[slot],witness,read,remove,observe,known);
 }
 template<class Witness,class Read,class Remove,class Observe,class Known> void clear_slot(size_t slot,Witness witness,Read read,Remove remove,Observe observe,Known known){
  if(slot<entries_.size())retire(entries_[slot],witness,read,remove,observe,known);
 }
 template<class Witness,class Create,class Read,class Style,class Remove,class Observe,class Known>
 void tick(size_t slot,AttachedRadarTarget want,Clock::time_point now,Witness witness,Create create,Read read,Style style,Remove remove,Observe observe,Known known){
  if(slot>=entries_.size())return;
  auto& e=entries_[slot];
  if(e.handle){
   const auto observation=read(e.handle,e.target.coordinate);
   const auto proof=binding(e,observation,observe,known);
   if(detached(proof)){e={};}
   else if(proof!=PeerMarkerProof::Owned||e.retiring||e.target!=want||!want.valid()||!witness(want)||!e.styled||!style_matches(observation)){
    if(!retire(e,witness,read,remove,observe,known))return;
    e.retry=now+std::chrono::milliseconds(250);return;
   }else if(want.coordinate&&now>=e.updated&&std::chrono::duration_cast<std::chrono::milliseconds>(now-e.updated).count()>=750&&!peer_marker_matches(e.target.point,want.point,6)){
    // Direct compatible pacing condition from GrandCoopIV (MIT, pinned
    // 04eabbbec111f891289003d6106d53d9b9d4c1c9, remote_player_sync.hpp):
    // (nowMs - rp.lastCoordBlipMs >= 750), adapted to monotonic chrono.
    // Fresh generation and confirmed removal are our added safety bounds;
    // no upstream unguarded allocator/setter/delete is reused.
    if(!retire(e,witness,read,remove,observe,known))return;
   }else return;
  }
  if(!want.valid()||!witness(want)||now<e.retry)return;
  for(const auto& other:entries_)if(other.handle&&(other.target.peer==want.peer||(want.ped&&other.target.ped==want.ped)))return;
  const auto before=observe();
  if(!before.valid())return; // crucial: no native ADD dispatch without observer
  e.retry=now+std::chrono::seconds(1);
  const uint32_t h=create(want);
  if(!h||tracks(h)||known(h)||before.generation(h))return;
  e.target=want;e.handle=h;e.updated=now;e.scope=before.scope;
  e.generation=attached_radar_birth(before,observe(),h);
  if(!e.generation){e.retiring=true;return;} // quarantine until exact gone
  auto observed=read(h,want.coordinate);
  const auto initial=binding(e,observed,observe,known);
  if(detached(initial)){e={};e.retry=now+std::chrono::seconds(1);return;}
  if(initial!=PeerMarkerProof::Owned||!witness(want)){e.retiring=true;return;}
  e.type=observed.type;
  const auto still_bound=[&](){return witness(want)&&binding(e,read(h,want.coordinate),observe,known)==PeerMarkerProof::Owned;};
  if(still_bound())style(h,still_bound);
  observed=read(h,want.coordinate);
  e.styled=still_bound()&&style_matches(observed);
  if(!e.styled){e.retiring=true;retire(e,witness,read,remove,observe,known,true);e.retry=now+std::chrono::seconds(1);}
 }
};

class PeerPlayerMarkers {
 struct Entry {uint32_t handle=0;Pose expected{};Clock::time_point updated{};size_t slot=0;bool uncertain_handle=false,retry_create=false,retiring=false;};
 std::unordered_map<uint64_t,Entry> entries;
 // Actual native adapters report readback. Older pure fixtures use void
 // callbacks whose successful effects are synchronous in their fake engine.
 template<class F,class... A>static bool confirmed(F f,A... args){
  if constexpr(std::is_void_v<decltype(f(args...))>){f(args...);return true;}
  else return bool(f(args...));
 }
 template<class Matches>static PeerMarkerProof proof(Matches matches,uint32_t h,Pose expected){
  if constexpr(std::is_same_v<decltype(matches(h,expected)),PeerMarkerProof>)return matches(h,expected);
  else return matches(h,expected)?PeerMarkerProof::Owned:PeerMarkerProof::Foreign;
 }
 static bool detached(PeerMarkerProof p){return p==PeerMarkerProof::Gone||p==PeerMarkerProof::Foreign;}
 template<class Exists,class Matches>
 static PeerMarkerProof quarantine_proof(Exists exists,Matches matches,uint32_t h,Pose expected){
  // The actual tri-state callback also retires its captured type witness on
  // Gone. Never shortcut it with EXISTS or that witness survives quarantine.
  if constexpr(std::is_same_v<decltype(matches(h,expected)),PeerMarkerProof>)return matches(h,expected);
  else return exists(h)?proof(matches,h,expected):PeerMarkerProof::Gone;
 }
 template<class Remove,class Exists,class Matches>
 static bool retire(Entry& e,Remove remove,Exists exists,Matches matches){
  if(!e.handle)return true;
  // An ambiguous existing handle (or failed raw allocation cleanup) blocks
  // its slot until ownership is re-proved, it disappears, or is clearly foreign.
  const auto status=e.uncertain_handle?quarantine_proof(exists,matches,e.handle,e.expected):proof(matches,e.handle,e.expected);
  if(detached(status))return true;
  if(status==PeerMarkerProof::Ambiguous){e.uncertain_handle=true;return false;}
  return confirmed(remove,e.handle);
 }
 template<class Create,class Remove,class Matches>
 static Entry allocate(Pose p,Clock::time_point now,size_t slot,Create create,Remove remove,Matches matches){
  const uint32_t h=create(p);
  if(!h)return {0,p,now,slot};
  const auto status=proof(matches,h,p);
  if(status==PeerMarkerProof::Owned)return {h,p,now,slot};
  if(status==PeerMarkerProof::Gone)return {0,p,now,slot,false,true,false};
  // A definite foreign style/type must never be deleted, even during
  // allocation. Only the synchronous raw unproven allocation may be cleaned.
  if(status==PeerMarkerProof::Foreign)return {0,p,now,slot};
  if(confirmed(remove,h))return {0,p,now,slot};
  return {h,p,now,slot,true,false,false};
 }
 public:
 bool empty()const{return entries.empty();}
 template<class Peers,class Create,class Update,class Remove,class Exists,class Matches>
 void tick(const Peers& peers,bool allowed,Clock::time_point now,Create create,Update update,Remove remove,Exists exists,Matches matches,std::optional<std::chrono::milliseconds> lifetime={}){
  auto fresh=[&](const Remote& p){return allowed&&(lifetime?p.id&&valid(p.goal)&&p.seen!=Clock::time_point{}&&now>=p.seen&&now-p.seen<*lifetime:fresh_peer_visual(p,now));};
  // A stale/uncertain arrow blocks replacement of its own transport slot,
  // not unrelated players. Peer IDs in different fresh slots are distinct.
  std::vector<size_t> blocked;
  auto block=[&](size_t slot){if(std::find(blocked.begin(),blocked.end(),slot)==blocked.end())blocked.push_back(slot);};
  auto withheld=[&](size_t slot){return std::find(blocked.begin(),blocked.end(),slot)!=blocked.end();};
  for(auto it=entries.begin();it!=entries.end();){
   if(it->second.retiring||std::none_of(peers.begin(),peers.end(),[&](const Remote& p){return p.id==it->first&&fresh(p);})){
    it->second.retiring=true;
    if(retire(it->second,remove,exists,matches))it=entries.erase(it);
    else{block(it->second.slot);++it;} // retry a still-proven stale arrow, not a new identity
   }else{
    auto& e=it->second;
    if(e.uncertain_handle){
     const auto status=quarantine_proof(exists,matches,e.handle,e.expected);
     if(detached(status)){e.handle=0;e.uncertain_handle=false;e.retry_create=true;}
     else if(status==PeerMarkerProof::Owned){e.uncertain_handle=false;}
     else block(e.slot);
    }
    ++it;
   }
  }
  size_t next_slot=0;
  for(const auto& p:peers){
   const size_t slot=next_slot++;
   if(!fresh(p))continue;
   auto it=entries.find(p.id);
   if(it==entries.end()){
    if(withheld(slot))continue;
    auto e=allocate(p.goal,now,slot,create,remove,matches);
    if(e.uncertain_handle)block(slot);
    entries.emplace(p.id,e);
   }else{
    auto& e=it->second;
    if(e.retiring||e.uncertain_handle)continue;
    e.slot=slot;
    if(!e.handle){
     if(e.retry_create&&!withheld(slot)){e=allocate(p.goal,now,slot,create,remove,matches);if(e.uncertain_handle)block(slot);}
     continue;
    }
    if(now<e.updated||now-e.updated<std::chrono::milliseconds(250))continue;
    const auto old=proof(matches,e.handle,e.expected);
    if(detached(old)){e.handle=0;e.retry_create=old==PeerMarkerProof::Gone;continue;}
    if(old==PeerMarkerProof::Ambiguous){e.uncertain_handle=true;block(slot);continue;}
    e.updated=now;
    // A void native setter is not proof of movement. The real adapter
    // verifies the target coordinate without forgetting the old witness.
    if(confirmed(update,e.handle,p.goal)){e.expected=p.goal;continue;}
    // If still exactly our old arrow, a failed move can be recovered by
    // removing it and creating at the latest network position. Never create
    // a replacement while the same previously owned arrow still exists.
    const auto after=proof(matches,e.handle,e.expected);
    if(detached(after)){e.handle=0;e.retry_create=after==PeerMarkerProof::Gone;continue;}
    if(after==PeerMarkerProof::Ambiguous){e.uncertain_handle=true;block(slot);continue;}
    if(!confirmed(remove,e.handle)){block(slot);continue;}
    e.handle=0;e.retry_create=true;
    if(!withheld(slot)){e=allocate(p.goal,now,slot,create,remove,matches);if(e.uncertain_handle)block(slot);}
   }
  }
 }
 template<class Peers,class Create,class Update,class Remove,class Matches>
 void tick(const Peers& peers,bool allowed,Clock::time_point now,Create create,Update update,Remove remove,Matches matches){
  tick(peers,allowed,now,create,update,remove,[](uint32_t){return true;},matches);
 }
 void request_clear(){for(auto& kv:entries)kv.second.retiring=true;}
 bool pending_clear()const{return std::any_of(entries.begin(),entries.end(),[](const auto& kv){return kv.second.retiring;});}
 template<class Remove,class Exists,class Matches>void retry_clear(Remove remove,Exists exists,Matches matches){
  for(auto it=entries.begin();it!=entries.end();){
   if(it->second.retiring&&retire(it->second,remove,exists,matches))it=entries.erase(it);
   else ++it;
  }
 }
 template<class Remove,class Exists,class Matches>void clear(Remove remove,Exists exists,Matches matches){request_clear();retry_clear(remove,exists,matches);}
 template<class Remove,class Matches>void clear(Remove remove,Matches matches){clear(remove,[](uint32_t){return true;},matches);}
};
// Host waypoint markers use the same proven retirement/quarantine lifecycle
// as player radar, but a separate namespace and original 3-second freshness.
class PeerMapMarkers {
 PeerPlayerMarkers owned_;
public:
 template<class Peers,class Create,class Update,class Remove,class Exists,class Matches>
 void tick(const Peers& peers,bool allowed,Clock::time_point now,Create create,Update update,Remove remove,Exists exists,Matches matches){
  owned_.tick(peers,allowed,now,create,update,remove,exists,matches,std::chrono::seconds(3));
 }
 void request_clear(){owned_.request_clear();}
};
// One native handle witness: no engine serial is exposed. Known different
// type/style means foreign; unreadable position or failed move means uncertain.
// A freshly allocated, coordinate-proven handle may receive style immediately;
// only that synchronous fresh allocation may be cleaned after failed style.
inline constexpr int waypoint_marker_colour=8;
struct WaypointMarkerRead {bool exists=false;uint32_t type=0,display=0xffffffffu;int colour=-1;Pose pose{std::numeric_limits<float>::quiet_NaN(),0,0,0};};
class WaypointMarkerWitness {
 struct Entry {uint32_t type=0;Pose expected{};bool proven=false,raw_cleanup=false;};
 std::unordered_map<uint32_t,Entry> entries_;
 static bool type_known(uint32_t type){return type&&type!=0xffffffffu;}
 static bool identity(const Entry& e,const WaypointMarkerRead& r,Pose expected){return r.exists&&type_known(e.type)&&r.type==e.type&&near_coordinate(r.pose,expected);}
public:
 bool has(uint32_t h)const{return entries_.contains(h);}
 bool record(uint32_t h,Pose expected,const WaypointMarkerRead& r){
  if(!h||has(h))return false;
  Entry e{type_known(r.type)?r.type:0,expected};e.raw_cleanup=identity(e,r,expected);entries_.emplace(h,e);return e.raw_cleanup;
 }
 bool raw(uint32_t h,const WaypointMarkerRead& r)const{auto it=entries_.find(h);return it!=entries_.end()&&it->second.raw_cleanup&&identity(it->second,r,it->second.expected);}
 PeerMarkerProof matches(uint32_t h,Pose expected,const WaypointMarkerRead& r){
  using P=PeerMarkerProof;
  if(!r.exists){entries_.erase(h);return P::Gone;}
  auto it=entries_.find(h);if(it==entries_.end()||!type_known(it->second.type)||!type_known(r.type))return P::Ambiguous;
  auto& e=it->second;
  if(r.type!=e.type){entries_.erase(it);return P::Foreign;}
  if(r.display>3||r.colour<0)return P::Ambiguous;
  if(r.display!=2||r.colour!=waypoint_marker_colour){if(e.proven){entries_.erase(it);return P::Foreign;}return P::Ambiguous;}
  if(!identity(e,r,expected))return P::Ambiguous;
  e.proven=true;e.raw_cleanup=false;e.expected=expected;return P::Owned;
 }
 // The post-move witness may fail while its old proof must remain intact;
 // only a positively read-back move replaces the expected coordinates.
 bool moved(uint32_t h,Pose expected,const WaypointMarkerRead& r){auto it=entries_.find(h);if(it==entries_.end()||!it->second.proven||r.display!=2||r.colour!=waypoint_marker_colour||!identity(it->second,r,expected))return false;it->second.expected=expected;return true;}
 // Called only for a synchronous allocation or an already-proven marker.
 // Consume the raw cleanup exception even when the native delete fails.
 bool may_remove(uint32_t h,const WaypointMarkerRead& r){
  auto it=entries_.find(h);if(it==entries_.end())return false;
  auto& e=it->second;const bool raw=e.raw_cleanup;e.raw_cleanup=false;
  return identity(e,r,e.expected)&&(raw||(e.proven&&r.display==2&&r.colour==waypoint_marker_colour));
 }
 bool gone(uint32_t h,bool exists){if(exists)return false;entries_.erase(h);return true;}
};
// Packets arrive every 50-100 ms; easing towards the last one alone makes a
// remote player or car speed up and brake with every packet. Carry the measured
// velocity between packets (at most 250 ms, as in crmntt/gta-iv-coop
// plugin/source/interp.h @ 74fae3e, GPL-3.0) and ease only the remaining error.
class RemotePoseTrack {
 Pose last_{};Clock::time_point seen_{},frame_{};float vx_=0,vy_=0,vz_=0;bool started_=false;
public:
 Pose step(Pose current,const Pose& goal,Clock::time_point seen,Clock::time_point now){
  const auto far_apart=[](const Pose& a,const Pose& b,float d){const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z>d*d;};
  if(!started_||now<frame_||seen<seen_||goal.car!=last_.car||goal.vehicle!=last_.vehicle){started_=true;last_=goal;seen_=seen;frame_=now;vx_=vy_=vz_=0;return far_apart(current,goal,25.f)?goal:approach(current,goal,1.f);}
  if(seen!=seen_){
   const float dt=std::chrono::duration<float>(seen-seen_).count();
   if(dt>=.02f&&dt<=.6f&&!far_apart(goal,last_,90.f*dt+2.f)){
    const float k=std::clamp(dt*8.f,.35f,1.f);
    vx_+=((goal.x-last_.x)/dt-vx_)*k;vy_+=((goal.y-last_.y)/dt-vy_)*k;vz_+=((goal.z-last_.z)/dt-vz_)*k;
   }else if(dt>=.02f)vx_=vy_=vz_=0;
   if(dt>=.02f){last_=goal;seen_=seen;}
  }
  const float dt=std::clamp(std::chrono::duration<float>(now-frame_).count(),0.f,.1f);frame_=now;
  const float ahead=std::clamp(std::chrono::duration<float>(now-seen_).count(),0.f,.25f);
  Pose target=goal;target.x=last_.x+vx_*ahead;target.y=last_.y+vy_*ahead;target.z=last_.z+vz_*ahead;
  if(!valid(target)||far_apart(current,target,15.f))return goal;
  const bool moving=now-seen_<std::chrono::milliseconds(250);
  Pose next=current;if(moving){next.x+=vx_*dt;next.y+=vy_*dt;next.z+=vz_*dt;}
  next=approach(next,target,1.f-std::exp(-dt*10.f));return valid(next)?next:goal;
 }
 float speed()const{return std::sqrt(vx_*vx_+vy_*vy_+vz_*vz_);}
};
inline Pose approach(Pose a,Pose b,float t){t=std::clamp(t,0.0f,1.0f);float delta=std::remainder(b.h-a.h,360.f);return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,std::remainder(a.h+delta*t,360.f),b.car,b.owner,b.seat};}
}

/*
MIT License

Copyright (c) 2026 diegoredi and IV-COOP contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
// Included after llmp_native_net.h; no engine calls, no allocation authority.
namespace llmp_native {
struct NativeIdentityProof {
 uint32_t handle=0,model=0;EntityPoolLayout pool{};uint8_t kind=0;
 bool valid()const{return handle&&handle!=0xffffffffu&&model&&pool.pool&&(kind==WorldPed||kind==WorldVehicle);}
 friend bool operator==(const NativeIdentityProof&,const NativeIdentityProof&)=default;
};
// One native-identity ledger, keyed by sidecar scoped token, not position/model.
// This diagnostic pilot cannot create, move, enter, release or delete an entity.
class NativeIdentityAudit {
 using Projection=std::tuple<uint64_t,uint32_t,uint8_t>;
 struct Entry{NativeIdentityProof physical;Projection projection;Clock::time_point sampled{};bool lost=false;};
 uint64_t incarnation_=0,host_=0;uint32_t epoch_=0,commit_=0;
 std::vector<HostIdentityRow> previous_rows_;
 std::map<uint64_t,Entry> registry_;
 // A lookup index only (not another owner/controller).
 std::map<Projection,uint32_t> projection_handles_;
 static constexpr size_t limit=560;
 static Projection location(const HostIdentityRow& row){return {row.projection,row.serial,row.seat};}
 void lose(Entry& e){if(!e.lost)projection_handles_.erase(e.projection);e.lost=true;}
 bool reserved(const NativeIdentityProof& proof,uint64_t except)const{
  return std::any_of(registry_.begin(),registry_.end(),[&](const auto& item){return item.first!=except&&item.second.physical.kind==proof.kind&&item.second.physical.pool==proof.pool&&item.second.physical.handle==proof.handle;});
 }
 // Adapted directly from the guest-side handle migration in diegoredi/iv-coop
 // RageGameBridge::BindWorldVehicle (06741b5e0c63e21d58bf7e876d3283e82753828d,
 // src/game/rage_game_bridge.cpp 1874–1882). MIT notice in docs/third-party/
 // iv-coop-MIT.txt. In this pilot the destination is only the projection
 // lookup index: canonical registry ownership does not change, no game action.
 bool rekey(Entry& entry,const Projection& replacement){
  if(entry.projection==replacement)return true;
  const auto ambient=projection_handles_.find(entry.projection);
  if(ambient==projection_handles_.end()||ambient->second!=entry.physical.handle)return false;
  auto [tracked, inserted] = projection_handles_.try_emplace(replacement);
  if(!inserted)return false;
  tracked->second = ambient->second;
  projection_handles_.erase(ambient);
  entry.projection=replacement;return true;
 }
public:
 struct Stats{size_t current=0,rekeyed=0,blocked=0,unwitnessed=0;bool scoped=false;};
 void hold(){for(auto& item:registry_)lose(item.second);}
 // Sidecar/cut assembly can have a brief no-projection interval. Do not
 // credit it, and permanently lose continuity at the existing 250ms bound.
 void gap(Clock::time_point now){for(auto& item:registry_)if(now<item.second.sampled||now-item.second.sampled>std::chrono::milliseconds(250))lose(item.second);}
 template<class Observe> Stats frame(const std::optional<HostIdentityProjection>& projection,Clock::time_point now,Observe observe){
  Stats stats{};if(!projection){gap(now);return stats;}const auto& cut=*projection;
  if(!cut.incarnation||!cut.host||!cut.epoch||!cut.commit||cut.rows.size()>limit||!unique_host_identities(cut.rows)){hold();return stats;}
  if(incarnation_!=cut.incarnation||host_!=cut.host||epoch_!=cut.epoch){registry_.clear();projection_handles_.clear();incarnation_=cut.incarnation;host_=cut.host;epoch_=cut.epoch;commit_=0;previous_rows_.clear();}
  if(commit_&&int32_t(cut.commit-commit_)<0){hold();return stats;}
  auto rows=cut.rows;std::sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return a.token<b.token;});
  std::map<std::pair<uint64_t,uint8_t>,bool> seats;
  for(const auto& row:rows)if(row.seat!=255&&!seats.emplace(std::pair{row.projection,row.seat},true).second){hold();return stats;}
  if(commit_==cut.commit&&rows!=previous_rows_){hold();return stats;}
  commit_=cut.commit;previous_rows_=std::move(rows);stats.scoped=true;
  std::unordered_set<uint64_t> present;for(const auto& row:cut.rows)present.insert(row.token);
  for(auto& item:registry_)if(!present.count(item.first))lose(item.second);
  // Vehicles first; seat observations must correspond to exact witnessed car
  // and existing reciprocal occupant through the frame-supplied callback.
  std::map<uint64_t,NativeIdentityProof> observed;
  std::map<std::pair<uint8_t,uint32_t>,size_t> owners;
  for(uint8_t kind:{uint8_t(WorldVehicle),uint8_t(WorldPed)})for(const auto& row:cut.rows){if(row.kind!=kind)continue;
   const auto it=registry_.find(row.token);if(it!=registry_.end()&&it->second.lost)continue;
   const auto proof=observe(row);if(proof&&proof->valid()&&proof->kind==kind&&proof->model==row.model){observed.emplace(row.token,*proof);++owners[{kind,proof->handle}];}
  }
  for(uint8_t kind:{uint8_t(WorldVehicle),uint8_t(WorldPed)})for(const auto& row:cut.rows){if(row.kind!=kind)continue;
   auto it=registry_.find(row.token);if(it!=registry_.end()&&it->second.lost){++stats.blocked;continue;}
   const auto found=observed.find(row.token);const auto* proof=found==observed.end()?nullptr:&found->second;
   if(!proof||owners[{kind,proof->handle}]!=1||reserved(*proof,row.token)){
    if(it!=registry_.end()){lose(it->second);++stats.blocked;}else ++stats.unwitnessed;continue;
   }
   const auto key=location(row);
   if(it==registry_.end()){
    if(registry_.size()>=limit||projection_handles_.count(key)){++stats.blocked;continue;}
    registry_.emplace(row.token,Entry{*proof,key,now,false});projection_handles_.emplace(key,proof->handle);++stats.current;continue;
   }
   auto& entry=it->second;
   if(entry.physical!=*proof||now<entry.sampled||now-entry.sampled>std::chrono::milliseconds(250)){lose(entry);++stats.blocked;continue;}
   const bool changed=entry.projection!=key;
   if(!rekey(entry,key)){lose(entry);++stats.blocked;continue;}
   entry.sampled=now;++stats.current;if(changed)++stats.rekeyed;
  }
  return stats;
 }
};
// Observes normal game-owned vehicles only. Presence/appearance in a pool
// cut does not identify a safe replica allocator or transfer ownership.
class NativeVehiclePoolAudit {
 EntityPoolCut prior_{};Clock::time_point sampled_{};
public:
 enum class Result:uint8_t{Unavailable,PoolOnly,ExistingLocalCar,NewLocalGeneration};
 Result frame(bool ready,const EntityPoolCut& cut,const std::optional<NativeIdentityProof>& local,Clock::time_point now){
  if(!ready||!cut.complete()){prior_={};sampled_={};return Result::Unavailable;}
  const bool continuity=prior_.complete()&&sampled_!=Clock::time_point{}&&now>=sampled_&&now-sampled_<=std::chrono::milliseconds(250)&&EntityPoolReader::identity(prior_)==EntityPoolReader::identity(cut);
  Result result=Result::PoolOnly;
  if(local&&local->valid()&&local->kind==WorldVehicle&&local->pool==EntityPoolReader::identity(cut)&&cut.contains(local->handle))result=continuity&&!prior_.contains(local->handle)?Result::NewLocalGeneration:Result::ExistingLocalCar;
  prior_=cut;sampled_=now;return result;
 }
};
inline bool native_identity_audit_enabled(){const char* flag=std::getenv("LLMP_TEST_NATIVE_IDENTITY_AUDIT");return flag&&std::strcmp(flag,"1")==0;}
// Actual Mac frame entry point; fixture invokes this same function with a
// mock Client and readbacks. No default query or renderer/native action.
template<class ClientType,class Observe> NativeIdentityAudit::Stats native_identity_audit_frame(NativeIdentityAudit& registry,ClientType& client,bool ready,Clock::time_point now,Observe observe){
 if(!native_identity_audit_enabled()){registry.hold();return {};}
 if(!ready){registry.hold();return {};}
 client.poll_host_identity(now);
 const auto projection=client.host_identity_projection(now);
 return registry.frame(projection,now,[&](const HostIdentityRow& row){return observe(projection,row);});
}
} // namespace llmp_native

// Generated native builds opt in to linking the licensed core; standalone legacy
// fixtures and all unpatched consumers retain the exact original path.
#ifdef LLMP_UPSTREAM_MIRROR_BUILD
#include "llmp_upstream_world_mirror.h"
#else
namespace llmp_native {
template<class C> const std::vector<WorldEntity>& upstream_ambient_input(C& c,Clock::time_point){return c.world_entities;}
template<class C> void upstream_confirmed_driver(C&,uint64_t,uint64_t,uint64_t,uint32_t,uint64_t,uint32_t,uint32_t,uint32_t,Clock::time_point){}
template<class C> void upstream_forget_driver(C&){}
}
#endif
