// SPDX-License-Identifier: GPL-3.0-only
// Private QA launch configuration only; never proof of OS/account isolation.
#pragma once
#include <cstdlib>
#include <cstring>
#include <initializer_list>
namespace llmp_mac_birth_readiness {
inline bool requested(){
#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1
 const char* flag=std::getenv("LLMP_TEST_MAC_BIRTH_READINESS");return flag&&std::strcmp(flag,"1")==0;
#else
 return false;
#endif
}
inline bool valid_process_flags(){
 if(!requested())return false;
 for(const char* key:{"GTAIV_SAVE_SYNC","GTAIV_ACHIEVEMENTS","GTAIV_STEAM_ACHIEVEMENTS"}){const char* value=std::getenv(key);if(!value||std::strcmp(value,"0")!=0)return false;}
 const char* private_data=std::getenv("XDG_DATA_HOME");if(!private_data||private_data[0]!='/')return false;
 // Reject presence, including empty values: Community requested() treats
 // empty values as a request. No normal trainer or additional pilot in QA.
 for(const char* key:{"LLMP_NATIVE_HOST","LLMP_AUTO_JOIN","LLMP_NATIVE_PORT","LLMP_LOCAL_BIND","LLMP_MENU_REQUEST","LLMP_MENU_TOKEN","LLMP_COMMUNITY_ISOLATED_ROOT","LLMP_COMMUNITY_PROFILE_PROBE","LLMP_NATIVE_VEHICLES","LLMP_TEST_ATTACHED_RADAR","LLMP_TEST_RADAR_OBSERVER","LLMP_TEST_NATIVE_IDENTITY_AUDIT","LLMP_TEST_UPSTREAM_WORLD_MIRROR","LLMP_SYNC_THIN_GUEST_POPULATION","LLMP_SYNC_AMBIENT_PEDS","LLMP_SYNC_AMBIENT_VEHICLES","LLMP_SYNC_ENVIRONMENT","LLMP_SYNC_HOST_WORLD","LLMP_SYNC_LAW","LLMP_SYNC_MISSION_ACTORS","LLMP_SYNC_MISSION_CHECKPOINTS","LLMP_SYNC_MISSION_COMBAT","LLMP_SYNC_MISSION_ROUTE","LLMP_SYNC_MOVING_TRAFFIC","LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST","LLMP_SYNC_PED_VITALITY","LLMP_SYNC_SCENE_CAMERA","LLMP_SYNC_TAKE_HOST_CARS","LLMP_SYNC_WANTED_HUD","LLMP_SYNC_WEATHER_TEST","LLMP_SYNC_WORLD_DAMAGE","LLMP_SAVE_AUDIT","LLMP_MISSION_DIAGNOSTICS","LLCT1_MODE"})if(std::getenv(key))return false;
 const char* trainer=std::getenv("GTAIV_TRAINER");if(trainer&&std::strcmp(trainer,"0")!=0)return false;
 return true;
}
}
