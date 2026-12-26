#include "../game-adapters/liberty-pro-max/llmp_trainer_policy.h"
#include <cassert>
#include <limits>
using namespace llmp_native;
int main(){
 for(bool offline:{false,true})for(bool free:{false,true})for(bool mini:{false,true})for(bool native:{false,true})
  assert(trainer_dirt_gate(offline,free,mini,native)==(offline&&free&&mini&&native));
 TrainerDirtTarget t{1,2,3,1};float value=7.f;int reads=0,writes=0,ids=0;bool stick=true,change_after=false;
 auto identify=[&]{++ids;return t;};
 auto read=[&](uint32_t c){assert(c==2);++reads;return value;};
 auto write=[&](uint32_t c,float v){assert(c==2);++writes;if(stick)value=v;if(change_after)t.model=4;};
 auto act=[&](TrainerDirt d){return trainer_dirt_action(d,identify,read,write);};
 assert(act(TrainerDirt::Wash)==TrainerDirtResult::Applied&&value==0&&writes==1);
 assert(act(TrainerDirt::Wash)==TrainerDirtResult::Already&&writes==1);
 assert(act(TrainerDirt::Weathered)==TrainerDirtResult::Applied&&value==15&&writes==2);
 assert(act(TrainerDirt(9))==TrainerDirtResult::Unavailable&&writes==2);
 t.driver=9;int previous_reads=reads;assert(act(TrainerDirt::Wash)==TrainerDirtResult::Unavailable&&reads==previous_reads&&writes==2);t.driver=1;
 value=std::numeric_limits<float>::quiet_NaN();assert(act(TrainerDirt::Wash)==TrainerDirtResult::Unavailable&&writes==2);
 value=20.f;assert(act(TrainerDirt::Wash)==TrainerDirtResult::Unavailable&&writes==2);
 value=7.f;stick=false;assert(act(TrainerDirt::Wash)==TrainerDirtResult::Unconfirmed&&writes==3);
 change_after=true;stick=true;previous_reads=reads;assert(act(TrainerDirt::Wash)==TrainerDirtResult::Unconfirmed&&reads==previous_reads+1&&writes==4);
 t={1,2,3,1};value=7.f;ids=0;previous_reads=reads;auto changed=[&]{if(++ids==2)t.model=4;return t;};
 assert(trainer_dirt_action(TrainerDirt::Wash,changed,read,write)==TrainerDirtResult::Unavailable&&reads==previous_reads+1&&writes==4);
}
