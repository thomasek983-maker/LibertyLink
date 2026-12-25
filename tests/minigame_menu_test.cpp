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
 assert(rects>0&&texts>0);
 MiniGameKeyFrame sampled;MenuKeyEdges edges;
 bool held=true;sampled.sample([&](int vk){return edges.pressed(vk,vk==0x72&&held);});assert(sampled.pressed(0x72));
 sampled.sample([&](int vk){return edges.pressed(vk,vk==0x72&&held);});assert(!sampled.pressed(0x72));
 held=false;sampled.sample([&](int vk){return edges.pressed(vk,vk==0x72&&held);});held=true;
 sampled.sample([&](int vk){return edges.pressed(vk,vk==0x72&&held);});assert(sampled.pressed(0x72));
}
