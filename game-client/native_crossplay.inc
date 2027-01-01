// SPDX-License-Identifier: GPL-3.0-only
// LLMP native-port interoperability mode. Separate from iv-coop's ENet sessions.
// BEGIN WINDOWS CANONICAL NATIVE REGISTRY (portable fixture extracts this block)
// Experimental Windows CE-only adapter registry: existing native controllers
// remain sole physical owners. No model/proximity-based identity adoption.
// Directly adapted MIT diegoredi/iv-coop 06741b5e0c63e21d58bf7e876d3283e82753828d,
// src/game/rage_game_bridge.cpp::BindWorldVehicle lines 1875-1885: the guest
// moves an existing mirrored handle into a new shared-map entry, not a second
// allocation. Full MIT copyright in docs/THIRD-PARTY-NOTICES.md. This adapter
// uses only exact current LLW3 scope/token and existing local allocation proof.
static bool windows_canonical_identity_enabled(){const char* v=std::getenv("LLMP_TEST_WINDOWS_CANONICAL_IDENTITY");return v&&std::strcmp(v,"1")==0;}
class WindowsCanonicalIdentity {
 using Row=llmp_native::HostIdentityRow;using Projection=llmp_native::HostIdentityProjection;using Layout=llmp_native::EntityPoolLayout;using Clock=llmp_native::Clock;
 struct Binding{Row row{};uint64_t inc=0,host=0;uint32_t epoch=0,handle=0;Layout pool{};Clock::time_point at{};bool uncertain=false;};
 std::unordered_map<uint64_t,Binding> mirror_,staged_,peds_; // vehicle projection IDs; ped tokens
 std::optional<Projection> current_;bool active_=false,foreign_=false;
 static constexpr size_t limit=256;
 struct Return{llmp_native::HostCarReturnBinding binding{};uint64_t token=0;uint32_t handle=0;Layout pool{};};std::optional<Return> returning_;
 bool scope(const Binding& e)const{return current_&&e.inc==current_->incarnation&&e.host==current_->host&&e.epoch==current_->epoch;}
 static bool recent(const Binding& e,Clock::time_point now){return !e.uncertain&&e.at!=Clock::time_point{}&&now>=e.at&&now-e.at<=std::chrono::milliseconds(250);}
 Binding* by_token(uint64_t token){for(auto* entries:{&mirror_,&staged_,&peds_})for(auto& x:*entries)if(x.second.row.token==token&&scope(x.second))return &x.second;return nullptr;}
 bool handle_used(uint32_t handle,uint8_t kind)const{for(const auto* entries:{&mirror_,&staged_,&peds_})for(const auto& x:*entries)if(x.second.handle==handle&&x.second.row.kind==kind)return true;return false;}
 bool same_row(const Row& r)const{return current_&&std::find(current_->rows.begin(),current_->rows.end(),r)!=current_->rows.end();}
 size_t tracked()const{return mirror_.size()+staged_.size()+peds_.size();}
public:
 template<class Gone> void frame(bool enabled,bool ready,std::optional<Projection> projection,Clock::time_point now,Gone gone){
  active_=enabled&&ready&&projection&&projection->incarnation&&projection->host&&projection->epoch&&projection->commit;current_=std::move(projection);foreign_=false;
  if(!enabled)return;
  for(auto* entries:{&mirror_,&staged_,&peds_})for(auto it=entries->begin();it!=entries->end();){auto& e=it->second;
   if(ready&&gone(e.row.kind,e.handle,e.pool)){it=entries->erase(it);continue;}
   if(!ready||!recent(e,now)||current_&&!scope(e))e.uncertain=true;
   if(current_&&!scope(e))foreign_=true;++it;
  }
  if(returning_&&(!ready||(current_&&(returning_->binding.inc!=current_->incarnation||returning_->binding.host!=current_->host||returning_->binding.epoch!=current_->epoch))))returning_.reset();
  if(foreign_)active_=false;
 }
 bool ready()const{return active_;}
 std::optional<Row> world(uint64_t id,uint8_t kind)const{if(!active_)return {};for(const auto& row:current_->rows)if(row.projection==id&&row.kind==kind&&!row.serial&&row.seat==255)return row;return {};}
 std::optional<Row> seat(const llmp_native::HostSeat& s)const{if(!active_||s.state!=llmp_native::host_seat_person)return {};for(const auto& row:current_->rows)if(row.kind==llmp_native::WorldPed&&row.projection==s.vehicle&&row.serial==s.serial&&row.model==s.model&&row.seat==s.seat)return row;return {};}
 bool can_birth(const Row& row){return active_&&same_row(row)&&tracked()<limit&&!by_token(row.token)&&!(returning_&&returning_->binding.new_id==row.projection&&row.kind==llmp_native::WorldVehicle);}
 bool birth(const Row& row,uint32_t h,Layout pool,Clock::time_point now){if(!can_birth(row)||!h||!pool.pool||handle_used(h,row.kind))return false;Binding e{row,current_->incarnation,current_->host,current_->epoch,h,pool,now,false};if(row.kind==llmp_native::WorldVehicle)return mirror_.emplace(row.projection,e).second;return peds_.emplace(row.token,e).second;}
 bool refresh(const Row& row,uint32_t h,Layout pool,Clock::time_point now){auto* e=by_token(row.token);if(!active_||!same_row(row)||!e||!recent(*e,now)||e->row!=row||e->handle!=h||e->pool!=pool)return false;e->at=now;return true;}
 struct Move {uint64_t old_id=0,new_id=0;uint32_t handle=0,model=0;Layout pool{};};
 std::vector<Move> moves(Clock::time_point now){std::vector<Move> out;if(!active_)return out;for(const auto& row:current_->rows)if(row.kind==llmp_native::WorldVehicle&&!row.serial){auto* e=by_token(row.token);if(e&&mirror_.count(e->row.projection)&&e->row.kind==row.kind&&e->row.model==row.model&&e->row.projection!=row.projection&&recent(*e,now)&&!world(e->row.projection,row.kind)&&!(returning_&&returning_->token==row.token))out.push_back({e->row.projection,row.projection,e->handle,row.model,e->pool});}return out;}
 // The caller already proved ownership and transferred the old allocation
 // ledger. Portable source reuse: exact mirror -> tracked entry, then erase.
 bool stage(const Move& m,Clock::time_point now){auto desired=world(m.new_id,llmp_native::WorldVehicle);const auto old=mirror_.find(m.old_id);if(!desired||old==mirror_.end()||old->second.row.token!=desired->token||old->second.handle!=m.handle||old->second.pool!=m.pool||!recent(old->second,now)||mirror_.count(m.new_id))return false;
  auto [tracked,inserted]=staged_.try_emplace(m.new_id);
  if(inserted){const auto ambient=mirror_.find(m.old_id);if(ambient!=mirror_.end()&&ambient->second.row.kind==llmp_native::WorldVehicle){tracked->second=ambient->second;tracked->second.row=*desired;tracked->second.at=now;mirror_.erase(ambient);return true;}staged_.erase(tracked);}return false;
 }
 bool has_staged(uint64_t id)const{return staged_.count(id)!=0;}
 template<class Verify> uint32_t adopt(const Row& row,Clock::time_point now,Verify verify){const auto at=staged_.find(row.projection);if(!active_||!same_row(row)||at==staged_.end()||at->second.row!=row||!recent(at->second,now)||mirror_.count(row.projection))return 0;auto e=at->second;if(!verify(e.handle,e.pool)){at->second.uncertain=true;return 0;}e.at=now;if(!mirror_.emplace(row.projection,e).second)return 0;staged_.erase(at);return e.handle;}
 void note_return(uint32_t h,Layout pool,const llmp_native::HostCarReturnBinding& b){const auto at=mirror_.find(b.old_id);if(at==mirror_.end()||at->second.row.kind!=llmp_native::WorldVehicle||at->second.handle!=h||at->second.pool!=pool||at->second.row.model!=b.model||at->second.inc!=b.inc||at->second.host!=b.host||at->second.epoch!=b.epoch)return;returning_=Return{b,at->second.row.token,h,pool};}
 std::optional<Return> pending_return()const{return returning_;}
 template<class Verify> bool complete_return(const llmp_native::HostIdentityTransferReceipt& t,Clock::time_point now,Verify verify){if(!active_||!returning_||t.state!=llmp_native::host_car_applied)return false;const auto r=*returning_;const auto& b=r.binding;const auto row=world(b.new_id,llmp_native::WorldVehicle);if(!row||row->token!=r.token||t.token!=r.token||t.inc!=b.inc||t.host!=b.host||t.epoch!=b.epoch||t.guest!=b.guest||t.old_id!=b.old_id||t.new_id!=b.new_id||t.claim!=b.seq||t.model!=b.model||t.instance!=b.driver_instance||!t.after_cut||int32_t(current_->commit-t.after_cut)<=0||t.seen==Clock::time_point{}||now<t.seen||now-t.seen>std::chrono::milliseconds(600)||!verify(r.handle,r.pool))return false;
  const auto old=mirror_.find(b.old_id);if(old==mirror_.end()||old->second.handle!=r.handle||old->second.row.token!=r.token||mirror_.count(b.new_id))return false;
  auto [tracked,inserted]=mirror_.try_emplace(b.new_id);if(!inserted)return false;const auto ambient=mirror_.find(b.old_id);if(ambient==mirror_.end()){mirror_.erase(tracked);return false;}tracked->second=ambient->second;tracked->second.row=*row;tracked->second.at=now;tracked->second.uncertain=false;mirror_.erase(ambient);returning_.reset();return true;
 }
};
// END WINDOWS CANONICAL NATIVE REGISTRY

struct LLMPNativeConfig {std::string host;unsigned port=0;bool cars=false;bool requested=false;std::string bind,token,nickname;std::filesystem::path request;};
// Discover the real launcher even if Steam/Rockstar has a different process
// ancestry. The immutable per-process decision also suppresses LAN/trainer.
static const llct1::PreviewDiscovery& llmp_preview_discovery(){
  static const auto result=llct1::discover_preview();return result;
}
static bool llmp_community_requested(){
  static const bool requested=llmp_preview_discovery().requested||std::getenv("LLCT1_MODE")!=nullptr;
  return requested;
}
// Private paired tests: plugins/llmp-qa.txt next to the game. Read once, before
// any experiment switch is sampled; never in a Community start. No file = off.
static void llmp_load_qa_switches(){
  if(llmp_community_requested())return;
  wchar_t exe[MAX_PATH]{};const DWORD len=GetModuleFileNameW(nullptr,exe,MAX_PATH);
  if(!len||len>=MAX_PATH)return;
  std::ifstream in(std::filesystem::path(exe).parent_path()/"plugins"/"llmp-qa.txt");
  if(!in)return;
  const int count=llmp_native::load_qa_switches(in,[](const std::string& name,const std::string& value){_putenv_s(name.c_str(),value.c_str());});
  if(count<0)log::warn("LLMP: QA switch file rejected; every experiment stays off");
  else log::info("LLMP: QA switch file active, {} experiment switches",count);
}
const LLMPNativeConfig& llmp_native_config(){
  static const LLMPNativeConfig cfg=[] {
    llmp_load_qa_switches();
    LLMPNativeConfig c;
    if(llmp_community_requested()){c.requested=true;return c;}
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
// Owned by the future isolated native startup coordinator, with process
// lifetime. The current build intentionally has no setter/launch integration:
// verifying only an environment variable or an IAT redirect is not save proof.
static std::atomic<llct1::FrameBridge*> llmp_community_worker{nullptr};

enum class LLMPReplicaMode { Safe, PlayerTasks, Full };
static LLMPReplicaMode llmp_replica_mode(){
  static const auto mode=[] {
    const char* value=std::getenv("LLMP_WINDOWS_REPLICA_MODE");
    // Frozen, tenth-of-a-second teleporting bodies were a diagnostic default.
    // "safe" stays available through the switch file.
    const std::string s=value?value:"full";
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
              PedsFlee,MoonGravity,Windscreen,Launch,ExplosionFront,StarsGod,ChooseAvatar,StopVehicle,Unarmed,Noon,Midnight,NormalTime,AvatarAuditCheck,WashVehicle,DirtyVehicle,PrimaryPaintNext,PrimaryPaintPrev,SecondaryPaintNext,SecondaryPaintPrev};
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
  for(uint32_t h:{0x2BC64736u,0x46531797u,0x6A6B4F18u,0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u,0x028227F7u})if(!n::handler(h))return false;
  if(!ped||!n::DoesCharExist(ped)||n::IsCharDead(ped)||n::invoke<bool>(0x2BC64736u)||n::invoke<bool>(0x59EE3A11u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u)))return false;
  uint32_t interior=0xffffffffu;n::invoke(0x028227F7u,ped,&interior);return interior==0;
 }
 static bool avatar_free_roam(n::Ped ped){return n::handler(0x71184DA3u)&&n::handler(0x3E251ADEu)&&local_free_roam(ped)&&!n::IsCharInAnyCar(ped)&&!n::IsPedRagdoll(ped);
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
  switch(action){case Heal:return Kind::Heal;case FixCar:case StopVehicle:return Kind::Vehicle;case Unarmed:return Kind::Unarmed;case ChooseAvatar:return Kind::Avatar;default:return Kind::OfflineOnly;}
 }
 static bool allowed(int action,bool connected,n::Ped ped){
  using namespace llmp_native;
  if(!connected||action==OpenPage||action==Back||action==AvatarAuditCheck)return true;
  const auto kind=permission(action);
  if(kind==TrainerPermissionKind::OfflineOnly)return false;
  return trainer_permission_allowed(true,trainer_session_rights,kind,kind==TrainerPermissionKind::Avatar?avatar_free_roam(ped):local_free_roam(ped),kind!=TrainerPermissionKind::Vehicle||owned_vehicle(ped)!=0);
 }
 static llmp_native::LocalAvatarAudit local_avatar_audit(n::Ped ped,uint32_t player){
  using namespace llmp_native;
  return audit_local_avatar([](uint32_t h){return bool(n::handler(h));},[&]{
   LocalAvatarSample result{};
   result.owned=ped&&n::GetPlayerChar(player)==ped&&n::DoesCharExist(ped)&&n::GetCharModel(ped)!=0;
   result.free_roam=result.owned&&avatar_free_roam(ped);
   const uint32_t candidate=avatar_hash(avatar_choices[1].model);
   result.model_valid=candidate&&n::IsModelInCdimage(candidate)&&n::IsThisModelAPed(candidate);
   result.model_loaded=result.model_valid&&n::HasModelLoaded(candidate);
   return result;
  });
 }
 static const char* permission_notice(){return llmp_native::czech_ui()?"Nutne povoleni hostitele a volna hra":"Host permission or free roam required";}

 void heal(n::Ped ped){n::invoke(0x575E2880,ped,200);n::invoke(0x1C623537,ped,100);notice="Health and armour restored";}
 void fix_car(n::Ped ped){
  const uint32_t car=current_car(ped);if(!car){notice="Get into a vehicle first";return;}
  n::invoke(0x3D562F78,car);n::invoke(0x02A57428,car,0.f);notice="Vehicle repaired";
 }
 void set_dirt(n::Ped ped,llmp_native::TrainerDirt dirt,bool connected){
  using namespace llmp_native;
  auto identify=[&]()->TrainerDirtTarget{
   const bool offline=!connected&&!llmp_community_requested();
   if(!offline||!loading.empty()||minigame_active()||!local_free_roam(ped))return {};
   for(uint32_t h:{0x71184DA3u,0x21CC647Fu,0x67A42263u,0x22457083u,0x5FF84497u,0x571152F5u,0x02A57428u})if(!n::handler(h))return {};
   if(!trainer_dirt_gate(offline,true,true,true))return {};
   const uint32_t car=current_car(ped);
   if(!car||!n::DoesVehicleExist(car))return {};
   return {static_cast<uint32_t>(ped),car,n::GetCarModel(car),static_cast<uint32_t>(n::GetDriverOfCar(car))};
  };
  auto read=[](uint32_t car){float value=std::numeric_limits<float>::quiet_NaN();n::invoke(0x571152F5u,car,&value);return value;};
  auto write=[](uint32_t car,float value){n::invoke(0x02A57428u,car,value);};
  notice=trainer_dirt_notice(trainer_dirt_action(dirt,identify,read,write),czech_ui());
 }
 void set_paint(n::Ped ped,uint32_t player,llmp_native::TrainerPaint action,bool connected){
  using namespace llmp_native;
  auto identify=[&]()->TrainerDirtTarget{
   const bool offline=!connected&&!llmp_community_requested();
   if(!offline||!loading.empty()||minigame_active()||!local_free_roam(ped))return {};
   for(uint32_t h:{0x511454A9u,0x71184DA3u,0x21CC647Fu,0x67A42263u,0x22457083u,0x5FF84497u,0x6CAC3D62u,0x06441EAFu})if(!n::handler(h))return {};
   if(n::GetPlayerChar(player)!=ped)return {};
   const uint32_t car=current_car(ped);
   if(!car||!n::DoesVehicleExist(car))return {};
   const auto model=n::GetCarModel(car);
   if(!car_id(model))return {}; // reviewed ordinary road-car model list
   return {static_cast<uint32_t>(ped),car,model,static_cast<uint32_t>(n::GetDriverOfCar(car))};
  };
  auto read=[](uint32_t car){TrainerPaintColours result; n::GetCarColours(car,result.primary,result.secondary);return result;};
  auto write=[](uint32_t car,TrainerPaintColours value){n::ChangeCarColour(car,value.primary,value.secondary);};
  notice=trainer_paint_notice(trainer_paint_action(action,identify,read,write),czech_ui());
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
    for(size_t i=0;i<std::size(llmp_native::avatar_choices);++i)r.push_back({llmp_native::avatar_choices[i].label,llmp_native::avatar_preference.visible_selected(was_connected)==i?"Selected":"Appearance for other players",ChooseAvatar,int(i)});
    r.push_back({"Local swap readiness (read only)","No local model mutation",AvatarAuditCheck});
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
       {"Wash vehicle (offline)","Visual only; own driven vehicle",WashVehicle},
       {"Dirty vehicle (offline)","Visual only; own driven vehicle",DirtyVehicle},
       {"Primary paint + (offline)","Change one paint slot",PrimaryPaintNext},
       {"Primary paint - (offline)","Change one paint slot",PrimaryPaintPrev},
       {"Secondary paint + (offline)","Change one paint slot",SecondaryPaintNext},
       {"Secondary paint - (offline)","Change one paint slot",SecondaryPaintPrev},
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
  if(row.action==AvatarAuditCheck){if(dir==0)notice=local_avatar_audit(ped,player).message(llmp_native::czech_ui());return;}
  if(row.action==ChooseAvatar){if(dir!=0)return;using namespace llmp_native;
   if(!connected){if(avatar_preference.choose(size_t(row.arg)))notice="Avatar preference set (peers only)";return;}
   if(!loading.empty()||!allowed(ChooseAvatar,true,ped)||!n::handler(0x771C2838u)||!n::handler(0x0E2438E5u)||!avatar_preference.choose_session(size_t(row.arg),[](uint32_t h){return n::IsModelInCdimage(h)&&n::IsThisModelAPed(h);})){notice="Host permission or model unavailable";return;}
   notice="Peer-visible avatar selected";return;}
  if(connected){
   if(dir!=0)return; // Host-granted effects are explicit one-shot Enter actions.
   if(!loading.empty()||!allowed(row.action,true,ped)){notice=permission_notice();return;}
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
  if(row.action==WashVehicle||row.action==DirtyVehicle){
   if(dir==0)set_dirt(ped,row.action==WashVehicle?llmp_native::TrainerDirt::Wash:llmp_native::TrainerDirt::Weathered,connected);
   return;
  }
  if(row.action>=PrimaryPaintNext&&row.action<=SecondaryPaintPrev){
   if(dir==0)set_paint(ped,player,static_cast<llmp_native::TrainerPaint>(row.action-PrimaryPaintNext),connected);
   return;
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
  llmp_native::avatar_preference.observe(client.identity(),connected&&loading.empty()&&(llmp_native::trainer_session_rights&llmp_native::aclAvatar)&&avatar_free_roam(ped));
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
   // Moving selection and activating it are distinct input frames. Only
   // the three explicit value selectors accept a horizontal adjustment;
   // ordinary cheats and navigation need an unambiguous Enter.
   if(up!=down)cursor=up?(cursor+items.size()-1)%items.size():(cursor+1)%items.size();
   if(back){if(stack.size()>1){stack.pop_back();page=stack.back();cursor=0;}else shown=false;}
   else if(!up&&!down){
    const Row selected=items[cursor];
    if(enter&&!left&&!right)act(selected,0,ped,player,connected);
    else if(!enter&&left!=right&&(selected.action==WantedChange||selected.action==TimeChange||selected.action==WeatherChange))
     act(selected,left?-1:1,ped,player,connected);
   }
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
   std::string mode=connected?(trainer_session_rights?(czech_ui()?"PRAVA HOSTITELE":"HOST PERMISSIONS"):(czech_ui()?"TRAINER UZAMCEN":"TRAINER LOCKED")):(czech_ui()?"LOKALNI CHEATY":"LOCAL CHEATS");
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
 if(!marker.engaged()&&!online_checkpoint_active(allowed,state,now)){race_marker_reset_requested=false;return;}
 for(uint32_t h:{0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u})
  if(!n::handler(h)){race_marker_reset_requested=true;return;}
 if(n::invoke<bool>(0x59EE3A11u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))){race_marker_reset_requested=true;return;}
 draw_online_checkpoint_frame(allowed,state,now,bool(n::handler(checkpoint_draw_native)),
  [](ModulePoint p,float radius,unsigned r,unsigned gr,unsigned b){n::invoke(checkpoint_draw_native,p.x,p.y,p.z,radius,r,gr,b);});
 for(uint32_t h:{0x3E7D3074u,0x3D91564Eu,0x590A6FF4u,0x7BBF3625u,0x3ACC1794u,0x2ED90276u,0x6A9E5CE5u,0x1B731C3Fu,0x59B425DAu,0x4C1E75DBu,0x1D8800E3u})
  if(!n::handler(h)){race_marker_reset_requested=true;return;}
 auto read=[](uint32_t h){
  RaceMarkerRead r{};if(!h||!n::invoke<bool>(0x590A6FF4u,h))return r;r.exists=true;
  r.type=n::invoke<uint32_t>(0x6A9E5CE5u,h);r.display=n::invoke<uint32_t>(0x1B731C3Fu,h);
  n::invoke(0x59B425DAu,h,&r.colour);
  const float nan=std::numeric_limits<float>::quiet_NaN();n::Vector3 v{nan,nan,nan};n::invoke(0x4C1E75DBu,h,&v);
  r.point={v.x,v.y,v.z};r.valid=r.type!=0&&r.display<=3&&r.colour>=0&&valid_module_point(r.point);return r;
 };
 auto remove=[](uint32_t h){n::invoke(0x7BBF3625u,h);};
 if(race_marker_reset_requested){marker.clear(remove,read);race_marker_reset_requested=false;}
 marker.tick(allowed,state,now,
  [](ModulePoint p)->uint32_t{int h=0;n::invoke(0x3E7D3074u,p.x,p.y,p.z,&h);return h>0?uint32_t(h):0u;},
  [](uint32_t h){n::invoke(0x3ACC1794u,h,2);n::invoke(0x2ED90276u,h,false);n::invoke(0x1D8800E3u,h,5);},
  [](uint32_t h,ModulePoint p){n::invoke(0x3D91564Eu,h,p.x,p.y,p.z);},remove,read);
}

static void LLMPCheckpointFrame(bool network_active,n::Ped me,llmp_native::Clock::time_point now){
 using namespace llmp_native;
 checkpoint_native_frame(checkpoint_rush(),network_active,static_cast<uint32_t>(me),now,
  [&]{return LLMPMiniAccess(false,me);},
  [](uint32_t h){return bool(n::handler(h));},
  [](uint32_t ped){return n::IsCharInAnyCar(static_cast<n::Ped>(ped));},
  [](uint32_t ped){float x=unbits(0x7fc00000u),y=x,z=x;n::invoke(checkpoint_position_native,static_cast<n::Ped>(ped),&x,&y,&z);return Pose{x,y,z,0};},
  [](Pose p,Pose& out){float x=unbits(0x7fc00000u),y=x,z=x;
   if(!n::invoke<bool>(checkpoint_safe_native,p.x,p.y,p.z,true,&x,&y,&z))return false;
   out={x,y,z,0};return true;},
  [](Pose p,float radius,unsigned r,unsigned gr,unsigned b){n::invoke(checkpoint_draw_native,p.x,p.y,p.z,radius,r,gr,b);});
}

static void LLMPZombieFrame(bool network_active,n::Ped me,llmp_native::Clock::time_point now,llmp_native::Client* net=nullptr){
 using namespace llmp_native;
 LLMPCheckpointFrame(network_active,me,now);
 static ZombieMode mode;auto& wave=online_zombie_wave();const auto state=net?net->modules(now):ModuleState{};const auto self=net?net->identity():0;const bool preview=state.zombie_active&&state.host==self&&self;
 auto send=[&](ModuleCommand cmd,uint8_t count){return net&&net->send_module(cmd,Clock::now(),0,count);};
 if(!mode.has_work())zombie_mode_reset_pending=false;
 if(!zombie_mode_on()&&!mode.has_work()&&!preview&&!wave.has_work())return;
 for(uint32_t h:{0x46531797u,0x0A3D60CEu,0x6A6B4F18u,0x2B5C06E6u,0x771C2838u,0x0E2438E5u,0x502B5185u,0x4E61480Au,0x00FA0E33u,0x5D877285u,0x4A673763u,0x0E3B49BFu,0x76247429u,0x6BA520F0u,0x575E2880u,0x1F157FD3u,0x2BC64736u,0x028227F7u,0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u,0x71184DA3u}){
  if(!n::handler(h)){suspend_zombie_mode();if(wave.has_work())wave.aborted=true;if(preview)send(ModuleCommand::StopRace,0);return;}
 }
 if(n::invoke<bool>(0x59EE3A11u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))){suspend_minigames();if(preview)send(ModuleCommand::StopRace,0);return;}
 auto position=[](uint32_t ped){float x=unbits(0x7fc00000u),y=x,z=x;n::invoke(0x2B5C06E6u,static_cast<n::Ped>(ped),&x,&y,&z);return Pose{x,y,z,0};};
 ZombieOps ops{
  [](uint32_t ped){return ped&&n::DoesCharExist(ped);},
  [](uint32_t ped){return n::GetCharModel(ped);},
  [](uint32_t ped){return n::IsCharDead(ped);},
  position,
  [](uint32_t model){return ordinary_ped_model_allowed(model)&&n::IsModelInCdimage(model)&&n::IsThisModelAPed(model);},
  [](uint32_t model){n::RequestModel(model);},
  [](uint32_t model){return n::HasModelLoaded(model);},
  [](uint32_t model){n::MarkModelAsNoLongerNeeded(model);},
  [](Pose p,Pose& out){float x=unbits(0x7fc00000u),y=x,z=x;
   if(!n::invoke<bool>(0x5D877285u,p.x,p.y,p.z,true,&x,&y,&z))return false;
   out={x,y,z,0};return true;
  },
  [](uint32_t model,Pose p){if(!ordinary_ped_model_allowed(model))return uint32_t(0);n::Ped ped=0;n::invoke(0x4A673763u,n::kPedTypeCivMale,model,p.x,p.y,p.z,&ped,false);return static_cast<uint32_t>(ped);},
  [](uint32_t ped){n::SetBlockingOfNonTemporaryEvents(ped,true);n::RemoveAllCharWeapons(ped);n::SetCharHealth(ped,140);},
  [](uint32_t ped,uint32_t target){n::invoke(0x1F157FD3u,ped,target);},
  [](uint32_t ped){auto handle=static_cast<n::Ped>(ped);n::DeleteChar(handle);}
 };
 const bool playable=me&&n::DoesCharExist(me)&&!n::IsCharDead(me);
 const bool allowed=LLMPMiniAccess(network_active,me)==MiniAccess::Ready;
 const Pose pose=playable?position(me):Pose{};
 if(zombie_mode_on()||mode.has_work())mode.tick(allowed&&!preview&&playable&&!n::IsCharInAnyCar(me),me,pose,now,ops);
 wave.tick(state,self,LLMPMiniAccess(false,me)==MiniAccess::Ready&&playable&&!n::IsCharInAnyCar(me),me,pose,now,ops,send);
}

// This admits only an INTERSECTION of nearby observed poses for the legacy
// sampled view. LLN3/LLW1 carry no remote interior/exterior proof, and area
// queries return a candidate, not the complete pool. Never infer LLW2
// completeness, absence, or allocation lifetime from these checks.
struct WindowsAmbientOverlap : llmp_native::AmbientOverlap {};
static bool windows_ambient_ped_readers_ready(){
  // IS_PED_A_MISSION_PED / IS_THIS_PED_A_PLAYER are the exact pinned
  // iv-coop ambient_sync filters. Refuse unknown classification.
  for(uint32_t h:{0x46531797u,0x6A6B4F18u,0x71184DA3u,0x05801768u,0x37C85316u,0x0A3D60CEu,0x2B5C06E6u,0x057A3AC7u,0x3B977FD4u})
    if(!n::handler(h))return false;
  return true;
}
static bool windows_ambient_car_readers_ready(){
  for(uint32_t h:{0x67A42263u,0x7A422E14u,0x2AAB340Au,0x5FF84497u,0x2D432EABu,0x46803CFAu,0x22457083u,0x554014F1u,0x1BDA0DA5u,0x71184DA3u,0x21CC647Fu})
    if(!n::handler(h))return false;
  return true;
}
template<class Known> static bool windows_ambient_ped_candidate(n::Ped ped,n::Ped me,bool on_foot,Known known){
  return windows_ambient_ped_readers_ready()&&ped>0&&ped!=me&&!known(uint32_t(ped))&&n::DoesCharExist(ped)&&
    !n::IsCharDead(ped)&&!n::invoke<bool>(0x05801768u,ped)&&!n::invoke<bool>(0x37C85316u,ped)&&
    (!on_foot||!n::IsCharInAnyCar(ped));
}
template<class Known> static bool windows_ambient_car_candidate(n::Vehicle car,n::Ped me,n::Vehicle local_car,Known known){
  if(!windows_ambient_car_readers_ready()||car<=0||car==local_car||known(uint32_t(car))||!n::DoesVehicleExist(car)||
    n::invoke<bool>(0x7A422E14u,car)||n::invoke<bool>(0x2AAB340Au,car))return false;
  if(n::IsCharInAnyCar(me)){const auto actual=n::StoreCarCharIsInNoSave(me);if(!actual||actual==car)return false;}
  return true;
}
// Explicit NaN outputs distinguish a failed read from valid origin/heading.
static llmp_native::Pose windows_ambient_sample_pose(int handle,bool vehicle){
  const float nan=std::nanf("");llmp_native::Pose p{nan,nan,nan,nan};
  if(vehicle){
    if(!windows_ambient_car_readers_ready())return p;
    n::invoke(0x2D432EABu,n::Vehicle(handle),&p.x,&p.y,&p.z);n::invoke(0x46803CFAu,n::Vehicle(handle),&p.h);
  }else{
    if(!windows_ambient_ped_readers_ready())return p;
    n::invoke(0x2B5C06E6u,n::Ped(handle),&p.x,&p.y,&p.z);n::invoke(0x057A3AC7u,n::Ped(handle),&p.h);
  }
  return p;
}

// Windows LAN host ambient observations belong to one positively known
// authority epoch. The relay tombstones retired IDs even when a host loses
// and regains authority between our frames. Never recycle the old metadata
// track on a new epoch; normal local game entities themselves are untouched.
struct WindowsAmbientHostScope {
  uint64_t owner=0;
  uint32_t epoch=0;
  bool invalidated=true;
  template<class Reset>
  bool observe(bool ready,uint64_t self,const llmp_native::HostStoryState& host,
               llmp_native::Clock::time_point now,Reset reset){
    const bool known=ready&&self&&host.id==self&&host.epoch&&!host.active&&
      host.seen!=llmp_native::Clock::time_point{}&&now>=host.seen&&now-host.seen<std::chrono::seconds(3);
    const uint64_t next_owner=known?self:0;
    const uint32_t next_epoch=known?host.epoch:0;
    if(invalidated||owner!=next_owner||epoch!=next_epoch)reset();
    owner=next_owner;epoch=next_epoch;invalidated=false;
    return known;
  }
  void invalidate(){invalidated=true;}
};
struct WindowsAmbientHostScopeFrame {
  WindowsAmbientHostScope& scope;
  bool refreshed=false;
  // Early native/game phase return means there was no authority observation
  // this frame. Reacquire next time before sending any cached ambient record.
  ~WindowsAmbientHostScopeFrame(){if(!refreshed)scope.invalidate();}
};

// Exact pinned ordinary NPC model; no player-slot or protagonist allocation.
[[maybe_unused]] static bool LLMPCommunityStockModelAvailable(){
  return n::available()&&n::handler(0x771C2838u)&&n::handler(0x0E2438E5u)&&n::handler(0x4FB30DB6u)&&
    llmp_native::ordinary_ped_model_allowed(llct1::NativeFrameDriver::stockProxyModel)&&
    n::IsModelInCdimage(llct1::NativeFrameDriver::stockProxyModel)&&n::IsThisModelAPed(llct1::NativeFrameDriver::stockProxyModel);
}

// Coherent read-only local Community observation. The pinned ordinary
// native wrappers and existing audited story/free-roam checks supply the
// call shapes. No local entity writes, no remote renderer, no network
// admission or reward evidence. Exact local ownership/profile approval is
// a separate trusted coordinator prerequisite.
static std::optional<llct1::LocalFrame> LLMPCommunityReadOnFoot(const char** reason=nullptr){
  auto reject=[&](const char* why)->std::optional<llct1::LocalFrame>{if(reason)*reason=why;return {};};
  if(!n::available())return reject("Waiting for GTA natives");
  for(uint32_t h:{0x62E319C6u,0x08274BA4u,0x30CD2F1Fu,0x12AE0E27u,0x511454A9u,0x46531797u,
    0x6A6B4F18u,0x3E251ADEu,0x4A906237u,0x2BC64736u,0x028227F7u,0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u,
    0x71184DA3u,0x1B067237u,0x0A3D60CEu,0x2B5C06E6u})if(!n::handler(h)){
    static uint32_t reported=0;if(reported!=h){reported=h;log::warn("LLMP Community: required observer native unavailable {:08X}",h);}
    return reject("Required GTA observer unavailable");
  }
  auto scene=[&]()->std::optional<llct1::LocalScene>{
    auto blocked=[&](const char* why)->std::optional<llct1::LocalScene>{if(reason)*reason=why;return {};};
    const auto player=n::GetPlayerId();
    if(!n::IsPlayerPlaying(player)||!n::invoke<bool>(0x30CD2F1Fu,player))return blocked("Load your save and take control");
    if(n::IsPlayerDead(player))return blocked("Wait until respawn");
    if(n::invoke<bool>(0x2BC64736u))return blocked("Leave the story mission");
    if(n::invoke<bool>(0x59EE3A11u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))||
      llmp_native::scene_camera_observation().local_scene())return blocked("Wait for the scene to finish");
    const auto ped=n::GetPlayerChar(player);
    if(ped<=0||!n::DoesCharExist(ped)||n::IsCharDead(ped)||n::IsPedRagdoll(ped)||n::IsCharGettingUp(ped))return blocked("Wait until player is ready");
    if(n::IsCharInAnyCar(ped))return blocked("Exit the vehicle");
    uint32_t interior=0xffffffffu;n::invoke(0x028227F7u,ped,&interior);if(interior!=0)return blocked("Go outside on foot");
    // GET_CAR_CHAR_IS_USING is pinned in vehicle_sync.cpp. An outside-car
    // predicate alone misses a player starting to enter or leaving a car.
    // Match pinned iv-coop vehicle capture: GET_CAR_CHAR_IS_USING may leave
    // the output untouched for an on-foot player with no car. Zero is its
    // established no-car initializer; any nonzero result still blocks.
    n::Vehicle current=0;n::invoke(0x1B067237u,ped,&current);if(current!=0)return blocked("Wait for vehicle transition");
    const auto model=n::GetCharModel(ped);if(!model)return blocked("Player model is not ready");
    return llct1::LocalScene{uint32_t(player),uint32_t(ped),model};
  };
  const auto before=scene();if(!before)return {};
  const float nan=std::nanf("");llct1::Pose position{nan,nan,nan};
  n::invoke(0x2B5C06E6u,n::Ped(before->ped),&position.x,&position.y,&position.z);
  const auto after=scene();if(!after)return {};
  if(*before!=*after||!position.valid())return reject("Waiting for a stable player position");
  if(reason)*reason="Stable outdoor free roam";
  return llct1::LocalFrame{*before,position};
}

// Position-only reader for the draw-only preview: outdoors, on foot or in a
// vehicle, including getting in and out. It claims no seat, vehicle or on-foot
// evidence, so it must never feed activities or physical replicas.
static std::optional<llct1::LocalFrame> LLMPCommunityReadPose(const char** reason){
  auto reject=[&](const char* why)->std::optional<llct1::LocalFrame>{*reason=why;return {};};
  if(!n::available())return reject("Waiting for GTA natives");
  for(uint32_t h:{0x30CD2F1Fu,0x2BC64736u,0x028227F7u,0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u,0x0A3D60CEu,0x2B5C06E6u})
    if(!n::handler(h)){
      static uint32_t reported=0;if(reported!=h){reported=h;log::warn("LLMP Community: required observer native unavailable {:08X}",h);}
      return reject("Required GTA observer unavailable");
    }
  auto scene=[&]()->std::optional<llct1::LocalScene>{
    auto blocked=[&](const char* why)->std::optional<llct1::LocalScene>{*reason=why;return {};};
    const auto player=n::GetPlayerId();
    if(!n::IsPlayerPlaying(player))return blocked("Load your save");
    if(n::IsPlayerDead(player))return blocked("Wait until respawn");
    if(n::invoke<bool>(0x2BC64736u))return blocked("Leave the story mission");
    if(n::invoke<bool>(0x59EE3A11u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))||
      llmp_native::scene_camera_observation().local_scene())return blocked("Wait for the scene to finish");
    if(!n::invoke<bool>(0x30CD2F1Fu,player))return blocked("Wait until you have control");
    const auto ped=n::GetPlayerChar(player);
    if(ped<=0||!n::DoesCharExist(ped)||n::IsCharDead(ped))return blocked("Wait until player is ready");
    uint32_t interior=0xffffffffu;n::invoke(0x028227F7u,ped,&interior);if(interior!=0)return blocked("Go outside");
    const auto model=n::GetCharModel(ped);if(!model)return blocked("Player model is not ready");
    return llct1::LocalScene{uint32_t(player),uint32_t(ped),model};
  };
  const auto before=scene();if(!before)return {};
  const float nan=std::nanf("");llct1::Pose position{nan,nan,nan};
  n::invoke(0x2B5C06E6u,n::Ped(before->ped),&position.x,&position.y,&position.z);
  const auto after=scene();if(!after)return {};
  if(*before!=*after||!position.valid())return reject("Waiting for a stable player position");
  *reason="Outdoor free roam";
  return llct1::LocalFrame{*before,position};
}

// Future private-stage read-only coordinator entry, intentionally unbound.
// A reviewed process-lifetime coordinator must establish the actual same
// process/profile confinement and immutable closed pose-only staging endpoint.
// Neither environment flags nor this observational status authorize launch.
template<class StageBridge>
[[maybe_unused]] static auto LLMPCommunityPrivatePoseFrame(
  llct1::PrivatePoseObserver& observer,StageBridge* bridge,bool verified_profile,
  bool verified_private_stage,bool main_script,llct1::FrameMailbox::Moment now){
  return observer.frame(bridge,verified_profile,verified_private_stage,main_script,now,
    [](){return LLMPCommunityReadOnFoot();});
}

// Generation-keyed Community remote presentation. This is separate from all
// LAN/trainer/story state; the trusted profile coordinator still controls worker
// creation and no legacy (CIP1) snapshot can create an entity.
// Public preview is a real account-backed game connection, but deliberately
// draw-only. It does not claim save/profile isolation or allocate game
// entities. The launcher explicitly warns the player that GTA itself can
// change their normal saved game and creates a snapshot before starting.
static void LLMPCommunityPublicPreviewTick(){
  using llct1::FrameBridge;using Clock=llct1::FrameMailbox::Clock;
  static FrameBridge* bridge=nullptr; // deleted only once its worker is closed
  static unsigned stable=0,failures=0;
  static std::optional<llct1::LocalScene> previous;
  static Clock::time_point last{},retry_at{};
  static const char* ended="";
  const auto now=Clock::now();
  const auto& discovery=llmp_preview_discovery();
  static bool announced=false;
  if(!announced){announced=true;log::info("LLMP Community: preview requested, descriptor {}",discovery.descriptor?"valid":(discovery.requested?"invalid":"legacy"));}
  const char* reason="Waiting for outdoor free roam";
  auto local=LLMPCommunityReadPose(&reason);
  const bool ready=local&&local->valid();
  const bool in_time=last==Clock::time_point{}||(now>last&&now-last<=std::chrono::milliseconds(250));
  last=now;
  if(ready&&previous&&*previous!=local->scene){
    // A different player ped or model never inherits this session.
    stable=0;reason="Player character changed";if(bridge)bridge->request_stop(reason);
  }else if(!ready||!in_time){
    // Withhold poses at once. The worker leaves cleanly if this lasts longer
    // than the server allows; a brief gap needs only five coherent frames.
    if(ready)reason="Waiting for stable game frames";
    stable=bridge&&bridge->generation_live()?115:0;
    if(bridge)bridge->pause();
  }else if(stable<120)++stable;
  if(ready)previous=local->scene;
  if(bridge&&bridge->state()==FrameBridge::State::Closed){
    ended=bridge->end_reason();
    log::info("LLMP Community: session ended: {} (game: {}; {})",ended,reason,bridge->leave_sent()?"leave sent":"leave not sent");
    failures=bridge->was_live()?0:std::min(failures+1,3u);
    delete bridge;bridge=nullptr;stable=0;
    retry_at=now+std::chrono::seconds(5u<<failures); // 5 s, then 10/20/40 s: below the ticket limit
  }
  bool launcher_missing=false;
  if(!bridge&&stable>=120&&now>=retry_at){
    // Read the volatile descriptor again: every admission uses a new pipe.
    const auto fresh=discovery.requested?llct1::discover_preview():llct1::PreviewDiscovery{};
    if(fresh.descriptor){
      const auto& request=*fresh.descriptor;
      bridge=new FrameBridge;
      if(!bridge->start(std::wstring(request.pipe.begin(),request.pipe.end()),DWORD(request.launcher_pid),false,true,true,true))
        bridge->abandon();
    }else if(discovery.requested){
      launcher_missing=true;retry_at=now+std::chrono::seconds(5);
    }else{
      // Compatibility with the previous explicit environment-based preview.
      const char* pipe=std::getenv("LLCT1_PIPE");
      const char* pidtext=std::getenv("LLCT1_LAUNCHER_PID");
      retry_at=Clock::time_point::max(); // its pipe is one-use, no rejoin
      if(pipe&&pidtext){
        std::string name(pipe),pid(pidtext);
        if(name.size()==38&&pid.size()<=10&&!pid.empty()&&
           std::all_of(pid.begin(),pid.end(),[](char c){return c>='0'&&c<='9';})){
          unsigned long parsed=0;try{parsed=std::stoul(pid);}catch(...){}
          if(parsed>0&&parsed<=0xffffffffu){
            bridge=new FrameBridge;
            if(!bridge->start(std::wstring(name.begin(),name.end()),DWORD(parsed),false,true,true,true))
              bridge->abandon();
          }
        }
      }
    }
  }
  static bool no_launcher=false;
  if(launcher_missing)no_launcher=true;else if(bridge)no_launcher=false;
  const bool connected=bridge&&bridge->generation_live()&&ready&&stable>=120;
  const char* state=connected?"Connected":
    !ready||stable<120?reason:
    bridge&&!bridge->terminal()?"Connecting to Community":
    no_launcher?"Open the LibertyLink launcher and join again":"Rejoining Community";
  static std::string_view previous_state;
  if(previous_state!=state){previous_state=state;log::info("LLMP Community: {}",state);}
  // Rendering availability must not suppress otherwise valid pose transport.
  if(connected)(void)bridge->offer(llct1::FrameInput{false,true,true,true,local->position,true},now);
  // Status display must not depend on admission or peer projection. Only
  // invoke the known HUD drawing natives on the main script after registration.
  if(!n::available())return;
  for(uint32_t h:{0x3B2526E3u,0x75363BB5u,0x15585A65u,0x02C069E5u,0x19C967B5u,
      0x58F5023Fu,0x661B239Au,0x768F5140u,0x52CE650Bu,0x204A6AA4u,0x049D23F9u,
      0x748B78B6u,0x2D7A725Du})if(!n::handler(h)){
      static uint32_t logged=0;if(logged!=h){logged=h;log::warn("LLMP Community: HUD native unavailable {:08X}",h);}return;}
  static bool details=false,was_f10=true;
  const bool focused=LLMPTrainerFocusedWindow()!=0;
  const bool down=focused&&(GetAsyncKeyState(VK_F10)&0x8000)!=0;
  if(focused&&down&&!was_f10)details=!details;
  was_f10=!focused||down;
  static std::array<std::array<std::array<char,96>,8>,2> text{};
  static size_t bank=0;bank^=1;size_t line=0;
  n::invoke(0x768F5140,false);n::invoke(0x52CE650B,false);n::invoke(0x204A6AA4,false);
  n::invoke(0x049D23F9,false);n::invoke(0x748B78B6,false);n::invoke(0x2D7A725D,0,0,0,0,255);
  auto label=[&](float x,float y,const char* value,unsigned r,unsigned g,unsigned b){
    if(line>=text[bank].size())return;
    auto& dest=text[bank][line++];std::snprintf(dest.data(),dest.size(),"%s",value);
    n::invoke(0x75363BB5,0);n::invoke(0x15585A65,1);n::invoke(0x02C069E5,.19f,.28f);
    n::invoke(0x19C967B5,r,g,b,255);n::invoke(0x58F5023F,1,0,0,0,200);
    n::invoke(0x661B239A,x,y,"STRING",dest.data());
  };
  // A persistent compact HUD plus F10 details. This is informational only;
  // it never enables the LAN trainer, story writes or privileged controls.
  n::invoke(0x3B2526E3u,.233f,.072f,.426f,.054f,12,16,24,205);
  label(.025f,.045f,"LIBERTYLINK  /  COMMUNITY BETA",255,196,86);
  if(!connected)label(.025f,.073f,state,255,190,115);
  if(details){
    n::invoke(0x3B2526E3u,.233f,.167f,.426f,.128f,12,16,24,230);
    label(.025f,.110f,"F10  |  COMMUNITY SESSION",240,240,245);
    label(.025f,.140f,state,connected?130:255,connected?240:190,connected?190:115);
    label(.025f,.170f,"Official server  |  Pose preview",200,205,215);
    if(*ended){char line[96]{};std::snprintf(line,sizeof line,"Last session: %s",ended);label(.025f,.200f,line,200,205,215);}
    else label(.025f,.200f,"No avatars, vehicles or jobs yet",200,205,215);
  }else label(.356f,.045f,"F10",180,185,195);
  if(!connected)return;
  llct1::Snapshot snap{};llct1::FrameMailbox::Moment at{};
  const bool got=bridge->try_snapshot(snap,&at,now)&&snap.self.valid();
  char status[96]{};llct1::SceneView world{};
  if(bridge->try_scene(world,now)){
    std::snprintf(status,sizeof status,"COMMUNITY BETA | Peers %u | Server %02u:%02u",
      got?unsigned(snap.count):0u,unsigned(world.minute/60),unsigned(world.minute%60));
  }else std::snprintf(status,sizeof status,"COMMUNITY BETA | Peers %u",got?unsigned(snap.count):0u);
  label(.025f,.073f,status,130,240,190);
  if(!got||!bridge->generation_live()||!n::handler(0x25271044u)||!n::handler(0x287A49A5u))return;
  int viewport=0;n::invoke(0x25271044,&viewport);
  for(unsigned i=0;i<snap.count&&i<3;++i){
    const auto& peer=snap.samples[i];
    if(!peer.pose.valid()||!peer.key.valid()||peer.key==snap.self||peer.key.epoch!=snap.self.epoch)continue;
    const float dx=peer.pose.x-local->position.x,dy=peer.pose.y-local->position.y,dz=peer.pose.z-local->position.z;
    const float distance=std::sqrt(dx*dx+dy*dy+dz*dz);
    if(!std::isfinite(distance))continue;
    char name[64]{};std::snprintf(name,sizeof name,"Community player %u (%.0fm)",i+1,distance);
    float sx=std::nanf(""),sy=std::nanf("");
    if(distance<=200.f&&n::invoke<bool>(0x287A49A5u,peer.pose.x,peer.pose.y,peer.pose.z+1.35f,viewport,&sx,&sy)&&
       std::isfinite(sx)&&std::isfinite(sy)&&sx>.03f&&sx<.97f&&sy>.03f&&sy<.94f){
      n::invoke(0x3B2526E3u,sx,sy,.009f,.009f,255,190,64,235);
      label(std::clamp(sx-.07f,.01f,.82f),sy-.045f,name,255,220,135);
    }else label(.025f,(details?.245f:.11f)+.026f*i,name,220,220,225);
  }
}
static void llmp_community_tick(){
  const char* mode=std::getenv("LLCT1_MODE");
  const auto& discovery=llmp_preview_discovery();
  if(discovery.requested||(!discovery.requested&&mode&&std::string_view(mode)=="public-preview")){
    LLMPCommunityPublicPreviewTick();return;
  }

  static llct1::NativeFrameDriver driver;
  auto* worker=llmp_community_worker.load(std::memory_order_acquire);
  if(!worker){
    static bool logged=false;
    if(!logged){logged=true;log::warn("LibertyLink Community: native profile isolation not verified; connection disabled");}
    return;
  }
  // No exact allocation-lifetime provider has been established for the
  // supported Win32 executable. Even read-only game-frame submission would
  // give the transport a misleading live game state, so reject before any
  // game native call. Do not leave latent heuristic mutation callbacks.
  struct NoVerifiedAllocationProvider {} ops;
  static_assert(!llct1::ReplicaSet::exact_backend<NoVerifiedAllocationProvider>);
  // There is no verified production profile coordinator or renderer
  // backend. This instantiation refuses before invoking any native sampler,
  // offering P or applying snapshots. The read-only private pose observer
  // similarly has no activation or coordinator proof in this build.
  const auto status=driver.frame(worker,false,true,llct1::NativeFrameDriver::Clock::now(),
    [](){return LLMPCommunityReadOnFoot();},ops);
  // Only a positively verified game/profile/provider frame can apply server
  // time and weather. This does not bypass the admission gate above.
  if(status==llct1::NativeFrameDriver::Status::FrameProcessed){
    using namespace llmp_community_scene;
    static Follower follower;
    const auto local=LLMPCommunityReadOnFoot();
    if(local){
      auto current=[&]()->std::optional<Target>{
        llct1::SceneView view{};
        if(!worker->generation_live()||!worker->try_scene(view,llmp_community_scene::Clock::now()))return {};
        return Target{view.tick,view.minute,view.weather};
      };
      auto ready=[&](){
        if(!worker->generation_live()||!n::handler(0x384B3876u)||!n::handler(0x52100540u)||
           !n::handler(0x27E421EAu)||!n::handler(0x63737D31u)||!n::handler(0x3A115D9Du))return false;
        const auto check=LLMPCommunityReadOnFoot();
        return check&&check->scene==local->scene;
      };
      auto read=[&]()->std::optional<Observed>{
        if(!ready())return {};
        Observed o{~0u,~0u,~0u};
        n::invoke(0x384B3876u,&o.hour,&o.minute);n::invoke(0x27E421EAu,&o.weather);
        return o;
      };
      follower.frame(llmp_community_scene::Clock::now(),current,ready,read,
        [&](unsigned h,unsigned m){n::invoke(0x52100540u,h,m);},
        [&](unsigned w){n::invoke(0x63737D31u,w);n::invoke(0x3A115D9Du);});
    }
  }
  static bool noAllocationLogged=false;
  if(!noAllocationLogged){
    noAllocationLogged=true;
    log::warn("LibertyLink Community: exact native allocation lifetime unavailable; presentation disabled");
  }
  // A future coordinator must retain the isolated-profile witness until
  // cleanup_complete() or actual process teardown. Never clear a live owner
  // pointer merely because the transport is closed.

}

// Read-only memory of this process for the engine pool reader. A wrong
// address fails the read instead of faulting the game.
static bool windows_guest_read(uint32_t at,uint8_t* out,uint32_t n){
  SIZE_T got=0;
  return n&&ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<LPCVOID>(uintptr_t(at)),out,n,&got)&&got==n;
}
// Pool variables are static addresses of the 1.2.0.59 image; relocate them.
// Any other executable gets no pool reader at all.
static llmp_native::EntityPoolAddresses windows_entity_pools(){
  static const llmp_native::EntityPoolAddresses value=[]{
    if(!(ivc::query_game_version()==ivc::kSupportedVersion))return llmp_native::EntityPoolAddresses{};
    const uintptr_t base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto at=[&](uint32_t va)->uint32_t{const uintptr_t v=base-0x400000u+va;return v>0xffffffffu?0u:uint32_t(v);};
    return llmp_native::EntityPoolAddresses{at(llmp_native::entity_pools_12059.peds),at(llmp_native::entity_pools_12059.vehicles)};
  }();
  return value;
}

static llmp_native::Client*& session_client(){static llmp_native::Client* client=nullptr;return client;}
// Set while only the session is kept alive; the next full frame is a re-entry.
static bool llmp_native_held=false;
// BEGIN WINDOWS GUEST CAR CONTINUITY
// This is an observation interval, not a non-reusable native lifetime token.
// A missing network cut alone is not a native pause. Explicit hold/blocked
// scene, replaced ped, skipped LLV3 observation and >250 ms gaps are terminal.
struct WindowsGuestCarContinuity {
 using Clock=llmp_native::Clock;
 Clock::time_point last{},quarantine{};uint32_t ped=0;
 bool frame(uint32_t current,bool ready,bool held,bool lost,bool active,Clock::time_point now){
  const bool interrupted=active&&(held||lost||!ready||!current||ped!=current||last==Clock::time_point{}||now<last||now-last>std::chrono::milliseconds(250));
  if(ready&&current){last=now;ped=current;}else{last={};ped=0;}
  return ready&&current&&!interrupted;
 }
 void defer_task(Clock::time_point now){quarantine=now+std::chrono::seconds(6);}
 bool can_start(Clock::time_point now)const{return quarantine==Clock::time_point{}||now>=quarantine;}
};
// The only exception to complete coverage is the existing detached LLV3
// car itself, in a current exact complete cut. Never credit this to density,
// receipts or new admissions. No other missing ped, car or roster is waived.
static bool windows_entering_scene(const llmp_native::GuestPopulation& population,llmp_native::GuestPopulationProof proof,const llmp_native::WorldEntity& original){
 using namespace llmp_native;
 const auto prior=population.verdict(proof);
 if(prior.block!=MirrorBlock::NotShown||prior.count!=1||!proof.cover||!original.id||original.kind!=WorldVehicle||original.flags||moving_traffic_record(original)||original.op==WorldDespawn||!valid_world(original))return false;
 const auto& c=*proof.cover;if(!c.commit||c.region.commit!=c.commit||!c.region.inc||!c.region.epoch||c.region.host!=original.owner)return false;
 const auto same=[&](const WorldEntity& e){return valid_world(e)&&e.op!=WorldDespawn&&e.id==original.id&&e.owner==original.owner&&e.kind==original.kind&&e.model==original.model&&e.flags==original.flags&&e.x==original.x&&e.y==original.y&&e.z==original.z&&e.heading==original.heading;};
 const auto at=std::find_if(c.records.begin(),c.records.end(),same);
 if(at==c.records.end()||std::count_if(c.records.begin(),c.records.end(),[&](const auto& e){return e.id==original.id;})!=1||std::any_of(proof.proven.begin(),proof.proven.end(),[&](const auto& e){return e.id==original.id;}))return false;
 proof.proven.push_back(*at);return population.verdict(proof).block==MirrorBlock::None;
}
// END WINDOWS GUEST CAR CONTINUITY
// The pause menu is open. If the engine still runs main's WAIT there, the
// session stays; otherwise nothing calls this and it expires as before.
void llmp_native_keep_alive(){
  using namespace llmp_native;auto* client=session_client();if(!client||llmp_community_requested())return;
  const auto now=Clock::now();std::optional<bool> mission;if(n::handler(0x2BC64736u))mission=n::invoke<bool>(0x2BC64736u);
  llmp_native_held=true;
  // An inactive sample must reach the observer too: it forgets the scripts of
  // the ended attempt, which may not vouch for the next one.
  client->keep_alive(mission,mission?mission_observation().candidate(*mission,now):0,now);
}
void llmp_native_tick() {
  using namespace llmp_native;
  static MirrorRehearsal mirror_rehearsal;
  MirrorRehearsalFrame mirror_frame{mirror_rehearsal};
  static HostCarGrants host_car_grants;static GuestCarTake guest_car;
  HostCarReturnFrame car_return_frame{host_car_grants,guest_car};
  if(llmp_community_requested()){llmp_community_tick();return;}
  if(radar_native_observer_enabled()){
    static auto audit_notice=Clock::time_point{};const auto at=Clock::now();
    if(audit_notice==Clock::time_point{}||at-audit_notice>=std::chrono::seconds(5)){
      audit_notice=at;const auto counts=radar_native_partial_stats();
      log::info("LLMP radar observation PARTIAL: add {} remove attempts {} reuse {} unread {} observed {}; birth authorization absent",counts.adds,counts.removes,counts.reused,counts.unknown,counts.observed_handles);}
  }
  trainer_local_vehicle=0;
  trainer_session_rights=0;
  AvatarFrameGuard avatar_guard;
  GuestMissionVisualFrameGuard story_visual_frame;
  static WindowsAmbientHostScope ambient_host_scope;
  WindowsAmbientHostScopeFrame ambient_host_frame{ambient_host_scope};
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
  static Client client;session_client()=&client;
#ifdef LLMP_QA_ENTITY_EVIDENCE
  qa::install_sink([](const std::string& line){log::info("{}",line);});
#endif
  static PeerPlayerMarkers peer_map;
  static bool peer_radar_pending=false;
  auto proof_ready=[](){return n::available()&&n::handler(0x590A6FF4u)&&n::handler(0x59B425DAu)&&n::handler(0x4C1E75DBu)&&n::handler(0x7BBF3625u)&&n::handler(0x6A9E5CE5u)&&n::handler(0x1B731C3Fu);};
  // Capture the actual native type at allocation; a matching colour and
  // coordinate do not prove that the engine has not reused a blip handle.
  static std::unordered_map<uint32_t,std::pair<uint32_t,bool>> peer_marker_types;
  auto peer_exists=[](uint32_t h){return h&&n::invoke<bool>(0x590A6FF4u,h);};
  auto peer_readback=[&](uint32_t h,Pose expected){
    using P=PeerMarkerProof;
    if(!peer_exists(h))return P::Gone;
    const auto it=peer_marker_types.find(h);
    if(it==peer_marker_types.end())return P::Ambiguous;
    const auto type=n::invoke<uint32_t>(0x6A9E5CE5u,h),display=n::invoke<uint32_t>(0x1B731C3Fu,h);
    if(!type||type==0xffffffffu||display>3u)return P::Ambiguous;
    if(type!=it->second.first)return P::Foreign;
    if(display!=2)return it->second.second?P::Ambiguous:P::Foreign;
    int colour=-1;n::invoke(0x59B425DAu,h,&colour);
    if(colour<0)return P::Ambiguous;
    if(colour!=6)return it->second.second?P::Ambiguous:P::Foreign;
    const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x4C1E75DBu,h,&v);
    return peer_marker_matches(expected,{v.x,v.y,v.z,0},colour)?P::Owned:P::Ambiguous;
  };
  auto peer_matches=[&](uint32_t h,Pose expected){
    const auto proof=peer_readback(h,expected);
    if(proof==PeerMarkerProof::Owned)peer_marker_types.at(h).second=false;
    if(proof==PeerMarkerProof::Gone||proof==PeerMarkerProof::Foreign)peer_marker_types.erase(h);
    return proof;
  };
  auto peer_remove=[&](uint32_t h){
    // Shared layer only calls this synchronously for its fresh allocation,
    // or after an existing handle has passed the ownership readback.
    if(peer_exists(h))n::invoke(0x7BBF3625u,h);
    if(peer_exists(h))return false;
    peer_marker_types.erase(h);return true;
  };
  auto retry_peer_clear=[&](){if(!proof_ready()){peer_radar_pending=peer_map.pending_clear();return;}
    peer_map.retry_clear(peer_remove,peer_exists,peer_matches);peer_radar_pending=peer_map.pending_clear();if(peer_map.empty())peer_marker_types.clear();};
  auto clear_peer_map=[&](){peer_map.request_clear();retry_peer_clear();};
  static const bool nickname_initialized=client.set_nickname(llmp_native_config().nickname);
  (void)nickname_initialized;
  static WindowsTrainer trainer;
  static WindowsTrainerInput trainer_edges;
  auto suspend_trainer=[&](){trainer.suspend_ui();trainer_edges.invalidate();};
  menu.init(llmp_native_host(),llmp_native_config().port,llmp_native_config().cars);
  const auto& config=llmp_native_config();menu.controls(config.bind,menu.target().port,config.request,config.token);
  static bool told=false;
  if(!told){told=true;log::info("LLMP: automatic join armed; waiting for the playable story world");}
  static GuestPopulation guest_population;static TrafficDrivers traffic_drivers;static TrafficPassengers traffic_passengers;static GuestSceneCleaner guest_scene_cleaner;
  GuestPopulationFrame population_frame{guest_population,[](float density){
    if(!n::available())return false;
    for(uint32_t h:{0x540F2DF7u,0x0AA73A12u,0x073505E0u,0x010C7044u})if(!n::handler(h))return false;
    for(uint32_t h:{0x540F2DF7u,0x0AA73A12u,0x073505E0u,0x010C7044u})n::invoke(h,density);
    return true;}};
  if(!n::available()){peer_map.request_clear();peer_radar_pending=true;if(environment_sync_enabled())client.withdraw_environment(Clock::now());if(wanted_hud_enabled())client.withdraw_wanted(Clock::now());suspend_minigames();suspend_trainer();return;}
  if(peer_radar_pending)retry_peer_clear();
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
  static bool keys[256]{},mini_keys[256]{},ride_key=true;
  static bool first_menu_frame=true;if(first_menu_frame){first_menu_frame=false;keys[VK_F10]=true;mini_keys[VK_F3]=true;direct_key=true;}
  const bool resumed_from_hold=std::exchange(llmp_native_held,false);
  if(resumed_from_hold)trainer_edges.invalidate();
  trainer_edges.sample(Clock::now(),LLMPTrainerFocusedWindow(),[](int vk){return (GetAsyncKeyState(vk)&0x8000)!=0;});
  if(trainer_edges.reset)trainer.suspend_ui();
  const auto& trainer_input=trainer_edges.frame;
  MiniGameKeyFrame mini_input;
  // After a pause, stall or focus change a key may still be held from there.
  // Every key is sampled in that frame, none acts: F11 would join, F10 starts
  // the LAN search, F12 moves the player. Release and press again.
  const bool menu_reentry=trainer_edges.reset;
  mini_input.sample([&](int vk){return input::pressed(vk,mini_keys[vk])&&!menu_reentry;});
  auto& mini=minigames_menu();
  const bool physical_f10=input::pressed(VK_F10,keys[VK_F10])&&!menu_reentry,physical_f4=trainer_input.pressed(VK_F4);
  const bool physical_f12=input::pressed(VK_F12,ride_key)&&!menu_reentry;
  // Sample even if draw/game natives are unavailable this frame. A later
  // ready frame must not reinterpret a key held from the blocked frame.
  std::array<bool,256> menu_hits{};
  for(int vk:{0x26,0x28,0x25,0x27,0x0d,0x08})menu_hits[vk]=input::pressed(vk,keys[vk])&&!menu_reentry;
  const auto phone_shortcut=mini.take_shortcut(!trainer_edges.reset&&trainer_edges.window&&trainer_edges.window==LLMPTrainerFocusedWindow());
  const bool f10=physical_f10||(!physical_f4&&phone_shortcut==PhoneMenuShortcut::Multiplayer);
  const bool f4=physical_f4||(!physical_f10&&phone_shortcut==PhoneMenuShortcut::Trainer),f3=mini_input.pressed(VK_F3)&&!f4&&!f10;
  if(f4||f10)mini.close_immediate();
  if(f10&&!f4)trainer.suspend_ui();
  if(input::pressed(VK_F11,direct_key)&&!menu_reentry&&!menu.active()){mini.close_immediate();menu.join_configured(client);log::info("LLMP: F11 direct join requested");}
  auto key=[&](int vk){const bool hit=vk==VK_F10?f10:vk>=0&&vk<int(menu_hits.size())&&menu_hits[vk];return !mini.open()&&!f3&&!(vk==VK_F10&&f4)&&hit;};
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
  struct Avatar {uint64_t id=0;n::Ped ped=0;n::Vehicle car=0;uint32_t car_kind=0;Pose current{};Clock::time_point applied{};uint32_t model=0,weapon=0;Clock::time_point last_task{};uint32_t blip=0; RemotePassengerHold seat_hold;RemoteTaskCadence motion;uint32_t car_serial=0;DriverReplicaMount mount;RemoteHealthObservation body_health;ReplicaRetireOnce car_retire,ped_retire;bool car_borrowed=false;RemotePoseTrack track{};Clock::time_point leaving{};HostPeerBirth ped_birth,car_birth;};
  static std::array<Avatar,3> avatars{};static ReplicaSeatIntents seat_intents;
  static MissionActorReplicas objective_visuals;
  static HostWorldPublisher host_world;
  static DriverSeatPublisher driver_seats;
  static AmbientVehicleVisuals parked_visuals;
  static TrafficObservations traffic_observations;
  static AmbientPedVisuals ambient_peds;
  static std::vector<WorldEntity> ambient_out;
  static Clock::time_point last_ambient_scan{};
  static uint64_t riding=0,riding_session=0;static uint32_t riding_seat=0,riding_kind=0,riding_vehicle=0;static Clock::time_point ride_since{};
  static std::vector<uint32_t> car_requested; // models this adapter asked the game to keep
  static bool last_connected=false;
  static RemoteAvatarModels avatar_models;
  static bool ready=false;
  static Clock::time_point last_probe{};
  if(!ready){const auto probe_now=Clock::now();if(last_probe!=Clock::time_point{}&&probe_now-last_probe<std::chrono::seconds(2)){suspend_trainer();return;}last_probe=probe_now;}
  if(!ready)ready=[] {for(uint32_t h:{0x62E319C6u,0x08274BA4u,0x511454A9u,0x46531797u,0x2B5C06E6u,0x057A3AC7u,0x68FF7165u,0x0A3D60CEu,0x0E2438E5u,0x771C2838u,0x502B5185u,0x4E61480Au,0x00FA0E33u,0x4A673763u,0x0E3B49BFu,0x76247429u,0x20266A86u,0x2A7413EBu,0x2A58578Bu,0x57C758F0u,0x46B5523Bu,0x0F4B0239u,0x71184DA3u})if(!n::handler(h)){log::warn("LLMP: missing player native {} (retrying)",h);return false;}return true;}();
  if(!ready){suspend_trainer();return;}
  static const bool car_natives=[] {for(uint32_t h:{0x71184DA3u,0x21CC647Fu,0x67A42263u,0x22457083u,0x5FF84497u,0x2D432EABu,0x46803CFAu,0x295C4C52u,0x6A9033B3u,0x394E733Eu,0x7F71342Du,0x2F1D6843u,0x73D3504Au,0x12D64378u,0x75E40528u,0x172376FEu,0x6A77506Au,0x1BDA0DA5u,0x554014F1u,0x5E756B51u})if(!n::handler(h)){log::error("LLMP: missing vehicle native {}",h);return false;}return true;}();
  const bool cars_ready=full_replica&&car_natives&&menu.vehicles();
  const auto player=n::GetPlayerId();
  if(!n::IsPlayerPlaying(player)){clear_peer_map();client.observe_mission_participation(false,Clock::now());if(environment_sync_enabled())client.withdraw_environment(Clock::now());if(wanted_hud_enabled())client.withdraw_wanted(Clock::now());suspend_minigames();suspend_trainer();return;}
  const n::Ped me=n::GetPlayerChar(player);
  if(!me||!n::DoesCharExist(me)){clear_peer_map();client.observe_mission_participation(false,Clock::now());if(environment_sync_enabled())client.withdraw_environment(Clock::now());if(wanted_hud_enabled())client.withdraw_wanted(Clock::now());suspend_minigames();suspend_trainer();return;}
  const bool participation_alive=n::handler(0x12AE0E27u)&&n::handler(0x6A6B4F18u)&&!n::IsPlayerDead(player)&&!n::IsCharDead(me);
  const bool participation_ready=participation_alive&&n::handler(0x30CD2F1Fu)&&n::invoke<bool>(0x30CD2F1Fu,player);
  // A guest must still be on foot to report an attributed hit. The host
  // only receives an event targeting a proven mission NPC, not its own car.
  const bool combat_participation_ready=participation_ready&&n::handler(0x71184DA3u)&&n::handler(0x3E251ADEu)&&!n::IsCharInAnyCar(me)&&!n::IsPedRagdoll(me);
  const auto combat_sample=client.story(Clock::now());
  auto host_combat_ready=[&](){
    const auto at=Clock::now();const auto current=client.story(at);
    if(!menu.active()||!client.connected(at)||!client.identity()||combat_sample.id!=client.identity()||!combat_sample.active||
       !combat_sample.epoch||current.id!=combat_sample.id||current.epoch!=combat_sample.epoch||!current.active||
       current.seen==Clock::time_point{}||at<current.seen||at-current.seen>std::chrono::milliseconds(750)||client.terminal_attempt(at))return false;
    for(uint32_t hash:{0x46531797u,0x08274BA4u,0x12AE0E27u,0x6A6B4F18u,0x30CD2F1Fu,0x71184DA3u,0x3E251ADEu,0x2BC64736u})if(!n::handler(hash))return false;
    return me&&n::DoesCharExist(me)&&n::IsPlayerPlaying(player)&&!n::IsPlayerDead(player)&&!n::IsCharDead(me)&&
      n::invoke<bool>(0x30CD2F1Fu,player)&&!n::IsPedRagdoll(me)&&n::invoke<bool>(0x2BC64736u);
  };
  client.observe_mission_participation(combat_participation_ready||host_combat_ready(),Clock::now());
  auto p=n::GetCharCoordinates(me);Pose own{p.x,p.y,p.z,n::GetCharHeading(me)};
  if(!valid(own)){clear_peer_map();client.observe_mission_participation(false,Clock::now());if(environment_sync_enabled())client.withdraw_environment(Clock::now());if(wanted_hud_enabled())client.withdraw_wanted(Clock::now());suspend_minigames();LLMPRaceMarkerFrame({},false,Clock::now());suspend_trainer();return;}
  // Keep the existing full-replica gate for passenger/remote-car operations.
  // Read-only local driver reporting may use safe mode without allowing any
  // extra remote ped/vehicle creation, movement, collision or seat warping.
  const auto local_car=cars_ready&&n::IsCharInAnyCar(me)?n::StoreCarCharIsInNoSave(me):0;
  static EntityPoolReader guest_vehicle_pool{windows_entity_pools().vehicles};
  static AmbientVehicleAllocations guest_vehicle_allocations;
  static WindowsCanonicalIdentity canonical_identity;
  const bool canonical_enabled=windows_canonical_identity_enabled()&&full_replica&&!llmp_community_requested();
  auto vehicle_identity_now=frame_now; // scope callback is declared before the current network tick
  const auto guest_vehicle_cut=[&](){return guest_vehicle_pool.allocation_cut(windows_guest_read);};
  const auto guest_vehicle_unchanged=[&](const EntityPoolCut& cut){return guest_vehicle_pool.unchanged(windows_guest_read,cut);};
  static EntityPoolReader avatar_ped_pool{windows_entity_pools().peds};
  const auto avatar_ped_cut=[&](){return driver_birth_cut(avatar_ped_pool,windows_guest_read,[&](uint32_t h){return n::DoesCharExist(n::Ped(h));},uint32_t(me));};
  guest_vehicle_allocations.prune(guest_vehicle_cut());
  auto parked_vehicle_position=[&](uint32_t h){
    const float nan=std::nanf("");Pose p{nan,nan,nan,nan};
    if(n::handler(0x2D432EABu)&&n::handler(0x46803CFAu)){n::invoke(0x2D432EABu,n::Vehicle(h),&p.x,&p.y,&p.z);n::invoke(0x46803CFAu,n::Vehicle(h),&p.h);}
    return p;
  };
  const auto traffic_seat_read=[&](uint32_t car,uint8_t seat)->std::optional<uint32_t>{
    for(uint32_t hash:{0x67A42263u,0x22457083u,0x554014F1u,0x1BDA0DA5u,0x5E756B51u,0x46531797u})if(!n::handler(hash))return std::nullopt;
    const auto v=n::Vehicle(car);if(!n::DoesVehicleExist(v))return std::nullopt;
    const auto at=reciprocal_traffic_seat(seat,
      [&]()->std::optional<uint32_t>{n::Ped d=-1;n::invoke(0x22457083u,v,&d);if(d<0)return std::nullopt;return uint32_t(d);},
      [&](){uint32_t count=0xffffffffu;n::invoke(0x554014F1u,v,&count);return count;},
      [&](uint32_t s)->std::optional<bool>{return n::IsCarPassengerSeatFree(v,s);},
      [&](uint32_t s)->std::optional<uint32_t>{const auto d=n::GetCharInCarPassengerSeat(v,s);if(d<=0)return std::nullopt;return uint32_t(d);},
      [&](uint32_t h){return n::DoesCharExist(n::Ped(h));});
    return n::DoesVehicleExist(v)?at:std::nullopt;
  };
  struct {std::function<bool()> natives;std::function<uint64_t(uint32_t)> scope;std::function<std::optional<uint32_t>(uint32_t)> driver;std::function<uint32_t(uint32_t,uint32_t)> make;std::function<bool(uint32_t)> streaming;std::function<uint32_t(uint32_t,uint32_t)> model;std::function<void(uint32_t)> prepare,drop;std::function<EntityPoolLayout(uint32_t)> proof;} traffic_driver_ops{
    []{for(uint32_t h:{0x2702274Du,0x22457083u,0x46531797u,0x0A3D60CEu,0x37C85316u,0x6A6B4F18u,0x71184DA3u,0x21CC647Fu,0x76247429u,0x2A58578Bu,0x0E3B49BFu,0x67A42263u,0x5FF84497u})if(!n::handler(h))return false;return true;},
    [&](uint32_t h)->uint64_t{const auto car=n::Vehicle(h);if(!n::handler(0x67A42263u)||!n::handler(0x5FF84497u)||!n::DoesVehicleExist(car))return 0;const auto model=n::GetCarModel(car);const auto cut=guest_vehicle_cut();if(!guest_vehicle_allocations.verify(h,model,cut,vehicle_identity_now)||!guest_vehicle_unchanged(cut)){guest_vehicle_allocations.abandon(h);return 0;}const auto at=parked_vehicle_position(h);if(!guest_vehicle_unchanged(cut)){guest_vehicle_allocations.abandon(h);return 0;}return parked_visuals.vehicle_scope(h,model,at);},
    [&](uint32_t car)->std::optional<uint32_t>{return traffic_seat_read(car,0);},
    [&](uint32_t car,uint32_t model)->uint32_t{
      if(!ordinary_ped_model_allowed(model)||!n::IsModelInCdimage(model)||!n::IsThisModelAPed(model))return 0;
      std::optional<HostIdentityRow> canonical_row;if(canonical_enabled){const auto scope=traffic_driver_ops.scope(car);const auto who=client.host_seat(scope,0,vehicle_identity_now);if(who)canonical_row=canonical_identity.seat(*who);if(!canonical_row||canonical_row->model!=model||!canonical_identity.can_birth(*canonical_row))return 0;}
      n::RequestModel(model);if(!n::HasModelLoaded(model))return 0;
      EntityPoolReader pool{windows_entity_pools().peds};const auto has=[](uint32_t h){return n::DoesCharExist(n::Ped(h));};const auto before=driver_birth_cut(pool,windows_guest_read,has,uint32_t(me));if(!before.complete())return 0;
      n::Ped d=-1;n::invoke(0x2702274Du,n::Vehicle(car),n::kPedTypeCivMale,model,&d);n::MarkModelAsNoLongerNeeded(model);if(!d)return 0;
      const auto after=driver_birth_cut(pool,windows_guest_read,has,uint32_t(me));if(!driver_birth_matches(before,after,uint32_t(d)))return 0xffffffffu;
      if(canonical_enabled){const auto actual=traffic_seat_read(car,0);if(!canonical_row||!actual||*actual!=uint32_t(d)||n::GetCharModel(d)!=model||!pool.unchanged(windows_guest_read,after)||!canonical_identity.birth(*canonical_row,uint32_t(d),EntityPoolReader::identity(after),vehicle_identity_now))return 0xffffffffu;}return uint32_t(d);},
    [](uint32_t model){return ordinary_ped_model_allowed(model)&&n::IsModelInCdimage(model)&&n::IsThisModelAPed(model)&&!n::HasModelLoaded(model);},
    [&](uint32_t car,uint32_t h)->uint32_t{const auto ped=n::Ped(h);if(!h||ped==me||ambient_peds.uses(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;})||!n::DoesCharExist(ped)||n::invoke<bool>(0x37C85316u,ped)||n::IsCharDead(ped)||!n::IsCharInAnyCar(ped)||uint32_t(n::StoreCarCharIsInNoSave(ped))!=car)return 0;return n::GetCharModel(ped);},
    [](uint32_t ped){n::SetBlockingOfNonTemporaryEvents(n::Ped(ped),true);n::SetCharInvincible(n::Ped(ped),true);},
    [](uint32_t ped){n::Ped p=n::Ped(ped);n::DeleteChar(p);},
      [&](uint32_t ped)->EntityPoolLayout{
      EntityPoolReader pool{windows_entity_pools().peds};const auto has=[](uint32_t h){return n::DoesCharExist(n::Ped(h));};const auto cut=driver_birth_cut(pool,windows_guest_read,has,uint32_t(me));
      if(!cut.complete()||!cut.contains(ped)||!has(ped)||!pool.unchanged(windows_guest_read,cut))return {};return EntityPoolReader::identity(cut);}};
  // Never ask who sits in a free seat: that native answers with garbage.
  TrafficPassengerOps traffic_passenger_ops{traffic_driver_ops,
    [&](uint32_t car,uint8_t seat)->std::optional<uint32_t>{return seat?traffic_seat_read(car,seat):std::nullopt;},
    [&](uint32_t car,uint8_t seat,uint32_t model)->uint32_t{
      if(!n::handler(0x442B1C1Du)||!ordinary_ped_model_allowed(model)||!n::IsModelInCdimage(model)||!n::IsThisModelAPed(model))return 0;
      std::optional<HostIdentityRow> canonical_row;if(canonical_enabled){const auto scope=traffic_driver_ops.scope(car);const auto who=client.host_passenger(scope,seat,vehicle_identity_now);if(who)canonical_row=canonical_identity.seat(*who);if(!canonical_row||canonical_row->model!=model||!canonical_identity.can_birth(*canonical_row))return 0;}
      n::RequestModel(model);if(!n::HasModelLoaded(model))return 0;
      EntityPoolReader pool{windows_entity_pools().peds};const auto has=[](uint32_t h){return n::DoesCharExist(n::Ped(h));};const auto before=driver_birth_cut(pool,windows_guest_read,has,uint32_t(me));if(!before.complete())return 0;
      n::Ped d=-1;n::invoke(0x442B1C1Du,n::Vehicle(car),n::kPedTypeCivMale,model,uint32_t(seat-1),&d);n::MarkModelAsNoLongerNeeded(model);if(!d)return 0;
      const auto after=driver_birth_cut(pool,windows_guest_read,has,uint32_t(me));if(!driver_birth_matches(before,after,uint32_t(d)))return 0xffffffffu;
      if(canonical_enabled){const auto actual=traffic_seat_read(car,seat);if(!canonical_row||!actual||*actual!=uint32_t(d)||n::GetCharModel(d)!=model||!pool.unchanged(windows_guest_read,after)||!canonical_identity.birth(*canonical_row,uint32_t(d),EntityPoolReader::identity(after),vehicle_identity_now))return 0xffffffffu;}return uint32_t(d);},
      [&](uint32_t ped)->EntityPoolLayout{
      EntityPoolReader pool{windows_entity_pools().peds};const auto has=[](uint32_t h){return n::DoesCharExist(n::Ped(h));};const auto cut=driver_birth_cut(pool,windows_guest_read,has,uint32_t(me));
      if(!cut.complete()||!cut.contains(ped)||!has(ped)||!pool.unchanged(windows_guest_read,cut))return {};return EntityPoolReader::identity(cut);}};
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
  auto now=Clock::now();vehicle_identity_now=now;
  auto trainer_key=[&](int vk){return !mini.open()&&!f3&&(!f10||f4)&&trainer_edges.window&&trainer_edges.window==LLMPTrainerFocusedWindow()&&(vk==VK_F4?f4:trainer_input.pressed(vk));};
  // On LAN, process queued relay permissions before executing the F4 action.
  // Offline frame remains independent; never process a menu action twice.
  const bool network_trainer=menu.active()||client.connected(now);
  auto trainer_frame=[&](){
   trainer.update_session(client,menu,me,player,now);avatar_guard.refreshed=true;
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
    blip_natives=bool(n::handler(0x3E7D3074u))&&bool(n::handler(0x3D91564Eu))&&bool(n::handler(0x590A6FF4u))&&bool(n::handler(0x7BBF3625u))&&bool(n::handler(0x3ACC1794u))&&bool(n::handler(0x6A90123Du))&&bool(n::handler(0x1D8800E3u))&&bool(n::handler(0x2ED90276u));
    tag_native=bool(n::handler(0x287A49A5u))&&bool(n::handler(0x25271044u));
    if(!radar_native||!blip_natives||!tag_native)log::warn("LLMP: some player HUD natives are unavailable; retrying");
  }
  if(menu.active()&&radar_native)n::invoke(0x17920FA7,true);
  auto ped_identity=[&](const Avatar& a){if(!a.ped||a.ped==me)return ReplicaIdentity::Gone;if(!a.id||!a.model||!n::handler(0x46531797u)||!n::handler(0x0A3D60CEu)||!n::handler(0x37C85316u))return ReplicaIdentity::Unknown;if(!n::DoesCharExist(a.ped))return ReplicaIdentity::Gone;const auto model=n::GetCharModel(a.ped);if(!model)return ReplicaIdentity::Unknown;if(model!=a.model||n::invoke<bool>(0x37C85316u,a.ped))return ReplicaIdentity::Gone;return ReplicaIdentity::Owned;};
  auto car_identity=[&](const Avatar& a){if(!a.car)return ReplicaIdentity::Gone;if(!car_natives||!a.id||!car_hash(a.car_kind)||!n::handler(0x67A42263u)||!n::handler(0x5FF84497u))return ReplicaIdentity::Unknown;if(!n::DoesVehicleExist(a.car))return ReplicaIdentity::Gone;const auto model=n::GetCarModel(a.car);if(!model)return ReplicaIdentity::Unknown;return model==car_hash(a.car_kind)?ReplicaIdentity::Owned:ReplicaIdentity::Gone;};
  auto ours=[&](const Avatar& a){return !a.ped_retire.active&&!a.car_retire.active&&ped_identity(a)==ReplicaIdentity::Owned;};
  auto car_ours=[&](const Avatar& a){return !a.ped_retire.active&&!a.car_retire.active&&car_identity(a)==ReplicaIdentity::Owned;};
  auto driver_attached=[&](const Avatar& a){return car_ours(a)&&ours(a)&&n::GetDriverOfCar(a.car)==a.ped&&n::IsCharInAnyCar(a.ped)&&n::StoreCarCharIsInNoSave(a.ped)==a.car;};
  auto raw_seats=[&](n::Vehicle v){uint32_t count=0xffffffffu;if(v&&n::handler(0x67A42263u)&&n::handler(0x554014F1u)&&n::DoesVehicleExist(v))n::invoke(0x554014F1u,v,&count);return count;};
  [[maybe_unused]] auto max_seats=[&](n::Vehicle v){const auto count=raw_seats(v);return count<=8u?count:0u;};
  auto seat_of=[&](n::Vehicle v,n::Ped p)->uint32_t{
    if(!v||!n::DoesVehicleExist(v)||!n::handler(0x1BDA0DA5u)||!n::handler(0x5E756B51u))return 0;
    for(uint32_t s=0;s<max_seats(v);++s)
      if(!n::IsCarPassengerSeatFree(v,s)&&n::GetCharInCarPassengerSeat(v,s)==p)return s+1;
    return 0;
  };
  if(cars_ready&&local_car){
    for(const auto& a:avatars)if(a.car==local_car&&a.id&&driver_attached(a)){
      if(!std::any_of(client.peers.begin(),client.peers.end(),[&](const auto& peer){return fresh_remote_driver(peer,a.id,a.car_kind,now);}))continue;
      const uint32_t seat=seat_of(a.car,me);
      if(seat){auto v=n::GetCarCoordinates(a.car);own={v.x,v.y,v.z,n::GetCarHeading(a.car),a.car_kind,a.id,seat};}
      break;
    }
  }
  {const uint32_t driven=driver_seats.enter(driving(own)?uint32_t(local_car):0u,own.car);
   // A passenger names the car it sits in, and only while its driver still does.
   if(!own.seat)own.vehicle=driven;
   else for(const auto& a:avatars)if(a.id==own.owner&&uint32_t(a.car)==uint32_t(local_car))for(const auto& peer:client.peers)if(peer.id==a.id&&peer.goal.vehicle&&peer.goal.vehicle==a.car_serial)own.vehicle=a.car_serial;}
  // Name the actual verified driver instance before timing this ride.
  if(own.seat&&own.vehicle&&client.vehicle_identity_ready(now)){if(riding_session!=client.identity()||riding!=own.owner||riding_seat!=own.seat||riding_kind!=own.car||riding_vehicle!=own.vehicle){riding_session=client.identity();riding=own.owner;riding_seat=own.seat;riding_kind=own.car;riding_vehicle=own.vehicle;ride_since=now;}}else{riding=riding_session=0;riding_seat=riding_kind=riding_vehicle=0;ride_since={};}
  if(menu.active())client.tick(own,now,menu.target().ip.c_str(),menu.target().port);
  guest_mission_gate().frame(host_story_guard_enabled(),menu.active(),client.connected(now),client.identity(),client.story(now));
  if(menu.active()&&n::handler(0x2BC64736u)){const bool active=n::invoke<bool>(0x2BC64736u);guest_mission_gate().observe_local_story(true,active);client.send_story_sample(active,now);client.send_mission_candidate(mission_observation().candidate(active,now),now);}
  // The local interior handle only detects continuity; it is not a shared
  // identity. Unsafe/unknown local scenes do not mutate mission visuals.
  static const uint32_t interior_scene=interior_scene_native([&](uint32_t h){return bool(n::handler(h));});
  uint32_t guest_interior=0xffffffffu;
  bool guest_scene_read=participation_alive;
  for(uint32_t h:{0x028227F7u,0x2BC64736u,0x59EE3A11u,interior_scene,0x6C4568A7u,0x5DE43980u,0x4ECE1AD2u})if(!n::handler(h))guest_scene_read=false;
  const bool guest_scene_clear=guest_scene_read&&!n::invoke<bool>(0x59EE3A11u)&&!n::invoke<bool>(interior_scene)&&!n::invoke<bool>(0x6C4568A7u)&&!(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))&&!scene_camera_observation().local_scene();
  if(guest_scene_clear)n::invoke(0x028227F7u,me,&guest_interior);
  const bool guest_cleanup_ready=guest_scene_clear&&guest_interior!=0xffffffffu&&n::GetPlayerChar(player)==me&&n::DoesCharExist(me);
  const auto guest_scope=client.observed_mission_scope(now);
  guest_mission_visual_gate().frame(guest_cleanup_ready&&participation_ready&&n::invoke<bool>(0x30CD2F1Fu,player)&&!n::invoke<bool>(0x2BC64736u)&&menu.active()&&client.connected(now)&&guest_mission_gate().confirmed_guest()&&!client.terminal_attempt(now),
    {client.identity(),guest_scope.id,guest_scope.epoch,guest_scope.seq,uint32_t(me),guest_interior},now);
  story_visual_frame.refreshed=true;
  const auto guest_visual=[&](const auto& snapshot){return guest_mission_visual_gate().allows(snapshot.id,snapshot.epoch,snapshot.candidate_revision,snapshot.seen,now);};

  if(network_trainer)trainer_frame();
  // No unsafe full-replica activation here: only the existing supported
  // driver pose path can choose or advance race checkpoints.
  const bool online_connected=menu.active()&&client.connected(now);
  const auto modules=online_connected?client.modules(now):ModuleState{};
  const auto local_online_access=(mini.open()||online_race_marker().engaged()||modules.supported)?LLMPMiniAccess(false,me):MiniAccess::Unavailable;
  const bool online_allowed=online_connected&&local_online_access==MiniAccess::Ready;
 const bool cargo_driver=online_allowed&&local_driver_wire_capable&&driver_capture.handle&&cargo_model_allowed(driver_capture.model)&&(own.car==0||own.car==car_id(driver_capture.model));
 if(menu.active())client.send_cargo_driver(cargo_driver?driver_capture.handle:0,cargo_driver?driver_capture.model:0,now);
 uint32_t taxi_handle=0;
 if(online_allowed&&local_driver_wire_capable&&driver_capture.reportable&&own.car==8&&driving(own)&&driver_capture.model==llmp_native::model_hash("taxi")){
  const auto verify=read_local_driver(local_driver_natives,static_cast<uint32_t>(me),driver_ops);
  if(verify.handle==driver_capture.handle&&verify.reportable&&verify.model==driver_capture.model)taxi_handle=verify.handle;
 }
 if(menu.active())client.send_taxi_driver(taxi_handle,taxi_handle?llmp_native::model_hash("taxi"):0,own,now);
  const bool driver_pose=local_driver_wire_capable&&driver_capture.reportable&&driving(own)&&valid(own);
  if(draw_ready&&(menu.active()||client.connected(now))){
   reset_text_state();
   mini.frame_online(now,local_online_access,modules,client.identity(),local_driver_wire_capable,driver_pose,{own.x,own.y,own.z},mini_input,f3,
    [&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){return client.send_module(cmd,now,mask,laps,points);},draw_rect,draw_text,cargo_driver,taxi_handle!=0);
  }
  LLMPRaceMarkerFrame(modules,online_allowed,now);
  draw_cops_target_frame(online_allowed&&!llmp_community_requested(),modules,client.identity(),own,client.peers,now,bool(n::handler(checkpoint_draw_native)),
    [&](uint64_t id){return client.world_entity(id);},
    [](ModulePoint p,float radius,unsigned r,unsigned gr,unsigned b){n::invoke(checkpoint_draw_native,p.x,p.y,p.z,radius,r,gr,b);});
  if(draw_ready&&online_allowed&&!menu.open()&&!trainer.shown&&!f4&&!mini.open()){
   reset_text_state();
   draw_online_minigame_hud(modules,client.identity(),local_driver_wire_capable,driver_pose,now,[&](uint64_t id){return client.peer_nickname(id);},draw_rect,draw_text);
  }
  static ModuleGpsGate module_gps_gate;
  const bool module_gps_allowed=module_gps_gate.allow(online_connected,client.identity(),modules,local_online_access==MiniAccess::Ready,now);
  if(mission_checkpoints_enabled()){
    auto& observation=mission_checkpoint_observation();
    const auto story=client.story(now);const bool ready=n::handler(0x2BC64736u)&&n::handler(checkpoint_draw_native);
    const bool active=ready&&n::invoke<bool>(0x2BC64736u);const auto candidate=mission_observation().candidate(active,now);
    const bool allowed=ready&&menu.active()&&client.connected(now)&&!client.terminal_attempt(now);
    observation.frame(allowed&&active&&story.id==client.identity(),story,candidate,client.route_candidate_revision(candidate,now),now);
    client.send_mission_checkpoints(candidate,observation.snapshot(now),now);
    const bool clear_scene=n::handler(interior_scene)&&n::handler(0x6C4568A7u)&&n::handler(0x5DE43980u)&&n::handler(0x4ECE1AD2u)&&!n::invoke<bool>(interior_scene)&&!n::invoke<bool>(0x6C4568A7u)&&!(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u));
    const auto checkpoint_snapshot=client.mission_checkpoints(now);
    draw_mission_checkpoints(allowed&&clear_scene&&!active&&participation_ready&&story.id&&story.id!=client.identity()&&guest_mission_gate().confirmed_guest()&&!scene_camera_observation().local_scene()&&guest_visual(checkpoint_snapshot),checkpoint_snapshot,own,now,
      [&](const MissionCheckpoint& p){n::invoke(checkpoint_draw_native,p.pose.x,p.pose.y,p.pose.z,p.radius,p.r,p.g,p.b);});
  }
  if(scene_camera_enabled()){
    auto& observation=scene_camera_observation();
    bool ready=observation.available();for(uint32_t h:{0x46953225u,0x348D7AF5u,0x60C22E93u,0x51A06698u,0x7BF4652Du,0x694A0DC1u,0x43E42686u,0x3EBE11B9u,0x14334EEEu,0x152F6314u,0x746744D1u,0x55D470C2u,0x2BC64736u})if(!n::handler(h))ready=false;
    if(ready){
      const auto story=client.story(now);const bool active=n::invoke<bool>(0x2BC64736u);
      SceneCamera sample{};
      const auto candidate=mission_observation().candidate(active,now);
      const auto revision=menu.active()&&client.connected(now)&&active&&!client.terminal_attempt(now)?client.route_candidate_revision(candidate,now):0;
      observation.scope(story.id,story.epoch,revision);
      const auto camera=observation.verified_camera(candidate,revision);
      if(camera&&n::invoke<bool>(0x46953225u,camera)&&n::invoke<bool>(0x348D7AF5u,camera)){
        sample.candidate=candidate;sample.candidate_revision=revision;sample.pose.fill(std::numeric_limits<float>::quiet_NaN());
        n::invoke(0x60C22E93u,camera,&sample.pose[0],&sample.pose[1],&sample.pose[2]);n::invoke(0x51A06698u,camera,&sample.pose[3],&sample.pose[4],&sample.pose[5]);n::invoke(0x7BF4652Du,camera,&sample.pose[6]);
      }
      client.send_verified_scene_camera(sample,now);
      auto apply=[&](uint32_t h,const SceneCamera& c){n::invoke(0x152F6314u,h,c.pose[0],c.pose[1],c.pose[2]);n::invoke(0x746744D1u,h,c.pose[3],c.pose[4],c.pose[5]);n::invoke(0x55D470C2u,h,c.pose[6]);};
      auto camera_matches=[&](uint32_t h,const SceneCamera& expected,bool active_camera){
        if(!h||!n::invoke<bool>(0x46953225u,h)||n::invoke<bool>(0x348D7AF5u,h)!=active_camera)return false;
        SceneCamera observed=expected;observed.pose.fill(std::numeric_limits<float>::quiet_NaN());
        n::invoke(0x60C22E93u,h,&observed.pose[0],&observed.pose[1],&observed.pose[2]);n::invoke(0x51A06698u,h,&observed.pose[3],&observed.pose[4],&observed.pose[5]);n::invoke(0x7BF4652Du,h,&observed.pose[6]);
        return scene_camera_pose_matches(expected,observed)&&n::invoke<bool>(0x46953225u,h)&&n::invoke<bool>(0x348D7AF5u,h)==active_camera;
      };
      const auto view=client.verified_scene_camera(now);const bool local_scene=observation.local_scene();
      scene_camera_spectator().tick(guest_cleanup_ready&&participation_ready&&guest_visual(view)&&menu.active()&&client.connected(now)&&story.id&&story.id!=client.identity()&&!active&&guest_mission_gate().confirmed_guest()&&n::handler(0x71184DA3u)&&!n::IsCharInAnyCar(me),local_scene,view,own,now,
        [&](uint32_t h,const SceneCamera& expected){return camera_matches(h,expected,true);},
        [&](const SceneCamera& c){uint32_t h=0xffffffffu;n::invoke(0x694A0DC1u,14,&h);if(!h||h==0xffffffffu||!n::invoke<bool>(0x46953225u,h)||n::invoke<bool>(0x348D7AF5u,h))return uint32_t(0);apply(h,c);if(!camera_matches(h,c,false))return uint32_t(0);n::invoke(0x43E42686u,h,true);if(!camera_matches(h,c,true))return uint32_t(0);n::invoke(0x3EBE11B9u,true,true);return h;},apply,
        [&](uint32_t h,bool restore){if(restore&&guest_cleanup_ready&&!observation.local_scene())n::invoke(0x3EBE11B9u,false,false);n::invoke(0x43E42686u,h,false);n::invoke(0x14334EEEu,h);},guest_cleanup_ready||local_scene);
    }else scene_camera_spectator().suspend();
  }
  if(save_event_audit_enabled()){
    const auto event=save_event_observation().frame(true,menu.active()&&client.connected(now),client.identity(),client.story(now),now);
    if(event.stage!=SaveAuditStage::None)log::info("LLMP save-audit event: role={} stage={}",save_audit_role(event.role),save_audit_stage(event.stage));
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
  
  if(mission_results_enabled()){
    const bool local_state_known=bool(n::handler(0x2BC64736u));
      const bool local_active=local_state_known&&n::invoke<bool>(0x2BC64736u);
    const auto story=client.story(now);auto& observation=mission_result_observation();
    const auto candidate=mission_observation().candidate(local_active,now);
    observation.frame(client.identity(),story,mission_result_hooks_available()&&menu.active()&&client.connected(now),local_active,now,candidate,local_state_known,client.route_candidate_revision(candidate,now),true);
    if(menu.active())client.send_verified_mission_result(observation.publication(story,now),now);
    const auto result=client.verified_mission_result(now);
    if(draw_ready&&result.status&&result.id!=client.identity()&&!menu.open()&&!trainer.shown&&!mini.open()){
      draw_rect(.29f,.08f,.42f,.035f,22,23,25,220);
      draw_text(.30f,.088f,mission_result_label(result,czech_ui()),.26f,result.status==1?130:240,result.status==1?220:180,90);
    }
  }
  if(mission_actors_enabled()){
    const bool local_active=n::handler(0x2BC64736u)&&n::invoke<bool>(0x2BC64736u);
    const auto story=client.story(now);
    auto& observation=mission_actor_observation();
    const auto candidate=mission_observation().candidate(local_active,now);
    observation.hold(true);observation.frame(client.identity(),story,menu.active()&&client.connected(now)&&local_active&&!client.terminal_attempt(now),candidate,client.route_candidate_revision(candidate,now),now,mission_attempt().frame(bool(n::handler(0x2BC64736u)),local_active,mission_result_observation().local_attempt_terminal(),mission_observation().launch_witness()));
      observation.startup_frame(client.identity(),story,menu.active()&&client.connected(now)&&n::handler(0x2BC64736u)&&!client.terminal_attempt(now),local_active,candidate,client.route_candidate_revision(candidate,now),mission_observation().launch_witness(),now);
    if(menu.active()&&client.actors_due(now)){
      std::vector<MissionActor> actors;
      if(local_active&&story.active&&story.id==client.identity()&&!client.terminal_attempt(now)&&n::handler(0x590A6FF4u)&&n::handler(0x5FD47B45u)&&n::handler(0x566D04C2u)&&n::handler(0x6A6B4F18u)){
        actors=observation.snapshot(candidate,[&](const MissionActorRef& ref,MissionActor& a){
          if(!n::invoke<bool>(0x590A6FF4u,ref.blip)||n::invoke<uint32_t>(ref.kind==ActorPed?0x5FD47B45u:0x566D04C2u,ref.blip)!=ref.entity)return ActorVisibility::Gone;
          if(!n::handler(0x1B731C3Fu))return ActorVisibility::Hidden;
          if(n::invoke<uint32_t>(0x1B731C3Fu,ref.blip)!=2)return ActorVisibility::Hidden;
          const uint32_t h=ref.entity;
          if(ref.kind==ActorPed){
            if(h==uint32_t(me)||!n::DoesCharExist(h))return ActorVisibility::Gone;
            for(const auto& peer:avatars)if(peer.ped==h)return ActorVisibility::Gone;
            a.model=n::GetCharModel(h);const auto pos=n::GetCharCoordinates(h);a.pose={pos.x,pos.y,pos.z,n::GetCharHeading(h)};
            // The upstream wrapper prezeros the output, masking a no-write read.
            if(!n::handler(0x4B6C2256u)||!n::handler(0x6A6B4F18u))return ActorVisibility::Hidden;
            uint32_t health=0xffffffffu;n::invoke(0x4B6C2256u,h,&health);
            if(health>65535u)return ActorVisibility::Hidden;
            const bool dead=n::IsCharDead(h);if(!dead&&!health)return ActorVisibility::Hidden;
            a.health=uint16_t(health);
            if(!dead){
              a.flags=ActorAlive;if(!n::IsCharInAnyCar(h)){
                a.flags|=ActorVisual;
                if(mission_combat_enabled()&&n::handler(0x59B425DAu)&&n::handler(0x05801768u)&&n::handler(0x6045426Eu)&&n::handler(0x37C85316u)&&
                   n::invoke<bool>(0x05801768u,h)&&!n::invoke<bool>(0x37C85316u,h)){
                  int color=-1;n::invoke(0x59B425DAu,ref.blip,&color);if(color==1)a.flags|=ActorCombat;
                }
              }
            }
          }else{
            if(!car_natives||!n::handler(0x2AAB340Au)||!n::handler(0x4D417CD3u))return ActorVisibility::Hidden;
            if(!n::DoesVehicleExist(h))return ActorVisibility::Gone;
            for(const auto& peer:avatars)if(peer.car==h)return ActorVisibility::Gone;
            a.model=n::GetCarModel(h);const auto pos=n::GetCarCoordinates(h);a.pose={pos.x,pos.y,pos.z,n::GetCarHeading(h)};
            uint32_t health=0xffffffffu;n::invoke(0x4D417CD3u,h,&health);
            if(health>65535u)return ActorVisibility::Hidden;
            const bool dead=n::invoke<bool>(0x2AAB340Au,h);if(!dead&&!health)return ActorVisibility::Hidden;
            a.health=uint16_t(health);
            if(!dead){a.flags=ActorAlive;if(!(h==uint32_t(local_car)&&driving(own)))a.flags|=ActorVisual;}
          }
          return ActorVisibility::Visible;
        });
      }
      client.send_verified_mission_actors(actors,candidate,now);
    }
  }
  if(route_hints_enabled()){
    const bool local_active=n::handler(0x2BC64736u)&&n::invoke<bool>(0x2BC64736u);
    const auto candidate=mission_observation().candidate(local_active,now);
    auto& observation=mission_route_observation();const auto story=client.story(now);
    observation.hold(true);const auto route=observation.frame(menu.active()&&client.connected(now)&&story.id==client.identity()&&local_active&&!client.terminal_attempt(now),story,candidate,client.route_candidate_revision(candidate,now),now,mission_attempt().frame(bool(n::handler(0x2BC64736u)),local_active,mission_result_observation().local_attempt_terminal(),mission_observation().launch_witness()));
    if(menu.active()&&client.route_due(now)){
      Pose dest{};bool present=false;
      if(route&&n::handler(0x590A6FF4u)&&n::handler(0x4C1E75DBu)&&n::invoke<bool>(0x590A6FF4u,route)){
        const float nan=std::numeric_limits<float>::quiet_NaN();n::Vector3 v{nan,nan,nan};
        n::invoke(0x4C1E75DBu,route,&v);dest={v.x,v.y,v.z,0};present=valid(dest);
      }
      if(route&&!present)observation.forget(route);
      client.send_verified_mission_route(present,candidate,dest,now);
    }
  }
  const bool coordinate_read_natives=n::handler(0x590A6FF4u)&&n::handler(0x1B731C3Fu)&&n::handler(0x4C1E75DBu);
  auto read_coordinate=[&](uint32_t h,Pose& p,uint32_t& display)->CoordinateVisibility{
    if(!coordinate_read_natives)return CoordinateVisibility::Hidden;
    if(!h||!n::invoke<bool>(0x590A6FF4u,h))return CoordinateVisibility::Gone;
    display=n::invoke<uint32_t>(0x1B731C3Fu,h);if(display!=2)return CoordinateVisibility::Hidden;
    const float nan=std::numeric_limits<float>::quiet_NaN();n::Vector3 v{nan,nan,nan};
    n::invoke(0x4C1E75DBu,h,&v);p={v.x,v.y,v.z,0};return valid(p)?CoordinateVisibility::Visible:CoordinateVisibility::Hidden;
  };
  if(mission_coordinates_enabled()){
    const bool local_active=n::handler(0x2BC64736u)&&n::invoke<bool>(0x2BC64736u);const auto story=client.story(now);const auto candidate=mission_observation().candidate(local_active,now);
    auto& observation=mission_coordinate_observation();
    observation.hold(true);observation.frame(menu.active()&&client.connected(now)&&story.id==client.identity()&&local_active&&!client.terminal_attempt(now)&&coordinate_read_natives,story,candidate,client.route_candidate_revision(candidate,now),now,mission_attempt().frame(bool(n::handler(0x2BC64736u)),local_active,mission_result_observation().local_attempt_terminal(),mission_observation().launch_witness()));
    if(menu.active()&&client.coordinates_due(now)){
      auto points=observation.snapshot([&](uint32_t h,Pose& p){uint32_t display=0;return read_coordinate(h,p,display);});
      client.send_mission_coordinates(candidate,points,now);
    }
  }
  // Read only the actual host's local player wanted level. The guest merely
  // polls a labelled observation; no police spawn, wanted/health/AI effect.
  if(wanted_hud_enabled()){
    const auto story=client.story(now);
    bool native_ready=true;for(uint32_t h:{interior_scene,0x6C4568A7u})if(!n::handler(h)){native_ready=false;break;}
    const auto access=native_ready?LLMPMiniAccess(false,me):MiniAccess::Unavailable;
    const bool clear_scene=native_ready&&!n::invoke<bool>(interior_scene)&&!n::invoke<bool>(0x6C4568A7u);
    const bool allowed=environment_allowed({menu.active()&&client.connected(now),access==MiniAccess::Ready,story.id&&!story.active,clear_scene,
      !trainer.shown&&!f4,!mini.open()&&!f3&&!modules.race_active&&!minigame_active(),native_ready});
    if(!allowed)client.withdraw_wanted(now);
    else if(client.wanted_due(now)){
      uint32_t level=0xffffffffu;
      if(story.id==client.identity()&&n::handler(0x12AA6D71u))n::invoke(0x12AA6D71u,player,&level);
      client.send_wanted(story.id==client.identity()&&valid_wanted_level(level),level,now);
    }
    if(shared_law_enabled()){
      static GuestLaw guest_law;static HostLaw host_law;
      const auto law_ready=[&](){
        if(!allowed||!participation_ready||!guest_cleanup_ready||guest_interior!=0||!me||!menu.active()||menu.open()||trainer.shown||f4||mini.open()||f3||minigame_active()||!environment_module_clear(modules)||scene_camera_observation().local_scene())return false;
        const auto at=Clock::now();const auto current=client.story(at);
        if(!client.connected(at)||!client.identity()||!story.id||current.id!=story.id||current.epoch!=story.epoch||current.active||!current.epoch||current.seen==Clock::time_point{}||at<current.seen||at-current.seen>=std::chrono::seconds(3)||!environment_module_clear(client.modules(at)))return false;
        for(uint32_t h:{0x62E319C6u,0x12AA6D71u,0x60C80EC9u,0x705A6ED9u,0x205622ACu,0x2BC64736u,0x511454A9u,0x46531797u,0x08274BA4u,0x12AE0E27u,0x6A6B4F18u,0x30CD2F1Fu,0x028227F7u,0x59EE3A11u,interior_scene,0x6C4568A7u,0x5DE43980u,0x4ECE1AD2u})if(!n::handler(h))return false;
        if(n::GetPlayerId()!=player||n::GetPlayerChar(player)!=me||!n::DoesCharExist(me)||!n::IsPlayerPlaying(player)||n::IsPlayerDead(player)||n::IsCharDead(me)||!n::invoke<bool>(0x30CD2F1Fu,player)||n::invoke<bool>(0x2BC64736u)||n::invoke<bool>(0x59EE3A11u)||n::invoke<bool>(interior_scene)||n::invoke<bool>(0x6C4568A7u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u)))return false;
        uint32_t interior=0xffffffffu;n::invoke(0x028227F7u,me,&interior);return interior==0&&n::GetPlayerChar(player)==me&&n::DoesCharExist(me);
      };
      const auto read_law_stars=[&]()->std::optional<uint8_t>{if(!law_ready())return std::nullopt;uint32_t level=0xffffffffu;n::invoke(0x12AA6D71u,player,&level);if(!valid_wanted_level(level)||!law_ready())return std::nullopt;return uint8_t(level);};
      const auto guest_law_near=[&](){
          if(!law_ready()||story.id==client.identity())return false;
          if(!n::handler(0x2B5C06E6u))return false;
        const float nan=std::nanf("");Pose local{nan,nan,nan,0};n::invoke(0x2B5C06E6u,me,&local.x,&local.y,&local.z);
          const auto at=Clock::now();const auto current=client.story(at);
          if(!valid(local)||!client.connected(at)||current.id!=story.id||current.epoch!=story.epoch||current.active)return false;
          const Remote* host=nullptr;for(const auto& r:client.peers)if(r.id==current.id){if(host)return false;host=&r;}
          if(!host||!valid(host->goal)||!remote_pose_fresh(host->seen,at))return false;
          const double dx=double(local.x)-host->goal.x,dy=double(local.y)-host->goal.y,dz=double(local.z)-host->goal.z;
          return dx*dx+dy*dy+dz*dz<=150.0*150.0;
        };
      const auto stars=read_law_stars();const bool law=stars.has_value();
      guest_law.tick(law,client.identity(),story,stars,client.crime_receipt(),now,[&](const CrimeReport& c){if(guest_law_near())client.send_crime(c,now);},[&]()->bool{const auto current=read_law_stars();if(!current||current!=stars||!*current||!guest_law_near())return false;n::invoke(0x205622ACu,player);return true;});
      host_law.tick(law,client.identity(),story,stars,client.take_crimes(),now,[&](uint8_t level)->bool{const auto current=read_law_stars();if(!current||*current>=level||!valid_wanted_level(level))return false;n::invoke(0x60C80EC9u,player,uint32_t(level));if(law_ready())n::invoke(0x705A6ED9u,player);return true;},[&](const CrimeReport& c){const auto current=read_law_stars();if(current&&*current>=c.level)client.confirm_crime(c,now);});
    }
    if(allowed&&draw_ready&&!menu.open()){
      reset_text_state();draw_host_wanted_hud(client.host_wanted(now),czech_ui(),draw_rect,draw_text);
    }
  }
  static EnvironmentFollower environment_follower;
  if(environment_sync_enabled()){
    const auto story=client.story(now);
    const bool hosting=story.id&&story.id==client.identity();
    const uint64_t env_self=client.identity();
    const auto environment_ready=[&](){
      if(!env_self||!me||!participation_ready||!guest_cleanup_ready||!menu.active()||menu.open()||trainer.shown||f4||trainer.weather>=0||
         mini.open()||f3||minigame_active()||scene_camera_observation().local_scene())return false;
      const auto at=Clock::now();const auto current=client.story(at);
      if(!client.connected(at)||client.identity()!=env_self||!story.id||current.id!=story.id||current.epoch!=story.epoch||current.active||!current.epoch||
         current.seen==Clock::time_point{}||at<current.seen||at-current.seen>=std::chrono::seconds(3)||client.story_transition_pending()||!environment_module_clear(client.modules(at)))return false;
      for(uint32_t h:{0x62E319C6u,0x511454A9u,0x46531797u,0x08274BA4u,0x12AE0E27u,0x6A6B4F18u,0x30CD2F1Fu,0x2BC64736u,0x384B3876u,0x52100540u,0x5DE43980u,0x4ECE1AD2u,interior_scene,0x6C4568A7u})if(!n::handler(h))return false;
      return n::GetPlayerId()==player&&n::GetPlayerChar(player)==me&&n::DoesCharExist(me)&&n::IsPlayerPlaying(player)&&!n::IsPlayerDead(player)&&
        !n::IsCharDead(me)&&n::invoke<bool>(0x30CD2F1Fu,player)&&LLMPMiniAccess(false,me)==MiniAccess::Ready&&!n::invoke<bool>(interior_scene)&&
        !n::invoke<bool>(0x6C4568A7u)&&!(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))&&n::GetPlayerChar(player)==me&&n::DoesCharExist(me);
    };
    bool native_ready=true;for(uint32_t h:{0x2BC64736u,0x384B3876u,0x52100540u,0x5DE43980u,0x4ECE1AD2u,interior_scene,0x6C4568A7u})if(!n::handler(h)){native_ready=false;break;}
    const bool weather_read=bool(n::handler(0x27E421EAu));
    const auto access=native_ready?LLMPMiniAccess(false,me):MiniAccess::Unavailable;
    const bool clear_scene=native_ready&&!n::invoke<bool>(interior_scene)&&!n::invoke<bool>(0x6C4568A7u)&&!(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u));
    const bool allowed=environment_allowed({menu.active()&&client.connected(now),access==MiniAccess::Ready,story.id&&!story.active,clear_scene,
      !menu.open()&&!trainer.shown&&!f4&&trainer.weather<0,!mini.open()&&!f3&&environment_module_clear(modules)&&!minigame_active(),native_ready});
    if(allowed&&environment_ready()&&!hosting)client.request_environment(now);
    const auto target=client.environment(now);
    if(!allowed||!environment_ready()||(hosting&&!weather_read))client.withdraw_environment(now);
    else if((hosting&&client.environment_due(now))||(!hosting&&environment_follower.sample_due(true,target,now))){
      unsigned hour=0xffffffffu,minute=0xffffffffu,weather=0xffffffffu;
      n::invoke(0x384B3876u,&hour,&minute);if(weather_read)n::invoke(0x27E421EAu,&weather);
      if(hosting){
        if(environment_ready()&&n::handler(0x27E421EAu)&&valid_environment(hour,minute,weather))client.send_environment(true,hour,minute,weather,Clock::now());
        else client.withdraw_environment(now);
      }else{
        const bool weather_test=environment_weather_test_enabled()&&weather_read&&n::handler(0x63737D31u)&&n::handler(0x3A115D9Du);
        environment_follower.tick_guarded(true,target,hour,minute,weather,now,weather_test,
          [&](bool weather_action){return environment_ready()&&environment_target_matches(target,client.environment(Clock::now()),Clock::now())&&
            (!weather_action||(n::handler(0x63737D31u)&&n::handler(0x3A115D9Du)));},
          [&](unsigned h,unsigned m){n::invoke(0x52100540u,h,m);},[&](unsigned w){n::invoke(0x63737D31u,w);},[&](){n::invoke(0x3A115D9Du);});
      }
    }
  }
  const bool moving_traffic=moving_traffic_sync_enabled()&&n::handler(0x05801768u)&&n::handler(0x37C85316u);
  const bool parked_natives=(ambient_vehicle_sync_enabled()||moving_traffic)&&cars_ready&&n::handler(0x0A7E36E5u)&&n::handler(0x7A422E14u)&&n::handler(0x2AAB340Au)&&n::handler(0x2BC64736u);
  auto driver_seat_source=[&]()->DriverSeatSource{
      if(!cars_ready||!driving(own)||!local_car||!n::handler(0x554014F1u)||!n::handler(0x1BDA0DA5u)||!n::handler(0x5E756B51u))return {};
      const auto current=read_local_driver(local_driver_natives,static_cast<uint32_t>(me),driver_ops);
      if(!current.reportable||current.handle!=uint32_t(local_car)||current.pose.car!=own.car)return {};
      return {uint32_t(local_car),own.car,raw_seats(local_car)};
    };
    const auto seats=menu.active()&&client.identity()?driver_seats.observe_verified(driver_seat_source,[&](uint32_t seat_car,uint32_t seat){
      if(!n::handler(0x1BDA0DA5u)||!n::handler(0x5E756B51u))return true;
      if(n::IsCarPassengerSeatFree(n::Vehicle(seat_car),seat))return false;
      const uint32_t occupant=n::GetCharInCarPassengerSeat(n::Vehicle(seat_car),seat);
      for(size_t i=0;i<avatars.size();++i){const auto& a=avatars[i];const auto& r=client.peers[i];
        if(occupant&&occupant!=0xffffffffu&&occupant!=uint32_t(me)&&!a.car_retire.active&&!a.ped_retire.active&&uint32_t(a.ped)==occupant&&a.model&&a.id&&a.id==r.id&&remote_pose_fresh(r.seen,now)&&r.goal.owner==client.identity()&&r.goal.car==own.car&&r.goal.seat==seat+1&&
          n::handler(0x46531797u)&&n::handler(0x0A3D60CEu)&&n::handler(0x37C85316u)&&n::DoesCharExist(n::Ped(occupant))&&!n::invoke<bool>(0x37C85316u,n::Ped(occupant))&&n::GetCharModel(n::Ped(occupant))==a.model)return false;}
      return true;
    }):DriverSeatMap{};
    WindowsAmbientOverlap ambient_overlap;
  if(menu.active()&&client.connected(now)&&client.identity()&&client.story(now).id==client.identity()&&
    (parked_natives||(full_replica&&ambient_ped_sync_enabled()))&&participation_ready&&
    LLMPMiniAccess(false,me)==MiniAccess::Ready&&!scene_camera_observation().local_scene())
    for(const auto& peer:client.peers)ambient_overlap.consider(own,peer,client.world_entity(peer.id),now,client.identity(),seats,client.peers,[&](uint64_t id){return client.world_entity(id);});
  const bool host_sample_ready=ambient_overlap.count!=0;
  const auto parked_story=client.story(now);
  const bool ambient_host_known=ambient_host_scope.observe(menu.active()&&client.connected(now)&&!client.story_transition_pending(),
    client.identity(),parked_story,now,[&](){
      // No game native writes or destroys: only retire local network
      // metadata. forget_local_entities preserves the monotonic serial.
      // The relay may already tombstone these old IDs; no old-scope
      // tombstone or stale cached spawn is sent into the new authority.
      client.forget_local_entities(WorldPed);client.forget_local_entities(WorldVehicle);
      ambient_out.clear();traffic_observations.clear();last_ambient_scan={};
    });
  ambient_host_frame.refreshed=true;
  const bool parked_allowed=parked_natives&&menu.active()&&!n::invoke<bool>(0x2BC64736u);
  const bool scan_parked=ambient_host_known&&host_sample_ready&&windows_ambient_car_readers_ready()&&ambient_vehicle_host_allowed(parked_allowed,client.identity(),parked_story);
  const bool peds_allowed=full_replica&&ambient_ped_sync_enabled()&&n::handler(0x0F4B0239u)&&n::handler(0x6A6B4F18u)&&n::handler(0x71184DA3u)&&n::handler(0x2BC64736u)&&menu.active()&&!n::invoke<bool>(0x2BC64736u);
  const bool scan_peds=ambient_host_known&&host_sample_ready&&windows_ambient_ped_readers_ready()&&ambient_vehicle_host_allowed(peds_allowed,client.identity(),parked_story);
  if(!scan_peds){client.forget_local_entities(WorldPed);ambient_out.erase(std::remove_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.kind==WorldPed;}),ambient_out.end());}
  auto occupied_car=[&](uint32_t car){
    if(!n::DoesVehicleExist(car))return true;
    n::Ped driver=-1;n::invoke(0x22457083u,n::Vehicle(car),&driver);if(driver)return true;
    uint32_t count=0xffffffffu;n::invoke(0x554014F1u,n::Vehicle(car),&count);if(count>8u)return true;
    for(uint32_t seat=0;seat<count;++seat)if(!n::IsCarPassengerSeatFree(car,seat))return true;
    return false;
  };
  if(!scan_parked){traffic_observations.clear();client.forget_local_entities(WorldVehicle);ambient_out.erase(std::remove_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.kind==WorldVehicle;}),ambient_out.end());}
  auto parked_appearance_read=[&](uint32_t h)->ParkedAppearanceRead{
    if(!n::handler(0x6CAC3D62u)||!n::handler(0x571152F5u))return {};
    int32_t primary=-1,secondary=-1;n::GetCarColours(n::Vehicle(h),primary,secondary);
    ParkedAppearanceRead result;result.primary=uint32_t(primary);result.secondary=uint32_t(secondary);
    if(!n::handler(0x571152F5u))return {};
    result.dirt=std::nanf("");n::invoke(0x571152F5u,n::Vehicle(h),&result.dirt);return result;
  };
  static WaypointMarkerWitness waypoint_witness;
  if(menu.active()&&client.waypoint_due(now)){
    Pose wp{};bool present=false;
    if(client.story(now).id==client.identity()&&n::handler(0x3BD729E9u)&&n::handler(0x590A6FF4u)&&n::handler(0x4C1E75DBu)&&n::handler(0x6A9E5CE5u)){
      const uint32_t handle=n::invoke<uint32_t>(0x3BD729E9,8);
      if(handle&&!waypoint_witness.has(handle)&&!peer_marker_types.contains(handle)&&n::invoke<bool>(0x590A6FF4,handle)){
        const uint32_t type=n::invoke<uint32_t>(0x6A9E5CE5u,handle);const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x4C1E75DB,handle,&v);wp={v.x,v.y,v.z,0};
        present=type&&type!=0xffffffffu&&valid(wp)&&n::invoke<bool>(0x590A6FF4,handle)&&n::invoke<uint32_t>(0x6A9E5CE5u,handle)==type&&n::invoke<uint32_t>(0x3BD729E9,8)==handle&&!waypoint_witness.has(handle)&&!peer_marker_types.contains(handle);
      }
    }
    client.send_waypoint(present,wp,now);
  }
  // Refresh only the read-only birth witnesses, even between host cut ticks.
  HostPeerFrameCut ped_frame_cut,car_frame_cut;
  const auto peer_ped_cut=[&]()->const EntityPoolCut&{return ped_frame_cut.get(avatar_ped_cut,[&](const auto& cut){return avatar_ped_pool.unchanged(windows_guest_read,cut);});};
  const auto peer_car_cut=[&]()->const EntityPoolCut&{return car_frame_cut.get(guest_vehicle_cut,guest_vehicle_unchanged);};
  const auto observe_peer_ped=[&](Avatar& a,const Remote& r){
    if(!a.ped_birth.held()||a.ped_retire.active||a.car_retire.active||!a.ped||a.ped==me||a.id!=r.id){a.ped_birth.clear();return false;}
    const auto& cut=peer_ped_cut();if(!a.ped_birth.member(r.id,uint32_t(a.ped),a.model,0,cut,now)||!windows_ambient_ped_readers_ready()||!n::DoesCharExist(a.ped)||n::invoke<bool>(0x37C85316u,a.ped)||n::GetCharModel(a.ped)!=a.model){a.ped_birth.clear();return false;}
    const auto at=windows_ambient_sample_pose(a.ped,false);if(!avatar_ped_pool.unchanged(windows_guest_read,cut)||!a.ped_birth.observe(r.id,uint32_t(a.ped),a.model,0,cut,at,a.current,now)){a.ped_birth.clear();return false;}return true;
  };
  const auto observe_peer_car=[&](Avatar& a,const Remote& r){
    if(!a.car_birth.held()||a.car_retire.active||a.ped_retire.active||!a.car||a.car_borrowed||a.id!=r.id||!cars_ready){a.car_birth.clear();return false;}
    const auto hash=car_hash(a.car_kind);const auto& cut=peer_car_cut();if(!a.car_birth.member(r.id,uint32_t(a.car),hash,a.car_serial,cut,now)||!windows_ambient_car_readers_ready()||!n::DoesVehicleExist(a.car)||n::GetCarModel(a.car)!=hash){a.car_birth.clear();return false;}
    const auto at=parked_vehicle_position(uint32_t(a.car));if(!guest_vehicle_unchanged(cut)||!a.car_birth.observe(r.id,uint32_t(a.car),hash,a.car_serial,cut,at,a.current,now)){a.car_birth.clear();return false;}return true;
  };
  const auto named_peer_car_covered=[&](Avatar& a,const Remote& r){
    return AmbientOverlap::named_driver(r,client.world_entity(r.id),now)&&r.goal.vehicle==a.car_serial&&r.goal.car==a.car_kind&&observe_peer_ped(a,r)&&observe_peer_car(a,r)&&peer_tag_position(r,a.id,parked_vehicle_position(uint32_t(a.car)),now)&&peer_tag_position(r,a.id,windows_ambient_sample_pose(a.ped,false),now)&&driver_attached(a)&&observe_peer_ped(a,r)&&observe_peer_car(a,r);
  };
  const auto passenger_seat_readback=[&](Avatar& a,const Remote& r,n::Vehicle car,DriverSeatMap map){
    if(!cars_ready||!car||!a.ped||!r.goal.seat||r.goal.seat>map.count||!n::handler(0x1BDA0DA5u)||!n::handler(0x5E756B51u)||!n::DoesVehicleExist(car)||raw_seats(car)!=map.count||!n::IsCharInAnyCar(a.ped)||n::StoreCarCharIsInNoSave(a.ped)!=car||n::IsCarPassengerSeatFree(car,r.goal.seat-1)||n::GetCharInCarPassengerSeat(car,r.goal.seat-1)!=a.ped)return false;
    const auto at=parked_vehicle_position(uint32_t(car)),body=windows_ambient_sample_pose(a.ped,false);
    return peer_tag_position(r,a.id,at,now)&&peer_tag_position(r,a.id,body,now)&&AmbientOverlap::within(at,body,5.f)&&n::DoesVehicleExist(car)&&raw_seats(car)==map.count&&n::IsCharInAnyCar(a.ped)&&n::StoreCarCharIsInNoSave(a.ped)==car&&!n::IsCarPassengerSeatFree(car,r.goal.seat-1)&&n::GetCharInCarPassengerSeat(car,r.goal.seat-1)==a.ped;
  };
  const auto local_passenger_driver=[&](){
    if(!n::handler(0x62E319C6u)||!n::handler(0x511454A9u)||n::GetPlayerId()!=player||n::GetPlayerChar(player)!=me||!n::DoesCharExist(me))return false;
    const auto current=driver_seat_source();return current.handle&&current.handle==uint32_t(local_car)&&current.kind==seats.kind&&current.count==seats.count;
  };
  const auto passenger_peer_covered=[&](Avatar& a,const Remote& r){
    const auto self=client.identity();const auto* meta=client.world_entity(r.id);if(!r.goal.seat||!observe_peer_ped(a,r))return false;
    if(r.goal.owner==self){
      const auto donor=AmbientOverlap::local_donor(own,self,seats);if(!AmbientOverlap::passenger_matches(r,meta,now,self,donor,seats,client.peers)||!local_passenger_driver())return false;
      const auto& cut=peer_car_cut();return cut.complete()&&cut.contains(uint32_t(local_car))&&passenger_seat_readback(a,r,local_car,seats)&&local_passenger_driver()&&guest_vehicle_unchanged(cut)&&observe_peer_ped(a,r);
    }
    size_t donor=avatars.size();for(size_t i=0;i<avatars.size();++i)if(client.peers[i].id==r.goal.owner){if(donor!=avatars.size())return false;donor=i;}
    if(donor==avatars.size())return false;auto& driver_avatar=avatars[donor];const auto& d=client.peers[donor];const auto map=driver_seat_map(client.world_entity(d.id),d.goal,now);
    return AmbientOverlap::passenger_matches(r,meta,now,self,d.goal,map,client.peers)&&named_peer_car_covered(driver_avatar,d)&&passenger_seat_readback(a,r,driver_avatar.car,map)&&named_peer_car_covered(driver_avatar,d)&&observe_peer_ped(a,r);
  };
  const auto peer_ped_covered=[&](uint32_t h){for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];if(uint32_t(a.ped)!=h||!observe_peer_ped(a,r))continue;
    if(!r.goal.car&&AmbientOverlap::body(r,client.world_entity(r.id),now,false)&&!n::IsCharInAnyCar(a.ped)&&peer_tag_position(r,a.id,windows_ambient_sample_pose(a.ped,false),now)&&observe_peer_ped(a,r))return true;
    if(named_peer_car_covered(a,r)||passenger_peer_covered(a,r))return true;}return false;};
  const auto peer_car_covered=[&](uint32_t h){for(size_t i=0;i<avatars.size();++i)if(uint32_t(avatars[i].car)==h&&named_peer_car_covered(avatars[i],client.peers[i]))return true;return false;};
  for(size_t i=0;i<avatars.size();++i){observe_peer_ped(avatars[i],client.peers[i]);observe_peer_car(avatars[i],client.peers[i]);}
  if(menu.active()&&client.identity()){
    const auto velocity=n::GetCharVelocity(me);
    const float speed=std::hypot(velocity.x,velocity.y);
    uint16_t state=0;if(speed>.25f)state|=1;if(speed>2.2f)state|=2;if(speed>4.0f)state|=4;
    if(n::invoke<bool>(0x324D1594,me))state|=8;
    if(n::IsPedRagdoll(me))state|=16;
    if(n::IsPlayerTargettingAnything(player))state|=32;
    if(n::IsCharInAnyCar(me))state|=64;
    if(n::IsPlayerDead(player))state|=128;
    if(!participation_ready)state|=world_participation_unavailable;
    WorldEntity self{};self.id=self.owner=client.identity();self.kind=WorldPlayer;self.op=WorldSpawn;
    self.model=avatar_preference.advertised_session(n::GetCharModel(me),client.identity(),online_connected&&(client.trainer_rights(now)&aclAvatar)&&trainer.avatar_free_roam(me),[](uint32_t h){return n::IsModelInCdimage(h)&&n::IsThisModelAPed(h);});self.x=own.x;self.y=own.y;self.z=own.z;self.heading=own.h;
    self.vx=velocity.x;self.vy=velocity.y;self.vz=velocity.z;self.health=uint16_t(std::min(n::GetCharHealth(me),65535u));
    self.state=state;self.animation=n::GetCurrentCharWeapon(me);
    add_driver_seat_map(self,seats);
    // LLW2 host cut from the engine's own ped/vehicle pools (1.2.0.59 only).
    // Replaces the legacy 3x3 sample while active.
    static EntityPoolReader host_ped_pool{windows_entity_pools().peds},host_car_pool{windows_entity_pools().vehicles};
    const uint16_t host_world_scope=host_world_cut_enabled()&&participation_ready&&windows_entity_pools().peds&&n::handler(0x0A7E36E5u)?
      uint16_t((scan_peds?host_world_peds:0)|(scan_parked?host_world_vehicles:0)):uint16_t(0);
    if(!host_world_scope)host_world.reset();
    else if(host_world.due(now)){
      auto known_ped=[&](uint32_t h){return traffic_drivers.uses(h,now,traffic_driver_ops)||traffic_passengers.uses(h,now,traffic_passenger_ops)||ambient_peds.uses(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||
        std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;});};
      auto known_car=[&](uint32_t h){return parked_visuals.uses(h)||objective_visuals.uses_vehicle(h)||
        std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.car)==h;});};
      // Tri-state: a failed or sentinel read is unknown, never "occupied".
      enum class Seats {Empty,Occupied,Unknown};
      auto occupancy=[&](n::Vehicle car){
        if(!n::handler(0x22457083u)||!n::handler(0x554014F1u)||!n::handler(0x1BDA0DA5u))return Seats::Unknown;
        n::Ped driver=-1;n::invoke(0x22457083u,car,&driver);if(driver==-1)return Seats::Unknown;if(driver)return Seats::Occupied;
        uint32_t capacity=0xffffffffu;n::invoke(0x554014F1u,car,&capacity);if(capacity>8u)return Seats::Unknown;
        for(uint32_t seat=0;seat<capacity;++seat)if(!n::IsCarPassengerSeatFree(car,seat))return Seats::Occupied;
        return Seats::Empty;};
      const auto result=host_world.publish(client,own,host_world_scope,now,
        [&](){return host_ped_pool.enumerate(windows_guest_read,[](uint32_t h){return n::DoesCharExist(n::Ped(h));},{uint32_t(me)});},
        [&](){std::vector<uint32_t> witness;if(local_car)witness.push_back(uint32_t(local_car));
          n::Vehicle closest=0;n::invoke(0x0A7E36E5u,own.x,own.y,own.z,60.f,0u,false,&closest);if(closest>0)witness.push_back(uint32_t(closest));
          return host_car_pool.enumerate(windows_guest_read,[](uint32_t h){return n::DoesVehicleExist(n::Vehicle(h));},witness);},
        [&](uint8_t kind,uint32_t h,WorldEntity& e)->HostRead{const auto verdict=[&]()->HostRead{
        if(kind==WorldPed){
          const n::Ped ped=n::Ped(h);
          if(!windows_ambient_ped_readers_ready())return HostRead::Unreadable;
          if(ped==me)return n::handler(0x62E319C6u)&&n::handler(0x511454A9u)&&n::GetPlayerId()==player&&n::GetPlayerChar(player)==me&&n::DoesCharExist(me)?HostRead::LocalPlayer:HostRead::Unreadable;
          // Only the current witnessed allocation may be exempt.
          if(std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;}))return peer_ped_covered(h)?HostRead::LocalPlayer:HostRead::Excluded;
          const bool vitality=host_ped_vitality_enabled()&&client.host_world_status(now).vitality;
          if(ped<=0||known_ped(h)||!n::DoesCharExist(ped)||n::invoke<bool>(0x05801768u,ped)||n::invoke<bool>(0x37C85316u,ped)||n::IsCharInAnyCar(ped))return HostRead::Excluded;
          const bool dead=n::IsCharDead(ped);if(dead&&!vitality)return HostRead::Excluded;
          e.model=n::GetCharModel(ped);if(!e.model)return HostRead::Unreadable;if(!ordinary_ped_model_allowed(e.model))return HostRead::Excluded;
          const auto p=windows_ambient_sample_pose(ped,false);e.x=p.x;e.y=p.y;e.z=p.z;e.heading=p.h;e.flags=world_host_visual_ped;
          if(vitality){uint32_t health=0xffffffffu;if(n::handler(0x4B6C2256u))n::invoke(0x4B6C2256u,ped,&health);
            if(!n::DoesCharExist(ped)||known_ped(h)||n::invoke<bool>(0x05801768u,ped)||n::invoke<bool>(0x37C85316u,ped)||n::IsCharInAnyCar(ped)||n::GetCharModel(ped)!=e.model)return HostRead::Unreadable;
            const bool after=n::IsCharDead(ped);const bool known=observe_ped_vitality(e,dead,health,after);
            if(dead||after){if(!known||e.state!=ped_vitality_dead_source)return HostRead::Excluded;return HostRead::Eligible;}
          }
          const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x3B977FD4u,ped,&v.x,&v.y,&v.z);e.vx=v.x;e.vy=v.y;e.vz=v.z;
          return HostRead::Eligible;
        }
        const n::Vehicle car=n::Vehicle(h);
        if(!windows_ambient_car_readers_ready())return HostRead::Unreadable;
        // The player's own current car must be known to be excluded.
        if(n::IsCharInAnyCar(me)&&!n::StoreCarCharIsInNoSave(me))return HostRead::Unreadable;
        if(h==uint32_t(local_car)&&driving(own)&&n::handler(0x62E319C6u)&&n::handler(0x511454A9u)&&n::handler(0x22457083u)&&n::GetPlayerId()==player&&n::GetPlayerChar(player)==me&&n::DoesCharExist(me)&&n::IsCharInAnyCar(me)&&n::StoreCarCharIsInNoSave(me)==car&&n::DoesVehicleExist(car)){
          n::Ped d=-1;n::invoke(0x22457083u,car,&d);if(d==me&&n::StoreCarCharIsInNoSave(me)==car&&n::DoesVehicleExist(car))return HostRead::LocalPlayer;
        }
        if(peer_car_covered(h))return HostRead::LocalPlayer;
        if(!windows_ambient_car_candidate(car,me,local_car,known_car))return HostRead::Excluded;
        const auto seats=occupancy(car);if(seats==Seats::Unknown)return HostRead::Unreadable;
        e.model=n::GetCarModel(car);if(!e.model)return HostRead::Unreadable;if(!car_id(e.model))return HostRead::Excluded;
        e.flags=0;
        if(seats==Seats::Occupied){
          // Moving host traffic (opt-in): an ambient civilian driver
          // and model. Passengers are not shown, but do not hide the car.
          if(!moving_traffic||(emergency_vehicle_model(e.model)&&!client.relay_shares_emergency_vehicles(now)))return HostRead::Excluded;
          n::Ped d=-1;n::invoke(0x22457083u,car,&d);if(d<0)return HostRead::Unreadable;
          if(!d)return HostRead::Excluded; // passengers only: known, outside the contract, no reason to lose the whole cut
          if(host_world.driver_member(uint32_t(d))){
            if(!windows_ambient_ped_candidate(d,me,false,known_ped)||!n::IsCharInAnyCar(d)||n::StoreCarCharIsInNoSave(d)!=car)return HostRead::Excluded;
            uint32_t model=0xffffffffu;n::invoke(0x0A3D60CEu,d,&model);
            if(model!=0xffffffffu&&ordinary_ped_model_allowed(model)&&n::IsModelInCdimage(model)&&n::IsThisModelAPed(model)){
              n::Ped again=-1;n::invoke(0x22457083u,car,&again);if(again==d&&n::IsCharInAnyCar(d)&&n::StoreCarCharIsInNoSave(d)==car){uint32_t second=0xffffffffu;n::invoke(0x0A3D60CEu,d,&second);if(second==model)host_world.driver(h,uint32_t(d),model);}
            }
          } // unknown driver pool generation: car pose only, no unsafe ped-native lookup
          host_world.passengers(h,read_passengers(raw_seats(car),
            [&](uint32_t seat)->std::optional<bool>{if(!n::handler(0x1BDA0DA5u)||!n::handler(0x5E756B51u)||!n::DoesVehicleExist(car))return std::nullopt;return n::IsCarPassengerSeatFree(car,seat);},
            [&](uint32_t seat)->uint32_t{const auto p=n::GetCharInCarPassengerSeat(car,seat);return p>0?uint32_t(p):0u;},
            [&](uint32_t p)->std::optional<uint32_t>{if(!host_world.driver_member(p))return std::nullopt; // not in this cut's pool: no ped native, seat unknown
              const auto who=n::Ped(p);if(!windows_ambient_ped_readers_ready()||!n::DoesCharExist(who)||!n::IsCharInAnyCar(who)||n::StoreCarCharIsInNoSave(who)!=car)return std::nullopt;
              const uint32_t model=n::GetCharModel(who);if(!model)return std::nullopt;return windows_ambient_ped_candidate(who,me,false,known_ped)&&ordinary_ped_model_allowed(model)?model:0u;}));
          e.flags=world_host_moving_vehicle;
        }
        const auto p=windows_ambient_sample_pose(car,true);e.x=p.x;e.y=p.y;e.z=p.z;e.heading=p.h;e.vx=e.vy=e.vz=0;return HostRead::Eligible;
      }();if(verdict==HostRead::Excluded){const auto present=[&](){return kind==WorldPed?n::DoesCharExist(n::Ped(h)):n::DoesVehicleExist(n::Vehicle(h));};if(present()){const auto at=windows_ambient_sample_pose(int(h),kind==WorldVehicle);if(present()&&valid(Pose{at.x,at.y,at.z,0})){e.x=at.x;e.y=at.y;e.z=at.z;e.seen=now;}}}return verdict;},[&](uint8_t kind,const EntityPoolCut& c){return (kind==WorldPed?host_ped_pool:host_car_pool).unchanged(windows_guest_read,c);});
      if(world_damage_enabled()){
        static HostWorldHits host_world_hits;const auto host_state=client.story(now);const auto reports=client.take_world_hits();
        const auto hit_local_ready=[&](){
          if(!(host_world_scope&host_world_peds)||!participation_ready||!guest_cleanup_ready||guest_interior!=0||!me||!menu.active()||menu.open()||trainer.shown||f4||mini.open()||f3||minigame_active()||!environment_module_clear(modules)||scene_camera_observation().local_scene())return false;
          const auto at=Clock::now();const auto current=client.story(at);
          if(!client.connected(at)||client.story_transition_pending()||!client.identity()||current.id!=client.identity()||current.id!=host_state.id||current.epoch!=host_state.epoch||!current.epoch||current.active||current.seen==Clock::time_point{}||at<current.seen||at-current.seen>=std::chrono::seconds(3)||!environment_module_clear(client.modules(at)))return false;
          for(uint32_t hash:{0x46531797u,0x0A3D60CEu,0x2B5C06E6u,0x71184DA3u,0x6A6B4F18u,0x05801768u,0x37C85316u,0x4B6C2256u,0x6045426Eu,0x62E319C6u,0x511454A9u,0x08274BA4u,0x12AE0E27u,0x30CD2F1Fu,0x028227F7u,0x2BC64736u,0x59EE3A11u,interior_scene,0x6C4568A7u,0x5DE43980u,0x4ECE1AD2u})if(!n::handler(hash))return false;
          if(n::GetPlayerId()!=player||n::GetPlayerChar(player)!=me||!n::DoesCharExist(me)||!n::IsPlayerPlaying(player)||n::IsPlayerDead(player)||n::IsCharDead(me)||!n::invoke<bool>(0x30CD2F1Fu,player)||n::invoke<bool>(0x2BC64736u)||n::invoke<bool>(0x59EE3A11u)||n::invoke<bool>(interior_scene)||n::invoke<bool>(0x6C4568A7u)||(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u)))return false;
          uint32_t interior=0xffffffffu;n::invoke(0x028227F7u,me,&interior);return interior==0&&n::GetPlayerChar(player)==me&&n::DoesCharExist(me);
        };
        host_world_hits.tick(result==HostCut::Sent&&hit_local_ready(),client.identity(),host_state,reports,[&](const WorldHit& hit)->bool{
          if(!hit_local_ready())return false;
          const auto person=host_world.published_ped_proof(hit.entity,now);if(!person||!person->handle||person->model!=hit.model||person->handle==uint32_t(me))return false;const uint32_t h=person->handle;
          auto same=[&](bool alive){const auto cut=host_ped_pool.memory_cut(windows_guest_read,uint32_t(me));if(!cut.complete()||!cut.contains(h)||EntityPoolReader::identity(cut)!=person->pool||known_ped(h)||!n::DoesCharExist(n::Ped(h)))return false;
            uint32_t model=0;n::invoke(0x0A3D60CEu,h,&model);if(model!=hit.model||n::invoke<bool>(0x37C85316u,h)||n::invoke<bool>(0x05801768u,h)||n::IsCharInAnyCar(h)||(alive&&n::IsCharDead(h)))return false;return host_ped_pool.unchanged(windows_guest_read,cut);};
          const auto target_ready=[&](){if(!same(true))return false;
            const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x2B5C06E6u,h,&v.x,&v.y,&v.z);const Pose target{v.x,v.y,v.z,0};
            const float dx=target.x-person->pose.x,dy=target.y-person->pose.y,dz=target.z-person->pose.z;if(!valid(target)||dx*dx+dy*dy+dz*dz>9.f)return false;
            const auto at=Clock::now();const Remote* sender=nullptr;for(const auto& r:client.peers)if(r.id==hit.guest){if(sender)return false;sender=&r;}
            const auto* meta=client.world_entity(hit.guest);return sender&&meta&&remote_avatar_source_fresh(sender->goal,*meta,hit.guest,sender->seen,at)&&meta->health&&!(meta->state&remote_body_inactive)&&!sender->goal.car&&!sender->goal.seat&&!sender->goal.vehicle&&world_hit_in_reach(client.peers,hit.guest,target,at)&&same(true);};
          if(!target_ready())return false;
          auto health=[&]{uint32_t value=0xffffffffu;n::invoke(0x4B6C2256u,h,&value);return value;};
          const uint32_t before=health();if(!before||before>65535u||!hit_local_ready()||!target_ready())return false;
          n::invoke(0x6045426Eu,h,uint32_t(hit.damage),true);if(!same(false))return false;
          const uint32_t after=health();const bool dead=n::IsCharDead(h);return after<=65535u&&(dead||after<before)&&same(false);
        },[&](const WorldHit& h){client.answer_world_hit(h,now);});
      }
      static Clock::time_point host_world_notice{};static HostCut host_world_noted=HostCut::Idle;
      if(result!=host_world_noted||host_world_notice==Clock::time_point{}||now<host_world_notice||now-host_world_notice>=std::chrono::seconds(5)){
        host_world_notice=now;host_world_noted=result;const auto& st=host_world.stats();
        log::info("LLMP: host world cut {} (pool {}); live peds={} vehicles={}; attempted peds={} vehicles={} radius={:.0f}; sent seq={} relay committed={} confirmed={}; left pool={} withdrawn={} renewed={}; guest receipts={}; passes={} joined={} left={} outside contract={} (people {}, vehicles {})",
          host_cut_name(result),pool_failure_name(st.pool),st.live_peds,st.live_cars,st.peds,st.cars,st.radius,st.sent_seq,st.relay_committed,st.confirmed,st.left_pool,st.withdrawn,st.renewed,client.host_world_receipts(now).size(),st.rounds,st.joined,st.left,st.omitted,st.outside_peds,st.outside_cars);
        for(const auto& g:client.host_world_receipts(now))log::info("LLMP: guest verified {} of {} eligible host records (cut {})",g.applied,g.eligible,g.committed);
      }
    }
    const bool ambient_authorized=(scan_peds||scan_parked)&&!host_world_scope;
    if(!ambient_authorized){ambient_out.clear();client.forget_local_entities(WorldPed);last_ambient_scan={};}
    if(ambient_scan_due(ambient_authorized,last_ambient_scan,now)){
      last_ambient_scan=now;client.begin_world_scan();std::vector<WorldEntity> found;std::vector<n::Ped> scanned;
      auto known_ped=[&](uint32_t h){return traffic_drivers.uses(h,now,traffic_driver_ops)||traffic_passengers.uses(h,now,traffic_passenger_ops)||ambient_peds.uses(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||
        std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;});};
      auto known_car=[&](uint32_t h){return parked_visuals.uses(h)||objective_visuals.uses_vehicle(h)||
        std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.car)==h;});};
      if(scan_peds)for(int gx=-1;gx<=1;++gx)for(int gy=-1;gy<=1;++gy){
        const n::Vector3 center{own.x+float(gx)*28.f,own.y+float(gy)*28.f,own.z};
        n::Ped candidate=0;
        if(!n::invoke<bool>(0x0F4B0239,center.x,center.y,center.z,22.f,true,false,&candidate)||
          !windows_ambient_ped_candidate(candidate,me,true,known_ped)||std::find(scanned.begin(),scanned.end(),candidate)!=scanned.end())continue;
        const auto pos=windows_ambient_sample_pose(candidate,false);
        if(!ambient_overlap.covers(own,pos))continue;
        const uint32_t model=n::GetCharModel(candidate);if(!ordinary_ped_model_allowed(model))continue;
        bool already_networked=false;
        for(const auto& remote:client.world_entities)if(remote.kind==WorldPed&&remote.owner!=client.identity()&&remote.op!=WorldDespawn&&remote.model==model){
          const float ex=remote.x-pos.x,ey=remote.y-pos.y,ez=remote.z-pos.z;if(ex*ex+ey*ey+ez*ez<2.25f){already_networked=true;break;}
        }
        if(already_networked)continue;
        const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x3B977FD4u,candidate,&v.x,&v.y,&v.z);
        if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z)||std::abs(v.x)>150.f||std::abs(v.y)>150.f||std::abs(v.z)>150.f||
          !windows_ambient_ped_candidate(candidate,me,true,known_ped)||n::GetCharModel(candidate)!=model)continue;
        const auto checked=windows_ambient_sample_pose(candidate,false);
        if(!WindowsAmbientOverlap::within(pos,checked,1.f)||!ambient_overlap.covers(own,checked)||
          !windows_ambient_ped_candidate(candidate,me,true,known_ped)||n::GetCharModel(candidate)!=model)continue;
        scanned.push_back(candidate);
        WorldEntity e{};e.id=client.track_local_entity(WorldPed,uint32_t(candidate));e.owner=client.identity();e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=model;
        e.x=checked.x;e.y=checked.y;e.z=checked.z;e.heading=checked.h;e.vx=v.x;e.vy=v.y;e.vz=v.z;
        client.remember_local_entity(WorldPed,uint32_t(candidate),e);if(e.id)found.push_back(e);
      }
      if(scan_parked){
        std::vector<uint32_t> scanned_cars;
        for(int gx=-1;gx<=1;++gx)for(int gy=-1;gy<=1;++gy){
          n::Vehicle candidate=0;n::invoke(0x0A7E36E5,own.x+float(gx)*28.f,own.y+float(gy)*28.f,own.z,22.f,0u,false,&candidate);
          if(!windows_ambient_car_candidate(candidate,me,local_car,known_car)||std::find(scanned_cars.begin(),scanned_cars.end(),candidate)!=scanned_cars.end())continue;
          const uint32_t model=n::GetCarModel(candidate);if(!civilian_traffic_model(model))continue;
          auto traffic_source=[&]()->n::Ped{
            if(!moving_traffic||!civilian_traffic_model(model)||!n::handler(0x22457083u)||!n::handler(0x71184DA3u)||!n::handler(0x21CC647Fu)||!n::handler(0x6A6B4F18u)||!n::DoesVehicleExist(candidate))return 0;
            n::Ped ped=-1;n::invoke(0x22457083u,candidate,&ped);
            if(!windows_ambient_ped_candidate(ped,me,false,known_ped)||!n::IsCharInAnyCar(ped)||n::StoreCarCharIsInNoSave(ped)!=candidate)return 0;
            return ped;
          };
          const auto traffic_driver=traffic_source();
          const uint32_t capacity=traffic_driver?raw_seats(candidate):0xffffffffu;
          const auto traffic_empty=[&](){return n::handler(0x1BDA0DA5u)&&all_passenger_seats_free(capacity,[&](uint32_t seat){return n::IsCarPassengerSeatFree(candidate,seat);});};
          const bool is_moving=traffic_driver&&traffic_empty();
          if(moving_traffic){if(!is_moving){client.retire_local_entity(WorldVehicle,candidate,found);continue;}}else if(occupied_car(candidate))continue;
          const Pose pos=windows_ambient_sample_pose(candidate,true);
          if(!ambient_overlap.covers(own,pos))continue;
          // Revalidate the actual civilian driver, model and complete seat
          // capacity after reading coordinates, before advertising traffic.
          if(is_moving){if(traffic_source()!=traffic_driver||raw_seats(candidate)!=capacity||!traffic_empty()||n::GetCarModel(candidate)!=model){client.retire_local_entity(WorldVehicle,candidate,found);continue;}}
          else if(occupied_car(candidate)||n::GetCarModel(candidate)!=model)continue;
          scanned_cars.push_back(candidate);
          WorldEntity e{};e.kind=WorldVehicle;e.op=WorldSpawn;e.model=model;
          e.x=pos.x;e.y=pos.y;e.z=pos.z;e.heading=pos.h;
          if(!is_moving&&civilian_traffic_model(model)&&client.parked_appearance_capable(now)&&n::handler(0x22457083u)&&!occupied_car(candidate)){
            const auto appearance=parked_appearance_read(uint32_t(candidate));
            if(n::DoesVehicleExist(candidate)&&candidate!=local_car&&!(n::IsCharInAnyCar(me)&&n::StoreCarCharIsInNoSave(me)==candidate)&&!parked_visuals.uses(uint32_t(candidate))&&!objective_visuals.uses_vehicle(uint32_t(candidate))&&
              !std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.car==candidate;})&&n::GetCarModel(candidate)==model&&n::handler(0x22457083u)&&!occupied_car(candidate))
              if(add_parked_appearance(e,appearance))e.seen=now;
          }
          // Recheck after optional cosmetic reads, before metadata is tracked.
          if(!windows_ambient_car_candidate(candidate,me,local_car,known_car)||n::GetCarModel(candidate)!=model)continue;
          const auto checked=windows_ambient_sample_pose(candidate,true);
          if(!WindowsAmbientOverlap::within(pos,checked,1.f)||!ambient_overlap.covers(own,checked)||
            !windows_ambient_car_candidate(candidate,me,local_car,known_car)||n::GetCarModel(candidate)!=model)continue;
          if(is_moving){if(traffic_source()!=traffic_driver||raw_seats(candidate)!=capacity||!traffic_empty())continue;}
          else if(occupied_car(candidate))continue;
          e.x=checked.x;e.y=checked.y;e.z=checked.z;e.heading=checked.h;
          if(is_moving&&!traffic_observations.observe(candidate,traffic_driver,model,checked,now,e)){client.retire_local_entity(WorldVehicle,candidate,found);continue;}
          e.id=client.track_local_entity(WorldVehicle,candidate);e.owner=client.identity();
          client.remember_local_entity(WorldVehicle,candidate,e);if(e.id)found.push_back(e);
        }
      }
      // These stochastic area queries are not full enumeration. Even zero
      // candidates is only an incomplete optical/streaming sample.
      static Clock::time_point last_ambient_notice{};
      if(last_ambient_notice==Clock::time_point{}||now<last_ambient_notice||now-last_ambient_notice>=std::chrono::seconds(5)){
        last_ambient_notice=now;
        const auto peds=std::count_if(found.begin(),found.end(),[](const auto& e){return e.kind==WorldPed&&e.op==WorldSpawn;});
        const auto cars=std::count_if(found.begin(),found.end(),[](const auto& e){return e.kind==WorldVehicle&&e.op==WorldSpawn;});
        log::info("LLMP: legacy ambient sample incomplete; peds={} vehicles={}; no authoritative world cut",peds,cars);
      }
      auto gone=client.end_world_scan();found.insert(found.end(),gone.begin(),gone.end());ambient_out=std::move(found);
    }
    std::vector<WorldEntity> outgoing=ambient_out;if(self.model)outgoing.push_back(self);
    client.send_world(outgoing,now);
    const bool human_ready=online_allowed&&cars_ready&&n::handler(0x16DD2D00u)&&!llmp_community_requested();
    HumanTaxiWitness witness{};const auto scope=human_taxi_scope(modules,client.identity());const auto previous=client.human_previous(scope);
    if(human_ready&&scope.token){
      bool actual_taxi=false;
      if(scope.role==1&&taxi_handle){const auto current=read_local_driver(local_driver_natives,static_cast<uint32_t>(me),driver_ops);
        actual_taxi=current.handle==taxi_handle&&current.reportable&&current.model==llmp_native::model_hash("taxi");}
      const auto other=scope.role==1?scope.passenger:scope.driver;
      for(size_t i=0;i<client.peers.size();++i){const auto& peer=client.peers[i];const auto& av=avatars[i];
        if(peer.id!=other||av.id!=other||!fresh_peer_visual(peer,now)||now-peer.seen>std::chrono::milliseconds(500))continue;
        if(scope.role==1&&actual_taxi&&seats.kind==8&&valid_driver_seat_map(seats)){
          if(peer.goal.car==8&&peer.goal.owner==client.identity()&&peer.goal.seat&&peer.goal.seat<=seats.count&&!av.car_retire.active&&!av.ped_retire.active&&av.ped&&av.ped!=me&&av.model&&n::DoesCharExist(av.ped)&&n::GetCharModel(av.ped)==av.model&&seat_of(taxi_handle,av.ped)==peer.goal.seat&&driver_seat_available(seats,peer.goal.seat-1,true)){
            witness=scope;witness.phase=1;witness.seat=uint8_t(peer.goal.seat);witness.seat_map=seats.serial;witness.taxi_gen=client.taxi_generation();
          }else if(previous.phase&&previous.seat_map==seats.serial&&previous.seat<=seats.count&&previous.seat&&peer.goal.car==0&&n::IsCarPassengerSeatFree(taxi_handle,previous.seat-1)){
            const float speed=n::GetCarSpeed(taxi_handle);if(std::isfinite(speed)&&speed>=0.f&&speed<=2.f){witness=previous;witness.phase=2;}
          }
        }else if(scope.role==2&&av.car&&n::DoesVehicleExist(av.car)&&n::GetCarModel(av.car)==llmp_native::model_hash("taxi")&&driving(peer.goal)){
          const auto map=driver_seat_map(client.world_entity(peer.id),peer.goal,now);
          if(valid_driver_seat_map(map)&&map.kind==8){
            if(!av.car_retire.active&&!av.ped_retire.active&&local_car==av.car&&n::IsCharInAnyCar(me)&&n::StoreCarCharIsInNoSave(me)==av.car&&own.car==8&&own.owner==peer.id&&own.seat&&seat_of(av.car,me)==own.seat&&driver_seat_available(map,own.seat-1,true)){
              witness=scope;witness.phase=1;witness.seat=uint8_t(own.seat);witness.seat_map=map.serial;
            }else if(previous.phase&&previous.seat_map==map.serial&&!own.car&&!n::IsCharInAnyCar(me)){witness=previous;witness.phase=2;}
          }
        }
        break;
      }
    }
    client.send_human_taxi(human_ready,witness,now);
  }
  static auto last_wait=Clock::time_point{};if(menu.active()&&!client.connected(now)&&(last_wait==Clock::time_point{}||now-last_wait>=std::chrono::seconds(5))){last_wait=now;log::info("LLMP: awaiting LAN server {}",menu.target().label());}
  const bool denied=client.passenger_denied(own,ride_since,now);
  if(denied){n::WarpCharFromCarToCoord(me,{own.x+2.5f,own.y,own.z+0.2f});riding=0;}
  bool connected=client.connected(now);if(connected!=last_connected){log::info("LLMP native: {}",connected?"server acknowledged":"server timed out");last_connected=connected;}
  bool peer_outdoors=false;
  if(participation_alive&&n::handler(0x028227F7u)&&n::handler(0x59EE3A11u)&&!n::invoke<bool>(0x59EE3A11u)){
    uint32_t interior=0xffffffffu;n::invoke(0x028227F7u,me,&interior);peer_outdoors=interior==0;
  }
  const bool peer_hud=connected&&menu.active()&&peer_outdoors;
  if(blip_natives&&proof_ready())peer_map.tick(client.peers,peer_hud,now,
    [&](const Pose& p)->uint32_t{int handle=0;n::invoke(0x3E7D3074,p.x,p.y,p.z,&handle);if(handle<=0)return 0;
      const uint32_t h=uint32_t(handle);
      if(n::invoke<bool>(0x590A6FF4u,h)){
        const auto type=n::invoke<uint32_t>(0x6A9E5CE5u,h);
        if(type&&type!=0xffffffffu){
          peer_marker_types[h]={type,true};
          n::invoke(0x3ACC1794,h,2);n::invoke(0x6A90123D,h,6);n::invoke(0x1D8800E3u,h,6);n::invoke(0x2ED90276,h,false);
        }
      }
      // Return the raw allocation even if its style/ownership proof fails;
      // PeerPlayerMarkers owns the immediate failed-create cleanup.
      return h;},
    [&](uint32_t h,const Pose& p){n::invoke(0x3D91564E,h,p.x,p.y,p.z);return peer_readback(h,p)==PeerMarkerProof::Owned;},
    peer_remove,peer_exists,peer_matches);
  else clear_peer_map();
  static PeerMapMarkers waypoint_marks;
  std::array<Remote,1> waypoint_peers{};const auto shared_waypoint=client.waypoint(now);
  if(shared_waypoint.present&&shared_waypoint.id!=client.identity()){waypoint_peers[0].id=shared_waypoint.id;waypoint_peers[0].goal=shared_waypoint.pose;waypoint_peers[0].seen=shared_waypoint.seen;}
  const bool waypoint_proof=blip_natives&&proof_ready()&&n::handler(0x3E7D3074u)&&n::handler(0x3D91564Eu)&&n::handler(0x3ACC1794u)&&n::handler(0x6A90123Du)&&n::handler(0x1D8800E3u)&&n::handler(0x2ED90276u)&&n::handler(0x3BD729E9u);
  if(waypoint_proof){
    auto waypoint_exists=[&](uint32_t h){return h&&n::invoke<bool>(0x590A6FF4u,h);};
    auto waypoint_read=[&](uint32_t h){WaypointMarkerRead r{};r.exists=waypoint_exists(h);if(!r.exists)return r;r.type=n::invoke<uint32_t>(0x6A9E5CE5u,h);r.display=n::invoke<uint32_t>(0x1B731C3Fu,h);n::invoke(0x59B425DAu,h,&r.colour);const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x4C1E75DBu,h,&v);r.pose={v.x,v.y,v.z,0};return r;};
    auto waypoint_matches=[&](uint32_t h,Pose p){return waypoint_witness.matches(h,p,waypoint_read(h));};
    auto waypoint_remove=[&](uint32_t h){auto r=waypoint_read(h);if(!r.exists)return waypoint_witness.gone(h,false);if(!waypoint_witness.may_remove(h,r))return false;n::invoke(0x7BBF3625u,h);return waypoint_witness.gone(h,waypoint_exists(h));};
    waypoint_marks.tick(waypoint_peers,connected&&menu.active()&&module_gps_allowed,now,
      [&](const Pose& p)->uint32_t{const uint32_t local_marker=n::invoke<uint32_t>(0x3BD729E9u,8);int raw=0;n::invoke(0x3E7D3074u,p.x,p.y,p.z,&raw);if(raw<=0)return 0;const uint32_t h=uint32_t(raw);if(waypoint_witness.has(h))return 0;if(h==local_marker||peer_marker_types.contains(h)){waypoint_witness.record(h,p,{});return h;}
        if(waypoint_witness.record(h,p,waypoint_read(h))){n::invoke(0x3ACC1794u,h,2);if(waypoint_witness.raw(h,waypoint_read(h)))n::invoke(0x6A90123Du,h,8);if(waypoint_witness.raw(h,waypoint_read(h)))n::invoke(0x1D8800E3u,h,waypoint_marker_colour);if(waypoint_witness.raw(h,waypoint_read(h)))n::invoke(0x2ED90276u,h,false);}return h;},
      [&](uint32_t h,const Pose& p){n::invoke(0x3D91564Eu,h,p.x,p.y,p.z);return waypoint_witness.moved(h,p,waypoint_read(h));},waypoint_remove,waypoint_exists,waypoint_matches);
  }else waypoint_marks.request_clear();
  static MissionCoordinateMarkers mission_route_marks,objective_marks,coordinate_marks;
  const bool story_marker_proof=blip_natives&&coordinate_read_natives&&n::handler(0x6A9E5CE5u)&&n::handler(0x59B425DAu);
  auto create_story_marker=[&](const Pose& p)->MissionMarkerHandle{
    int raw=0;n::invoke(0x3E7D3074,p.x,p.y,p.z,&raw);if(raw<=0)return {};const uint32_t h=uint32_t(raw);
    if(!n::invoke<bool>(0x590A6FF4u,h))return {};
    const uint32_t type=n::invoke<uint32_t>(0x6A9E5CE5u,h);if(!type||type==0xffffffffu)return {};
    n::invoke(0x3ACC1794,h,2);n::invoke(0x6A90123D,h,4);n::invoke(0x1D8800E3u,h,4);n::invoke(0x2ED90276,h,false);return {h,type};
  };
  auto owns_story_marker=[&](uint32_t h,const Pose& expected,uint32_t type){
    if(!h||!type||!n::invoke<bool>(0x590A6FF4u,h)||n::invoke<uint32_t>(0x6A9E5CE5u,h)!=type)return false;
    int colour=-1;n::invoke(0x59B425DAu,h,&colour);if(colour!=4)return false;
    Pose p{};uint32_t display=0;return read_coordinate(h,p,display)==CoordinateVisibility::Visible&&display==2&&near_coordinate(p,expected);
  };
  auto update_story_marker=[&](uint32_t h,const Pose& p){n::invoke(0x3D91564E,h,p.x,p.y,p.z);};
  auto remove_story_marker=[&](uint32_t h){n::invoke(0x7BBF3625,h);};
  const auto route_snapshot=client.mission_route(now);
  const bool route_guest=route_hints_enabled()&&story_marker_proof&&guest_visual(route_snapshot);
  if(guest_cleanup_ready&&story_marker_proof)mission_route_marks.tick(route_guest,route_marker_snapshot(route_snapshot),{},now,
    create_story_marker,owns_story_marker,update_story_marker,remove_story_marker);
  const auto shared_route=route_guest&&guest_cleanup_ready&&mission_route_marks.owns_serial(1,owns_story_marker)?route_snapshot:HostMissionRoute{};
  const auto objective_snapshot=client.verified_mission_actors(now);
  const bool objective_guest=mission_actors_enabled()&&guest_visual(objective_snapshot);
  if(guest_cleanup_ready&&story_marker_proof)objective_marks.tick(objective_guest,actor_marker_snapshot(objective_snapshot),shared_route,now,
    create_story_marker,owns_story_marker,update_story_marker,remove_story_marker);
  const auto coordinate_snapshot=client.mission_coordinates(now);
  const bool coordinate_guest=mission_coordinates_enabled()&&guest_visual(coordinate_snapshot);
  if(guest_cleanup_ready&&story_marker_proof)coordinate_marks.tick(coordinate_guest,coordinate_snapshot,shared_route,now,
    create_story_marker,owns_story_marker,update_story_marker,remove_story_marker);
  auto release_car=[&](Avatar& a){
    const bool done=a.car_retire.tick(a.car!=0,[&](){return car_identity(a);},[&](){
      if(seat_intents.car_pending(uint32_t(a.car),now))return ReplicaRetireAction::Wait;
      const bool in=n::IsCharInAnyCar(me);const auto local_actual=in?n::StoreCarCharIsInNoSave(me):0;
      const bool local_inside=in&&(!local_actual||local_actual==a.car);
      return a.car_borrowed||!a.car_serial||local_inside||occupied_car(uint32_t(a.car))?ReplicaRetireAction::Relinquish:ReplicaRetireAction::Delete;
    },[&](){auto handle=a.car;n::DeleteCar(handle);},[&](){n::FreezeCarPosition(a.car,false);n::SetCarCollision(a.car,true);n::SetCarCanBeDamaged(a.car,true);if(a.car_borrowed&&n::handler(0x20C76FD1u)){n::Vehicle given=a.car;n::invoke(0x20C76FD1u,&given);}});
    if(done){a.car_birth.clear();a.car_borrowed=false;a.car=0;a.car_kind=0;a.car_serial=0;a.mount.reset();a.car_retire.reset();}return done;
  };
  auto remove_blip=[&](Avatar& a){if(a.blip){if(blip_natives)n::invoke(0x7BBF3625,a.blip);a.blip=0;}};
  auto remove=[&](Avatar& a){a.ped_retire.active=true;remove_blip(a);if(!release_car(a))return false;
    const bool done=a.ped_retire.tick(a.ped!=0,[&](){return ped_identity(a);},[&](){return !n::handler(0x71184DA3u)||n::IsCharInAnyCar(a.ped)||seat_intents.ped_pending(uint32_t(a.ped),now)||host_car_grants.boarding_retirement_pending(uint32_t(a.ped),now)?ReplicaRetireAction::Wait:ReplicaRetireAction::Delete;},[&](){auto handle=a.ped;n::DeleteChar(handle);},[](){});
    if(done){a={};}
    return done;};
  const auto appearance_scope=client.story(now);
  const bool appearance_active=avatar_models.begin(connected&&menu.active()?client.identity():0,appearance_scope.id,appearance_scope.epoch,[&](uint32_t h){n::MarkModelAsNoLongerNeeded(h);});
  const bool appearance_natives=n::handler(0x37C85316u)&&n::handler(0x71184DA3u);
  auto avatar_position=[&](uint32_t h){const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x2B5C06E6,n::Ped(h),&v.x,&v.y,&v.z);return Pose{v.x,v.y,v.z,0};};
  auto avatar_known=[&](uint32_t h){return std::any_of(avatars.begin(),avatars.end(),[&](const auto& other){return h&&uint32_t(other.ped)==h;})||ambient_peds.uses(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h);};
  auto avatar_human=[&](uint32_t h){return n::invoke<bool>(0x37C85316u,n::Ped(h));};
  auto avatar_foot=[&](uint32_t h){return !n::IsCharInAnyCar(n::Ped(h));};
  auto avatar_erase=[&](uint32_t h){auto owned=n::Ped(h);n::DeleteChar(owned);};
  std::vector<uint32_t> car_needed;
  const auto vehicle_here=[&](uint32_t hash){return hash&&n::IsModelInCdimage(hash)&&(car_id(hash)<=car_models.size()||(n::handler(0x6EA92FD5u)&&n::invoke<bool>(0x6EA92FD5u,hash)));};
  const auto need_car=[&](uint32_t hash){if(std::find(car_needed.begin(),car_needed.end(),hash)==car_needed.end())car_needed.push_back(hash);if(std::find(car_requested.begin(),car_requested.end(),hash)==car_requested.end())car_requested.push_back(hash);};
  for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
    if(a.ped_retire.active&&!remove(a))continue;
    if(a.car_retire.active){if(!release_car(a))continue;if(a.ped&&n::handler(0x71184DA3u)&&n::IsCharInAnyCar(a.ped)&&!remove(a))continue;}
    const auto* meta=client.world_entity(r.id);
    if(!meta||meta->kind!=WorldPlayer||meta->op==WorldDespawn){remove(a);continue;}
    const uint32_t remote_model=remote_avatar_model(meta->model);
    const bool protagonist_fallback=meta->model==protagonist_avatar_model;
    float dx=r.goal.x-own.x,dy=r.goal.y-own.y,dz=r.goal.z-own.z;
    if(!connected||!r.id||!valid(own)||dx*dx+dy*dy+dz*dz>120.f*120.f){remove(a);continue;}

    if(a.id!=r.id&&!remove(a))continue;
    if(a.ped&&!ours(a)&&!remove(a))continue;
    // Preserve the already-issued exact host car enter task before any
    // avatar replacement, movement, idle-task clear or corrective warp.
    if(a.ped&&!a.car&&host_car_grants.boarding_task_pending(r.id,uint32_t(a.ped),now)){
      a.current=a.track.step(a.current,r.goal,r.seen,now);a.applied=now;continue;
    }
    const auto remote_seats=driver_seat_map(meta,r.goal,now);
    if(a.car&&(retire_vehicle_replica(cars_ready,r.goal,a.car_kind,car_ours(a))||
      driver_replica_generation_changed(r.goal,remote_seats,a.car_serial)||(r.named_vehicle_seen&&driving(r.goal)&&!r.goal.vehicle))){
      // Our own body must leave its car first, or neither could ever be
      // retired. Climbing out gets 1.5 s, then it is placed beside the car.
      if(a.ped&&a.car&&!a.car_retire.active&&!a.ped_retire.active&&ped_identity(a)==ReplicaIdentity::Owned&&n::handler(0x71184DA3u)&&n::IsCharInAnyCar(a.ped)&&n::StoreCarCharIsInNoSave(a.ped)==a.car){
        if(a.leaving==Clock::time_point{}){a.leaving=now;if(a.track.speed()<3.f&&n::handler(0x1114089Du))n::invoke(0x1114089Du,a.ped);else n::WarpCharFromCarToCoord(a.ped,{a.current.x,a.current.y,a.current.z});}
        else if(now-a.leaving>std::chrono::milliseconds(1500)){a.leaving=now;n::WarpCharFromCarToCoord(a.ped,{a.current.x,a.current.y,a.current.z});}
        if(n::IsCharInAnyCar(a.ped)&&n::StoreCarCharIsInNoSave(a.ped)==a.car)continue;
      }
      a.leaving={};
      if(!release_car(a))continue;
      if(a.ped&&n::handler(0x71184DA3u)&&n::IsCharInAnyCar(a.ped)&&!remove(a))continue;
    }
    if(a.car&&driver_replica_serial(r.goal,remote_seats))a.car_serial=driver_replica_serial(r.goal,remote_seats);
    const bool replacing=a.ped&&a.model!=remote_model;
    auto replace_ready=[&](){return replacing&&appearance_active&&appearance_natives&&a.id==r.id&&ours(a)&&!avatar_human(uint32_t(a.ped))&&!a.car&&avatar_foot(uint32_t(a.ped))&&!host_car_grants.boarding_retirement_pending(uint32_t(a.ped),now)&&
      remote_avatar_replace_safe(r.goal,*meta,r.id,r.seen,now,true,true,true,avatar_position(uint32_t(a.ped)),a.current,a.applied);};
    const bool appearance_fresh=appearance_active&&appearance_natives&&remote_avatar_source_fresh(r.goal,*meta,r.id,r.seen,now);
    if(appearance_fresh&&(!a.ped||replace_ready())&&ordinary_ped_model_allowed(remote_model)&&
      (!protagonist_fallback||n::handler(0x4FB30DB6u))&&n::IsModelInCdimage(remote_model)&&n::IsThisModelAPed(remote_model)&&avatar_models.request_allowed(i,r.id,remote_model,now)&&
      avatar_models.need(i,remote_model,[&](uint32_t h){n::RequestModel(h);})&&n::HasModelLoaded(remote_model)&&avatar_models.may_attempt(i,r.id,remote_model,now)){
      auto candidate=[&](uint32_t h){return remote_avatar_candidate(h,uint32_t(me),remote_model,r.goal,[&](uint32_t q){return n::DoesCharExist(n::Ped(q));},[&](uint32_t q){return n::GetCharModel(n::Ped(q));},avatar_known,avatar_human,avatar_foot,avatar_position);};
      EntityPoolCut avatar_before;
      const uint32_t created=create_remote_avatar(replacing,
        [&](){avatar_before=avatar_ped_cut();n::Ped ped=0;n::invoke(0x4A673763,4,remote_model,r.goal.x,r.goal.y,r.goal.z,&ped,replica_register_with_gta_network);return uint32_t(ped);},candidate,
        [&](){if(!replace_ready())return false;const auto old=a.ped;a.ped_retire.active=a.ped_retire.issued=true;avatar_erase(uint32_t(old));if(n::DoesCharExist(old))return false;remove_blip(a);return true;},avatar_erase);
      avatar_models.done(i);
      if(created){const auto ped=n::Ped(created);a={r.id,ped,0,0,r.goal,now,remote_model,0,{},0,{},{},0,{},{},{},{}};
        const auto avatar_after=avatar_ped_cut();const auto avatar_at=windows_ambient_sample_pose(ped,false);
        if(n::DoesCharExist(ped)&&n::GetCharModel(ped)==remote_model&&avatar_ped_pool.unchanged(windows_guest_read,avatar_after))a.ped_birth.birth(r.id,created,remote_model,0,avatar_before,avatar_after,avatar_at,r.goal,now);
        // The stock multiplayer ped needs ordinary default components: the
        // pinned adapter uses this native after creating its cutscene double.
        // This is a one-shot on our just-validated proxy, never local player.
        if(protagonist_fallback)n::SetCharDefaultComponentVariation(ped);
        if(!ours(a)){a.ped_retire.active=true;a.ped_retire.query_only=true;}
        else{
          n::SetBlockingOfNonTemporaryEvents(ped,true);n::FreezeCharPosition(ped,safe_replica);n::SetCharCollision(ped,full_replica);n::SetCharInvincible(ped,true);
          if(protagonist_fallback)log::info("LLMP native: protagonist mapped to stock multiplayer NPC; local allocation/model/pose verified; rendering unverified");
          else log::info("LLMP native: local-only peer proxy allocation/model/pose verified; rendering unverified");
        }}
    }
    if(!a.ped||!ours(a))continue;
    if(!r.goal.seat||!cars_ready)
      a.seat_hold.set(false,[&](bool hold){n::FreezeCharPosition(a.ped,hold);});
    float dt=std::chrono::duration<float>(now-a.applied).count();a.applied=now;
    (void)dt;a.current=a.track.step(a.current,r.goal,r.seen,now);
    const bool foot_state_readable=n::handler(0x71184DA3u);
    const bool in_replica_car=foot_state_readable&&n::IsCharInAnyCar(a.ped);
    auto observe_body_ready=[&](){
      const bool readable=n::handler(0x71184DA3u)&&n::handler(0x3E251ADEu)&&n::handler(0x6A6B4F18u)&&ours(a);
      const bool standing=readable&&!n::IsCharInAnyCar(a.ped)&&!n::IsPedRagdoll(a.ped)&&!n::IsCharDead(a.ped)&&
        (!n::handler(0x4A906237u)||!n::IsCharGettingUp(a.ped));
      return a.motion.body_ready(readable,standing,now)&&ours(a);
    };
    const bool body_ready=observe_body_ready();
    if(safe_replica){
      if(body_ready&&ours(a)&&(r.goal.car||remote_motion_plan(r.goal,*meta,r.seen,now,false,r.id).follow_pose)&&remote_transform_due(a.current,r.seen,now,a.last_task)){
        n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
        n::SetCharHeading(a.ped,a.current.h);a.last_task=now;
      }
      continue;
    }
    const bool foot_natives=foot_state_readable&&n::handler(0x19591255u)&&n::handler(0x4AB470F3u)&&n::handler(0x46B5523Bu)&&n::handler(0x57C758F0u)&&n::handler(0x2B5C06E6u);
    if(r.goal.car&&(!cars_ready||(driving(r.goal)&&!a.car&&!vehicle_here(car_hash(r.goal.car))))){
      // Do not queue or continuously clear a walking task while the sender is
      // seated. Keep the existing transform-only fallback for unsupported cars.
      if(body_ready&&foot_natives&&a.motion.due(RemoteMotion::Idle,now))n::ClearCharTasks(a.ped);
      if(body_ready&&foot_natives&&ours(a)&&remote_transform_due(a.current,r.seen,now,a.last_task)){
        n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});n::SetCharHeading(a.ped,a.current.h);a.last_task=now;
      }
      continue;
    }
    if(!r.goal.car&&host_car_grants.boarding(r.id,now))continue; // climbing into a granted car
    if(!r.goal.car){
      // Existing seat exit must finish before any on-foot task is issued.
      if(in_replica_car){if(cars_ready)n::WarpCharFromCarToCoord(a.ped,{a.current.x,a.current.y,a.current.z});a.motion.reset();continue;}
      if(!body_ready)continue;
      const bool current_body=remote_body_fresh(r.goal,*meta,r.id,r.seen,now)&&!(meta->state&remote_body_inactive);
      bool weapon_matches=false;
      if(full_replica&&current_body&&ours(a)&&n::handler(0x5AB8289Fu)){
        auto equipped=[&](){uint32_t value=0xffffffffu;n::invoke(0x5AB8289Fu,a.ped,&value);return value;};
        uint32_t observed=equipped();
        if(observed!=0xffffffffu&&meta->animation!=0xffffffffu&&meta->animation!=a.weapon){
          if(observed==meta->animation)a.weapon=meta->animation;
          else if(observe_body_ready()&&n::handler(0x6BA520F0u)&&(!meta->animation||(n::handler(0x03E90416u)&&n::handler(0x6CF44DD6u)))){
            n::RemoveAllCharWeapons(a.ped);if(meta->animation){n::GiveWeaponToChar(a.ped,meta->animation,9999);n::SetCurrentCharWeapon(a.ped,meta->animation);}a.weapon=meta->animation; // one attempt per changed advertisement
            observed=ours(a)?equipped():0xffffffffu;
          }
        }
        weapon_matches=meta->animation&&observed!=0xffffffffu&&observed==meta->animation;
      }
      if(!observe_body_ready())continue; // a readback/equip can coincide with a new body transition
      if(foot_natives&&ours(a)){
        const auto plan=remote_motion_plan(r.goal,*meta,r.seen,now,weapon_matches&&n::handler(0x0AA202B0u),r.id);
        dispatch_remote_foot(plan,a.current,now,a.motion,a.last_task,
          [&](Pose p,uint32_t mode,uint32_t duration){n::TaskGoStraightToCoord(a.ped,{p.x,p.y,p.z},static_cast<n::MoveState>(mode),duration);},
          [&](Pose p,uint32_t duration){n::TaskAimGunAtCoord(a.ped,{p.x,p.y,p.z},duration);},
          [&](){n::ClearCharTasks(a.ped);},
          [&](){const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x2B5C06E6,a.ped,&v.x,&v.y,&v.z);return Pose{v.x,v.y,v.z,0};},
          [&](float h){n::SetCharHeading(a.ped,h);},
          [&](Pose p){n::SetCharCoordinatesNoOffset(a.ped,{p.x,p.y,p.z});});
      }
      if(weapon_matches&&ours(a)&&(meta->state&8)){
        const n::Vector3 aim{a.current.x+std::sin(a.current.h*3.14159265f/180.f)*12.f,a.current.y+std::cos(a.current.h*3.14159265f/180.f)*12.f,a.current.z};
        n::FirePedWeapon(a.ped,aim);
      }
      if(full_replica&&ours(a))a.body_health.observe(r.goal,*meta,r.id,r.seen,now,[&](uint16_t health){n::SetCharHealth(a.ped,health);});
    }
    if(r.goal.car){
      if(in_replica_car)a.motion.reset();
      else if(body_ready&&foot_natives){
        if(a.motion.due(RemoteMotion::Idle,now))n::ClearCharTasks(a.ped);
        // Until the seat is really taken (model streaming, failed creation or
        // mount, no such seat) the body follows the rider, never the kerb.
        if(ours(a)&&remote_transform_due(a.current,r.seen,now,a.last_task)){
          n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});n::SetCharHeading(a.ped,a.current.h);a.last_task=now;
        }
      }
    }
    if(cars_ready&&driving(r.goal)&&fresh_remote_driver(r,a.id,r.goal.car,now)){
      const auto hash=car_hash(r.goal.car);
      if(!a.car&&!host_car_grants.holds(r.id)&&vehicle_here(hash)){
        need_car(hash);n::RequestModel(hash);
        if(n::HasModelLoaded(hash)){
          const auto car_before=guest_vehicle_cut();a.car_birth.clear();n::Vehicle created_car=0;
          n::invoke(0x2F1D6843,hash,a.current.x,a.current.y,a.current.z,&created_car,replica_register_with_gta_network);
          a.car=created_car;a.car_kind=r.goal.car;a.car_serial=driver_replica_serial(r.goal,remote_seats);
          if(car_ours(a)&&a.car!=local_car&&!parked_visuals.uses(uint32_t(a.car))&&!std::any_of(avatars.begin(),avatars.end(),[&](const auto& q){return &q!=&a&&q.car==a.car;})){const auto car_after=guest_vehicle_cut();const auto car_at=parked_vehicle_position(uint32_t(a.car));if(n::DoesVehicleExist(a.car)&&n::GetCarModel(a.car)==hash&&guest_vehicle_unchanged(car_after))a.car_birth.birth(r.id,uint32_t(a.car),hash,a.car_serial,car_before,car_after,car_at,a.current,now);n::FreezeCarPosition(a.car,true);n::SetCarCollision(a.car,false);n::SetCarCanBeDamaged(a.car,false);n::FreezeCharPosition(a.ped,false);a.mount.reset();log::info("LLMP: remote driver replica created");}
          else {a.car=0;a.car_kind=0;a.car_serial=0;}
        }
      }
      if(car_ours(a)&&ours(a)){
        // The convenience getter prezeros unread output. Keep the sentinel
        // for the raw read and do not treat it as an empty driver slot.
        if(!fresh_remote_driver(r,a.id,a.car_kind,now)||!n::handler(0x22457083u)||!n::handler(0x71184DA3u)||!n::handler(0x21CC647Fu))continue;
        const bool seated=n::IsCharInAnyCar(a.ped);n::Vehicle current=0;
        if(seated){current=-1;n::invoke(0x21CC647Fu,a.ped,&current);if(current<=0||!n::DoesVehicleExist(current))continue;}
        const auto read_driver=[&](){n::Ped d=-1;n::invoke(0x22457083u,a.car,&d);return d;};
        const auto occupant=read_driver();if(occupant<0||!car_ours(a)||!ours(a)||!fresh_remote_driver(r,a.id,a.car_kind,now))continue;
        if(occupant&&occupant!=a.ped){if(read_driver()!=occupant||!car_ours(a)||!ours(a))continue;if(release_car(a)&&n::IsCharInAnyCar(a.ped))remove(a);continue;}
        bool tracked_passenger=false;
        if(current&&seat_of(current,a.ped)){
          if(current==local_car&&driving(own)&&n::DoesVehicleExist(current)&&n::GetDriverOfCar(current)==me)tracked_passenger=true;
          for(const auto& d:avatars)if(d.car==current&&car_ours(d))tracked_passenger=true;
        }
        if(read_driver()!=occupant||!car_ours(a)||!ours(a)||!fresh_remote_driver(r,a.id,a.car_kind,now))continue;
        const auto action=a.mount.action(true,a.car,a.ped,current,occupant,tracked_passenger,now);
        if(action==DriverMountAction::ExitTrackedPassenger)n::WarpCharFromCarToCoord(a.ped,{a.current.x,a.current.y,a.current.z});
        else if(action==DriverMountAction::Mount){seat_intents.mark(uint32_t(a.car),uint32_t(a.ped),now);n::FreezeCharPosition(a.ped,false);n::WarpCharIntoCar(a.ped,a.car);}
        if(current==a.car&&occupant==a.ped){n::SetCarCoordinatesNoOffset(a.car,{a.current.x,a.current.y,a.current.z});n::invoke(0x75E40528,a.car,a.current.h);}
        continue;
      }
    }
  }
  if(peer_hud&&tag_native&&draw_ready){
    reset_text_state();
    int viewport=0;n::invoke(0x25271044,&viewport);
    for(size_t slot=0;slot<avatars.size();++slot){const auto& a=avatars[slot];const auto& r=client.peers[slot];
      if(!ours(a)||!fresh_peer_visual(r,now)||r.id!=a.id)continue;
      const float nan=std::nanf("");n::Vector3 pos{nan,nan,nan};n::invoke(0x2B5C06E6,a.ped,&pos.x,&pos.y,&pos.z);
      if(!peer_tag_position(r,a.id,{pos.x,pos.y,pos.z,0},now))continue;
      float sx=nan,sy=nan;
      if(!n::invoke<bool>(0x287A49A5,pos.x,pos.y,pos.z+1.35f,viewport,&sx,&sy))continue;
      if(!std::isfinite(sx)||!std::isfinite(sy)||sx<.015f||sx>.985f||sy<.025f||sy>.94f)continue;
      const auto label=peer_tag_label(r,slot,now);if(label.empty())continue;
      const float label_width=std::clamp(.015f+float(label.size())*.0065f,.09f,.19f);
      const float left=std::clamp(sx-label_width/2,.01f,.99f-label_width),top=std::clamp(sy-.064f,.02f,.91f);
      draw_rect(left,top,label_width,.027f,22,23,25,220);
      draw_rect(left,top,.003f,.027f,250,189,64,255);
      draw_text(left+.008f,top+.004f,label,.235f,245,249,255);
    }
  }
  const auto current_ped_model=[&](uint32_t h,uint32_t model){return h&&h!=uint32_t(me)&&n::DoesCharExist(h)&&n::handler(0x37C85316u)&&!n::invoke<bool>(0x37C85316u,h)&&n::GetCharModel(h)==model;};
  // A reused same-model numeric ped handle is not an allocation witness.
  // Match the last local command and exclude the other replica namespaces.
  auto actor_ped_identity=[&](uint32_t h,uint32_t model,Pose expected,bool known){
    if(!known||!n::handler(0x2B5C06E6u)||!n::handler(0x0A3D60CEu)||!n::handler(0x71184DA3u)||
       !current_ped_model(h,model)||ambient_peds.uses(h)||online_zombie_wave().owns(h)||
       std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;}))return false;
    const float nan=std::numeric_limits<float>::quiet_NaN();n::Vector3 v{nan,nan,nan};n::invoke(0x2B5C06E6u,h,&v.x,&v.y,&v.z);
    return mission_replica_position_matches(expected,{v.x,v.y,v.z,0})&&current_ped_model(h,model);
  };
  auto actor_ped_usable=[&](uint32_t h,uint32_t model,Pose expected,bool known){
    if(!actor_ped_identity(h,model,expected,known))return MissionActorContinuity::Unproven;
    return n::IsCharInAnyCar(h)?MissionActorContinuity::Blocked:MissionActorContinuity::Ready;
  };
  // Objective vehicles require the same independent pose/namespace proof as
  // objective peds. A recycled numeric car/model pair is not ownership.
  auto actor_car_namespace_clear=[&](uint32_t h){
    if(!h||h==uint32_t(local_car)||!n::handler(0x71184DA3u)||!n::handler(0x21CC647Fu)||parked_visuals.uses(h)||
       std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.car)==h;}))return false;
    if(n::IsCharInAnyCar(me)){n::Vehicle current=-1;n::invoke(0x21CC647Fu,me,&current);if(!current||current==n::Vehicle(-1)||uint32_t(current)==h)return false;}
    return true;
  };
  auto actor_car_identity=[&](uint32_t h,uint32_t model,Pose expected,bool known){
    if(!known||!car_natives||!n::handler(0x67A42263u)||!n::handler(0x5FF84497u)||!n::handler(0x2D432EABu)||
       !actor_car_namespace_clear(h)||!n::DoesVehicleExist(h)||n::GetCarModel(h)!=model)return false;
    const float nan=std::numeric_limits<float>::quiet_NaN();n::Vector3 v{nan,nan,nan};n::invoke(0x2D432EABu,h,&v.x,&v.y,&v.z);
    return mission_replica_position_matches(expected,{v.x,v.y,v.z,0})&&actor_car_namespace_clear(h)&&n::DoesVehicleExist(h)&&n::GetCarModel(h)==model;
  };
  auto actor_car_occupancy=[&](uint32_t h){
    if(!n::handler(0x67A42263u)||!n::handler(0x22457083u)||!n::handler(0x554014F1u)||!n::handler(0x1BDA0DA5u)||!n::DoesVehicleExist(h))return AmbientVehicleOccupancy::Unknown;
    n::Ped occupant=-1;n::invoke(0x22457083u,n::Vehicle(h),&occupant);const auto capacity=raw_seats(n::Vehicle(h));
    if(occupant==n::Ped(-1)||capacity>8u)return AmbientVehicleOccupancy::Unknown;
    return !occupant&&all_passenger_seats_free(capacity,[&](uint32_t seat){return n::IsCarPassengerSeatFree(n::Vehicle(h),seat);})?AmbientVehicleOccupancy::Empty:AmbientVehicleOccupancy::Occupied;
  };
  auto actor_car_usable=[&](uint32_t h,uint32_t model,Pose expected,bool known){
    if(!actor_car_identity(h,model,expected,known))return MissionActorContinuity::Unproven;
    const auto occupancy=actor_car_occupancy(h);
    if(occupancy==AmbientVehicleOccupancy::Unknown||!actor_car_identity(h,model,expected,known))return MissionActorContinuity::Unproven;
    return !cars_ready||occupancy==AmbientVehicleOccupancy::Occupied?MissionActorContinuity::Blocked:MissionActorContinuity::Ready;
  };
  // Safe/player-tasks replica modes receive objective markers without creating
  // additional native peds or cars. Full visual replication remains opt-in.
  const bool combat_guest=combat_participation_ready&&objective_guest&&full_replica&&mission_combat_enabled()&&guest_mission_gate().confirmed_guest()&&!n::IsCharInAnyCar(me)&&
    n::handler(0x1DD624A0u)&&n::handler(0x0AB9317Bu)&&n::handler(0x440D0A91u)&&n::handler(0x6A6B4F18u);
  auto combat_snapshot=objective_snapshot;if(!combat_guest)for(auto& actor:combat_snapshot.actors)actor.flags&=uint8_t(~ActorCombat);
  if(guest_cleanup_ready)objective_visuals.tick(objective_guest&&full_replica,combat_snapshot,own,now,
    [&](const MissionActor& a,bool& requested,bool& invalid)->uint32_t{
      if(!n::IsModelInCdimage(a.model)||(a.kind==ActorPed?(!ordinary_ped_model_allowed(a.model)||!n::IsThisModelAPed(a.model)):(!cars_ready||!n::handler(0x6EA92FD5u)||!n::invoke<bool>(0x6EA92FD5u,a.model))))return 0;
      n::RequestModel(a.model);requested=true;if(!n::HasModelLoaded(a.model))return 0;
      if(a.kind==ActorPed){n::Ped h=0;n::invoke(0x4A673763,n::kPedTypeCivMale,a.model,a.pose.x,a.pose.y,a.pose.z,&h,replica_register_with_gta_network);
        if(h&&(objective_visuals.uses_ped(h)||actor_ped_usable(h,a.model,a.pose,true)!=MissionActorContinuity::Ready)){invalid=true;return h;}
        if(!h)return 0;
        n::SetBlockingOfNonTemporaryEvents(h,true);n::FreezeCharPosition(h,true);n::SetCharCollision(h,false);n::SetCharInvincible(h,true);
        if(combat_guest&&(a.flags&ActorCombat)){n::SetCharHealth(h,1000);n::invoke(0x440D0A91u,h,true);n::ClearCharLastDamageEntity(h);n::SetCharCollision(h,true);n::SetCharInvincible(h,false);}
        return h;}
      if(!n::handler(0x2F1D6843u)||!n::handler(0x295C4C52u)||!n::handler(0x6A9033B3u)||!n::handler(0x394E733Eu))return 0;
      n::Vehicle h=0;n::invoke(0x2F1D6843,a.model,a.pose.x,a.pose.y,a.pose.z,&h,replica_register_with_gta_network);
      if(h&&(objective_visuals.uses_vehicle(h)||actor_car_usable(h,a.model,a.pose,true)!=MissionActorContinuity::Ready)){invalid=true;return h;}
      if(!h)return 0;
      n::FreezeCarPosition(h,true);n::SetCarCollision(h,false);n::SetCarCanBeDamaged(h,false);return h;
    },
    [&](uint8_t kind,uint32_t h,uint32_t model,Pose expected,bool known){
      if(kind==ActorPed)return actor_ped_usable(h,model,expected,known);
      return actor_car_usable(h,model,expected,known);
    },
    [&](uint32_t h,const MissionActor& a){if(a.kind==ActorPed){n::SetCharCoordinatesNoOffset(h,{a.pose.x,a.pose.y,a.pose.z});
        if(actor_ped_usable(h,a.model,a.pose,true)==MissionActorContinuity::Ready)n::SetCharHeading(h,a.pose.h);}
      else{if(!n::handler(0x12D64378u)||!n::handler(0x75E40528u))return;
        n::SetCarCoordinatesNoOffset(h,{a.pose.x,a.pose.y,a.pose.z});
        if(actor_car_usable(h,a.model,a.pose,true)==MissionActorContinuity::Ready)n::invoke(0x75E40528,h,a.pose.h);}},
    [&](uint8_t kind,uint32_t h,uint32_t model,Pose expected,bool expected_known){
      if(!expected_known||!h||!valid(expected))return;
      if(kind==ActorPed){
        if(!actor_ped_identity(h,model,expected,expected_known))return;
        const bool seated=n::IsCharInAnyCar(h);if(!actor_ped_identity(h,model,expected,expected_known))return;
        if(seated){n::FreezeCharPosition(h,false);n::SetCharCollision(h,true);n::SetCharInvincible(h,false);return;}n::Ped handle=h;n::DeleteChar(handle);return;
      }
      if(!actor_car_identity(h,model,expected,expected_known))return;
      const auto occupancy=actor_car_occupancy(h);if(occupancy==AmbientVehicleOccupancy::Unknown||!actor_car_identity(h,model,expected,expected_known))return;
      if(occupancy==AmbientVehicleOccupancy::Occupied){
        if(!n::handler(0x295C4C52u)||!n::handler(0x6A9033B3u)||!n::handler(0x394E733Eu))return;
        n::FreezeCarPosition(h,false);n::SetCarCollision(h,true);n::SetCarCanBeDamaged(h,true);return;}
      if(n::handler(0x7F71342Du)){n::Vehicle handle=h;n::DeleteCar(handle);}
    },
    [&](uint32_t model){if(model)n::MarkModelAsNoLongerNeeded(model);});
  if(combat_guest)objective_visuals.inspect_combat(combat_snapshot,[&](uint32_t h,const MissionActor& a,uint16_t& baseline,Pose expected,bool known){
    auto owns=[&](){return actor_ped_usable(h,a.model,expected,known)==MissionActorContinuity::Ready;};
    if(!owns())return false;
    if(!n::handler(0x4B6C2256u))return true;
    uint32_t observed_health=0xffffffffu;n::invoke(0x4B6C2256u,h,&observed_health);if(observed_health>65535u)return true;const uint16_t health=uint16_t(observed_health);
    if(!owns())return false;
    if(!baseline){baseline=health;n::ClearCharLastDamageEntity(h);return true;}
    if(health<baseline){
      const auto damage=observed_mission_hit(baseline,health,n::HasCharBeenDamagedByChar(h,me));
      if(!owns())return false;
      if(damage)client.queue_verified_mission_hit(a,damage,now);
      n::ClearCharLastDamageEntity(h);if(!n::IsCharDead(h)){if(!owns())return false;n::SetCharHealth(h,baseline);}else baseline=0;
    }
    return true;
  });
  if(mission_combat_enabled()&&menu.active())client.pump_mission_hits(now,[&](const MissionHit& hit){
    const auto story=client.story(now);
    for(uint32_t hash:{0x2BC64736u,0x590A6FF4u,0x5FD47B45u,0x59B425DAu,0x05801768u,0x37C85316u,0x6A6B4F18u,0x6045426Eu,0x1B731C3Fu,0x4B6C2256u,0x71184DA3u,0x0A3D60CEu,0x2B5C06E6u})if(!n::handler(hash))return;
    if(!host_combat_ready()||client.route_candidate_revision(hit.candidate,now)!=hit.candidate_revision||story.id!=client.identity()||!story.active||story.epoch!=hit.epoch||!n::invoke<bool>(0x2BC64736u)||
       mission_observation().candidate(true,now)!=hit.candidate)return;
    const auto actor=verified_actor_hit_target(hit,client.verified_mission_actors(now),now);
    const auto ref=mission_actor_observation().reference(hit.serial,hit.candidate,now);const uint32_t h=ref.entity;
    auto witness=[&](bool before){
      const auto current=mission_actor_observation().reference(hit.serial,hit.candidate,now);
      if(!host_combat_ready()||!actor.serial||!h||h==uint32_t(me)||ref.kind!=ActorPed||current.entity!=h||current.blip!=ref.blip||current.kind!=ref.kind||
         !n::invoke<bool>(0x590A6FF4u,ref.blip)||n::invoke<uint32_t>(0x5FD47B45u,ref.blip)!=h||n::invoke<uint32_t>(0x1B731C3Fu,ref.blip)!=2||
         n::invoke<bool>(0x37C85316u,h)||!actor_ped_identity(h,actor.model,actor.pose,true)||!n::invoke<bool>(0x05801768u,h)||n::IsCharInAnyCar(h)||(before&&n::IsCharDead(h)))return false;
      int color=-1;n::invoke(0x59B425DAu,ref.blip,&color);return color==1;
    };
    if(!witness(true))return;
    const float nan=std::numeric_limits<float>::quiet_NaN();n::Vector3 pos{nan,nan,nan};n::invoke(0x2B5C06E6u,h,&pos.x,&pos.y,&pos.z);const Pose target{pos.x,pos.y,pos.z,0};
    bool hitSenderNear=false;for(const auto& r:client.peers)if(r.id==hit.sender&&now>=r.seen&&now-r.seen<std::chrono::milliseconds(750)&&hit_near_actor(r.goal,target)){
      const auto* meta=client.world_entity(r.id);hitSenderNear=meta&&meta->kind==WorldPlayer&&meta->health&&now>=meta->seen&&now-meta->seen<std::chrono::milliseconds(750)&&!(meta->state&(16|64|128|world_participation_unavailable|world_player_motion_stale));break;
    }
    if(!hitSenderNear)return;
    const auto effect=apply_guarded_mission_hit(hit.damage,witness,[&](){uint32_t health=0xffffffffu;n::invoke(0x4B6C2256u,h,&health);return health;},[&](uint8_t damage){n::invoke(0x6045426Eu,h,uint32_t(damage),true);});
    log::info("LLMP: verified objective hit readback={}",mission_hit_effect_label(effect.effect));
  },true);
  const bool ambient_ped_guest=ambient_vehicle_guest_allowed(peds_allowed&&connected,client.identity(),parked_story);
  const bool ambient_ped_motion_safe=ambient_ped_guest&&LLMPMiniAccess(false,me)==MiniAccess::Ready;
  ambient_peds.capacity(40);parked_visuals.capacity(32);
  ambient_peds.focus(own);
  parked_visuals.focus(own);
  {ambient_peds.ped_source(client.host_ped_visual_source(now));parked_visuals.vehicle_source(client.host_vehicle_visual_source(now));}
  {static Clock::time_point guest_world_notice{};if((ambient_ped_guest||ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story))&&(guest_world_notice==Clock::time_point{}||now<guest_world_notice||now-guest_world_notice>=std::chrono::seconds(5))){guest_world_notice=now;const auto ps=ambient_peds.stats();const auto vs=parked_visuals.stats();
   log::info("LLMP: guest host-world replicas peds {}/{} vehicles {}/{} (live/received), nearest-first evictions {}; alive vitality native-readback {}; ped quarantine {}",ps.live,ps.candidates,vs.live,vs.candidates,ps.evicted+vs.evicted,ps.vitality_confirmed,ps.quarantined);}}
  static EntityPoolReader guest_ped_pool{windows_entity_pools().peds};
  const auto guest_ped_read_ready=[&](){return windows_ambient_ped_readers_ready()&&me>0&&n::DoesCharExist(me);};
  const auto guest_ped_active_ready=[&](){return guest_cleanup_ready&&participation_ready&&guest_ped_read_ready();};
  const auto guest_ped_cut=[&](){return guest_ped_read_ready()?guest_ped_pool.memory_cut(windows_guest_read,uint32_t(me)):EntityPoolCut{};};
  const auto guest_ped_proof=[&](uint32_t h,uint32_t model,const EntityPoolCut& cut)->AmbientPedProof{
    if(!guest_ped_read_ready()||!cut.complete()||!h||h==uint32_t(me)||!cut.contains(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||traffic_drivers.uses(h,now,traffic_driver_ops)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;}))return {};
    if(!current_ped_model(h,model)||n::IsCharInAnyCar(h)||n::IsCharDead(h))return {};
    const bool mission=n::invoke<bool>(0x05801768u,h);const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x2B5C06E6u,h,&v.x,&v.y,&v.z);const Pose at{v.x,v.y,v.z,0};
    if(!valid(at)||!current_ped_model(h,model)||n::IsCharInAnyCar(h)||n::IsCharDead(h)||n::invoke<bool>(0x05801768u,h)!=mission||!guest_ped_pool.unchanged(windows_guest_read,cut))return {};
    return {EntityPoolReader::identity(cut),h,model,at,mission};
  };
  const auto read_guest_ped=[&](uint32_t h,uint32_t model){return guest_ped_proof(h,model,guest_ped_cut());};
  // Explicit private pilot; the normal launcher and all density/mission guards remain unchanged.
  const bool canonical_ready=canonical_enabled&&connected&&menu.active()&&!menu.open()&&!trainer.shown&&!f4&&!mini.open()&&!f3&&!minigame_active()&&me&&LLMPMiniAccess(false,me)==MiniAccess::Ready&&!parked_story.active&&guest_cleanup_ready&&participation_ready&&!scene_camera_observation().local_scene()&&!client.story_transition_pending();
  if(canonical_ready){client.poll_host_identity(now);client.poll_host_identity_transfer(now);}
  canonical_identity.frame(canonical_enabled,canonical_ready,canonical_ready?client.host_identity_projection(now):std::optional<HostIdentityProjection>{},now,[&](uint8_t kind,uint32_t h,EntityPoolLayout pool){const auto cut=kind==WorldPed?guest_ped_cut():guest_vehicle_cut();return cut.complete()&&(EntityPoolReader::identity(cut)!=pool||!cut.contains(h));});

  static GuestWorldHits guest_world_hits;
  bool world_targets=world_damage_enabled()&&ambient_ped_guest&&ambient_ped_motion_safe&&client.relay_carries_world_hits(now)&&guest_ped_active_ready();
  if(world_targets)for(uint32_t hash:{0x4B6C2256u,0x575E2880u,0x440D0A91u,0x1DD624A0u,0x0AB9317Bu})if(!n::handler(hash)){world_targets=false;break;}
  const auto forget_world_hit=[&](uint32_t h){n::ClearCharLastDamageEntity(h);};
  guest_world_hits.inspect(world_targets,now,[&](uint32_t h,uint32_t model)->std::optional<GuestWorldHits::Seen>{
    const auto cut=guest_ped_cut();if(!cut.complete()||!cut.contains(h)||!ambient_peds.ped_record_current(h,model,client.world_entities,now)||!current_ped_model(h,model))return std::nullopt;
    GuestWorldHits::Seen seen;uint32_t health=0xffffffffu;n::invoke(0x4B6C2256u,h,&health);seen.health=health;seen.dead=n::IsCharDead(h);seen.mine=n::HasCharBeenDamagedByChar(h,me);
    if(!current_ped_model(h,model)||!guest_ped_pool.unchanged(windows_guest_read,cut))return std::nullopt;return seen;
  },forget_world_hit);
  if(world_damage_enabled())guest_world_hits.pump(client.identity(),parked_story,client.world_hit_receipt(),now,[&](const WorldHit& h){client.send_world_hit(h,now);});
  ambient_peds.tick(ambient_ped_guest&&guest_ped_active_ready(),parked_story.id,upstream_ambient_input(client,now),now,
    [&](const WorldEntity& e)->AmbientPedAllocation{
      if(!guest_ped_active_ready()||!ordinary_ped_model_allowed(e.model)||!n::IsModelInCdimage(e.model)||!n::IsThisModelAPed(e.model))return {};
      const auto row=canonical_identity.world(e.id,WorldPed);if(canonical_enabled&&(!row||row->model!=e.model||!canonical_identity.can_birth(*row)))return {};
      const float dx=e.x-own.x,dy=e.y-own.y,dz=e.z-own.z;if(dx*dx+dy*dy+dz*dz>120.f*120.f)return {};
      n::RequestModel(e.model);if(!n::HasModelLoaded(e.model))return {};
      const auto before=guest_ped_cut();if(!before.complete())return {};
      n::Ped h=0;n::invoke(0x4A673763,n::kPedTypeCivMale,e.model,e.x,e.y,e.z,&h,replica_register_with_gta_network);n::MarkModelAsNoLongerNeeded(e.model);if(!h)return {};
      const auto after=guest_ped_cut();AmbientPedWitness witness;
      if(ambient_peds.uses(h)||!witness.allocate(e.id,before,after,guest_ped_proof(h,e.model,after),{e.x,e.y,e.z,e.heading},now))return {uint32_t(h),true,witness};
      n::SetBlockingOfNonTemporaryEvents(h,true);n::FreezeCharPosition(h,true);
      if(world_targets){n::SetCharHealth(h,world_target_health);n::invoke(0x440D0A91u,h,true);n::ClearCharLastDamageEntity(h);n::SetCharCollision(h,true);n::SetCharInvincible(h,false);}
      else{n::SetCharCollision(h,false);n::SetCharInvincible(h,true);}
      if(!witness.matches(read_guest_ped(h,e.model),now))return {uint32_t(h),true,witness};
      if(canonical_enabled&&(!row||!canonical_identity.birth(*row,uint32_t(h),EntityPoolReader::identity(after),now)))return {uint32_t(h),true,witness};
      return {uint32_t(h),false,witness};
    },
    [&](uint32_t h,uint32_t model,AmbientPedWitness& witness){return witness.matches(read_guest_ped(h,model),now);},
    [&](uint32_t h,const WorldEntity& e,AmbientFootMotion& motion,AmbientPedWitness& witness)->bool{
      if(!witness.matches(read_guest_ped(h,e.model),now))return false;
      const bool tasks_ready=ambient_ped_motion_safe&&n::handler(0x19591255u)&&n::handler(0x4AB470F3u)&&n::handler(0x2B5C06E6u);
      motion.tick(tasks_ready,e,now,
        [&](bool hold){n::FreezeCharPosition(h,hold);},
        [&](Pose p,uint32_t mode,uint32_t duration){n::TaskGoStraightToCoord(h,{p.x,p.y,p.z},static_cast<n::MoveState>(mode),duration);},
        [&](){if(n::handler(0x4AB470F3u))n::ClearCharTasks(h);},
        [&](){const float nan=std::nanf("");n::Vector3 v{nan,nan,nan};n::invoke(0x2B5C06E6,h,&v.x,&v.y,&v.z);return Pose{v.x,v.y,v.z,0};},
        [&](float v){n::SetCharHeading(h,v);},
        [&](Pose p){n::SetCharCoordinatesNoOffset(h,{p.x,p.y,p.z});});
      const auto readback=read_guest_ped(h,e.model);if(!witness.moved(e.id,readback,{e.x,e.y,e.z,e.heading},now))return false;
      if(canonical_enabled){const auto row=canonical_identity.world(e.id,WorldPed);if(row)canonical_identity.refresh(*row,h,readback.pool,now);}
      const float dx=readback.at.x-e.x,dy=readback.at.y-e.y,dz=readback.at.z-e.z;bool placed=dx*dx+dy*dy+dz*dz<=9.f;
      // Transform-only motion commanded a heading. Credit it only after
      // current native readback; moving task animation is still unverified.
      if(placed&&motion.heading_required()){
        if(!n::handler(0x057A3AC7u))placed=false;
        else{float actual=std::nanf("");n::invoke(0x057A3AC7u,h,&actual);if(!witness.matches(read_guest_ped(h,e.model),now))return false;placed=ambient_heading_matches(actual,e.heading);}
      }
      if(placed&&world_targets){
        // A target's own health is only a gauge; the host's says who lives.
        n::SetCharCollision(h,true);n::SetCharInvincible(h,false);
        guest_world_hits.placed(e.id,h,e.model,now,[&](){return witness.matches(read_guest_ped(h,e.model),now);},
          [&](){uint32_t gauge=0xffffffffu;n::invoke(0x4B6C2256u,h,&gauge);return gauge;},[&]{forget_world_hit(h);},[&](uint32_t health){n::SetCharHealth(h,health);});
      }else if(world_damage_enabled()){n::SetCharCollision(h,false);n::SetCharInvincible(h,true);}
      if(placed&&ambient_ped_motion_safe&&!world_targets&&n::handler(0x4B6C2256u)&&n::handler(0x575E2880u)){
        witness.health(e.id,client.host_ped_health(e.id,e.model,now),now,[&](){return witness.matches(read_guest_ped(h,e.model),now);},
          [&](){uint32_t health=0xffffffffu;n::invoke(0x4B6C2256u,h,&health);return health;},[&](uint32_t health){n::SetCharHealth(h,health);});
      }
      return placed;
    },
    [&](uint32_t h,uint32_t model,AmbientPedWitness& witness,bool suspend)->AmbientPedRetirement{
      const auto cut=guest_ped_cut();if(!cut.complete())return AmbientPedRetirement::Hold;
      if(!cut.contains(h)||witness.different_pool(cut))return AmbientPedRetirement::Gone;
      if(!n::DoesCharExist(h))return AmbientPedRetirement::Hold;
      uint32_t actual_model=0xffffffffu;n::invoke(0x0A3D60CEu,h,&actual_model);
      if(!guest_ped_pool.unchanged(windows_guest_read,cut))return AmbientPedRetirement::Hold;
      if(h==uint32_t(me)||n::invoke<bool>(0x37C85316u,h)||(actual_model&&actual_model!=0xffffffffu&&actual_model!=model))return AmbientPedRetirement::Gone;
      const auto proof=guest_ped_proof(h,model,cut);if(!proof.valid()||!witness.matches(proof,now))return AmbientPedRetirement::Hold;
      if(suspend)return AmbientPedRetirement::Resume;
      if(!guest_ped_active_ready()||!witness.retirement_due(now))return AmbientPedRetirement::Hold;
      n::Ped handle=static_cast<n::Ped>(h);n::DeleteChar(handle);const auto after=guest_ped_cut();
      return after.complete()&&(!after.contains(h)||witness.different_pool(after))?AmbientPedRetirement::Gone:AmbientPedRetirement::Hold;
    });
  auto parked_vehicle_occupancy=[&](uint32_t h){
    if(!n::handler(0x67A42263u)||!n::handler(0x22457083u)||!n::handler(0x1BDA0DA5u)||!n::DoesVehicleExist(n::Vehicle(h)))return AmbientVehicleOccupancy::Unknown;
    n::Ped occupant=-1;n::invoke(0x22457083u,n::Vehicle(h),&occupant);const auto capacity=raw_seats(n::Vehicle(h));
    if(traffic_drivers.is(h,uint32_t(occupant),now,traffic_driver_ops))occupant=0; // our own visible driver
    if(occupant==-1||capacity>8u)return AmbientVehicleOccupancy::Unknown;
    return !occupant&&all_passenger_seats_free(capacity,[&](uint32_t seat){if(n::IsCarPassengerSeatFree(n::Vehicle(h),seat))return true;const auto who=traffic_passenger_ops.occupant(h,uint8_t(seat+1));return who&&traffic_passengers.is(h,uint8_t(seat+1),*who,now,traffic_passenger_ops);})?AmbientVehicleOccupancy::Empty:AmbientVehicleOccupancy::Occupied;
  };
  auto parked_vehicle_raw_identity=[&](uint32_t h,uint32_t model){
    return h&&n::handler(0x67A42263u)&&n::handler(0x5FF84497u)&&n::DoesVehicleExist(n::Vehicle(h))&&n::GetCarModel(n::Vehicle(h))==model&&
      !objective_visuals.uses_vehicle(h)&&!std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.car)==h;});
  };
  auto parked_vehicle_identity=[&](uint32_t h,uint32_t model){
    if(!parked_vehicle_raw_identity(h,model)){guest_vehicle_allocations.abandon(h);return false;}
    const auto cut=guest_vehicle_cut();
    if(!guest_vehicle_allocations.verify(h,model,cut,now)||!parked_vehicle_raw_identity(h,model)||!guest_vehicle_unchanged(cut)){guest_vehicle_allocations.abandon(h);return false;}
    return true;
  };
  auto parked_vehicle_free=[&](uint32_t h,uint32_t model){
    return parked_vehicle_identity(h,model)&&n::handler(0x71184DA3u)&&n::handler(0x21CC647Fu)&&h!=uint32_t(local_car)&&
      !(n::IsCharInAnyCar(me)&&uint32_t(n::StoreCarCharIsInNoSave(me))==h)&&parked_vehicle_occupancy(h)==AmbientVehicleOccupancy::Empty;
  };
  const auto borrowed_car_empty=[&](uint32_t h){
      if(parked_vehicle_free(h,guest_vehicle_allocations.model(h)))return true;
      guest_vehicle_allocations.abandon(h);return false;
    };
  const auto car_return_ready=[&](){
    if(!me||!participation_ready||!guest_cleanup_ready||!menu.active()||menu.open()||trainer.shown||f4||mini.open()||f3||minigame_active()||scene_camera_observation().local_scene()||client.story_transition_pending())return false;
    for(uint32_t h:{0x62E319C6u,0x511454A9u,0x46531797u,0x08274BA4u,0x12AE0E27u,0x6A6B4F18u,0x30CD2F1Fu,interior_scene,0x6C4568A7u})if(!n::handler(h))return false;
    return n::GetPlayerId()==player&&n::GetPlayerChar(player)==me&&n::DoesCharExist(me)&&n::IsPlayerPlaying(player)&&!n::IsPlayerDead(player)&&!n::IsCharDead(me)&&n::invoke<bool>(0x30CD2F1Fu,player)&&LLMPMiniAccess(false,me)==MiniAccess::Ready&&!n::invoke<bool>(interior_scene)&&!n::invoke<bool>(0x6C4568A7u)&&n::GetPlayerChar(player)==me;
  };
  static WindowsGuestCarContinuity guest_car_continuity;
  const auto guest_scene_ready=[&](){
    const auto at=Clock::now();if(!host_car_sync_enabled()||!cars_ready||!n::handler(0x5BF03315u)||!client.connected(at)||!ambient_ped_guest||
      !ambient_vehicle_guest_allowed(parked_allowed,client.identity(),client.story(at))||menu_reentry||!trainer_edges.window||trainer_edges.window!=LLMPTrainerFocusedWindow()||!car_return_ready())return false;
    for(uint32_t h:{0x59EE3A11u,0x5DE43980u,0x4ECE1AD2u,0x2BC64736u})if(!n::handler(h))return false;
    return !n::invoke<bool>(0x59EE3A11u)&&!n::invoke<bool>(0x2BC64736u)&&!(n::invoke<bool>(0x5DE43980u)&&!n::invoke<bool>(0x4ECE1AD2u))&&car_return_ready()&&trainer_edges.window==LLMPTrainerFocusedWindow();
  };
  const bool guest_frame_ready=guest_car_continuity.frame(uint32_t(me),guest_scene_ready(),resumed_from_hold,guest_car.native_continuity_lost(),guest_car.state()!=GuestCarTake::State::Idle,now);
  const auto guest_native_ready=[&](){return guest_frame_ready&&guest_scene_ready();};
  // LLV3 uses the already claimed network ID, never a fresh raw-handle lookup
  // as proof. A different ID at the same handle is left entirely untouched.
  const auto guest_claim_identity=[&](uint32_t h,uint64_t id,uint32_t model,bool refresh=true){
    const auto cut=guest_vehicle_cut();
    if(!guest_vehicle_allocations.peek_id(h,id,model,cut,now)||!guest_native_ready()||!parked_vehicle_raw_identity(h,model)||!guest_native_ready()||!guest_vehicle_unchanged(cut))return false;
    return !refresh||guest_vehicle_allocations.refresh_id(h,id,model,cut,now);
  };
  const auto guest_claim_free=[&](uint32_t h,uint64_t id,uint32_t model,bool refresh=true){
    const auto cut=guest_vehicle_cut();
    if(!guest_vehicle_allocations.peek_id(h,id,model,cut,now)||!guest_claim_identity(h,id,model,false)||!n::handler(0x71184DA3u)||!n::handler(0x21CC647Fu)||h==uint32_t(local_car)||
       (n::IsCharInAnyCar(me)&&uint32_t(n::StoreCarCharIsInNoSave(me))==h)||parked_vehicle_occupancy(h)!=AmbientVehicleOccupancy::Empty||!guest_claim_identity(h,id,model,false)||!guest_vehicle_unchanged(cut))return false;
    return !refresh||guest_vehicle_allocations.refresh_id(h,id,model,cut,now);
  };
  const auto guest_borrowed_empty=[&](uint32_t h){const auto& e=guest_car.original_record();return guest_native_ready()&&(guest_car.return_selected()?guest_claim_free(h,e.id,e.model):borrowed_car_empty(h));};
  struct {std::function<bool(uint32_t,uint32_t)> identity,free;std::function<Pose(uint32_t)> position;std::function<void(uint32_t)> open,close,enter,forget,abandon,abandon_enter,abandon_unproven;} guest_car_native{
    [&](uint32_t h,uint32_t model){return guest_native_ready()&&(guest_car.return_selected()?guest_claim_identity(h,guest_car.original_record().id,model):parked_vehicle_identity(h,model));},
    [&](uint32_t h,uint32_t model){return guest_native_ready()&&(guest_car.return_selected()?guest_claim_free(h,guest_car.original_record().id,model):parked_vehicle_free(h,model));},parked_vehicle_position,
    [&](uint32_t h){const auto empty=[&](){return guest_borrowed_empty(h);};if(!empty())return;n::FreezeCarPosition(h,false);if(!empty())return;n::SetCarCollision(h,true);if(!empty())return;n::SetCarCanBeDamaged(h,true);if(!empty())return;if(n::handler(0x6702757Cu))n::invoke(0x6702757Cu,n::Vehicle(h),1u);},
    [&](uint32_t h){const auto empty=[&](){return guest_borrowed_empty(h);};if(!empty())return;n::FreezeCarPosition(h,true);if(!empty())return;n::SetCarCollision(h,false);if(!empty())return;n::SetCarCanBeDamaged(h,false);},
    [&](uint32_t h){if(!guest_native_ready()||!guest_borrowed_empty(h)||!guest_native_ready())return;n::invoke(0x5BF03315u,me,n::Vehicle(h),6000u);},
    [&](uint32_t h){AmbientVehicleReleaseGuard release{guest_vehicle_allocations,h};const auto empty=[&](){return guest_native_ready()&&parked_vehicle_free(h,guest_vehicle_allocations.model(h));};if(!empty())return;n::FreezeCarPosition(h,false);if(!empty())return;n::SetCarCollision(h,true);if(!empty())return;n::SetCarCanBeDamaged(h,true);if(!empty())return;if(n::handler(0x20C76FD1u)){n::Vehicle given=n::Vehicle(h);if(empty())n::invoke(0x20C76FD1u,&given);}},
    [&](uint32_t h){if(!guest_car.return_selected())guest_vehicle_allocations.abandon(h);},
    // No audited exact TASK_ENTER_CAR_AS_DRIVER identity. Never ClearCharTasks
    // or refreeze a car after an uncertain enter intent; let its 6 s limit run.
    [&](uint32_t){guest_car_continuity.defer_task(now);},
    [&](uint32_t){}};
  if(!guest_native_ready())guest_car.withdraw_native(client,guest_car_native,now);
  // The return offer is frame-local and one-shot. Do not bind the new ID
  // until placement and final native readback succeed. On failure the
  // original detached record stays protected by the ledger; readmit retires
  // the failed new visual via abandoned/ACK false, without touching raw cars.
  struct PendingGuestCarReturn {uint32_t handle;HostCarReturnBinding binding;EntityPoolLayout pool;Clock::time_point frame;};
  std::optional<PendingGuestCarReturn> pending_guest_car_return;
  struct : decltype(guest_car_native) {
    std::function<bool(uint32_t,uint64_t,uint32_t)> return_identity;
    std::function<bool(uint32_t,uint64_t,uint64_t,uint32_t,const HostCarReturnBinding&)> return_rebind;
    std::function<bool(uint32_t,uint32_t,Pose,const HostCarReturnBinding&)> return_place;
  } guest_car_v3{guest_car_native,
    [&](uint32_t h,uint64_t old_id,uint32_t model){return guest_claim_identity(h,old_id,model);},
    [&](uint32_t h,uint64_t old_id,uint64_t new_id,uint32_t model,const HostCarReturnBinding& binding){
      pending_guest_car_return.reset();
      const auto cut=guest_vehicle_cut();
      if(!new_id||new_id==old_id||old_id!=binding.old_id||new_id!=binding.new_id||model!=binding.model||!guest_native_ready()||!client.host_car_return_record(binding,Clock::now())||
         !guest_vehicle_allocations.peek_id(h,old_id,model,cut,now)||!guest_claim_free(h,old_id,model,false)||!guest_vehicle_unchanged(cut)||guest_vehicle_allocations.blocked(new_id,h)||
         !client.host_car_return_record(binding,Clock::now())||!guest_native_ready()||!guest_vehicle_unchanged(cut))return false;
      pending_guest_car_return=PendingGuestCarReturn{h,binding,EntityPoolReader::identity(cut),now};
      return true;
    },
    [&](uint32_t h,uint32_t model,Pose target,const HostCarReturnBinding& binding){
      const auto pending=pending_guest_car_return;
      pending_guest_car_return.reset();
      if(!pending||pending->handle!=h||pending->frame!=now||model!=binding.model||!same_car_return(pending->binding,binding)||pending->binding.cut!=binding.cut||pending->binding.state!=binding.state)return false;
      const auto record_matches=[&](){const auto current=client.host_car_return_record(binding,Clock::now());
        return current&&current->id==binding.new_id&&current->model==model&&current->x==target.x&&current->y==target.y&&current->z==target.z&&current->heading==target.h;};
      // In-flight checks stay on the original exact ID and never renew it.
      // No new ID or canonical return entry exists on a failed placement,
      // including a partial native write or a failed final readback/cut.
      const auto safe=[&](bool commit=false){const auto cut=guest_vehicle_cut();
        if(EntityPoolReader::identity(cut)!=pending->pool||!record_matches()||!guest_vehicle_allocations.peek_id(h,binding.old_id,model,cut,now)||!guest_native_ready()||n::IsCharInAnyCar(me)||
           !guest_claim_free(h,binding.old_id,model,false)||guest_vehicle_allocations.blocked(binding.new_id,h)||!record_matches()||!guest_native_ready()||!guest_vehicle_unchanged(cut))return false;
        if(!commit)return true;
        if(!guest_vehicle_allocations.rebind_id(h,binding.old_id,binding.new_id,model,cut,now))return false;
        if(canonical_enabled){canonical_identity.note_return(h,EntityPoolReader::identity(cut),binding);}
        return true;
      };
      if(!safe())return false;
      n::SetCarCoordinatesNoOffset(h,{target.x,target.y,target.z});if(!safe())return false;
      n::invoke(0x75E40528,h,target.h);if(!safe())return false;
      n::FreezeCarPosition(h,true);if(!safe())return false;
      n::SetCarCollision(h,false);if(!safe())return false;
      n::SetCarCanBeDamaged(h,false);
      return safe()&&AmbientVehicleWitness::allocation_matches(target,parked_vehicle_position(h))&&safe(true);
    }};
  const auto canonical_vehicle_empty=[&](uint32_t h){const auto count=raw_seats(n::Vehicle(h));if(count>8)return false;for(uint8_t seat=0;seat<=count;++seat){const auto who=traffic_seat_read(h,seat);if(!who||*who)return false;}return raw_seats(n::Vehicle(h))==count;};
  // Existing mirror handle becomes the new projection, directly adapted MIT
  // BindWorldVehicle. We transfer no occupied/foreign/mission handle and
  // perform no extra spawn, native movement or seat change in this step.
  if(canonical_enabled&&canonical_identity.ready()&&car_natives&&ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story))for(const auto& move:canonical_identity.moves(now)){
    const auto* next=client.world_entity(move.new_id);const auto source=client.host_vehicle_visual_source(now);const auto cut=guest_vehicle_cut();
    if(!next||next->kind!=WorldVehicle||next->model!=move.model||!valid_world(*next)||next->op==WorldDespawn||!source.applies(*next,now)||parked_visuals.verified_vehicle_handle(move.old_id)!=move.handle||!cut.complete()||EntityPoolReader::identity(cut)!=move.pool||!guest_vehicle_allocations.matches_id(move.handle,move.old_id,move.model,cut,now)||!parked_vehicle_free(move.handle,move.model)||!canonical_vehicle_empty(move.handle))continue;
    const auto actual=parked_vehicle_position(move.handle);if(parked_visuals.vehicle_scope(move.handle,move.model,actual)!=move.old_id||!AmbientVehicleWitness::allocation_matches({next->x,next->y,next->z,next->heading},actual)||!guest_vehicle_unchanged(cut)||guest_vehicle_allocations.blocked(move.new_id,move.handle))continue;
    const auto h=parked_visuals.detach(move.old_id);if(h!=move.handle)continue;
    if(!guest_vehicle_allocations.rebind(h,move.new_id,move.model,cut,now)){if(!parked_visuals.attach(move.old_id,h,actual))guest_vehicle_allocations.abandon(h);continue;}
    if(!canonical_identity.stage(move,now)){guest_vehicle_allocations.abandon(h);continue;}
    traffic_drivers.forget(h);traffic_passengers.forget(h);
  }
  if(car_natives)parked_visuals.tick(ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story),parked_story.id,upstream_ambient_input(client,now),now,
    [&](const WorldEntity& e)->AmbientVehicleAllocation{
      if(!vehicle_here(e.model))return {};
      if(!moving_traffic_record(e)&&!ambient_vehicle_sync_enabled())return {};
      if(!moving_traffic_record(e)&&guest_car.defer_new_parked(uint32_t(local_car),now)){if(!guest_native_ready())return {0,false,true};auto returned=guest_car.readmit(client,guest_car_v3,e,now);if(!returned.handle&&!returned.abandoned)returned.deferred=true;return returned;}
      const auto row=canonical_identity.world(e.id,WorldVehicle);
      if(canonical_enabled){
       if(!row||row->model!=e.model)return {};
       if(canonical_identity.has_staged(e.id)){const auto adopted=canonical_identity.adopt(*row,now,[&](uint32_t h,EntityPoolLayout pool){const auto cut=guest_vehicle_cut();return cut.complete()&&EntityPoolReader::identity(cut)==pool&&guest_vehicle_allocations.matches_id(h,e.id,e.model,cut,now)&&parked_vehicle_free(h,e.model)&&canonical_vehicle_empty(h)&&AmbientVehicleWitness::allocation_matches({e.x,e.y,e.z,e.heading},parked_vehicle_position(h))&&guest_vehicle_unchanged(cut);});return adopted?AmbientVehicleAllocation{adopted,false}:AmbientVehicleAllocation{0,false,true};}
       if(!canonical_identity.can_birth(*row))return {};
      }
      if(!guest_vehicle_allocations.room()||guest_vehicle_allocations.blocked(e.id))return {};
      // A car of the guest's own traffic nearby does not block the host's: the
      // new handle is proven below, never taken from an area query.
      n::RequestModel(e.model);if(!n::HasModelLoaded(e.model))return {};
      const auto before=guest_vehicle_cut();if(!before.complete())return {};
      n::Vehicle h=0;n::invoke(0x2F1D6843,e.model,e.x,e.y,e.z,&h,replica_register_with_gta_network);n::MarkModelAsNoLongerNeeded(e.model);
      if(!h)return {};
      const auto after=guest_vehicle_cut();
      if(parked_visuals.uses(uint32_t(h))||!parked_vehicle_raw_identity(uint32_t(h),e.model)||!AmbientVehicleWitness::allocation_matches({e.x,e.y,e.z,e.heading},parked_vehicle_position(uint32_t(h)))||
        !guest_vehicle_unchanged(after)||!guest_vehicle_allocations.birth(e.id,uint32_t(h),e.model,before,after,now)){
        guest_vehicle_allocations.uncertain_birth(e.id,uint32_t(h),before,after);return {0,true};}
      if(!parked_vehicle_free(uint32_t(h),e.model)){guest_vehicle_allocations.abandon(uint32_t(h));return {0,true};}
      n::FreezeCarPosition(h,true);if(!parked_vehicle_free(uint32_t(h),e.model)){guest_vehicle_allocations.abandon(uint32_t(h));return {0,true};}
      n::SetCarCollision(h,false);if(!parked_vehicle_free(uint32_t(h),e.model)){guest_vehicle_allocations.abandon(uint32_t(h));return {0,true};}
      n::SetCarCanBeDamaged(h,false);if(!parked_vehicle_free(uint32_t(h),e.model)){guest_vehicle_allocations.abandon(uint32_t(h));return {0,true};}
      if(canonical_enabled&&(!row||!canonical_identity.birth(*row,uint32_t(h),EntityPoolReader::identity(after),now))){guest_vehicle_allocations.abandon(uint32_t(h));return {0,true};}return {uint32_t(h),false};
    },
    [&](uint32_t h,uint32_t model,AmbientVehicleWitness& witness){
      if(!parked_vehicle_identity(h,model)||!witness.matches(parked_vehicle_position(h))||!parked_vehicle_identity(h,model)){witness.abandon();return false;}
      const auto occupancy=parked_vehicle_occupancy(h);
      if(occupancy==AmbientVehicleOccupancy::Unknown){witness.abandon();return false;}
      if(occupancy==AmbientVehicleOccupancy::Occupied)return false;
      if(!parked_vehicle_free(h,model)){witness.abandon();return false;}
      return true;
    },
    [&](uint32_t h,const WorldEntity& e,AmbientVehicleWitness& witness)->bool{
      const auto still_owned=[&](){return parked_vehicle_free(h,e.model)&&witness.matches(parked_vehicle_position(h))&&parked_vehicle_free(h,e.model);};
      if(!still_owned()){witness.abandon();return false;}
      const auto appearance_natives=[&](){return n::handler(0x6CAC3D62u)&&n::handler(0x571152F5u)&&n::handler(0x06441EAFu)&&n::handler(0x02A57428u);};
      witness.apply(e,client.parked_appearance_capable(now)&&appearance_natives(),now,[&](){return appearance_natives()&&still_owned();},[&](){return parked_appearance_read(h);},
        [&](uint32_t primary,uint32_t secondary){n::ChangeCarColour(n::Vehicle(h),int32_t(primary),int32_t(secondary));},
        [&](float dirt){n::invoke(0x02A57428u,n::Vehicle(h),dirt);});
      if(!still_owned()){witness.abandon();return false;}
      n::SetCarCoordinatesNoOffset(h,{e.x,e.y,e.z});
      if(!parked_vehicle_identity(h,e.model)||!witness.observe_move({e.x,e.y,e.z,e.heading},parked_vehicle_position(h))||!parked_vehicle_free(h,e.model)){witness.abandon();return false;}
      n::invoke(0x75E40528,h,e.heading);
      if(!parked_vehicle_identity(h,e.model)){witness.abandon();return false;}
      const bool here=witness.observe_move({e.x,e.y,e.z,e.heading},parked_vehicle_position(h));
      if(!here||!parked_vehicle_free(h,e.model)){witness.abandon();return false;}
      if(canonical_enabled){const auto row=canonical_identity.world(e.id,WorldVehicle);const auto cut=guest_vehicle_cut();if(row&&cut.complete()&&guest_vehicle_unchanged(cut))canonical_identity.refresh(*row,h,EntityPoolReader::identity(cut),now);}
      if(here&&moving_traffic_record(e)){
        const auto driver=client.host_seat(e.id,0,now);traffic_drivers.seat(h,driver,now,traffic_driver_ops);
        if(canonical_enabled&&driver&&traffic_drivers.matches(h,*driver,now,traffic_driver_ops)){const auto row=canonical_identity.seat(*driver);const auto ped=traffic_seat_read(h,0);if(row&&ped&&*ped)canonical_identity.refresh(*row,*ped,traffic_driver_ops.proof(*ped),now);}
        const auto seats=raw_seats(n::Vehicle(h));if(seats<=8u)for(uint8_t seat=1;seat<=seats;++seat){const auto who=client.host_passenger(e.id,seat,now);traffic_passengers.seat(h,seat,who,now,traffic_passenger_ops);if(canonical_enabled&&who&&traffic_passengers.matches(h,*who,now,traffic_passenger_ops)){const auto row=canonical_identity.seat(*who);const auto ped=traffic_seat_read(h,seat);if(row&&ped&&*ped)canonical_identity.refresh(*row,*ped,traffic_passenger_ops.proof(*ped),now);}}
      }
      return here; // credited only with readback at the record
    },
    [&](uint32_t h,uint32_t model,const AmbientVehicleWitness& witness){
      AmbientVehicleReleaseGuard release_vehicle{guest_vehicle_allocations,h};TrafficDriverRelease release_driver{traffic_drivers,h};TrafficPassengerRelease release_passengers{traffic_passengers,h};
      if(!parked_vehicle_identity(h,model)||!witness.matches(parked_vehicle_position(h))||!parked_vehicle_identity(h,model))return;
      const auto occupancy=parked_vehicle_occupancy(h);if(occupancy==AmbientVehicleOccupancy::Unknown||!parked_vehicle_identity(h,model))return;
      if(occupancy==AmbientVehicleOccupancy::Occupied){const auto same=[&](){return parked_vehicle_identity(h,model)&&witness.matches(parked_vehicle_position(h));};if(!same())return;n::FreezeCarPosition(h,false);if(!same())return;n::SetCarCollision(h,true);if(!same())return;n::SetCarCanBeDamaged(h,true);return;}
      traffic_passengers.leave(h,now,traffic_passenger_ops);traffic_drivers.leave(h,now,traffic_driver_ops);
      if(!parked_vehicle_free(h,model)||!witness.matches(parked_vehicle_position(h)))return;
      n::Vehicle handle=static_cast<n::Vehicle>(h);n::DeleteCar(handle);
    },[&](uint32_t h){guest_vehicle_allocations.abandon(h);traffic_drivers.forget(h);traffic_passengers.forget(h);});
  if(canonical_enabled&&canonical_identity.ready())if(const auto pending=canonical_identity.pending_return()){
    const auto& b=pending->binding;const auto receipt=client.host_identity_transfer(b.guest,b.old_id,b.seq,now);
    if(receipt)canonical_identity.complete_return(*receipt,now,[&](uint32_t h,EntityPoolLayout pool){const auto cut=guest_vehicle_cut();return parked_visuals.verified_vehicle_handle(b.new_id)==h&&cut.complete()&&EntityPoolReader::identity(cut)==pool&&guest_vehicle_allocations.matches_id(h,b.new_id,b.model,cut,now)&&parked_vehicle_free(h,b.model)&&canonical_vehicle_empty(h)&&guest_vehicle_unchanged(cut);});
  }
  // Both features that touch the guest's own world need the same evidence:
  // the host's whole scene around this player, read back in this frame.
  bool host_scene_complete=false,entering_scene_complete=false;
  if(guest_population_enabled()||host_car_sync_enabled()||ambient_ped_guest){const auto host_state=client.story(now);GuestPopulationProof proof{};proof.own=own;
   proof.guest=ambient_ped_guest&&ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story);
   proof.playable=guest_cleanup_ready&&participation_ready&&LLMPMiniAccess(false,me)==MiniAccess::Ready;
   proof.cover=client.host_world_coverage(now);proof.proven=ambient_peds.verified_records();const auto placed_cars=parked_visuals.verified_records();proof.proven.insert(proof.proven.end(),placed_cars.begin(),placed_cars.end());
   if(proof.cover&&!proof.cover->region.omitted){const auto status=client.host_world_status(now);const auto& cover=*proof.cover;
    if(status.observation&&status.committed==cover.commit&&status.host==cover.region.host&&status.incarnation==cover.region.inc&&status.epoch==cover.region.epoch)
     for(const auto& e:placed_cars)if(moving_traffic_record(e)&&moving_seats_verified(e,parked_visuals.verified_vehicle_handle(e.id),now,traffic_drivers,traffic_passengers,traffic_driver_ops,traffic_passenger_ops,
       [&](uint32_t h){return raw_seats(n::Vehicle(h));},[&](uint64_t id){return client.host_seat(id,0,now);},[&](uint64_t id,uint8_t seat){return client.host_passenger(id,seat,now);}))
      proof.moving_seats.push_back({e.id,e.owner,status.incarnation,status.epoch,status.committed});
   }
   for(const auto& r:client.peers)if(host_state.id&&r.id==host_state.id)proof.host_fresh=remote_pose_fresh(r.seen,now);
   if(n::handler(0x12AA6D71u)){uint32_t level=0xffffffffu;n::invoke(0x12AA6D71u,player,&level);proof.wanted_clear=level==0;}
   if(const auto line=mirror_frame.observe(guest_population.verdict(proof),now,client.identity(),host_state.id,host_state.epoch))log::info("LLMP mirror rehearsal: {}",*line);
   const bool wanted=(guest_population_enabled()||host_car_sync_enabled())&&guest_population.wanted(proof,now);host_scene_complete=wanted&&guest_population.complete(proof);
   // Detached-car allowance is local to the already accepted boarding task.
   if(!host_scene_complete&&guest_native_ready()&&guest_car.entering_grant(client,now)&&!parked_visuals.uses(guest_car.handle())){
     const auto& original=guest_car.original_record();if(guest_car_v3.return_identity(guest_car.handle(),original.id,original.model))entering_scene_complete=windows_entering_scene(guest_population,proof,original);
   }
   population_frame.want=guest_population_enabled()&&wanted;}
  const auto replica_ped=[&](uint32_t h){return traffic_drivers.uses(h,now,traffic_driver_ops)||traffic_passengers.uses(h,now,traffic_passenger_ops)||ambient_peds.uses(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;});};
  const auto replica_car=[&](uint32_t h){return guest_vehicle_allocations.protects_handle(h)||parked_visuals.uses(h)||objective_visuals.uses_vehicle(h)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.car)==h;});};
  struct Known {decltype(replica_ped)& ped;decltype(replica_car)& car;} known_replica{replica_ped,replica_car};
  struct SceneCallbacks {std::function<uint32_t(Pose,float)> ped,car;std::function<bool(uint32_t,Pose&)> removable_ped,removable_car;std::function<SceneErase(uint32_t,Pose)> erase_ped,erase_car;};
  const bool scene_ready=[](){for(uint32_t h:{0x6ED17CF8u,0x0A7E36E5u,0x59471B11u,0x59E3553Fu,0x22457083u,0x554014F1u,0x1BDA0DA5u,0x0E3B49BFu,0x7F71342Du})if(!n::handler(h))return false;return true;}();
  const auto scene_car_cut=[&](){const auto pc=guest_ped_cut();if(!pc.complete())return EntityPoolCut{};const auto c=guest_vehicle_cut();if(!c.complete())return EntityPoolCut{};if(n::IsCharInAnyCar(me)){const auto actual=n::StoreCarCharIsInNoSave(me);if(!actual||!c.contains(uint32_t(actual)))return EntityPoolCut{};}if(!guest_ped_pool.unchanged(windows_guest_read,pc))return EntityPoolCut{};return c;};
  const auto scene_ped_unchanged=[&](const EntityPoolCut& c){return guest_ped_pool.unchanged(windows_guest_read,c);};
  const auto ped_sample=[&](uint32_t h,Pose& at)->uint32_t{const auto p=n::Ped(h);const auto eligible=[&](){return windows_ambient_ped_candidate(p,me,true,known_replica.ped)&&!n::invoke<bool>(0x59471B11u,p);};if(!eligible())return 0;const auto model=n::GetCharModel(p);if(!ordinary_ped_model_allowed(model))return 0;at=windows_ambient_sample_pose(p,false);return n::GetCharModel(p)==model&&eligible()?model:0;};
  const auto car_sample=[&](uint32_t h,Pose& at)->uint32_t{const auto car=n::Vehicle(h);const auto eligible=[&](){if(!windows_ambient_car_candidate(car,me,local_car,known_replica.car)||n::invoke<bool>(0x59E3553Fu,car))return false;n::Ped d=-1;n::invoke(0x22457083u,car,&d);if(d!=0)return false;uint32_t seats=0xffffffffu;n::invoke(0x554014F1u,car,&seats);if(seats>8u)return false;for(uint32_t i=0;i<seats;++i)if(!n::IsCarPassengerSeatFree(car,i))return false;d=-1;n::invoke(0x22457083u,car,&d);return d==0;};if(!eligible())return 0;const auto model=n::GetCarModel(car);if(!civilian_traffic_model(model))return 0;at=windows_ambient_sample_pose(car,true);return n::GetCarModel(car)==model&&eligible()?model:0;};
  std::optional<SceneLocalProof> ped_proof,car_proof;
  guest_scene_cleaner.tick(scene_ready&&guest_population_enabled()&&host_scene_complete,own,now,SceneCallbacks{
   [&](Pose c,float r){n::Ped h=0;n::invoke(0x6ED17CF8u,c.x,c.y,c.z,r,r,r,&h);return h>0?uint32_t(h):0u;},
   [&](Pose c,float r){n::Vehicle h=0;n::invoke(0x0A7E36E5u,c.x,c.y,c.z,r,0u,false,&h);return h>0?uint32_t(h):0u;},
   [&](uint32_t h,Pose& at){ped_proof=scene_local_proof(h,guest_ped_cut,ped_sample,scene_ped_unchanged);if(!ped_proof)return false;at=ped_proof->at;return true;},
   [&](uint32_t h,Pose& at){car_proof=scene_local_proof(h,scene_car_cut,car_sample,guest_vehicle_unchanged);if(!car_proof)return false;at=car_proof->at;return true;},
   [&](uint32_t h,Pose center){return scene_local_erase(ped_proof,h,center,guest_ped_cut,ped_sample,scene_ped_unchanged,[](uint32_t p){n::Ped ped=n::Ped(p);n::DeleteChar(ped);});},
   [&](uint32_t h,Pose center){return scene_local_erase(car_proof,h,center,scene_car_cut,car_sample,guest_vehicle_unchanged,[](uint32_t h){n::Vehicle car=n::Vehicle(h);n::DeleteCar(car);});}});
  if(cars_ready){
    for(size_t i=0;i<avatars.size();++i){
      auto& a=avatars[i];const auto& r=client.peers[i];
      if(!a.id||a.id!=r.id||!ours(a)||!r.goal.seat||!remote_pose_fresh(r.seen,now)||!n::handler(0x71184DA3u))continue;
      // A model-only legacy passenger claim is not a car incarnation. Existing
      // read-only scene coverage is an additional rejection gate, not new ownership.
      auto target_for=[&]()->n::Vehicle{
        const auto self=client.identity();const auto* meta=client.world_entity(r.id);
        if(!ours(a)||!observe_peer_ped(a,r))return 0;
        if(r.goal.owner==self){
          const auto donor=AmbientOverlap::local_donor(own,self,seats);
          if(!local_car||!AmbientOverlap::passenger_matches(r,meta,now,self,donor,seats,client.peers)||!local_passenger_driver())return 0;
          const auto& cut=peer_car_cut();
          if(!cut.complete()||!cut.contains(uint32_t(local_car))||!guest_vehicle_unchanged(cut)||!local_passenger_driver()||!observe_peer_ped(a,r))return 0;
          return local_car;
        }
        size_t donor=avatars.size();for(size_t j=0;j<avatars.size();++j)if(client.peers[j].id==r.goal.owner){if(donor!=avatars.size())return 0;donor=j;}
        if(donor==avatars.size())return 0;
        auto& d=avatars[donor];const auto& peer=client.peers[donor];const auto map=driver_seat_map(client.world_entity(peer.id),peer.goal,now);
        if(!AmbientOverlap::passenger_matches(r,meta,now,self,peer.goal,map,client.peers)||!named_peer_car_covered(d,peer)||raw_seats(d.car)!=map.count||!named_peer_car_covered(d,peer)||!observe_peer_ped(a,r))return 0;
        return d.car;
      };
      const auto target=target_for();const uint32_t seat=r.goal.seat-1;
      const auto hold=[&](bool waiting){a.seat_hold.set(waiting,[&](bool value){n::FreezeCharPosition(a.ped,value);});};
      const bool in_car=n::IsCharInAnyCar(a.ped);const auto previous=in_car?n::StoreCarCharIsInNoSave(a.ped):0;
      if(in_car&&!previous)continue; // a zero handle is not proof of on-foot
      const auto still_target=[&](){return target&&target_for()==target&&n::DoesVehicleExist(target)&&seat<max_seats(target);};
      if(still_target()&&in_car&&previous==target&&seat_of(target,a.ped)==r.goal.seat&&still_target()){hold(false);continue;}
      if(seat_intents.ped_pending(uint32_t(a.ped),now))continue;
      if(previous){
        // Unknown/stale recipient identity cannot authorize even an exit.
        if(!still_target()||!observe_peer_ped(a,r))continue;
        const auto tracked_previous=[&](){
          if(!seat_of(previous,a.ped))return false;
          if(previous==local_car){const auto& cut=peer_car_cut();return local_passenger_driver()&&cut.complete()&&cut.contains(uint32_t(previous))&&guest_vehicle_unchanged(cut)&&local_passenger_driver();}
          size_t donor=avatars.size();for(size_t j=0;j<avatars.size();++j)if(avatars[j].car==previous){if(donor!=avatars.size())return false;donor=j;}
          return donor!=avatars.size()&&named_peer_car_covered(avatars[donor],client.peers[donor]);
        };
        if(!tracked_previous()||!ours(a)||!n::handler(0x6A77506Au)||!still_target()||!observe_peer_ped(a,r)||!n::IsCharInAnyCar(a.ped)||n::StoreCarCharIsInNoSave(a.ped)!=previous||!tracked_previous()||!still_target())continue;
        // A void exit is not proof of a free seat. Do not mount or move in
        // this frame; check actual on-foot and live donor again later.
        seat_intents.mark(uint32_t(previous),uint32_t(a.ped),now);
        n::WarpCharFromCarToCoord(a.ped,{a.current.x,a.current.y,a.current.z});continue;
      }
      if(still_target()&&seat_of(target,a.ped))continue; // inconsistent seat table
      if(still_target()&&ours(a)&&!n::IsCharInAnyCar(a.ped)&&n::IsCarPassengerSeatFree(target,seat)){
        hold(false);
        // Re-check the reciprocal donor and actual free seat after the native hold release.
        if(!still_target()||!ours(a)||n::IsCharInAnyCar(a.ped)||!n::IsCarPassengerSeatFree(target,seat)||!still_target())continue;
        seat_intents.mark(uint32_t(target),uint32_t(a.ped),now);n::WarpCharIntoCarAsPassenger(a.ped,target,seat);continue;
      }
      if(!ours(a)||!observe_peer_ped(a,r)||n::IsCharInAnyCar(a.ped))continue;
      hold(true);
      if(ours(a)&&observe_peer_ped(a,r)&&!n::IsCharInAnyCar(a.ped))n::SetCharCoordinatesNoOffset(a.ped,{a.current.x,a.current.y,a.current.z});
    }
    const bool ride_pressed=physical_f12&&!menu_reentry&&trainer_edges.window&&trainer_edges.window==LLMPTrainerFocusedWindow()&&connected&&!menu.open();
    if(ride_pressed){
      if(own.seat)n::WarpCharFromCarToCoord(me,{own.x+2.5f,own.y,own.z+0.2f});
      else if(!local_car){
        for(const auto& d:avatars)if(car_ours(d)&&ours(d)){
          const Remote* fresh_donor=nullptr;for(const auto& p:client.peers)if(fresh_remote_driver(p,d.id,d.car_kind,now)&&driver_replica_matches(p.goal,d.car_serial)){fresh_donor=&p;break;}
          if(!fresh_donor||n::GetDriverOfCar(d.car)!=d.ped||!n::IsCharInAnyCar(d.ped)||n::StoreCarCharIsInNoSave(d.ped)!=d.car)continue;
          const auto v=n::GetCarCoordinates(d.car);const float dx=v.x-own.x,dy=v.y-own.y,dz=v.z-own.z;
          if(dx*dx+dy*dy+dz*dz>25.f)continue;
          const auto* meta=client.world_entity(d.id);const Pose remote_car=fresh_donor->goal;
          const auto map=driver_seat_map(meta,remote_car,now);const auto story=client.story(now);
          const bool require_known=remote_car.vehicle||(story.active&&story.id==d.id);
          bool entered=false;
          for(uint32_t seat=0;seat<max_seats(d.car);++seat)
            if(driver_seat_available(map,seat,require_known)&&n::IsCarPassengerSeatFree(d.car,seat)){seat_intents.mark(uint32_t(d.car),uint32_t(me),now);n::WarpCharIntoCarAsPassenger(me,d.car,seat);entered=true;break;}
          if(!entered&&require_known)log::info("LLMP: vehicle has no confirmed free passenger seat");
          if(entered)break;
        }
      }
    }
  // LLV1 host: another player may take a parked car of this world. Only this
  // game's own readback proves it empty; nobody is ever put out of a car.
  auto granted_car_usable=[&](uint32_t h,uint32_t hash,uint32_t body){
    const auto car=n::Vehicle(h);
    if(!h||!n::DoesVehicleExist(car)||n::GetCarModel(car)!=hash||car==local_car||(n::IsCharInAnyCar(me)&&n::StoreCarCharIsInNoSave(me)==car)||parked_visuals.uses(h)||objective_visuals.uses_vehicle(h)||
      std::any_of(avatars.begin(),avatars.end(),[&](const auto& q){return q.car==car;}))return false;
    n::Vehicle getting_in=0;n::invoke(0x1B067237u,me,&getting_in);if(getting_in==car)return false; // the host is getting in
    n::Ped at_wheel=-1;n::invoke(0x22457083u,car,&at_wheel);if(at_wheel&&at_wheel!=n::Ped(body))return false;
    const uint32_t seats=raw_seats(car);if(seats>8u)return false;for(uint32_t q=0;q<seats;++q)if(!n::IsCarPassengerSeatFree(car,q))return false;
    return true;};
  const bool host_cars_ready=host_car_sync_enabled()&&host_world_cut_enabled()&&cars_ready&&connected&&n::handler(0x1B067237u)&&n::handler(0x22457083u)&&n::handler(0x554014F1u)&&n::handler(0x1BDA0DA5u)&&n::handler(0x71184DA3u);
  const auto return_status=client.host_world_status(now);
  const auto return_game_ready=host_cars_ready&&car_return_ready();
  const auto grant_pool_usable=[&](uint32_t h,uint32_t model,uint32_t body,bool mode,EntityPoolLayout pool){
    if(!mode)return granted_car_usable(h,model,body);
    const auto cut=guest_vehicle_cut();return return_game_ready&&cut.complete()&&EntityPoolReader::identity(cut)==pool&&cut.contains(h)&&granted_car_usable(h,model,body)&&guest_vehicle_unchanged(cut);
  };
  car_return_frame.host_observed=true;
  host_car_grants.observe_return(client,return_game_ready,now,
    [&](uint64_t guest,uint32_t h,uint32_t model){
      HostCarGrants::ReturnObservation o{};const Remote* r=nullptr;for(const auto& q:client.peers)if(q.id==guest)r=&q;
      if(!r||!remote_pose_fresh(r->seen,now)||!valid(r->goal))return o;
      Avatar* body=nullptr;for(auto& a:avatars)if(a.id==guest&&ours(a)&&observe_peer_ped(a,*r))body=&a;
      const auto cut=guest_vehicle_cut();if(!cut.complete()||!cut.contains(h))return o;
      const auto car=n::Vehicle(h);if(!n::DoesVehicleExist(car)||n::GetCarModel(car)!=model||car==local_car||(n::IsCharInAnyCar(me)&&n::StoreCarCharIsInNoSave(me)==car)||parked_visuals.uses(h)||objective_visuals.uses_vehicle(h))return o;
    n::Ped wheel=-1;n::invoke(0x22457083u,car,&wheel);if(wheel<0)return o;
    const auto count=raw_seats(car);if(count>8)return o;for(uint32_t q=0;q<count;++q)if(!n::IsCarPassengerSeatFree(car,q))return o;
    o.empty=wheel==0;
    if(wheel){if(!body||wheel!=body->ped||!n::IsCharInAnyCar(body->ped)||n::StoreCarCharIsInNoSave(body->ped)!=car)return o;o.at_wheel=true;}
    n::Vehicle getting_in=-1;n::invoke(0x1B067237u,me,&getting_in);if(getting_in<0||getting_in==car)return o;
    if(raw_seats(car)!=count)return o;for(uint32_t q=0;q<count;++q)if(!n::IsCarPassengerSeatFree(car,q))return o;
    n::Ped again=-1;n::invoke(0x22457083u,car,&again);if(again!=wheel||!n::DoesVehicleExist(car)||n::GetCarModel(car)!=model)return o;
      const auto map=driver_seat_map(client.world_entity(guest),r->goal,now);
      o.peer_driver_pose=fresh_remote_driver(*r,guest,r->goal.car,now)&&r->goal.vehicle&&car_hash(r->goal.car)==model;
        o.peer_driver=o.peer_driver_pose&&map.serial==r->goal.vehicle;
      o.peer_foot=!r->goal.car&&!r->goal.owner&&!r->goal.seat&&!r->goal.vehicle;
      if(!o.peer_driver_pose&&!o.peer_foot)return o;
      if(o.at_wheel&&(!body||!ours(*body)||!observe_peer_ped(*body,*r)))return o;
      if(o.peer_driver_pose&&o.at_wheel&&(!body||uint32_t(body->car)!=h||!body->car_borrowed||body->car_serial!=r->goal.vehicle))o.at_wheel=false;
      o.instance=r->goal.vehicle;o.seq=r->seq;o.pool=EntityPoolReader::identity(cut);o.valid=o.pool.pool&&guest_vehicle_unchanged(cut);return o;
    },
    [&](uint32_t h){return return_status.observation?host_world.parked_proof(0,h,return_status.host,return_status.incarnation,return_status.epoch,return_status.committed,now):std::optional<HostWorldPublisher::PublishedVehicleProof>{};});
  host_car_grants.tick(client,host_cars_ready,now,
    [&](uint64_t entity,bool mode)->std::optional<HostCarGrants::Car>{
      if(mode){if(!return_game_ready||!return_status.observation)return {};const auto p=host_world.parked_proof(entity,0,return_status.host,return_status.incarnation,return_status.epoch,return_status.committed,now);if(!p||!car_id(p->model))return {};return HostCarGrants::Car{p->handle,p->model,p->pose,p->pool,p->upload};}
      const auto v=host_world.published_vehicle(entity);if(!v||!car_id(v->model))return std::nullopt;const auto p=n::GetCarCoordinates(n::Vehicle(v->handle));return HostCarGrants::Car{v->handle,v->model,{p.x,p.y,p.z,0}};},
    [&](const HostCarGrants::Car& c){return grant_pool_usable(c.handle,c.model,0,c.commit!=0,c.pool);},
    [&](uint64_t guest,uint32_t h,uint32_t model,bool mode,EntityPoolLayout pool){if(mode&&!grant_pool_usable(h,model,0,true,pool))return;for(auto& a:avatars)if(a.id==guest&&ours(a)&&!a.car&&!n::IsCharInAnyCar(a.ped)&&n::handler(0x5BF03315u)){
      const auto p=n::GetCarCoordinates(n::Vehicle(h));if(std::hypot(p.x-a.current.x,p.y-a.current.y,p.z-a.current.z)>10.f)continue;
      a.motion.reset();n::FreezeCharPosition(a.ped,false);if(mode&&(!ours(a)||!grant_pool_usable(h,model,0,true,pool)))continue;n::invoke(0x5BF03315u,a.ped,n::Vehicle(h),6000u);host_car_grants.note_boarding_task(guest,h,uint32_t(a.ped),now);}
      log::info("LLMP: parked car handed to another player");});
  // The guest is at the wheel in its own game: its body gets this same car.
  for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
    if(!host_cars_ready||!host_car_grants.holds(r.id)||!ours(a)||!fresh_remote_driver(r,a.id,r.goal.car,now))continue;
    const auto hash=car_hash(r.goal.car);const auto remote_seats=driver_seat_map(client.world_entity(r.id),r.goal,now);
    if(host_car_grants.needs_driver_proof(r.id)&&(!r.goal.vehicle||!r.named_vehicle_seen||remote_seats.serial!=r.goal.vehicle))continue;
      if(!a.car){
      const auto board_ready=[&](){return host_car_grants.boarding_adoption_ready(r.id,uint32_t(a.ped),now,[&](uint32_t h,bool mode,EntityPoolLayout pool){
        if(!ours(a)||!grant_pool_usable(h,hash,uint32_t(a.ped),mode,pool)||!n::handler(0x71184DA3u)||!n::handler(0x21CC647Fu)||!n::IsCharInAnyCar(a.ped))return false;
        n::Vehicle current=-1;n::invoke(0x21CC647Fu,a.ped,&current);
        n::Ped wheel=-1;n::invoke(0x22457083u,n::Vehicle(h),&wheel);return uint32_t(current)==h&&wheel==a.ped&&ours(a);
      });};
      if(!board_ready())continue;
      const uint32_t given=host_car_grants.adopt(r.id,hash,[&](uint32_t h,bool mode,EntityPoolLayout pool){return (!mode||(r.goal.vehicle&&r.named_vehicle_seen&&remote_seats.serial==r.goal.vehicle&&observe_peer_ped(a,r)))&&grant_pool_usable(h,hash,uint32_t(a.ped),mode,pool)&&board_ready();});
        if(given){a.car_birth.clear();a.car=n::Vehicle(given);a.car_kind=r.goal.car;a.car_serial=driver_replica_serial(r.goal,remote_seats);a.car_borrowed=true;
          if(car_ours(a)){if(n::handler(0x210A33B2u))n::invoke(0x210A33B2u,a.car);n::FreezeCarPosition(a.car,true);n::SetCarCollision(a.car,false);n::SetCarCanBeDamaged(a.car,false);n::FreezeCharPosition(a.ped,false);a.mount.reset();}
          else{a.car=0;a.car_kind=0;a.car_serial=0;a.car_borrowed=false;}}}
  }
    // LLV1 guest: F12 beside a parked car of the host's world asks for it, if no
    // player's car offered a seat to this same key press.
    if(!guest_native_ready())guest_car.withdraw_native(client,guest_car_v3,now);
    else{
      // Whole-world proof admits a new claim (and an unaccepted grant), not
      // an already issued enter task or the exact identity/return cycle.
      const bool may_take=host_scene_complete&&ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story);
      const bool continuing=entering_scene_complete&&guest_car.entering_grant(client,now)&&guest_native_ready();
      const bool key=guest_car_continuity.can_start(now)&&ride_pressed&&!own.seat&&!seat_intents.ped_pending(uint32_t(me),now);
      car_return_frame.guest_observed=true;const auto said=guest_car.tick(client,parked_visuals,guest_car_v3,may_take||continuing,key,uint32_t(local_car),local_car&&n::GetDriverOfCar(local_car)==me,own,now);
      const char* text=said==GuestCarTake::Notice::Granted?"LLMP: the host's car is yours, getting in":said==GuestCarTake::Notice::Refused?"LLMP: the host's car is not free":
        said==GuestCarTake::Notice::TimedOut?"LLMP: no answer about the car, or it was not entered in time":said==GuestCarTake::Notice::ReturnUnproven?"LLMP: return identity unverified; car left locally; shared scene incomplete":said==GuestCarTake::Notice::ReturnApplied?"LLMP: exact host return binding applied":nullptr;
      if(text){log::info("{}",text);}
    }
  }
  std::erase_if(car_requested,[&](uint32_t hash){if(std::find(car_needed.begin(),car_needed.end(),hash)!=car_needed.end())return false;n::MarkModelAsNoLongerNeeded(hash);return true;});
  avatar_models.finish([&](uint32_t h){n::MarkModelAsNoLongerNeeded(h);});
  if(!menu.active()&&std::none_of(avatars.begin(),avatars.end(),[](const Avatar& a){return a.ped||a.car||a.ped_retire.active||a.car_retire.active;}))ever_joined=false;
  // After both replica ticks: only what this frame created, moved and read back.
  if(ambient_ped_guest||ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story)){auto applied=ambient_peds.verified_records();const auto cars=parked_visuals.verified_records();applied.insert(applied.end(),cars.begin(),cars.end());client.send_host_world_receipt(applied,now);}
  {auto& w=shared_world_status();const auto h=client.story(now);w.at=now;w.enabled=host_world_cut_enabled()&&(ambient_ped_sync_enabled()||ambient_vehicle_sync_enabled());
   w.host=connected&&h.id&&h.id==client.identity();w.guest=connected&&h.id&&!w.host;w.thinned=guest_population.thinned();
   const auto& sent=host_world.stats();w.cut=host_cut_name(sent.last);w.sent_peds=sent.peds;w.sent_cars=sent.cars;w.confirmed=w.host&&sent.confirmed;w.current_cut=w.omitted=false;w.offered=w.shown=0;
#ifdef LLMP_QA_ENTITY_EVIDENCE
     const bool qa_members=w.guest&&client.host_world_members(now).has_value();
     const auto qa_cover=w.guest?client.host_world_coverage(now):std::optional<HostWorldCoverage>{};
     const auto qa_peds=w.guest?ambient_peds.verified_records():std::vector<WorldEntity>{};
     const auto qa_cars=w.guest&&car_natives?parked_visuals.verified_records():std::vector<WorldEntity>{};
     if(w.guest)guest_world_readback(w,qa_members,qa_cover,qa_peds,qa_cars);w.drivers=uint32_t(traffic_drivers.count());w.passengers=uint32_t(traffic_passengers.count());
#else
     if(w.guest)guest_world_readback(w,client.host_world_members(now).has_value(),client.host_world_coverage(now),ambient_peds.verified_records(),car_natives?parked_visuals.verified_records():std::vector<WorldEntity>{});w.drivers=uint32_t(traffic_drivers.count());w.passengers=uint32_t(traffic_passengers.count());
#endif
   // One line per change of role/confirmation and every 15 s, so a sent log
   // reports host-cut readback only, not a proof of rendered visuals.
   static Clock::time_point world_logged{};static int world_key=-1;const int key=w.enabled|w.host<<1|w.guest<<2|w.confirmed<<3|w.thinned<<4|w.current_cut<<5|(w.omitted||w.shown<w.offered)<<6;
   if(world_logged==Clock::time_point{}||(key!=world_key&&now-world_logged>=std::chrono::seconds(1))||now-world_logged>=std::chrono::seconds(15)){world_logged=now;world_key=key;const auto text=shared_world_detail(w,connected,now,false);log::info("LLMP shared world: {} [cut {}, sent {}+{}, readback {}/{}, drivers {} passengers {}]",text,w.cut,w.sent_peds,w.sent_cars,w.shown,w.offered,w.drivers,w.passengers);
#ifdef LLMP_QA_ENTITY_EVIDENCE
     if(w.guest)qa::emit_readback(qa_members,qa_cover,qa_peds,qa_cars);
#endif
     }}
}
