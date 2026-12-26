#!/usr/bin/env python3
"""Narrow Mac trainer dispatch and local-only effect cleanup after F3 transform."""
def once(s,a,b):
    if s.count(a)!=1: raise ValueError(f'Unsupported trainer permission anchor: {a!r}')
    return s.replace(a,b,1)

def transform(s):
    s=once(s,'#include "llmp_menu.h"','#include "llmp_menu.h"\n#include "llmp_trainer_policy.h"')
    s=once(s,'  uint32_t player = 0, ped = 0;','  uint32_t player = 0, ped = 0;\n  uint32_t protected_car = 0, protected_car_model = 0, protected_ped = 0, windscreen_ped = 0;')
    s=once(s,'// --- Actions.','''// Only a frame-local crossplay proof and matching current native driver may
// authorize a LAN vehicle mutation. Offline uses its original CurrentCar path.
uint32_t TrainerOwnVehicle() {
  using namespace llmp_native;
  if (!trainer_network_active) return CurrentCar();
  if (!trainer_local_vehicle || !g.ped) return 0;
  for (auto h : {uint32_t(IS_CHAR_IN_ANY_CAR),uint32_t(GET_CAR_CHAR_IS_USING),0x67A42263u,0x22457083u})
    if (!natives::Find(*g_c,h)) return 0;
  const uint32_t car=CurrentCar();
  if (!car || car!=trainer_local_vehicle || !B(0x67A42263u,{car})) return 0;
  Wr32(Out(5),0);N(0x22457083u,{car,Out(5)});
  return trainer_vehicle_matches(trainer_local_vehicle,car,g.ped,OutVal(5),true)?car:0;
}
bool TrainerLocalFreeRoam() {
  for (uint32_t h:{0x2BC64736u,0x46531797u,0x6A6B4F18u,0x59EE3A11u,0x028227F7u,0x5DE43980u,0x4ECE1AD2u})
    if (!natives::Find(*g_c,h)) return false;
  if(!g.ped||!g.loading.empty()||!B(0x46531797u,{g.ped})||B(0x6A6B4F18u,{g.ped})||B(0x59EE3A11u,{})||B(0x2BC64736u,{})||(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{})))return false;
  Wr32(Out(6),0xffffffffu);N(0x028227F7u,{g.ped,Out(6)});return OutVal(6)==0;
}
bool TrainerAvatarFreeRoam() {
  for(uint32_t h:{0x71184DA3u,0x3E251ADEu})if(!natives::Find(*g_c,h))return false;
  return TrainerLocalFreeRoam()&&!B(0x71184DA3u,{g.ped})&&!B(0x3E251ADEu,{g.ped});
}
bool TrainerMayAct(llmp_native::TrainerPermissionKind kind) {
  using namespace llmp_native;
  if (!trainer_network_active || kind==TrainerPermissionKind::Cosmetic) return true;
  if(kind==TrainerPermissionKind::OfflineOnly)return false;
  return trainer_permission_allowed(true,trainer_session_rights,kind,kind==TrainerPermissionKind::Avatar?TrainerAvatarFreeRoam():TrainerLocalFreeRoam(),
      kind!=TrainerPermissionKind::Vehicle || TrainerOwnVehicle()!=0);
}
bool TrainerActionNatives(std::initializer_list<uint32_t> hashes) {
  if (!llmp_native::trainer_network_active) return true;
  for (uint32_t h:hashes) if(!natives::Find(*g_c,h)) return false;
  return true;
}

llmp_native::LocalAvatarAudit TrainerLocalAvatarAudit() {
  using namespace llmp_native;
  return audit_local_avatar([&](uint32_t h){return natives::Find(*g_c,h)!=0;},[&]{
   LocalAvatarSample result{};
   if(!g.ped)return result;
   Wr32(Out(6),0);N(GET_PLAYER_CHAR,{g.player,Out(6)});
   if(OutVal(6)!=g.ped||!B(0x46531797u,{g.ped}))return result;
   Wr32(Out(7),0);N(0x0A3D60CEu,{g.ped,Out(7)});result.owned=OutVal(7)!=0;
   result.free_roam=result.owned&&TrainerAvatarFreeRoam();
   const uint32_t candidate=avatar_hash(avatar_choices[1].model); // fixed Roman allowlist entry
   result.model_valid=candidate&&B(IS_MODEL_IN_CDIMAGE,{candidate})&&B(0x0E2438E5u,{candidate});
   result.model_loaded=result.model_valid&&B(HAS_MODEL_LOADED,{candidate});
   return result;
  });
}

// --- Actions.''')
    s=once(s,'void SpawnTick() {','void CarGod(uint32_t car, bool on);\nvoid SpawnTick() {')
    s=once(s,'''    if (g.car_god) {
      N(SET_CAR_PROOFS, {car, 1, 1, 1, 1, 1});
      N(SET_CAR_CAN_BE_DAMAGED, {car, 0});
      N(SET_CAR_CAN_BE_VISIBLY_DAMAGED, {car, 0});
    }''','''    if (g.car_god) CarGod(car,true);''')
    s=once(s,'''void SetGod(bool on) {
  g.god = on;
  N(SET_CHAR_INVINCIBLE, {g.ped, on});
  N(SET_CHAR_PROOFS, {g.ped, on, on, on, on, on});
}''','''void ClearTrainerGod() {
  if (g.protected_ped && natives::Find(*g_c,0x46531797u) && B(0x46531797u,{g.protected_ped})) {
    N(SET_CHAR_INVINCIBLE,{g.protected_ped,0});
    N(SET_CHAR_PROOFS,{g.protected_ped,0,0,0,0,0});
  }
  g.protected_ped=0;
}
void SetGod(bool on) {
  g.god=on;
  if (!on || g.protected_ped!=g.ped) ClearTrainerGod();
  if (!on || !g.ped) return;
  g.protected_ped=g.ped;
  N(SET_CHAR_INVINCIBLE,{g.ped,1});
  N(SET_CHAR_PROOFS,{g.ped,1,1,1,1,1});
}''')
    s=once(s,'''void Heal() {
  N(SET_CHAR_HEALTH, {g.ped, 200});
  N(ADD_ARMOUR_TO_CHAR, {g.ped, 100});
}''','''void Heal() {
  if(!TrainerActionNatives({SET_CHAR_HEALTH,ADD_ARMOUR_TO_CHAR})){Say("Native unavailable");return;}
  N(SET_CHAR_HEALTH, {g.ped, 200});
  N(ADD_ARMOUR_TO_CHAR, {g.ped, 100});
}''')
    s=once(s,'''void FixCar() {
  if (const uint32_t car = CurrentCar()) {
    N(FIX_CAR, {car});''','''void FixCar() {
  if (!TrainerActionNatives({FIX_CAR,SET_VEHICLE_DIRT_LEVEL})) return;
  if (const uint32_t car = TrainerOwnVehicle()) {
    N(FIX_CAR, {car});''')
    s=once(s,'''void CarGod(uint32_t car, bool on) {
  N(SET_CAR_PROOFS, {car, on, on, on, on, on});
  N(SET_CAR_CAN_BE_DAMAGED, {car, !on});
  N(SET_CAR_CAN_BE_VISIBLY_DAMAGED, {car, !on});
}''','''uint32_t TrainerVehicleModel(uint32_t car) {
  if(!car || !natives::Find(*g_c,0x67A42263u) || !natives::Find(*g_c,0x5FF84497u) || !B(0x67A42263u,{car}))return 0;
  Wr32(Out(5),0);N(0x5FF84497u,{car,Out(5)});return OutVal(5);
}
void ClearTrainerCarProtection() {
  const uint32_t car=g.protected_car;
  if(car && g.protected_car_model && TrainerVehicleModel(car)==g.protected_car_model) {
    N(SET_CAR_PROOFS,{car,0,0,0,0,0});
    N(SET_CAR_CAN_BE_DAMAGED,{car,1});
    N(SET_CAR_CAN_BE_VISIBLY_DAMAGED,{car,1});
  }
  g.protected_car=g.protected_car_model=0;
}
void CarGod(uint32_t car, bool on) {
  if (!on || g.protected_car!=car) ClearTrainerCarProtection();
  if (!on) return;
  const auto model=TrainerVehicleModel(car);
  if (!model) return;
  g.protected_car=car;g.protected_car_model=model;
  N(SET_CAR_PROOFS,{car,1,1,1,1,1});
  N(SET_CAR_CAN_BE_DAMAGED,{car,0});
  N(SET_CAR_CAN_BE_VISIBLY_DAMAGED,{car,0});
}
void ClearTrainerWindscreen() {
  if(g.windscreen_ped && natives::Find(*g_c,0x46531797u) && B(0x46531797u,{g.windscreen_ped}))
    N(SET_CHAR_WILL_FLY_THROUGH_WINDSCREEN,{g.windscreen_ped,0});
  g.windscreen_ped=0;
}
void ResetTrainerForLAN() {
  if(g.god || g.protected_ped) SetGod(false);
  if(g.never_wanted) SetNeverWanted(false);
  if(g.never_tired) N(SET_PLAYER_NEVER_GETS_TIRED,{g.player,0});
  ClearTrainerCarProtection();
  if(g.slow_mo) N(SET_TIME_SCALE,{Bits(1.f)});
  if(g.no_traffic){N(SET_CAR_DENSITY_MULTIPLIER,{Bits(1.f)});N(SET_PED_DENSITY_MULTIPLIER,{Bits(1.f)});}
  if(g.peds_flee) N(SET_ALL_RANDOM_PEDS_FLEE,{g.player,0});
  if(g.low_gravity) N(SET_GRAVITY_OFF,{0});
  ClearTrainerWindscreen();
  if(g.weather>=0) N(RELEASE_WEATHER,{});
  if(!g.loading.empty() && g.loading_model) N(MARK_MODEL_AS_NO_LONGER_NEEDED,{g.loading_model});
  g.god=g.never_wanted=g.never_tired=g.car_god=g.slow_mo=g.no_traffic=g.peds_flee=g.low_gravity=g.windscreen=false;
  g.weather=-1;g.loading.clear();g.loading_model=g.loading_frames=0;
}''')
    s=once(s,'  int page = -1;                 // a sub page opened when chosen','  int page = -1;                 // a sub page opened when chosen\n  llmp_native::TrainerPermissionKind permission=llmp_native::TrainerPermissionKind::OfflineOnly;')
    s=once(s,'''Item Action(const char* label, std::function<void()> f) {
  return {label, "", [f](int dir) { if (dir == 0) f(); }};
}''','''Item Action(const char* label, std::function<void()> f, llmp_native::TrainerPermissionKind permission=llmp_native::TrainerPermissionKind::OfflineOnly) {
  return {label, "", [f](int dir) { if (dir == 0) f(); }, -1,permission};
}''')
    s=once(s,'[i](int dir){if(!dir&&llmp_native::avatar_preference.choose(i))Say("Avatar selected for peers");}});','[i](int dir){if(dir)return;using namespace llmp_native;if(!trainer_network_active){if(avatar_preference.choose(i))Say("Avatar preference set (peers only)");return;}if(!TrainerAvatarFreeRoam()||!TrainerActionNatives({IS_MODEL_IN_CDIMAGE,0x0E2438E5u})||!avatar_preference.choose_session(i,[&](uint32_t h){return B(IS_MODEL_IN_CDIMAGE,{h})&&B(0x0E2438E5u,{h});})){Say("Host permission or model unavailable");return;}Say("Peer-visible avatar selected");},-1,llmp_native::TrainerPermissionKind::Avatar});')
    s=once(s,'llmp_native::avatar_preference.selected==i','llmp_native::avatar_preference.visible_selected(llmp_native::trainer_network_active)==i')
    s=once(s,'      }\n      break;\n    case kPlayer:', '      }\n      v.push_back(Action("Local swap readiness (read only)", []{Say(TrainerLocalAvatarAudit().message(llmp_native::czech_ui()));},llmp_native::TrainerPermissionKind::Cosmetic));\n      break;\n    case kPlayer:')
    s=once(s,'Action("Heal + full armour", [] { Heal(); Say("Trainer: healed"); })','Action("Heal + full armour", [] { if(TrainerActionNatives({SET_CHAR_HEALTH,ADD_ARMOUR_TO_CHAR})){Heal();Say("Trainer: healed");}else Say("Native unavailable"); },llmp_native::TrainerPermissionKind::Heal)')
    s=once(s,'// --- Actions.','''void TrainerSetDirt(llmp_native::TrainerDirt dirt) {
  using namespace llmp_native;
  auto identify=[]()->TrainerDirtTarget{
    const bool offline=!trainer_network_active&&!llmp_community::requested();
    if(!offline||minigame_active()||!TrainerLocalFreeRoam())return {};
    for(uint32_t h:{uint32_t(IS_CHAR_IN_ANY_CAR),uint32_t(GET_CAR_CHAR_IS_USING),0x67A42263u,0x22457083u,0x5FF84497u,0x571152F5u,uint32_t(SET_VEHICLE_DIRT_LEVEL)})
      if(!natives::Find(*g_c,h))return {};
    if(!trainer_dirt_gate(offline,true,true,true))return {};
    const uint32_t car=CurrentCar();
    if(!car||!B(0x67A42263u,{car}))return {};
    Wr32(Out(5),0);N(0x22457083u,{car,Out(5)});const uint32_t driver=OutVal(5);
    Wr32(Out(5),0);N(0x5FF84497u,{car,Out(5)});return {g.ped,car,OutVal(5),driver};
  };
  auto read=[](uint32_t car){Wr32(Out(5),Bits(std::numeric_limits<float>::quiet_NaN()));N(0x571152F5u,{car,Out(5)});return Float(OutVal(5));};
  auto write=[](uint32_t car,float value){N(SET_VEHICLE_DIRT_LEVEL,{car,Bits(value)});};
  Say(trainer_dirt_notice(trainer_dirt_action(dirt,identify,read,write),czech_ui()));
}
void TrainerSetPaint(llmp_native::TrainerPaint action) {
  using namespace llmp_native;
  auto identify=[]()->TrainerDirtTarget{
    const bool offline=!trainer_network_active&&!llmp_community::requested();
    if(!offline||minigame_active()||!TrainerLocalFreeRoam())return {};
    for(uint32_t h:{uint32_t(GET_PLAYER_CHAR),uint32_t(IS_CHAR_IN_ANY_CAR),uint32_t(GET_CAR_CHAR_IS_USING),0x67A42263u,0x22457083u,0x5FF84497u,0x6CAC3D62u,uint32_t(CHANGE_CAR_COLOUR)})
      if(!natives::Find(*g_c,h))return {};
    Wr32(Out(6),0);N(GET_PLAYER_CHAR,{g.player,Out(6)});if(OutVal(6)!=g.ped)return {};
    const uint32_t car=CurrentCar();
    if(!car||!B(0x67A42263u,{car}))return {};
    Wr32(Out(5),0);N(0x22457083u,{car,Out(5)});const uint32_t driver=OutVal(5);
    Wr32(Out(5),0);N(0x5FF84497u,{car,Out(5)});const uint32_t model=OutVal(5);
    if(!car_id(model))return {};
    return {g.ped,car,model,driver};
  };
  auto read=[](uint32_t car){Wr32(Out(5),0xffffffffu);Wr32(Out(6),0xffffffffu);N(0x6CAC3D62u,{car,Out(5),Out(6)});return TrainerPaintColours{static_cast<int32_t>(OutVal(5)),static_cast<int32_t>(OutVal(6))};};
  auto write=[](uint32_t car,TrainerPaintColours value){N(CHANGE_CAR_COLOUR,{car,uint32_t(value.primary),uint32_t(value.secondary)});};
  Say(trainer_paint_notice(trainer_paint_action(action,identify,read,write),czech_ui()));
}
// --- Actions.''')
    s=once(s,'Action("Fix + clean", [] { FixCar(); })','Action("Fix + clean", [] { FixCar(); },llmp_native::TrainerPermissionKind::Vehicle)')
    s=once(s,'      v.push_back(Action("Fix + clean", [] { FixCar(); },llmp_native::TrainerPermissionKind::Vehicle));','''      v.push_back(Action("Fix + clean", [] { FixCar(); },llmp_native::TrainerPermissionKind::Vehicle));
      v.push_back(Action("Wash vehicle (offline)", []{TrainerSetDirt(llmp_native::TrainerDirt::Wash);}));
      v.push_back(Action("Dirty vehicle (offline)", []{TrainerSetDirt(llmp_native::TrainerDirt::Weathered);}));
      v.push_back(Action("Primary paint + (offline)", []{TrainerSetPaint(llmp_native::TrainerPaint::PrimaryNext);}));
      v.push_back(Action("Primary paint - (offline)", []{TrainerSetPaint(llmp_native::TrainerPaint::PrimaryPrevious);}));
      v.push_back(Action("Secondary paint + (offline)", []{TrainerSetPaint(llmp_native::TrainerPaint::SecondaryNext);}));
      v.push_back(Action("Secondary paint - (offline)", []{TrainerSetPaint(llmp_native::TrainerPaint::SecondaryPrevious);}));''')
    s=once(s,'''if(llmp_native::trainer_network_active||!natives::Find(*g_c,0x2BC64736u)||B(0x2BC64736u,{})){Say("Offline free roam only");return;}
        if(const uint32_t car=CurrentCar())N(SET_CAR_FORWARD_SPEED,{car,Bits(0.f)});
      }));''','''if(!llmp_native::trainer_network_active&&(!natives::Find(*g_c,0x2BC64736u)||B(0x2BC64736u,{}))){Say("Offline free roam only");return;}
        if(TrainerActionNatives({SET_CAR_FORWARD_SPEED}))
          if(const uint32_t car=TrainerOwnVehicle())N(SET_CAR_FORWARD_SPEED,{car,Bits(0.f)});
      },llmp_native::TrainerPermissionKind::Vehicle));''')
    s=once(s,'''if(llmp_native::trainer_network_active||!natives::Find(*g_c,0x2BC64736u)||B(0x2BC64736u,{})){Say("Offline free roam only");return;}
        if(natives::Find(*g_c,0x6CF44DD6u))N(0x6CF44DD6u,{g.ped,0,1});
      }));''','''if(!llmp_native::trainer_network_active&&(!natives::Find(*g_c,0x2BC64736u)||B(0x2BC64736u,{}))){Say("Offline free roam only");return;}
        if(natives::Find(*g_c,0x6CF44DD6u))N(0x6CF44DD6u,{g.ped,0,1});
      },llmp_native::TrainerPermissionKind::Unarmed));''')
    s=once(s,'        if (const uint32_t car = CurrentCar()) CarGod(car, b);','        if (!b) ClearTrainerCarProtection();\n        else if (const uint32_t car = CurrentCar()) CarGod(car, true);')
    s=once(s,'''        g.windscreen = b;
        N(SET_CHAR_WILL_FLY_THROUGH_WINDSCREEN, {g.ped, b});''','''        g.windscreen=b;
        ClearTrainerWindscreen();
        if(b){g.windscreen_ped=g.ped;N(SET_CHAR_WILL_FLY_THROUGH_WINDSCREEN,{g.ped,1});}''')
    s=once(s,'llmp_native::trainer_network_active?"Avatar changes are visual for peers":"LOCAL CHEATS / F4"','llmp_native::trainer_network_active?(llmp_native::trainer_session_rights?(llmp_native::czech_ui()?"POVOLENO HOSTITELEM / F4":"HOST PERMITTED / F4"):(llmp_native::czech_ui()?"TRAINER ZAMCEN / F4":"Trainer locked / F4")):"LOCAL CHEATS / F4"')
    s=once(s,'  for(const auto& it:items) {','''  const bool lan=llmp_native::trainer_network_active, free=!lan||TrainerLocalFreeRoam(), own=!lan||TrainerOwnVehicle()!=0;
  for(const auto& it:items) {''')
    s=once(s,'    const bool locked=false;','    const bool locked=it.page<0&&it.act&&!llmp_native::trainer_permission_allowed(lan,llmp_native::trainer_session_rights,it.permission,it.permission==llmp_native::TrainerPermissionKind::Avatar?(!lan||TrainerAvatarFreeRoam()):free,own);')
    s=once(s,'''    else if (it.act) it.act(0);
  } else if (!toggle && (left || right) && it.act) {
    it.act(left ? -1 : 1);''','''    else if (it.act) {
      if(TrainerMayAct(it.permission))it.act(0);
      else Say(llmp_native::czech_ui()?"Nutne povoleni hostitele a volna hra":"Host permission or free roam required");
    }
  } else if (!toggle && (left || right) && it.act) {
    if(TrainerMayAct(it.permission))it.act(left ? -1 : 1);
    else Say(llmp_native::czech_ui()?"Nutne povoleni hostitele a volna hra":"Host permission or free roam required");''')
    s=once(s,'  if (!allow) return;\n  if (f5) {','  if (!allow || llmp_native::trainer_network_active) return;\n  if (f5) {')
    s=once(s,'  if (g.car_god)\n    if (const uint32_t car = CurrentCar()) CarGod(car, true);','  if (g.car_god) {\n    if (const uint32_t car = CurrentCar()) CarGod(car,true);\n    else ClearTrainerCarProtection();\n  }')
    s=once(s,'llmp_native::trainer_network_active=false; LLMPMiniGamesOfflineFrame','llmp_native::trainer_network_active=false; llmp_native::trainer_session_rights=0; llmp_native::trainer_local_vehicle=0; llmp_native::avatar_preference.observe(0,false); LLMPMiniGamesOfflineFrame')
    s=once(s,'  MenuFrame(trainer_toggle,!multiplayer_open);','''  static bool trainer_was_network_active=false;
  const bool lan=llmp_native::trainer_network_active;
  if(lan&&!trainer_was_network_active)ResetTrainerForLAN();
  trainer_was_network_active=lan;
  MenuFrame(trainer_toggle,!multiplayer_open);''')
    s=once(s,'  if (multiplayer_open) return;\n  SpawnTick();\n  KeepOn();','  if (multiplayer_open||lan) return;\n  SpawnTick();\n  KeepOn();')
    return s
