// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 Client source,guest;Pose source_pose{10,10,5,0},guest_pose{15,15,5,0};
 auto send_peer=[&](Client& c,Pose pose,Clock::time_point now,float vx,uint16_t body=0){
  WorldEntity e{};e.id=e.owner=c.identity();e.kind=WorldPlayer;e.op=WorldSpawn;e.model=100;e.x=pose.x;e.y=pose.y;e.z=pose.z;e.heading=pose.h;e.vx=vx;e.state=(vx?1|2|8|32:0)|body;e.health=body?0:180;
  if(e.id)c.send_world({e},now);
 };
 auto tick=[&](Clock::time_point t,bool source_metadata,float vx,uint16_t body){
  source.tick(source_pose,t,"127.0.0.1",port);if(source_metadata)send_peer(source,source_pose,t,vx,body);
  guest.tick(guest_pose,t,"127.0.0.1",port);send_peer(guest,guest_pose,t,0);
 };
 auto check=[&](Clock::time_point t,bool stale,RemoteMotion expected,bool follow){
  const auto* meta=guest.world_entity(source.identity());if(!meta||!source.connected(t)||!guest.connected(t))return false;
  const Remote* peer=nullptr;for(const auto& r:guest.peers)if(r.id==source.identity())peer=&r;
  if(!peer||!remote_pose_fresh(peer->seen,t)||(stale!=bool(meta->state&world_player_motion_stale)))return false;
  if(stale){assert(meta->vx==0&&meta->vy==0&&meta->vz==0&&!(meta->state&(1|2|4|8|32)));}
  const auto p=remote_motion_plan(peer->goal,*meta,peer->seen,t,true);
  return p.mode==expected&&p.follow_pose==follow;
 };
 auto until=[&](bool source_metadata,float vx,bool stale,RemoteMotion expected,uint16_t body=0,bool follow=true){
  const auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto t=Clock::now();tick(t,source_metadata,vx,body);if(check(t,stale,expected,follow))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;
 };
 assert(until(true,3,false,RemoteMotion::Run));
 // Keep both transport connections fresh, but stop source WORLDPLAYER uplinks.
 // New guest uplinks force repeated snapshots of the old source observation.
 assert(until(false,0,true,RemoteMotion::Idle));
 assert(until(true,6,false,RemoteMotion::Sprint));
 assert(until(true,0,false,RemoteMotion::Idle,128,false));
 // Relay retains the old dead bit, but marks it stale. Fresh position
 // must still drive bounded correction rather than freeze the replica.
 source_pose.x+=3;
 assert(until(false,0,true,RemoteMotion::Idle));
 assert(until(true,3,false,RemoteMotion::Run));
 source_pose.h=90;assert(until(true,0,false,RemoteMotion::Aim,32));
 assert(until(false,0,true,RemoteMotion::Idle));
 std::cout<<"Native Client observed host movement, stale metadata with fresh position, and fresh movement recovery across real C++/Go UDP\n";
}
