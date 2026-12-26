// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 auto t=Clock::now();
 MissionRouteObservation local;HostStoryState scope{5,3,true,t};local.available(true);
 assert(!local.frame(true,scope,1,7,t));
 local.observe("unknown",17,true,t);assert(!local.frame(true,scope,1,7,t));
 local.observe("ROMAN1",42,true,t);assert(local.frame(true,scope,1,7,t)==42);
 local.observe("roman1",42,false,t);assert(!local.frame(true,scope,1,7,t));
 local.observe("roman1",42,true,t);local.forget(42);assert(!local.frame(true,scope,1,7,t));
 local.observe("roman1",42,true,t);assert(!local.frame(true,scope,2,8,t));
 assert(!local.frame(true,scope,1,9,t)); // cannot revive A via A-B-A
 local.observe("roman1",42,true,t);assert(local.frame(true,scope,1,9,t)==42);
 assert(!local.frame(true,scope,1,9,t+std::chrono::milliseconds(501)));
 local.observe("roman1",42,true,t+std::chrono::milliseconds(501));
 assert(!local.frame(false,scope,1,9,t+std::chrono::milliseconds(501)));
 local.observe("roman1",42,true,t);assert(!local.frame(true,scope,1,9,t)); // stale hook while not host
 local.available(false);local.observe("roman1",42,true,t);assert(!local.frame(true,scope,1,9,t));
 HostStoryState s{5,3,true,t};HostMissionRoute state{},first{};
 auto b=mission_route_sample(5,3,7,true,{21,22,6,0});std::memcpy(b.data(),"LLS6DN00",8);
 assert(parse_mission_route(b.data(),b.size(),first));assert(accept_mission_route(state,first,s,t));
 auto wrong=first;wrong.pose.x=999;assert(!accept_mission_route(state,wrong,s,t));
 wrong=first;wrong.epoch=2;assert(!accept_mission_route(state,wrong,s,t));
 wrong=first;wrong.revision=6;assert(!accept_mission_route(state,wrong,s,t));
 b[25]=1;assert(!parse_mission_route(b.data(),b.size(),wrong));b[25]=0;
 // New packets bind to exact relay candidate revision rather than merely the name.
 HostMissionRoute verified{};auto vb=verified_mission_route_sample(5,3,11,1,7,{21,22,6,0});std::memcpy(vb.data(),"LLS6DN01",8);
 HostMissionRoute observed{};assert(parse_mission_route(vb.data(),vb.size(),observed)&&observed.verified&&observed.candidate==1&&observed.candidate_revision==7);
 HostMissionCandidate mc{5,3,7,1,t};assert(accept_mission_route(verified,observed,s,t));assert(verified_route_candidate_matches(verified,s,mc,t));
 mc.seq=8;mc.candidate=2;restrict_verified_route(verified,s,mc,t);assert(!verified.present);
 mc.seq=9;mc.candidate=1;assert(!accept_mission_route(verified,observed,s,t)); // old response cannot revive
 assert(!accept_mission_route(verified,first,s,t)); // downgrade
 vb[26]=1;assert(!parse_mission_route(vb.data(),vb.size(),observed));vb[26]=0;
 vb[43]=0;assert(!parse_mission_route(vb.data(),vb.size(),observed));vb[43]=7;
 assert(!parse_mission_route(vb.data(),vb.size()-1,observed));
 if(argc==1){std::cout<<"Pure route scope, verified wire and delayed candidate retirement passed\n";return 0;}
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 if(!port||port==27890||port==27891||port>65535)return 2;
 Client host,guest;Pose a{10,10,5,0},g{15,15,5,0},dest{50,60,8,0};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto host_only=[&](auto now){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(true,now);};
 assert(until(host_only,[&](auto now){auto h=host.story(now);return host.connected(now)&&h.id==host.identity()&&h.active;}));
 auto both=[&](auto now,bool active){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(active,now);guest.tick(g,now,"127.0.0.1",port);guest.send_story_sample(false,now);};
 assert(until([&](auto now){both(now,true);},[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.story(now).active;}));
 auto publish=[&](auto now,bool present){both(now,true);host.send_mission_route(present,dest,now);guest.send_mission_route(true,{999,999,1,0},now);};
 assert(until([&](auto now){publish(now,true);},[&](auto now){auto v=guest.mission_route(now);return v.present&&v.id==host.identity()&&v.pose.x==50;}));
 dest.x=75;
 assert(until([&](auto now){publish(now,true);},[&](auto now){return guest.mission_route(now).present&&guest.mission_route(now).pose.x==75;}));
 assert(until([&](auto now){publish(now,false);},[&](auto now){auto v=guest.mission_route(now);return !v.present&&v.revision>0;}));
 assert(until([&](auto now){publish(now,true);},[&](auto now){return guest.mission_route(now).present;}));
 // Upgrade the same registered host to candidate-verified wire; poll through actual clients.
 uint8_t candidate=1;dest.x=85;
 auto verified_publish=[&](auto now,bool present){both(now,true);host.send_mission_candidate(candidate,now);guest.send_mission_candidate(0,now);host.send_verified_mission_route(present,candidate,dest,now);guest.send_verified_mission_route(false,0,{},now);};
 assert(until([&](auto now){verified_publish(now,true);},[&](auto now){auto v=guest.mission_route(now);return v.verified&&v.present&&v.candidate==1&&v.candidate_revision&&v.pose.x==85;}));
 const auto first_revision=guest.mission_route(Clock::now()).candidate_revision;
 candidate=2;
 assert(until([&](auto now){verified_publish(now,false);},[&](auto now){auto v=guest.mission_route(now);return guest.observed_host_mission(now)==2&&!v.present;}));
 candidate=1;dest.x=95;
 assert(until([&](auto now){verified_publish(now,true);},[&](auto now){auto v=guest.mission_route(now);return v.verified&&v.present&&v.candidate==1&&v.candidate_revision!=first_revision&&v.pose.x==95;}));
 const auto epoch=guest.story(Clock::now()).epoch;
 assert(until([&](auto now){both(now,false);},[&](auto now){return guest.story(now).id==host.identity()&&!guest.story(now).active&&guest.story(now).epoch!=epoch&&!guest.mission_route(now).present;}));
 std::cout<<"Mission route observer, actual C++ -> Go -> C++ route publish/update/clear/epoch teardown passed\n";
}

