// SPDX-License-Identifier: GPL-3.0-only
// Included inside Liberty Pro Max trainer.cpp's anonymous namespace, immediately before Frame().
// All game native calls run on the original script WAIT hook, not a network thread.
// The minigame controllers are deliberately separate from LLN3: no replicated AI,
// no mission ped edits, no global relationship changes.
llmp_native::MiniAccess LLMPMiniAccess(bool network_active) {
 using namespace llmp_native;
 if(network_active)return MiniAccess::Network;
 for(uint32_t h:{0x46531797u,0x6A6B4F18u,0x2BC64736u,0x028227F7u,0x59EE3A11u,0x71184DA3u})
  if(!natives::Find(*g_c,h))return MiniAccess::Unavailable;
 if(!g.ped||!B(0x46531797u,{g.ped})||B(0x6A6B4F18u,{g.ped})||B(0x59EE3A11u,{}))return MiniAccess::Unavailable;
 if(B(0x2BC64736u,{}))return MiniAccess::Story;
 Wr32(Out(6),0xffffffffu);N(0x028227F7u,{g.ped,Out(6)});
 return OutVal(6)==0?MiniAccess::Ready:MiniAccess::Indoor;
}

void LLMPRaceMarkerFrame(const llmp_native::ModuleState& state,bool allowed,llmp_native::Clock::time_point now){
 using namespace llmp_native;
 auto& marker=online_race_marker();
 if(!marker.engaged()&&(!allowed||!state.race_active||state.point_kind!=1)){race_marker_reset_requested=false;return;}
 for(uint32_t h:{0x3E7D3074u,0x3D91564Eu,0x590A6FF4u,0x7BBF3625u,0x3ACC1794u,0x2ED90276u,0x59EE3A11u})
  if(!natives::Find(*g_c,h)){race_marker_reset_requested=true;return;}
 if(B(0x59EE3A11u,{})){race_marker_reset_requested=true;return;}
 auto exists=[](uint32_t h){return h&&B(0x590A6FF4u,{h});};
 auto remove=[](uint32_t h){N(0x7BBF3625u,{h});};
 if(race_marker_reset_requested){marker.clear(remove,exists);race_marker_reset_requested=false;}
 marker.tick(allowed,state,now,
  [](ModulePoint p)->uint32_t{Wr32(Out(0),0);N(0x3E7D3074u,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});const auto h=OutVal(0);
   if(h){N(0x3ACC1794u,{h,2});N(0x2ED90276u,{h,0});if(natives::Find(*g_c,0x1D8800E3u))N(0x1D8800E3u,{h,5});}return h;},
  [](uint32_t h,ModulePoint p){N(0x3D91564Eu,{h,Bits(p.x),Bits(p.y),Bits(p.z)});},remove,exists);
}

void LLMPZombieFrame(bool network_active,llmp_native::Client* net=nullptr){
 using namespace llmp_native;
 static ZombieMode mode;auto& wave=online_zombie_wave();const auto tick_now=Clock::now();const auto state=net?net->modules(tick_now):ModuleState{};const auto self=net?net->identity():0;
 const bool preview=state.zombie_active&&state.host==self&&self;
 auto send=[&](ModuleCommand cmd,uint8_t count){return net&&net->send_module(cmd,Clock::now(),0,count);};
 if(!mode.has_work())zombie_mode_reset_pending=false;
 if(!zombie_mode_on()&&!mode.has_work()&&!checkpoint_rush().running()&&!preview&&!wave.has_work())return;
 // GTA IV 1.0.8.0 native registrations, checked before the first gameplay call.
 for(uint32_t h:{0x46531797u,0x0A3D60CEu,0x6A6B4F18u,0x2B5C06E6u,0x771C2838u,0x0E2438E5u,0x502B5185u,0x4E61480Au,0x00FA0E33u,0x5D877285u,0x4A673763u,0x0E3B49BFu,0x76247429u,0x6BA520F0u,0x575E2880u,0x1F157FD3u,0x2BC64736u,0x028227F7u,0x59EE3A11u,0x71184DA3u}){
  if(!natives::Find(*g_c,h)){suspend_minigames();if(preview)send(ModuleCommand::StopRace,0);return;}
 }
 if(B(0x59EE3A11u,{})){suspend_minigames();if(preview)send(ModuleCommand::StopRace,0);return;}
 auto position=[](uint32_t ped){
  for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);
  N(0x2B5C06E6u,{ped,Out(0),Out(1),Out(2)});
  return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
 };
 auto exists=[](uint32_t ped){return ped&&B(0x46531797u,{ped});};
 ZombieOps ops{
  exists,
  [](uint32_t ped){Wr32(Out(5),0);N(0x0A3D60CEu,{ped,Out(5)});return OutVal(5);},
  [](uint32_t ped){return B(0x6A6B4F18u,{ped});},
  position,
  [](uint32_t model){return B(0x771C2838u,{model})&&B(0x0E2438E5u,{model});},
  [](uint32_t model){N(0x502B5185u,{model});},
  [](uint32_t model){return B(0x4E61480Au,{model});},
  [](uint32_t model){N(0x00FA0E33u,{model});},
  [](Pose p,Pose& out){
   for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);
   if(!B(0x5D877285u,{Bits(p.x),Bits(p.y),Bits(p.z),1,Out(0),Out(1),Out(2)}))return false;
   out={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};return true;
  },
  [](uint32_t model,Pose p){Wr32(Out(4),0);N(0x4A673763u,{4,model,Bits(p.x),Bits(p.y),Bits(p.z),Out(4),0});return OutVal(4);},
  [](uint32_t ped){N(0x76247429u,{ped,1});N(0x6BA520F0u,{ped});N(0x575E2880u,{ped,140});},
  [](uint32_t ped,uint32_t target){N(0x1F157FD3u,{ped,target});},
  [](uint32_t ped){Wr32(Out(4),ped);N(0x0E3B49BFu,{Out(4)});}
 };
 const bool playable=exists(g.ped)&&!B(0x6A6B4F18u,{g.ped});
 const bool allowed=LLMPMiniAccess(network_active)==MiniAccess::Ready;
 const Pose pose=playable?position(g.ped):Pose{};
 const auto now=Clock::now();
 if(zombie_mode_on()||mode.has_work())mode.tick(allowed&&!preview,g.ped,pose,now,ops);
 wave.tick(state,self,LLMPMiniAccess(false)==MiniAccess::Ready&&playable&&!B(0x71184DA3u,{g.ped}),g.ped,pose,now,ops,send);
 checkpoint_rush().tick(allowed,playable&&!B(0x71184DA3u,{g.ped}),g.ped,pose,now,ops.safe_position);
}

// F3 also works with the native LPM trainer when LLN3 is disabled.
void LLMPMiniGamesOfflineFrame(bool trainer_toggle) {
 using namespace llmp_native;
 LLMPRaceMarkerFrame({},false,Clock::now());
 auto& mini=minigames_menu();
 MiniGameKeyFrame input;
 static MenuKeyEdges edges;
 input.sample([&](int vk){return edges.pressed(vk,recomp::g_key_down[uint8_t(vk)].load(std::memory_order_relaxed)!=0);});
 const bool f3=input.pressed(0x72)&&!trainer_toggle;
 minigame_input_owned=!trainer_toggle&&(mini.open()||f3);
 if(trainer_toggle)mini.close_immediate();
 bool draw_ready=true;
 for(uint32_t h:{0x3B2526E3u,0x75363BB5u,0x15585A65u,0x02C069E5u,0x19C967B5u,0x58F5023Fu,0x661B239Au})
  if(!natives::Find(*g_c,h)){draw_ready=false;break;}
 if(f3&&draw_ready){if(g.menu)OpenMenu(false);mini.toggle();}
 if(draw_ready&&!g.menu&&!trainer_toggle&&(mini.needs_draw()||minigame_active()||Clock::now()<checkpoint_rush().result_until)){
  g_bank^=1;g_line=0;
  auto rect=[](float x,float y,float w,float h,unsigned r,unsigned gr,unsigned b,unsigned a){Rect(x,y,w,h,r,gr,b,a);};
  auto text=[](float x,float y,const std::string& value,float s,unsigned r,unsigned gr,unsigned b){Text(x,y,value,s,r,gr,b);};
  const auto access=mini.open()?LLMPMiniAccess(false):MiniAccess::Unavailable;
  mini.frame(Clock::now(),access,access==MiniAccess::Ready&&!B(0x71184DA3u,{g.ped}),input,f3,rect,text);
  LLMPZombieFrame(false);
  if(!mini.open())draw_minigame_hud(Clock::now(),rect,text);
 }else LLMPZombieFrame(false);
}

// This accessor also allows the existing pause/loading/cutscene hook to
// withdraw an observation without reading/writing game natives.
llmp_native::Client& LLMPNativeClient(){static llmp_native::Client client;return client;}
void LLMPEnvironmentSuspend(){if(llmp_native::enabled()&&llmp_native::environment_sync_enabled())LLMPNativeClient().withdraw_environment(llmp_native::Clock::now());}
void LLMPNativeFrame(bool trainer_toggle) {
    using namespace llmp_native;
    trainer_local_vehicle=0;trainer_session_rights=0;
    auto& client=LLMPNativeClient();
    static Menu menu;
    const char* host=std::getenv("LLMP_NATIVE_HOST");
    unsigned port=27890;
    if(const char* v=std::getenv("LLMP_NATIVE_PORT");v&&*v){char* end=nullptr;auto p=std::strtoul(v,&end,10);if(!*end&&p>=1024&&p<=65535)port=unsigned(p);}
    menu.init(host?host:"127.0.0.1",port,vehicles_enabled());
    if(const char* bind=std::getenv("LLMP_LOCAL_BIND");bind){
      const char* path=std::getenv("LLMP_MENU_REQUEST"),*token=std::getenv("LLMP_MENU_TOKEN");
      if(path&&token)menu.controls(bind,port,std::filesystem::path(path),token);
    }
    static MenuKeyEdges llmp_keys,mini_keys;
    MiniGameKeyFrame mini_input;
    mini_input.sample([&](int vk){return mini_keys.pressed(vk,recomp::g_key_down[uint8_t(vk)].load(std::memory_order_relaxed)!=0);});
    auto& mini=minigames_menu();
    const bool f10=llmp_keys.pressed(0x79,recomp::g_key_down[0x79].load(std::memory_order_relaxed)!=0);
    const bool f3=mini_input.pressed(0x72)&&!trainer_toggle&&!f10;
    minigame_input_owned=!trainer_toggle&&!f10&&(mini.open()||f3);
    if(trainer_toggle||f10)mini.close_immediate();
    if(trainer_toggle&&menu.open())menu.toggle();
    auto key=[&](int vk){
      const bool hit=vk==0x79?f10:llmp_keys.pressed(vk,recomp::g_key_down[uint8_t(vk)].load(std::memory_order_relaxed)!=0);
      if(menu_toggle_key(vk)&&hit){
        if(trainer_toggle)return false;
        if(g.menu)OpenMenu(false);
      }
      return !g.menu&&!trainer_toggle&&!mini.open()&&!f3&&hit;
    };
    auto rect=[](float x,float y,float w,float h,unsigned r,unsigned gr,unsigned b,unsigned a){Rect(x,y,w,h,r,gr,b,a);};
    auto text=[](float x,float y,const std::string& value,float s,unsigned r,unsigned gr,unsigned b){Text(x,y,value,s,r,gr,b);};
    static bool draw_ready=false;
    if(!draw_ready){
      draw_ready=true;
      for(uint32_t h:{0x3B2526E3u,0x75363BB5u,0x15585A65u,0x02C069E5u,0x19C967B5u,0x58F5023Fu,0x661B239Au})
        if(!natives::Find(*g_c,h)){draw_ready=false;break;}
    }
    bool mini_local_rendered=false;
    if(draw_ready){
      if(f3){if(g.menu)OpenMenu(false);if(menu.open())menu.toggle();mini.toggle();}
      g_bank^=1;g_line=0;
      menu.frame(client,Clock::now(),key,rect,text);
      if(!menu.active()&&!client.connected(Clock::now())){
       mini_local_rendered=true;
       const auto access=mini.open()?LLMPMiniAccess(false):MiniAccess::Unavailable;
       mini.frame(Clock::now(),access,access==MiniAccess::Ready&&!B(0x71184DA3u,{g.ped}),mini_input,f3,rect,text);
      }
    }
    // Menu rendering may cache ACL for display; actions are enabled only by a fresh native frame.
    trainer_session_rights=0;
    multiplayer_menu_open=menu.open();
    static bool auto_joined=false;
    static unsigned playable_frames=0;
    const char* auto_join=std::getenv("LLMP_AUTO_JOIN");
    if(!auto_joined&&auto_join&&std::strcmp(auto_join,"1")==0){
      if(g.ped){
        if(++playable_frames>=120){
          menu.join_configured(client);auto_joined=true;
          WarnF("LLMP: playable story world stable; automatic join started\n");
        }
      }else playable_frames=0;
    }
    trainer_network_active=menu.active()||client.connected(Clock::now())||(!auto_joined&&auto_join&&std::strcmp(auto_join,"1")==0);
    LLMPZombieFrame(menu.active()||client.connected(Clock::now()),&client);
    {const auto t=Clock::now();guest_mission_gate().set_available(true);guest_mission_gate().set_launch_available(true);guest_mission_gate().frame(host_story_guard_enabled(),menu.active(),client.connected(t),client.identity(),client.story(t));}
    if(!menu.active()||!client.connected(Clock::now()))LLMPRaceMarkerFrame({},false,Clock::now());
    if(draw_ready&&!menu.active()&&!client.connected(Clock::now())&&!menu.open()&&!g.menu&&!trainer_toggle&&!mini.open())draw_minigame_hud(Clock::now(),rect,text);
    static bool ever_joined=false;if(menu.active())ever_joined=true;if(!ever_joined)return;
    struct Avatar {uint64_t id=0;uint32_t ped=0,car=0,car_kind=0;Pose current{};Clock::time_point applied{};uint32_t model=0,weapon=0;Clock::time_point last_task{};uint32_t blip=0; RemotePassengerHold seat_hold;RemoteTaskCadence motion;uint32_t car_serial=0;};
    static std::array<Avatar,3> avatars{};
    static MissionActorReplicas objective_visuals;
    static DriverSeatPublisher driver_seats;
    static AmbientVehicleVisuals parked_visuals;
    static TrafficObservations traffic_observations;
    static AmbientPedVisuals ambient_peds;
    static std::vector<WorldEntity> ambient_out;
    static auto last_ambient_scan=Clock::time_point{};
    static uint64_t riding=0;static Clock::time_point ride_since{};
    static std::array<bool,12> car_requested{};
    static bool last_connected=false, model_requested=false;
    constexpr uint32_t coords=0x2B5C06E6, exists=0x46531797, create=0x4A673763,
      erase=0x0E3B49BF, heading=0x46B5523B, freeze=0x20266A86, collision=0x2A7413EB,
      block=0x76247429, move=0x57C758F0, is_ped=0x0E2438E5, get_model=0x0A3D60CE;
    constexpr uint32_t car_exists=0x67A42263,car_model=0x5FF84497,car_coords=0x2D432EAB,car_heading=0x46803CFA,driver=0x22457083,delete_car=0x7F71342D,car_freeze=0x295C4C52,car_collision=0x6A9033B3,car_move=0x12D64378;
    static bool ready=false, car_natives=false;
    static auto last_probe=Clock::time_point{};
    static bool first=true;
    if(first){first=false;WarnF("LLMP: native crossplay frame active (LLN3)\n");}
    if(!ready){auto t=Clock::now();if(last_probe!=Clock::time_point{}&&t-last_probe<std::chrono::seconds(2))return;last_probe=t;ready=true;for(uint32_t h:{coords,exists,create,erase,heading,freeze,collision,block,move,is_ped,get_model,uint32_t(GET_CHAR_HEADING),uint32_t(IS_MODEL_IN_CDIMAGE),uint32_t(REQUEST_MODEL),uint32_t(HAS_MODEL_LOADED),uint32_t(MARK_MODEL_AS_NO_LONGER_NEEDED),uint32_t(SET_CHAR_INVINCIBLE),0x3B977FD4u,0x4B6C2256u,0x5AB8289Fu,0x324D1594u,0x3E251ADEu,0x665F6BB7u,0x12AE0E27u,0x19591255u,0x4AB470F3u,0x0AA202B0u,0x25BB7D67u,0x03E90416u,0x6CF44DD6u,0x6BA520F0u,0x575E2880u,0x0F4B0239u})if(!natives::Find(*g_c,h)){ready=false;WarnF("LLMP: missing native %08X; retrying\n",h);}}
    if(!ready||!B(exists,{g.ped})){if(environment_sync_enabled())client.withdraw_environment(Clock::now());race_marker_reset_requested=true;return;}
    static auto last_cars_probe=Clock::time_point{};
    if(!car_natives&&menu.vehicles()&&(last_cars_probe==Clock::time_point{}||Clock::now()-last_cars_probe>=std::chrono::seconds(5))){last_cars_probe=Clock::now();car_natives=true;if(car_natives)for(uint32_t h:{car_exists,car_model,car_coords,car_heading,driver,delete_car,car_freeze,car_collision,car_move,uint32_t(CREATE_CAR),uint32_t(SET_CAR_HEADING),uint32_t(WARP_CHAR_INTO_CAR),uint32_t(SET_CAR_CAN_BE_DAMAGED),uint32_t(IS_CHAR_IN_ANY_CAR),uint32_t(GET_CAR_CHAR_IS_USING),0x172376FEu,0x6A77506Au,0x1BDA0DA5u,0x554014F1u,0x5E756B51u})if(!natives::Find(*g_c,h)){car_natives=false;WarnF("LLMP: vehicle native missing %08X; car replication disabled\n",h);}}
    const bool cars_ready=car_natives&&menu.vehicles();
    for(int i=0;i<4;i++)Wr32(Out(i),Bits(0));
    N(coords,{g.ped,Out(0),Out(1),Out(2)});
    N(GET_CHAR_HEADING,{g.ped,Out(3)});
    Pose own{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3))};
    // Take a pre-update ownership observation too: if a parked replica was
    // consumed/released this frame, it cannot become a trainer target until a
    // subsequent stable frame proves ordinary local ownership.
    const uint32_t trainer_candidate_car=trainer_network_active&&
        natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING))?CurrentCar():0;
    bool trainer_candidate_replica=parked_visuals.uses(trainer_candidate_car);
    for(const auto& a:avatars)if(trainer_candidate_car&&a.car==trainer_candidate_car)trainer_candidate_replica=true;
    uint32_t local_car=cars_ready?CurrentCar():0;
    auto get_car_model=[&](uint32_t v){Wr32(Out(5),0);N(car_model,{v,Out(5)});return OutVal(5);};
    if(local_car&&B(car_exists,{local_car})){
      Wr32(Out(5),0);N(driver,{local_car,Out(5)});
      bool replica=false;for(const auto& a:avatars)if(a.car==local_car)replica=true;
      if(!replica&&OutVal(5)==g.ped){uint32_t kind=car_id(get_car_model(local_car));if(kind){for(int i=0;i<4;i++)Wr32(Out(i),0);N(car_coords,{local_car,Out(0),Out(1),Out(2)});N(car_heading,{local_car,Out(3)});own={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3)),kind};}}
    }
    auto now=Clock::now();
    static bool radar_native=false,blip_natives=false,tag_native=false;
    static auto last_hud_probe=Clock::time_point{};
    if((!radar_native||!blip_natives||!tag_native)&&(last_hud_probe==Clock::time_point{}||now-last_hud_probe>=std::chrono::seconds(2))){
      last_hud_probe=now;
      radar_native=bool(natives::Find(*g_c,0x17920FA7u));
      blip_natives=bool(natives::Find(*g_c,0x3E7D3074u))&&bool(natives::Find(*g_c,0x3D91564Eu))&&bool(natives::Find(*g_c,0x590A6FF4u))&&bool(natives::Find(*g_c,0x7BBF3625u))&&bool(natives::Find(*g_c,0x3ACC1794u))&&bool(natives::Find(*g_c,0x6A90123Du))&&bool(natives::Find(*g_c,0x2ED90276u));
      tag_native=bool(natives::Find(*g_c,0x287A49A5u))&&bool(natives::Find(*g_c,0x25271044u));
      if(!radar_native||!blip_natives||!tag_native)WarnF("LLMP: some player HUD natives are unavailable; retrying\n");
    }
    if(menu.active()&&radar_native)N(0x17920FA7,{1});
    if(!valid(own)){if(environment_sync_enabled())client.withdraw_environment(now);LLMPRaceMarkerFrame({},false,now);static auto warned=Clock::time_point{};if(warned==Clock::time_point{}||now-warned>std::chrono::seconds(5)){warned=now;WarnF("LLMP: waiting for valid player position\n");}return;}
    auto max_seats=[&](uint32_t car){Wr32(Out(6),0);N(0x554014F1,{car,Out(6)});return std::min(OutVal(6),8u);};
    auto seat_free=[&](uint32_t car,uint32_t seat){return B(0x1BDA0DA5,{car,seat});};
    auto seat_of=[&](uint32_t car,uint32_t ped)->uint32_t{
      if(!car||!B(car_exists,{car}))return 0;
      for(uint32_t s=0;s<max_seats(car);++s){
        if(!seat_free(car,s)){
          Wr32(Out(6),0);N(0x5E756B51,{car,s,Out(6)});if(OutVal(6)==ped)return s+1;
        }
      }
      return 0;
    };
    auto ped_car=[&](uint32_t ped){if(!B(IS_CHAR_IN_ANY_CAR,{ped}))return uint32_t(0);Wr32(Out(6),0);N(GET_CAR_CHAR_IS_USING,{ped,Out(6)});return OutVal(6);};
    auto exit_car=[&](uint32_t ped,Pose p){N(0x6A77506A,{ped,Bits(p.x),Bits(p.y),Bits(p.z)});};
    auto car_position=[&](uint32_t car){for(int j=0;j<4;j++)Wr32(Out(j),0);N(car_coords,{car,Out(0),Out(1),Out(2)});N(car_heading,{car,Out(3)});return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3))};};
    if(cars_ready&&local_car)for(const auto& a:avatars)if(a.car==local_car&&a.id&&B(car_exists,{local_car})){
      uint32_t seat=seat_of(local_car,g.ped);if(seat){own=car_position(local_car);own.car=a.car_kind;own.owner=a.id;own.seat=seat;}break;
    }
    if(own.seat){if(riding!=own.owner){riding=own.owner;ride_since=now;}}else riding=0;
    if(menu.active())client.tick(own,now,menu.target().ip.c_str(),menu.target().port);
    guest_mission_gate().frame(host_story_guard_enabled(),menu.active(),client.connected(now),client.identity(),client.story(now));
    // Online minigames are a separate session view; only host/player actions
    // requested explicitly in F3 can mutate LLM1 state.
    const bool online_connected=menu.active()&&client.connected(now);
    const auto modules=online_connected?client.modules(now):ModuleState{};
    const auto local_online_access=(mini.open()||online_race_marker().engaged()||modules.supported)?LLMPMiniAccess(false):MiniAccess::Unavailable;
    const bool online_allowed=online_connected&&local_online_access==MiniAccess::Ready;
    const bool driver_pose=cars_ready&&driving(own)&&valid(own);
    if(draw_ready&&!mini_local_rendered&&(menu.active()||client.connected(now))){
      mini.frame_online(now,local_online_access,modules,client.identity(),cars_ready,driver_pose,{own.x,own.y,own.z},mini_input,f3,
       [&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){return client.send_module(cmd,now,mask,laps,points);},rect,text);
    }
    LLMPRaceMarkerFrame(modules,online_allowed,now);
    if(draw_ready&&online_allowed&&!menu.open()&&!g.menu&&!trainer_toggle&&!mini.open())
      draw_online_minigame_hud(modules,client.identity(),cars_ready,driver_pose,now,[&](uint64_t id){return client.peer_nickname(id);},rect,text);
    static ModuleGpsGate module_gps_gate;
    const bool module_gps_allowed=module_gps_gate.allow(online_connected,client.identity(),modules,local_online_access==MiniAccess::Ready,now);
    if(scene_camera_enabled()){
      auto& observation=scene_camera_observation();observation.available(true);
      bool ready=true;for(uint32_t h:{0x46953225u,0x348D7AF5u,0x60C22E93u,0x51A06698u,0x7BF4652Du,0x694A0DC1u,0x43E42686u,0x3EBE11B9u,0x14334EEEu,0x152F6314u,0x746744D1u,0x55D470C2u,0x2BC64736u})if(!natives::Find(*g_c,h))ready=false;
      if(ready){
        const auto story=client.story(now);const bool active=B(0x2BC64736u,{});
        SceneCamera sample{};
        const auto camera=menu.active()&&client.connected(now)&&story.active&&story.id==client.identity()&&active&&!client.terminal_attempt(now)?observation.camera(mission_observation().candidate(active,now)):0;
        if(camera&&B(0x46953225u,{camera})&&B(0x348D7AF5u,{camera})){
          sample.candidate=mission_observation().candidate(active,now);
          for(int i=0;i<7;++i)Wr32(Out(i),0x7fc00000u);
          N(0x60C22E93u,{camera,Out(0),Out(1),Out(2)});N(0x51A06698u,{camera,Out(3),Out(4),Out(5)});N(0x7BF4652Du,{camera,Out(6)});
          for(int i=0;i<7;++i)sample.pose[i]=Float(OutVal(i));
        }
        client.send_scene_camera(sample,now);
        auto apply=[&](uint32_t h,const SceneCamera& c){N(0x152F6314u,{h,Bits(c.pose[0]),Bits(c.pose[1]),Bits(c.pose[2])});N(0x746744D1u,{h,Bits(c.pose[3]),Bits(c.pose[4]),Bits(c.pose[5])});N(0x55D470C2u,{h,Bits(c.pose[6])});};
        scene_camera_spectator().tick(menu.active()&&client.connected(now)&&story.id&&story.id!=client.identity()&&!active&&guest_mission_gate().confirmed_guest()&&!B(IS_CHAR_IN_ANY_CAR,{g.ped}),observation.local_scene(),client.scene_camera(now),own,now,
          [&](uint32_t h){return B(0x46953225u,{h});},
          [&](const SceneCamera& c){Wr32(Out(6),0);N(0x694A0DC1u,{14,Out(6)});const auto h=OutVal(6);if(!h||!B(0x46953225u,{h}))return uint32_t(0);apply(h,c);N(0x43E42686u,{h,1});N(0x3EBE11B9u,{1,1});return h;},apply,
          [&](uint32_t h,bool restore){if(restore)N(0x3EBE11B9u,{0,0});N(0x43E42686u,{h,0});N(0x14334EEEu,{h});});
      }
    }
    static MissionCueTrace trace;
    if (mission_diagnostics_enabled()) {
      const auto event=trace.sample(client.identity(),client.story(now).id,menu.active()&&client.connected(now),[&] {
        if (!natives::Find(*g_c,mission_complete_playing_native)) return MissionCue::Unavailable;
        return B(mission_complete_playing_native,{})?MissionCue::Playing:MissionCue::Idle;
      });
      if (const char* message=mission_cue_message(event)) WarnF("LLMP story diagnostic: %s\n",message);
    }
    if(menu.active())client.send_mission_cue(mission_diagnostics_enabled()?trace.current():MissionCue::NoChange,now);
    if(menu.active()&&natives::Find(*g_c,0x2BC64736u)){const bool active=B(0x2BC64736u,{});client.send_story_sample(active,now);client.send_mission_candidate(mission_observation().candidate(active,now),now);}
    if(mission_results_enabled()){
      const bool local_active=natives::Find(*g_c,0x2BC64736u)&&B(0x2BC64736u,{});
      const auto story=client.story(now);
      auto& observation=mission_result_observation();
      mission_result_hooks_available()=true;
      observation.frame(client.identity(),story,menu.active()&&client.connected(now),local_active,now,mission_observation().candidate(local_active,now));
      if(menu.active())client.send_mission_result(observation.publication(story,now),now);
      const auto result=client.mission_result(now);
      if(draw_ready&&result.status&&result.id!=client.identity()&&!menu.open()&&!g.menu){
        rect(.29f,.08f,.42f,.035f,22,23,25,220);
        text(.30f,.088f,mission_result_label(result,czech_ui()),.26f,result.status==1?130:240,result.status==1?220:180,90);
      }
    }
    if(mission_actors_enabled()){
      const bool local_active=natives::Find(*g_c,0x2BC64736u)&&B(0x2BC64736u,{});
      const auto story=client.story(now);
      auto& observation=mission_actor_observation();
      observation.frame(client.identity(),story,menu.active()&&client.connected(now),local_active);
      if(menu.active()&&client.actors_due(now)){
        std::vector<MissionActor> actors;
        if(local_active&&story.active&&story.id==client.identity()&&!client.terminal_attempt(now)&&natives::Find(*g_c,0x590A6FF4u)&&natives::Find(*g_c,0x5FD47B45u)&&natives::Find(*g_c,0x566D04C2u)&&natives::Find(*g_c,0x6A6B4F18u)){
          const auto candidate=mission_observation().candidate(local_active,now);
          actors=observation.snapshot(candidate,[&](const MissionActorRef& ref,MissionActor& a){
            if(!B(0x590A6FF4u,{ref.blip})||N(ref.kind==ActorPed?0x5FD47B45u:0x566D04C2u,{ref.blip})!=ref.entity)return false;
            const uint32_t h=ref.entity;
            if(ref.kind==ActorPed){
              if(h==g.ped||!B(exists,{h}))return false;
              for(const auto& peer:avatars)if(peer.ped==h)return false;
              Wr32(Out(5),0);N(get_model,{h,Out(5)});a.model=OutVal(5);
              for(int i=0;i<4;i++)Wr32(Out(i),0x7fc00000u);
              N(coords,{h,Out(0),Out(1),Out(2)});N(GET_CHAR_HEADING,{h,Out(3)});
              a.pose={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3))};
              Wr32(Out(5),0);N(0x4B6C2256u,{h,Out(5)});a.health=uint16_t(std::min(OutVal(5),65535u));
              if(!B(0x6A6B4F18u,{h})){
                a.flags=ActorAlive;if(!B(IS_CHAR_IN_ANY_CAR,{h})){
                  a.flags|=ActorVisual;
                  if(mission_combat_enabled()&&natives::Find(*g_c,0x59B425DAu)&&natives::Find(*g_c,0x05801768u)&&natives::Find(*g_c,0x6045426Eu)&&natives::Find(*g_c,0x37C85316u)&&
                     B(0x05801768u,{h})&&!B(0x37C85316u,{h})){
                    Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{ref.blip,Out(5)});if(OutVal(5)==1)a.flags|=ActorCombat;
                  }
                }
              }
            }else{
              if(!car_natives||!natives::Find(*g_c,0x2AAB340Au)||!natives::Find(*g_c,0x4D417CD3u)||!B(car_exists,{h}))return false;
              for(const auto& peer:avatars)if(peer.car==h)return false;
              a.model=get_car_model(h);a.pose=car_position(h);
              Wr32(Out(5),0);N(0x4D417CD3u,{h,Out(5)});a.health=uint16_t(std::min(OutVal(5),65535u));
              if(!B(0x2AAB340Au,{h})){a.flags=ActorAlive;if(!(h==local_car&&driving(own)))a.flags|=ActorVisual;}
            }
            return true;
          });
        }
        client.send_mission_actors(actors,now);
      }
    }
    if(route_hints_enabled()){
      const bool local_active=natives::Find(*g_c,0x2BC64736u)&&B(0x2BC64736u,{});
      const auto candidate=mission_observation().candidate(local_active,now);
      const auto route=mission_route_observation().current(candidate,local_active);
      if(!menu.active()||!client.connected(now)||client.story(now).id!=client.identity())mission_route_observation().reset();
      if(menu.active()&&client.route_due(now)){
        Pose dest{};bool present=false;
        if(route&&local_active&&client.story(now).id==client.identity()&&natives::Find(*g_c,0x590A6FF4u)&&natives::Find(*g_c,0x4C1E75DBu)&&B(0x590A6FF4,{route})){
          for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);
          N(0x4C1E75DB,{route,Out(0)});dest={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};present=valid(dest);
        }
        client.send_mission_route(present,dest,now);
      }
    }
    static EnvironmentFollower environment_follower;
    if(environment_sync_enabled()){
      const auto story=client.story(now);
      bool native_ready=true;for(uint32_t h:{0x2BC64736u,0x384B3876u,0x52100540u,0x27E421EAu,0x5DE43980u,0x4ECE1AD2u,0x01399789u})if(!natives::Find(*g_c,h)){native_ready=false;break;}
      const auto access=native_ready?LLMPMiniAccess(false):MiniAccess::Unavailable;
      const bool clear_scene=native_ready&&!B(0x01399789u,{})&&!(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{}));
      const bool allowed=environment_allowed({menu.active()&&client.connected(now),access==MiniAccess::Ready,story.id&&!story.active,clear_scene,
        !menu.open()&&!g.menu&&!trainer_toggle&&g.weather<0,!mini.open()&&!f3&&!modules.race_active&&!minigame_active(),native_ready});
      if(!allowed)client.withdraw_environment(now);
      else if(client.environment_due(now)){
        Wr32(Out(0),0xffffffffu);Wr32(Out(1),0xffffffffu);Wr32(Out(2),0xffffffffu);
        N(0x384B3876u,{Out(0),Out(1)});N(0x27E421EAu,{Out(2)});const auto hour=OutVal(0),minute=OutVal(1),weather=OutVal(2);
        if(!valid_environment(hour,minute,weather)){client.withdraw_environment(now);client.send_environment(false,0,0,0,now);}
        else{
          client.send_environment(true,hour,minute,weather,now);
          const bool weather_test=environment_weather_test_enabled()&&natives::Find(*g_c,0x63737D31u)&&natives::Find(*g_c,0x3A115D9Du);
          environment_follower.tick(story.id!=client.identity(),client.environment(now),hour,minute,weather,now,weather_test,
            [&](unsigned h,unsigned m){N(0x52100540u,{h,m});},[&](unsigned w){N(0x63737D31u,{w});},[&](){N(0x3A115D9Du,{});});
        }
      }
    }
    const bool moving_traffic=moving_traffic_sync_enabled()&&natives::Find(*g_c,0x05801768u)&&natives::Find(*g_c,0x37C85316u)&&natives::Find(*g_c,0x6A6B4F18u);
    const bool parked_natives=(ambient_vehicle_sync_enabled()||moving_traffic)&&cars_ready&&natives::Find(*g_c,0x0A7E36E5u)&&natives::Find(*g_c,0x7A422E14u)&&natives::Find(*g_c,0x2AAB340Au)&&natives::Find(*g_c,0x2BC64736u);
    const auto parked_story=client.story(now);
    const bool parked_allowed=parked_natives&&menu.active()&&!B(0x2BC64736u,{});
    const bool scan_parked=ambient_vehicle_host_allowed(parked_allowed,client.identity(),parked_story);
    const bool peds_allowed=ambient_ped_sync_enabled()&&natives::Find(*g_c,0x0F4B0239u)&&natives::Find(*g_c,0x6A6B4F18u)&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&natives::Find(*g_c,0x2BC64736u)&&menu.active()&&!B(0x2BC64736u,{});
    const bool scan_peds=ambient_vehicle_host_allowed(peds_allowed,client.identity(),parked_story);
    if(!scan_peds){client.forget_local_entities(WorldPed);ambient_out.erase(std::remove_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.kind==WorldPed;}),ambient_out.end());}
    auto occupied_car=[&](uint32_t car){
      if(!B(car_exists,{car}))return true;
      Wr32(Out(6),0);N(driver,{car,Out(6)});if(OutVal(6))return true;
      for(uint32_t seat=0;seat<max_seats(car);++seat)if(!seat_free(car,seat))return true;
      return false;
    };
    if(!scan_parked){traffic_observations.clear();client.forget_local_entities(WorldVehicle);ambient_out.erase(std::remove_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.kind==WorldVehicle;}),ambient_out.end());}
    if(menu.active()&&client.waypoint_due(now)){
      Pose wp{};bool present=false;
      if(client.story(now).id==client.identity()&&natives::Find(*g_c,0x3BD729E9u)&&natives::Find(*g_c,0x590A6FF4u)&&natives::Find(*g_c,0x4C1E75DBu)){
        const uint32_t handle=N(0x3BD729E9,{8});
        if(handle&&B(0x590A6FF4,{handle})){for(int i=0;i<3;++i)Wr32(Out(i),0);N(0x4C1E75DB,{handle,Out(0)});wp={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};present=valid(wp);}
      }
      client.send_waypoint(present,wp,now);
    }
    if(menu.active()&&client.identity()){
      for(int i=0;i<3;i++)Wr32(Out(i),0);
      N(0x3B977FD4,{g.ped,Out(0),Out(1),Out(2)});
      const float vx=Float(OutVal(0)),vy=Float(OutVal(1)),vz=Float(OutVal(2));
      const float speed=std::sqrt(vx*vx+vy*vy+vz*vz);
      uint16_t state=0;if(speed>.25f)state|=1;if(speed>2.2f)state|=2;if(speed>4.f)state|=4;
      if(B(0x324D1594,{g.ped}))state|=8;
      if(B(0x3E251ADE,{g.ped}))state|=16;
      const uint32_t player=N(0x62E319C6,{});
      if(B(0x665F6BB7,{player}))state|=32;
      if(B(IS_CHAR_IN_ANY_CAR,{g.ped}))state|=64;
      if(B(0x12AE0E27,{player}))state|=128;
      Wr32(Out(5),0);N(get_model,{g.ped,Out(5)});const uint32_t player_model=OutVal(5);
      Wr32(Out(5),0);N(0x4B6C2256,{g.ped,Out(5)});const uint16_t health=uint16_t(std::min(OutVal(5),65535u));
      Wr32(Out(5),0);N(0x5AB8289F,{g.ped,Out(5)});
      WorldEntity self{};self.id=self.owner=client.identity();self.kind=WorldPlayer;self.op=WorldSpawn;self.model=avatar_preference.advertised(player_model,[&](uint32_t h){return B(IS_MODEL_IN_CDIMAGE,{h})&&B(is_ped,{h});});
      self.x=own.x;self.y=own.y;self.z=own.z;self.heading=own.h;self.vx=vx;self.vy=vy;self.vz=vz;
      self.health=health;self.state=state;self.animation=OutVal(5);
      const auto seats=driver_seats.observe(cars_ready&&driving(own)?local_car:0,own.car,
        cars_ready&&driving(own)?max_seats(local_car):0,[&](uint32_t seat){
        if(seat_free(local_car,seat))return false;
        Wr32(Out(6),0);N(0x5E756B51,{local_car,seat,Out(6)});const uint32_t occupant=OutVal(6);
        for(size_t i=0;i<avatars.size();++i){const auto& a=avatars[i];const auto& r=client.peers[i];
          if(occupant&&a.ped==occupant&&a.id&&a.id==r.id&&r.goal.owner==client.identity()&&r.goal.car==own.car&&r.goal.seat==seat+1)return false;}
        return true; // scripted/ambient occupants must never be displaced
      });
      add_driver_seat_map(self,seats);
      const bool ambient_authorized=scan_peds||scan_parked;
      if(!ambient_authorized){ambient_out.clear();client.forget_local_entities(WorldPed);last_ambient_scan={};}
      if(ambient_scan_due(ambient_authorized,last_ambient_scan,now)){
        last_ambient_scan=now;client.begin_world_scan();std::vector<WorldEntity> found;std::vector<uint32_t> scanned;
        if(scan_peds)for(int gx=-1;gx<=1;++gx)for(int gy=-1;gy<=1;++gy){
          const float cx=own.x+float(gx)*28.f,cy=own.y+float(gy)*28.f,cz=own.z;
          Wr32(Out(6),0);uint32_t candidate=0;
          if(B(0x0F4B0239,{Bits(cx),Bits(cy),Bits(cz),Bits(22.f),1,0,Out(6)}))candidate=OutVal(6);
          if(!candidate||candidate==g.ped||!B(exists,{candidate})||B(0x6A6B4F18u,{candidate})||B(IS_CHAR_IN_ANY_CAR,{candidate})||std::find(scanned.begin(),scanned.end(),candidate)!=scanned.end())continue;
          bool replica=false;for(const auto& a:avatars)if(a.ped==candidate)replica=true;
          if(ambient_peds.uses(candidate)||online_zombie_wave().owns(candidate))replica=true;
          if(replica)continue;
          for(int j=0;j<3;j++)Wr32(Out(j),0);N(coords,{candidate,Out(0),Out(1),Out(2)});
          const float px=Float(OutVal(0)),py=Float(OutVal(1)),pz=Float(OutVal(2));
          const float dx=px-own.x,dy=py-own.y,dz=pz-own.z;if(dx*dx+dy*dy+dz*dz>95.f*95.f)continue;
          Wr32(Out(5),0);N(get_model,{candidate,Out(5)});const uint32_t model=OutVal(5);if(!model)continue;
          bool already_networked=false;
          for(const auto& remote:client.world_entities)if(remote.kind==WorldPed&&remote.owner!=client.identity()&&remote.op!=WorldDespawn&&remote.model==model){
            const float ex=remote.x-px,ey=remote.y-py,ez=remote.z-pz;if(ex*ex+ey*ey+ez*ez<2.25f){already_networked=true;break;}
          }
          if(already_networked)continue;
          scanned.push_back(candidate);
          WorldEntity e{};e.id=client.track_local_entity(WorldPed,candidate);e.owner=client.identity();e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=model;
          e.x=px;e.y=py;e.z=pz;Wr32(Out(3),0);N(GET_CHAR_HEADING,{candidate,Out(3)});e.heading=Float(OutVal(3));
          for(int j=0;j<3;j++)Wr32(Out(j),0);N(0x3B977FD4,{candidate,Out(0),Out(1),Out(2)});
          e.vx=Float(OutVal(0));e.vy=Float(OutVal(1));e.vz=Float(OutVal(2));
          client.remember_local_entity(WorldPed,candidate,e);if(e.id)found.push_back(e);
        }
        if(scan_parked){
          std::vector<uint32_t> scanned_cars;
          for(int gx=-1;gx<=1;++gx)for(int gy=-1;gy<=1;++gy){
            Wr32(Out(6),0);N(0x0A7E36E5,{Bits(own.x+float(gx)*28.f),Bits(own.y+float(gy)*28.f),Bits(own.z),Bits(22.f),0,0,Out(6)});
            const uint32_t candidate=OutVal(6);
            if(!candidate||candidate==local_car||!B(car_exists,{candidate})||B(0x7A422E14,{candidate})||B(0x2AAB340A,{candidate})||parked_visuals.uses(candidate)||std::find(scanned_cars.begin(),scanned_cars.end(),candidate)!=scanned_cars.end())continue;
            bool replica=false;for(const auto& a:avatars)if(a.car==candidate)replica=true;
            if(replica)continue;
            const uint32_t model=get_car_model(candidate);if(!car_id(model))continue;
            Wr32(Out(6),0);N(driver,{candidate,Out(6)});const uint32_t traffic_driver=OutVal(6);
            bool is_moving=moving_traffic&&civilian_traffic_model(model)&&traffic_driver&&traffic_driver!=g.ped&&B(exists,{traffic_driver})&&!B(0x6A6B4F18u,{traffic_driver})&&!B(0x05801768u,{traffic_driver})&&!B(0x37C85316u,{traffic_driver});
            for(const auto& a:avatars)if(a.ped==traffic_driver)is_moving=false;
            if(is_moving)for(uint32_t seat=0;seat<max_seats(candidate);++seat)if(!seat_free(candidate,seat))is_moving=false;
            if(moving_traffic){if(!is_moving){client.retire_local_entity(WorldVehicle,candidate,found);continue;}}else if(occupied_car(candidate))continue;
            const Pose pos=car_position(candidate);
            const float dx=pos.x-own.x,dy=pos.y-own.y,dz=pos.z-own.z;if(!valid(pos)||dx*dx+dy*dy+dz*dz>95.f*95.f)continue;
            scanned_cars.push_back(candidate);
            WorldEntity e{};e.kind=WorldVehicle;e.op=WorldSpawn;e.model=model;
            e.x=pos.x;e.y=pos.y;e.z=pos.z;e.heading=pos.h;
            if(is_moving&&!traffic_observations.observe(candidate,traffic_driver,model,pos,now,e)){client.retire_local_entity(WorldVehicle,candidate,found);continue;}
            e.id=client.track_local_entity(WorldVehicle,candidate);e.owner=client.identity();
            client.remember_local_entity(WorldVehicle,candidate,e);if(e.id)found.push_back(e);
          }
        }
        auto gone=client.end_world_scan();found.insert(found.end(),gone.begin(),gone.end());ambient_out=std::move(found);
      }
      std::vector<WorldEntity> outgoing=ambient_out;if(self.model)outgoing.push_back(self);
      client.send_world(outgoing,now);
    }
    static auto last_wait=Clock::time_point{};
    if(menu.active()&&!client.connected(now)&&(last_wait==Clock::time_point{}||now-last_wait>=std::chrono::seconds(5))){last_wait=now;WarnF("LLMP: awaiting LAN server %s\n",menu.target().label().c_str());}
    bool denied=own.seat&&client.acknowledged_at>ride_since+std::chrono::milliseconds(400)&&(client.acknowledged.owner!=own.owner||client.acknowledged.seat!=own.seat);
    if(denied){Pose p=own;p.x+=2.5f;p.z+=.2f;exit_car(g.ped,p);riding=0;}
    bool connected=client.connected(now);if(connected!=last_connected){WarnF("LLMP native: %s\n",connected?"server acknowledged":"server timed out");last_connected=connected;}
    static PeerMapMarkers peer_map;
    if(blip_natives)peer_map.tick(client.peers,connected&&menu.active(),now,
      [&](const Pose& p)->uint32_t{Wr32(Out(0),0);N(0x3E7D3074,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});const uint32_t h=OutVal(0);
        if(h){N(0x3ACC1794,{h,2});N(0x6A90123D,{h,6});N(0x2ED90276,{h,0});}return h;},
      [&](uint32_t h,const Pose& p){N(0x3D91564E,{h,Bits(p.x),Bits(p.y),Bits(p.z)});},
      [&](uint32_t h){N(0x7BBF3625,{h});},
      [&](uint32_t h){return h&&B(0x590A6FF4,{h});});
    static PeerMapMarkers waypoint_marks;
    std::array<Remote,1> waypoint_peers{};const auto shared_waypoint=client.waypoint(now);
    if(shared_waypoint.present&&shared_waypoint.id!=client.identity()){waypoint_peers[0].id=shared_waypoint.id;waypoint_peers[0].goal=shared_waypoint.pose;waypoint_peers[0].seen=shared_waypoint.seen;}
    if(blip_natives)waypoint_marks.tick(waypoint_peers,connected&&menu.active()&&module_gps_allowed,now,
      [&](const Pose& p)->uint32_t{Wr32(Out(0),0);N(0x3E7D3074,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});const uint32_t h=OutVal(0);
        if(h){N(0x3ACC1794,{h,2});N(0x6A90123D,{h,8});N(0x2ED90276,{h,0});}return h;},
      [&](uint32_t h,const Pose& p){N(0x3D91564E,{h,Bits(p.x),Bits(p.y),Bits(p.z)});},
      [&](uint32_t h){N(0x7BBF3625,{h});},
      [&](uint32_t h){return h&&B(0x590A6FF4,{h});});
    static PeerMapMarkers mission_route_marks;
    std::array<Remote,1> route_peers{};const auto shared_route=client.mission_route(now);
    if(route_hints_enabled()&&shared_route.present&&shared_route.id!=client.identity()){
     route_peers[0].id=shared_route.id;route_peers[0].goal=shared_route.pose;route_peers[0].seen=shared_route.seen;
    }
    if(blip_natives)mission_route_marks.tick(route_peers,connected&&menu.active(),now,
     [&](const Pose& p)->uint32_t{Wr32(Out(0),0);N(0x3E7D3074,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});const uint32_t h=OutVal(0);if(h){N(0x3ACC1794,{h,2});N(0x2ED90276,{h,0});}return h;},
     [&](uint32_t h,const Pose& p){N(0x3D91564E,{h,Bits(p.x),Bits(p.y),Bits(p.z)});},
     [&](uint32_t h){N(0x7BBF3625,{h});},
     [&](uint32_t h){return h&&B(0x590A6FF4,{h});});
    static PeerMapMarkers objective_marks;
    const auto objective_snapshot=client.mission_actors(now);
    const bool objective_guest=mission_actors_enabled()&&menu.active()&&connected&&objective_snapshot.id&&objective_snapshot.id!=client.identity()&&natives::Find(*g_c,0x2BC64736u)&&!B(0x2BC64736u,{});
    std::vector<Remote> objective_peers;
    if(objective_guest)for(const auto& a:objective_snapshot.actors)if(a.flags&ActorAlive){
      Remote p{};p.id=(uint64_t(objective_snapshot.epoch)<<32)|a.serial;p.goal=a.pose;p.seen=objective_snapshot.seen;objective_peers.push_back(std::move(p));
    }
    if(blip_natives)objective_marks.tick(objective_peers,objective_guest,now,
     [&](const Pose& p)->uint32_t{Wr32(Out(0),0);N(0x3E7D3074,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});const uint32_t h=OutVal(0);if(h){N(0x3ACC1794,{h,2});N(0x2ED90276,{h,0});}return h;},
     [&](uint32_t h,const Pose& p){N(0x3D91564E,{h,Bits(p.x),Bits(p.y),Bits(p.z)});},
     [&](uint32_t h){N(0x7BBF3625,{h});},
     [&](uint32_t h){return h&&B(0x590A6FF4,{h});});
    auto ours=[&](const Avatar& a){if(!a.ped||a.ped==g.ped||!B(exists,{a.ped}))return false;Wr32(Out(5),0);N(get_model,{a.ped,Out(5)});return OutVal(5)==a.model;};
    auto car_ours=[&](const Avatar& a){return car_natives&&a.car&&B(car_exists,{a.car})&&get_car_model(a.car)==car_hash(a.car_kind);};
    auto release_car=[&](Avatar& a){if(car_ours(a)){
      Pose p=car_position(a.car);
      if(ped_car(g.ped)==a.car){Pose exit=p;exit.x+=2.5f;exit.z+=.2f;exit_car(g.ped,exit);}
      for(auto& q:avatars)if(ours(q)&&ped_car(q.ped)==a.car)exit_car(q.ped,p);
      if(ped_car(g.ped)!=a.car){Wr32(Out(4),a.car);N(delete_car,{Out(4)});}
      else{N(car_freeze,{a.car,0});N(car_collision,{a.car,1});N(SET_CAR_CAN_BE_DAMAGED,{a.car,1});}
    }a.car=0;a.car_kind=0;a.car_serial=0;};
    auto remove_blip=[&](Avatar& a){if(a.blip){if(blip_natives)N(0x7BBF3625,{a.blip});a.blip=0;}};
    auto remove=[&](Avatar& a){remove_blip(a);release_car(a);if(ours(a)){Wr32(Out(4),a.ped);N(erase,{Out(4)});}a={};};
    bool needs_model=false;std::array<bool,12> car_needed{};
    for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
      const auto* meta=client.world_entity(r.id);
      if(!meta||meta->kind!=WorldPlayer||meta->op==WorldDespawn){remove(a);continue;}
      const uint32_t remote_model=meta->model;
      float dx=r.goal.x-own.x,dy=r.goal.y-own.y,dz=r.goal.z-own.z;
      if(!connected||!r.id||!valid(own)||dx*dx+dy*dy+dz*dz>120.f*120.f){remove(a);continue;}
      if(a.id!=r.id)remove(a);
      if(a.ped&&a.model!=remote_model)remove(a);
      if(a.ped&&!ours(a)){remove_blip(a);release_car(a);a={};}
      const auto remote_seats=driver_seat_map(meta,r.goal,now);
      if(a.car&&(retire_vehicle_replica(cars_ready,r.goal,a.car_kind,car_ours(a))||
        (a.car_serial&&remote_seats.serial&&a.car_serial!=remote_seats.serial)))release_car(a);
      if(a.car&&remote_seats.serial)a.car_serial=remote_seats.serial;
      if(!a.ped){needs_model=true;if(!B(IS_MODEL_IN_CDIMAGE,{remote_model})||!B(is_ped,{remote_model}))continue;N(REQUEST_MODEL,{remote_model});model_requested=true;if(!B(HAS_MODEL_LOADED,{remote_model}))continue;
        Wr32(Out(4),0);N(create,{4,remote_model,Bits(r.goal.x),Bits(r.goal.y),Bits(r.goal.z),Out(4),replica_register_with_gta_network});uint32_t ped=OutVal(4);
        if(!ped||ped==g.ped||!B(exists,{ped}))continue;
        Wr32(Out(5),0);N(get_model,{ped,Out(5)});if(OutVal(5)!=remote_model)continue;
        a={r.id,ped,0,0,r.goal,now,remote_model,0,{},0,{},{}};
        N(block,{ped,1});N(freeze,{ped,0});N(collision,{ped,1});N(SET_CHAR_INVINCIBLE,{ped,1});
        WarnF("LLMP: local-only remote player ped created; GTA network registration disabled (model=%08X handle=%08X)\n",remote_model,ped);
      }
      if(!r.goal.seat||!cars_ready)
        a.seat_hold.set(false,[&](bool hold){N(freeze,{a.ped,uint32_t(hold)});});
      float dt=std::chrono::duration<float>(now-a.applied).count();a.applied=now;
      a.current=approach(a.current,r.goal,1.f-std::exp(-std::clamp(dt,0.f,.25f)*12.f));
      if(r.goal.car&&!cars_ready){
        a.motion.reset();
        if(now-a.last_task>=std::chrono::milliseconds(100)){N(0x4AB470F3,{a.ped});N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(heading,{a.ped,Bits(a.current.h)});a.last_task=now;}
        continue;
      }
      if(!r.goal.car){
        if(meta->animation!=a.weapon){
          N(0x6BA520F0,{a.ped});if(meta->animation){N(0x03E90416,{a.ped,meta->animation,9999,0});
          N(0x6CF44DD6,{a.ped,meta->animation,1});}a.weapon=meta->animation;
        }
        const auto plan=remote_motion_plan(r.goal,*meta,now,true);
        if(a.motion.due(plan.mode,now)){
          const float rad=a.current.h*3.14159265f/180.f;
          const uint32_t aimx=Bits(a.current.x+std::sin(rad)*8.f),aimy=Bits(a.current.y+std::cos(rad)*8.f),aimz=Bits(a.current.z);
          if(plan.mode==RemoteMotion::Aim)N(0x0AA202B0,{a.ped,aimx,aimy,aimz,600});
          else if(plan.mode!=RemoteMotion::Idle){
            const uint32_t movement=static_cast<uint32_t>(plan.mode);
            N(0x19591255,{a.ped,Bits(plan.target.x),Bits(plan.target.y),Bits(plan.target.z),movement,700});
          }else{
            N(0x4AB470F3,{a.ped});N(heading,{a.ped,Bits(a.current.h)});
            for(int j=0;j<3;j++)Wr32(Out(j),0);N(coords,{a.ped,Out(0),Out(1),Out(2)});
            const float ex=a.current.x-Float(OutVal(0)),ey=a.current.y-Float(OutVal(1)),ez=a.current.z-Float(OutVal(2));
            if(ex*ex+ey*ey+ez*ez>9.f)N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});
          }
        }
        if(plan.mode==RemoteMotion::Idle&&now-a.last_task>=std::chrono::milliseconds(100)){
          N(heading,{a.ped,Bits(a.current.h)});a.last_task=now;
        }
        if(meta->state&8){const float rad=a.current.h*3.14159265f/180.f;N(0x25BB7D67,{a.ped,Bits(a.current.x+std::sin(rad)*12.f),Bits(a.current.y+std::cos(rad)*12.f),Bits(a.current.z)});}
        if(meta->health)N(0x575E2880,{a.ped,meta->health});
      }
      if(r.goal.car)a.motion.reset();
      if(cars_ready&&driving(r.goal)){uint32_t hash=car_hash(r.goal.car);
        if(!a.car&&B(IS_MODEL_IN_CDIMAGE,{hash})){car_needed[r.goal.car-1]=true;car_requested[r.goal.car-1]=true;N(REQUEST_MODEL,{hash});if(B(HAS_MODEL_LOADED,{hash})){
          Wr32(Out(4),0);N(CREATE_CAR,{hash,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z),Out(4),replica_register_with_gta_network});a.car=OutVal(4);a.car_kind=r.goal.car;a.car_serial=remote_seats.serial;
          if(car_ours(a)){N(car_freeze,{a.car,1});N(car_collision,{a.car,0});N(SET_CAR_CAN_BE_DAMAGED,{a.car,0});N(freeze,{a.ped,0});N(WARP_CHAR_INTO_CAR,{a.ped,a.car});WarnF("LLMP: remote driver replica created\n");}else{a.car=0;a.car_kind=0;a.car_serial=0;}
        }}
        if(car_ours(a)){N(car_move,{a.car,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(SET_CAR_HEADING,{a.car,Bits(a.current.h)});continue;}
      }
      if(!r.goal.car){
        if(cars_ready&&ped_car(a.ped))exit_car(a.ped,a.current);
        for(int j=0;j<3;j++)Wr32(Out(j),0);N(coords,{a.ped,Out(0),Out(1),Out(2)});
        const float ex=a.current.x-Float(OutVal(0)),ey=a.current.y-Float(OutVal(1)),ez=a.current.z-Float(OutVal(2));
        if(ex*ex+ey*ey+ez*ez>36.f)N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});
      }
    }
    if(menu.active()&&tag_native&&draw_ready){
      Wr32(Out(2),0);N(0x25271044,{Out(2)});const uint32_t viewport=OutVal(2);
      for(const auto& a:avatars)if(ours(a)&&a.id){
        for(int j=0;j<3;++j)Wr32(Out(j),0);
        N(coords,{a.ped,Out(0),Out(1),Out(2)});
        const float px=Float(OutVal(0)),py=Float(OutVal(1)),pz=Float(OutVal(2));
        Wr32(Out(3),0);Wr32(Out(4),0);
        if(!B(0x287A49A5,{Bits(px),Bits(py),Bits(pz+1.35f),viewport,Out(3),Out(4)}))continue;
        const float sx=Float(OutVal(3)),sy=Float(OutVal(4));
        if(!std::isfinite(sx)||!std::isfinite(sy)||sx<.015f||sx>.985f||sy<.025f||sy>.94f)continue;
        char fallback[32]{};std::snprintf(fallback,sizeof fallback,"PLAYER %04X",unsigned(a.id&0xffffu));
      const auto nickname=client.peer_nickname(a.id);const std::string label=nickname.empty()?std::string(fallback):nickname;
      const float label_width=std::clamp(.015f+float(label.size())*.0065f,.09f,.19f);
        const float left=std::clamp(sx-label_width/2,.01f,.99f-label_width),top=std::clamp(sy-.064f,.02f,.91f);
        Rect(left,top,label_width,.027f,22,23,25,220);
        Rect(left,top,.003f,.027f,250,189,64,255);
        Text(left+.008f,top+.004f,label,.235f,245,249,255);
      }
    }
    const auto current_ped_model=[&](uint32_t h,uint32_t model){if(!h||h==g.ped||!B(exists,{h}))return false;Wr32(Out(5),0);N(get_model,{h,Out(5)});return OutVal(5)==model;};
    const bool combat_guest=objective_guest&&mission_combat_enabled()&&guest_mission_gate().confirmed_guest()&&!B(IS_CHAR_IN_ANY_CAR,{g.ped})&&
      natives::Find(*g_c,0x1DD624A0u)&&natives::Find(*g_c,0x0AB9317Bu)&&natives::Find(*g_c,0x440D0A91u)&&natives::Find(*g_c,0x6A6B4F18u);
    auto combat_snapshot=objective_snapshot;if(!combat_guest)for(auto& actor:combat_snapshot.actors)actor.flags&=uint8_t(~ActorCombat);
    objective_visuals.tick(objective_guest,combat_snapshot,own,now,
      [&](const MissionActor& a,bool& requested)->uint32_t{
        if(!B(IS_MODEL_IN_CDIMAGE,{a.model})||(a.kind==ActorPed?!B(is_ped,{a.model}):(!cars_ready||!natives::Find(*g_c,0x6EA92FD5u)||!B(0x6EA92FD5u,{a.model}))))return 0;
        N(REQUEST_MODEL,{a.model});requested=true;if(!B(HAS_MODEL_LOADED,{a.model}))return 0;
        Wr32(Out(4),0);
        if(a.kind==ActorPed){N(create,{4,a.model,Bits(a.pose.x),Bits(a.pose.y),Bits(a.pose.z),Out(4),replica_register_with_gta_network});const uint32_t h=OutVal(4);
          if(!current_ped_model(h,a.model))return 0;
          N(block,{h,1});N(freeze,{h,1});N(collision,{h,0});N(SET_CHAR_INVINCIBLE,{h,1});
          if(combat_guest&&(a.flags&ActorCombat)){N(0x575E2880u,{h,1000});N(0x440D0A91u,{h,1});N(0x0AB9317Bu,{h});N(collision,{h,1});N(SET_CHAR_INVINCIBLE,{h,0});}
          return h;
        }
        N(CREATE_CAR,{a.model,Bits(a.pose.x),Bits(a.pose.y),Bits(a.pose.z),Out(4),replica_register_with_gta_network});const uint32_t h=OutVal(4);
        if(!h||!B(car_exists,{h})||get_car_model(h)!=a.model)return 0;
        N(car_freeze,{h,1});N(car_collision,{h,0});N(SET_CAR_CAN_BE_DAMAGED,{h,0});return h;
      },
      [&](uint8_t kind,uint32_t h,uint32_t model){return kind==ActorPed?(current_ped_model(h,model)&&!B(IS_CHAR_IN_ANY_CAR,{h})):(cars_ready&&h&&B(car_exists,{h})&&get_car_model(h)==model&&!occupied_car(h));},
      [&](uint32_t h,const MissionActor& a){if(a.kind==ActorPed){N(move,{h,Bits(a.pose.x),Bits(a.pose.y),Bits(a.pose.z)});N(heading,{h,Bits(a.pose.h)});}
        else{N(car_move,{h,Bits(a.pose.x),Bits(a.pose.y),Bits(a.pose.z)});N(SET_CAR_HEADING,{h,Bits(a.pose.h)});}},
      [&](uint8_t kind,uint32_t h,uint32_t model){
        if(kind==ActorPed){if(!current_ped_model(h,model))return;if(B(IS_CHAR_IN_ANY_CAR,{h})){N(freeze,{h,0});N(collision,{h,1});N(SET_CHAR_INVINCIBLE,{h,0});return;}Wr32(Out(4),h);N(erase,{Out(4)});return;}
        if(!car_natives||!h||!B(car_exists,{h})||get_car_model(h)!=model)return;
        if(occupied_car(h)){N(car_freeze,{h,0});N(car_collision,{h,1});N(SET_CAR_CAN_BE_DAMAGED,{h,1});return;}Wr32(Out(4),h);N(delete_car,{Out(4)});
      },
      [&](uint32_t model){if(model)N(MARK_MODEL_AS_NO_LONGER_NEEDED,{model});});
    if(combat_guest)objective_visuals.inspect_combat(combat_snapshot,[&](uint32_t h,const MissionActor& a,uint16_t& baseline){
      if(!current_ped_model(h,a.model))return;
      Wr32(Out(5),0);N(0x4B6C2256u,{h,Out(5)});const uint16_t health=uint16_t(std::min(OutVal(5),65535u));
      if(!baseline){baseline=health;N(0x0AB9317Bu,{h});return;}
      if(health<baseline){
        const auto damage=observed_mission_hit(baseline,health,B(0x1DD624A0u,{h,g.ped,0}));
        if(damage)client.queue_mission_hit(a,damage,now);
        N(0x0AB9317Bu,{h});if(!B(0x6A6B4F18u,{h}))N(0x575E2880u,{h,baseline});else baseline=0;
      }
    });
    if(mission_combat_enabled()&&menu.active())client.pump_mission_hits(now,[&](const MissionHit& hit){
      const auto story=client.story(now);
      for(uint32_t hash:{0x2BC64736u,0x590A6FF4u,0x5FD47B45u,0x59B425DAu,0x05801768u,0x37C85316u,0x6A6B4F18u,0x6045426Eu})if(!natives::Find(*g_c,hash))return;
      if(story.id!=client.identity()||!story.active||story.epoch!=hit.epoch||!B(0x2BC64736u,{})||
         mission_observation().candidate(true,now)!=hit.candidate)return;
      const auto ref=mission_actor_observation().reference(hit.serial,hit.candidate);const uint32_t h=ref.entity;
      if(!h||h==g.ped||ref.kind!=ActorPed||!B(0x590A6FF4u,{ref.blip})||N(0x5FD47B45u,{ref.blip})!=h||
         !B(exists,{h})||B(0x6A6B4F18u,{h})||B(IS_CHAR_IN_ANY_CAR,{h})||!B(0x05801768u,{h})||B(0x37C85316u,{h}))return;
      for(const auto& a:avatars)if(a.ped==h)return;
      Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{ref.blip,Out(5)});if(OutVal(5)!=1)return;
      for(int i=0;i<3;i++)Wr32(Out(i),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});
      const Pose target{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
      bool hitSenderNear=false;for(const auto& r:client.peers)if(r.id==hit.sender&&now>=r.seen&&now-r.seen<std::chrono::seconds(1)&&hit_near_actor(r.goal,target)){
        const auto* meta=client.world_entity(r.id);hitSenderNear=meta&&meta->kind==WorldPlayer&&meta->health&&now>=meta->seen&&now-meta->seen<std::chrono::seconds(1)&&!(meta->state&(16|64|128));break;
      }
      if(!hitSenderNear)return;
      N(0x6045426Eu,{h,hit.damage,1});
      WarnF("LLMP: host applied bounded objective hit (%u)\n",unsigned(hit.damage));
    });
    ambient_peds.tick(ambient_vehicle_guest_allowed(peds_allowed&&connected,client.identity(),parked_story),parked_story.id,client.world_entities,now,
      [&](const WorldEntity& e)->uint32_t{
        if(!B(IS_MODEL_IN_CDIMAGE,{e.model})||!B(is_ped,{e.model}))return 0;
        const float dx=e.x-own.x,dy=e.y-own.y,dz=e.z-own.z;if(dx*dx+dy*dy+dz*dz>120.f*120.f)return 0;
        N(REQUEST_MODEL,{e.model});if(!B(HAS_MODEL_LOADED,{e.model}))return 0;
        Wr32(Out(4),0);N(create,{4,e.model,Bits(e.x),Bits(e.y),Bits(e.z),Out(4),replica_register_with_gta_network});const auto h=OutVal(4);N(MARK_MODEL_AS_NO_LONGER_NEEDED,{e.model});
        if(!current_ped_model(h,e.model))return 0;
        N(block,{h,1});N(freeze,{h,1});N(collision,{h,0});N(SET_CHAR_INVINCIBLE,{h,1});return h;
      },
      [&](uint32_t h,uint32_t model){return current_ped_model(h,model)&&!B(IS_CHAR_IN_ANY_CAR,{h});},
      [&](uint32_t h,const WorldEntity& e){N(move,{h,Bits(e.x),Bits(e.y),Bits(e.z)});N(heading,{h,Bits(e.heading)});},
      [&](uint32_t h,uint32_t model){if(current_ped_model(h,model)){if(B(IS_CHAR_IN_ANY_CAR,{h})){N(freeze,{h,0});N(collision,{h,1});N(SET_CHAR_INVINCIBLE,{h,0});return;}Wr32(Out(4),h);N(erase,{Out(4)});}});
    if(car_natives)parked_visuals.tick(ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story),parked_story.id,client.world_entities,now,
      [&](const WorldEntity& e)->uint32_t{
        if(!B(IS_MODEL_IN_CDIMAGE,{e.model}))return 0;
        if(!moving_traffic_record(e)&&!ambient_vehicle_sync_enabled())return 0;
        if(moving_traffic_record(e)){
          Wr32(Out(6),0);N(0x0A7E36E5,{Bits(e.x),Bits(e.y),Bits(e.z),Bits(8.f),0,0,Out(6)});if(OutVal(6))return 0;
        }
        N(REQUEST_MODEL,{e.model});if(!B(HAS_MODEL_LOADED,{e.model}))return 0;
        Wr32(Out(4),0);N(CREATE_CAR,{e.model,Bits(e.x),Bits(e.y),Bits(e.z),Out(4),replica_register_with_gta_network});const uint32_t h=OutVal(4);
        N(MARK_MODEL_AS_NO_LONGER_NEEDED,{e.model});
        if(!h||!B(car_exists,{h})||get_car_model(h)!=e.model)return 0;
        N(car_freeze,{h,1});N(car_collision,{h,0});N(SET_CAR_CAN_BE_DAMAGED,{h,0});return h;
      },
      [&](uint32_t h,uint32_t model){return B(car_exists,{h})&&get_car_model(h)==model&&!occupied_car(h);},
      [&](uint32_t h,const WorldEntity& e){N(car_move,{h,Bits(e.x),Bits(e.y),Bits(e.z)});N(SET_CAR_HEADING,{h,Bits(e.heading)});},
      [&](uint32_t h,uint32_t model){
        if(!B(car_exists,{h})||get_car_model(h)!=model)return;
        if(occupied_car(h)){N(car_freeze,{h,0});N(car_collision,{h,1});N(SET_CAR_CAN_BE_DAMAGED,{h,1});return;}
        Wr32(Out(4),h);N(delete_car,{Out(4)});
      });
    if(cars_ready){
      for(size_t i=0;i<avatars.size();++i){
        auto& a=avatars[i];const auto& r=client.peers[i];
        if(!a.id||a.id!=r.id||!ours(a)||!r.goal.seat)continue;
        uint32_t target=0;
        if(r.goal.owner==client.identity()&&local_car&&driving(own)&&own.car==r.goal.car)target=local_car;
        for(const auto& d:avatars)if(d.id==r.goal.owner&&car_ours(d)&&d.car_kind==r.goal.car)target=d.car;
        const auto hold=[&](bool waiting){a.seat_hold.set(waiting,[&](bool value){N(freeze,{a.ped,uint32_t(value)});});};
        uint32_t seat=r.goal.seat-1;
        if(target&&B(car_exists,{target})&&seat<max_seats(target)){
          if(seat_of(target,a.ped)==r.goal.seat){hold(false);continue;}
          if(seat_free(target,seat)){if(ped_car(a.ped))exit_car(a.ped,a.current);hold(false);N(0x172376FE,{a.ped,target,seat});continue;}
        }
        if(ped_car(a.ped))exit_car(a.ped,a.current);
        hold(true);N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});
      }
      if(Pressed(0x7B)&&connected&&!menu.open()){
        if(own.seat){Pose p=own;p.x+=2.5f;p.z+=.2f;exit_car(g.ped,p);}
        else if(!local_car)for(const auto& d:avatars)if(car_ours(d)){
          Pose p=car_position(d.car);float dx=p.x-own.x,dy=p.y-own.y,dz=p.z-own.z;
          if(dx*dx+dy*dy+dz*dz>25.f)continue;
          const auto* meta=client.world_entity(d.id);Pose remote_car{};remote_car.car=d.car_kind;
          const auto map=driver_seat_map(meta,remote_car,now);const auto story=client.story(now);
          const bool require_known=story.active&&story.id==d.id;
          bool entered=false;for(uint32_t seat=0;seat<max_seats(d.car);++seat)if(driver_seat_available(map,seat,require_known)&&seat_free(d.car,seat)){N(0x172376FE,{g.ped,d.car,seat});entered=true;break;}
          if(!entered&&require_known)WarnF("LLMP: host mission vehicle has no confirmed free passenger seat\n");
          if(entered)break;
        }
      }
    }
    for(size_t i=0;i<car_requested.size();++i)if(car_requested[i]&&!car_needed[i]){N(MARK_MODEL_AS_NO_LONGER_NEEDED,{car_hash(uint32_t(i+1))});car_requested[i]=false;}
    if(!needs_model&&model_requested){for(const auto& a:avatars)if(a.model)N(MARK_MODEL_AS_NO_LONGER_NEEDED,{a.model});model_requested=false;}
    if(!menu.active())ever_joined=false;
    // Grant scope is evaluated from current relay state at the end of the
    // gameplay frame, after replica creation/removal and any seat transfer.
    const auto trainer_now=Clock::now();
    trainer_session_rights=trainer_network_active?client.trainer_rights(trainer_now):0;
    if((trainer_session_rights&aclVehicle)&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&
       natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING))&&natives::Find(*g_c,car_exists)&&natives::Find(*g_c,driver)){
      const uint32_t current=CurrentCar();
      if(current&&current==trainer_candidate_car&&!trainer_candidate_replica&&B(car_exists,{current})&&!parked_visuals.uses(current)){
        bool replica=false;for(const auto& a:avatars)if(a.car==current)replica=true;
        Wr32(Out(5),0);N(driver,{current,Out(5)});
        if(!replica&&OutVal(5)==g.ped)trainer_local_vehicle=current;
      }
    }
}
