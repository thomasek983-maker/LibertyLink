// SPDX-License-Identifier: GPL-3.0-only
// LLMP native-port interoperability mode. Separate from iv-coop's ENet sessions.
struct LLMPNativeConfig {std::string host;unsigned port=0;bool cars=false;bool requested=false;std::string bind,token;std::filesystem::path request;};
const LLMPNativeConfig& llmp_native_config(){
  static const LLMPNativeConfig cfg=[] {
    LLMPNativeConfig c;
    if(const char* env=std::getenv("LLMP_NATIVE_HOST");env){c.requested=true;c.host=env;c.cars=llmp_native::vehicles_enabled();return c;}
    wchar_t exe[MAX_PATH]{};DWORD len=GetModuleFileNameW(nullptr,exe,MAX_PATH);
    if(!len||len>=MAX_PATH)return c;
    const auto path=std::filesystem::path(exe).parent_path()/"plugins"/"llmp-native-host.txt";
    std::error_code ec;
    c.requested=std::filesystem::exists(path,ec)||bool(ec);
    if(!c.requested)return c;
    std::ifstream in(path);
    if(!(in>>c.host>>c.port)||c.host.size()>15||c.port<1024||c.port>65535){c.host.clear();return c;}
    int cars=0;if(in>>cars)c.cars=(cars==1);
    if(in>>c.bind>>c.token){if(c.token.size()==32&&std::all_of(c.token.begin(),c.token.end(),[](char ch){return (ch>='0'&&ch<='9')||(ch>='A'&&ch<='F')||(ch>='a'&&ch<='f');}))c.request=path.parent_path()/("llmp-menu-request-"+c.token+".txt");}
    return c;
  }();return cfg;
}
const std::string& llmp_native_host(){return llmp_native_config().host;}
// Crash isolation for RC.1: staged opt-in for engine-side entity mutations.
// This is an A/B diagnostic, not proof of the engine crash's root cause.
enum class LLMPReplicaMode { Safe, PlayerTasks, Full };
static LLMPReplicaMode llmp_replica_mode(){
  static const auto mode=[] {
    const char* value=std::getenv("LLMP_WINDOWS_REPLICA_MODE");
    const std::string s=value?value:"safe";
    if(s=="full")return LLMPReplicaMode::Full;
    if(s=="player-tasks")return LLMPReplicaMode::PlayerTasks;
    return LLMPReplicaMode::Safe;
  }();return mode;
}
// Set once by the activation worker before any hooks are enabled.
static int llmp_activation=0;
void llmp_native_tick() {
  using namespace llmp_native;
  if(llmp_native_host().empty()){static bool logged=false;if(!logged){logged=true;log::error("LLMP: native mode selected but configuration is invalid");}return;}
  static bool entered=false;if(!entered){entered=true;log::info("LLMP: native crossplay frame active (LLN3), server {}",llmp_native_host());}
  const auto replica_mode=llmp_replica_mode();
  const bool safe_replica=replica_mode==LLMPReplicaMode::Safe;
  const bool full_replica=replica_mode==LLMPReplicaMode::Full;
  static bool mode_logged=false;if(!mode_logged){mode_logged=true;log::info("LLMP: Windows replica diagnostic mode {}",safe_replica?"safe":full_replica?"full":"player-tasks");}
  // The launcher has already passed the LLN3 port preflight. Install the hook
  // early, but do not call gameplay natives or join until a live player ped has
  // existed for two seconds on the main script WAIT thread.
  static bool armed=false, direct_key=true;
  static unsigned playable_frames=0;
  static Menu menu;
  static Client client;
  menu.init(llmp_native_host(),llmp_native_config().port,llmp_native_config().cars);
  const auto& config=llmp_native_config();menu.controls(config.bind,menu.target().port,config.request,config.token);
  static bool told=false;
  if(!told){told=true;log::info("LLMP: automatic join armed; waiting for the playable story world");}
  if(!n::available())return;
  if(!armed){
    const auto player=n::GetPlayerId();
    if(!n::IsPlayerPlaying(player)){playable_frames=0;return;}
    const auto ped=n::GetPlayerChar(player);
    if(!ped||!n::DoesCharExist(ped)){playable_frames=0;return;}
    if(++playable_frames<120)return;
    armed=true;
    const bool direct=llmp_activation==2;
    if(direct)menu.join_configured(client);else menu.toggle();
    log::info("LLMP: playable world stable; {}",direct?"joining configured server":"opening multiplayer menu");
  }
  // Stable text buffers: native draw commands may consume text later in the frame.
  static std::array<std::array<std::array<char,128>,40>,2> lines{};
  static size_t bank=0,line=0;bank^=1;line=0;
  static bool keys[256]{};
  static bool first_menu_frame=true;if(first_menu_frame){first_menu_frame=false;keys[VK_F10]=true;direct_key=true;}
  if(input::pressed(VK_F11,direct_key)&&!menu.active()){menu.join_configured(client);log::info("LLMP: F11 direct join requested");}
  auto key=[&](int vk){return input::pressed(vk,keys[vk]);};
  auto draw_rect=[](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
    n::invoke(0x3B2526E3,x+w/2,y+h/2,w,h,r,g,b,a);
  };
  auto draw_text=[&](float x,float y,const std::string& value,float scale,unsigned r,unsigned g,unsigned b){
    if(line>=lines[bank].size())return;
    auto& dest=lines[bank][line++];std::snprintf(dest.data(),dest.size(),"%s",value.c_str());
    n::invoke(0x75363BB5,0);n::invoke(0x15585A65,1);n::invoke(0x02C069E5,scale*.66f,scale);n::invoke(0x19C967B5,r,g,b,255);n::invoke(0x58F5023F,1,0,0,0,200);
    n::invoke(0x661B239A,x,y,"STRING",dest.data());
  };
  static bool draw_ready=[] {for(uint32_t hash:{0x3B2526E3u,0x75363BB5u,0x15585A65u,0x02C069E5u,0x19C967B5u,0x58F5023Fu,0x661B239Au})if(!n::handler(hash))return false;return true;}();
  if(draw_ready)menu.frame(client,Clock::now(),key,draw_rect,draw_text);
  else {static bool logged=false;if(!logged){logged=true;log::error("LLMP: missing menu draw natives; use F11 direct join");}}
  // Consume a pending action only from the active game-thread menu, never networking.
  const auto trainer_action=menu.take_trainer_action();
  if(trainer_action!=TrainerAction::None){
    auto has=[](uint32_t h){return bool(n::handler(h));};
    if(menu.active())menu.trainer_notice("Disconnect first");
    else if(!has(0x62E319C6u)||!has(0x08274BA4u)||!has(0x511454A9u)||!has(0x46531797u)||!has(0x12AE0E27u)||!has(0x2BC64736u))menu.trainer_notice("Trainer action unavailable");
    else {
      const auto p=n::GetPlayerId();const auto ped=n::IsPlayerPlaying(p)?n::GetPlayerChar(p):0;
      if(!ped||!n::DoesCharExist(ped)||n::IsPlayerDead(p))menu.trainer_notice("Trainer action unavailable");
      else if(n::invoke<bool>(0x2BC64736u))menu.trainer_notice("Trainer disabled during missions");
      else {
        bool applied=false;bool no_car=false;
        switch(trainer_action){
          case TrainerAction::Heal:if(has(0x575E2880u)&&has(0x1C623537u)){n::SetCharHealth(ped,200);n::AddArmourToChar(ped,100);applied=true;}break;
          case TrainerAction::ClearWanted:if(has(0x205622ACu)){n::invoke(0x205622ACu,p);applied=true;}break;
          case TrainerAction::RepairCar:
            if(has(0x71184DA3u)&&has(0x21CC647Fu)&&has(0x67A42263u)&&has(0x3D562F78u)){
              if(n::IsCharInAnyCar(ped)){const auto car=n::StoreCarCharIsInNoSave(ped);if(car&&n::DoesVehicleExist(car)){n::invoke(0x3D562F78u,car);applied=true;}else no_car=true;}else no_car=true;
            }break;
          case TrainerAction::Noon:case TrainerAction::Midnight:
            if(has(0x52100540u)){n::invoke(0x52100540u,trainer_action==TrainerAction::Noon?12u:0u,0u);applied=true;}break;
          case TrainerAction::Sunny:if(has(0x63737D31u)){n::invoke(0x63737D31u,1u);applied=true;}break;
          case TrainerAction::ReleaseWeather:if(has(0x3A115D9Du)){n::invoke(0x3A115D9Du);applied=true;}break;
          default:break;
        }
        menu.trainer_notice(applied?"Trainer action applied locally":no_car?"No current vehicle":"Trainer action unavailable");
      }
    }
  }
  static bool ever_joined=false;
  if(menu.active())ever_joined=true;
  if(!ever_joined)return;
  struct Avatar {uint64_t id=0;n::Ped ped=0;n::Vehicle car=0;uint32_t car_kind=0;Pose current{};Clock::time_point applied{};uint32_t model=0,weapon=0;Clock::time_point last_task{};};
  struct AmbientPed {n::Ped ped=0;uint32_t model=0;bool adopted=false;Clock::time_point seen{},last_task{};};
  static std::array<Avatar,3> avatars{};
  static std::unordered_map<uint64_t,AmbientPed> ambient_peds;
  static std::vector<WorldEntity> ambient_out;
  static Clock::time_point last_ambient_scan{};
  static uint64_t riding=0;static Clock::time_point ride_since{};static bool ride_key=true;
  static std::array<bool,12> car_requested{};
  static bool last_connected=false,model_requested=false;
  static bool ready=false;
  static Clock::time_point last_probe{};
  if(!ready){const auto probe_now=Clock::now();if(last_probe!=Clock::time_point{}&&probe_now-last_probe<std::chrono::seconds(2))return;last_probe=probe_now;}
  if(!ready)ready=[] {for(uint32_t h:{0x62E319C6u,0x08274BA4u,0x511454A9u,0x46531797u,0x2B5C06E6u,0x057A3AC7u,0x68FF7165u,0x0A3D60CEu,0x0E2438E5u,0x771C2838u,0x502B5185u,0x4E61480Au,0x00FA0E33u,0x4A673763u,0x0E3B49BFu,0x76247429u,0x20266A86u,0x2A7413EBu,0x2A58578Bu,0x57C758F0u,0x46B5523Bu})if(!n::handler(h)){log::warn("LLMP: missing player native {} (retrying)",h);return false;}return true;}();
  if(!ready)return;
  static const bool car_natives=[] {for(uint32_t h:{0x71184DA3u,0x21CC647Fu,0x67A42263u,0x22457083u,0x5FF84497u,0x2D432EABu,0x46803CFAu,0x295C4C52u,0x6A9033B3u,0x394E733Eu,0x7F71342Du,0x2F1D6843u,0x73D3504Au,0x12D64378u,0x75E40528u,0x172376FEu,0x6A77506Au,0x1BDA0DA5u,0x554014F1u,0x5E756B51u})if(!n::handler(h)){log::error("LLMP: missing vehicle native {}",h);return false;}return true;}();
  const bool cars_ready=full_replica&&car_natives&&menu.vehicles();
  static const bool ambient_native=bool(n::handler(0x0F4B0239u));
  const bool ambient_enabled=full_replica&&ambient_native;
  const auto player=n::GetPlayerId();
  if(!n::IsPlayerPlaying(player))return;
  const n::Ped me=n::GetPlayerChar(player);
  if(!me||!n::DoesCharExist(me))return;
  auto p=n::GetCharCoordinates(me);Pose own{p.x,p.y,p.z,n::GetCharHeading(me)};
  if(!valid(own))return;
  const auto local_car=cars_ready&&n::IsCharInAnyCar(me)?n::StoreCarCharIsInNoSave(me):0;
  if(local_car&&n::DoesVehicleExist(local_car)&&n::GetDriverOfCar(local_car)==me){
    bool replica=false;for(const auto& a:avatars)if(a.car==local_car)replica=true;
    if(!replica){const auto kind=car_id(n::GetCarModel(local_car));if(kind){auto v=n::GetCarCoordinates(local_car);own={v.x,v.y,v.z,n::GetCarHeading(local_car),kind};}}
  }
  auto now=Clock::now();
  auto seat_of=[&](n::Vehicle v,n::Ped p)->uint32_t{
    if(!v||!n::DoesVehicleExist(v))return 0;
    for(uint32_t s=0;s<std::min(n::GetMaximumNumberOfPassengers(v),8u);++s)
      if(!n::IsCarPassengerSeatFree(v,s)&&n::GetCharInCarPassengerSeat(v,s)==p)return s+1;
    return 0;
  };
  if(cars_ready&&local_car){
    for(const auto& a:avatars)if(a.car==local_car&&a.id&&n::DoesVehicleExist(a.car)){
      const uint32_t seat=seat_of(a.car,me);
      if(seat){auto v=n::GetCarCoordinates(a.car);own={v.x,v.y,v.z,n::GetCarHeading(a.car),a.car_kind,a.id,seat};}
      break;
    }
  }
  if(own.seat){
    if(riding!=own.owner){riding=own.owner;ride_since=now;}
  }else riding=0;
  if(menu.active())client.tick(own,now,menu.target().ip.c_str(),menu.target().port);
  if(menu.active()&&client.identity()){
    const auto velocity=n::GetCharVelocity(me);
    const float speed=std::sqrt(velocity.x*velocity.x+velocity.y*velocity.y+velocity.z*velocity.z);
    uint16_t state=0;if(speed>.25f)state|=1;if(speed>2.2f)state|=2;if(speed>4.0f)state|=4;
    if(n::invoke<bool>(0x324D1594,me))state|=8;
    if(n::IsPedRagdoll(me))state|=16;
    if(n::IsPlayerTargettingAnything(player))state|=32;
    if(n::IsCharInAnyCar(me))state|=64;
    if(n::IsPlayerDead(player))state|=128;
    WorldEntity self{};self.id=self.owner=client.identity();self.kind=WorldPlayer;self.op=WorldSpawn;
    self.model=n::GetCharModel(me);self.x=own.x;self.y=own.y;self.z=own.z;self.heading=own.h;
    self.vx=velocity.x;self.vy=velocity.y;self.vz=velocity.z;self.health=uint16_t(std::min(n::GetCharHealth(me),65535u));
    self.state=state;self.animation=n::GetCurrentCharWeapon(me);
    if(ambient_enabled&&now-last_ambient_scan>=std::chrono::milliseconds(300)){
      last_ambient_scan=now;client.begin_world_scan();std::vector<WorldEntity> found;std::vector<n::Ped> scanned;
      for(int gx=-1;gx<=1;++gx)for(int gy=-1;gy<=1;++gy){
        const n::Vector3 center{own.x+float(gx)*28.f,own.y+float(gy)*28.f,own.z};
        n::Ped candidate=0;
        if(!n::invoke<bool>(0x0F4B0239,center.x,center.y,center.z,22.f,true,false,&candidate)||!candidate||candidate==me||!n::DoesCharExist(candidate))continue;
        if(std::find(scanned.begin(),scanned.end(),candidate)!=scanned.end())continue;
        bool replica=false;for(const auto& a:avatars)if(a.ped==candidate)replica=true;
        for(const auto& kv:ambient_peds)if(kv.second.ped==candidate)replica=true;
        if(replica)continue;
        const auto pos=n::GetCharCoordinates(candidate);const float dx=pos.x-own.x,dy=pos.y-own.y,dz=pos.z-own.z;
        if(dx*dx+dy*dy+dz*dz>95.f*95.f)continue;
        const uint32_t model=n::GetCharModel(candidate);if(!model)continue;
        bool already_networked=false;
        for(const auto& remote:client.world_entities)if(remote.kind==WorldPed&&remote.owner!=client.identity()&&remote.op!=WorldDespawn&&remote.model==model){
          const float ex=remote.x-pos.x,ey=remote.y-pos.y,ez=remote.z-pos.z;if(ex*ex+ey*ey+ez*ez<2.25f){already_networked=true;break;}
        }
        if(already_networked)continue;
        scanned.push_back(candidate);
        WorldEntity e{};e.id=client.track_local_entity(WorldPed,uint32_t(candidate));e.owner=client.identity();e.kind=WorldPed;e.op=WorldSpawn;e.model=model;
        e.x=pos.x;e.y=pos.y;e.z=pos.z;e.heading=n::GetCharHeading(candidate);
        const auto v=n::GetCharVelocity(candidate);e.vx=v.x;e.vy=v.y;e.vz=v.z;
        e.health=uint16_t(std::min(n::GetCharHealth(candidate),65535u));
        const float sp=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);if(sp>.25f)e.state|=1;if(sp>2.2f)e.state|=2;if(sp>4.f)e.state|=4;
        if(n::invoke<bool>(0x324D1594,candidate))e.state|=8;if(n::IsPedRagdoll(candidate))e.state|=16;
        e.animation=n::GetCurrentCharWeapon(candidate);client.remember_local_entity(WorldPed,uint32_t(candidate),e);if(e.id)found.push_back(e);
      }
      auto gone=client.end_world_scan();found.insert(found.end(),gone.begin(),gone.end());ambient_out=std::move(found);
    }
    std::vector<WorldEntity> outgoing;if(ambient_enabled)outgoing=ambient_out;if(self.model)outgoing.push_back(self);
    client.send_world(outgoing,now);
  }
  static auto last_wait=Clock::time_point{};if(menu.active()&&!client.connected(now)&&(last_wait==Clock::time_point{}||now-last_wait>=std::chrono::seconds(5))){last_wait=now;log::info("LLMP: awaiting LAN server {}",menu.target().label());}
  const bool denied=own.seat&&client.acknowledged_at>ride_since+std::chrono::milliseconds(400)&&
    (client.acknowledged.owner!=own.owner||client.acknowledged.seat!=own.seat);
  if(denied){n::WarpCharFromCarToCoord(me,{own.x+2.5f,own.y,own.z+0.2f});riding=0;}
  bool connected=client.connected(now);if(connected!=last_connected){log::info("LLMP native: {}",connected?"server acknowledged":"server timed out");last_connected=connected;}
  auto ours=[&](const Avatar& a){return a.ped&&a.ped!=me&&n::DoesCharExist(a.ped)&&n::GetCharModel(a.ped)==a.model;};
  auto car_ours=[&](const Avatar& a){return a.car&&n::DoesVehicleExist(a.car)&&n::GetCarModel(a.car)==car_hash(a.car_kind);};
  auto release_car=[&](Avatar& a){if(car_ours(a)){
    if(a.car==local_car){auto v=n::GetCarCoordinates(a.car);n::WarpCharFromCarToCoord(me,{v.x+2.5f,v.y,v.z+0.2f});}
    for(auto& q:avatars)if(ours(q)&&n::IsCharInAnyCar(q.ped)&&n::StoreCarCharIsInNoSave(q.ped)==a.car){auto v=n::GetCarCoordinates(a.car);n::WarpCharFromCarToCoord(q.ped,{v.x,v.y,v.z});}
    if(!n::IsCharInAnyCar(me)||n::StoreCarCharIsInNoSave(me)!=a.car)n::DeleteCar(a.car);
    else {n::FreezeCarPosition(a.car,false);n::SetCarCollision(a.car,true);n::SetCarCanBeDamaged(a.car,true);}
  }a.car=0;a.car_kind=0;};
  auto remove=[&](Avatar& a){if(ours(a))n::DeleteChar(a.ped);release_car(a);a={};};
  bool needs_model=false;std::array<bool,12> car_needed{};
  for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
    const auto* meta=client.world_entity(r.id);
    if(!meta||meta->kind!=WorldPlayer||meta->op==WorldDespawn){remove(a);continue;}
    const uint32_t remote_model=meta->model;
    float dx=r.goal.x-own.x,dy=r.goal.y-own.y,dz=r.goal.z-own.z;
    if(!connected||!r.id||!valid(own)||dx*dx+dy*dy+dz*dz>120.f*120.f){remove(a);continue;}

    if(a.id!=r.id)remove(a);
    if(a.ped&&a.model!=remote_model)remove(a);
    if(a.ped&&!ours(a)){release_car(a);a={};}
    if(a.car&&(!driving(r.goal)||a.car_kind!=r.goal.car||!car_ours(a))){remove(a);}
    if(!a.ped){needs_model=true;if(!n::IsModelInCdimage(remote_model)||!n::IsThisModelAPed(remote_model))continue;
      n::RequestModel(remote_model);model_requested=true;if(!n::HasModelLoaded(remote_model))continue;
      n::Ped ped=0;n::invoke(0x4A673763,4,remote_model,r.goal.x,r.goal.y,r.goal.z,&ped,true);
      if(!ped||ped==me||!n::DoesCharExist(ped)||n::GetCharModel(ped)!=remote_model)continue;
      a={r.id,ped,0,0,r.goal,now,remote_model,0,{}};
      n::SetBlockingOfNonTemporaryEvents(ped,true);n::FreezeCharPosition(ped,safe_replica);n::SetCharCollision(ped,!safe_replica);n::SetCharInvincible(ped,true);
      log::info("LLMP native: remote player ped created with replicated model");
    }
    float dt=std::chrono::duration<float>(now-a.applied).count();a.applied=now;
    a.current=approach(a.current,r.goal,1.f-std::exp(-std::clamp(dt,0.f,.25f)*12.f));
    // Safe baseline: no AI tasks, weapon/health mutation, car or ambient replication.
    // Keep player pose replication so the network and ped lifecycle can be tested.
    if(safe_replica){
      if(ours(a)&&now-a.last_task>=std::chrono::milliseconds(100)){
        n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
        n::SetCharHeading(a.ped,a.current.h);a.last_task=now;
      }
      continue;
    }
    if(!r.goal.car){
      if(!ours(a))continue;
      if(meta->animation&&meta->animation!=a.weapon){
        n::RemoveAllCharWeapons(a.ped);n::GiveWeaponToChar(a.ped,meta->animation,9999);
        n::SetCurrentCharWeapon(a.ped,meta->animation);a.weapon=meta->animation;
      }
      if(now-a.last_task>=std::chrono::milliseconds(250)){
        const float speed=std::sqrt(meta->vx*meta->vx+meta->vy*meta->vy+meta->vz*meta->vz);
        const n::Vector3 aim{a.current.x+std::sin(a.current.h*3.14159265f/180.f)*8.f,a.current.y+std::cos(a.current.h*3.14159265f/180.f)*8.f,a.current.z};
        if(meta->state&32)n::TaskAimGunAtCoord(a.ped,aim,600);
        else if(speed>.25f){
          const auto movement=speed>4.f?n::MoveState::Sprint:speed>2.f?n::MoveState::Run:n::MoveState::Walk;
          n::TaskGoStraightToCoord(a.ped,{a.current.x,a.current.y,a.current.z},movement,700);
        }else{
          n::ClearCharTasks(a.ped);n::SetCharHeading(a.ped,a.current.h);
          const auto here=n::GetCharCoordinates(a.ped);
          const float ex=a.current.x-here.x,ey=a.current.y-here.y,ez=a.current.z-here.z;
          if(ex*ex+ey*ey+ez*ez>9.f)n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
        }
        a.last_task=now;
      }
      if(meta->state&8){
        const n::Vector3 aim{a.current.x+std::sin(a.current.h*3.14159265f/180.f)*12.f,a.current.y+std::cos(a.current.h*3.14159265f/180.f)*12.f,a.current.z};
        n::FirePedWeapon(a.ped,aim);
      }
      if(meta->health)n::SetCharHealth(a.ped,meta->health);
    }
    if(cars_ready&&driving(r.goal)){
      const auto hash=car_hash(r.goal.car);
      if(!a.car&&n::IsModelInCdimage(hash)){
        car_needed[r.goal.car-1]=true;car_requested[r.goal.car-1]=true;n::RequestModel(hash);
        if(n::HasModelLoaded(hash)){
          a.car=n::CreateCar(hash,{a.current.x,a.current.y,a.current.z});a.car_kind=r.goal.car;
          if(car_ours(a)){n::FreezeCarPosition(a.car,true);n::SetCarCollision(a.car,false);n::SetCarCanBeDamaged(a.car,false);n::FreezeCharPosition(a.ped,false);n::WarpCharIntoCar(a.ped,a.car);log::info("LLMP: remote driver replica created");}
          else {a.car=0;a.car_kind=0;}
        }
      }
      if(car_ours(a)){n::SetCarCoordinatesNoOffset(a.car,{a.current.x,a.current.y,a.current.z});n::invoke(0x75E40528,a.car,a.current.h);continue;}
    }
    if(!r.goal.car){
      if(cars_ready&&n::IsCharInAnyCar(a.ped))n::WarpCharFromCarToCoord(a.ped,{a.current.x,a.current.y,a.current.z});
      const auto here=n::GetCharCoordinates(a.ped);const float ex=a.current.x-here.x,ey=a.current.y-here.y,ez=a.current.z-here.z;
      if(ex*ex+ey*ey+ez*ez>36.f)n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
    }
  }
  auto ambient_used=[&](n::Ped ped,uint64_t except){for(const auto& kv:ambient_peds)if(kv.first!=except&&kv.second.ped==ped)return true;for(const auto& a:avatars)if(a.ped==ped)return true;return ped==me;};
  auto release_ambient=[&](AmbientPed& a){if(a.ped&&!a.adopted&&n::DoesCharExist(a.ped))n::DeleteChar(a.ped);a={};};
  if(!ambient_enabled||!connected||!menu.active()){
    for(auto& kv:ambient_peds)release_ambient(kv.second);
    ambient_peds.clear();
  }else{
    for(const auto& e:client.world_entities){
      if(e.kind!=WorldPed||e.owner==client.identity())continue;
      auto it=ambient_peds.find(e.id);
      if(e.op==WorldDespawn){if(it!=ambient_peds.end()){release_ambient(it->second);ambient_peds.erase(it);}continue;}
      auto& a=ambient_peds[e.id];a.seen=now;
      if(a.ped&&(!n::DoesCharExist(a.ped)||a.model!=e.model)){release_ambient(a);}
      if(!a.ped){
        n::Ped candidate=0;
        if(n::invoke<bool>(0x0F4B0239,e.x,e.y,e.z,4.0f,true,false,&candidate)&&candidate&&!ambient_used(candidate,e.id)&&n::DoesCharExist(candidate)&&n::GetCharModel(candidate)==e.model){
          const auto pos=n::GetCharCoordinates(candidate);const float dx=pos.x-e.x,dy=pos.y-e.y,dz=pos.z-e.z;
          if(dx*dx+dy*dy+dz*dz<25.f){a.ped=candidate;a.model=e.model;a.adopted=true;}
        }
        if(!a.ped&&n::IsModelInCdimage(e.model)&&n::IsThisModelAPed(e.model)){
          n::RequestModel(e.model);
          if(n::HasModelLoaded(e.model)){a.ped=n::CreateChar(n::kPedTypeCivMale,e.model,{e.x,e.y,e.z});if(a.ped&&n::DoesCharExist(a.ped)){a.model=e.model;a.adopted=false;n::SetBlockingOfNonTemporaryEvents(a.ped,true);n::SetCharCollision(a.ped,true);n::SetCharInvincible(a.ped,false);n::MarkModelAsNoLongerNeeded(e.model);}else a.ped=0;}
        }
      }
      if(!a.ped)continue;
      const auto pos=n::GetCharCoordinates(a.ped);const float dx=e.x-pos.x,dy=e.y-pos.y,dz=e.z-pos.z;
      const float speed=std::sqrt(e.vx*e.vx+e.vy*e.vy+e.vz*e.vz);
      if(dx*dx+dy*dy+dz*dz>25.f)n::SetCharCoordinatesNoOffset(a.ped,{e.x,e.y,e.z});
      else if(speed>.25f&&now-a.last_task>=std::chrono::milliseconds(400)){
        const auto movement=speed>4.f?n::MoveState::Sprint:speed>2.f?n::MoveState::Run:n::MoveState::Walk;
        n::TaskGoStraightToCoord(a.ped,{e.x,e.y,e.z},movement,900);a.last_task=now;
      }else if(speed<=.25f&&now-a.last_task>=std::chrono::milliseconds(500)){
        n::ClearCharTasks(a.ped);n::SetCharHeading(a.ped,e.heading);a.last_task=now;
      }
      if(e.health&&std::abs(int(n::GetCharHealth(a.ped))-int(e.health))>8)n::SetCharHealth(a.ped,e.health);
      if(e.animation&&n::GetCurrentCharWeapon(a.ped)!=e.animation){n::RemoveAllCharWeapons(a.ped);n::GiveWeaponToChar(a.ped,e.animation,9999);n::SetCurrentCharWeapon(a.ped,e.animation);}
      if(e.state&8){const float rad=e.heading*3.14159265f/180.f;n::FirePedWeapon(a.ped,{e.x+std::sin(rad)*10.f,e.y+std::cos(rad)*10.f,e.z});}
    }
    for(auto it=ambient_peds.begin();it!=ambient_peds.end();){
      if(now-it->second.seen>std::chrono::seconds(3)){release_ambient(it->second);it=ambient_peds.erase(it);}else ++it;
    }
  }
  // Passenger replicas use the driver's single network car, never spawn their own car.
  if(cars_ready){
    for(size_t i=0;i<avatars.size();++i){
      auto& a=avatars[i];const auto& r=client.peers[i];
      if(!a.id||a.id!=r.id||!ours(a)||!r.goal.seat)continue;
      n::Vehicle target=0;
      if(r.goal.owner==client.identity()&&local_car&&driving(own)&&own.car==r.goal.car)target=local_car;
      for(const auto& d:avatars)if(d.id==r.goal.owner&&car_ours(d)&&d.car_kind==r.goal.car)target=d.car;
      const uint32_t seat=r.goal.seat-1;
      if(target&&n::DoesVehicleExist(target)&&seat<n::GetMaximumNumberOfPassengers(target)){
        if(seat_of(target,a.ped)==r.goal.seat)continue;
        if(n::IsCarPassengerSeatFree(target,seat)){
          if(n::IsCharInAnyCar(a.ped))n::WarpCharFromCarToCoord(a.ped,{a.current.x,a.current.y,a.current.z});
          n::FreezeCharPosition(a.ped,false);n::WarpCharIntoCarAsPassenger(a.ped,target,seat);continue;
        }
      }
      if(n::IsCharInAnyCar(a.ped))n::WarpCharFromCarToCoord(a.ped,{a.current.x,a.current.y,a.current.z});
      n::FreezeCharPosition(a.ped,true);n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
    }
    if(input::pressed(VK_F12,ride_key)&&connected&&!menu.open()){
      if(own.seat)n::WarpCharFromCarToCoord(me,{own.x+2.5f,own.y,own.z+0.2f});
      else if(!local_car){
        for(const auto& d:avatars)if(car_ours(d)){
          const auto v=n::GetCarCoordinates(d.car);const float dx=v.x-own.x,dy=v.y-own.y,dz=v.z-own.z;
          if(dx*dx+dy*dy+dz*dz>25.f)continue;
          bool entered=false;
          for(uint32_t seat=0;seat<std::min(n::GetMaximumNumberOfPassengers(d.car),8u);++seat)
            if(n::IsCarPassengerSeatFree(d.car,seat)){n::WarpCharIntoCarAsPassenger(me,d.car,seat);entered=true;break;}
          if(entered)break;
        }
      }
    }
  }
  for(size_t i=0;i<car_requested.size();++i)if(car_requested[i]&&!car_needed[i]){n::MarkModelAsNoLongerNeeded(car_hash(uint32_t(i+1)));car_requested[i]=false;}
  if(!needs_model&&model_requested){for(const auto& a:avatars)if(a.model)n::MarkModelAsNoLongerNeeded(a.model);model_requested=false;}
  if(!menu.active())ever_joined=false;
}
