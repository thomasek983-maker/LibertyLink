#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// One-shot local actions and temporary peer-visible cosmetic selection need host permission.
// Unknown actions are denied.
#include <cstdint>
namespace llmp_native {
enum class TrainerPermissionKind : uint16_t {OfflineOnly=0, Heal=1, Vehicle=2, Unarmed=4, Avatar=8, Cosmetic=0x8000};
constexpr bool trainer_permission_allowed(bool lan,uint16_t mask,TrainerPermissionKind kind,bool local_free_roam,bool vehicle_proven) {
 if(!lan||kind==TrainerPermissionKind::Cosmetic)return true;
 if(!local_free_roam)return false;
 switch(kind){
 case TrainerPermissionKind::Heal:return (mask&1u)!=0;
 case TrainerPermissionKind::Vehicle:return (mask&2u)!=0&&vehicle_proven;
 case TrainerPermissionKind::Unarmed:return (mask&4u)!=0;
 case TrainerPermissionKind::Avatar:return (mask&8u)!=0;
 default:return false;
 }
}
constexpr bool trainer_vehicle_matches(uint32_t proof,uint32_t current,uint32_t local_ped,uint32_t driver,bool exists) {
 return proof&&proof==current&&local_ped&&local_ped==driver&&exists;
}
}
