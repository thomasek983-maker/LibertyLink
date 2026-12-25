#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 AvatarPreference pref;const uint32_t actual=avatar_hash("PLAYER");const auto alt=avatar_hash("IG_ROMAN");auto valid_model=[&](uint32_t h){return h==alt;};
 pref.observe(42,true);assert(!pref.choose_session(2,valid_model));assert(pref.choose_session(1,valid_model));assert(pref.advertised_session(actual,42,true,valid_model)==alt);
 assert(pref.advertised_session(actual,42,false,valid_model)==actual&&pref.session_selected==0);pref.observe(42,true);assert(pref.advertised_session(actual,42,true,valid_model)==actual);
 assert(pref.choose_session(1,valid_model));assert(pref.advertised_session(actual,99,true,valid_model)==actual&&pref.session_selected==0);
 if(argc!=2)return 0;unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));Client host,guest;Pose h{},g{};g.x=2;bool local_safe=true,mission=false;
 auto frame=[&]{auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);
  const bool allow=local_safe&&(guest.trainer_rights(now)&aclAvatar);pref.observe(guest.identity(),allow);
  if(guest.identity()){WorldEntity self{};self.id=self.owner=guest.identity();self.kind=WorldPlayer;self.op=WorldSpawn;self.model=pref.advertised_session(actual,guest.identity(),allow,valid_model);self.health=100;self.x=g.x;guest.send_world({self},now);}
  std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){frame();if(condition())return;}assert(false&&"timed out");};
 auto model=[&](){auto* e=host.world_entity(guest.identity());return e?e->model:0;};
 until([&]{return guest.host_permissions(Clock::now()).supported==aclAll&&model()==actual;});assert(!pref.choose_session(1,valid_model));
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclAvatar,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())&aclAvatar;});
 assert(pref.choose_session(1,valid_model));until([&]{return model()==alt;});
 local_safe=false;until([&]{return model()==actual&&pref.session_selected==0;});local_safe=true;frame();assert(pref.session_selected==0);assert(pref.choose_session(1,valid_model));until([&]{return model()==alt;});
 mission=true;until([&]{return model()==actual&&pref.session_selected==0&&!(guest.trainer_rights(Clock::now())&aclAvatar);});mission=false;until([&]{return guest.trainer_rights(Clock::now())&aclAvatar;});assert(pref.session_selected==0);assert(pref.choose_session(1,valid_model));until([&]{return model()==alt;});
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),0,guest.identity());});until([&]{return model()==actual&&pref.session_selected==0&&!(guest.trainer_rights(Clock::now())&aclAvatar);});
 auto old=guest.identity();guest.disconnect();until([&]{return guest.connected(Clock::now())&&guest.identity()!=old&&model()==actual;});assert(pref.session_selected==0);
 std::puts("LLA1 v2 actual peer avatar: grant, selection, model relay, local/mission suspend, revoke, fresh identity passed");
}
