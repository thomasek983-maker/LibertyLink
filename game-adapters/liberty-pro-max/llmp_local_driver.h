#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Read-only driver pose proof. Deliberately independent of remote replica
// creation/seat-warp/animation permissions.
#include "llmp_native_net.h"
namespace llmp_native {
// The host-permission menu header owns this transient proof variable.
extern uint32_t trainer_local_vehicle;
struct LocalDriverCapture {
 uint32_t handle=0,model=0;
 Pose pose{};
 bool reportable=false;
};
template<class Ops>
LocalDriverCapture read_local_driver(bool ready,uint32_t me,Ops& op){
 if(!ready||!me||!op.in_car(me))return {};
 const uint32_t car=op.current_car(me);
 // Never publish a remotely managed visual or a passenger's position as the
 // local car, even when the real player is sitting inside its replica.
 const auto owned=[&]{return car&&op.exists(car)&&!op.replica(car)&&op.driver(car)==me;};
 if(!owned())return {};
 LocalDriverCapture result{};
 const uint32_t model=op.model(car);
 const uint32_t kind=car_id(model);
 if(kind){
  Pose pose=op.position(car);
  pose.car=kind;pose.owner=0;pose.seat=0;
  if(valid(pose)&&driving(pose)){result.pose=pose;result.reportable=true;}
 }
 // Native handles can become invalid; recheck after all pose queries.
 if(!owned()||op.model(car)!=model||!owned())return {};
 result.handle=car;result.model=model;
 return result;
}
// Only read operations are available to the proof; no native create, delete,
// warp, collision, invincibility, vehicle repair or task callbacks can run.
template<class InCar,class Current,class Exists,class Replica,class Driver,class Model,class Position>
struct LocalDriverOps {InCar in_car;Current current_car;Exists exists;Replica replica;Driver driver;Model model;Position position;};
}
