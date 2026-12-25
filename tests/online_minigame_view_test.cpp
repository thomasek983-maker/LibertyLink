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
 std::vector<std::string> displayed;
 auto rect=[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){};
 auto text=[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){displayed.push_back(value);};
 auto frame=[&](uint64_t self,MiniAccess access,bool vehicle,bool driver,int vk=0,ModulePoint pos={500,500,20},Clock::time_point time={}){key.hit.fill(false);if(vk)key.hit[vk]=true;mini.frame_online(time==Clock::time_point{}?now:time,access,s,self,vehicle,driver,pos,key,false,sender,rect,text);};
 mini.toggle();frame(11,MiniAccess::Story,true,true,0x0d);assert(sent==0);
 frame(11,MiniAccess::Ready,true,true,0x0d);assert(sent==1&&last==ModuleCommand::Configure&&mask==module_gps);
 s.enabled=module_gps;
 frame(11,MiniAccess::Ready,true,true,0x28);frame(11,MiniAccess::Ready,true,true,0x0d);assert(sent==2&&last==ModuleCommand::Configure&&mask==module_supported);
 s.enabled=module_supported;
 frame(11,MiniAccess::Ready,true,true,0x28);frame(11,MiniAccess::Ready,true,true,0x0d);assert(sent==3&&last==ModuleCommand::JoinParty);
 s.joined=true;s.count=2;
 frame(11,MiniAccess::Ready,true,true,0x28);frame(11,MiniAccess::Ready,false,false,0x0d);assert(sent==3);
 frame(11,MiniAccess::Ready,true,true,0x0d,{500,500,20});frame(11,MiniAccess::Ready,true,true,0x0d,{560,500,20});
 assert(sent==3); // draft editing is local, not a race mutation
 frame(11,MiniAccess::Ready,true,true,0x28);frame(11,MiniAccess::Ready,true,true,0x28);frame(11,MiniAccess::Ready,true,true,0x0d);
 frame(11,MiniAccess::Ready,true,true,0x28);frame(11,MiniAccess::Ready,false,false,0x0d);assert(sent==3);
 frame(11,MiniAccess::Ready,true,true,0x0d);assert(sent==4&&last==ModuleCommand::StartRace&&laps==2&&course.size()==2&&course[1].x==560);
 s.race_active=true;s.laps=2;s.lap=0;s.checkpoint=0;
 frame(11,MiniAccess::Ready,true,true,0x28);frame(22,MiniAccess::Ready,true,true,0x0d);assert(sent==4);
 frame(11,MiniAccess::Ready,true,true,0x0d);assert(sent==5&&last==ModuleCommand::StopRace);
 frame(11,MiniAccess::Story,true,true,0x0d);assert(sent==5); // local mission denies even an old fresh relay state
 frame(11,MiniAccess::Ready,true,true,0x0d,{},{now+std::chrono::seconds(4)});assert(sent==5); // stale
 mini.close_immediate();assert(!minigame_menu_open);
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
 s.enabled=module_supported;s.race_active=true;s.joined=true;s.point_kind=1;s.point={100,200,30};s.seen=now;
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
 // Standings and timing are derived only from relay-accepted typed state.
 s.point={100,200,30};s.count=4;s.laps=2;s.lap=0;s.checkpoint=1;s.elapsed_ms=12345;
 s.standings={ModuleStanding{11,0,1,0},ModuleStanding{22,2,0,14000},ModuleStanding{33,2,0,12000},ModuleStanding{44,1,0,0}};
 const auto standings=online_standings(s);assert(standings.size()==4&&standings[0].id==33&&standings[1].id==22&&standings[2].id==44&&standings[3].id==11);
 displayed.clear();draw_online_minigame_hud(s,11,false,false,now,[](uint64_t id){return std::to_string(id);},rect,text);
 assert(std::find(displayed.begin(),displayed.end(),"LAN RACE")!=displayed.end()||czech_ui());
 assert(std::any_of(displayed.begin(),displayed.end(),[](const auto& v){return v.find("0:12.0")!=std::string::npos;}));
 assert(!minigame_active()); // online never starts local zombie/checkpoint
 suspend_minigames();assert(race_marker_reset_requested&&!minigame_menu_open);
}
