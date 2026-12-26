#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// One-shot local actions and temporary peer-visible cosmetic selection need host permission.
// Unknown actions are denied.
#include <cstdint>
#include <array>
#include <cmath>
#include <limits>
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
// Local-only one-shot visual utility, using verified native dirt range 0..15.
enum class TrainerDirt : unsigned {Wash=0, Weathered=15};
enum class TrainerDirtResult {Unavailable,Already,Applied,Unconfirmed};
struct TrainerDirtTarget {
 uint32_t ped=0,car=0,model=0,driver=0;
 constexpr bool valid()const{return ped&&car&&model&&ped==driver;}
 friend constexpr bool operator==(const TrainerDirtTarget&,const TrainerDirtTarget&)=default;
};
constexpr bool trainer_dirt_gate(bool offline,bool free_roam,bool minigame_clear,bool natives_ready){
 return offline&&free_roam&&minigame_clear&&natives_ready;
}
template<class Identify,class Read,class Write> TrainerDirtResult trainer_dirt_action(TrainerDirt action,Identify identify,Read read,Write write){
 const float target=float(unsigned(action));
 if(target!=0.f&&target!=15.f)return TrainerDirtResult::Unavailable;
 const auto before=identify();
 if(!before.valid())return TrainerDirtResult::Unavailable;
 const auto observed=read(before.car);
 const auto valid=[](float v){return std::isfinite(v)&&v>=0.f&&v<=15.f;};
 if(!valid(observed)||identify()!=before)return TrainerDirtResult::Unavailable;
 if(std::abs(observed-target)<=.1f)return TrainerDirtResult::Already;
 write(before.car,target);
 if(identify()!=before)return TrainerDirtResult::Unconfirmed;
 const auto after=read(before.car);
 return valid(after)&&std::abs(after-target)<=.1f?TrainerDirtResult::Applied:TrainerDirtResult::Unconfirmed;
}
inline const char* trainer_dirt_notice(TrainerDirtResult status,bool cz){
 switch(status){
 case TrainerDirtResult::Already:return cz?"Vozidlo uz ma zvoleny vzhled":"Vehicle already has selected appearance";
 case TrainerDirtResult::Applied:return cz?"Vzhled vozidla potvrzen":"Vehicle appearance confirmed";
 case TrainerDirtResult::Unconfirmed:return cz?"Zmena vyzadana, vysledek nepotvrzen":"Appearance requested, result unconfirmed";
 default:return cz?"Pouze vlastni vozidlo offline mimo mise; native musi byt dostupne":"Own vehicle offline free roam only; natives must be available";
 }
}
// One-shot paint palette adjustment. Known ordinary road-car models only;
// caller proves local player/driver and native availability at every identify.
enum class TrainerPaint : unsigned {PrimaryNext,PrimaryPrevious,SecondaryNext,SecondaryPrevious};
enum class TrainerPaintResult {Unavailable,Applied,Unconfirmed};
struct TrainerPaintColours {
 int32_t primary=-1,secondary=-1;
 constexpr bool valid()const{return primary>=0&&primary<134&&secondary>=0&&secondary<134;}
 friend constexpr bool operator==(const TrainerPaintColours&,const TrainerPaintColours&)=default;
};
template<class Identify,class Read,class Write> TrainerPaintResult trainer_paint_action(TrainerPaint action,Identify identify,Read read,Write write){
 const bool primary=action==TrainerPaint::PrimaryNext||action==TrainerPaint::PrimaryPrevious;
 const bool secondary=action==TrainerPaint::SecondaryNext||action==TrainerPaint::SecondaryPrevious;
 if(!primary&&!secondary)return TrainerPaintResult::Unavailable;
 const int step=action==TrainerPaint::PrimaryPrevious||action==TrainerPaint::SecondaryPrevious?-1:1;
 const auto before=identify();
 if(!before.valid())return TrainerPaintResult::Unavailable;
 const auto observed=read(before.car);
 if(!observed.valid()||identify()!=before)return TrainerPaintResult::Unavailable;
 auto desired=observed;
 auto& slot=primary?desired.primary:desired.secondary;slot=(slot+step+134)%134;
 write(before.car,desired);
 if(identify()!=before)return TrainerPaintResult::Unconfirmed;
 const auto after=read(before.car);
 return after.valid()&&after==desired?TrainerPaintResult::Applied:TrainerPaintResult::Unconfirmed;
}
inline const char* trainer_paint_notice(TrainerPaintResult status,bool cz){
 switch(status){
 case TrainerPaintResult::Applied:return cz?"Zmena barvy potvrzena":"Paint colour confirmed";
 case TrainerPaintResult::Unconfirmed:return cz?"Zmena barvy vyzadana, vysledek nepotvrzen":"Paint requested, result unconfirmed";
 default:return cz?"Pouze podporovane vlastni rizene auto offline mimo mise":"Supported own driven car offline free roam only";
 }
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
