// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
#include <set>
using namespace llmp_native;
int main(){
 const auto now=Clock::time_point{}+std::chrono::seconds(10);
 ModuleState s{};s.host=11;s.epoch=7;s.supported=module_supported;s.seen=now;
 auto& mini=minigames_menu();MiniGameKeyFrame key;
 unsigned sent=0;ModuleCommand last=ModuleCommand::Poll;uint16_t mask=0;uint8_t laps=0;std::vector<ModulePoint> course;
 auto sender=[&](ModuleCommand c,uint16_t m,uint8_t l,const std::vector<ModulePoint>& p){++sent;last=c;mask=m;laps=l;course=p;return true;};
 std::vector<std::string> displayed;bool cargo_driver=false;
 auto rect=[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){};
 auto text=[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){displayed.push_back(value);};
 auto frame=[&](uint64_t self,MiniAccess access,bool vehicle,bool driver,int vk=0,ModulePoint pos={500,500,20},Clock::time_point time={}){key.hit.fill(false);if(vk)key.hit[vk]=true;mini.frame_online(time==Clock::time_point{}?now:time,access,s,self,vehicle,driver,pos,key,false,sender,rect,text,cargo_driver);};
 auto choose=[&](size_t row,uint64_t self,MiniAccess access,bool vehicle,bool driver,ModulePoint pos={500,500,20},Clock::time_point time={}){mini.close_immediate();mini.toggle();for(size_t i=0;i<row;++i)frame(self,access,vehicle,driver,0x28,pos,time);frame(self,access,vehicle,driver,0x0d,pos,time);};
 choose(0,11,MiniAccess::Story,true,true);assert(sent==0);
 choose(0,11,MiniAccess::Ready,true,true);assert(sent==1&&last==ModuleCommand::Configure&&mask==module_gps);
 s.enabled=module_gps;
 choose(1,11,MiniAccess::Ready,true,true);assert(sent==2&&last==ModuleCommand::Configure&&mask==(module_gps|module_party|module_race));
 s.enabled=module_gps|module_party|module_race;
 choose(2,11,MiniAccess::Ready,true,true);assert(sent==3&&last==ModuleCommand::Configure&&mask==(module_supported&~(module_cops|module_vip|module_zombie|module_jobs|module_cargo)));
 s.enabled=module_supported;
 choose(8,11,MiniAccess::Ready,true,true);assert(sent==4&&last==ModuleCommand::JoinParty);
 s.joined=true;s.count=2;
 choose(9,11,MiniAccess::Ready,false,false);assert(sent==4);
 choose(9,11,MiniAccess::Ready,true,true,{500,500,20});choose(9,11,MiniAccess::Ready,true,true,{560,500,20});
 assert(sent==4); // draft editing is local, not a race mutation
 choose(11,11,MiniAccess::Ready,true,true);
 choose(12,11,MiniAccess::Ready,false,false);assert(sent==4);
 choose(12,11,MiniAccess::Ready,true,true);assert(sent==5&&last==ModuleCommand::StartRace&&laps==2&&course.size()==2&&course[1].x==560);
 s.race_active=true;s.laps=2;s.lap=0;s.checkpoint=0;
 choose(13,11,MiniAccess::Ready,true,true);assert(sent==5); // cannot start a second event
 choose(14,22,MiniAccess::Ready,true,true);assert(sent==5);
 choose(14,11,MiniAccess::Ready,true,true);assert(sent==6&&last==ModuleCommand::StopRace);
 s.race_active=false;s.joined=false;s.count=0;s.laps=0;
 choose(13,11,MiniAccess::Ready,false,false);assert(sent==6);
 choose(13,11,MiniAccess::Ready,true,true);assert(sent==7&&last==ModuleCommand::StartTrial&&laps==2&&course.size()==2);
 s.race_active=true;s.trial_active=true;s.joined=true;s.count=1;s.laps=2;
 choose(14,11,MiniAccess::Story,true,true);assert(sent==7);
 choose(14,11,MiniAccess::Ready,true,true,{},{now+std::chrono::seconds(4)});assert(sent==7);
 mini.close_immediate();assert(!minigame_menu_open);
 s.trial_active=false;
 // GPS stays backwards compatible, but stale negotiated control cannot revert
 // to unconditional legacy host waypoint display.
 ModuleGpsGate gps;ModuleState none{};
 assert(gps.allow(true,11,none,false,now));
 s.enabled=0;assert(!gps.allow(true,11,s,true,now));s.enabled=module_gps;assert(gps.allow(true,11,s,true,now));
 assert(!gps.allow(true,11,none,true,now));assert(!gps.allow(true,11,s,false,now));
 assert(!gps.allow(false,0,none,true,now));assert(gps.allow(true,22,none,true,now));
 // Race marker follows only recipient-specific fresh server checkpoint.
 OnlineRaceMarker marker;std::set<uint32_t> live;unsigned created=0,moved=0,removed=0;
 auto create=[&](ModulePoint p){assert(valid_module_point(p));uint32_t h=100+ ++created;live.insert(h);return h;};
 auto move=[&](uint32_t h,ModulePoint p){assert(live.count(h)&&valid_module_point(p));++moved;};
 auto remove=[&](uint32_t h){assert(live.erase(h)==1);++removed;};
 auto exists=[&](uint32_t h){return live.count(h)!=0;};
 s.enabled=module_supported;s.race_active=true;s.trial_active=false;s.joined=true;s.point_kind=1;s.point={100,200,30};s.seen=now;
 auto tick=[&](bool allowed,Clock::time_point t=Clock::time_point{}){marker.tick(allowed,s,t==Clock::time_point{}?now:t,create,move,remove,exists);};
 tick(true);tick(true);assert(created==1&&moved==0&&removed==0&&marker.engaged());
 s.point.x=150;tick(true);assert(moved==1&&created==1);
 s.epoch++;tick(true);assert(created==2&&removed==1);
 tick(false);assert(!marker.engaged()&&removed==2&&live.empty());
 tick(true);s.finish_ms=5000;tick(true);assert(removed==3&&!marker.engaged());
 s.finish_ms=0;tick(true);tick(true,now+std::chrono::seconds(4));assert(removed==4&&!marker.engaged());
 s.point_kind=2;tick(true);assert(created==4); // GPS coordinates cannot become race checkpoint blips
 s.point_kind=1;s.joined=false;tick(true);assert(created==4);
 s.joined=true;s.race_active=false;tick(true);assert(created==4);
 s.race_active=true;s.point={100,200,30};tick(true);s.point.x=999999;tick(true);assert(removed==5&&!marker.engaged());
 s.trial_active=true;s.enabled=module_trial;s.point={100,200,30};s.joined=true;tick(true);assert(marker.engaged());
 s.joined=false;tick(true);assert(!marker.engaged()); // solo trial spectators get no marker
 s.trial_active=false;s.enabled=module_supported;s.joined=true;
 // Standings and timing are derived only from relay-accepted typed state.
 s.point={100,200,30};s.count=4;s.laps=2;s.lap=0;s.checkpoint=1;s.elapsed_ms=12345;
 s.standings={ModuleStanding{11,0,1,0},ModuleStanding{22,2,0,14000},ModuleStanding{33,2,0,12000},ModuleStanding{44,1,0,0}};
 const auto standings=online_standings(s);assert(standings.size()==4&&standings[0].id==33&&standings[1].id==22&&standings[2].id==44&&standings[3].id==11);
 displayed.clear();draw_online_minigame_hud(s,11,false,false,now,[](uint64_t id){return std::to_string(id);},rect,text);
 assert(std::find(displayed.begin(),displayed.end(),"LAN RACE")!=displayed.end()||czech_ui());
 assert(std::any_of(displayed.begin(),displayed.end(),[](const auto& v){return v.find("0:12.0")!=std::string::npos;}));
 s.trial_active=true;s.joined=false;s.count=1;s.standings[0]={11,1,1,0};displayed.clear();draw_online_minigame_hud(s,22,true,true,now,[](uint64_t id){return std::to_string(id);},rect,text);
 assert(std::find(displayed.begin(),displayed.end(),"TIME TRIAL")!=displayed.end()||czech_ui());
 assert(std::any_of(displayed.begin(),displayed.end(),[](const auto& v){return v.find("Watching host")!=std::string::npos;})||czech_ui());
 s.trial_active=false;s.cops_active=true;s.joined=true;s.count=2;s.role=1;s.standings={ModuleStanding{11,0,0,0,1,false},ModuleStanding{22,0,0,0,2,true}};s.cops_finished=true;displayed.clear();
 draw_online_minigame_hud(s,11,false,false,now,[](uint64_t id){return std::to_string(id);},rect,text);
 assert(std::find(displayed.begin(),displayed.end(),"COPS & ROBBERS")!=displayed.end()||czech_ui());
 assert(std::find(displayed.begin(),displayed.end(),"Police wins")!=displayed.end()||czech_ui());
 s.cops_active=false;s.cops_finished=false;s.race_active=false;s.enabled=module_cops;
 choose(4,22,MiniAccess::Ready,false,false);assert(sent==8&&last==ModuleCommand::RolePolice);
 choose(5,22,MiniAccess::Ready,false,false);assert(sent==9&&last==ModuleCommand::RoleRunner);
 choose(7,22,MiniAccess::Ready,false,false);assert(sent==9);
 choose(7,11,MiniAccess::Ready,false,false);assert(sent==10&&last==ModuleCommand::StartCops);
 s.enabled=module_vip;s.role=4;s.count=2;s.standings={ModuleStanding{11,0,1,0,3,false},ModuleStanding{22,0,1,0,4,false}};
 choose(16,22,MiniAccess::Ready,false,false);assert(sent==10); // guest cannot select VIP driver
 choose(17,22,MiniAccess::Ready,false,false);assert(sent==11&&last==ModuleCommand::RoleEscort);
 choose(18,22,MiniAccess::Ready,true,true);assert(sent==11); // guest cannot start
 s.role=3;
 choose(16,11,MiniAccess::Ready,false,false);assert(sent==12&&last==ModuleCommand::RoleVIP);
 choose(18,11,MiniAccess::Ready,false,false);assert(sent==12);
 // The earlier stale-state interaction clears draft course. Rebuild explicitly.
 choose(9,11,MiniAccess::Ready,true,true,{500,500,20});choose(9,11,MiniAccess::Ready,true,true,{560,500,20});
 choose(18,11,MiniAccess::Ready,true,true);assert(sent==13&&last==ModuleCommand::StartVIP&&laps==1&&course.size()==2);
 mini.close_immediate();s.vip_active=true;s.race_active=true;s.joined=true;s.laps=1;s.point_kind=1;s.point={100,200,30};s.seen=now;
 tick(true);assert(marker.engaged());s.vip_finished=true;s.vip_won=true;s.point_kind=0;tick(true);assert(!marker.engaged());
 displayed.clear();draw_online_minigame_hud(s,11,true,true,now,[](uint64_t id){return std::to_string(id);},rect,text);assert(std::find(displayed.begin(),displayed.end(),"Convoy completed")!=displayed.end()||czech_ui());
 s.vip_active=false;s.vip_finished=false;s.vip_won=false;s.race_active=false;s.enabled=module_zombie;s.joined=false;s.role=0;
 choose(20,22,MiniAccess::Ready,false,false);assert(sent==13);
 choose(20,11,MiniAccess::Ready,false,false);assert(sent==14&&last==ModuleCommand::StartZombie);
 s.zombie_active=true;s.race_active=true;s.zombie_token=42;s.zombie_count=4;
 choose(21,22,MiniAccess::Ready,false,false);assert(sent==15&&last==ModuleCommand::ObserveZombie);
 mini.close_immediate();s.joined=true;displayed.clear();draw_online_minigame_hud(s,22,false,false,now,[](uint64_t id){return std::to_string(id);},rect,text);
 assert(std::find(displayed.begin(),displayed.end(),"Observer: score only")!=displayed.end()||czech_ui());
 s.zombie_active=false;s.race_active=false;s.zombie_finished=false;s.enabled=module_jobs;s.job_draft=0;s.joined=false;
 choose(23,22,MiniAccess::Ready,true,true);assert(sent==15); // guests cannot capture host route
 choose(23,11,MiniAccess::Ready,true,true);assert(sent==16&&last==ModuleCommand::JobPoint&&course.empty());
 choose(25,11,MiniAccess::Ready,true,true);assert(sent==16); // incomplete draft
 s.job_draft=2;choose(25,11,MiniAccess::Ready,true,true);assert(sent==17&&last==ModuleCommand::StartJob&&course.empty());
 s.job_active=true;s.job_state=1;s.race_active=true;
 choose(26,22,MiniAccess::Ready,false,false);assert(sent==17);
 choose(26,22,MiniAccess::Ready,true,true);assert(sent==18&&last==ModuleCommand::AcceptJob);
 s.joined=true;s.job_state=3;choose(27,22,MiniAccess::Ready,true,true);assert(sent==18);
 s.job_state=4;choose(27,22,MiniAccess::Ready,true,true);assert(sent==19&&last==ModuleCommand::CompleteJob);
 mini.close_immediate();s.point_kind=1;s.point={100,200,30};s.seen=now;tick(true);assert(marker.engaged());s.job_state=5;s.job_points=250;s.point_kind=0;tick(true);assert(!marker.engaged());
 displayed.clear();draw_online_minigame_hud(s,22,true,true,now,[](uint64_t id){return std::to_string(id);},rect,text);assert(std::any_of(displayed.begin(),displayed.end(),[](auto& v){return v.find("250")!=std::string::npos;}));
 s.job_active=false;s.race_active=false;s.enabled=module_jobs;s.job_draft=2;s.job_points=0;s.job_kind=0;s.joined=false;
 choose(29,22,MiniAccess::Ready,false,false);assert(sent==19);
 choose(29,11,MiniAccess::Ready,false,false);assert(sent==20&&last==ModuleCommand::Configure&&mask==(module_jobs|module_cargo));
 s.enabled|=module_cargo;choose(30,11,MiniAccess::Ready,false,false);assert(sent==21&&last==ModuleCommand::StartCargo);
 s.job_active=true;s.job_kind=2;s.job_state=1;s.race_active=true;choose(26,22,MiniAccess::Ready,false,false);assert(sent==21);
 cargo_driver=true;choose(26,22,MiniAccess::Ready,true,false);assert(sent==22&&last==ModuleCommand::AcceptJob);
 s.joined=true;s.job_state=4;choose(27,22,MiniAccess::Ready,true,false);assert(sent==23&&last==ModuleCommand::CompleteJob);
 mini.close_immediate();displayed.clear();draw_online_minigame_hud(s,22,true,false,now,[](uint64_t id){return std::to_string(id);},rect,text);assert(std::find(displayed.begin(),displayed.end(),"CARGO CHECKPOINT JOB")!=displayed.end()||czech_ui());
 s.job_active=false;s.race_active=false;displayed.clear();
 choose(31,11,MiniAccess::Ready,true,true);assert(sent==23); // disabled Deathmatch must never send a command
 assert(std::find(displayed.begin(),displayed.end(),"Deathmatch (unavailable)")!=displayed.end()||czech_ui());
 assert(std::find(displayed.begin(),displayed.end(),"Unavailable: verified PvP hits missing")!=displayed.end()||czech_ui());
 choose(31,22,MiniAccess::Ready,true,true);assert(sent==23);
 assert(!minigame_active()); // online never starts local zombie/checkpoint
 suspend_minigames();assert(race_marker_reset_requested&&!minigame_menu_open);
}
