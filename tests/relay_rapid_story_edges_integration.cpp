#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono_literals;
int main(int argc,char** argv){
 auto t=Clock::now();HostStoryState h{};h.id=10;h.epoch=5;h.active=true;h.seen=t;StorySampleQueue q;bool sample=false;
 assert(q.next(10,h,true,t,sample)&&sample&&!q.pending());
 assert(q.next(10,h,false,t+10ms,sample)&&!sample&&q.pending());
 assert(!q.next(10,h,true,t+20ms,sample)&&q.pending());
 assert(q.next(10,h,true,t+120ms,sample)&&!sample&&q.pending());
 h.active=false;h.epoch=6;assert(q.next(10,h,true,t+130ms,sample)&&sample&&q.pending());
 h.active=true;h.epoch=7;assert(!q.next(10,h,true,t+140ms,sample)&&!q.pending());
 // More edges than the acknowledged queue can prove fail closed for mission effects.
 StorySampleQueue overflow;h.epoch=8;assert(overflow.next(10,h,true,t,sample));
 for(int i=1;i<=12;++i)(void)overflow.next(10,h,i%2==0,t+std::chrono::milliseconds(i),sample);
 assert(overflow.pending());h.id=20;(void)overflow.next(10,h,true,t+100ms,sample);assert(!overflow.pending());
 std::cout<<"Story queue rapid active/inactive/active, lost ACK retry, pending and authority change PASS\n";
 if(argc==1)return 0;if(argc!=2)return 2;const auto port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));assert(port&&port!=27890&&port!=27891);Client host,guest;Pose p{10,20,3,0};
 auto tick=[&](bool active,auto now){host.tick(p,now,"127.0.0.1",port);guest.tick(p,now,"127.0.0.1",port);host.send_story_sample(active,now);guest.send_story_sample(false,now);host.send_mission_candidate(active?1:0,now);guest.send_mission_candidate(0,now);};
 auto until=[&](bool active,auto check){auto deadline=Clock::now()+6s;while(Clock::now()<deadline){auto now=Clock::now();tick(active,now);if(check(now))return true;std::this_thread::sleep_for(20ms);}return false;};
 assert(until(true,[&](auto now){return guest.story(now).active&&host.route_candidate_revision(1,now)&&guest.observed_host_mission(now)==1;}));
 const auto first=host.story(Clock::now()).epoch;
 // A one-frame native inactive observation followed immediately by Retry.
 tick(false,Clock::now());assert(host.story_transition_pending()&&!host.route_candidate_revision(1,Clock::now()));
 std::this_thread::sleep_for(2ms);tick(true,Clock::now());assert(!host.route_candidate_revision(1,Clock::now()));
 assert(until(true,[&](auto now){const auto s=guest.story(now);return s.active&&s.epoch==first+2&&host.story(now).epoch==s.epoch&&host.route_candidate_revision(1,now)&&guest.observed_host_mission(now)==1;}));
 assert(!host.story_transition_pending());std::cout<<"Actual relay rapid story retry advances exactly two epochs and restores scoped candidate PASS\n";
}
