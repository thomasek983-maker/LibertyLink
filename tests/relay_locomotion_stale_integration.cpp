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
 auto send_peer=[&](Client& c,Pose pose,Clock::time_point now,float vx){
  WorldEntity e{};e.id=e.owner=c.identity();e.kind=WorldPlayer;e.op=WorldSpawn;e.model=100;e.x=pose.x;e.y=pose.y;e.z=pose.z;e.heading=pose.h;e.vx=vx;e.state=vx?1|2|8|32:0;
  if(e.id)c.send_world({e},now);
 };
 auto tick=[&](Clock::time_point t,bool source_metadata,float vx){
  source.tick(source_pose,t,"127.0.0.1",port);if(source_metadata)send_peer(source,source_pose,t,vx);
  guest.tick(guest_pose,t,"127.0.0.1",port);send_peer(guest,guest_pose,t,0);
 };
 auto check=[&](Clock::time_point t,bool stale,RemoteMotion expected){
  const auto* meta=guest.world_entity(source.identity());if(!meta||!source.connected(t)||!guest.connected(t))return false;
  const Remote* peer=nullptr;for(const auto& r:guest.peers)if(r.id==source.identity())peer=&r;
  if(!peer||!remote_pose_fresh(peer->seen,t)||(stale!=bool(meta->state&world_player_motion_stale)))return false;
  if(stale){assert(meta->vx==0&&meta->vy==0&&meta->vz==0&&!(meta->state&(1|2|4|8|32)));}
  const auto p=remote_motion_plan(peer->goal,*meta,peer->seen,t,true);
  return p.mode==expected&&p.follow_pose;
 };
 auto until=[&](bool source_metadata,float vx,bool stale,RemoteMotion expected){
  const auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto t=Clock::now();tick(t,source_metadata,vx);if(check(t,stale,expected))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;
 };
 assert(until(true,3,false,RemoteMotion::Run));
 // Keep both transport connections fresh, but stop source WORLDPLAYER uplinks.
 // New guest uplinks force repeated snapshots of the old source observation.
 assert(until(false,0,true,RemoteMotion::Idle));
 assert(until(true,6,false,RemoteMotion::Sprint));
 std::cout<<"Native Client observed host movement, stale metadata with fresh position, and fresh movement recovery across real C++/Go UDP\n";
}
