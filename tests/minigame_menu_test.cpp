// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
using namespace llmp_native;
int main(){
 const auto start=Clock::time_point{}+std::chrono::seconds(1);
 auto& menu=minigames_menu();auto& rush=checkpoint_rush();
 MiniGameKeyFrame key;
 unsigned rects=0,texts=0;
 auto rect=[&](float,float,float,float,unsigned,unsigned,unsigned,unsigned){++rects;};
 auto text=[&](float,float,const std::string&,float,unsigned,unsigned,unsigned){++texts;};
 auto frame=[&](MiniAccess access,bool foot,int vk=0,bool toggle=false){key.hit.fill(false);if(vk)key.hit[vk]=true;menu.frame(start,access,foot,key,toggle,rect,text);};
 assert(!menu.open()&&!minigame_active());
 menu.toggle();assert(menu.open()&&minigame_menu_open);
 key.hit.fill(false);key.hit[0x28]=key.hit[0x0d]=true;
 menu.frame(start,MiniAccess::Ready,true,key,false,rect,text);
 assert(menu.open()&&!minigame_active()); // navigation+Enter must not start selected row
 frame(MiniAccess::Ready,true,0x26); // restore default row
 frame(MiniAccess::Network,true,0x0d);assert(menu.open()&&!minigame_active());
 frame(MiniAccess::Story,true,0x0d);assert(menu.open()&&!minigame_active());
 frame(MiniAccess::Indoor,true,0x0d);assert(menu.open()&&!minigame_active());
 frame(MiniAccess::Ready,true,0x0d,true);assert(menu.open()&&!minigame_active()); // opening edge cannot activate
 frame(MiniAccess::Ready,true,0x0d);assert(!menu.open()&&zombie_mode_on()&&!rush.running());
 menu.toggle();frame(MiniAccess::Ready,true,0x28);frame(MiniAccess::Ready,false,0x0d);assert(menu.open()&&zombie_mode_on()&&!rush.running());
 frame(MiniAccess::Ready,true,0x0d);assert(!menu.open()&&!zombie_mode_on()&&rush.running());
 auto safe=[](Pose p,Pose& out){out=p;return true;};
 Pose where{500,500,20,0};rush.tick(true,true,1,where,start,safe);assert(rush.has_target&&rush.seconds_left(start)==90);
 assert(!rush.target_label().empty());assert(rush.direction(where)=="N");
 for(unsigned i=0;i<CheckpointRush::goal;++i){where=rush.target;rush.tick(true,true,1,where,start+std::chrono::seconds(5*(i+1)),safe);}
 assert(!rush.running()&&rush.reached==5&&!rush.result.empty());
 rush.start();rush.tick(true,true,1,where,start,safe);
 rush.tick(true,true,1,where,start+std::chrono::seconds(91),safe);assert(!rush.running());
 rush.start();rush.tick(true,true,1,where,start,[](Pose,Pose&){return false;});assert(!rush.running());
 rush.start();rush.tick(true,true,1,where,start,safe);
 rush.tick(true,false,1,where,start+std::chrono::seconds(1),safe);assert(!rush.running());
 rush.start();rush.tick(true,true,1,where,start,safe);
 rush.tick(false,true,1,where,start+std::chrono::seconds(1),safe);assert(!rush.running());
 rush.start();rush.tick(true,true,1,where,start,safe);
 Pose teleported=where;teleported.x+=500;rush.tick(true,true,1,teleported,start+std::chrono::seconds(1),safe);assert(!rush.running());
 rush.start();rush.tick(true,true,1,where,start,safe);rush.tick(true,true,2,where,start+std::chrono::seconds(1),safe);assert(!rush.running());
 menu.toggle();frame(MiniAccess::Ready,true,0x28);frame(MiniAccess::Ready,true,0x0d);assert(rush.running());
 menu.toggle();frame(MiniAccess::Ready,true,0x28);frame(MiniAccess::Ready,true,0x28);frame(MiniAccess::Ready,true,0x0d);assert(!minigame_active()&&menu.open());
 suspend_minigames();assert(!menu.open()&&!minigame_menu_open&&!minigame_active()&&zombie_mode_reset_pending);
 // F3 Events remains the direct default. One directional jump enters the
 // original phone-inspired app rows; no actual phone hook or action bypass.
 MiniGamesMenu apps;MiniGameKeyFrame app_keys;
 auto app_frame=[&](std::initializer_list<int> taps,MiniAccess access=MiniAccess::Ready,bool network=false,bool toggled=false){
  app_keys.hit.fill(false);for(int vk:taps)app_keys.hit[vk]=true;
  apps.frame(start,access,true,app_keys,toggled,rect,text,network);
 };
 apps.toggle();app_frame({0x27,0x0d},MiniAccess::Ready,true);assert(apps.open()&&apps.take_shortcut()==PhoneMenuShortcut::None);
 app_frame({0x0d},MiniAccess::Ready,false);assert(apps.open()&&apps.take_shortcut()==PhoneMenuShortcut::None);
 app_frame({0x0d},MiniAccess::Unavailable,true);assert(apps.open()&&apps.take_shortcut()==PhoneMenuShortcut::None);
 app_frame({0x0d},MiniAccess::Story,true);assert(!apps.open()&&apps.take_shortcut()==PhoneMenuShortcut::Multiplayer&&apps.take_shortcut()==PhoneMenuShortcut::None);
 apps.toggle();app_frame({0x27});app_frame({0x28});app_frame({0x0d});assert(!apps.open()&&apps.take_shortcut(false)==PhoneMenuShortcut::None&&apps.take_shortcut()==PhoneMenuShortcut::None);
 apps.toggle();app_frame({0x27});app_frame({0x28});app_frame({0x0d});assert(!apps.open()&&apps.take_shortcut()==PhoneMenuShortcut::Trainer);
 apps.toggle();app_frame({0x27});app_frame({0x28});app_frame({0x0d});apps.close_immediate();assert(apps.take_shortcut()==PhoneMenuShortcut::None);

 assert(rects>0&&texts>0);
 MiniGameKeyFrame sampled;MenuKeyEdges edges;
 bool held=true;sampled.sample([&](int vk){return edges.pressed(vk,vk==0x72&&held);});assert(sampled.pressed(0x72));
 sampled.sample([&](int vk){return edges.pressed(vk,vk==0x72&&held);});assert(!sampled.pressed(0x72));
 held=false;sampled.sample([&](int vk){return edges.pressed(vk,vk==0x72&&held);});held=true;
 sampled.sample([&](int vk){return edges.pressed(vk,vk==0x72&&held);});assert(sampled.pressed(0x72));
 // A real frame-only checkpoint draw is independent of every zombie model,
 // ped creation, attack and cleanup native. No persistent blip handle exists.
 CheckpointRush frame_rush;
 MiniAccess access=MiniAccess::Ready;bool in_car=false,draw_available=true,safe_available=true;
 unsigned probes=0,reads=0,queries=0,draws=0;
 Pose native_pos{500,500,20,0},drawn{};
 auto frame_access=[&]{++reads;return access;};
 auto find=[&](uint32_t h){++probes;
  assert(h==checkpoint_position_native||h==checkpoint_safe_native||h==checkpoint_in_car_native||h==checkpoint_draw_native);
  return h==checkpoint_draw_native?draw_available:h==checkpoint_safe_native?safe_available:true;
 };
 auto foot=[&](uint32_t ped){assert(ped==1);return in_car;};
 auto pos=[&](uint32_t ped){assert(ped==1);return native_pos;};
 auto site=[&](Pose in,Pose& out){++queries;out=in;return true;};
 auto draw=[&](Pose p,float radius,unsigned r,unsigned g,unsigned b){++draws;drawn=p;assert(radius==CheckpointRush::reach_radius&&r==232&&g==141&&b==58);};
 auto native_frame=[&](bool connected,Clock::time_point t,uint32_t ped=1){checkpoint_native_frame(frame_rush,connected,ped,t,frame_access,find,foot,pos,site,draw);};
 frame_rush.start();native_frame(false,start);
 assert(frame_rush.running()&&frame_rush.world_marker_drawn&&draws==1&&queries==1&&drawn.y==frame_rush.target.y);
 auto first_target=frame_rush.target;native_frame(false,start+std::chrono::milliseconds(16));
 assert(draws==2&&queries==1); // frame-only drawing, no target mutation
 draw_available=false;native_frame(false,start+std::chrono::milliseconds(32));
 assert(frame_rush.running()&&!frame_rush.world_marker_drawn&&draws==2&&queries==1);
 rush=frame_rush;std::vector<std::string> hud_lines;
 auto hud_text=[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){hud_lines.push_back(value);};
 draw_minigame_hud(start,rect,hud_text);
 assert(std::find(hud_lines.begin(),hud_lines.end(),mini_label("CHECKPOINTS / HUD ONLY","CHECKPOINTY / JEN HUD"))!=hud_lines.end());
 rush.clear();
 draw_available=true;native_pos=first_target;native_frame(false,start+std::chrono::seconds(1));
 assert(frame_rush.reached==1&&frame_rush.running()&&frame_rush.world_marker_drawn&&draws==3&&queries==2);
 assert(CheckpointRush::distance2(drawn,first_target)>0.f);
 for(unsigned k=1;k<CheckpointRush::goal;++k){native_pos=frame_rush.target;native_frame(false,start+std::chrono::seconds(k+1));}
 assert(!frame_rush.running()&&!frame_rush.world_marker_drawn&&frame_rush.reached==CheckpointRush::goal&&draws==6);
 frame_rush.start();native_frame(false,start);const unsigned before_draw=draws,before_probe=probes,before_read=reads;
 native_frame(true,start+std::chrono::milliseconds(1)); // connecting/connected -> no native calls
 assert(!frame_rush.running()&&!frame_rush.world_marker_drawn&&draws==before_draw&&probes==before_probe&&reads==before_read);
 for(auto unsafe:{MiniAccess::Unavailable,MiniAccess::Story,MiniAccess::Indoor}){
  access=MiniAccess::Ready;frame_rush.start();native_frame(false,start);access=unsafe;const unsigned prev=draws;
  native_frame(false,start+std::chrono::milliseconds(16));assert(!frame_rush.running()&&!frame_rush.world_marker_drawn&&draws==prev);
 }
 access=MiniAccess::Ready;frame_rush.start();native_frame(false,start);in_car=true;native_frame(false,start+std::chrono::milliseconds(16));
 assert(!frame_rush.running()&&!frame_rush.world_marker_drawn);in_car=false;
 frame_rush.start();safe_available=false;native_frame(false,start);assert(!frame_rush.running()&&!frame_rush.world_marker_drawn);safe_available=true;
 frame_rush.start();native_pos.x=unbits(0x7fc00000u);native_frame(false,start);assert(!frame_rush.running()&&!frame_rush.world_marker_drawn);native_pos={500,500,20,0};
 frame_rush.start();native_frame(false,start,0);assert(!frame_rush.running()&&!frame_rush.world_marker_drawn);
 frame_rush.start();native_frame(false,start);frame_rush.clear();const auto after_clear=draws;
 native_frame(false,start+std::chrono::milliseconds(16));assert(!frame_rush.world_marker_drawn&&draws==after_clear);

}
