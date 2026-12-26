// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
#include <set>
#include <map>
using namespace llmp_native;
int main(){
 // Guard behavior through real rendered labels, not just the standalone model.
 {
  MiniGamesMenu guarded;
  const auto t=Clock::time_point{}+std::chrono::seconds(20);
  ModuleState old{};old.host=9;old.epoch=3;old.revision=10;old.supported=module_supported;old.seen=t;
  std::vector<std::string> words;unsigned requests=0;
  const auto has=[&](std::string_view part){return std::any_of(words.begin(),words.end(),[&](const auto& s){return s.find(part)!=std::string::npos;});};
  auto draw=[&](Clock::time_point at,std::initializer_list<int> keys={},bool toggled=false){
   MiniGameKeyFrame input;for(int k:keys)input.hit[k]=true;words.clear();
   guarded.frame_online(at,MiniAccess::Ready,old,9,true,true,{500,500,20},input,toggled,
    [&](ModuleCommand cmd,uint16_t,uint8_t,const std::vector<ModulePoint>&){assert(cmd==ModuleCommand::Configure||cmd==ModuleCommand::StopRace);++requests;return true;},
    [](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},
    [&](float,float,const std::string& word,float,unsigned,unsigned,unsigned){words.push_back(word);});
  };
  guarded.toggle();draw(t,{},true);assert(has("1/37"));
  // Same frame state change cannot toggle the opposite of the rendered value.
  old.enabled=module_gps;++old.revision;draw(t,{0x0d});assert(requests==0&&has("Server state changed"));
  draw(t,{0x0d});assert(requests==1&&has("Configuration pending"));
  // Opening another app is navigation only and retains the unresolved server write.
  draw(t,{0x25});draw(t,{0x28});draw(t,{0x0d});
  assert(requests==1&&!guarded.open()&&guarded.take_shortcut()==PhoneMenuShortcut::Multiplayer);
  // Neither closure nor mission suspension/missing state can bypass lock.
  guarded.close_immediate();guarded.reset_online();guarded.toggle();draw(t,{},true);
  draw(t,{0x28});draw(t,{0x0d});assert(requests==1&&has("Waiting for server confirmation"));
  old.seen=t+std::chrono::seconds(2);++old.revision; // unrelated newer state
  draw(old.seen,{0x0d});assert(requests==1&&has("Unconfirmed - retry"));
  old.enabled=0;++old.revision;draw(old.seen);assert(has("Configuration confirmed"));
  draw(old.seen,{0x0d});assert(requests==2);
  // A real new epoch removes old lock, but still requires a presented row.
  ++old.epoch;++old.revision;draw(old.seen,{0x0d});assert(requests==2&&has("Server state changed"));
  // No inactive Stop packet; an event arriving exactly on Enter must be reviewed.
  for(unsigned i=0;i<13;++i)draw(old.seen,{0x28});
  assert(has("Stop current event"));
  draw(old.seen,{0x0d});assert(requests==2&&has("No event active"));
  old.race_active=true;++old.revision;draw(old.seen,{0x0d});assert(requests==2&&has("Server state changed"));
  draw(old.seen,{0x0d});assert(requests==3);
  guarded.close_immediate();assert(!minigame_menu_open);
 }
 // Phone category navigation jumps to an actual command row without sending
 // a command, including when Enter is pressed on the navigation frame.
 {
  MiniGamesMenu phone;ModuleState state{};state.host=12;state.epoch=1;state.revision=1;state.supported=module_supported;state.seen=Clock::time_point{}+std::chrono::seconds(7);
  unsigned calls=0,labels=0;std::vector<std::string> displayed;
  auto draw=[&](std::initializer_list<int> taps){
   MiniGameKeyFrame key;for(int k:taps)key.hit[k]=true;labels=0;displayed.clear();
   phone.frame_online(state.seen,MiniAccess::Ready,state,12,true,true,{500,500,20},key,false,
    [&](auto&&...){++calls;return true;},
    [](float x,float y,float w,float h,unsigned,unsigned,unsigned,unsigned){assert(x>=0&&y>=0&&w>=0&&h>=0&&x+w<=1.001f&&y+h<=1.001f);},
    [&](float x,float y,const std::string& value,float scale,unsigned,unsigned,unsigned){assert(x>=0&&y>=0&&y<=1);assert(x+F10Layout::estimate(value,scale)<=1.001f);displayed.push_back(value);++labels;});
   assert(labels<=30);
  };
  auto has=[&](std::string_view word){return std::any_of(displayed.begin(),displayed.end(),[&](const auto& s){return s.find(word)!=std::string::npos;});};
  phone.toggle();draw({});assert(has("Events")&&has("Session setup"));
  draw({0x27,0x0d});assert(calls==0&&has("Cops & Robbers"));
  draw({0x27});assert(has("Racing & party"));draw({0x27});assert(has("VIP convoy"));
  draw({0x27});assert(has("Zombie survival")&&has("Start host waves"));
  draw({0x27});assert(has("Taxi & cargo jobs"));draw({0x27});assert(has("LibertyLink apps"));
  draw({0x27});assert(has("Session setup"));draw({0x25});assert(has("LibertyLink apps"));
  draw({0x08});assert(!phone.open()&&calls==0);
  phone.toggle();draw({});draw({0x25});assert(has("LibertyLink apps")&&has("Multiplayer")&&has("Trainer"));
  draw({0x28,0x0d});assert(phone.open()&&calls==0&&phone.take_shortcut()==PhoneMenuShortcut::None);
  draw({0x0d});assert(!phone.open()&&calls==0&&phone.take_shortcut()==PhoneMenuShortcut::Multiplayer&&phone.take_shortcut()==PhoneMenuShortcut::None);
  phone.toggle();draw({});draw({0x25});draw({0x28});draw({0x28});draw({0x0d});
  assert(!phone.open()&&calls==0&&phone.take_shortcut()==PhoneMenuShortcut::Trainer);

 }
 const auto now=Clock::time_point{}+std::chrono::seconds(10);
 ModuleState s{};s.host=11;s.epoch=7;s.revision=1;s.supported=module_supported;s.seen=now;
 auto& mini=minigames_menu();MiniGameKeyFrame key;
 unsigned sent=0;ModuleCommand last=ModuleCommand::Poll;uint16_t mask=0;uint8_t laps=0;std::vector<ModulePoint> course;
 auto sender=[&](ModuleCommand c,uint16_t m,uint8_t l,const std::vector<ModulePoint>& p){++sent;last=c;mask=m;laps=l;course=p;return true;};
 std::vector<std::string> displayed;bool cargo_driver=false;
 auto rect=[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){};
 auto text=[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){displayed.push_back(value);};
 auto frame=[&](uint64_t self,MiniAccess access,bool vehicle,bool driver,int vk=0,ModulePoint pos={500,500,20},Clock::time_point time={}){key.hit.fill(false);if(vk)key.hit[vk]=true;mini.frame_online(time==Clock::time_point{}?now:time,access,s,self,vehicle,driver,pos,key,false,sender,rect,text,cargo_driver);};
 auto choose=[&](size_t row,uint64_t self,MiniAccess access,bool vehicle,bool driver,ModulePoint pos={500,500,20},Clock::time_point time={}){mini.close_immediate();mini.toggle();frame(self,access,vehicle,driver,0,pos,time);for(size_t i=0;i<row;++i)frame(self,access,vehicle,driver,0x28,pos,time);frame(self,access,vehicle,driver,0x0d,pos,time);};
 mini.toggle();key.hit.fill(false);key.hit[0x28]=key.hit[0x0d]=true;
 mini.frame_online(now,MiniAccess::Ready,s,11,true,true,{500,500,20},key,false,sender,rect,text);
 assert(mini.open()&&sent==0); // simultaneous navigation+Enter selects only
 choose(0,11,MiniAccess::Story,true,true);assert(sent==0);
 choose(0,11,MiniAccess::Ready,true,true);assert(sent==1&&last==ModuleCommand::Configure&&mask==module_gps);
 s.enabled=mask;++s.revision;
 choose(1,11,MiniAccess::Ready,true,true);assert(sent==2&&last==ModuleCommand::Configure&&mask==(module_gps|module_party|module_race));
 s.enabled=mask;++s.revision;
 choose(2,11,MiniAccess::Ready,true,true);assert(sent==3&&last==ModuleCommand::Configure&&mask==(module_supported&~(module_cops|module_vip|module_zombie|module_jobs|module_cargo)));
 s.enabled=mask;++s.revision;frame(11,MiniAccess::Ready,true,true);
 s.enabled=module_supported;++s.revision;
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
 OnlineRaceMarker marker;std::map<uint32_t,RaceMarkerRead> live;unsigned created=0,moved=0,removed=0;
 auto create=[&](ModulePoint p){assert(valid_module_point(p));uint32_t h=100+ ++created;live[h]={true,true,4,0,0,p};return h;};
 auto style=[&](uint32_t h){live.at(h).display=2;live.at(h).colour=5;};
 auto move=[&](uint32_t h,ModulePoint p){assert(live.count(h)&&valid_module_point(p));++moved;live.at(h).point=p;};
 auto remove=[&](uint32_t h){assert(live.erase(h)==1);++removed;};
 auto read=[&](uint32_t h){auto i=live.find(h);return i==live.end()?RaceMarkerRead{}:i->second;};
 s.enabled=module_supported;s.race_active=true;s.trial_active=false;s.joined=true;s.point_kind=1;s.point={100,200,30};s.seen=now;
 auto tick=[&](bool allowed,Clock::time_point t=Clock::time_point{}){marker.tick(allowed,s,t==Clock::time_point{}?now:t,create,style,move,remove,read);};
 tick(true);tick(true);assert(created==1&&moved==0&&removed==0&&marker.engaged());
 s.point.x=150;tick(true);tick(true);assert(moved==1&&created==1);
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
 // Type, coordinate and both style readbacks are needed, not existence alone.
 RaceMarkerRead proof{true,true,4,2,5,{100,200,30}};
 assert(race_marker_matches(proof,4,{100.1f,200,30}));
 assert(!race_marker_matches(proof,4,{100.3f,200,30}));
 auto wrong=proof;wrong.display=3;assert(!race_marker_matches(wrong,4,proof.point));
 wrong=proof;wrong.colour=2;assert(!race_marker_matches(wrong,4,proof.point));
 wrong=proof;wrong.type=7;assert(!race_marker_matches(wrong,4,proof.point));
 wrong=proof;wrong.valid=false;assert(!race_marker_matches(wrong,4,proof.point));
 // A live recycled handle cannot be moved or removed. Readback uncertainty
 // is non-destructive and does not allocate another marker every frame.
 tick(true);const auto foreign=100+created;
 live.at(foreign).type=9;const auto before_remove=removed,before_move=moved,before_create=created;
 s.point.x=160;tick(true);assert(removed==before_remove&&moved==before_move&&created==before_create&&!marker.engaged());
 tick(true);assert(created==before_create);tick(true,now+std::chrono::milliseconds(500));assert(created==before_create+1&&marker.engaged());
 const auto owned=100+created;live.at(owned).valid=false;tick(true,now+std::chrono::milliseconds(600));assert(moved==before_move&&created==before_create+1);
 live.at(owned).valid=true;s.point.x=180;tick(true,now+std::chrono::milliseconds(700));tick(true,now+std::chrono::milliseconds(800));assert(moved==before_move+1);
 live.at(owned).colour=2;tick(false,now+std::chrono::milliseconds(900));assert(removed==before_remove&&live.count(owned)&&live.count(foreign));
 // Failed output after allocation cannot be styled or removed, and cannot
 // loop allocations while that scope remains active. Frame cue is independent.
 OnlineRaceMarker uncertain;unsigned bad_create=0,bad_style=0,bad_remove=0;
 auto bad_tick=[&](bool allow){uncertain.tick(allow,s,now,[&](ModulePoint){++bad_create;return 700u;},[&](uint32_t){++bad_style;},move,[&](uint32_t){++bad_remove;},[&](uint32_t){return RaceMarkerRead{true,false};});};
 bad_tick(true);bad_tick(true);assert(bad_create==1&&bad_style==0&&bad_remove==0);
 bad_tick(false);bad_tick(true);assert(bad_create==2&&bad_style==0&&bad_remove==0);
 // Independent native world drawing follows the current recipient-specific relay target.
 ModuleState guide{};guide.host=11;guide.epoch=7;guide.revision=9;guide.supported=guide.enabled=module_supported;guide.seen=now;
 guide.race_active=true;guide.joined=true;guide.point_kind=1;guide.point={120,205,20};
 unsigned world_draws=0;float expected_radius=12.f;ModulePoint expected_point=guide.point;
 auto world_draw=[&](ModulePoint point,float radius,unsigned r,unsigned g,unsigned b){++world_draws;assert(point.x==expected_point.x&&point.y==expected_point.y&&point.z==expected_point.z);assert(radius==expected_radius&&r==232&&g==141&&b==58);};
 auto guide_tick=[&](bool allowed=true,bool native=true,Clock::time_point t=Clock::time_point{}){return draw_online_checkpoint_frame(allowed,guide,t==Clock::time_point{}?now:t,native,world_draw);};
 assert(guide_tick()&&world_draws==1);assert(guide_tick()&&world_draws==2); // frame-only, no allocated handle
 expected_point=guide.point={200,100,10};assert(guide_tick()&&world_draws==3);
 assert(!guide_tick(false)&&!guide_tick(true,false)&&!guide_tick(true,true,now+std::chrono::seconds(3))&&world_draws==3);
 guide.seen=now+std::chrono::milliseconds(1);assert(!guide_tick());guide.seen=now;
 guide.point_kind=2;assert(!guide_tick());guide.point_kind=1;
 guide.point.x=100001.f;assert(!guide_tick());guide.point=expected_point;
 guide.joined=false;assert(!guide_tick());guide.joined=true;guide.finish_ms=1;assert(!guide_tick());guide.finish_ms=0;
 guide.host=0;assert(!guide_tick());guide.host=11;guide.enabled=0;assert(!guide_tick());guide.enabled=module_supported;
 guide.cops_active=true;assert(!guide_tick());guide.cops_active=false;guide.zombie_active=true;assert(!guide_tick());guide.zombie_active=false;
 guide.trial_active=true;assert(guide_tick()&&world_draws==4);guide.trial_active=false;
 guide.vip_active=true;guide.role=3;assert(guide_tick()&&world_draws==5);guide.role=4;expected_radius=24.f;assert(guide_tick()&&world_draws==6);
 guide.vip_finished=true;assert(!guide_tick());guide.vip_finished=false;guide.role=0;assert(!guide_tick());guide.vip_active=false;
 guide.job_active=true;guide.job_kind=1;guide.job_token=10;expected_radius=12.f;
 guide.job_state=1;assert(!guide_tick());guide.job_state=2;assert(guide_tick()&&world_draws==7);guide.job_state=3;assert(guide_tick()&&world_draws==8);
 guide.job_state=4;assert(guide_tick()&&world_draws==9);guide.job_state=5;assert(!guide_tick());guide.job_state=4;guide.job_kind=2;
 guide.enabled&=~module_cargo;assert(!guide_tick());guide.enabled|=module_cargo;assert(guide_tick()&&world_draws==10);
 guide.job_token=0;assert(!guide_tick());guide.job_token=11;guide.trial_active=true;assert(!guide_tick());guide.trial_active=false;
 guide.race_active=false;assert(!guide_tick());assert(world_draws==10);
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
 s.enabled=mask;++s.revision;choose(30,11,MiniAccess::Ready,false,false);assert(sent==21&&last==ModuleCommand::StartCargo);
 s.job_active=true;s.job_kind=2;s.job_state=1;s.race_active=true;choose(26,22,MiniAccess::Ready,false,false);assert(sent==21);
 cargo_driver=true;choose(26,22,MiniAccess::Ready,true,false);assert(sent==22&&last==ModuleCommand::AcceptJob);
 s.joined=true;s.job_state=4;choose(27,22,MiniAccess::Ready,true,false);assert(sent==23&&last==ModuleCommand::CompleteJob);
 mini.close_immediate();displayed.clear();draw_online_minigame_hud(s,22,true,false,now,[](uint64_t id){return std::to_string(id);},rect,text);assert(std::find(displayed.begin(),displayed.end(),"CARGO CHECKPOINT JOB")!=displayed.end()||czech_ui());
 assert(!minigame_active()); // online never starts local zombie/checkpoint
 suspend_minigames();assert(race_marker_reset_requested&&!minigame_menu_open);
}
