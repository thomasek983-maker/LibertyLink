#include "../game-adapters/liberty-pro-max/llmp_trainer_policy.h"
#include <cassert>
#include <initializer_list>
using namespace llmp_native;
int main(){
 using K=TrainerPermissionKind;
 for(unsigned mask=0;mask<=15;++mask){
  for(bool free:{false,true})for(bool vehicle:{false,true}){
   assert(trainer_permission_allowed(true,mask,K::Heal,free,vehicle)==(free&&(mask&1)));
   assert(trainer_permission_allowed(true,mask,K::Vehicle,free,vehicle)==(free&&vehicle&&(mask&2)));
   assert(trainer_permission_allowed(true,mask,K::Unarmed,free,vehicle)==(free&&(mask&4)));
   assert(trainer_permission_allowed(true,mask,K::Avatar,free,vehicle)==(free&&(mask&8)));
   assert(!trainer_permission_allowed(true,mask,K::OfflineOnly,free,vehicle));
   assert(!trainer_permission_allowed(true,mask,K(16),free,vehicle));
   assert(trainer_permission_allowed(true,mask,K::Cosmetic,free,vehicle));
   assert(trainer_permission_allowed(false,mask,K::OfflineOnly,free,vehicle));
  }
 }
 assert(trainer_vehicle_matches(4,4,8,8,true));
 assert(!trainer_vehicle_matches(0,0,8,8,true));
 assert(!trainer_vehicle_matches(4,5,8,8,true));
 assert(!trainer_vehicle_matches(4,4,8,7,true));
 assert(!trainer_vehicle_matches(4,4,8,8,false));
}
