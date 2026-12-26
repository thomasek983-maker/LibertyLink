// SPDX-License-Identifier: GPL-3.0-only
// LLMP native-port interoperability mode. Separate from iv-coop's ENet sessions.
struct LLMPNativeConfig {std::string host;unsigned port=0;bool cars=false;bool requested=false;std::string bind,token,nickname;std::filesystem::path request;};
const LLMPNativeConfig& llmp_native_config(){
  static const LLMPNativeConfig cfg=[] {
    LLMPNativeConfig c;
    if(const char* env=std::getenv("LLMP_NATIVE_HOST");env){c.requested=true;c.host=env;c.cars=llmp_native::vehicles_enabled();c.nickname=llmp_native::configured_nickname();return c;}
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
    if(in){std::string remainder;std::getline(in,remainder);std::string name;std::getline(in,name);if(!name.empty()&&name.back()=='\r')name.pop_back();if(llmp_native::valid_nickname(name))c.nickname=name;}
    return c;
  }();return cfg;
}
const std::string& llmp_native_host(){return llmp_native_config().host;}
// Community has a separate startup context. A malformed or unavailable
// Community configuration must NEVER fall through to LAN/story/trainer.
static bool llmp_community_requested(){
  static const bool requested=std::getenv("LLCT1_MODE")!=nullptr;
  return requested;
}
// Owned by the future isolated native startup coordinator, with process
// lifetime. The current build intentionally has no setter/launch integration:
// verifying only an environment variable or an IAT redirect is not save proof.
static std::atomic<llct1::FrameBridge*> llmp_community_worker{nullptr};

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
// Trainer hotkeys belong only to a continuous foreground process window.
// Seed every edge from the physical key state on first acquisition, re-entry,
// window change or a noncontinuous game tick; never replay a held quick cheat.
struct WindowsTrainerInput {
 using Clock=llmp_native::Clock;
 llmp_native::TrainerKeyFrame frame;
 llmp_native::MenuKeyEdges edges;
 uintptr_t window=0;
 Clock::time_point previous{};
 bool reset=true;
 template<class Physical> void sample(Clock::time_point now,uintptr_t focused,Physical physical){
  const bool continuous=focused&&window==focused&&previous!=Clock::time_point{}&&now>=previous&&now-previous<=std::chrono::milliseconds(500);
  reset=!continuous;
  window=focused;previous=now;
  frame.sample([&](int vk){const bool hit=edges.pressed(vk,physical(vk));return continuous&&hit;});
 }
 void invalidate(){window=0;previous={};reset=true;frame.hit.fill(false);}
};
// A Win32 cursor is not proof of a native GTA HUD pointer. The pinned engine
// only exposes relative mouse inputs and unscoped SET_PLAYER_CONTROL shared
// with story/minigames; no exclusive input owner or absolute HUD transform.
// No mouse events are sampled, captured, injected, or dispatched here.
static uintptr_t LLMPTrainerFocusedWindow(){
 HWND foreground=GetForegroundWindow();DWORD pid=0;
 if(!foreground||!GetWindowThreadProcessId(foreground,&pid)||pid!=GetCurrentProcessId())return 0;
 return reinterpret_cast<uintptr_t>(foreground);
}
// Windows trainer. It deliberately uses GTA IV's script HUD natives on the
// existing WAIT/game thread; no second D3D9 hook is installed.
struct WindowsTrainer {
 using Clock=llmp_native::Clock;
 enum Page {Home,Player,Wanted,Vehicles,VehicleOptions,Weapons,World,Chaos,Avatars};
 enum Action {OpenPage=1,Back,God,NeverWanted,NeverTired,Heal,Cash100k,Cash1m,Teleport,
              WantedChange,WantedMax,WantedClear,Spawn,FixCar,CarGod,Boost,Flip,Colour,
              ExplodeCar,GiveAll,GiveWeapon,TimeChange,WeatherChange,SlowMo,EmptyStreets,
              PedsFlee,MoonGravity,Windscreen,Launch,ExplosionFront,StarsGod,ChooseAvatar,StopVehicle,Unarmed,Noon,Midnight,NormalTime};
 struct Row {std::string title,detail;int action=0,arg=0,extra=0;std::string model;};
 struct Weapon {const char* name;uint32_t id,ammo;};
 bool shown=false,god=false,never_wanted=false,never_tired=false,car_god=false;
 bool slow_mo=false,no_traffic=false,peds_flee=false,low_gravity=false,windscreen=false;
 bool was_connected=false;
 uint32_t protected_car=0,protected_car_model=0,protected_ped=0,windscreen_ped=0;
 int weather=-1;
 Page page=Home;
 size_t cursor=0;
 std::array<size_t,Avatars+1> first_rows{};
 std::vector<Page> stack{Home};
 float animation=0.f;
 Clock::time_point last_frame{};
 std::string loading,notice;
 uint32_t loading_model=0,loading_frames=0;
 void suspend_ui(){shown=false;animation=0;page=Home;cursor=0;first_rows.fill(0);stack={Home};last_frame={};}

 static uint32_t model_hash(std::string_view value){
  uint32_t h=0;for(char ch:value){h+=uint8_t(ch>='A'&&ch<='Z'?ch+32:ch);h+=h<<10;h^=h>>6;}
  h+=h<<3;h^=h>>11;h+=h<<15;return h;
 }
 static uint32_t current_car(n::Ped ped){
  if(!ped||!n::IsCharInAnyCar(ped))return 0;
  return n::StoreCarCharIsInNoSave(ped);
 }
 static uint32_t wanted_level(uint32_t player){
  uint32_t level=0;n::invoke(0x12AA6D71,player,&level);return level;
 }
 void clear_god(){
  if(protected_ped&&n::handler(0x46531797u)&&n::DoesCharExist(protected_ped)){
   n::invoke(0x2A58578B,protected_ped,false);
   n::invoke(0x76F25B4B,protected_ped,false,false,false,false,false);
  }
  protected_ped=0;
 }
 void set_god(n::Ped ped,bool on){
  god=on;
  if(!on||protected_ped!=ped)clear_god();
  if(!on||!ped)return;
  protected_ped=ped;n::invoke(0x2A58578B,ped,true);
  n::invoke(0x76F25B4B,ped,true,true,true,true,true);
 }
 void set_wanted(uint32_t player,uint32_t level){
  n::invoke(0x205622AC,player);
  if(level){n::invoke(0x60C80EC9,player,level);n::invoke(0x705A6ED9,player);}
 }
 void set_never_wanted(uint32_t player,bool on){
  never_wanted=on;n::invoke(0x5D622498,on?0u:6u);n::invoke(0x619D51D3,player,on);
  if(on)n::invoke(0x205622AC,player);
 }
 static uint32_t trainer_vehicle_model(uint32_t car){
  return car&&n::handler(0x67A42263u)&&n::handler(0x5FF84497u)&&n::DoesVehicleExist(car)?n::GetCarModel(car):0;
 }
 void clear_car_god(){
  if(protected_car&&protected_car_model&&trainer_vehicle_model(protected_car)==protected_car_model){
   n::invoke(0x137C35BA,protected_car,false,false,false,false,false);
   n::invoke(0x394E733E,protected_car,true);n::invoke(0x4727446B,protected_car,true);
  }
  protected_car=protected_car_model=0;
 }
 void set_car_god(uint32_t car,bool on){
  if(!on||protected_car!=car)clear_car_god();
  if(!on)return;
  const auto model=trainer_vehicle_model(car);if(!model)return;
  protected_car=car;protected_car_model=model;
  n::invoke(0x137C35BA,car,true,true,true,true,true);
  n::invoke(0x394E733E,car,false);n::invoke(0x4727446B,car,false);
 }
 void clear_windscreen(){
  if(windscreen_ped&&n::handler(0x46531797u)&&n::DoesCharExist(windscreen_ped))n::invoke(0x6FC75ABD,windscreen_ped,false);
  windscreen_ped=0;
 }
 void set_windscreen(n::Ped ped,bool on){
  windscreen=on;if(!on||windscreen_ped!=ped)clear_windscreen();
  if(on&&ped){windscreen_ped=ped;n::invoke(0x6FC75ABD,ped,true);}
 }
 static bool local_free_roam(n::Ped ped){
  for(uint32_t h:{0x2BC64736u,0x46531797u,0x6A6B4F18u,0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u})if(!n::handler(h))return false;
  return ped&&n::DoesCharExist(ped)&&!n::IsCharDead(ped)&&!n::invoke<bool>(0x2BC64736u)&&!n::invoke<bool>(0x59EE3A11u)&&
      !(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u));
 }
 static uint32_t owned_vehicle(n::Ped ped){
  using namespace llmp_native;
  if(!trainer_local_vehicle||!ped)return 0;
  for(uint32_t h:{0x71184DA3u,0x21CC647Fu,0x67A42263u,0x22457083u})if(!n::handler(h))return 0;
  const uint32_t car=current_car(ped);
  return car==trainer_local_vehicle&&n::DoesVehicleExist(car)&&trainer_vehicle_matches(trainer_local_vehicle,car,ped,n::GetDriverOfCar(car),true)?car:0;
 }
 static llmp_native::TrainerPermissionKind permission(int action){
  using Kind=llmp_native::TrainerPermissionKind;
  switch(action){case Heal:return Kind::Heal;case FixCar:case StopVehicle:return Kind::Vehicle;case Unarmed:return Kind::Unarmed;case ChooseAvatar:return Kind::Cosmetic;default:return Kind::OfflineOnly;}
 }
 static bool allowed(int action,bool connected,n::Ped ped){
  using namespace llmp_native;
  if(!connected||action==OpenPage||action==Back||action==ChooseAvatar)return true;
  const auto kind=permission(action);
  if(kind==TrainerPermissionKind::OfflineOnly)return false;
  return trainer_permission_allowed(true,trainer_session_rights,kind,local_free_roam(ped),kind!=TrainerPermissionKind::Vehicle||owned_vehicle(ped)!=0);
 }
 static const char* permission_notice(){return llmp_native::czech_ui()?"Nutne povoleni hostitele a volna hra":"Host permission or free roam required";}

 void heal(n::Ped ped){n::invoke(0x575E2880,ped,200);n::invoke(0x1C623537,ped,100);notice="Health and armour restored";}
 void fix_car(n::Ped ped){
  const uint32_t car=current_car(ped);if(!car){notice="Get into a vehicle first";return;}
  n::invoke(0x3D562F78,car);n::invoke(0x02A57428,car,0.f);notice="Vehicle repaired";
 }
 void teleport(n::Ped ped){
  const uint32_t blip=n::invoke<uint32_t>(0x3BD729E9,8);
  if(!blip||!n::invoke<bool>(0x590A6FF4,blip)){notice="Place a waypoint on the map first";return;}
  n::Vector3 p{};n::invoke(0x4C1E75DB,blip,&p);p.z+=1.5f;
  const uint32_t car=current_car(ped);
  if(car)n::invoke(0x567B6C56,car,p.x,p.y,p.z);
  else n::invoke(0x689D0F5F,ped,p.x,p.y,p.z);
  notice="Teleported to waypoint";
 }
 void request_spawn(const std::string& model){
  if(loading_model){notice="A vehicle is already loading";return;}
  const uint32_t hash=model_hash(model);
  if(!n::IsModelInCdimage(hash)){notice="Vehicle model is unavailable";return;}
  loading=model;loading_model=hash;loading_frames=0;n::RequestModel(hash);
  notice="Loading "+model+"...";
 }
 void spawn_tick(n::Ped ped){
  if(!loading_model||!ped)return;
  n::RequestModel(loading_model);
  if(!n::HasModelLoaded(loading_model)){
   if(++loading_frames>600){notice="Vehicle loading timed out";loading.clear();loading_model=loading_frames=0;}
   return;
  }
  const bool heli=n::invoke<bool>(0x62EA75E0,loading_model);
  float x=0,y=0,z=0;n::invoke(0x737F24F9,ped,0.f,heli?9.f:5.f,0.f,&x,&y,&z);
  const float heading=n::GetCharHeading(ped);
  const uint32_t car=n::CreateCar(loading_model,{x,y,z});
  if(car){
   n::invoke(0x75E40528,car,heading);
   if(!heli)n::invoke(0x0E717E98,car);
   n::WarpCharIntoCar(ped,car);
   if(heli)n::invoke(0x557C3641,car);
   if(car_god)set_car_god(car,true);
   uint32_t released=car;n::invoke(0x20C76FD1,&released);
   notice="Spawned "+loading;
  }else notice="Could not spawn "+loading;
  n::MarkModelAsNoLongerNeeded(loading_model);loading.clear();loading_model=loading_frames=0;
 }
 void reset_for_multiplayer(n::Ped ped,uint32_t player){
  if(god||protected_ped)set_god(ped,false);
  if(never_wanted)set_never_wanted(player,false);
  if(never_tired)n::invoke(0x0DDC19F4,player,false);
  clear_car_god();
  if(slow_mo)n::invoke(0x24D467CC,1.f);
  if(no_traffic){n::invoke(0x0AA73A12,1.f);n::invoke(0x540F2DF7,1.f);}
  if(peds_flee)n::invoke(0x110957EF,player,false);
  if(low_gravity)n::invoke(0x3CDA1A07,false);
  clear_windscreen();
  if(weather>=0)n::invoke(0x3A115D9D);
  god=never_wanted=never_tired=car_god=slow_mo=no_traffic=peds_flee=low_gravity=windscreen=false;
  if(loading_model)n::MarkModelAsNoLongerNeeded(loading_model);
  weather=-1;loading.clear();loading_model=loading_frames=0;notice="Trainer effects reset for co-op";
 }
 std::vector<Row> rows(n::Ped ped,uint32_t player){
  std::vector<Row> r;
  switch(page){
   case Home:
    r={{"Player","Health, armour and character options",OpenPage,Player},
       {"Avatar","Appearance for other players",OpenPage,Avatars},
       {"Wanted level","Police attention and stars",OpenPage,Wanted},
       {"Spawn vehicle","Cars, bikes, emergency and aircraft",OpenPage,Vehicles},
       {"My vehicle","Repair, boost and protection",OpenPage,VehicleOptions},
       {"Weapons","Give individual weapons or the full set",OpenPage,Weapons},
       {"World","Time, weather and traffic",OpenPage,World},
       {"Chaos","Gravity, pedestrians and explosions",OpenPage,Chaos}};
    break;
   case Player:
    r={{"God mode",god?"ON":"OFF",God},{"Never wanted",never_wanted?"ON":"OFF",NeverWanted},
       {"Never tired",never_tired?"ON":"OFF",NeverTired},{"Heal + full armour","Restore health and armour",Heal},
       {"Add $100,000","Increase story cash",Cash100k},{"Add $1,000,000","Increase story cash",Cash1m},
       {"Teleport to map marker","Use the waypoint on the map",Teleport},{"Back","Trainer home",Back}};
    break;
   case Avatars:{
    for(size_t i=0;i<std::size(llmp_native::avatar_choices);++i)r.push_back({llmp_native::avatar_choices[i].label,llmp_native::avatar_preference.selected==i?"Selected":"Appearance for other players",ChooseAvatar,int(i)});
    r.push_back({"Back","Trainer home",Back});break;
   }
   case Wanted:{
    const auto level=wanted_level(player);
    r={{"Wanted level","< "+std::to_string(level)+" >",WantedChange,int(level)},
       {"Maximum wanted","Set six stars",WantedMax},{"Clear wanted","Remove all stars",WantedClear},
       {"Never wanted",never_wanted?"ON":"OFF",NeverWanted},{"Back","Trainer home",Back}};
    break;
   }
   case Vehicles:{
    static const char* models[]={"infernus","turismo","comet","banshee","sultanrs","police","noose",
      "ambulance","firetruk","nrg900","sanchez","maverick","annihilator","dinghy","patriot","taxi"};
    for(const char* m:models)r.push_back({m,"Spawn and enter",Spawn,0,0,m});
    r.push_back({"Back","Trainer home",Back});break;
   }
   case VehicleOptions:{
    const uint32_t car=current_car(ped);
    r={{"Fix + clean",car?"Repair current vehicle":"Not in a vehicle",FixCar},
       {"Indestructible",car_god?"ON":"OFF",CarGod},
       {"Boost","Add forward speed",Boost},{"Flip upright","Put the vehicle on its wheels",Flip},
       {"Random colour","Change primary and secondary paint",Colour},
       {"Stop vehicle","Set vehicle speed to zero",StopVehicle},{"Explode it","Destroy current vehicle",ExplodeCar},{"Back","Trainer home",Back}};
    break;
   }
   case Weapons:{
    r.push_back({"Give ALL weapons","Full weapon set and ammunition",GiveAll});
    r.push_back({"Equip unarmed","Keep inventory, put weapon away",Unarmed});
    static const Weapon weapons[]={{"Baseball bat",1,1},{"Knife",3,1},{"Grenades",4,25},
      {"Molotovs",5,25},{"Pistol",7,500},{"Desert Eagle",9,500},{"Pump shotgun",10,250},
      {"Combat shotgun",11,250},{"Micro SMG",12,1000},{"SMG",13,1000},{"AK-47",14,1000},
      {"M4",15,1000},{"Combat sniper",16,200},{"Sniper rifle",17,200},{"Rocket launcher",18,50}};
    for(const auto& w:weapons)r.push_back({w.name,std::to_string(w.ammo)+" rounds",GiveWeapon,int(w.id),int(w.ammo)});
    r.push_back({"Back","Trainer home",Back});break;
   }
   case World:{
    uint32_t hour=12,minute=0;n::invoke(0x384B3876,&hour,&minute);
    static const char* weather_names[]={"Extra sunny","Sunny","Sunny & windy","Cloudy","Rain","Drizzle","Fog","Thunderstorm","Extra sunny 2","Sunny & windy 2"};
    const std::string weather_label=weather<0?"Normal":weather_names[std::clamp(weather,0,9)];
    r={{"Time","< "+std::to_string(hour%24)+":00 >",TimeChange,int(hour%24)},
       {"Weather","< "+weather_label+" >",WeatherChange,weather},
       {"Set noon","12:00",Noon},{"Set midnight","00:00",Midnight},{"Set normal time","1x",NormalTime},{"Slow motion",slow_mo?"ON":"OFF",SlowMo},{"Empty streets",no_traffic?"ON":"OFF",EmptyStreets},
       {"Back","Trainer home",Back}};
    break;
   }
   case Chaos:
    r={{"Everyone runs from you",peds_flee?"ON":"OFF",PedsFlee},
       {"Moon gravity",low_gravity?"ON":"OFF",MoonGravity},
       {"Fly through windscreen",windscreen?"ON":"OFF",Windscreen},
       {"Launch me into the sky","On foot only",Launch},
       {"Explosion in front","Create an explosion",ExplosionFront},
       {"6 stars + god mode","Maximum wanted and invincibility",StarsGod},
       {"Back","Trainer home",Back}};
    break;
  }
  return r;
 }
 void act(const Row& row,int dir,n::Ped ped,uint32_t player,bool connected){
  if(row.action==Back){if(stack.size()>1)stack.pop_back();page=stack.back();cursor=0;return;}
  if(row.action==OpenPage){page=Page(row.arg);stack.push_back(page);cursor=0;return;}
  if(row.action==ChooseAvatar){if(dir==0&&llmp_native::avatar_preference.choose(size_t(row.arg)))notice="Avatar selected for peers";return;}
  if(connected){
   if(dir!=0)return; // Host-granted effects are explicit one-shot Enter actions.
   if(!allowed(row.action,true,ped)){notice=permission_notice();return;}
   switch(row.action){
    case Heal:
     if(!n::handler(0x575E2880u)||!n::handler(0x1C623537u)){notice=permission_notice();return;}
     heal(ped);return;
    case FixCar:{
     const uint32_t own=owned_vehicle(ped);
     if(!own||!n::handler(0x3D562F78u)||!n::handler(0x02A57428u)){notice=permission_notice();return;}
     n::invoke(0x3D562F78,own);n::invoke(0x02A57428,own,0.f);notice="Vehicle repaired";return;
    }
    case StopVehicle:{
     const uint32_t own=owned_vehicle(ped);
     if(!own||!n::handler(0x65BB0060u)){notice=permission_notice();return;}
     n::invoke(0x65BB0060,own,0.f);return;
    }
    case Unarmed:
     if(n::handler(0x6CF44DD6u))n::invoke(0x6CF44DD6,ped,0u,true);
     return;
    default:notice=permission_notice();return;
   }
  }
  if(row.action>=StopVehicle&&(!n::handler(0x2BC64736u)||n::invoke<bool>(0x2BC64736u))){notice="Offline free roam only";return;}
  const uint32_t car=current_car(ped);
  switch(row.action){
   case God:set_god(ped,!god);break;
   case NeverWanted:set_never_wanted(player,!never_wanted);break;
   case NeverTired:never_tired=!never_tired;n::invoke(0x0DDC19F4,player,never_tired);break;
   case Heal:heal(ped);break;
   case Cash100k:n::invoke(0x537379A8,player,100000);notice="Added $100,000";break;
   case Cash1m:n::invoke(0x537379A8,player,1000000);notice="Added $1,000,000";break;
   case Teleport:teleport(ped);break;
   case WantedChange:{const int next=std::clamp(row.arg+(dir==0?1:dir),0,6);set_wanted(player,uint32_t(next));notice="Wanted level: "+std::to_string(next);break;}
   case WantedMax:set_wanted(player,6);notice="Six stars";break;
   case WantedClear:set_wanted(player,0);notice="Wanted level cleared";break;
   case Spawn:request_spawn(row.model);break;
   case FixCar:fix_car(ped);break;
   case CarGod:car_god=!car_god;if(!car_god)clear_car_god();else if(car)set_car_god(car,true);notice=car_god?"Vehicle protection ON":"Vehicle protection OFF";break;
   case Boost:if(car){float speed=0;n::invoke(0x16DD2D00,car,&speed);n::invoke(0x65BB0060,car,speed+30.f);notice="Vehicle boosted";}else notice="Get into a vehicle first";break;
   case Flip:if(car){n::invoke(0x0E717E98,car);notice="Vehicle flipped upright";}else notice="Get into a vehicle first";break;
   case Colour:if(car){n::invoke(0x06441EAF,car,uint32_t(std::rand()%134),uint32_t(std::rand()%134));notice="Vehicle colour changed";}else notice="Get into a vehicle first";break;
   case ExplodeCar:if(car){n::invoke(0x505518A2,car,true,false);notice="Vehicle destroyed";}else notice="Get into a vehicle first";break;
   case GiveAll:{static const Weapon weapons[]={{"Bat",1,1},{"Knife",3,1},{"Grenades",4,25},{"Molotovs",5,25},{"Pistol",7,500},{"Deagle",9,500},{"Shotgun",10,250},{"Combat shotgun",11,250},{"Micro SMG",12,1000},{"SMG",13,1000},{"AK",14,1000},{"M4",15,1000},{"Combat sniper",16,200},{"Sniper",17,200},{"RPG",18,50}};for(const auto& w:weapons)n::invoke(0x03E90416,ped,w.id,w.ammo,false);notice="All weapons granted";break;}
   case GiveWeapon:n::invoke(0x03E90416,ped,uint32_t(row.arg),uint32_t(row.extra),false);notice=row.title+" granted";break;
   case TimeChange:{uint32_t hour=12,minute=0;n::invoke(0x384B3876,&hour,&minute);const int h=(int(hour%24)+(dir==0?1:dir)+24)%24;n::invoke(0x52100540,uint32_t(h),0);notice="Time set to "+std::to_string(h)+":00";break;}
   case WeatherChange:weather+=dir==0?1:dir;if(weather>9)weather=-1;if(weather<-1)weather=9;if(weather<0)n::invoke(0x3A115D9D);else n::invoke(0x63737D31,uint32_t(weather));notice=weather<0?"Weather: normal":"Weather: "+std::to_string(weather);break;
   case SlowMo:slow_mo=!slow_mo;n::invoke(0x24D467CC,slow_mo?.35f:1.f);notice=slow_mo?"Slow motion ON":"Slow motion OFF";break;
   case EmptyStreets:no_traffic=!no_traffic;n::invoke(0x0AA73A12,no_traffic?0.f:1.f);n::invoke(0x540F2DF7,no_traffic?0.f:1.f);notice=no_traffic?"Traffic reduced":"Traffic restored";break;
   case PedsFlee:peds_flee=!peds_flee;n::invoke(0x110957EF,player,peds_flee);notice=peds_flee?"Pedestrians flee":"Pedestrians normal";break;
   case MoonGravity:low_gravity=!low_gravity;n::invoke(0x3CDA1A07,low_gravity);notice=low_gravity?"Moon gravity ON":"Moon gravity OFF";break;
   case Windscreen:set_windscreen(ped,!windscreen);notice=windscreen?"Windscreen ejection ON":"Windscreen ejection OFF";break;
   case Launch:if(!car){n::invoke(0x07C76803,ped,0.f,0.f,40.f);notice="Launched";}else notice="Exit the vehicle first";break;
   case ExplosionFront:{float x=0,y=0,z=0;n::invoke(0x737F24F9,ped,0.f,10.f,0.f,&x,&y,&z);n::invoke(0x32DA5E3A,x,y,z,0,6.f,true,false,1.f);notice="Explosion created";break;}
   case StarsGod:set_god(ped,true);set_wanted(player,6);notice="God mode + six stars";break;
   case StopVehicle:if(car)n::invoke(0x65BB0060,car,0.f);break;
   case Unarmed:n::invoke(0x6CF44DD6,ped,0u,true);break;
   case Noon:n::invoke(0x52100540,12u,0u);break;
   case Midnight:n::invoke(0x52100540,0u,0u);break;
   case NormalTime:slow_mo=false;n::invoke(0x24D467CC,1.f);break;
  }
 }
 void update_session(llmp_native::Client& client,llmp_native::Menu& multiplayer,n::Ped ped,uint32_t player,Clock::time_point now){
  const bool connected=client.connected(now)||multiplayer.active();
  llmp_native::trainer_session_rights=connected?client.trainer_rights(now):0;
  if(connected&&!was_connected)reset_for_multiplayer(ped,player);
  was_connected=connected;
 }
 template<class Key,class Rect,class Text>
 void frame(llmp_native::Client& client,llmp_native::Menu& multiplayer,n::Ped ped,uint32_t player,
            Clock::time_point now,Key key,Rect rect,Text text){
  const bool f4=key(0x73);
  if(f4){if(multiplayer.open())multiplayer.toggle();shown=!shown;page=Home;stack={Home};cursor=0;first_rows.fill(0);}
  if(multiplayer.open()&&shown)suspend_ui();
  const bool connected=client.connected(now)||multiplayer.active();
  if(!shown&&!multiplayer.open()&&!f4){
   if(!connected){
    if(key(0x74))set_god(ped,!god);
    if(key(0x75))set_wanted(player,std::min(wanted_level(player)+1,6u));
    if(key(0x76))set_wanted(player,0);
    static const char* quick[]={"infernus","turismo","comet","sultanrs","banshee","nrg900","maverick","police","bus"};
    static size_t quick_index=0;
    if(key(0x77)){request_spawn(quick[quick_index]);quick_index=(quick_index+1)%(sizeof quick/sizeof quick[0]);}
    if(key(0x78)){heal(ped);fix_car(ped);}
   }
  }
  if(!connected)spawn_tick(ped);
  if(god&&!connected)set_god(ped,true);
  if(never_wanted&&!connected&&wanted_level(player))n::invoke(0x205622AC,player);
  if(never_tired&&!connected)n::invoke(0x0DDC19F4,player,true);
  if(windscreen&&!connected)set_windscreen(ped,true);
  if(car_god&&!connected){if(const auto car=current_car(ped))set_car_god(car,true);else clear_car_god();}
  if(no_traffic&&!connected){n::invoke(0x0AA73A12,0.f);n::invoke(0x540F2DF7,0.f);}
  float dt=.016f;if(last_frame!=Clock::time_point{})dt=std::clamp(std::chrono::duration<float>(now-last_frame).count(),0.f,.10f);
  last_frame=now;animation+=( (shown?1.f:0.f)-animation )*(1.f-std::exp(-dt*14.f));
  if(!shown&&animation<.004f){animation=0;return;}
  if(shown){
   const bool up=!f4&&key(0x26),down=!f4&&key(0x28),left=!f4&&key(0x25),right=!f4&&key(0x27),enter=!f4&&key(0x0d),back=!f4&&key(0x08);
   auto items=rows(ped,player);if(items.empty())return;cursor=std::min(cursor,items.size()-1);
   if(up)cursor=(cursor+items.size()-1)%items.size();
   if(down)cursor=(cursor+1)%items.size();
   if(back){if(stack.size()>1){stack.pop_back();page=stack.back();cursor=0;}else shown=false;}
   else if(enter||left||right){const Row selected=items[cursor];const int dir=left?-1:right?1:0;act(selected,dir,ped,player,connected);}
   items=rows(ped,player);if(!items.empty())cursor=std::min(cursor,items.size()-1);
   using namespace llmp_native;
   const auto layout=TrainerUiLayout::make(items.size(),cursor,first_rows[size_t(page)],animation);
   first_rows[size_t(page)]=layout.first;
   std::vector<TrainerUiRow> presentation;presentation.reserve(items.size());
   for(const auto& item:items){
    const bool locked=connected&&!allowed(item.action,true,ped);
    presentation.push_back({item.title,locked?permission_notice():item.detail,locked});
   }
   const char* page_name=page==Home?"TRAINER HOME":page==Player?"PLAYER":page==Wanted?"WANTED LEVEL":page==Vehicles?"SPAWN VEHICLE":page==VehicleOptions?"MY VEHICLE":page==Weapons?"WEAPONS":page==World?"WORLD":page==Avatars?"AVATAR":"CHAOS";
   std::string mode=connected?(trainer_session_rights?(czech_ui()?"PRAVA HOSTITELE":"HOST PERMISSIONS"):(czech_ui()?"POUZE AVATAR":"AVATAR ONLY")):(czech_ui()?"LOKALNI CHEATY":"LOCAL CHEATS");
   TrainerUi::draw(rect,text,layout,page_name,mode,notice,presentation,cursor,shown,false);
  }else if(animation>0.f){
   llmp_native::TrainerUi::draw(rect,text,llmp_native::TrainerUiLayout::make(0,0,0,animation),"","","",{},0,false,false);
  }
 }
};

static llmp_native::MiniAccess LLMPMiniAccess(bool network_active,n::Ped me){
 using namespace llmp_native;
 if(network_active)return MiniAccess::Network;
 for(uint32_t h:{0x46531797u,0x6A6B4F18u,0x2BC64736u,0x028227F7u,0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u,0x71184DA3u})
  if(!n::handler(h))return MiniAccess::Unavailable;
 if(!me||!n::DoesCharExist(me)||n::IsCharDead(me)||n::invoke<bool>(0x59EE3A11u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u)))return MiniAccess::Unavailable;
 if(n::invoke<bool>(0x2BC64736u))return MiniAccess::Story;
 uint32_t interior=0xffffffffu;n::invoke(0x028227F7u,me,&interior);
 return interior==0?MiniAccess::Ready:MiniAccess::Indoor;
}

// Local-only survival mode, independent of the LLN3 replica pipeline.
static void LLMPRaceMarkerFrame(const llmp_native::ModuleState& state,bool allowed,llmp_native::Clock::time_point now){
 using namespace llmp_native;
 auto& marker=online_race_marker();
 if(!marker.engaged()&&(!allowed||!state.race_active||state.point_kind!=1)){race_marker_reset_requested=false;return;}
 for(uint32_t h:{0x3E7D3074u,0x3D91564Eu,0x590A6FF4u,0x7BBF3625u,0x3ACC1794u,0x2ED90276u,0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u})
  if(!n::handler(h)){race_marker_reset_requested=true;return;}
 if(n::invoke<bool>(0x59EE3A11u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))){race_marker_reset_requested=true;return;}
 auto exists=[](uint32_t h){return h&&n::invoke<bool>(0x590A6FF4u,h);};
 auto remove=[](uint32_t h){n::invoke(0x7BBF3625u,h);};
 if(race_marker_reset_requested){marker.clear(remove,exists);race_marker_reset_requested=false;}
 marker.tick(allowed,state,now,
  [](ModulePoint p)->uint32_t{int h=0;n::invoke(0x3E7D3074u,p.x,p.y,p.z,&h);if(h<=0)return 0;
   n::invoke(0x3ACC1794u,h,2);n::invoke(0x2ED90276u,h,false);if(n::handler(0x1D8800E3u))n::invoke(0x1D8800E3u,h,5);return uint32_t(h);},
  [](uint32_t h,ModulePoint p){n::invoke(0x3D91564Eu,h,p.x,p.y,p.z);},remove,exists);
}

static void LLMPZombieFrame(bool network_active,n::Ped me,llmp_native::Clock::time_point now,llmp_native::Client* net=nullptr){
 using namespace llmp_native;
 static ZombieMode mode;auto& wave=online_zombie_wave();const auto state=net?net->modules(now):ModuleState{};const auto self=net?net->identity():0;const bool preview=state.zombie_active&&state.host==self&&self;
 auto send=[&](ModuleCommand cmd,uint8_t count){return net&&net->send_module(cmd,Clock::now(),0,count);};
 if(!mode.has_work())zombie_mode_reset_pending=false;
 if(!zombie_mode_on()&&!mode.has_work()&&!checkpoint_rush().running()&&!preview&&!wave.has_work())return;
 for(uint32_t h:{0x46531797u,0x0A3D60CEu,0x6A6B4F18u,0x2B5C06E6u,0x771C2838u,0x0E2438E5u,0x502B5185u,0x4E61480Au,0x00FA0E33u,0x5D877285u,0x4A673763u,0x0E3B49BFu,0x76247429u,0x6BA520F0u,0x575E2880u,0x1F157FD3u,0x2BC64736u,0x028227F7u,0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u,0x71184DA3u}){
  if(!n::handler(h)){suspend_minigames();if(preview)send(ModuleCommand::StopRace,0);return;}
 }
 if(n::invoke<bool>(0x59EE3A11u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))){suspend_minigames();if(preview)send(ModuleCommand::StopRace,0);return;}
 auto position=[](uint32_t ped){const auto p=n::GetCharCoordinates(ped);return Pose{p.x,p.y,p.z,0};};
 ZombieOps ops{
  [](uint32_t ped){return ped&&n::DoesCharExist(ped);},
  [](uint32_t ped){return n::GetCharModel(ped);},
  [](uint32_t ped){return n::IsCharDead(ped);},
  position,
  [](uint32_t model){return n::IsModelInCdimage(model)&&n::IsThisModelAPed(model);},
  [](uint32_t model){n::RequestModel(model);},
  [](uint32_t model){return n::HasModelLoaded(model);},
  [](uint32_t model){n::MarkModelAsNoLongerNeeded(model);},
  [](Pose p,Pose& out){float x=0,y=0,z=0;
   if(!n::invoke<bool>(0x5D877285u,p.x,p.y,p.z,true,&x,&y,&z))return false;
   out={x,y,z,0};return true;
  },
  [](uint32_t model,Pose p){n::Ped ped=0;n::invoke(0x4A673763u,n::kPedTypeCivMale,model,p.x,p.y,p.z,&ped,false);return static_cast<uint32_t>(ped);},
  [](uint32_t ped){n::SetBlockingOfNonTemporaryEvents(ped,true);n::RemoveAllCharWeapons(ped);n::SetCharHealth(ped,140);},
  [](uint32_t ped,uint32_t target){n::invoke(0x1F157FD3u,ped,target);},
  [](uint32_t ped){auto handle=static_cast<n::Ped>(ped);n::DeleteChar(handle);}
 };
 const bool playable=me&&n::DoesCharExist(me)&&!n::IsCharDead(me);
 const bool allowed=LLMPMiniAccess(network_active,me)==MiniAccess::Ready;
 const Pose pose=playable?position(me):Pose{};
 if(zombie_mode_on()||mode.has_work())mode.tick(allowed&&!preview,me,pose,now,ops);
 wave.tick(state,self,LLMPMiniAccess(false,me)==MiniAccess::Ready&&playable&&!n::IsCharInAnyCar(me),me,pose,now,ops,send);
 checkpoint_rush().tick(allowed,playable&&!n::IsCharInAnyCar(me),me,pose,now,ops.safe_position);
}

// Generation-keyed Community remote presentation. This is separate from all
// LAN/trainer/story state; the trusted profile coordinator still controls worker
// creation and no legacy (CIP1) snapshot can create an entity.
static void llmp_community_tick(){
  static llct1::ReplicaSet replicas;
  auto* worker=llmp_community_worker.load(std::memory_order_acquire);
  if(!worker){
    static bool logged=false;
    if(!logged){logged=true;log::warn("LibertyLink Community: native profile isolation not verified; connection disabled");}
    replicas.suspend();
    return;
  }
  // No exact allocation-lifetime provider has been established for the
  // supported Win32 executable. Even read-only game-frame submission would
  // give the transport a misleading live game state, so reject before any
  // game native call. Do not leave latent heuristic mutation callbacks.
  struct NoVerifiedAllocationProvider {} ops;
  static_assert(!llct1::ReplicaSet::exact_backend<NoVerifiedAllocationProvider>);
  (void)ops;
  replicas.suspend();
  worker->request_stop();
  static bool noAllocationLogged=false;
  if(!noAllocationLogged){
    noAllocationLogged=true;
    log::warn("LibertyLink Community: exact native allocation lifetime unavailable; presentation disabled");
  }
  // A future coordinator must retain the isolated-profile witness until
  // cleanup_complete() or actual process teardown. Never clear a live owner
  // pointer merely because the transport is closed.

}

void llmp_native_tick() {
  using namespace llmp_native;
  if(llmp_community_requested()){llmp_community_tick();return;}
  trainer_local_vehicle=0;
  trainer_session_rights=0;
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
  static const bool nickname_initialized=client.set_nickname(llmp_native_config().nickname);
  (void)nickname_initialized;
  static WindowsTrainer trainer;
  static WindowsTrainerInput trainer_edges;
  auto suspend_trainer=[&](){trainer.suspend_ui();trainer_edges.invalidate();};
  menu.init(llmp_native_host(),llmp_native_config().port,llmp_native_config().cars);
  const auto& config=llmp_native_config();menu.controls(config.bind,menu.target().port,config.request,config.token);
  static bool told=false;
  if(!told){told=true;log::info("LLMP: automatic join armed; waiting for the playable story world");}
  if(!n::available()){suspend_trainer();if(environment_sync_enabled())client.withdraw_environment(Clock::now());suspend_minigames();return;}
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
  static bool keys[256]{},mini_keys[256]{};
  static bool first_menu_frame=true;if(first_menu_frame){first_menu_frame=false;keys[VK_F10]=true;mini_keys[VK_F3]=true;direct_key=true;}
  trainer_edges.sample(Clock::now(),LLMPTrainerFocusedWindow(),[](int vk){return (GetAsyncKeyState(vk)&0x8000)!=0;});
  if(trainer_edges.reset)trainer.suspend_ui();
  const auto& trainer_input=trainer_edges.frame;
  MiniGameKeyFrame mini_input;
  mini_input.sample([&](int vk){return input::pressed(vk,mini_keys[vk]);});
  auto& mini=minigames_menu();
  const bool f10=input::pressed(VK_F10,keys[VK_F10]);
  const bool f4=trainer_input.pressed(VK_F4),f3=mini_input.pressed(VK_F3)&&!f4&&!f10;
  if(f4||f10)mini.close_immediate();
  if(f10&&!f4)trainer.suspend_ui();
  if(input::pressed(VK_F11,direct_key)&&!menu.active()){mini.close_immediate();menu.join_configured(client);log::info("LLMP: F11 direct join requested");}
  auto key=[&](int vk){const bool hit=vk==VK_F10?f10:input::pressed(vk,keys[vk]);return !mini.open()&&!f3&&!(vk==VK_F10&&f4)&&hit;};
  auto draw_rect=[](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
    n::invoke(0x3B2526E3,x+w/2,y+h/2,w,h,r,g,b,a);
  };
  auto draw_text=[&](float x,float y,const std::string& value,float scale,unsigned r,unsigned g,unsigned b){
    if(line>=lines[bank].size())return;
    auto& dest=lines[bank][line++];std::snprintf(dest.data(),dest.size(),"%s",value.c_str());
    n::invoke(0x75363BB5,0);n::invoke(0x15585A65,1);n::invoke(0x02C069E5,scale*.66f,scale);n::invoke(0x19C967B5,r,g,b,255);n::invoke(0x58F5023F,1,0,0,0,200);
    n::invoke(0x661B239A,x,y,"STRING",dest.data());
  };
  // GTA HUD text settings are global and other scripts can leave alignment,
  // background or GXT colour modes enabled. Reset them once before each LLMP
  // panel/nameplate batch so our normalized coordinates stay left-aligned.
  auto reset_text_state=[] {
    n::invoke(0x768F5140,false); // SET_TEXT_BACKGROUND
    n::invoke(0x52CE650B,false); // SET_TEXT_TO_USE_TEXT_FILE_COLOURS
    n::invoke(0x204A6AA4,false); // SET_TEXT_CENTRE
    n::invoke(0x049D23F9,false); // SET_TEXT_JUSTIFY
    n::invoke(0x748B78B6,false); // SET_TEXT_RIGHT_JUSTIFY
    n::invoke(0x2D7A725D,0,0,0,0,255); // SET_TEXT_EDGE
  };
  static bool draw_ready=false;
  static Clock::time_point last_draw_probe{};
  const auto frame_now=Clock::now();
  if(!draw_ready&&(last_draw_probe==Clock::time_point{}||frame_now-last_draw_probe>=std::chrono::seconds(2))){
    last_draw_probe=frame_now;draw_ready=true;
    for(uint32_t hash:{0x3B2526E3u,0x75363BB5u,0x15585A65u,0x02C069E5u,0x19C967B5u,0x58F5023Fu,0x661B239Au,0x768F5140u,0x52CE650Bu,0x204A6AA4u,0x049D23F9u,0x748B78B6u,0x2D7A725Du})
      if(!n::handler(hash)){draw_ready=false;log::warn("LLMP: missing menu text/draw native {}",hash);break;}
  }
  if(draw_ready){
   // F4 owns the next presentation. Do not overflow the shared 40-string
   // draw bank by painting both panels. Require the same foreground window.
   if(f4&&trainer_edges.window==LLMPTrainerFocusedWindow()&&menu.open())menu.toggle();
   if(f3){if(menu.open())menu.toggle();trainer.suspend_ui();mini.toggle();}
   reset_text_state();menu.frame(client,frame_now,key,draw_rect,draw_text);
  }
  else {static bool logged=false;if(!logged){logged=true;log::warn("LLMP: menu draw natives not ready yet; retrying");}}
  guest_mission_gate().frame(host_story_guard_enabled(),menu.active(),client.connected(frame_now),client.identity(),client.story(frame_now));
  trainer_session_rights=0; // discard cached menu display state until a playable frame is validated
  static bool ever_joined=false;
  if(menu.active())ever_joined=true;
  struct Avatar {uint64_t id=0;n::Ped ped=0;n::Vehicle car=0;uint32_t car_kind=0;Pose current{};Clock::time_point applied{};uint32_t model=0,weapon=0;Clock::time_point last_task{};uint32_t blip=0; RemotePassengerHold seat_hold;RemoteTaskCadence motion;uint32_t car_serial=0;Clock::time_point driver_attempt{},exit_attempt{},passenger_attempt{};bool retiring=false,retire_delete_issued=false;n::Vehicle passenger_target=0;bool car_retiring=false,car_delete_issued=false;};
  static std::array<Avatar,3> avatars{};
  static MissionActorReplicas objective_visuals;
  static DriverSeatPublisher driver_seats;
  static AmbientVehicleVisuals parked_visuals;
  static TrafficObservations traffic_observations;
  static AmbientPedVisuals ambient_peds;
  static std::vector<WorldEntity> ambient_out;
  static Clock::time_point last_ambient_scan{};
  static uint64_t riding=0;static Clock::time_point ride_since{};static bool ride_key=true;
  static std::array<bool,12> car_requested{};
  static bool last_connected=false;
  // Track requests by hash, independently of successful ped creation. A
  // despawn during streaming has no avatar.model from which to recover it.
  static std::array<uint32_t,3> pending_ped_models{};
  static bool ready=false;
  static Clock::time_point last_probe{};
  if(!ready){const auto probe_now=Clock::now();if(last_probe!=Clock::time_point{}&&probe_now-last_probe<std::chrono::seconds(2)){suspend_trainer();return;}last_probe=probe_now;}
  if(!ready)ready=[] {for(uint32_t h:{0x62E319C6u,0x08274BA4u,0x511454A9u,0x46531797u,0x2B5C06E6u,0x057A3AC7u,0x68FF7165u,0x0A3D60CEu,0x0E2438E5u,0x771C2838u,0x502B5185u,0x4E61480Au,0x00FA0E33u,0x4A673763u,0x0E3B49BFu,0x76247429u,0x20266A86u,0x2A7413EBu,0x2A58578Bu,0x57C758F0u,0x46B5523Bu,0x0F4B0239u,0x71184DA3u})if(!n::handler(h)){log::warn("LLMP: missing player native {} (retrying)",h);return false;}return true;}();
  if(!ready){suspend_trainer();return;}
  static const bool car_natives=[] {for(uint32_t h:{0x71184DA3u,0x21CC647Fu,0x67A42263u,0x22457083u,0x5FF84497u,0x2D432EABu,0x46803CFAu,0x295C4C52u,0x6A9033B3u,0x394E733Eu,0x7F71342Du,0x2F1D6843u,0x73D3504Au,0x12D64378u,0x75E40528u,0x172376FEu,0x6A77506Au,0x1BDA0DA5u,0x554014F1u,0x5E756B51u})if(!n::handler(h)){log::error("LLMP: missing vehicle native {}",h);return false;}return true;}();
  const bool cars_ready=full_replica&&car_natives&&menu.vehicles();
  const auto player=n::GetPlayerId();
  if(!n::IsPlayerPlaying(player)){suspend_trainer();if(environment_sync_enabled())client.withdraw_environment(Clock::now());suspend_minigames();return;}
  const n::Ped me=n::GetPlayerChar(player);
  if(!me||!n::DoesCharExist(me)){suspend_trainer();if(environment_sync_enabled())client.withdraw_environment(Clock::now());suspend_minigames();return;}
  auto p=n::GetCharCoordinates(me);Pose own{p.x,p.y,p.z,n::GetCharHeading(me)};
  if(!valid(own)){suspend_trainer();if(environment_sync_enabled())client.withdraw_environment(Clock::now());suspend_minigames();LLMPRaceMarkerFrame({},false,Clock::now());return;}
  // Keep the existing full-replica gate for passenger/remote-car operations.
  // Read-only local driver reporting may use safe mode without allowing any
  // extra remote ped/vehicle creation, movement, collision or seat warping.
  const auto local_car=cars_ready&&n::IsCharInAnyCar(me)?n::StoreCarCharIsInNoSave(me):0;
  static bool local_driver_natives=false;
  static Clock::time_point last_local_driver_probe{};
  const auto driver_probe_now=Clock::now();
  if(cars_ready)local_driver_natives=true;
  if(!local_driver_natives&&(last_local_driver_probe==Clock::time_point{}||driver_probe_now-last_local_driver_probe>=std::chrono::seconds(2))){
   last_local_driver_probe=driver_probe_now;local_driver_natives=true;
   for(uint32_t h:{0x71184DA3u,0x21CC647Fu,0x67A42263u,0x22457083u,0x5FF84497u,0x2D432EABu,0x46803CFAu})
    if(!n::handler(h)){local_driver_natives=false;break;}
  }
  LocalDriverOps driver_ops{
   [](uint32_t ped){return n::IsCharInAnyCar(static_cast<n::Ped>(ped));},
   [](uint32_t ped){return static_cast<uint32_t>(n::StoreCarCharIsInNoSave(static_cast<n::Ped>(ped)));},
   [](uint32_t car){return n::DoesVehicleExist(static_cast<n::Vehicle>(car));},
   [&](uint32_t car){if(parked_visuals.uses(car))return true;for(const auto& a:avatars)if(static_cast<uint32_t>(a.car)==car)return true;return false;},
   [](uint32_t car){return static_cast<uint32_t>(n::GetDriverOfCar(static_cast<n::Vehicle>(car)));},
   [](uint32_t car){return n::GetCarModel(static_cast<n::Vehicle>(car));},
   [](uint32_t car){const auto v=n::GetCarCoordinates(static_cast<n::Vehicle>(car));return Pose{v.x,v.y,v.z,n::GetCarHeading(static_cast<n::Vehicle>(car))};}
  };
  const auto driver_capture=read_local_driver(local_driver_natives,static_cast<uint32_t>(me),driver_ops);
  trainer_local_vehicle=driver_capture.handle;
  const bool local_driver_wire_capable=local_driver_natives&&menu.vehicles();
  if(local_driver_wire_capable&&driver_capture.reportable)own=driver_capture.pose;
  auto now=Clock::now();
  auto trainer_key=[&](int vk){return !mini.open()&&!f3&&(!f10||f4)&&trainer_edges.window&&trainer_edges.window==LLMPTrainerFocusedWindow()&&trainer_input.pressed(vk);};
  // On LAN, process queued relay permissions before executing the F4 action.
  // Offline frame remains independent; never process a menu action twice.
  const bool network_trainer=menu.active()||client.connected(now);
  auto trainer_frame=[&](){
   trainer.update_session(client,menu,me,player,now);
   if(!draw_ready){suspend_trainer();return;}
   if(!trainer_edges.window||trainer_edges.window!=LLMPTrainerFocusedWindow())suspend_trainer();
   reset_text_state();trainer.frame(client,menu,me,player,now,trainer_key,draw_rect,draw_text);
  };
  if(!network_trainer)trainer_frame();
  if(draw_ready&&!network_trainer){
   const auto access=mini.open()?LLMPMiniAccess(false,me):MiniAccess::Unavailable;
   mini.frame(now,access,access==MiniAccess::Ready&&!n::IsCharInAnyCar(me),mini_input,f3,draw_rect,draw_text);
  }
  LLMPZombieFrame(menu.active()||client.connected(now),me,now,&client);
  if(!menu.active()||!client.connected(now))LLMPRaceMarkerFrame({},false,now);
  if(draw_ready&&!menu.active()&&!client.connected(now)&&!menu.open()&&!trainer.shown&&!f4&&!mini.open())draw_minigame_hud(now,draw_rect,draw_text);
  if(!ever_joined)return;
  static bool radar_native=false,blip_natives=false,tag_native=false;
  static Clock::time_point last_hud_probe{};
  if((!radar_native||!blip_natives||!tag_native)&&(last_hud_probe==Clock::time_point{}||now-last_hud_probe>=std::chrono::seconds(2))){
    last_hud_probe=now;
    radar_native=bool(n::handler(0x17920FA7u));
    blip_natives=bool(n::handler(0x3E7D3074u))&&bool(n::handler(0x3D91564Eu))&&bool(n::handler(0x590A6FF4u))&&bool(n::handler(0x7BBF3625u))&&bool(n::handler(0x3ACC1794u))&&bool(n::handler(0x6A90123Du))&&bool(n::handler(0x2ED90276u));
    tag_native=bool(n::handler(0x287A49A5u))&&bool(n::handler(0x25271044u));
    if(!radar_native||!blip_natives||!tag_native)log::warn("LLMP: some player HUD natives are unavailable; retrying");
  }
  if(menu.active()&&radar_native)n::invoke(0x17920FA7,true);
  auto ours=[&](const Avatar& a){return a.ped&&a.ped!=me&&n::DoesCharExist(a.ped)&&n::GetCharModel(a.ped)==a.model;};
  auto car_ours=[&](const Avatar& a){return car_natives&&a.car&&n::DoesVehicleExist(a.car)&&n::GetCarModel(a.car)==car_hash(a.car_kind);};
  // A successful spawn or a void warp call proves neither seat occupancy nor
  // that the ped is still in this particular vehicle on a later frame.
  const auto recent_attempt=[&](Clock::time_point at){
    return at!=Clock::time_point{}&&now>=at&&now-at<std::chrono::milliseconds(250);
  };
  const auto enter_pending=[&](const Avatar& a){
    return recent_attempt(a.driver_attempt)||recent_attempt(a.passenger_attempt);
  };
  // A void warp may be asynchronous or refused. Never proceed to a
  // different seat, coordinate write or deletion until on-foot readback is
  // observed. Do not cut short an unconfirmed recent entry; throttle retry
  // so a stuck engine transition is not spammed.
  auto remote_on_foot=[&](Avatar& a,Pose target){
    if(a.retire_delete_issued||a.car_delete_issued||enter_pending(a)||!ours(a)||!n::handler(0x71184DA3u))return false;
    if(!n::IsCharInAnyCar(a.ped)){a.exit_attempt={};return true;}
    if(!valid(target)||!n::handler(0x6A77506Au))return false;
    if(recent_attempt(a.exit_attempt))return false;
    a.exit_attempt=now;
    n::WarpCharFromCarToCoord(a.ped,{target.x,target.y,target.z});
    if(!ours(a)||n::IsCharInAnyCar(a.ped))return false;
    a.exit_attempt={};return true;
  };
  auto driver_attached=[&](const Avatar& a){
    return !a.retiring&&!a.car_retiring&&car_ours(a)&&ours(a)&&n::GetDriverOfCar(a.car)==a.ped&&
      n::IsCharInAnyCar(a.ped)&&n::StoreCarCharIsInNoSave(a.ped)==a.car;
  };
  auto seat_of=[&](n::Vehicle v,n::Ped p)->uint32_t{
    if(!v||!n::DoesVehicleExist(v))return 0;
    for(uint32_t s=0;s<std::min(n::GetMaximumNumberOfPassengers(v),8u);++s)
      if(!n::IsCarPassengerSeatFree(v,s)&&n::GetCharInCarPassengerSeat(v,s)==p)return s+1;
    return 0;
  };
  if(cars_ready&&local_car){
    for(const auto& a:avatars)if(a.car==local_car&&a.id&&driver_attached(a)){
      const uint32_t seat=seat_of(a.car,me);
      if(seat){auto v=n::GetCarCoordinates(a.car);own={v.x,v.y,v.z,n::GetCarHeading(a.car),a.car_kind,a.id,seat};}
      break;
    }
  }
  if(own.seat){
    if(riding!=own.owner){riding=own.owner;ride_since=now;}
  }else riding=0;
  if(menu.active())client.tick(own,now,menu.target().ip.c_str(),menu.target().port);
  guest_mission_gate().frame(host_story_guard_enabled(),menu.active(),client.connected(now),client.identity(),client.story(now));
  if(network_trainer)trainer_frame();
  // No unsafe full-replica activation here: only the existing supported
  // driver pose path can choose or advance race checkpoints.
  const bool online_connected=menu.active()&&client.connected(now);
  const auto modules=online_connected?client.modules(now):ModuleState{};
  const auto local_online_access=(mini.open()||online_race_marker().engaged()||modules.supported)?LLMPMiniAccess(false,me):MiniAccess::Unavailable;
  const bool online_allowed=online_connected&&local_online_access==MiniAccess::Ready;
  const bool driver_pose=local_driver_wire_capable&&driver_capture.reportable&&driving(own)&&valid(own);
  if(draw_ready&&(menu.active()||client.connected(now))){
   reset_text_state();
   mini.frame_online(now,local_online_access,modules,client.identity(),local_driver_wire_capable,driver_pose,{own.x,own.y,own.z},mini_input,f3,
    [&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){return client.send_module(cmd,now,mask,laps,points);},draw_rect,draw_text);
  }
  LLMPRaceMarkerFrame(modules,online_allowed,now);
  if(draw_ready&&online_allowed&&!menu.open()&&!trainer.shown&&!f4&&!mini.open()){
   reset_text_state();
   draw_online_minigame_hud(modules,client.identity(),local_driver_wire_capable,driver_pose,now,[&](uint64_t id){return client.peer_nickname(id);},draw_rect,draw_text);
  }
  static ModuleGpsGate module_gps_gate;
  const bool module_gps_allowed=module_gps_gate.allow(online_connected,client.identity(),modules,local_online_access==MiniAccess::Ready,now);
  if(scene_camera_enabled()){
    auto& observation=scene_camera_observation();
    bool ready=observation.available();for(uint32_t h:{0x46953225u,0x348D7AF5u,0x60C22E93u,0x51A06698u,0x7BF4652Du,0x694A0DC1u,0x43E42686u,0x3EBE11B9u,0x14334EEEu,0x152F6314u,0x746744D1u,0x55D470C2u,0x2BC64736u})if(!n::handler(h))ready=false;
    if(ready){
      const auto story=client.story(now);const bool active=n::invoke<bool>(0x2BC64736u);
      SceneCamera sample{};
      const auto camera=menu.active()&&client.connected(now)&&story.active&&story.id==client.identity()&&active&&!client.terminal_attempt(now)?observation.camera(mission_observation().candidate(active,now)):0;
      if(camera&&n::invoke<bool>(0x46953225u,camera)&&n::invoke<bool>(0x348D7AF5u,camera)){
        sample.candidate=mission_observation().candidate(active,now);sample.pose.fill(std::numeric_limits<float>::quiet_NaN());
        n::invoke(0x60C22E93u,camera,&sample.pose[0],&sample.pose[1],&sample.pose[2]);n::invoke(0x51A06698u,camera,&sample.pose[3],&sample.pose[4],&sample.pose[5]);n::invoke(0x7BF4652Du,camera,&sample.pose[6]);
      }
      client.send_scene_camera(sample,now);
      auto apply=[&](uint32_t h,const SceneCamera& c){n::invoke(0x152F6314u,h,c.pose[0],c.pose[1],c.pose[2]);n::invoke(0x746744D1u,h,c.pose[3],c.pose[4],c.pose[5]);n::invoke(0x55D470C2u,h,c.pose[6]);};
      scene_camera_spectator().tick(menu.active()&&client.connected(now)&&story.id&&story.id!=client.identity()&&!active&&guest_mission_gate().confirmed_guest()&&!n::IsCharInAnyCar(me),observation.local_scene(),client.scene_camera(now),own,now,
        [](uint32_t h){return n::invoke<bool>(0x46953225u,h);},
        [&](const SceneCamera& c){uint32_t h=0;n::invoke(0x694A0DC1u,14,&h);if(!h||!n::invoke<bool>(0x46953225u,h))return uint32_t(0);apply(h,c);n::invoke(0x43E42686u,h,true);n::invoke(0x3EBE11B9u,true,true);return h;},apply,
        [](uint32_t h,bool restore){if(restore)n::invoke(0x3EBE11B9u,false,false);n::invoke(0x43E42686u,h,false);n::invoke(0x14334EEEu,h);});
    }
  }
  static MissionCueTrace trace;
  if (mission_diagnostics_enabled()) {
    const auto event=trace.sample(client.identity(),client.story(now).id,menu.active()&&client.connected(now),[] {
      if (!n::handler(mission_complete_playing_native)) return MissionCue::Unavailable;
      return n::invoke<bool>(mission_complete_playing_native)?MissionCue::Playing:MissionCue::Idle;
    });
    if (const char* message=mission_cue_message(event)) log::info("LLMP story diagnostic: {}",message);
  }
  if(menu.active())client.send_mission_cue(mission_diagnostics_enabled()?trace.current():MissionCue::NoChange,now);
  if(menu.active()&&n::handler(0x2BC64736u)){const bool active=n::invoke<bool>(0x2BC64736u);client.send_story_sample(active,now);client.send_mission_candidate(mission_observation().candidate(active,now),now);}
  if(mission_results_enabled()){
    const bool local_active=n::handler(0x2BC64736u)&&n::invoke<bool>(0x2BC64736u);
    const auto story=client.story(now);auto& observation=mission_result_observation();
    observation.frame(client.identity(),story,mission_result_hooks_available()&&menu.active()&&client.connected(now),local_active,now,mission_observation().candidate(local_active,now));
    if(menu.active())client.send_mission_result(observation.publication(story,now),now);
    const auto result=client.mission_result(now);
    if(draw_ready&&result.status&&result.id!=client.identity()&&!menu.open()&&!trainer.shown&&!mini.open()){
      draw_rect(.29f,.08f,.42f,.035f,22,23,25,220);
      draw_text(.30f,.088f,mission_result_label(result,czech_ui()),.26f,result.status==1?130:240,result.status==1?220:180,90);
    }
  }
  if(mission_actors_enabled()){
    const bool local_active=n::handler(0x2BC64736u)&&n::invoke<bool>(0x2BC64736u);
    const auto story=client.story(now);
    auto& observation=mission_actor_observation();
    observation.frame(client.identity(),story,menu.active()&&client.connected(now),local_active);
    if(menu.active()&&client.actors_due(now)){
      std::vector<MissionActor> actors;
      if(local_active&&story.active&&story.id==client.identity()&&!client.terminal_attempt(now)&&n::handler(0x590A6FF4u)&&n::handler(0x5FD47B45u)&&n::handler(0x566D04C2u)&&n::handler(0x6A6B4F18u)){
        const auto candidate=mission_observation().candidate(local_active,now);
        actors=observation.snapshot(candidate,[&](const MissionActorRef& ref,MissionActor& a){
          if(!n::invoke<bool>(0x590A6FF4u,ref.blip)||n::invoke<uint32_t>(ref.kind==ActorPed?0x5FD47B45u:0x566D04C2u,ref.blip)!=ref.entity)return false;
          const uint32_t h=ref.entity;
          if(ref.kind==ActorPed){
            if(h==uint32_t(me)||!n::DoesCharExist(h))return false;
            for(const auto& peer:avatars)if(peer.ped==h)return false;
            a.model=n::GetCharModel(h);const auto pos=n::GetCharCoordinates(h);a.pose={pos.x,pos.y,pos.z,n::GetCharHeading(h)};
            a.health=uint16_t(std::min(n::GetCharHealth(h),65535u));
            if(!n::IsCharDead(h)){
              a.flags=ActorAlive;if(!n::IsCharInAnyCar(h)){
                a.flags|=ActorVisual;
                if(mission_combat_enabled()&&n::handler(0x59B425DAu)&&n::handler(0x05801768u)&&n::handler(0x6045426Eu)&&n::handler(0x37C85316u)&&
                   n::invoke<bool>(0x05801768u,h)&&!n::invoke<bool>(0x37C85316u,h)){
                  int color=-1;n::invoke(0x59B425DAu,ref.blip,&color);if(color==1)a.flags|=ActorCombat;
                }
              }
            }
          }else{
            if(!car_natives||!n::handler(0x2AAB340Au)||!n::handler(0x4D417CD3u)||!n::DoesVehicleExist(h))return false;
            for(const auto& peer:avatars)if(peer.car==h)return false;
            a.model=n::GetCarModel(h);const auto pos=n::GetCarCoordinates(h);a.pose={pos.x,pos.y,pos.z,n::GetCarHeading(h)};
            a.health=uint16_t(std::min(n::GetCarHealth(h),65535u));
            if(!n::invoke<bool>(0x2AAB340Au,h)){a.flags=ActorAlive;if(!(h==uint32_t(local_car)&&driving(own)))a.flags|=ActorVisual;}
          }
          return true;
        });
      }
      client.send_mission_actors(actors,now);
    }
  }
  // Windows can receive a Mac host's observed route; does not yet capture one.
  if(route_hints_enabled()&&menu.active())client.send_mission_route(false,{},now);
  static EnvironmentFollower environment_follower;
  if(environment_sync_enabled()){
    const auto story=client.story(now);
    bool native_ready=true;for(uint32_t h:{0x2BC64736u,0x384B3876u,0x52100540u,0x27E421EAu,0x5DE43980u,0x4ECE1AD2u,0x01399789u,0x6C4568A7u})if(!n::handler(h)){native_ready=false;break;}
    const auto access=native_ready?LLMPMiniAccess(false,me):MiniAccess::Unavailable;
    const bool clear_scene=native_ready&&!n::invoke<bool>(0x01399789u)&&!n::invoke<bool>(0x6C4568A7u)&&!(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u));
    const bool allowed=environment_allowed({menu.active()&&client.connected(now),access==MiniAccess::Ready,story.id&&!story.active,clear_scene,
      !menu.open()&&!trainer.shown&&!f4&&trainer.weather<0,!mini.open()&&!f3&&!modules.race_active&&!minigame_active(),native_ready});
    if(!allowed)client.withdraw_environment(now);
    else if(client.environment_due(now)){
      unsigned hour=0xffffffffu,minute=0xffffffffu,weather=0xffffffffu;
      n::invoke(0x384B3876u,&hour,&minute);n::invoke(0x27E421EAu,&weather);
      if(!valid_environment(hour,minute,weather)){client.withdraw_environment(now);client.send_environment(false,0,0,0,now);}
      else{
        client.send_environment(true,hour,minute,weather,now);
        const bool weather_test=environment_weather_test_enabled()&&n::handler(0x63737D31u)&&n::handler(0x3A115D9Du);
        environment_follower.tick(story.id!=client.identity(),client.environment(now),hour,minute,weather,now,weather_test,
          [&](unsigned h,unsigned m){n::invoke(0x52100540u,h,m);},[&](unsigned w){n::invoke(0x63737D31u,w);},[&](){n::invoke(0x3A115D9Du);});
      }
    }
  }
  const bool moving_traffic=moving_traffic_sync_enabled()&&n::handler(0x05801768u)&&n::handler(0x37C85316u);
  const bool parked_natives=(ambient_vehicle_sync_enabled()||moving_traffic)&&cars_ready&&n::handler(0x0A7E36E5u)&&n::handler(0x7A422E14u)&&n::handler(0x2AAB340Au)&&n::handler(0x2BC64736u);
  const auto parked_story=client.story(now);
  const bool parked_allowed=parked_natives&&menu.active()&&!n::invoke<bool>(0x2BC64736u);
  const bool scan_parked=ambient_vehicle_host_allowed(parked_allowed,client.identity(),parked_story);
  const bool peds_allowed=full_replica&&ambient_ped_sync_enabled()&&n::handler(0x0F4B0239u)&&n::handler(0x6A6B4F18u)&&n::handler(0x71184DA3u)&&n::handler(0x2BC64736u)&&menu.active()&&!n::invoke<bool>(0x2BC64736u);
  const bool scan_peds=ambient_vehicle_host_allowed(peds_allowed,client.identity(),parked_story);
  if(!scan_peds){client.forget_local_entities(WorldPed);ambient_out.erase(std::remove_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.kind==WorldPed;}),ambient_out.end());}
  auto occupied_car=[&](uint32_t car){
    if(!car_natives||!n::DoesVehicleExist(car)||n::GetDriverOfCar(car))return true;
    const auto count=n::GetMaximumNumberOfPassengers(car);
    // Wire capacity is at most eight. More seats means unknown occupancy,
    // not an empty car, for every objective/ambient/avatar cleanup caller.
    if(count>8u)return true;
    for(uint32_t seat=0;seat<count;++seat)if(!n::IsCarPassengerSeatFree(car,seat))return true;
    return false;
  };
  if(!scan_parked){traffic_observations.clear();client.forget_local_entities(WorldVehicle);ambient_out.erase(std::remove_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.kind==WorldVehicle;}),ambient_out.end());}
  if(menu.active()&&client.waypoint_due(now)){
    Pose wp{};bool present=false;
    if(client.story(now).id==client.identity()&&n::handler(0x3BD729E9u)&&n::handler(0x590A6FF4u)&&n::handler(0x4C1E75DBu)){
      const uint32_t handle=n::invoke<uint32_t>(0x3BD729E9,8);
      if(handle&&n::invoke<bool>(0x590A6FF4,handle)){n::Vector3 v{};n::invoke(0x4C1E75DB,handle,&v);wp={v.x,v.y,v.z,0};present=valid(wp);}
    }
    client.send_waypoint(present,wp,now);
  }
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
    self.model=avatar_preference.advertised(n::GetCharModel(me),[](uint32_t h){return n::IsModelInCdimage(h)&&n::IsThisModelAPed(h);});self.x=own.x;self.y=own.y;self.z=own.z;self.heading=own.h;
    self.vx=velocity.x;self.vy=velocity.y;self.vz=velocity.z;self.health=uint16_t(std::min(n::GetCharHealth(me),65535u));
    self.state=state;self.animation=n::GetCurrentCharWeapon(me);
    const auto seats=driver_seats.observe(cars_ready&&driving(own)?uint32_t(local_car):0,own.car,
      cars_ready&&driving(own)?std::min(n::GetMaximumNumberOfPassengers(local_car),8u):0,[&](uint32_t seat){
      if(n::IsCarPassengerSeatFree(local_car,seat))return false;
      const uint32_t occupant=n::GetCharInCarPassengerSeat(local_car,seat);
      for(size_t i=0;i<avatars.size();++i){const auto& a=avatars[i];const auto& r=client.peers[i];
        if(occupant&&!a.retiring&&!a.car_retiring&&a.ped==occupant&&a.id&&a.id==r.id&&r.goal.owner==client.identity()&&r.goal.car==own.car&&r.goal.seat==seat+1)return false;}
      return true;
    });
    add_driver_seat_map(self,seats);
    const bool ambient_authorized=scan_peds||scan_parked;
    if(!ambient_authorized){ambient_out.clear();client.forget_local_entities(WorldPed);last_ambient_scan={};}
    if(ambient_scan_due(ambient_authorized,last_ambient_scan,now)){
      last_ambient_scan=now;client.begin_world_scan();std::vector<WorldEntity> found;std::vector<n::Ped> scanned;
      if(scan_peds)for(int gx=-1;gx<=1;++gx)for(int gy=-1;gy<=1;++gy){
        const n::Vector3 center{own.x+float(gx)*28.f,own.y+float(gy)*28.f,own.z};
        n::Ped candidate=0;
        if(!n::invoke<bool>(0x0F4B0239,center.x,center.y,center.z,22.f,true,false,&candidate)||!candidate||candidate==me||!n::DoesCharExist(candidate)||n::IsCharDead(candidate)||n::IsCharInAnyCar(candidate))continue;
        if(std::find(scanned.begin(),scanned.end(),candidate)!=scanned.end())continue;
        bool replica=false;for(const auto& a:avatars)if(a.ped==candidate)replica=true;
        if(ambient_peds.uses(candidate)||online_zombie_wave().owns(candidate))replica=true;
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
        WorldEntity e{};e.id=client.track_local_entity(WorldPed,uint32_t(candidate));e.owner=client.identity();e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=model;
        e.x=pos.x;e.y=pos.y;e.z=pos.z;e.heading=n::GetCharHeading(candidate);
        const auto v=n::GetCharVelocity(candidate);e.vx=v.x;e.vy=v.y;e.vz=v.z;
        client.remember_local_entity(WorldPed,uint32_t(candidate),e);if(e.id)found.push_back(e);
      }
      if(scan_parked){
        std::vector<uint32_t> scanned_cars;
        for(int gx=-1;gx<=1;++gx)for(int gy=-1;gy<=1;++gy){
          n::Vehicle candidate=0;n::invoke(0x0A7E36E5,own.x+float(gx)*28.f,own.y+float(gy)*28.f,own.z,22.f,0u,false,&candidate);
          if(!candidate||candidate==local_car||!n::DoesVehicleExist(candidate)||n::invoke<bool>(0x7A422E14,candidate)||n::invoke<bool>(0x2AAB340A,candidate)||parked_visuals.uses(candidate)||std::find(scanned_cars.begin(),scanned_cars.end(),candidate)!=scanned_cars.end())continue;
          bool replica=false;for(const auto& a:avatars)if(a.car==candidate)replica=true;
          if(replica)continue;
          const uint32_t model=n::GetCarModel(candidate);if(!car_id(model))continue;
          const auto traffic_driver=n::GetDriverOfCar(candidate);
          bool is_moving=moving_traffic&&civilian_traffic_model(model)&&traffic_driver&&traffic_driver!=me&&n::DoesCharExist(traffic_driver)&&!n::IsCharDead(traffic_driver)&&!n::invoke<bool>(0x05801768u,traffic_driver)&&!n::invoke<bool>(0x37C85316u,traffic_driver);
          for(const auto& a:avatars)if(a.ped==traffic_driver)is_moving=false;
          if(is_moving)for(uint32_t seat=0;seat<std::min(n::GetMaximumNumberOfPassengers(candidate),8u);++seat)if(!n::IsCarPassengerSeatFree(candidate,seat))is_moving=false;
          if(moving_traffic){if(!is_moving){client.retire_local_entity(WorldVehicle,candidate,found);continue;}}else if(occupied_car(candidate))continue;
          const auto v=n::GetCarCoordinates(candidate);const Pose pos{v.x,v.y,v.z,n::GetCarHeading(candidate)};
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
  static auto last_wait=Clock::time_point{};if(menu.active()&&!client.connected(now)&&(last_wait==Clock::time_point{}||now-last_wait>=std::chrono::seconds(5))){last_wait=now;log::info("LLMP: awaiting LAN server {}",menu.target().label());}
  const bool denied=own.seat&&client.acknowledged_at>ride_since+std::chrono::milliseconds(400)&&
    (client.acknowledged.owner!=own.owner||client.acknowledged.seat!=own.seat);
  if(denied){n::WarpCharFromCarToCoord(me,{own.x+2.5f,own.y,own.z+0.2f});riding=0;}
  bool connected=menu.active()&&client.connected(now);if(connected!=last_connected){log::info("LLMP native: {}",connected?"server acknowledged":"server timed out");last_connected=connected;}
  static PeerMapMarkers peer_map;
  if(blip_natives)peer_map.tick(client.peers,connected&&menu.active(),now,
    [&](const Pose& p)->uint32_t{int handle=0;n::invoke(0x3E7D3074,p.x,p.y,p.z,&handle);if(handle<=0)return 0;
      n::invoke(0x3ACC1794,handle,2);n::invoke(0x6A90123D,handle,6);n::invoke(0x2ED90276,handle,false);return uint32_t(handle);},
    [&](uint32_t h,const Pose& p){n::invoke(0x3D91564E,h,p.x,p.y,p.z);},
    [&](uint32_t h){n::invoke(0x7BBF3625,h);},
    [&](uint32_t h){return h&&n::invoke<bool>(0x590A6FF4,h);});
  static PeerMapMarkers waypoint_marks;
  std::array<Remote,1> waypoint_peers{};const auto shared_waypoint=client.waypoint(now);
  if(shared_waypoint.present&&shared_waypoint.id!=client.identity()){waypoint_peers[0].id=shared_waypoint.id;waypoint_peers[0].goal=shared_waypoint.pose;waypoint_peers[0].seen=shared_waypoint.seen;}
  if(blip_natives)waypoint_marks.tick(waypoint_peers,connected&&menu.active()&&module_gps_allowed,now,
    [&](const Pose& p)->uint32_t{int handle=0;n::invoke(0x3E7D3074,p.x,p.y,p.z,&handle);if(handle<=0)return 0;
      n::invoke(0x3ACC1794,handle,2);n::invoke(0x6A90123D,handle,8);n::invoke(0x2ED90276,handle,false);return uint32_t(handle);},
    [&](uint32_t h,const Pose& p){n::invoke(0x3D91564E,h,p.x,p.y,p.z);},
    [&](uint32_t h){n::invoke(0x7BBF3625,h);},
    [&](uint32_t h){return h&&n::invoke<bool>(0x590A6FF4,h);});
  static PeerMapMarkers mission_route_marks;
  std::array<Remote,1> route_peers{};const auto shared_route=client.mission_route(now);
  if(route_hints_enabled()&&shared_route.present&&shared_route.id!=client.identity()){
   route_peers[0].id=shared_route.id;route_peers[0].goal=shared_route.pose;route_peers[0].seen=shared_route.seen;
  }
  if(blip_natives)mission_route_marks.tick(route_peers,connected&&menu.active(),now,
   [&](const Pose& p)->uint32_t{int h=0;n::invoke(0x3E7D3074,p.x,p.y,p.z,&h);if(h<=0)return 0;n::invoke(0x3ACC1794,h,2);n::invoke(0x2ED90276,h,false);return uint32_t(h);},
   [&](uint32_t h,const Pose& p){n::invoke(0x3D91564E,h,p.x,p.y,p.z);},
   [&](uint32_t h){n::invoke(0x7BBF3625,h);},
   [&](uint32_t h){return h&&n::invoke<bool>(0x590A6FF4,h);});
  static PeerMapMarkers objective_marks;
  const auto objective_snapshot=client.mission_actors(now);
  const bool objective_guest=mission_actors_enabled()&&menu.active()&&connected&&objective_snapshot.id&&objective_snapshot.id!=client.identity()&&n::handler(0x2BC64736u)&&!n::invoke<bool>(0x2BC64736u);
  std::vector<Remote> objective_peers;
  if(objective_guest)for(const auto& a:objective_snapshot.actors)if(a.flags&ActorAlive){
    Remote p{};p.id=(uint64_t(objective_snapshot.epoch)<<32)|a.serial;p.goal=a.pose;p.seen=objective_snapshot.seen;objective_peers.push_back(std::move(p));
  }
  if(blip_natives)objective_marks.tick(objective_peers,objective_guest,now,
   [&](const Pose& p)->uint32_t{int h=0;n::invoke(0x3E7D3074,p.x,p.y,p.z,&h);if(h<=0)return 0;n::invoke(0x3ACC1794,h,2);n::invoke(0x2ED90276,h,false);return uint32_t(h);},
   [&](uint32_t h,const Pose& p){n::invoke(0x3D91564E,h,p.x,p.y,p.z);},
   [&](uint32_t h){n::invoke(0x7BBF3625,h);},
   [&](uint32_t h){return h&&n::invoke<bool>(0x590A6FF4,h);});
  auto release_car=[&](Avatar& a){
    auto clear_record=[&]{
      a.car=0;a.car_kind=0;a.car_serial=0;a.driver_attempt={};
      a.car_retiring=false;a.car_delete_issued=false;return true;
    };
    if(a.car_delete_issued){
      // DeleteCar is void and may clear its out-argument before the old
      // handle stops resolving. Query only: never reissue the destructive
      // call, restore physics, eject occupants, or replace the old record
      // while it still matches. This is a LAN readback guard, not an exact
      // engine allocation-lifetime witness.
      if(!a.car||!car_natives||car_ours(a))return false;
      return clear_record();
    }
    if(a.car)a.car_retiring=true;
    // A just-issued entry may not yet appear in the engine's seat table.
    // Preserve the target car until the bounded observation window clears.
    if(enter_pending(a)||(a.car&&std::any_of(avatars.begin(),avatars.end(),[&](const Avatar& q){
         return q.passenger_target==a.car&&recent_attempt(q.passenger_attempt);
       })))return false;
    if(a.car&&!car_natives)return false;
    if(car_ours(a)){
      // A local driver has taken control. Do not eject them as a passenger.
      if(n::GetDriverOfCar(a.car)!=me&&n::IsCharInAnyCar(me)&&n::StoreCarCharIsInNoSave(me)==a.car){auto v=n::GetCarCoordinates(a.car);n::WarpCharFromCarToCoord(me,{v.x+2.5f,v.y,v.z+0.2f});}
      for(auto& q:avatars)if(ours(q)&&n::IsCharInAnyCar(q.ped)&&n::StoreCarCharIsInNoSave(q.ped)==a.car){
        auto v=n::GetCarCoordinates(a.car);(void)remote_on_foot(q,{v.x,v.y,v.z,0});
      }
      // Warp-out can fail or complete later. Never delete a driver, an NPC
      // passenger or a vehicle whose seats cannot all be inspected.
      if(car_ours(a)){
        if((!n::IsCharInAnyCar(me)||n::StoreCarCharIsInNoSave(me)!=a.car)&&
            n::GetMaximumNumberOfPassengers(a.car)<=8u&&!occupied_car(a.car)){
          auto handle=a.car;a.car_delete_issued=true;n::DeleteCar(handle);
          if(car_ours(a))return false;
        }else {
          // An occupied car is relinquished, not destroyed. Do not retain
          // ownership of a vehicle used by the local player or other peds.
          n::FreezeCarPosition(a.car,false);n::SetCarCollision(a.car,true);n::SetCarCanBeDamaged(a.car,true);
        }
      }
    }
    return clear_record();
  };
  auto remove_blip=[&](Avatar& a){if(a.blip){if(blip_natives)n::invoke(0x7BBF3625,a.blip);a.blip=0;}};
  auto remove=[&](Avatar& a){
    a.retiring=true;remove_blip(a);
    if(a.retire_delete_issued){
      // DeleteChar is also void. Keep the old slot reserved and query only;
      // never issue a second delete to a possibly recycled script handle.
      if(ours(a))return false;
      a={};return true;
    }
    if(!release_car(a))return false;
    if(!ours(a)){a={};return true;}
    if(!remote_on_foot(a,a.current))return false;
    auto handle=a.ped;a.retire_delete_issued=true;n::DeleteChar(handle);
    if(ours(a))return false;
    a={};return true;
  };
  std::array<uint32_t,3> needed_ped_models{};
  std::array<bool,12> car_needed{};
  for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
    if(a.retiring&&!remove(a))continue; // reconnect cannot adopt a pending old ped
    if(a.car_retiring&&!release_car(a))continue; // a changed/repeated peer pose cannot cancel retirement
    const auto* meta=client.world_entity(r.id);
    if(!meta||meta->kind!=WorldPlayer||meta->op==WorldDespawn){remove(a);continue;}
    const uint32_t remote_model=meta->model;
    float dx=r.goal.x-own.x,dy=r.goal.y-own.y,dz=r.goal.z-own.z;
    if(!connected||!r.id||!valid(own)||dx*dx+dy*dy+dz*dz>120.f*120.f){remove(a);continue;}

    if(a.id!=r.id&&!remove(a))continue;
    if(a.ped&&a.model!=remote_model&&!remove(a))continue;
    if(a.ped&&!ours(a)&&!remove(a))continue;
    const auto remote_seats=driver_seat_map(meta,r.goal,now);
    if(a.car&&(retire_vehicle_replica(cars_ready,r.goal,a.car_kind,car_ours(a))||
      (a.car_serial&&remote_seats.serial&&a.car_serial!=remote_seats.serial))&&!release_car(a))continue;
    if(a.car&&remote_seats.serial)a.car_serial=remote_seats.serial;
    if(!a.ped){if(!remote_model||!n::IsModelInCdimage(remote_model)||!n::IsThisModelAPed(remote_model))continue;
      if(std::find(needed_ped_models.begin(),needed_ped_models.end(),remote_model)==needed_ped_models.end())
        n::RequestModel(remote_model);
      needed_ped_models[i]=remote_model;
      if(!n::HasModelLoaded(remote_model))continue;
      n::Ped ped=0;n::invoke(0x4A673763,4,remote_model,r.goal.x,r.goal.y,r.goal.z,&ped,replica_register_with_gta_network);
      if(!ped||ped==me||!n::DoesCharExist(ped)||n::GetCharModel(ped)!=remote_model)continue;
      a={r.id,ped,0,0,r.goal,now,remote_model,0,{}};
      n::SetBlockingOfNonTemporaryEvents(ped,true);n::FreezeCharPosition(ped,safe_replica);n::SetCharCollision(ped,full_replica);n::SetCharInvincible(ped,true);
      log::info("LLMP native: local-only remote player ped created (GTA network registration disabled), id={} model=0x{:08X} handle=0x{:08X}",r.id,remote_model,uint32_t(ped));
    }
    float dt=std::chrono::duration<float>(now-a.applied).count();a.applied=now;
    a.current=approach(a.current,r.goal,1.f-std::exp(-std::clamp(dt,0.f,.25f)*12.f));
    // Safe/player-task and on-foot poses must not move or task an avatar
    // that still occupies a previous vehicle, even after option disable.
    if(!cars_ready||!r.goal.car){
      if(!remote_on_foot(a,a.current))continue;
      a.passenger_attempt={};a.passenger_target=0;a.driver_attempt={};
      a.seat_hold.set(false,[&](bool hold){n::FreezeCharPosition(a.ped,hold);});
    }
    if(safe_replica){
      if(ours(a)&&now-a.last_task>=std::chrono::milliseconds(100)){
        n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
        n::SetCharHeading(a.ped,a.current.h);a.last_task=now;
      }
      continue;
    }
    if(r.goal.car&&!cars_ready){
      a.motion.reset();
      if(now-a.last_task>=std::chrono::milliseconds(100)){n::ClearCharTasks(a.ped);n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});n::SetCharHeading(a.ped,a.current.h);a.last_task=now;}
      continue;
    }
    if(!r.goal.car){
      if(full_replica&&meta->animation!=a.weapon){
        n::RemoveAllCharWeapons(a.ped);if(meta->animation){n::GiveWeaponToChar(a.ped,meta->animation,9999);n::SetCurrentCharWeapon(a.ped,meta->animation);}a.weapon=meta->animation;
      }
      const auto plan=remote_motion_plan(r.goal,*meta,now,full_replica);
      if(a.motion.due(plan.mode,now)){
        const n::Vector3 aim{a.current.x+std::sin(a.current.h*3.14159265f/180.f)*8.f,a.current.y+std::cos(a.current.h*3.14159265f/180.f)*8.f,a.current.z};
        if(plan.mode==RemoteMotion::Aim)n::TaskAimGunAtCoord(a.ped,aim,600);
        else if(plan.mode!=RemoteMotion::Idle){
          const auto movement=plan.mode==RemoteMotion::Sprint?n::MoveState::Sprint:plan.mode==RemoteMotion::Run?n::MoveState::Run:n::MoveState::Walk;
          n::TaskGoStraightToCoord(a.ped,{plan.target.x,plan.target.y,plan.target.z},movement,700);
        }else{
          n::ClearCharTasks(a.ped);n::SetCharHeading(a.ped,a.current.h);
          const auto here=n::GetCharCoordinates(a.ped);
          const float ex=a.current.x-here.x,ey=a.current.y-here.y,ez=a.current.z-here.z;
          if(ex*ex+ey*ey+ez*ez>9.f)n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
        }
      }
      if(plan.mode==RemoteMotion::Idle&&now-a.last_task>=std::chrono::milliseconds(100)){
        n::SetCharHeading(a.ped,a.current.h);a.last_task=now;
      }
      if(full_replica&&(meta->state&8)){
        const n::Vector3 aim{a.current.x+std::sin(a.current.h*3.14159265f/180.f)*12.f,a.current.y+std::cos(a.current.h*3.14159265f/180.f)*12.f,a.current.z};
        n::FirePedWeapon(a.ped,aim);
      }
      if(full_replica&&meta->health)n::SetCharHealth(a.ped,meta->health);
    }
    if(r.goal.car)a.motion.reset();
    if(cars_ready&&driving(r.goal)){
      // A passenger may become a driver while the new model streams.
      // Detach only the remote ped, and wait for the old seat to clear.
      const auto retry_due=[&]{return a.driver_attempt==Clock::time_point{}||
          now<a.driver_attempt||now-a.driver_attempt>=std::chrono::milliseconds(250);};
      if(car_ours(a)){
        const auto driver=n::GetDriverOfCar(a.car);
        if(driver&&driver!=a.ped){release_car(a);continue;}
      }
      if(!driver_attached(a)&&!remote_on_foot(a,a.current))continue;
      a.passenger_attempt={};a.passenger_target=0;
      a.seat_hold.set(false,[&](bool hold){n::FreezeCharPosition(a.ped,hold);});
      const auto hash=car_hash(r.goal.car);
      if(!a.car&&n::IsModelInCdimage(hash)){
        car_needed[r.goal.car-1]=true;car_requested[r.goal.car-1]=true;n::RequestModel(hash);
        if(n::HasModelLoaded(hash)){
          n::Vehicle created_car=0;
          n::invoke(0x2F1D6843,hash,a.current.x,a.current.y,a.current.z,&created_car,replica_register_with_gta_network);
          a.car=created_car;a.car_kind=r.goal.car;a.car_serial=remote_seats.serial;
          if(car_ours(a)){n::FreezeCarPosition(a.car,true);n::SetCarCollision(a.car,false);n::SetCarCanBeDamaged(a.car,false);n::FreezeCharPosition(a.ped,false);log::info("LLMP: remote vehicle replica created");}
          else {a.car=0;a.car_kind=0;a.car_serial=0;}
        }
      }
      if(car_ours(a)){
        if(!driver_attached(a)&&!n::GetDriverOfCar(a.car)&&retry_due()){
          if(!remote_on_foot(a,a.current))continue;
          a.driver_attempt=now;
          n::WarpCharIntoCar(a.ped,a.car);
        }
        if(driver_attached(a)){
          a.driver_attempt={};
          n::SetCarCoordinatesNoOffset(a.car,{a.current.x,a.current.y,a.current.z});
          n::invoke(0x75E40528,a.car,a.current.h);
        }
      }
      continue;
    }
    if(!r.goal.car){
      if(!remote_on_foot(a,a.current))continue;
      const auto here=n::GetCharCoordinates(a.ped);const float ex=a.current.x-here.x,ey=a.current.y-here.y,ez=a.current.z-here.z;
      if(ex*ex+ey*ey+ez*ez>36.f)n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
    }
  }
  if(menu.active()&&tag_native&&draw_ready){
    reset_text_state();
    int viewport=0;n::invoke(0x25271044,&viewport);
    for(const auto& a:avatars)if(!a.retiring&&ours(a)&&a.id){
      const auto pos=n::GetCharCoordinates(a.ped);
      float sx=0.f,sy=0.f;
      if(!n::invoke<bool>(0x287A49A5,pos.x,pos.y,pos.z+1.35f,viewport,&sx,&sy))continue;
      if(!std::isfinite(sx)||!std::isfinite(sy)||sx<.015f||sx>.985f||sy<.025f||sy>.94f)continue;
      char fallback[32]{};std::snprintf(fallback,sizeof fallback,"PLAYER %04X",unsigned(a.id&0xffffu));
      const auto nickname=client.peer_nickname(a.id);const std::string label=nickname.empty()?std::string(fallback):nickname;
      const float label_width=std::clamp(.015f+float(label.size())*.0065f,.09f,.19f);
      const float left=std::clamp(sx-label_width/2,.01f,.99f-label_width),top=std::clamp(sy-.064f,.02f,.91f);
      draw_rect(left,top,label_width,.027f,22,23,25,220);
      draw_rect(left,top,.003f,.027f,250,189,64,255);
      draw_text(left+.008f,top+.004f,label,.235f,245,249,255);
    }
  }
  const auto current_ped_model=[&](uint32_t h,uint32_t model){return h&&h!=uint32_t(me)&&n::DoesCharExist(h)&&n::GetCharModel(h)==model;};
  // Safe/player-tasks replica modes receive objective markers without creating
  // additional native peds or cars. Full visual replication remains opt-in.
  const bool combat_guest=objective_guest&&full_replica&&mission_combat_enabled()&&guest_mission_gate().confirmed_guest()&&!n::IsCharInAnyCar(me)&&
    n::handler(0x1DD624A0u)&&n::handler(0x0AB9317Bu)&&n::handler(0x440D0A91u)&&n::handler(0x6A6B4F18u);
  auto combat_snapshot=objective_snapshot;if(!combat_guest)for(auto& actor:combat_snapshot.actors)actor.flags&=uint8_t(~ActorCombat);
  objective_visuals.tick(objective_guest&&full_replica,combat_snapshot,own,now,
    [&](const MissionActor& a,bool& requested)->uint32_t{
      if(!n::IsModelInCdimage(a.model)||(a.kind==ActorPed?!n::IsThisModelAPed(a.model):(!cars_ready||!n::handler(0x6EA92FD5u)||!n::invoke<bool>(0x6EA92FD5u,a.model))))return 0;
      n::RequestModel(a.model);requested=true;if(!n::HasModelLoaded(a.model))return 0;
      if(a.kind==ActorPed){n::Ped h=0;n::invoke(0x4A673763,n::kPedTypeCivMale,a.model,a.pose.x,a.pose.y,a.pose.z,&h,replica_register_with_gta_network);
        if(!current_ped_model(h,a.model))return 0;
        n::SetBlockingOfNonTemporaryEvents(h,true);n::FreezeCharPosition(h,true);n::SetCharCollision(h,false);n::SetCharInvincible(h,true);
        if(combat_guest&&(a.flags&ActorCombat)){n::SetCharHealth(h,1000);n::invoke(0x440D0A91u,h,true);n::ClearCharLastDamageEntity(h);n::SetCharCollision(h,true);n::SetCharInvincible(h,false);}
        return h;}
      n::Vehicle h=0;n::invoke(0x2F1D6843,a.model,a.pose.x,a.pose.y,a.pose.z,&h,replica_register_with_gta_network);
      if(!h||!n::DoesVehicleExist(h)||n::GetCarModel(h)!=a.model)return 0;
      n::FreezeCarPosition(h,true);n::SetCarCollision(h,false);n::SetCarCanBeDamaged(h,false);return h;
    },
    [&](uint8_t kind,uint32_t h,uint32_t model){return kind==ActorPed?(current_ped_model(h,model)&&!n::IsCharInAnyCar(h)):(cars_ready&&n::DoesVehicleExist(h)&&n::GetCarModel(h)==model&&!occupied_car(h));},
    [&](uint32_t h,const MissionActor& a){if(a.kind==ActorPed){n::SetCharCoordinatesNoOffset(h,{a.pose.x,a.pose.y,a.pose.z});n::SetCharHeading(h,a.pose.h);}
      else{n::SetCarCoordinatesNoOffset(h,{a.pose.x,a.pose.y,a.pose.z});n::invoke(0x75E40528,h,a.pose.h);}},
    [&](uint8_t kind,uint32_t h,uint32_t model){
      if(kind==ActorPed){if(!current_ped_model(h,model))return;if(n::IsCharInAnyCar(h)){n::FreezeCharPosition(h,false);n::SetCharCollision(h,true);n::SetCharInvincible(h,false);return;}n::Ped handle=h;n::DeleteChar(handle);return;}
      if(!car_natives||!n::DoesVehicleExist(h)||n::GetCarModel(h)!=model)return;
      if(occupied_car(h)){n::FreezeCarPosition(h,false);n::SetCarCollision(h,true);n::SetCarCanBeDamaged(h,true);return;}n::Vehicle handle=h;n::DeleteCar(handle);
    },
    [&](uint32_t model){if(model)n::MarkModelAsNoLongerNeeded(model);});
  if(combat_guest)objective_visuals.inspect_combat(combat_snapshot,[&](uint32_t h,const MissionActor& a,uint16_t& baseline){
    if(!current_ped_model(h,a.model))return;
    const uint16_t health=uint16_t(std::min(n::GetCharHealth(h),65535u));
    if(!baseline){baseline=health;n::ClearCharLastDamageEntity(h);return;}
    if(health<baseline){
      const auto damage=observed_mission_hit(baseline,health,n::HasCharBeenDamagedByChar(h,me));
      if(damage)client.queue_mission_hit(a,damage,now);
      n::ClearCharLastDamageEntity(h);if(!n::IsCharDead(h))n::SetCharHealth(h,baseline);else baseline=0;
    }
  });
  if(mission_combat_enabled()&&menu.active())client.pump_mission_hits(now,[&](const MissionHit& hit){
    const auto story=client.story(now);
    for(uint32_t hash:{0x2BC64736u,0x590A6FF4u,0x5FD47B45u,0x59B425DAu,0x05801768u,0x37C85316u,0x6A6B4F18u,0x6045426Eu})if(!n::handler(hash))return;
    if(story.id!=client.identity()||!story.active||story.epoch!=hit.epoch||!n::invoke<bool>(0x2BC64736u)||
       mission_observation().candidate(true,now)!=hit.candidate)return;
    const auto ref=mission_actor_observation().reference(hit.serial,hit.candidate);const uint32_t h=ref.entity;
    if(!h||h==uint32_t(me)||ref.kind!=ActorPed||!n::invoke<bool>(0x590A6FF4u,ref.blip)||n::invoke<uint32_t>(0x5FD47B45u,ref.blip)!=h||
       !n::DoesCharExist(h)||n::IsCharDead(h)||n::IsCharInAnyCar(h)||!n::invoke<bool>(0x05801768u,h)||n::invoke<bool>(0x37C85316u,h))return;
    for(const auto& a:avatars)if(a.ped==h)return;
    int color=-1;n::invoke(0x59B425DAu,ref.blip,&color);if(color!=1)return;
    const auto pos=n::GetCharCoordinates(h);const Pose target{pos.x,pos.y,pos.z,0};
    bool hitSenderNear=false;for(const auto& r:client.peers)if(r.id==hit.sender&&now>=r.seen&&now-r.seen<std::chrono::seconds(1)&&hit_near_actor(r.goal,target)){
      const auto* meta=client.world_entity(r.id);hitSenderNear=meta&&meta->kind==WorldPlayer&&meta->health&&now>=meta->seen&&now-meta->seen<std::chrono::seconds(1)&&!(meta->state&(16|64|128));break;
    }
    if(!hitSenderNear)return;
    n::invoke(0x6045426Eu,h,uint32_t(hit.damage),true);
    log::info("LLMP: host applied bounded objective hit ({})",unsigned(hit.damage));
  });
  ambient_peds.tick(ambient_vehicle_guest_allowed(peds_allowed&&connected,client.identity(),parked_story),parked_story.id,client.world_entities,now,
    [&](const WorldEntity& e)->uint32_t{
      if(!n::IsModelInCdimage(e.model)||!n::IsThisModelAPed(e.model))return 0;
      const float dx=e.x-own.x,dy=e.y-own.y,dz=e.z-own.z;if(dx*dx+dy*dy+dz*dz>120.f*120.f)return 0;
      n::RequestModel(e.model);if(!n::HasModelLoaded(e.model))return 0;
      n::Ped h=0;n::invoke(0x4A673763,n::kPedTypeCivMale,e.model,e.x,e.y,e.z,&h,replica_register_with_gta_network);n::MarkModelAsNoLongerNeeded(e.model);
      if(!current_ped_model(h,e.model))return 0;
      n::SetBlockingOfNonTemporaryEvents(h,true);n::FreezeCharPosition(h,true);n::SetCharCollision(h,false);n::SetCharInvincible(h,true);return h;
    },
    [&](uint32_t h,uint32_t model){return current_ped_model(h,model)&&!n::IsCharInAnyCar(h);},
    [&](uint32_t h,const WorldEntity& e){n::SetCharCoordinatesNoOffset(h,{e.x,e.y,e.z});n::SetCharHeading(h,e.heading);},
    [&](uint32_t h,uint32_t model){if(current_ped_model(h,model)){if(n::IsCharInAnyCar(h)){n::FreezeCharPosition(h,false);n::SetCharCollision(h,true);n::SetCharInvincible(h,false);return;}n::Ped handle=static_cast<n::Ped>(h);n::DeleteChar(handle);}});
  if(car_natives)parked_visuals.tick(ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story),parked_story.id,client.world_entities,now,
    [&](const WorldEntity& e)->uint32_t{
      if(!n::IsModelInCdimage(e.model))return 0;
      if(!moving_traffic_record(e)&&!ambient_vehicle_sync_enabled())return 0;
        if(moving_traffic_record(e)){
        // Sampling guard only; a nearby engine-owned car must never be adopted.
        // This does not certify complete native pool enumeration.
        n::Vehicle nearby=0;n::invoke(0x0A7E36E5,e.x,e.y,e.z,8.f,0u,false,&nearby);
        if(nearby)return 0;
      }
      n::RequestModel(e.model);if(!n::HasModelLoaded(e.model))return 0;
      n::Vehicle h=0;n::invoke(0x2F1D6843,e.model,e.x,e.y,e.z,&h,replica_register_with_gta_network);n::MarkModelAsNoLongerNeeded(e.model);
      if(!h||!n::DoesVehicleExist(h)||n::GetCarModel(h)!=e.model)return 0;
      n::FreezeCarPosition(h,true);n::SetCarCollision(h,false);n::SetCarCanBeDamaged(h,false);return h;
    },
    [&](uint32_t h,uint32_t model){return n::DoesVehicleExist(h)&&n::GetCarModel(h)==model&&!occupied_car(h);},
    [&](uint32_t h,const WorldEntity& e){n::SetCarCoordinatesNoOffset(h,{e.x,e.y,e.z});n::invoke(0x75E40528,h,e.heading);},
    [&](uint32_t h,uint32_t model){
      if(!n::DoesVehicleExist(h)||n::GetCarModel(h)!=model)return;
      if(occupied_car(h)){n::FreezeCarPosition(h,false);n::SetCarCollision(h,true);n::SetCarCanBeDamaged(h,true);return;}
      n::Vehicle handle=static_cast<n::Vehicle>(h);n::DeleteCar(handle);
    });
  if(cars_ready){
    for(size_t i=0;i<avatars.size();++i){
      auto& a=avatars[i];const auto& r=client.peers[i];
      if(!a.id||a.retiring||a.car_retiring||a.id!=r.id||!ours(a)||!r.goal.seat)continue;
      auto target_for=[&]()->n::Vehicle{
        n::Vehicle target=0;
        if(r.goal.owner==client.identity()&&local_car&&driving(own)&&own.car==r.goal.car&&
          n::DoesVehicleExist(local_car)&&n::GetCarModel(local_car)==car_hash(r.goal.car)&&
          n::GetDriverOfCar(local_car)==me&&n::IsCharInAnyCar(me)&&n::StoreCarCharIsInNoSave(me)==local_car)
          target=local_car;
        for(const auto& d:avatars)if(d.id==r.goal.owner&&driver_attached(d)&&d.car_kind==r.goal.car)target=d.car;
        return target;
      };
      const auto hold=[&](bool waiting){a.seat_hold.set(waiting,[&](bool value){n::FreezeCharPosition(a.ped,value);});};
      const uint32_t seat=r.goal.seat-1;
      const n::Vehicle target=target_for();
      const auto still_target=[&]{return target&&target_for()==target&&n::DoesVehicleExist(target)&&seat<n::GetMaximumNumberOfPassengers(target);};
      const auto attached=[&]{return still_target()&&ours(a)&&n::IsCharInAnyCar(a.ped)&&
        n::StoreCarCharIsInNoSave(a.ped)==target&&seat_of(target,a.ped)==r.goal.seat;};
      if(still_target()){
        if(attached()){a.passenger_attempt={};a.passenger_target=0;hold(false);continue;}
        // An inconsistent seat table is not proof that the old occupant has
        // detached. Wait rather than moving the ped or the target vehicle.
        if(seat_of(target,a.ped)&&!n::IsCharInAnyCar(a.ped))continue;
        if(n::IsCarPassengerSeatFree(target,seat)){
          if(!remote_on_foot(a,a.current))continue;
          // The driver or passenger availability may have changed during
          // the exit. Check again before any new warp, and at most 4/s.
          if(still_target()&&n::IsCarPassengerSeatFree(target,seat)){
            if(recent_attempt(a.passenger_attempt))continue;
            a.passenger_attempt=now;a.passenger_target=target;hold(false);
            n::WarpCharIntoCarAsPassenger(a.ped,target,seat);
            if(attached()){a.passenger_attempt={};a.passenger_target=0;}
            continue;
          }
        }
      }
      if(!remote_on_foot(a,a.current))continue;
      hold(true);
      if(ours(a)&&!n::IsCharInAnyCar(a.ped))n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
    }
    if(input::pressed(VK_F12,ride_key)&&connected&&!menu.open()){
      if(own.seat)n::WarpCharFromCarToCoord(me,{own.x+2.5f,own.y,own.z+0.2f});
      else if(!local_car){
        for(const auto& d:avatars)if(driver_attached(d)){
          const auto v=n::GetCarCoordinates(d.car);const float dx=v.x-own.x,dy=v.y-own.y,dz=v.z-own.z;
          if(dx*dx+dy*dy+dz*dz>25.f)continue;
          const auto* meta=client.world_entity(d.id);Pose remote_car{};remote_car.car=d.car_kind;
          const auto map=driver_seat_map(meta,remote_car,now);const auto story=client.story(now);
          const bool require_known=story.active&&story.id==d.id;
          bool entered=false;
          for(uint32_t seat=0;seat<std::min(n::GetMaximumNumberOfPassengers(d.car),8u);++seat)
            if(driver_seat_available(map,seat,require_known)&&n::IsCarPassengerSeatFree(d.car,seat)){n::WarpCharIntoCarAsPassenger(me,d.car,seat);entered=true;break;}
          if(!entered&&require_known)log::info("LLMP: host mission vehicle has no confirmed free passenger seat");
          if(entered)break;
        }
      }
    }
  }
  for(size_t i=0;i<car_requested.size();++i)if(car_requested[i]&&!car_needed[i]){n::MarkModelAsNoLongerNeeded(car_hash(uint32_t(i+1)));car_requested[i]=false;}
  for(auto it=pending_ped_models.begin();it!=pending_ped_models.end();++it){
    if(*it&&std::find(pending_ped_models.begin(),it,*it)==it&&
        std::find(needed_ped_models.begin(),needed_ped_models.end(),*it)==needed_ped_models.end())
      n::MarkModelAsNoLongerNeeded(*it);
  }
  pending_ped_models=needed_ped_models;
  // A menu leave may have interrupted a seated/async ped retirement.
  // Keep polling only existing cleanup obligations on later safe frames.
  if(!menu.active()&&std::none_of(avatars.begin(),avatars.end(),
       [](const Avatar& a){return a.retiring||a.car_retiring||a.car_delete_issued||a.ped||a.car;}))ever_joined=false;
}
