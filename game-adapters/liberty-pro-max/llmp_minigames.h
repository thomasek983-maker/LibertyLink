#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// F3 local minigame menu, shared between both native GTA IV adapters.
#include "llmp_menu.h"
#include "llmp_zombie.h"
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
 bool requested=false,has_target=false;
 uint32_t player=0;
 unsigned reached=0;
 Pose target{},last{};
 Clock::time_point deadline{},result_until{};
 std::string result;
 bool running()const{return requested;}
 void start(){requested=true;has_target=false;player=0;reached=0;target={};deadline={};result.clear();result_until={};}
 void finish(const std::string& message,Clock::time_point now){requested=false;has_target=false;player=0;result=message;result_until=now+std::chrono::seconds(5);}
 void clear(){requested=false;has_target=false;player=0;result.clear();result_until={};}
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
  if(has_target&&distance2(where,target)<=4.f*4.f){
   has_target=false;if(++reached>=goal){finish(mini_label("Challenge complete!","Vyzva splnena!"),now);return;}
  }
  if(!has_target){
   // Ask the engine for a walkable point. Never move a player, NPC, vehicle or map blip.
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
inline void stop_minigames(){set_zombie_mode(false);checkpoint_rush().clear();}
inline bool minigame_active(){return zombie_mode_on()||checkpoint_rush().running();}
inline bool minigame_menu_open=false;
// Modal menu input remains owned on the frame that a selection closes F3.
inline bool minigame_input_owned=false;
struct MiniGameKeyFrame {
 std::array<bool,256> hit{};
 template<class Edge> void sample(Edge edge){hit.fill(false);for(int vk:{0x72,0x26,0x28,0x0d,0x08})hit[vk]=edge(vk);}
 bool pressed(int k)const{return k>=0&&k<int(hit.size())&&hit[k];}
};
class MiniGamesMenu {
 bool shown=false;
 size_t cursor=0;
 float animation=0;
 Clock::time_point last_frame{};
 std::string notice;
 public:
 bool open()const{return shown;}
 bool needs_draw()const{return shown||animation>.004f;}
 void close_immediate(){shown=false;animation=0;minigame_menu_open=false;}
 void toggle(){shown=!shown;cursor=0;notice.clear();minigame_menu_open=shown;}
 template<class Rect,class Text> void frame(Clock::time_point now,MiniAccess access,bool on_foot,const MiniGameKeyFrame& input,bool toggled,Rect rect,Text text){
  const float dt=last_frame==Clock::time_point{}?.016f:std::clamp(std::chrono::duration<float>(now-last_frame).count(),0.f,.10f);
  last_frame=now;animation+=((shown?1.f:0.f)-animation)*(1.f-std::exp(-dt*14.f));
  if(!shown&&animation<.004f){animation=0;return;}
  if(shown&&!toggled){
   if(input.pressed(0x26))cursor=(cursor+3)%4;
   if(input.pressed(0x28))cursor=(cursor+1)%4;
   if(input.pressed(0x08)){shown=false;minigame_menu_open=false;}
   else if(input.pressed(0x0d)){
    if(cursor==3){shown=false;minigame_menu_open=false;}
    else if(cursor==2){stop_minigames();notice=mini_label("Minigame stopped","Minihra ukoncena");}
    else if(access!=MiniAccess::Ready)notice=mini_access_label(access);
    else if(cursor==1&&!on_foot)notice=mini_label("Leave your vehicle first","Nejdrive vystup z vozidla");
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
  const float x=.31f,y=.16f+(1.f-e)*.06f,w=.38f,h=.58f;
  HudTheme::panel_frame(rect,x,y,w,h,e);
  if(!shown)return;
  text(x+.023f,y+.018f,"LIBERTYLINK",.43f,245,245,241);
  text(x+.023f,y+.064f,mini_label("MINIGAMES / F3","MINIHRY / F3"),.25f,232,141,58);
  text(x+.023f,y+.13f,mini_access_label(access),.245f,access==MiniAccess::Ready?104u:240u,access==MiniAccess::Ready?216u:178u,access==MiniAccess::Ready?162u:102u);
  const std::string titles[]={mini_label("Zombie survival","Zombie rezim"),mini_label("Checkpoint rush","Utek pres checkpointy"),mini_label("Stop minigame","Ukoncit minihru"),mini_label("Close menu","Zavrit menu")};
  const std::string details[]={zombie_mode_on()?mini_label("Active / defeated: ","Aktivni / porazeno: ")+std::to_string(zombie_kill_count()):mini_label("Survive waves of hostile NPCs","Preziti vln nepratel"),checkpoint_rush().running()?mini_label("Active / checkpoints: ","Aktivni / checkpointy: ")+std::to_string(checkpoint_rush().reached)+"/5":mini_label("5 checkpoints / 90 seconds / on foot","5 checkpointu / 90 sekund / pesky"),mini_label("Return to ordinary free roam","Zpet do volne hry"),mini_label("Keep the current mode running","Ponechat aktualni rezim")};
  for(size_t i=0;i<4;++i){
   const float ry=y+.18f+float(i)*.068f;
   if(i==cursor)HudTheme::selection(rect,x+.013f,ry-.002f,w-.026f,.06f,e,.5f+.5f*std::sin(std::chrono::duration<float>(now.time_since_epoch()).count()*3.8f));
   text(x+.029f,ry+.002f,titles[i],.315f,246,249,253);
   text(x+.029f,ry+.031f,details[i],.22f,207,206,197);
  }
  if(!notice.empty())text(x+.025f,y+.47f,notice,.23f,244,190,106);
  text(x+.025f,y+.515f,mini_label("UP/DOWN  SELECT  ENTER  START","NAHORU/DOLU  VYBER  ENTER  START"),.19f,195,192,185);
  text(x+.025f,y+.548f,mini_label("F3 / BACKSPACE  CLOSE","F3 / BACKSPACE  ZAVRIT"),.21f,232,141,58);
 }
};
inline MiniGamesMenu& minigames_menu(){static MiniGamesMenu m;return m;}
inline void suspend_minigames(){suspend_zombie_mode();checkpoint_rush().clear();minigames_menu().close_immediate();}
template<class Rect,class Text> void draw_minigame_hud(Clock::time_point now,Rect rect,Text text){
 if(minigame_menu_open)return;
 const auto& rush=checkpoint_rush();
 if(zombie_mode_on()){
  rect(.70f,.16f,.265f,.075f,21,21,21,230);
  rect(.70f,.16f,.265f,.003f,232,141,58,255);
  text(.713f,.175f,mini_label("ZOMBIE SURVIVAL","ZOMBIE REZIM"),.25f,245,245,241);
  text(.713f,.203f,mini_label("Defeated: ","Porazeno: ")+std::to_string(zombie_kill_count()),.23f,232,141,58);
 }else if(rush.running()||(!rush.result.empty()&&now<rush.result_until)){
  rect(.70f,.16f,.265f,.095f,21,21,21,230);
  rect(.70f,.16f,.265f,.003f,232,141,58,255);
  text(.713f,.175f,mini_label("CHECKPOINT RUSH","CHECKPOINTY"),.25f,245,245,241);
  if(rush.running()){
   text(.713f,.203f,std::to_string(rush.reached)+"/5   |   "+std::to_string(rush.seconds_left(now))+"s",.25f,232,141,58);
   text(.713f,.228f,mini_label("Target: ","Cil: ")+rush.target_label(),.22f,245,245,241);
  }else text(.713f,.203f,rush.result,.22f,232,141,58);
 }
}
}
