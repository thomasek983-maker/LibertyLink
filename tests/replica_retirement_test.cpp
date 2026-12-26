// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
using namespace llmp_native;
int main(){
 ReplicaRetireOnce r;ReplicaIdentity identity=ReplicaIdentity::Owned;ReplicaRetireAction decision=ReplicaRetireAction::Delete;
 unsigned reads=0,plans=0,deletes=0,restores=0;
 auto read=[&]{++reads;return identity;};auto plan=[&]{++plans;return decision;};auto erase=[&]{++deletes;};auto restore=[&]{++restores;};
 auto tick=[&]{return r.tick(true,read,plan,erase,restore);};
 assert(!tick()&&r.active&&r.issued&&deletes==1&&plans==2);
 decision=ReplicaRetireAction::Relinquish;assert(!tick()&&deletes==1&&plans==2&&!restores);
 identity=ReplicaIdentity::Unknown;assert(!tick()&&deletes==1&&!restores);
 identity=ReplicaIdentity::Gone;assert(tick()&&deletes==1&&!restores);r.reset();
 identity=ReplicaIdentity::Owned;decision=ReplicaRetireAction::Wait;assert(!tick()&&r.active&&!r.issued&&deletes==1);
 decision=ReplicaRetireAction::Relinquish;assert(tick()&&restores==1&&deletes==1);r.reset();
 // Model/identity changed between planning and actual destructive call.
 identity=ReplicaIdentity::Owned;assert(r.tick(true,read,[&]{identity=ReplicaIdentity::Gone;return ReplicaRetireAction::Delete;},erase,restore));assert(deletes==1);r.reset();
 identity=ReplicaIdentity::Owned;assert(!r.tick(true,read,[&]{identity=ReplicaIdentity::Unknown;return ReplicaRetireAction::Delete;},erase,restore));assert(deletes==1&&!r.issued&&r.query_only);
 identity=ReplicaIdentity::Owned;decision=ReplicaRetireAction::Delete;assert(!tick()&&deletes==1&&restores==1);
 decision=ReplicaRetireAction::Relinquish;assert(!tick()&&deletes==1&&restores==1);
 identity=ReplicaIdentity::Gone;assert(tick()&&deletes==1&&restores==1);r.reset();
 identity=ReplicaIdentity::Unknown;assert(!tick()&&r.query_only&&!r.issued);identity=ReplicaIdentity::Owned;assert(!tick()&&deletes==1&&restores==1);identity=ReplicaIdentity::Gone;assert(tick());
 identity=ReplicaIdentity::Owned;r.reset();unsigned checks=0;
 assert(!r.tick(true,read,[&]{return ++checks==1?ReplicaRetireAction::Delete:ReplicaRetireAction::Wait;},erase,restore));assert(deletes==1&&!r.issued&&checks==2);
 // No real native allocation identity when the clock or pending seat lookup is uncertain.
 ReplicaSeatIntents intents;const auto t=Clock::time_point{}+std::chrono::seconds(1);
 intents.mark(10,20,t);assert(intents.car_pending(10,t)&&intents.ped_pending(20,t)&&!intents.car_pending(11,t));
 assert(intents.car_pending(10,t-std::chrono::milliseconds(1)));assert(!intents.car_pending(10,t+std::chrono::milliseconds(500)));
 for(unsigned i=0;i<13;++i)intents.mark(100+i,200+i,t+std::chrono::seconds(1));assert(intents.car_pending(900,t+std::chrono::seconds(1))&&intents.ped_pending(900,t+std::chrono::seconds(1)));
 assert(!intents.car_pending(900,t+std::chrono::milliseconds(1500)));
}
