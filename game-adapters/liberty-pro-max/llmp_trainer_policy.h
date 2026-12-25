#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// One-shot local actions and temporary peer-visible cosmetic selection need host permission.
// Unknown actions are denied.
#include <cstdint>
#include <array>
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
// Actual player model replacement is intentionally not an action. This audit
// accepts only registry lookup and a read-only sampling callback. Even every
// positive result cannot prove atomic rollback or save/mission isolation.
struct LocalAvatarSample {bool owned=false,free_roam=false,model_valid=false,model_loaded=false;};
struct LocalAvatarAudit {
 bool swap_registered=false,streaming_registered=false,ownership_registered=false,loadout_registered=false,read_sample=false;
 LocalAvatarSample sample{};
 constexpr bool mutation_allowed()const{return false;}
 const char* message(bool czech)const{
  if(!swap_registered)return czech?"Lokalni zmena neni dostupna: native chybi":"Local swap unavailable: native missing";
  if(!streaming_registered||!ownership_registered||!loadout_registered)return czech?"Lokalni zmena blokovana: neuplne natives":"Local swap blocked: incomplete native registry";
  if(!read_sample||!sample.owned||!sample.free_roam)return czech?"Lokalni zmena blokovana: stav hrace neoveren":"Local swap blocked: player state unverified";
  if(!sample.model_valid)return czech?"Lokalni zmena blokovana: model nedostupny":"Local swap blocked: model unavailable";
  if(!sample.model_loaded)return czech?"Model neni nacten; zmena blokovana kvuli ulozeni":"Model not loaded; local swap blocked by save risk";
  return czech?"Native a model OK; bezpecny navrat neoveren":"Native and model ready; safe restore unproved";
 }
};
inline constexpr uint32_t local_avatar_swap_hash=0x232F1A85u;
template<class Find,class ReadOnly> LocalAvatarAudit audit_local_avatar(Find find,ReadOnly read){
 LocalAvatarAudit out{};
 const auto all=[&](auto list){bool available=true;for(uint32_t h:list)available=bool(find(h))&&available;return available;};
 out.swap_registered=bool(find(local_avatar_swap_hash));
 // Requests/releases and restorative commands appear only in lookup groups.
 out.streaming_registered=all(std::array<uint32_t,5>{0x771C2838u,0x0E2438E5u,0x502B5185u,0x4E61480Au,0x00FA0E33u});
 out.ownership_registered=all(std::array<uint32_t,4>{0x62E319C6u,0x511454A9u,0x46531797u,0x0A3D60CEu});
 out.loadout_registered=all(std::array<uint32_t,10>{0x11F759DEu,0x23E140A9u,0x5AB8289Fu,0x4B6C2256u,0x3C756E54u,0x03E90416u,0x437D247Eu,0x6CF44DD6u,0x575E2880u,0x1C623537u});
 if(out.swap_registered&&out.streaming_registered&&out.ownership_registered&&out.loadout_registered){out.sample=read();out.read_sample=true;}
 return out;
}

}
