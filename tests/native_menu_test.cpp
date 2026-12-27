#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <vector>
#include <iostream>
#include <limits>
#include <thread>
using namespace llmp_native;
static_assert(!replica_register_with_gta_network,
 "LLMP visuals are local replicas; GTA's native multiplayer registration must remain disabled");
void test_environment_sync(){
 const auto now=Clock::now();
 auto packet=environment_sample(7,3,1,true,23,59,3);
 std::memcpy(packet.data(),"LLS4DN00",8);
 EnvironmentState state{};assert(parse_host_environment(packet.data(),packet.size(),state)&&state.present&&state.hour==23&&state.minute==59&&state.weather==3);
 HostStoryState host{7,3,false,now};EnvironmentState current{};
 assert(accept_host_environment(current,state,host,now));
 assert(!accept_host_environment(current,state,host,now+std::chrono::seconds(1)));
 auto invalid=state;invalid.epoch=2;assert(!accept_host_environment(current,invalid,host,now));
 invalid=state;invalid.present=false;invalid.hour=invalid.minute=invalid.weather=0;
 assert(accept_host_environment(current,invalid,host,now+std::chrono::seconds(3)));
 assert(!accept_host_environment(current,state,host,now+std::chrono::seconds(3)));
 host.active=true;state.seq=2;assert(!accept_host_environment(current,state,host,now));host.active=false;
 assert(environment_clock_diff(23,59,0,1)==2);
 packet[25]=24;assert(!parse_host_environment(packet.data(),packet.size(),state));
 EnvironmentAccess access{true,true,true,true,true,true,true};assert(environment_allowed(access));
 for(int i=0;i<7;++i){auto local=access;switch(i){case 0:local.connected=false;break;case 1:local.outdoors=false;break;case 2:local.host_free_roam=false;break;case 3:local.local_free_roam=false;break;case 4:local.menu_clear=false;break;case 5:local.mini_clear=false;break;case 6:local.natives_ready=false;break;}assert(!environment_allowed(local));}
 EnvironmentFollower follower;EnvironmentState target{7,3,2,true,8,15,4,now};
 int clocks=0,weathers=0,releases=0;
 auto clock=[&](unsigned h,unsigned m){assert(h==8&&m==15);++clocks;};
 auto weather=[&](unsigned w){assert(w==4);++weathers;};auto release=[&]{assert(weathers==releases+1);++releases;};
 follower.tick(true,target,8,0,1,now,false,clock,weather,release);
 follower.tick(true,target,8,0,1,now+std::chrono::milliseconds(750),true,clock,weather,release);
 assert(clocks==1&&!weathers&&!releases);
 follower.tick(false,target,8,0,1,now+std::chrono::seconds(1),true,clock,weather,release);
 follower.tick(true,target,8,0,1,now+std::chrono::seconds(2),true,clock,weather,release); // same sequence cannot reapply
 assert(clocks==1&&!weathers&&!releases);
 target.seq=3;target.seen=now+std::chrono::seconds(2);
 follower.tick(true,target,8,0,1,target.seen,true,clock,weather,release);
 assert(clocks==2&&weathers==1&&releases==1); // no retained weather lease
 target.seq=4;follower.tick(true,target,8,0,1,now+std::chrono::seconds(6),true,clock,weather,release);
 assert(clocks==2&&weathers==1&&releases==1); // stale target never applied

}
void test_host_wanted_observation(){
 using namespace std::chrono;const auto now=Clock::now();HostStoryState host{7,3,false,now};
 auto b=wanted_sample(7,3,1,true,0);assert(b[24]==1&&b[25]==0);std::memcpy(b.data(),"LLPWDN00",8);put16(b.data()+26,300);
 HostWantedObservation v{},current{};assert(parse_host_wanted(b.data(),b.size(),v)&&v.present&&v.level==0&&v.age_ms==300);
 assert(accept_host_wanted(current,v,host,now)&&fresh_host_wanted(current,host,now+milliseconds(1100)));
 assert(!fresh_host_wanted(current,host,now+milliseconds(1200)));assert(!accept_host_wanted(current,v,host,now+milliseconds(1300)));
 auto bad=v;bad.epoch++;assert(!accept_host_wanted(current,bad,host,now));bad=v;bad.level=7;assert(!accept_host_wanted(current,bad,host,now));
 int rects=0,texts=0;std::string value;auto rect=[&](float,float,float,float,unsigned,unsigned,unsigned,unsigned){++rects;};auto text=[&](float,float,const std::string& line,float,unsigned,unsigned,unsigned){value=line;++texts;};
 assert(wanted_observation_detail(current,false)=="Observed: 0 / 6");draw_host_wanted_hud(current,false,rect,text);assert(rects==2&&texts==2&&value=="Observed: 0 / 6");
 auto clear=v;clear.present=false;clear.level=0;clear.age_ms=0;assert(accept_host_wanted(current,clear,host,now+milliseconds(100)));assert(!fresh_host_wanted(current,host,now+milliseconds(100)));
 assert(wanted_observation_detail(current,true)=="Nedostupne / neaktualni");draw_host_wanted_hud(current,true,rect,text);assert(rects==2&&texts==2);
 b[25]=7;assert(!parse_host_wanted(b.data(),b.size(),v));b[25]=6;put16(b.data()+26,1500);assert(!parse_host_wanted(b.data(),b.size(),v));
 b[24]=0;put16(b.data()+26,0);assert(!parse_host_wanted(b.data(),b.size(),v));b[25]=0;assert(parse_host_wanted(b.data(),b.size(),v));
}
void test_vehicle_replica_retirement() {
 Pose driver{0,0,0,0,3,7,0};
 assert(!retire_vehicle_replica(true,driver,3,true));
 assert(retire_vehicle_replica(false,driver,3,true)); // option turned off
 assert(retire_vehicle_replica(true,driver,3,false)); // invalid/reused handle
 assert(retire_vehicle_replica(true,driver,4,true)); // replaced car model
 driver.seat=1;
 assert(retire_vehicle_replica(true,driver,3,true)); // passenger
 driver={};
 assert(retire_vehicle_replica(true,driver,3,true)); // on foot
}
void test_remote_passenger_hold() {
 RemotePassengerHold hold;
 std::vector<bool> calls;
 const auto freeze=[&](bool value){calls.push_back(value);};
 hold.set(false,freeze); // A pedestrian we did not freeze.
 hold.set(true,freeze);  // Driver's car is unavailable.
 hold.set(true,freeze);  // Another update while the car is unavailable.
 hold.set(false,freeze); // Passenger pose changes to on foot.
 hold.set(false,freeze);
 hold.set(true,freeze);  // Another seat request.
 hold.set(false,freeze); // Seat becomes available.
 assert((calls==std::vector<bool>{true,false,true,false}));
}
void test_mission_cue_trace() {
 MissionCueTrace trace;
 int reads=0;
 auto native=[&](MissionCue value){return [&,value]{++reads;return value;};};
 assert(trace.sample(1,2,true,native(MissionCue::Playing))==MissionCue::NoChange);
 assert(trace.sample(1,0,true,native(MissionCue::Playing))==MissionCue::NoChange);
 assert(trace.sample(1,1,false,native(MissionCue::Playing))==MissionCue::NoChange);
 assert(reads==0);
 assert(trace.sample(1,1,true,native(MissionCue::Unavailable))==MissionCue::Unavailable);
 assert(trace.sample(1,1,true,native(MissionCue::Idle))==MissionCue::Idle);
 assert(trace.sample(1,1,true,native(MissionCue::Playing))==MissionCue::Playing);
 assert(trace.sample(1,1,true,native(MissionCue::Playing))==MissionCue::NoChange);
 assert(trace.sample(1,1,true,native(MissionCue::Idle))==MissionCue::Idle);
 assert(trace.sample(1,1,false,native(MissionCue::Idle))==MissionCue::NoChange);
 assert(trace.sample(1,1,true,native(MissionCue::Idle))==MissionCue::Idle);
 assert(trace.sample(3,3,true,native(MissionCue::Idle))==MissionCue::Idle);
 assert(reads==7);
 assert(mission_cue_message(MissionCue::NoChange)==nullptr);
}

void test_mission_cue_wire(){
 const auto now=Clock::now();HostStoryState host{42,3,false,now};
 auto p=mission_cue_packet(42,3,7,2);
 std::memcpy(p.data(),"LLS5DN00",8);HostMissionCue cue{},current{};
 assert(parse_host_mission_cue(p.data(),p.size(),cue));
 assert(cue.id==42&&cue.epoch==3&&cue.status==2);
 assert(accept_host_mission_cue(current,cue,host,now));
 assert(current_mission_cue(current,host,now)==2);
 assert(current_mission_cue(current,host,now+std::chrono::seconds(4))==0);
 auto wrong=cue;wrong.epoch=2;assert(!accept_host_mission_cue(current,wrong,host,now));
 auto replay=cue;replay.revision=6;replay.status=1;assert(!accept_host_mission_cue(current,replay,host,now));
 auto conflict=cue;conflict.status=1;assert(!accept_host_mission_cue(current,conflict,host,now));
 auto fresh=cue;fresh.revision=8;fresh.status=0;assert(accept_host_mission_cue(current,fresh,host,now));
 assert(current_mission_cue(current,host,now)==0);
 p[24]=3;assert(!parse_host_mission_cue(p.data(),p.size(),cue));
 p[24]=2;p[31]=1;assert(!parse_host_mission_cue(p.data(),p.size(),cue));
 assert(cue_wire_value(MissionCue::Playing)==2&&cue_wire_value(MissionCue::Idle)==1&&cue_wire_value(MissionCue::Unavailable)==0);
}
void test_ambient_parked_vehicle_visuals(){
 const auto now=Clock::now();HostStoryState host{42,3,false,now};
 assert(ambient_vehicle_host_allowed(true,42,host));
 assert(!ambient_vehicle_host_allowed(true,43,host));
 assert(ambient_vehicle_guest_allowed(true,43,host));
 host.active=true;assert(!ambient_vehicle_guest_allowed(true,43,host));host.active=false;
 AmbientVehicleVisuals visuals;int created=0,moved=0,released=0;bool occupied=false;
 auto create=[&](const WorldEntity&){++created;return uint32_t(100);};
 auto usable=[&](uint32_t h,uint32_t model){return h==100&&car_id(model)&&!occupied;};
 auto move=[&](uint32_t,const WorldEntity&){++moved;};
 auto release=[&](uint32_t h,uint32_t){assert(h==100);++released;};
 WorldEntity parked{};parked.id=11;parked.owner=42;parked.kind=WorldVehicle;parked.op=WorldSpawn;parked.model=car_hash(1);parked.x=10;parked.seen=now;
 auto fake=parked;fake.id=12;fake.owner=99;
 auto bad=parked;bad.id=13;bad.model=13; // neither a listed vehicle nor a model hash
 visuals.tick(true,42,{parked,fake,bad},now,create,usable,move,release);
 assert(created==1&&moved==1&&visuals.uses(100));
 occupied=true;visuals.tick(true,42,{parked},now+std::chrono::milliseconds(20),create,usable,move,release);
 assert(released==1&&!visuals.uses(100));
 occupied=false;visuals.tick(true,42,{parked},now+std::chrono::seconds(1),create,usable,move,release);
 assert(created==1&&moved==1); // occupied replica retired, not recreated
 parked.op=WorldDespawn;visuals.tick(true,42,{parked},now+std::chrono::seconds(1),create,usable,move,release);
 parked.op=WorldSpawn;parked.id=14;parked.seen=now+std::chrono::seconds(1);
 visuals.tick(true,42,{parked},parked.seen,create,usable,move,release);assert(created==2);
 visuals.tick(false,42,{parked},parked.seen,create,usable,move,release);assert(released==2);
}
void test_host_pedestrian_visuals(){
 const auto now=Clock::now();AmbientPedVisuals peds;int created=0,moved=0,released=0;
 auto create=[&](const WorldEntity&){return uint32_t(100+(++created));};
 auto usable=[](uint32_t h,uint32_t model){return h>=101&&model==123;};
 auto move=[&](uint32_t,const WorldEntity&){++moved;};
 auto release=[&](uint32_t,uint32_t){++released;};
 WorldEntity ped{};ped.id=80;ped.owner=42;ped.kind=WorldPed;ped.op=WorldSpawn;ped.flags=world_host_visual_ped;ped.model=123;ped.seen=now;
 auto old=ped;old.id=81;old.flags=0;auto guest=ped;guest.id=82;guest.owner=43;
 peds.tick(true,42,{ped,old,guest},now,create,usable,move,release);
 assert(created==1&&moved==1&&peds.uses(101));
 peds.tick(true,42,{ped},now+std::chrono::seconds(4),create,usable,move,release);
 assert(released==1&&!peds.uses(101));
 ped.id=90;ped.seen=now+std::chrono::seconds(4);
 peds.tick(true,42,{ped},ped.seen,create,usable,move,release);assert(created==2);
 peds.tick(false,42,{ped},ped.seen,create,usable,move,release);assert(released==2);
 std::vector<WorldEntity> many;for(uint64_t j=1;j<=20;++j){auto e=ped;e.id=j;many.push_back(e);}
 peds.tick(true,42,many,ped.seen,create,usable,move,release);assert(created==11);
 peds.tick(true,99,{},ped.seen,create,usable,move,release);assert(released==11);
 peds.tick(false,99,{},ped.seen,create,usable,move,release);assert(released==11);
}
void test_remote_motion_plan(){
 using namespace std::chrono;
 const auto now=Clock::now();Pose g{1,2,3,10};WorldEntity e{};e.id=e.owner=7;e.kind=WorldPlayer;e.op=WorldSpawn;e.seen=now;e.x=g.x;e.y=g.y;e.z=g.z;
 auto plan=[&](bool aim=true){return remote_motion_plan(g,e,now,now,aim);};
 assert(plan().mode==RemoteMotion::Idle);
 e.vx=1.5f;auto p=plan();assert(p.mode==RemoteMotion::Walk&&p.target.x>g.x&&p.target.z==g.z);
 e.vx=3.f;assert(plan().mode==RemoteMotion::Run);e.vx=8.f;p=plan();assert(p.mode==RemoteMotion::Sprint&&p.target.x<=g.x+2.01f);
 e.state=32;assert(plan().mode==RemoteMotion::Sprint);e.vx=0;assert(plan().mode==RemoteMotion::Aim&&plan(false).mode==RemoteMotion::Idle);
 e.vx=6.f;e.state=16;assert(!plan().follow_pose);e.state=64;assert(plan().follow_pose&&plan().mode==RemoteMotion::Idle);e.state=128;assert(!plan().follow_pose);
 e.state=world_player_motion_stale;assert(plan().mode==RemoteMotion::Idle&&plan().follow_pose);
 e.state=0;e.vz=4.f;assert(!plan().follow_pose);e.vz=0;e.vx=13.f;assert(!plan().follow_pose);
 e.vx=3.f;e.x+=7;assert(plan().mode==RemoteMotion::Idle);e.x=g.x;e.seen=now-seconds(1);assert(plan().mode==RemoteMotion::Idle);
 e.seen=now;assert(!remote_motion_plan(g,e,now-seconds(1),now,true).follow_pose);
 RemoteTaskCadence c;assert(c.due(RemoteMotion::Walk,now));assert(!c.due(RemoteMotion::Walk,now+milliseconds(50)));
 assert(!c.due(RemoteMotion::Sprint,now+milliseconds(60)));assert(c.due(RemoteMotion::Sprint,now+milliseconds(200)));assert(c.due(RemoteMotion::Idle,now+milliseconds(210)));
 assert(!c.due(RemoteMotion::Run,now+milliseconds(220)));assert(!c.due(RemoteMotion::Idle,now+seconds(2)));c.reset();assert(c.due(RemoteMotion::Idle,now+seconds(3)));
}
void test_remote_motion_native_dispatch(){
 using namespace std::chrono;
 const auto now=Clock::now();Pose goal{10,20,3,90},here=goal;WorldEntity e{};e.id=e.owner=7;e.kind=WorldPlayer;e.op=WorldSpawn;e.x=goal.x;e.y=goal.y;e.z=goal.z;
 RemoteTaskCadence c;Clock::time_point last_visual{};std::vector<uint32_t> motions;int clears=0,aims=0,headings=0,corrections=0,reads=0;
 auto dispatch=[&](Clock::time_point at,Clock::time_point pose_seen){
  const auto plan=remote_motion_plan(goal,e,pose_seen,at,true);
  dispatch_remote_foot(plan,goal,at,c,last_visual,
    [&](Pose dest,uint32_t mode,uint32_t timeout){assert(timeout==700&&dest.z==goal.z);motions.push_back(mode);},
    [&](Pose dest,uint32_t timeout){assert(timeout==600&&std::abs(dest.x-2)<.01f);++aims;},
    [&](){++clears;},[&](){++reads;return here;},[&](float h){assert(h==90);++headings;},[&](Pose dest){assert(dest.x==goal.x&&dest.y==goal.y);++corrections;});
 };
 e.seen=now;e.vx=1.2f;dispatch(now,now);assert(motions==std::vector<uint32_t>{2});
 e.vx=3.f;dispatch(now+milliseconds(50),now);assert(motions.size()==1&&reads==1);
 e.seen=now+milliseconds(200);dispatch(e.seen,e.seen);assert((motions==std::vector<uint32_t>{2,3}));
 e.vx=6.f;e.seen=now+milliseconds(400);dispatch(e.seen,e.seen);assert((motions==std::vector<uint32_t>{2,3,4}));
 // A new receive timestamp cannot turn an authoritative stale marker into a task.
 e.state=world_player_motion_stale;e.seen=now+milliseconds(410);here.x=8.5f;dispatch(e.seen,e.seen);assert(clears==1&&motions.size()==3);
 dispatch(now+milliseconds(510),now+milliseconds(510));assert(clears==1&&corrections==1&&headings==1);
 e.state=32;e.vx=0;e.seen=now+milliseconds(700);here=goal;dispatch(e.seen,e.seen);assert(aims==1);
 // No new task, heading or transform after LLN3 pose expiration.
 const auto nreads=reads;dispatch(now+seconds(2),now);assert(clears==2&&aims==1&&reads==nreads);
}

void test_trainer_frame_keys(){
 MenuKeyEdges edges;TrainerKeyFrame frame;std::array<bool,256> physical{};
 auto sample=[&](){frame.sample([&](int vk){return edges.pressed(vk,physical[vk]);});};
 physical[0x0d]=true;sample();assert(frame.pressed(0x0d));
 // Enter stays held while F4 opens: only F4 is a new edge.
 physical[0x73]=true;sample();assert(frame.pressed(0x73));assert(!frame.pressed(0x0d));
 sample();assert(!frame.pressed(0x73)&&!frame.pressed(0x0d));
 physical[0x0d]=false;sample();physical[0x0d]=true;sample();assert(frame.pressed(0x0d));
 physical[0x78]=true;sample();assert(frame.pressed(0x78));sample();assert(!frame.pressed(0x78));
 assert(!frame.pressed(-1)&&!frame.pressed(256));
}
void test_avatar_preference_and_hud(){
 AvatarPreference p;assert(p.advertised(123,[](uint32_t){return true;})==123);
 assert(p.choose(1));assert(p.advertised(123,[](uint32_t){return false;})==123);
 assert(p.advertised(123,[](uint32_t){return true;})==avatar_hash("IG_ROMAN"));
 assert(!p.choose(99)&&p.selected==1);assert(p.choose(0));
 assert(p.advertised(123,[](uint32_t){return true;})==123);
 unsigned count=0;auto rect=[&](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
  assert(std::isfinite(x)&&std::isfinite(y)&&w>0&&h>0);assert(r<=255&&g<=255&&b<=255&&a<=255);++count;
 };
 HudTheme::panel_frame(rect,.625f,.12f,.335f,.72f,.5f);assert(count==6); // shadow, panel, header, inset, accent, divider
 HudTheme::selection(rect,.64f,.3f,.30f,.04f,.5f,.5f);assert(count==9);
}
// A disposable loopback discovery responder exercises the actual F10 row
// pipeline. No fake production servers, user data or gameplay connection.
static void test_server_browser_rows(){
#ifdef _WIN32
 WSADATA w{};assert(!WSAStartup(MAKEWORD(2,2),&w));
#endif
 Socket fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);assert(fd!=invalid);
 sockaddr_in local_address{};local_address.sin_family=AF_INET;
 local_address.sin_addr.s_addr=htonl(0x7f000001u);local_address.sin_port=htons(27891);
 assert(::bind(fd,reinterpret_cast<sockaddr*>(&local_address),sizeof local_address)==0&&nonblocking(fd));
 Client c;Menu menu;menu.init("127.0.0.1",27890,true,DiscoveryScope::LoopbackOnly);
 std::vector<std::string> labels;const auto initial=Clock::now();
 auto frame=[&](int key,Clock::time_point now=Clock::now()){
  labels.clear();menu.frame(c,now,[&](int code){return key==code;},
   [](float x,float y,float width,float height,unsigned r,unsigned g,unsigned b,unsigned a){
    assert(std::isfinite(x)&&std::isfinite(y)&&width>0&&height>0);
    assert(x>=0&&y>=0&&x+width<=1.f&&y+height<=1.f&&r<256&&g<256&&b<256&&a<256);
   },[&](float x,float y,const std::string& value,float scale,unsigned,unsigned,unsigned){
    assert(x>=0&&x<1&&y>=0&&y<1&&scale>0&&value.size()<128&&x+F10Layout::estimate(value,scale)<=.916f);labels.push_back(value);assert(labels.size()<=F10Layout::text_budget);
   });
 };
 auto has=[&](const std::string& value){return std::find(labels.begin(),labels.end(),value)!=labels.end();};
 std::array<uint8_t,24> query{};sockaddr_in source{};
#ifdef _WIN32
 int len=sizeof source;
#else
 socklen_t len=sizeof source;
#endif
 // A programmatic menu open (native startup, not F10) must not send
 // discovery at all. The loopback responder should have nothing queued.
 menu.toggle();assert(menu.open());
 assert(recvfrom(fd,reinterpret_cast<char*>(query.data()),int(query.size()),0,reinterpret_cast<sockaddr*>(&source),&len)<0);
 menu.toggle();assert(!menu.open());
 frame(0x79);assert(menu.open()&&!menu.active());
 auto reply_scan=[&](bool names=false){
  const auto deadline=Clock::now()+std::chrono::seconds(2);
  bool responded=false;
  while(Clock::now()<deadline&&!responded){
   auto n=recvfrom(fd,reinterpret_cast<char*>(query.data()),int(query.size()),0,reinterpret_cast<sockaddr*>(&source),&len);
   if(n==static_cast<decltype(n)>(query.size())&&std::memcmp(query.data(),"LLN3FIND",8)==0){
    std::array<uint8_t,32> reply{};std::memcpy(reply.data(),"LLN3HERE",8);
    std::copy(query.begin()+8,query.end(),reply.begin()+8);
    reply[24]=127;reply[27]=1;reply[31]=4;
    auto send_reply=[&](unsigned port,unsigned players){
     reply[28]=uint8_t(port>>8);reply[29]=uint8_t(port);reply[30]=uint8_t(players);
     assert(sendto(fd,reinterpret_cast<const char*>(reply.data()),int(reply.size()),0,reinterpret_cast<sockaddr*>(&source),len)==static_cast<int>(reply.size()));
    };
    send_reply(37990,2);send_reply(37991,4);send_reply(37992,1);responded=true;
   }else std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  assert(responded);
  while(Clock::now()<deadline){frame(0);if(has("127.0.0.1:37990")&&has("127.0.0.1:37991")&&has("127.0.0.1:37992"))break;std::this_thread::sleep_for(std::chrono::milliseconds(2));}
  assert(has("127.0.0.1:37990")&&has("127.0.0.1:37991")&&has("127.0.0.1:37992"));
  if(!names)return;
  const auto legacy=query;bool named=false;
  while(Clock::now()<deadline&&!named){
   frame(0);
   const auto n=recvfrom(fd,reinterpret_cast<char*>(query.data()),int(query.size()),0,reinterpret_cast<sockaddr*>(&source),&len);
   if(n==static_cast<int>(query.size())&&std::memcmp(query.data(),"LLN3NAME",8)==0){
    assert(!std::equal(query.begin()+8,query.end(),legacy.begin()+8));
    auto send_name=[&](unsigned port,unsigned false_count,std::string_view title){
     std::vector<uint8_t> reply(32);std::memcpy(reply.data(),"LLN3NAMR",8);
     std::copy(query.begin()+8,query.end(),reply.begin()+8);
     reply[24]=127;reply[27]=1;reply[28]=uint8_t(port>>8);reply[29]=uint8_t(port);reply[30]=uint8_t(false_count);reply[31]=4;
     reply.push_back(uint8_t(title.size()));reply.insert(reply.end(),title.begin(),title.end());
     assert(sendto(fd,reinterpret_cast<const char*>(reply.data()),int(reply.size()),0,reinterpret_cast<sockaddr*>(&source),len)==static_cast<int>(reply.size()));
    };
    send_name(37990,4,"North Liberty 2");send_name(37991,0,"Full City");named=true;
   }else std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  assert(named);
  while(Clock::now()<deadline){frame(0);if(has("North Liberty 2")&&has("Full City"))break;std::this_thread::sleep_for(std::chrono::milliseconds(2));}
  assert(has("North Liberty 2")&&has("Full City")&&has("127.0.0.1:37992"));
  bool old_capacity=false,old_full=false;
  for(const auto& value:labels){if(value.starts_with("127.0.0.1:37990   /   2/4"))old_capacity=true;
   if(value.starts_with("127.0.0.1:37991   /   4/4"))old_full=true;}
  assert(old_capacity&&old_full);
 };
 reply_scan();
 bool count_seen=false,full_seen=false;
 for(const auto& value:labels){if(value.starts_with("2/4   "))count_seen=true;if(value.starts_with("4/4   "))full_seen=true;}
 assert(has("FULL")&&has("AVAILABLE")&&has("CONNECTION"));
 assert(count_seen&&full_seen);
 for(int i=0;i<4;i++)frame(0x28); // focus full discovery row
 frame(0x0d);assert(menu.open()&&!menu.active()); // full is informational
 frame(0x26); // focus available endpoint
 // Expired snapshots must not perform an accidental join from the old row.
 frame(0,initial+std::chrono::seconds(20));
 assert(has("No current LAN results")&&!has("127.0.0.1:37990"));
 frame(0x0d,initial+std::chrono::seconds(20));assert(menu.open()&&!menu.active());
 frame(0x79,initial+std::chrono::seconds(20));assert(!menu.open());
 // Drain duplicate requests from the retired scan. The new scan must use
 // a fresh challenge and an explicit Enter on its presented result.
 while(recvfrom(fd,reinterpret_cast<char*>(query.data()),int(query.size()),0,reinterpret_cast<sockaddr*>(&source),&len)>=0){}
 frame(0x79);reply_scan(true);
 for(int i=0;i<3;i++)frame(0x28); // focus available discovery row
 frame(0x0d);assert(!menu.open()&&menu.active()&&menu.target().port==37990&&menu.target().ip=="127.0.0.1");
 // In a pending session, the real discovery rows remain visible but another
 // available relay cannot silently replace the target. Current row is labeled.
 frame(0x79);reply_scan(true);
 assert(has("Connection in progress"));
 bool current_seen=false,locked_seen=false;
 for(const auto& value:labels){if(value.starts_with("127.0.0.1:37990   /   2/4"))current_seen=true;
  if(value.starts_with("1/4   "))locked_seen=true;}
 assert(has("CURRENT")&&has("DISCONNECT FIRST"));
 assert(current_seen&&locked_seen);
 for(int i=0;i<5;i++)frame(0x28); // another available server, but locked
 frame(0x0d);assert(menu.active()&&menu.open()&&menu.target().port==37990);
 frame(0x26);frame(0x26); // back to CURRENT endpoint
 frame(0x0d);frame(0);assert(menu.active()&&menu.open()&&has("SESSION CONTROLS"));
 close_socket(fd);
#ifdef _WIN32
 WSACleanup();
#endif
}
int main(){
 test_avatar_preference_and_hud();
 test_server_browser_rows();
 test_trainer_frame_keys();
 test_mission_cue_trace();
 test_mission_cue_wire();
 test_ambient_parked_vehicle_visuals();
 test_host_pedestrian_visuals();
 test_remote_motion_plan();
 test_remote_motion_native_dispatch();
 test_remote_passenger_hold();
 test_vehicle_replica_retirement();
 test_environment_sync();
 test_host_wanted_observation();
 assert(menu_toggle_key(0x79));
 assert(!menu_toggle_key(0x73)); // F4 belongs to the trainer, not the multiplayer menu
 Menu m;Client c;m.init("192.168.0.10",27890,true,DiscoveryScope::LoopbackOnly);
 int pressed=0;std::vector<std::string> labels;
 auto key=[&](int k){return k==pressed;};
 auto rect=[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){};
 auto text=[&](float,float,const std::string& s,float,unsigned,unsigned,unsigned){labels.push_back(s);};
 auto frame=[&](int k){pressed=k;labels.clear();m.frame(c,Clock::now(),key,rect,text);};
 frame(0);assert(!m.open()&&!m.active());
 frame(0x79);assert(m.open()&&!m.active()&&!labels.empty());
 auto has_label=[&](const std::string& value){return std::find(labels.begin(),labels.end(),value)!=labels.end();};
 assert(has_label("SERVERS")&&has_label("SESSION")&&has_label("SETTINGS"));
 assert(has_label("LAN SERVER BROWSER")&&has_label("Quick connect"));
 assert(has_label("PRIVATE LAN / COMMUNITY LOCKED")&&has_label("NOT CONNECTED"));
 assert(has_label("Players seen: --   RTT --")); // never invent a player count
 assert(has_label("Open desktop launcher first")); // visibly unavailable hosting
 // Right enters stable Session tab; permission controls cannot be opened
 // without a live LAN session. Enter on the informational row does nothing.
 frame(0x27);assert(has_label("SESSION CONTROLS")&&has_label("Permissions"));
 frame(0x28);frame(0x0d);assert(has_label("SESSION CONTROLS")&&!m.active());
 frame(0x27);assert(has_label("Vehicle replication")&&has_label("Network diagnostics"));
 frame(0x27);assert(has_label("LAN SERVER BROWSER")); // tabs wrap
 frame(0x0d);assert(!m.open()&&m.active());
 frame(0x79);assert(m.open()&&has_label("WAITING FOR RELAY"));
 frame(0x27);
 for(int i=0;i<5;i++)frame(0x28);
 frame(0x0d);assert(!m.active()&&m.open());
 frame(0);assert(has_label("LAN SERVER BROWSER")&&has_label("Disconnected"));
 frame(0x79);assert(!m.open()&&labels.empty());
 std::array<uint8_t,24> q{};std::memcpy(q.data(),"LLN3FIND",8);
 uint8_t b[32]{};std::memcpy(b,"LLN3HERE",8);b[24]=192;b[25]=168;b[26]=0;b[27]=10;b[28]=0x6c;b[29]=0xf2;b[30]=2;b[31]=4;
 Endpoint ep;assert(parse_discovery(b,sizeof b,q,0xc0a8000a,12,ep));
 assert(ep.ip=="192.168.0.10"&&ep.port==27890&&ep.count==2);
 b[8]=1;assert(!parse_discovery(b,sizeof b,q,0xc0a8000a,12,ep));
 // An unavailable host command is informational and cannot start a join.
 frame(0x79);frame(0x28);frame(0x28);frame(0x0d);assert(m.open()&&!m.active());
 frame(0x79);assert(!m.open());
 // Host command is written atomically, and Join is activated only after a request is queued.
 auto path=std::filesystem::temp_directory_path()/("llmp-menu-test-"+std::to_string(Clock::now().time_since_epoch().count()));
 m.controls("127.0.0.1",27890,path,"0123456789abcdef0123456789abcdef");
 frame(0x79);frame(0x28);frame(0x28);frame(0x0d);
 assert(m.active()&&m.target().ip=="127.0.0.1"&&std::filesystem::exists(path));
 std::ifstream req(path);std::string token,action;std::getline(req,token);std::getline(req,action);
 assert(token=="0123456789abcdef0123456789abcdef"&&action=="host");req.close();std::filesystem::remove(path);
 // LLW1 world-entity record codec and stable local entity lifecycle.
 WorldEntity world{};world.id=0x100000001ull;world.owner=world.id;world.kind=WorldPlayer;world.op=WorldSpawn;
 world.model=0x12345678;world.x=12.5f;world.y=-4.25f;world.z=7.f;world.heading=90.f;
 world.vx=1.5f;world.vy=-.25f;world.health=100;world.state=3;world.animation=0xabcdef01;
 std::array<uint8_t,world_record_size> wire{};encode_world_record(wire.data(),world);
 WorldEntity decoded{};assert(decode_world_record(wire.data(),decoded));
 assert(decoded.id==world.id&&decoded.owner==world.owner&&decoded.model==world.model);
 assert(decoded.x==world.x&&decoded.vx==world.vx&&decoded.state==world.state&&decoded.animation==world.animation);
 world.x=std::numeric_limits<float>::quiet_NaN();assert(!valid_world(world));
 Client tracker;assert(tracker.open("127.0.0.1",27890));tracker.begin_world_scan();
 const auto stable=tracker.track_local_entity(WorldPed,1234);assert(stable!=0);tracker.end_world_scan();
 tracker.begin_world_scan();assert(tracker.track_local_entity(WorldPed,1234)==stable);tracker.end_world_scan();
 tracker.begin_world_scan();assert(tracker.end_world_scan().empty());
 tracker.begin_world_scan();assert(tracker.end_world_scan().empty());
 tracker.begin_world_scan();auto gone=tracker.end_world_scan();assert(gone.size()==1&&gone[0].id==stable&&gone[0].op==WorldDespawn);
 tracker.disconnect();
 uint64_t who=0;std::string nick;auto names=nickname_packet(7,"Player_2",true);
 assert(parse_nickname(names.data(),names.size(),true,who,nick)&&who==7&&nick=="Player_2");
 assert(!valid_nickname("~r~")&&!valid_nickname(" leading")&&!valid_nickname(std::string(25,'a')));
 names.back()=1;assert(!parse_nickname(names.data(),names.size(),true,who,nick));
 assert(c.set_nickname("Martin")&&!c.set_nickname("bad\nname")&&c.nickname()=="Martin");
 MenuKeyEdges first_key,second_key;assert(first_key.pressed(13,true)&&second_key.pressed(13,true)&&!first_key.pressed(13,true));
 HostStoryState story{};std::array<uint8_t,story_packet_size> state{};std::memcpy(state.data(),"LLS1DN00",8);put64(state.data()+8,123);state[19]=2;state[20]=1;
 assert(parse_host_story(state.data(),state.size(),story)&&story.id==123&&story.epoch==2&&story.active);
 state[21]=1;assert(!parse_host_story(state.data(),state.size(),story));
 const auto storyNow=Clock::now();
 HostStoryState latest{};
 assert(accept_host_story(latest,{123,2,true},storyNow));
 assert(!accept_host_story(latest,{123,2,false},storyNow+std::chrono::milliseconds(500)));
 assert(accept_host_story(latest,{123,2,true},storyNow+std::chrono::seconds(1)));
 assert(accept_host_story(latest,{0,3,false},storyNow+std::chrono::seconds(2)));
 assert(!accept_host_story(latest,{123,2,true},storyNow+std::chrono::seconds(10)));
 assert(latest.id==0&&latest.epoch==3&&!latest.active);
 assert(accept_host_story(latest,{124,4,false},storyNow+std::chrono::seconds(10)));
 assert(!accept_host_story(latest,{0,3,false},storyNow+std::chrono::seconds(11)));
 latest={124,0xffffffffu,true,storyNow};
 assert(accept_host_story(latest,{0,1,false},storyNow+std::chrono::seconds(1)));
 assert(!accept_host_story(latest,{124,0xffffffffu,true},storyNow+std::chrono::seconds(2)));
 // The old relay has no story reply, but an explicit unknown or remote host
 // must never let a guest resume publishing ambient entities, even after TTL.
 assert(!ambient_publish_authorized(0,{}));
 assert(ambient_publish_authorized(123,{}));
 assert(ambient_publish_authorized(123,{123,4,false,storyNow}));
 assert(!ambient_publish_authorized(123,{124,4,false,storyNow}));
 assert(!ambient_publish_authorized(123,{0,5,false,storyNow}));
 assert(!ambient_scan_due(false,{},storyNow));
 assert(!ambient_scan_due(false,storyNow-std::chrono::seconds(10),storyNow));
 assert(ambient_scan_due(true,{},storyNow));
 assert(!ambient_scan_due(true,storyNow-std::chrono::milliseconds(299),storyNow));
 assert(ambient_scan_due(true,storyNow-std::chrono::milliseconds(300),storyNow));
 Client ambientTracker;assert(ambientTracker.open("127.0.0.1",37998));
 const auto oldPed=ambientTracker.track_local_entity(WorldPed,10);
 const auto oldVehicle=ambientTracker.track_local_entity(WorldVehicle,10);
 assert(oldPed&&oldVehicle&&oldPed!=oldVehicle);
 ambientTracker.forget_local_entities(WorldPed);
 const auto newPed=ambientTracker.track_local_entity(WorldPed,10);
 assert(newPed&&newPed!=oldPed&&newPed!=oldVehicle);
 assert(ambientTracker.track_local_entity(WorldVehicle,10)==oldVehicle);
 ambientTracker.disconnect();
 MissionObservation observer;
 observer.observe("main",storyNow);observer.observe("ROMAN2",storyNow);
 assert(observer.candidate(true,storyNow)==2);
 observer.observe("roman3",storyNow+std::chrono::milliseconds(500));
 assert(observer.candidate(true,storyNow+std::chrono::seconds(1))==0);
 assert(observer.candidate(true,storyNow+std::chrono::milliseconds(1700))==3);
 assert(observer.candidate(false,storyNow+std::chrono::milliseconds(1700))==0);
 assert(observer.candidate(true,storyNow+std::chrono::milliseconds(1800))==0);
 assert(mission_script_label(8)=="roman8m"&&mission_script_label(0).empty()&&mission_script_label(15)=="vlad1"&&mission_script_label(33)=="michelle1"&&mission_script_label(34)=="manny1"&&mission_script_label(85)=="finale2"&&mission_script_label(86).empty());
 auto missionWire=mission_candidate_packet(123,4,0x10203040,2);
 assert(std::memcmp(missionWire.data(),"LLS3UP00",8)==0&&missionWire[19]==4&&missionWire[20]==0x10&&missionWire[23]==0x40&&missionWire[24]==2);
 std::memcpy(missionWire.data(),"LLS3DN00",8);HostMissionCandidate observed{},decodedMission{};
 assert(parse_host_mission_candidate(missionWire.data(),missionWire.size(),decodedMission));
 const HostStoryState hostActive{123,4,true,storyNow};
 assert(accept_host_mission_candidate(observed,decodedMission,hostActive,storyNow));
 auto olderMission=decodedMission;olderMission.seq--;
 assert(!accept_host_mission_candidate(observed,olderMission,hostActive,storyNow+std::chrono::seconds(1)));
 auto wrongEpoch=decodedMission;wrongEpoch.epoch++;
 assert(!accept_host_mission_candidate(observed,wrongEpoch,hostActive,storyNow));
 auto conflictingMission=decodedMission;conflictingMission.candidate=3;
 assert(!accept_host_mission_candidate(observed,conflictingMission,hostActive,storyNow));
 auto cleared=decodedMission;cleared.candidate=0;cleared.seq++;
 assert(accept_host_mission_candidate(observed,cleared,hostActive,storyNow+std::chrono::seconds(1)));
 missionWire[25]=1;assert(!parse_host_mission_candidate(missionWire.data(),missionWire.size(),decodedMission));
 auto sample=story_sample(123,true);assert(get64(sample.data()+8)==123&&sample[16]==1);
 auto sequenced=story_sample_sequenced(123,true,0x12345678u);assert(std::memcmp(sequenced.data(),"LLS1UP01",8)==0&&get64(sequenced.data()+8)==123&&sequenced[16]==1&&sequenced[17]==0x12&&sequenced[18]==0x34&&sequenced[19]==0x56&&sequenced[20]==0x78&&!sequenced[21]&&!sequenced[22]&&!sequenced[23]);
 auto wp=waypoint_sample(123,1,true,Pose{10.f,20.f,30.f,0.f});std::memcpy(wp.data(),"LLS2DN00",8);HostWaypoint mark{};
 assert(parse_host_waypoint(wp.data(),wp.size(),mark)&&mark.id==123&&mark.present&&mark.pose.x==10.f);
 wp[21]=1;assert(!parse_host_waypoint(wp.data(),wp.size(),mark));
 WorldChunkWindow chunks;assert(chunks.accept(0xffffffffu,1,2));assert(chunks.accept(0xffffffffu,0,2));assert(!chunks.accept(0xffffffffu,0,2));assert(!chunks.accept(0xffffffffu,0,3));assert(chunks.accept(0,0,1));assert(!chunks.accept(0xffffffffu,1,2));assert(!chunks.accept(1,0,41));assert(chunks.accept(1,0,1));
 // Coordinate markers survive distant avatars and are removed on stale/disconnect.
 PeerMapMarkers markers;std::array<Remote,4> remote{};auto now=Clock::now();
 remote[0].id=42;remote[0].goal={1000.f,2000.f,30.f,90.f};remote[0].seen=now;
 unsigned made=0,updated=0,removed=0;bool live=false;
 auto create=[&](const Pose& p){assert(p.x>=1000.f);++made;live=true;return 7u;};
 auto update=[&](uint32_t h,const Pose& p){assert(h==7&&p.x==1001.f);++updated;};
 auto remove=[&](uint32_t h){assert(h==7);++removed;live=false;};
 auto exists=[&](uint32_t h){return live&&h==7;};
 markers.tick(remote,true,now,create,update,remove,exists,[&](uint32_t h,Pose){return exists(h);});assert(made==1);
 remote[0].goal.x=1001.f;
 markers.tick(remote,true,now+std::chrono::milliseconds(100),create,update,remove,exists,[&](uint32_t h,Pose){return exists(h);});assert(updated==0);
 markers.tick(remote,true,now+std::chrono::milliseconds(300),create,update,remove,exists,[&](uint32_t h,Pose){return exists(h);});assert(updated==1);
 markers.tick(remote,true,now+std::chrono::seconds(4),create,update,remove,exists,[&](uint32_t h,Pose){return exists(h);});assert(removed==1);
 remote[0].seen=now+std::chrono::seconds(4);markers.tick(remote,true,remote[0].seen,create,update,remove,exists,[&](uint32_t h,Pose){return exists(h);});assert(made==2);
 markers.tick(remote,false,remote[0].seen,create,update,remove,exists,[&](uint32_t h,Pose){return exists(h);});assert(removed==2);
 c.disconnect();assert(!c.connected(Clock::now())&&c.identity()==0&&c.ping_ms()==-1);
 std::cout<<"Native menu state and discovery parser checks passed\n";
}
