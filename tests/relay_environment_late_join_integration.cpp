#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){assert(argc==2||argc==3);const bool old_relay=argc==3&&!std::strcmp(argv[2],"legacy-relay");assert(argc==2||old_relay);auto port=unsigned(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port!=27890&&port!=27891);Client host,guest;Pose hp{100,100,5,0},gp{104,100,5,0};
 auto loop=[&](auto frame,auto pred,unsigned ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end){auto now=Clock::now();frame(now);if(pred(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(15));}return false;};
 auto ht=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);};assert(loop(ht,[&](auto now){return host.connected(now)&&host.story(now).id==host.identity();},5000));
 auto published=Clock::now();host.send_environment(true,22,17,4,published);assert(loop(ht,[&](auto now){return host.environment(now).present;},700));
 auto gt=[&](auto now){ht(now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.request_environment(now);};
 while(Clock::now()-published<std::chrono::milliseconds(1900)){ht(Clock::now());std::this_thread::sleep_for(std::chrono::milliseconds(15));}
 assert(loop(gt,[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity();},700));
 unsigned writes=0;EnvironmentFollower follower;auto try_apply=[&](auto now){auto sample=guest.environment(now);follower.tick(true,sample,10,0,1,now,true,[&](unsigned,unsigned){++writes;},[&](unsigned){++writes;},[]{});return writes>0;};
 assert(!loop(gt,try_apply,700));assert(!writes);assert(!guest.environment(Clock::now()).present);std::puts("FIX: late guest cannot apply expired host clock/weather");
 // A later actual fresh sample, same authority, must still arrive and apply.
 published=Clock::now();host.send_environment(true,21,30,3,published);if(old_relay){assert(!loop(gt,[&](auto now){return guest.environment(now).present;},1000));std::puts("new guest / old relay: verified source unavailable, no legacy mutation");return 0;}assert(loop(gt,[&](auto now){const auto e=guest.environment(now);return e.present&&e.hour==21&&e.minute==30&&e.weather==3;},2000));EnvironmentFollower fresh;fresh.tick(true,guest.environment(Clock::now()),10,0,1,Clock::now(),true,[&](unsigned h,unsigned m){assert(h==21&&m==30);++writes;},[&](unsigned w){assert(w==3);++writes;},[]{});assert(writes==2);std::puts("fresh host sample still applies");
 // A new guest identity reading the same still-fresh host sample must not
 // restart its source clock. Reconnect under the same active host epoch.
 guest.disconnect();while(Clock::now()-published<std::chrono::milliseconds(650)){ht(Clock::now());std::this_thread::sleep_for(std::chrono::milliseconds(15));}
 assert(loop(gt,[&](auto now){const auto e=guest.environment(now);return e.present&&e.hour==21&&now-e.seen>=std::chrono::milliseconds(600);},600));
 const auto current=guest.environment(Clock::now());assert(current.present);EnvironmentFollower late;assert(!late.sample_due(true,current,current.seen+std::chrono::milliseconds(1500)));
 std::puts("actual reconnect preserves relay source age, not receipt time");
}
