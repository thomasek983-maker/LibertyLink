// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
int main(){
 using namespace std::chrono;
 const auto t=Clock::now();
 std::array<Remote,3> peers{};auto& p=peers[0];p.id=0xdeadbeef;p.goal={100,200,30,0};p.seen=t;p.nickname="Tomas";p.named_at=t;
 PeerPlayerMarkers marks;uint32_t next=100;std::unordered_map<uint32_t,std::pair<Pose,int>> native;
 native[1]={{100,200,30,0},8}; // ordinary waypoint, never ours
 native[2]={{100,200,30,0},6}; // same-colour other subsystem, never tracked
 unsigned made=0,updated=0,removed=0;
 auto create=[&](Pose x){uint32_t h=next++;native[h]={x,6};++made;return h;};
 auto update=[&](uint32_t h,Pose x){assert(h>=100);native.at(h).first=x;++updated;};
 auto remove=[&](uint32_t h){assert(h>=100);native.erase(h);++removed;};
 auto match=[&](uint32_t h,Pose x){auto it=native.find(h);return it!=native.end()&&peer_marker_matches(x,it->second.first,it->second.second);};
 auto tick=[&](bool enabled,auto now){marks.tick(peers,enabled,now,create,update,remove,match);};
 assert(peer_tag_label(p,0,t)=="Tomas"&&peer_tag_position(p,p.id,p.goal,t));
 assert(!peer_tag_position(p,5,p.goal,t));Pose invalid=p.goal;invalid.x=std::nanf("");
 assert(!peer_tag_position(p,p.id,invalid,t));
 assert(peer_tag_label(p,0,t+milliseconds(601)).empty());
 p.named_at=t+seconds(1);assert(fresh_peer_name(p,t).empty());assert(peer_tag_label(p,0,t)=="PLAYER 1");p.named_at=t;
 tick(true,t);assert(made==1);
 p.goal.x+=3;p.seen=t+milliseconds(300);tick(true,p.seen);assert(updated==1&&native.at(100).first.x==103);
 tick(true,p.seen+milliseconds(601));assert(removed==1&&marks.empty());
 p.seen=t+seconds(2);tick(true,p.seen);assert(made==2);
 native[101]={{200,200,30,0},8}; // recycled into an ordinary waypoint
 tick(true,p.seen+milliseconds(300));assert(updated==1&&native.count(101)&&removed==1);
 tick(true,p.seen+milliseconds(400));assert(made==2);marks.clear(remove,match);assert(native.count(101));
 p.seen=t+seconds(3);tick(true,p.seen);assert(made==3);
 tick(false,p.seen);assert(removed==2&&native.count(1)&&native.count(2));
 p.seen=t+seconds(4);tick(true,p.seen);assert(made==4);marks.clear(remove,match);assert(removed==3);
 p.nickname="";p.named_at=p.seen;assert(peer_tag_label(p,0,p.seen)=="PLAYER 1");
 // Story marker namespace retains the existing three-second lifetime.
 PeerMapMarkers story;uint32_t story_id=0;unsigned story_updates=0;
 story.tick(peers,true,p.seen,[&](Pose){story_id=88;return story_id;},[&](uint32_t,Pose){++story_updates;},[&](uint32_t){story_id=0;},[&](uint32_t h){return h==story_id;},[&](uint32_t h,Pose){return h==story_id;});
 story.tick(peers,true,p.seen+seconds(1),[&](Pose){return 88u;},[&](uint32_t,Pose){++story_updates;},[&](uint32_t){story_id=0;},[&](uint32_t h){return h==story_id;},[&](uint32_t h,Pose){return h==story_id;});
 assert(story_id==88&&story_updates==1);
 std::cout<<"Peer player markers: fresh position, recycled handle, cleanup, namespace and nickname PASS\n";
}
