#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// F3 local minigame menu, shared between both native GTA IV adapters.
#include "llmp_menu.h"
#include "llmp_zombie.h"
#include "llmp_online_menu.h"
namespace llmp_native {
inline std::string mini_label(const char* en,const char* cs){return czech_ui()?cs:en;}
enum class MiniAccess { Ready, Network, Story, Indoor, Unavailable };
inline std::string mini_access_label(MiniAccess a){
 switch(a){
  case MiniAccess::Ready:return mini_label("LOCAL FREE ROAM","VOLNA HRA OFFLINE");
  case MiniAccess::Network:return mini_label("Disconnect from LAN first","Nejdrive se odpoj od LAN");
  case MiniAccess::Story:return mini_label("Finish the story mission first","Nejdrive dokonci misi");
  case MiniAccess::Indoor:return mini_label("Go outdoors first","Nejdrive vyjdi ven");
  default:return mini_label("Waiting for playable world","Cekam na herni svet");
 }
}
struct CheckpointRush {
 static constexpr unsigned goal=5;
 static constexpr float reach_radius=4.f;
 bool requested=false,has_target=false,world_marker_drawn=false;
 uint32_t player=0;
 unsigned reached=0;
 Pose target{},last{};
 Clock::time_point deadline{},result_until{};
 std::string result;
 bool running()const{return requested;}
 void start(){requested=true;has_target=false;world_marker_drawn=false;player=0;reached=0;target={};deadline={};result.clear();result_until={};}
 void finish(const std::string& message,Clock::time_point now){requested=false;has_target=false;world_marker_drawn=false;player=0;result=message;result_until=now+std::chrono::seconds(5);}
 void clear(){requested=false;has_target=false;world_marker_drawn=false;player=0;result.clear();result_until={};}
 static float distance2(Pose a,Pose b){const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z;}
 unsigned seconds_left(Clock::time_point now)const{
  if(!requested||deadline==Clock::time_point{}||now>=deadline)return 0;
  return unsigned(std::chrono::duration_cast<std::chrono::seconds>(deadline-now+std::chrono::milliseconds(999)).count());
 }
 std::string direction(Pose where)const{
  static constexpr const char* compass[]={"N","NE","E","SE","S","SW","W","NW"};
  const auto angle=std::atan2(target.x-where.x,target.y-where.y)*57.2957795f;
  return compass[unsigned(int(std::floor((angle+382.5f)/45.f)))%8];
 }
 template<class Safe> void tick(bool allowed,bool on_foot,uint32_t me,Pose where,Clock::time_point now,Safe safe){
  if(!requested)return;
  if(!allowed||!on_foot||!me||!valid(where)){
    finish(mini_label("Challenge stopped","Vyzva ukoncena"),now);return;
  }
  if(player&&player!=me){finish(mini_label("Challenge stopped","Vyzva ukoncena"),now);return;}
  if(!player){player=me;deadline=now+std::chrono::seconds(90);}
  else if(distance2(where,last)>50.f*50.f){finish(mini_label("Challenge stopped: position changed","Vyzva ukoncena: zmena pozice"),now);return;}
  last=where;
  if(now>=deadline){finish(mini_label("Time up","Cas vyprsel"),now);return;}
  if(has_target&&distance2(where,target)<=reach_radius*reach_radius){
   has_target=false;if(++reached>=goal){finish(mini_label("Challenge complete!","Vyzva splnena!"),now);return;}
  }
  if(!has_target){
   // Ask the engine for a walkable point. Never move a player, NPC, vehicle or persistent map blip.
   for(unsigned step=0;step<12;++step){
    const float a=float((step+reached*5)%12)*.5235987756f;
    const float r=22.f+float(reached%3)*3.f;
    Pose candidate{where.x+std::sin(a)*r,where.y+std::cos(a)*r,where.z,0},p{};
    if(safe(candidate,p)&&valid(p)&&std::abs(p.z-where.z)<5.f&&distance2(where,p)>=12.f*12.f&&distance2(where,p)<=38.f*38.f){
     target=p;has_target=true;break;
    }
   }
   if(!has_target)finish(mini_label("No safe checkpoint nearby","V okoli neni bezpecne misto"),now);
  }
 }
 std::string target_label()const{
  if(!has_target)return {};
  return direction(last)+"  "+std::to_string(unsigned(std::sqrt(distance2(last,target))))+" m";
 }
};
inline CheckpointRush& checkpoint_rush(){static CheckpointRush value;return value;}
// GTA IV DRAW_CHECKPOINT: x, y, z, radius/size, R, G, B. The native emits a
// frame drawing, not an allocated checkpoint/blip handle. Never create or
// delete persistent map markers, change the player's waypoint, or mutate saves.
inline constexpr uint32_t checkpoint_draw_native=0x29FC3E19u;
inline constexpr uint32_t checkpoint_position_native=0x2B5C06E6u;
inline constexpr uint32_t checkpoint_safe_native=0x5D877285u;
inline constexpr uint32_t checkpoint_in_car_native=0x71184DA3u;
template<class Access,class Find,class InCar,class Position,class Safe,class Draw>
void checkpoint_native_frame(CheckpointRush& rush,bool network_active,uint32_t me,Clock::time_point now,
 Access access,Find find,InCar in_car,Position position,Safe safe,Draw draw){
 // This status describes only the current frame; no persistent native handle
 // survives a mode change, loading frame, lost player or missing draw native.
 rush.world_marker_drawn=false;
 if(!rush.running())return;
 if(network_active||!me||access()!=MiniAccess::Ready||!find(checkpoint_position_native)||!find(checkpoint_safe_native)||!find(checkpoint_in_car_native)){
  rush.tick(false,false,me,{},now,safe);return;
 }
 if(in_car(me)){rush.tick(true,false,me,{},now,safe);return;}
 const Pose where=position(me);
 rush.tick(true,true,me,where,now,safe);
 if(!rush.running()||!rush.has_target||!valid(rush.target)||!find(checkpoint_draw_native))return;
 draw(rush.target,CheckpointRush::reach_radius,232,141,58);
 rush.world_marker_drawn=true;
}
inline void stop_minigames(){set_zombie_mode(false);checkpoint_rush().clear();}
inline bool minigame_active(){return zombie_mode_on()||checkpoint_rush().running();}
inline bool minigame_menu_open=false;
// Modal menu input remains owned on the frame that a selection closes F3.
inline bool minigame_input_owned=false;
// LLM1 freshness/authority is decided by Client::modules; the view also
// bounds its presentation state so stale snapshots cannot leave native blips.
inline bool fresh_online_modules(const ModuleState& s,Clock::time_point now){
 return s.host&&s.supported&&s.seen!=Clock::time_point{}&&now>=s.seen&&now-s.seen<std::chrono::seconds(3);
}
inline std::string online_elapsed(uint32_t ms){
 char b[24]{};std::snprintf(b,sizeof b,"%u:%02u.%01u",unsigned(ms/60000),unsigned((ms/1000)%60),unsigned((ms/100)%10));return b;
}
inline std::vector<ModuleStanding> online_standings(const ModuleState& s){
 std::vector<ModuleStanding> rows;
 for(size_t i=0;i<std::min<size_t>(s.count,s.standings.size());++i)if(s.standings[i].id)rows.push_back(s.standings[i]);
 std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){
  if(bool(a.finish_ms)!=bool(b.finish_ms))return bool(a.finish_ms);
  if(a.finish_ms&&b.finish_ms&&a.finish_ms!=b.finish_ms)return a.finish_ms<b.finish_ms;
  if(a.lap!=b.lap)return a.lap>b.lap;
  if(a.checkpoint!=b.checkpoint)return a.checkpoint>b.checkpoint;
  return a.id<b.id;
 });return rows;
}
struct ModuleGpsGate {
 uint64_t session=0;bool negotiated=false;
 bool allow(bool connected,uint64_t self,const ModuleState& s,bool exterior_free_roam,Clock::time_point now){
  if(!connected||!self){session=0;negotiated=false;return false;}
  if(session!=self){session=self;negotiated=false;}
  if(fresh_online_modules(s,now)&&(s.supported&module_gps))negotiated=true;
  // Old relays retain the original LLS2 waypoint behavior. After negotiation
  // a stale/missing state cannot silently re-enable a disabled GPS module.
  return !negotiated||(exterior_free_roam&&fresh_online_modules(s,now)&&(s.enabled&module_gps));
 }
};
// Both presentation paths consume the same recipient-specific relay target.
// No new task, score or native checkpoint handle is created by world drawing.
inline bool online_checkpoint_active(bool allowed,const ModuleState& s,Clock::time_point now){
 return allowed&&fresh_online_modules(s,now)&&s.race_active&&!s.cops_active&&!s.vip_finished&&!s.zombie_active&&s.joined&&!s.finish_ms&&s.point_kind==1&&valid_module_point(s.point)&&(s.enabled&(s.job_active?module_jobs:s.vip_active?module_vip:s.trial_active?module_trial:module_race));
}
template<class Draw> bool draw_online_checkpoint_frame(bool allowed,const ModuleState& s,Clock::time_point now,bool native_available,Draw draw){
 if(!native_available||!online_checkpoint_active(allowed,s,now))return false;
 if(s.enabled&~s.supported||unsigned(s.trial_active)+unsigned(s.vip_active)+unsigned(s.job_active)>1u)return false;
 // All active LLM1 race/trial and job checkpoint acceptance radii are 12m;
 // the convoy server allows its escorts 24m, see online_modules.go / online_jobs.go.
 // Do not display a completed/offered job even if a stale synthetic caller
 // supplied a checkpoint; parser already forbids this on the live wire.
 if(s.job_active&&(s.job_state<2||s.job_state>4||(s.job_kind!=1&&s.job_kind!=2&&s.job_kind!=3&&s.job_kind!=4)||!s.job_token||(s.job_kind==2&&!(s.enabled&module_cargo))))return false;
 if(s.vip_active&&(s.role!=3&&s.role!=4))return false;
 const float radius=s.vip_active&&s.role==4?24.f:12.f;
 draw(s.point,radius,232,141,58);return true;
}
// Cops & Robbers capture remains authoritative at the relay: fresh poses
// within 8m for 2s. Draw only a frame cue around a verified eligible opponent,
// never award a capture, create a persistent blip or request player movement.
template<class Meta,class Draw> bool draw_cops_target_frame(bool allowed,const ModuleState& s,uint64_t self,Pose own,const std::array<Remote,3>& peers,Clock::time_point now,bool native_available,Meta meta,Draw draw){
 constexpr auto fresh=std::chrono::milliseconds(500);
 if(!allowed||!native_available||!self||!valid(own)||!fresh_online_modules(s,now)||now-s.seen>fresh||
    !s.epoch||!s.race_active||!s.cops_active||s.cops_finished||!s.joined||!(s.enabled&module_cops)||
    (s.enabled&~s.supported)||s.count<2||s.count>s.standings.size()||s.role<1||s.role>2||
    s.zombie_active||s.job_active||s.trial_active||s.vip_active)return false;
 const ModuleStanding* local=nullptr;
 for(size_t i=0;i<s.count;++i){
  const auto& row=s.standings[i];
  if(!row.id||row.role<1||row.role>2||(row.captured&&row.role!=2))return false;
  for(size_t j=0;j<i;++j)if(s.standings[j].id==row.id)return false;
  if(row.id==self)local=&row;
 }
 if(!local||local->role!=s.role||local->captured)return false;
 const Remote* selected=nullptr;float closest=0;
 for(const auto& remote:peers){
  if(!remote.id||remote.id==self||!valid(remote.goal)||remote.seen==Clock::time_point{}||now<remote.seen||now-remote.seen>fresh)continue;
  const auto row=std::find_if(s.standings.begin(),s.standings.begin()+s.count,[&](const ModuleStanding& r){return r.id==remote.id;});
  if(row==s.standings.begin()+s.count||row->role==local->role||row->captured)continue;
  const auto* e=meta(remote.id);
  if(!e||e->id!=remote.id||e->owner!=remote.id||e->kind!=WorldPlayer||e->op==WorldDespawn||!e->health||
     e->seen==Clock::time_point{}||now<e->seen||now-e->seen>fresh||(e->state&(128|world_participation_unavailable|world_player_motion_stale)))continue;
  const float dx=remote.goal.x-own.x,dy=remote.goal.y-own.y,dz=remote.goal.z-own.z,d=dx*dx+dy*dy+dz*dz;
  if(!selected||d<closest||(d==closest&&remote.id<selected->id)){selected=&remote;closest=d;}
 }
 if(!selected)return false;
 const auto target=selected->goal;
 // Orange: runner being pursued; blue: nearby police threat. Both show the
 // same radius, but not the relay's actual capture progress.
 if(local->role==1)draw(ModulePoint{target.x,target.y,target.z},8.f,232,141,58);
 else draw(ModulePoint{target.x,target.y,target.z},8.f,76,151,240);
 return true;
}
// A numeric blip handle is not an ownership proof: the game can reuse it.
// The coordinate type is captured from the exact freshly returned coordinate
// blip rather than assuming a cross-build enum. Every later mutation requires
// the same observed type, known style and last position (within float tolerance).
struct RaceMarkerRead {
 bool exists=false,valid=false;uint32_t type=0,display=0;int colour=-1;ModulePoint point{};
};
inline bool race_marker_near(ModulePoint a,ModulePoint b){
 const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
 return valid_module_point(a)&&valid_module_point(b)&&x*x+y*y+z*z<=.25f*.25f;
}
inline bool race_marker_matches(const RaceMarkerRead& r,uint32_t type,ModulePoint p){
 return r.exists&&r.valid&&type&&r.type==type&&r.display==2&&r.colour==5&&race_marker_near(r.point,p);
}
class OnlineRaceMarker {
 uint32_t handle=0,type=0,epoch=0;uint64_t host=0;
 ModulePoint target{},pending{};bool moved_pending=false,creation_uncertain=false;
 Clock::time_point retry{};
 void forget(){handle=type=0;target=pending={};moved_pending=false;}
 template<class Read> bool owns(Read read)const{
  if(!handle)return false;
  const auto r=read(handle);
  return race_marker_matches(r,type,target)||(moved_pending&&race_marker_matches(r,type,pending));
 }
 public:
 bool engaged()const{return handle!=0||creation_uncertain;}
 bool tracks(uint32_t h)const{return h&&handle==h;}
 template<class Remove,class Read> void clear(Remove remove,Read read){
  if(owns(read))remove(handle);
  forget();epoch=0;host=0;creation_uncertain=false;retry={};
 }
 template<class Create,class Style,class Move,class Remove,class Read>
 void tick(bool allowed,const ModuleState& s,Clock::time_point now,Create create,Style style,Move move,Remove remove,Read read){
  const bool active=online_checkpoint_active(allowed,s,now);
  if(!active){clear(remove,read);return;}
  if(host!=s.host||epoch!=s.epoch){clear(remove,read);host=s.host;epoch=s.epoch;}
  if(handle){
   const auto r=read(handle);
   if(r.exists&&!r.valid)return; // inconclusive: no move/remove or new allocation
   if(moved_pending&&race_marker_matches(r,type,pending)){target=pending;moved_pending=false;}
   else if(!race_marker_matches(r,type,target)){
    // Recycled, missing or foreign marker: never delete it.
    forget();retry=now+std::chrono::milliseconds(500);return;
   }else if(moved_pending){ // old coordinates still verified, move did not apply
    moved_pending=false;retry=now+std::chrono::milliseconds(500);
   }
   if(now<retry||race_marker_near(target,s.point))return;
   move(handle,s.point);pending=s.point;moved_pending=true;
   // Reconcile on a later frame (native move may apply asynchronously).
   return;
  }
  // An allocated handle with unreadable identity cannot safely be styled,
  // deleted or recreated in a loop; use the independent world cue instead.
  if(creation_uncertain||now<retry)return;
  const auto h=create(s.point);
  if(!h){retry=now+std::chrono::milliseconds(500);return;}
  const auto r=read(h);
  if(!r.exists||!r.valid||!r.type||!race_marker_near(r.point,s.point)){
   creation_uncertain=true;return;
  }
  style(h);
  const auto styled=read(h);
  if(!race_marker_matches(styled,r.type,s.point)){creation_uncertain=true;return;}
  handle=h;type=r.type;target=s.point;
 }
};
inline bool race_marker_reset_requested=false;
inline OnlineRaceMarker& online_race_marker(){static OnlineRaceMarker marker;return marker;}

struct MiniGameKeyFrame {
 std::array<bool,256> hit{};
 template<class Edge> void sample(Edge edge){hit.fill(false);for(int vk:{0x72,0x25,0x26,0x27,0x28,0x0d,0x08})hit[vk]=edge(vk);}
 bool pressed(int k)const{return k>=0&&k<int(hit.size())&&hit[k];}
};
// Phone-inspired Events app rendered with the existing native HUD. No game
// phone script hooks, extra assets, input injection, or server commands.
struct EventsPhone {
 static constexpr float width=.39f,height=.88f;
 static constexpr std::array<size_t,8> starts{0,3,8,15,19,22,34,37};
 static constexpr size_t tabs=7;
 static size_t tab(size_t row){size_t i=0;while(i+1<tabs&&row>=starts[i+1])++i;return i;}
 static size_t jump(size_t row,bool right){return starts[(tab(row)+(right?1:tabs-1))%tabs];}
 static std::string title(size_t i){
  switch(i){case 0:return mini_label("Session setup","Nastaveni relace");case 1:return mini_label("Cops & Robbers","Policajti a lupici");case 2:return mini_label("Racing & party","Zavody a party");case 3:return mini_label("VIP convoy","VIP konvoj");case 4:return mini_label("Zombie survival","Zombie rezim");case 5:return mini_label("Taxi & cargo jobs","Taxi a nakladni zakazky");default:return mini_label("LibertyLink apps","Aplikace LibertyLink");}
 }
 template<class Rect> static void shell(Rect rect,float x,float y,float a){
  auto alpha=[&](float v){return unsigned(std::clamp(v*a,0.f,255.f));};
  rect(x-.008f,y-.008f,width+.016f,height+.016f,0,0,0,alpha(140));
  rect(x,y,width,height,16,19,22,alpha(254));
  rect(x+.012f,y+.014f,width-.024f,height-.028f,24,30,34,alpha(255));
  rect(x+.012f,y+.014f,width-.024f,.13f,29,40,39,alpha(255));
  rect(x+.155f,y+.009f,.08f,.007f,83,98,97,alpha(255));
  rect(x+.023f,y+.14f,width-.046f,.003f,92,213,147,alpha(255));
  rect(x+.132f,y+height-.022f,.126f,.004f,154,166,165,alpha(230));
 }
 template<class Text> static void line(Text text,float x,float y,std::string value,float size,float available,unsigned r,unsigned g,unsigned b){
  auto fitted=F10Layout::fit(std::move(value),size,available,.17f);
  if(!fitted.value.empty())text(x,y,fitted.value,fitted.scale,r,g,b);
 }
 template<class Rect> static void card(Rect rect,float x,float y,float w,float h,bool selected,float e){
  const unsigned a=unsigned(std::clamp(e*255.f,0.f,255.f));
  rect(x,y,w,h,selected?44:32,selected?68:40,selected?52:45,a);
  if(selected)rect(x,y,.005f,h,92,213,147,a);
 }
};
enum class PhoneMenuShortcut:uint8_t {None,Multiplayer,Trainer};
class MiniGamesMenu {
 bool shown=false;
 PhoneMenuShortcut shortcut_=PhoneMenuShortcut::None;
 size_t cursor=0;
 float animation=0;
 Clock::time_point last_frame{};
 std::string notice;
 bool online_view=false;
 OnlineMiniController online;
 OnlineConfigWrite config_write;
 struct PresentedOnline {bool valid=false,event=false;size_t row=0;uint64_t self=0,host=0;uint32_t epoch=0,revision=0;uint16_t enabled=0;} presented;
 void select_view(bool on){if(online_view!=on){online_view=on;cursor=0;notice.clear();presented={};}}
 public:
 bool open()const{return shown;}
 bool needs_draw()const{return shown||animation>.004f;}
 void close_immediate(){shown=false;animation=0;minigame_menu_open=false;presented={};shortcut_=PhoneMenuShortcut::None;}
 PhoneMenuShortcut take_shortcut(bool allowed=true){const auto next=shortcut_;shortcut_=PhoneMenuShortcut::None;return allowed?next:PhoneMenuShortcut::None;}
 void open_shortcut(PhoneMenuShortcut next,MiniAccess access){
  if(!shown||next==PhoneMenuShortcut::None)return;
  if(access==MiniAccess::Unavailable){notice=mini_access_label(access);return;}
  close_immediate();shortcut_=next;
 }
 void reset_online(){online.sync({},false);online_view=false;cursor=0;notice.clear();presented={};shortcut_=PhoneMenuShortcut::None;}
 void toggle(){shown=!shown;cursor=0;notice.clear();presented={};shortcut_=PhoneMenuShortcut::None;minigame_menu_open=shown;}
 template<class Rect,class Text> void frame(Clock::time_point now,MiniAccess access,bool on_foot,const MiniGameKeyFrame& input,bool toggled,Rect rect,Text text,bool network_shortcut=false){
  select_view(false);online.sync({},false);
  const float dt=last_frame==Clock::time_point{}?.016f:std::clamp(std::chrono::duration<float>(now-last_frame).count(),0.f,.10f);
  last_frame=now;animation+=((shown?1.f:0.f)-animation)*(1.f-std::exp(-dt*14.f));
  if(!shown&&animation<.004f){animation=0;return;}
  if(shown&&!toggled){
   const bool up=input.pressed(0x26),down=input.pressed(0x28),left=input.pressed(0x25),right=input.pressed(0x27),move=up||down||left||right;
   if(!up&&!down&&left!=right)cursor=4;
   else if(!left&&!right&&up!=down)cursor=(cursor+(down?1:5))%6;
   if(input.pressed(0x08)){shown=false;minigame_menu_open=false;}
   else if(input.pressed(0x0d)&&!move){
    if(cursor==3){shown=false;minigame_menu_open=false;}
    else if(cursor==4){if(network_shortcut)open_shortcut(PhoneMenuShortcut::Multiplayer,access);else notice=mini_label("Open LibertyLink to use multiplayer","Pro multiplayer otevri LibertyLink");}
    else if(cursor==5)open_shortcut(PhoneMenuShortcut::Trainer,access);
    else if(cursor==2){stop_minigames();notice=mini_label("Minigame stopped","Minihra ukoncena");}
    else if(access!=MiniAccess::Ready)notice=mini_access_label(access);
    else if((cursor==0||cursor==1)&&!on_foot)notice=mini_label("Leave your vehicle first","Nejdrive vystup z vozidla");
    else if(cursor==0){
      if(!zombie_mode_on()){stop_minigames();set_zombie_mode(true);}
      shown=false;minigame_menu_open=false;
    }else{
      if(!checkpoint_rush().running()){stop_minigames();checkpoint_rush().start();}
      shown=false;minigame_menu_open=false;
    }
   }
  }
  const float e=std::clamp(animation,0.f,1.f);
  const float x=.55f,y=.052f+(1.f-e)*.043f,w=EventsPhone::width;
  EventsPhone::shell(rect,x,y,e);
  if(!shown)return;
  text(x+.034f,y+.028f,"LIBERTYLINK   /   F3",.24f,154,193,177);
  text(x+.034f,y+.061f,"Events",.46f,245,249,245);
  EventsPhone::line(text,x+.034f,y+.158f,mini_access_label(access),.25f,w-.068f,access==MiniAccess::Ready?104u:240u,access==MiniAccess::Ready?216u:178u,access==MiniAccess::Ready?162u:102u);
  const std::string titles[]={mini_label("Zombie survival","Zombie rezim"),mini_label("Checkpoint rush","Utek pres checkpointy"),mini_label("Stop minigame","Ukoncit minihru"),mini_label("Close menu","Zavrit menu"),mini_label("Multiplayer","Multiplayer"),mini_label("Trainer","Trainer")};
  const std::string details[]={zombie_mode_on()?mini_label("Active / NPCs down: ","Aktivni / NPC vyrazena: ")+std::to_string(zombie_kill_count())+"/18":mini_label("3 waves / 180 seconds / short breaks","3 vlny / 180 sekund / prestavky"),checkpoint_rush().running()?mini_label("Active / checkpoints: ","Aktivni / checkpointy: ")+std::to_string(checkpoint_rush().reached)+"/5":mini_label("5 checkpoints / 90 seconds / on foot","5 checkpointu / 90 sekund / pesky"),mini_label("Return to ordinary free roam","Zpet do volne hry"),mini_label("Keep the current mode running","Ponechat aktualni rezim"),network_shortcut?mini_label("Open existing network menu","Otevrit sitove menu"):mini_label("Requires LibertyLink LAN","Vyzaduje LibertyLink LAN"),mini_label("Open existing trainer menu","Otevrit menu traineru")};
  for(size_t i=0;i<6;++i){
   const float ry=y+.223f+float(i)*.078f;
   EventsPhone::card(rect,x+.023f,ry,w-.046f,.071f,i==cursor,e);
   EventsPhone::line(text,x+.038f,ry+.008f,titles[i],.29f,w-.076f,246,249,253);
   EventsPhone::line(text,x+.038f,ry+.038f,details[i],.22f,w-.076f,177,200,190);
  }
  if(!notice.empty())EventsPhone::line(text,x+.032f,y+.735f,notice,.22f,w-.064f,244,190,106);
  EventsPhone::line(text,x+.032f,y+.786f,mini_label("LEFT/RIGHT APPS | UP/DOWN SELECT","VLEVO/VPRAVO APLIKACE | NAHORU/DOLU"),.21f,w-.064f,195,208,204);
  EventsPhone::line(text,x+.032f,y+.821f,mini_label("F3 / BACKSPACE CLOSE","F3 / BACKSPACE ZAVRIT"),.21f,w-.064f,92,213,147);
 }
 // Online view never calls local cheats or survival. Explicit host actions,
 // server-accepted status, never an automatic race start.
 template<class Send,class Rect,class Text> void frame_online(Clock::time_point now,MiniAccess access,const ModuleState& received,uint64_t self,bool vehicle_supported,bool driver_pose,ModulePoint pos,const MiniGameKeyFrame& input,bool toggled,Send send,Rect rect,Text text,bool cargo_driver=false,bool taxi_driver=false){
  select_view(true);
  const bool compatible=fresh_online_modules(received,now)&&self;
  const ModuleState state=compatible?received:ModuleState{};
  const bool local_free=access==MiniAccess::Ready;
  online.sync(state,local_free&&compatible);
  const auto previous_config_status=config_write.status(now);
  if(config_write.observe(state,self))notice=mini_label("Configuration confirmed by server","Nastaveni potvrzeno serverem");
  else if(previous_config_status!=OnlineConfigStatus::Idle&&config_write.status(now)==OnlineConfigStatus::Idle)notice.clear();
  const float dt=last_frame==Clock::time_point{}?.016f:std::clamp(std::chrono::duration<float>(now-last_frame).count(),0.f,.10f);
  last_frame=now;animation+=((shown?1.f:0.f)-animation)*(1.f-std::exp(-dt*14.f));
  if(!shown&&animation<.004f){animation=0;return;}
  enum {Gps,Party,TrialToggle,CopsToggle,Police,Runner,LeaveRole,StartCops,JoinParty,AddCheckpoint,ClearCheckpoints,LapCount,StartRace,StartTrial,StopRace,VIPToggle,VIPDriver,Escort,StartVIP,ZombieToggle,StartZombie,ObserveZombie,JobToggle,JobPoint,JobClear,StartJob,AcceptJob,CompleteJob,AbortJob,CargoToggle,StartCargo,StartVerifiedTaxi,StartHumanTaxi,JoinHumanTaxi,Close,OpenNetwork,OpenTrainer,Rows};
  static_assert(EventsPhone::starts.back()==Rows&&EventsPhone::starts[5]==JobToggle&&EventsPhone::starts[6]==Close);
  const auto config_mask=[&](size_t row)->uint16_t{
   switch(row){case Gps:return module_gps;case Party:return module_party|module_race;case TrialToggle:return module_trial;
    case CopsToggle:return module_cops;case VIPToggle:return module_vip;case ZombieToggle:return module_zombie;case JobToggle:return module_jobs;case CargoToggle:return module_cargo;default:return 0;}
  };
  if(shown&&!toggled){
   const bool up=input.pressed(0x26),down=input.pressed(0x28),left=input.pressed(0x25),right=input.pressed(0x27),move=up||down||left||right;
   if(!up&&!down&&left!=right){cursor=EventsPhone::jump(cursor,right);presented={};notice.clear();}
   else if(!left&&!right&&up!=down)cursor=(cursor+(down?1:Rows-1))%Rows;
   if(input.pressed(0x08)||(!move&&input.pressed(0x0d)&&cursor==Close)){shown=false;minigame_menu_open=false;presented={};}
   else if(!move&&input.pressed(0x0d)&&(cursor==OpenNetwork||cursor==OpenTrainer)){
    open_shortcut(cursor==OpenNetwork?PhoneMenuShortcut::Multiplayer:PhoneMenuShortcut::Trainer,access);
   }else if(!move&&input.pressed(0x0d)){
    static constexpr OnlineMiniAction actions[]={OnlineMiniAction::GToggle,OnlineMiniAction::PartyToggle,OnlineMiniAction::TrialToggle,OnlineMiniAction::CopsToggle,OnlineMiniAction::Police,OnlineMiniAction::Runner,OnlineMiniAction::LeaveRole,OnlineMiniAction::StartCops,OnlineMiniAction::Join,OnlineMiniAction::AddPoint,OnlineMiniAction::ClearCourse,OnlineMiniAction::Laps,OnlineMiniAction::Start,OnlineMiniAction::StartTrial,OnlineMiniAction::Stop,OnlineMiniAction::VIPToggle,OnlineMiniAction::VIPDriver,OnlineMiniAction::Escort,OnlineMiniAction::StartVIP,OnlineMiniAction::ZombieToggle,OnlineMiniAction::StartZombie,OnlineMiniAction::ObserveZombie,OnlineMiniAction::JobToggle,OnlineMiniAction::JobPoint,OnlineMiniAction::JobClear,OnlineMiniAction::StartJob,OnlineMiniAction::AcceptJob,OnlineMiniAction::CompleteJob,OnlineMiniAction::AbortJob,OnlineMiniAction::CargoToggle,OnlineMiniAction::StartCargo,OnlineMiniAction::StartVerifiedTaxi,OnlineMiniAction::StartHumanTaxi,OnlineMiniAction::JoinHumanTaxi};
    static_assert(std::size(actions)==Close);
    const bool requires_driver=cursor==AddCheckpoint||cursor==StartRace||cursor==StartTrial||cursor==StartVIP;
    const auto option=config_mask(cursor);
    const bool same_presented=presented.valid&&presented.row==cursor&&presented.self==self&&presented.host==state.host&&presented.epoch==state.epoch;
    const bool mask_changed=option&&(!same_presented||presented.enabled!=state.enabled||presented.event!=state.race_active);
    const bool event_changed=cursor==StopRace&&state.race_active&&(!same_presented||!presented.event||presented.revision!=state.revision);
    if(config_write.locked(now)){
     if(local_free&&compatible&&same_presented&&!mask_changed&&config_write.retry_allowed(state,self,option,now)){
      const auto expected=config_write.expected();
      if(send(ModuleCommand::Configure,expected,0,std::vector<ModulePoint>{})){
       config_write.begin(state,self,expected,option,now);
       notice=mini_label("Exact configuration retried","Puvodni nastaveni znovu odeslano");
      }else notice=mini_label("Retry not sent","Opakovani neodeslano");
     }else notice=mini_label("Configuration unresolved; no new action sent","Nastaveni nepotvrzeno; nic neodeslano");
    }else if(local_free&&compatible&&state.host==self&&(mask_changed||event_changed))
     notice=mini_label("Server state changed; review and press Enter again","Stav serveru zmenen; zkontroluj a stiskni Enter znovu");
    else if(local_free&&compatible&&state.host==self&&requires_driver&&(!vehicle_supported||!driver_pose))
     notice=mini_label("Use a supported driver vehicle","Pouzij podporovane vozidlo jako ridic");
    else if(cursor<Close){
     auto guarded_send=[&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){
      if(config_write.locked(now)||!send(cmd,mask,laps,points))return false;
      if(cmd==ModuleCommand::Configure)config_write.begin(state,self,mask,option,now);
      return true;
     };
     const auto result=online.act(actions[cursor],state,self,local_free&&compatible,((cursor==AcceptJob||cursor==CompleteJob)&&(state.job_kind==3||state.job_kind==4))?taxi_driver:((vehicle_supported&&driver_pose)||(cargo_driver&&(cursor==JobPoint||cursor==AcceptJob||cursor==CompleteJob))),pos,guarded_send);
     notice=online_mini_status(result,czech_ui());
    }
   }
  }
  const float e=std::clamp(animation,0.f,1.f);
  const float x=.55f,y=.052f+(1.f-e)*.043f,w=EventsPhone::width;
  EventsPhone::shell(rect,x,y,e);
  if(!shown){presented={};return;}
  text(x+.034f,y+.028f,"LIBERTYLINK   /   F3",.24f,154,193,177);
  text(x+.034f,y+.061f,"Events",.46f,245,249,245);
  const auto status=!local_free?mini_access_label(access):!compatible?mini_label("Waiting for compatible relay","Cekam na kompatibilni server"):state.host==self?mini_label("HOST / PARTY CONTROL","HOSTITEL / OVLADANI PARTY"):mini_label("PLAYER / PARTY","HRAC / PARTY");
  EventsPhone::line(text,x+.034f,y+.155f,status,.23f,w-.068f,local_free&&compatible?104u:240u,local_free&&compatible?216u:178u,local_free&&compatible?162u:102u);
  const auto group=EventsPhone::tab(cursor);
  EventsPhone::line(text,x+.034f,y+.192f,"<  "+EventsPhone::title(group)+"  >",.30f,w-.102f,236,245,239);
  text(x+.322f,y+.194f,std::to_string(group+1)+"/7",.20f,154,193,177);
  for(size_t j=0;j<EventsPhone::tabs;++j)rect(x+.034f+j*.047f,y+.235f,.037f,.004f,j==group?92:69,j==group?213:84,j==group?147:80,255);
  const auto onoff=[&](uint16_t option){return (state.enabled&option)==option?mini_label("ON","ZAP"):mini_label("OFF","VYP");};
  const auto host_detail=[&](std::string value){return !local_free?mini_access_label(access):!compatible?mini_label("Waiting for relay","Cekam na server"):state.host==self?value:mini_label("Host only","Pouze hostitel");};
  const auto config_detail=[&](uint16_t flags){return host_detail((state.supported&flags)!=flags?mini_label("Unavailable on relay","Server nepodporuje"):state.race_active?mini_label("Locked during event","Zamceno behem minihry"):onoff(flags));};
  const auto vehicle_detail=vehicle_supported?driver_pose?mini_label("Driver pose ready","Ridic pripraven"):mini_label("Enter supported car as driver","Nastup do podporovaneho vozu jako ridic"):mini_label("Vehicle replication unavailable","Synchronizace vozidel nedostupna");
  const std::string titles[]={mini_label("Shared GPS","Sdilena GPS"),mini_label("Party and racing","Party a zavody"),mini_label("Solo Time Trial","Solo casovka"),mini_label("Cops & Robbers","Policajti a lupici"),mini_label("Join police team","Hrat za policisty"),mini_label("Join runner team","Hrat za lupice"),mini_label("Leave team","Opustit tym"),mini_label("Start Cops & Robbers","Spustit policajty a lupice"),mini_label("Join party","Pripojit do party"),mini_label("Add checkpoint here","Pridat checkpoint zde"),mini_label("Clear course","Smazat trasu"),mini_label("Number of laps","Pocet kol"),mini_label("Start race","Spustit zavod"),mini_label("Start Time Trial","Spustit casovku"),mini_label("Stop current event","Ukoncit minihru"),mini_label("VIP Convoy","VIP konvoj"),mini_label("Select VIP driver","Hrat jako VIP ridic"),mini_label("Join escort","Hrat jako doprovod"),mini_label("Start VIP Convoy","Spustit VIP konvoj"),mini_label("Zombie waves (host preview)","Zombie vlny (hostitelsky test)"),mini_label("Start host waves","Spustit vlny hostitele"),mini_label("Observe host score","Sledovat skore hostitele"),mini_label("Checkpoint jobs","Checkpoint zakazky"),mini_label("Capture job route point","Zaznamenat bod trasy"),mini_label("Clear job route","Smazat trasu"),mini_label("Legacy taxi checkpoints","Starsi taxi checkpointy"),mini_label("Accept job","Prijmout zakazku"),mini_label("Complete job","Dokoncit zakazku"),mini_label("Abort job","Zrusit zakazku"),mini_label("Cargo checkpoint jobs","Nakladni checkpoint zakazky"),mini_label("Offer cargo job","Nabidnout nakladni zakazku"),mini_label("Verified taxi checkpoints","Overene taxi checkpointy"),mini_label("Co-op human passenger taxi","Co-op taxi s hracem"),mini_label("Join as taxi passenger","Pripojit se jako pasazer taxi"),mini_label("Close menu","Zavrit menu"),mini_label("Multiplayer","Multiplayer"),mini_label("Trainer","Trainer")};
  const auto event_status=state.job_active?state.job_kind==2?mini_label("Cargo job in progress","Nakladni zakazka probiha"):mini_label("Taxi job in progress","Taxi zakazka probiha"):state.zombie_active?mini_label("Host zombie preview","Test zombie u hostitele"):state.vip_active?mini_label("VIP Convoy in progress","VIP konvoj probiha"):state.cops_active?mini_label("Cops & Robbers in progress","Policajti a lupici probihaji"):state.trial_active?mini_label("Time Trial in progress","Casovka probiha"):mini_label("Race in progress","Zavod probiha");
  const std::string details[]={config_detail(module_gps),config_detail(module_party|module_race),config_detail(module_trial),config_detail(module_cops),state.role==1?mini_label("Selected","Vybrano"):mini_label("Select role","Vybrat roli"),state.role==2?mini_label("Selected","Vybrano"):mini_label("Select role","Vybrat roli"),mini_label("Spectate","Divak"),host_detail(state.race_active?event_status:mini_label("Both teams; 90 second round","Oba tymy; kolo 90 sekund")),
   (state.trial_active?mini_label("Solo event; party locked","Solo minihra; party uzamcena"):((state.joined?mini_label("Joined / players: ","Pripojeno / hraci: "):mini_label("Players: ","Hraci: "))+std::to_string(state.count)+"/4")),
   host_detail(vehicle_detail),host_detail(std::to_string(online.course.size())+"/8  "+mini_label("checkpoints","checkpointu")),host_detail(std::to_string(online.laps)+"/3"),
   host_detail(state.race_active?event_status:mini_label("2+ joined players / 2+ points","2+ hraci / 2+ checkpointy")),
   host_detail(state.race_active?event_status:mini_label("Host only / 2+ points","Pouze hostitel / 2+ checkpointy")),
   host_detail(state.race_active?event_status:mini_label("No event active","Minihra neprobiha")),config_detail(module_vip),host_detail(state.role==3?mini_label("Selected","Vybrano"):mini_label("Select role","Vybrat roli")),state.role==4?mini_label("Selected","Vybrano"):mini_label("Select role","Vybrat roli"),host_detail(state.race_active?event_status:mini_label("VIP + escort / 2+ points","VIP + doprovod / 2+ checkpointy")),config_detail(module_zombie),host_detail(state.race_active?event_status:mini_label("On foot / host only","Pesky / jen hostitel")),state.zombie_active&&state.joined&&state.host!=self?mini_label("Stop observing","Ukoncit sledovani"):mini_label("Score only; not shared NPCs","Jen skore; bez sdilenych NPC"),config_detail(module_jobs),host_detail(std::to_string(state.job_draft)+"/2 "+mini_label("captured server points","body ze serveru")),host_detail(mini_label("Clear draft","Smazat navrh")),host_detail(state.job_active?event_status:mini_label("Legacy: checkpoints; no passenger","Starsi: checkpointy; bez pasazera")),state.job_kind==2?mini_label("Supported cargo driver required","Podporovany nakladni ridic nutny"):(state.job_kind==3||state.job_kind==4)?mini_label("Generation-verified taxi required","Nutne overene taxi"):mini_label("Actual taxi driver required","Ridic skutecneho taxi nutny"),mini_label("At destination","V cili"),mini_label("Driver only","Jen ridic"),config_detail(module_cargo),host_detail(state.job_active?event_status:mini_label("2 points / Mule, Yankee, Boxville","2 body / Mule, Yankee, Boxville")),host_detail((state.supported&module_taxi_proof)?mini_label("Same taxi verified; no NPC passenger","Stejne taxi overeno; bez NPC pasazera"):mini_label("Waiting for taxi proof capability","Cekam na podporu overeni taxi")),host_detail((state.supported&module_human_taxi_proof)?mini_label("Requires a real second player","Vyzaduje druheho skutecneho hrace"):mini_label("Seat proof unavailable","Overeni sedadla nedostupne")),mini_label("Explicit passenger opt-in","Vyslovne prihlaseni pasazera"),mini_label("Return to game","Zpet do hry"),mini_label("Open existing network menu","Otevrit sitove menu"),mini_label("Open existing trainer menu","Otevrit menu traineru")};
  static_assert(std::size(titles)==Rows&&std::size(details)==Rows);
  constexpr size_t visible=6;
  const size_t first=std::max(EventsPhone::starts[group],cursor>=visible?cursor-visible+1:0);
  for(size_t i=first;i<EventsPhone::starts[group+1]&&i<first+visible;++i){
   const float ry=y+.253f+float(i-first)*.078f;
   EventsPhone::card(rect,x+.023f,ry,w-.046f,.071f,i==cursor,e);
   const auto option=config_mask(i);
   const bool retry=compatible&&local_free&&config_write.retry_allowed(state,self,option,now);
   const bool config_locked=config_write.locked(now)&&i<Close&&!retry;
   const bool unavailable_config=config_mask(i)&&(!compatible||!local_free||state.host!=self||state.race_active||(state.supported&config_mask(i))!=config_mask(i));
   const bool disabled=config_locked||unavailable_config||(i==StopRace&&(!compatible||!local_free||state.host!=self||!state.race_active));
   EventsPhone::line(text,x+.037f,ry+.008f,titles[i],.29f,w-.074f,disabled?171u:246u,disabled?180u:249u,disabled?179u:253u);
   EventsPhone::line(text,x+.037f,ry+.038f,retry?mini_label("Retry exact configuration","Zopakovat puvodni nastaveni"):config_locked?(config_write.status(now)==OnlineConfigStatus::Unconfirmed?mini_label("Unconfirmed - reconnect to edit","Nepotvrzeno - pripoj se znovu"):mini_label("Waiting for server confirmation","Cekam na potvrzeni serveru")):details[i],.22f,w-.074f,178,199,190);
  }
  if(config_write.status(now)==OnlineConfigStatus::Pending)
   EventsPhone::line(text,x+.032f,y+.735f,mini_label("Configuration pending - wait for relay","Nastaveni ceka na potvrzeni serveru"),.20f,w-.064f,244,190,106);
  else if(config_write.status(now)==OnlineConfigStatus::Unconfirmed)
   EventsPhone::line(text,x+.032f,y+.735f,mini_label("Unconfirmed - retry original option or reconnect","Nepotvrzeno - zopakuj puvodni volbu nebo se pripoj znovu"),.20f,w-.064f,244,190,106);
  else if(!notice.empty())EventsPhone::line(text,x+.032f,y+.735f,notice,.20f,w-.064f,244,190,106);
  else if(compatible&&!vehicle_supported)EventsPhone::line(text,x+.032f,y+.735f,mini_label("Vehicle sync unavailable: race progress disabled","Synchronizace vozidel nedostupna: zavod nelze merit"),.18f,w-.064f,242,160,91);
  EventsPhone::line(text,x+.032f,y+.786f,mini_label("LEFT/RIGHT APPS | UP/DOWN SELECT","VLEVO/VPRAVO APLIKACE | NAHORU/DOLU"),.21f,w-.064f,195,208,204);
  EventsPhone::line(text,x+.032f,y+.821f,mini_label("F3 CLOSE  |  ENTER SELECT","F3 ZAVRIT | ENTER VYBER"),.21f,w-.125f,92,213,147);
  text(x+.31f,y+.821f,std::to_string(cursor+1)+"/"+std::to_string(Rows),.19f,195,192,185);
  presented={local_free&&compatible,state.race_active,cursor,self,state.host,state.epoch,state.revision,state.enabled};
 }

};
inline MiniGamesMenu& minigames_menu(){static MiniGamesMenu m;return m;}
inline void suspend_minigames(){suspend_zombie_mode();if(online_zombie_wave().has_work())online_zombie_wave().aborted=true;checkpoint_rush().clear();minigames_menu().close_immediate();minigames_menu().reset_online();race_marker_reset_requested=true;}
template<class Rect,class Text> void draw_minigame_hud(Clock::time_point now,Rect rect,Text text){
 if(minigame_menu_open)return;
 const auto& rush=checkpoint_rush();
 if(zombie_mode_on()||(!rush.running()&&zombie_result_visible(now))){
  rect(.70f,.16f,.265f,.133f,21,25,25,240);
  rect(.70f,.16f,.265f,.003f,92,213,147,255);
  text(.713f,.175f,mini_label("ZOMBIE SURVIVAL","ZOMBIE REZIM"),.25f,245,245,241);
  if(zombie_mode_on()){
   text(.713f,.203f,mini_label("Wave ","Vlna ")+std::to_string(zombie_wave_number(zombie_kill_count()))+"/3   |   "+std::to_string(zombie_seconds_left(now))+"s",.23f,232,141,58);
   const auto wave=zombie_wave_number(zombie_kill_count());
   const unsigned start=wave==1?0u:wave==2?4u:10u,target=wave==1?4u:wave==2?6u:8u;
   const auto done=std::min(target,zombie_kill_count()-start);
   rect(.713f,.235f,.239f,.008f,56,66,61,255);
   rect(.713f,.235f,.239f*float(done)/float(target),.008f,92,213,147,255);
   const auto rest=now<zombie_local_rest_until?std::chrono::duration_cast<std::chrono::seconds>(zombie_local_rest_until-now+std::chrono::milliseconds(999)).count():0;
   text(.713f,.252f,rest?mini_label("Next wave in ","Dalsi vlna za ")+std::to_string(rest)+"s":mini_label("Alive: ","Zivi: ")+std::to_string(zombie_local_alive)+" | "+mini_label("NPCs down: ","NPC vyrazena: ")+std::to_string(zombie_kill_count())+"/18",.19f,211,225,217);
  }else{
   const char* en="Challenge stopped";const char* cz="Vyzva ukoncena";
   if(zombie_local_result==ZombieLocalResult::Won){en="All 3 waves survived!";cz="Vsechny 3 vlny prezity!";}
   if(zombie_local_result==ZombieLocalResult::PlayerDown){en="Player down";cz="Hrac padl";}
   if(zombie_local_result==ZombieLocalResult::TimeUp){en="Time up";cz="Cas vyprsel";}
   text(.713f,.203f,mini_label(en,cz),.23f,232,141,58);
  }
 }else if(rush.running()||(!rush.result.empty()&&now<rush.result_until)){
  rect(.70f,.16f,.265f,.095f,21,21,21,230);
  rect(.70f,.16f,.265f,.003f,232,141,58,255);
  text(.713f,.175f,rush.running()&&!rush.world_marker_drawn?mini_label("CHECKPOINTS / HUD ONLY","CHECKPOINTY / JEN HUD"):mini_label("CHECKPOINT RUSH","CHECKPOINTY"),.25f,245,245,241);
  if(rush.running()){
   text(.713f,.203f,std::to_string(rush.reached)+"/5   |   "+std::to_string(rush.seconds_left(now))+"s",.25f,232,141,58);
   text(.713f,.228f,mini_label("Target: ","Cil: ")+rush.target_label(),.22f,245,245,241);
  }else text(.713f,.203f,rush.result,.22f,232,141,58);
 }
}
template<class Nickname,class Rect,class Text>
void draw_online_minigame_hud(const ModuleState& state,uint64_t self,bool vehicle_supported,bool driver_pose,Clock::time_point now,Nickname nickname,Rect rect,Text text){
 if(minigame_menu_open||!fresh_online_modules(state,now)||!state.race_active||(!state.joined&&!state.trial_active&&!state.cops_active&&!state.vip_active&&!state.zombie_active&&!state.job_active))return;
 if(state.job_active){
 rect(.67f,.14f,.295f,.12f,21,21,21,230);rect(.67f,.14f,.295f,.003f,232,141,58,255);
 text(.683f,.153f,state.job_kind==2?mini_label("CARGO CHECKPOINT JOB","NAKLADNI CHECKPOINT ZAKAZKA"):state.job_kind==4?mini_label("CO-OP HUMAN TAXI","CO-OP TAXI S HRACEM"):state.job_kind==3?mini_label("VERIFIED TAXI CHECKPOINTS","OVERENE TAXI CHECKPOINTY"):mini_label("LEGACY TAXI CHECKPOINTS","STARSI TAXI CHECKPOINTY"),.235f,245,245,241);
 std::string label;switch(state.job_state){case 1:label=mini_label("Open offer / F3 accept","Otevrena zakazka / F3 prijmout");break;case 2:label=state.job_kind==4?mini_label("Pickup: passenger joins and sits","Nastup: pasazer se pripoji a usedne"):mini_label("Drive to pickup checkpoint","Jed k vychozimu bodu");break;case 3:label=state.job_kind==4?mini_label("Destination: passenger exits","Cil: pasazer vystoupi"):mini_label("Drive to destination","Jed do cile");break;case 4:label=mini_label("F3 complete at destination","F3 dokoncit v cili");break;case 5:label=mini_label("Completed: ","Dokonceno: ")+std::to_string(state.job_points)+mini_label(" session points"," bodu relace");break;default:label=mini_label("Job ended","Zakazka ukoncena");}
 text(.683f,.181f,label,.22f,232,141,58);text(.683f,.21f,(state.job_state<=4?std::to_string(((state.job_state==1?60000u:180000u)-std::min(state.job_state==1?60000u:180000u,state.elapsed_ms)+999)/1000)+(state.job_kind==4?mini_label("s left | real seat proof","s zbyva | overeni sedadla"):mini_label("s left | checkpoint only","s zbyva | jen checkpoint")):mini_label("No game money or saves","Bez hernich penez a ulozeni")),.19f,245,245,241);return;
 }
 if(state.zombie_active){
 if(!state.joined)return;rect(.67f,.14f,.295f,.12f,21,21,21,230);rect(.67f,.14f,.295f,.003f,232,141,58,255);
 text(.683f,.153f,mini_label("ZOMBIE WAVES / HOST PREVIEW","ZOMBIE VLNY / TEST HOSTITELE"),.235f,245,245,241);
 text(.683f,.181f,(state.zombie_finished?(state.zombie_won?mini_label("Completed","Dokonceno"):mini_label("Time expired","Cas vyprsel")):mini_label("Wave ","Vlna ")+std::to_string(state.zombie_count<4?1:state.zombie_count<10?2:3)+"/3")+" | "+std::to_string(state.zombie_count)+"/18",.22f,232,141,58);
 text(.683f,.21f,state.host==self?mini_label("Host local NPCs only","Jen mistni NPC hostitele"):mini_label("Observer: score only","Divak: pouze skore"),.19f,245,245,241);return;
 }
 if(state.vip_active){
 rect(.67f,.14f,.295f,.15f+.028f*state.count,21,21,21,230);rect(.67f,.14f,.295f,.003f,232,141,58,255);
 text(.683f,.153f,mini_label("VIP CONVOY","VIP KONVOJ"),.26f,245,245,241);
 auto leader=state.standings[0];for(size_t i=0;i<state.count;++i)if(state.standings[i].role==3)leader=state.standings[i];
 text(.683f,.181f,state.vip_finished?(state.vip_won?mini_label("Convoy completed","Konvoj dokoncen"):mini_label("Time expired","Cas vyprsel")):mini_label("Shared CP ","Spolecny CP ")+std::to_string(unsigned(leader.checkpoint)+1)+" | "+std::to_string((180000-std::min(180000u,state.elapsed_ms)+999)/1000)+"s",.23f,232,141,58);
 text(.683f,.21f,(!state.vip_finished&&state.joined&&(!driver_pose||!vehicle_supported))?mini_label("Supported driver required","Podporovany ridic nutny"):mini_label("Drive together to the gate","Jedte spolecne k checkpointu"),.20f,245,245,241);
 for(size_t i=0;i<state.count&&i<state.standings.size();++i){auto r=state.standings[i];auto name=r.id==self?mini_label("You","Ty"):nickname(r.id);if(name.empty())name=mini_label("Player","Hrac")+std::to_string(i+1);if(name.size()>16)name.resize(16);text(.683f,.24f+float(i)*.027f,name+" | "+(r.role==3?mini_label("VIP driver","VIP ridic"):mini_label("Escort","Doprovod")),.22f,245,245,241);}
 return;
 }
 if(state.cops_active){
 unsigned caught=0,runners=0;for(size_t i=0;i<state.count&&i<state.standings.size();++i){auto r=state.standings[i];if(r.role==2){++runners;caught+=r.captured;}}
 rect(.67f,.14f,.295f,.15f+.028f*state.count,21,21,21,230);rect(.67f,.14f,.295f,.003f,232,141,58,255);
 text(.683f,.153f,mini_label("COPS & ROBBERS","POLICAJTI A LUPICI"),.26f,245,245,241);
 text(.683f,.181f,(state.cops_finished?(caught==runners?mini_label("Police wins","Policie vitezi"):mini_label("Runners win","Lupici vitezi")):mini_label("Time left: ","Zbyva: ")+std::to_string((90000-std::min(90000u,state.elapsed_ms)+999)/1000)+ "s"),.23f,232,141,58);
 text(.683f,.21f,mini_label("Police score: ","Skore policie: ")+std::to_string(caught)+"/"+std::to_string(runners)+" | 8m / 2s",.22f,245,245,241);
 for(size_t i=0;i<state.count&&i<state.standings.size();++i){auto r=state.standings[i];auto name=r.id==self?mini_label("You","Ty"):nickname(r.id);if(name.empty())name=mini_label("Player","Hrac")+std::to_string(i+1);if(name.size()>16)name.resize(16);text(.683f,.24f+float(i)*.027f,name+" | "+(r.role==1?mini_label("Police","Policie"):r.captured?mini_label("Caught","Chycen"):mini_label("Runner","Lupic")),.22f,245,245,241);}
 return;
 }
 const auto rows=online_standings(state);
 const float height=.12f+.028f*float(rows.size());
 rect(.67f,.14f,.295f,height,21,21,21,230);
 rect(.67f,.14f,.295f,.003f,232,141,58,255);
 text(.683f,.153f,state.trial_active?mini_label("TIME TRIAL","CASOVKA"):mini_label("LAN RACE","LAN ZAVOD"),.26f,245,245,241);
 const auto progress=state.trial_active&&!state.joined?mini_label("Watching host | ","Sledujes hostitele | ")+online_elapsed(state.elapsed_ms):state.finish_ms?mini_label("Finished: ","Dokonceno: ")+online_elapsed(state.finish_ms):
  mini_label("Lap ","Kolo ")+std::to_string(std::min<unsigned>(state.lap+1,state.laps))+"/"+std::to_string(state.laps)+" | "+mini_label("CP ","CP ")+std::to_string(unsigned(state.checkpoint)+1)+" | "+online_elapsed(state.elapsed_ms);
 text(.683f,.181f,progress,.225f,232,141,58);
 if(state.joined&&!state.finish_ms&&(!vehicle_supported||!driver_pose))text(.683f,.206f,mini_label("Supported driver pose required","Vyzadovano podporovane vozidlo / ridic"),.18f,242,160,91);
 else text(.683f,.206f,mini_label("RELAY STANDINGS","PORADI ZE SERVERU"),.20f,245,245,241);
 for(size_t i=0;i<rows.size();++i){
  auto r=rows[i];auto name=r.id==self?mini_label("You","Ty"):nickname(r.id);
  if(name.empty()){char fallback[24]{};std::snprintf(fallback,sizeof fallback,"Player %04X",unsigned(r.id&0xffff));name=fallback;}
  if(name.size()>16)name.resize(16);
  const std::string value=r.finish_ms?online_elapsed(r.finish_ms):"L"+std::to_string(unsigned(r.lap)+1)+" CP"+std::to_string(unsigned(r.checkpoint)+1);
  text(.683f,.238f+float(i)*.027f,std::to_string(i+1)+". "+name+"  "+value,.22f,245,245,241);
 }
}
}
