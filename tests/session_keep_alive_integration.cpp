// SPDX-License-Identifier: GPL-3.0-only
// A paused game or a cutscene must not end the session or the mission attempt,
// and must not pretend that anything was observed. Real clients and relay.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){
 if(argc!=2&&argc!=3)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));Client host,guest;Pose hp{10,10,5,90},gp{15,15,5,0};
 enum{Play,Cutscene,Nothing} mode=Play;bool mission=false,known=true;std::vector<Pose> seen;
 auto step=[&]{const auto now=Clock::now();
  if(mode==Play){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(mission,now);host.send_mission_candidate(mission?1:0,now);
   WorldEntity e{};e.id=e.owner=host.identity();e.kind=WorldPlayer;e.op=WorldSpawn;e.model=100;e.health=100;e.x=hp.x;e.y=hp.y;e.z=hp.z;if(e.id)host.send_world({e},now);
  }else if(mode==Cutscene)host.keep_alive(known?std::optional<bool>(mission):std::nullopt,mission?1:0,now);
  if(host.identity()&&host.story(now).id==host.identity()){guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);}
  std::this_thread::sleep_for(15ms);};
 auto until=[&](auto ok,std::chrono::milliseconds d){const auto end=Clock::now()+d;while(Clock::now()<end){step();if(ok(Clock::now()))return true;}return false;};
 auto body=[&]()->const Remote*{for(const auto& r:guest.peers)if(r.id&&r.id==host.identity())return &r;return nullptr;};
 {Client idle;idle.keep_alive(true,1,Clock::now());assert(!idle.identity());} // never opens a session
 assert(until([&](auto now){return guest.story(now).id==host.identity()&&host.identity()&&body();},8000ms));
 // A real last driver pose at checkpoint A cannot be reused as a new crossing
 // after the trial starts. The game stops supplying observations immediately.
 hp.car=1;hp.owner=host.identity();hp.vehicle=1;
 assert(until([&](auto){return host.acknowledged.car==1&&host.acknowledged.owner==host.identity();},3000ms));
 assert(until([&](auto now){return host.send_module(ModuleCommand::Configure,now,module_trial);},3000ms));
 assert(until([&](auto now){return bool(host.modules(now).enabled&module_trial);},3000ms));
 assert(until([&](auto now){return host.send_module(ModuleCommand::StartTrial,now,0,1,{{10,10,5},{100,10,5}});},3000ms));mode=Cutscene;
 if(argc==3){assert(until([&](auto now){return !host.connected(now)&&(!body()||!remote_pose_fresh(body()->seen,now));},5000ms));std::cout<<"Old relay: keepalive safely expires instead of sending held driver pose PASS\n";return 0;}
 assert(!until([&](auto now){const auto m=guest.modules(now);for(size_t i=0;i<m.count;++i)if(m.standings[i].id==host.identity()&&(m.standings[i].checkpoint||m.standings[i].lap||m.standings[i].finish_ms))return true;return false;},4000ms));
 assert(host.connected(Clock::now())&&(!body()||!remote_pose_fresh(body()->seen,Clock::now())));
 mode=Play;assert(until([&](auto now){return body()&&remote_pose_fresh(body()->seen,now)&&driving(body()->goal)&&body()->goal.owner==host.identity();},3000ms));
 hp.car=hp.vehicle=0;hp.owner=0;assert(until([&](auto now){return body()&&remote_pose_fresh(body()->seen,now)&&!body()->goal.car;},3000ms));
 mission=true;assert(until([&](auto now){return guest.observed_host_mission(now)==1;},6000ms));const auto epoch=guest.story(Clock::now()).epoch;const auto scope=guest.observed_mission_scope(Clock::now()).seq;const auto id=host.identity();
 // Well past every three-second lease.
 mode=Cutscene;assert(!until([&](auto now){return !host.connected(now)||guest.story(now).epoch!=epoch||guest.observed_host_mission(now)!=1;},5000ms));
 assert(guest.observed_mission_scope(Clock::now()).seq==scope&&host.identity()==id&&(!body()||!remote_pose_fresh(body()->seen,Clock::now())));
 // Held, not alive: nobody may treat this body as moving, playing or hittable.
 {const auto* e=guest.world_entity(id);assert(!e||(e->state&world_player_motion_stale)||Clock::now()-e->seen>750ms);}
 // The mission really ends and starts again inside the cutscene.
 mission=false;assert(until([&](auto now){return guest.story(now).id==id&&!guest.story(now).active;},4000ms));mission=true;assert(until([&](auto now){return guest.story(now).active&&guest.story(now).epoch==epoch+2;},4000ms));
 mode=Play;assert(until([&](auto now){return guest.story(now).epoch==epoch+2&&body()&&remote_pose_fresh(body()->seen,now)&&body()->goal.x==10&&body()->goal.h==90;},1000ms));
 // An unreadable mission flag is no statement: authority ends by itself.
 mode=Cutscene;known=false;const auto end=Clock::now()+5s;bool lost=false;while(Clock::now()<end&&!lost){const auto now=Clock::now();host.keep_alive(std::nullopt,0,now);guest.tick(gp,now,"127.0.0.1",port);lost=!guest.story(now).active;std::this_thread::sleep_for(15ms);}assert(lost);
 std::cout<<"Pause/cutscene keeps membership, epoch and candidate past lease without fresh pose; real resume/edges pass, bodies go stale, unknown state claims nothing PASS\n";
}
