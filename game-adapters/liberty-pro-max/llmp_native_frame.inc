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
 if(!marker.engaged()&&!online_checkpoint_active(allowed,state,now)){race_marker_reset_requested=false;return;}
 if(!natives::Find(*g_c,0x59EE3A11u)||B(0x59EE3A11u,{})){race_marker_reset_requested=true;return;}
 // Frame-only world marker can work even if the optional radar-blip API is missing.
 draw_online_checkpoint_frame(allowed,state,now,bool(natives::Find(*g_c,checkpoint_draw_native)),
  [](ModulePoint p,float radius,unsigned r,unsigned gr,unsigned b){N(checkpoint_draw_native,{Bits(p.x),Bits(p.y),Bits(p.z),Bits(radius),r,gr,b});});
 for(uint32_t h:{0x3E7D3074u,0x3D91564Eu,0x590A6FF4u,0x7BBF3625u,0x3ACC1794u,0x2ED90276u,0x6A9E5CE5u,0x1B731C3Fu,0x59B425DAu,0x4C1E75DBu,0x1D8800E3u})
  if(!natives::Find(*g_c,h)){race_marker_reset_requested=true;return;}
 auto read=[](uint32_t h){
  RaceMarkerRead r{};if(!h||!B(0x590A6FF4u,{h}))return r;r.exists=true;
  r.type=N(0x6A9E5CE5u,{h});r.display=N(0x1B731C3Fu,{h});
  Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{h,Out(5)});r.colour=int(OutVal(5));
  for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);
  N(0x4C1E75DBu,{h,Out(0)});r.point={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2))};
  r.valid=r.type!=0&&r.display<=3&&r.colour>=0&&valid_module_point(r.point);return r;
 };
 auto remove=[](uint32_t h){N(0x7BBF3625u,{h});};
 if(race_marker_reset_requested){marker.clear(remove,read);race_marker_reset_requested=false;}
 marker.tick(allowed,state,now,
  [](ModulePoint p)->uint32_t{Wr32(Out(0),0);N(0x3E7D3074u,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});return OutVal(0);},
  [](uint32_t h){N(0x3ACC1794u,{h,2});N(0x2ED90276u,{h,0});N(0x1D8800E3u,{h,5});},
  [](uint32_t h,ModulePoint p){N(0x3D91564Eu,{h,Bits(p.x),Bits(p.y),Bits(p.z)});},remove,read);
}

void LLMPCheckpointFrame(bool network_active,llmp_native::Clock::time_point now){
 using namespace llmp_native;
 checkpoint_native_frame(checkpoint_rush(),network_active,g.ped,now,
  [&]{return LLMPMiniAccess(false);},
  [](uint32_t h){return bool(natives::Find(*g_c,h));},
  [](uint32_t ped){return B(checkpoint_in_car_native,{ped});},
  [](uint32_t ped){for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);N(checkpoint_position_native,{ped,Out(0),Out(1),Out(2)});
   return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};},
  [](Pose p,Pose& out){for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);
   if(!B(checkpoint_safe_native,{Bits(p.x),Bits(p.y),Bits(p.z),1,Out(0),Out(1),Out(2)}))return false;
   out={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};return true;},
  [](Pose p,float radius,unsigned r,unsigned gr,unsigned b){N(checkpoint_draw_native,{Bits(p.x),Bits(p.y),Bits(p.z),Bits(radius),r,gr,b});});
}

void LLMPZombieFrame(bool network_active,llmp_native::Client* net=nullptr){
 using namespace llmp_native;
 LLMPCheckpointFrame(network_active,Clock::now());
 static ZombieMode mode;auto& wave=online_zombie_wave();const auto tick_now=Clock::now();const auto state=net?net->modules(tick_now):ModuleState{};const auto self=net?net->identity():0;
 const bool preview=state.zombie_active&&state.host==self&&self;
 auto send=[&](ModuleCommand cmd,uint8_t count){return net&&net->send_module(cmd,Clock::now(),0,count);};
 if(!mode.has_work())zombie_mode_reset_pending=false;
 if(!zombie_mode_on()&&!mode.has_work()&&!preview&&!wave.has_work())return;
 // GTA IV 1.0.8.0 native registrations, checked before the first gameplay call.
 for(uint32_t h:{0x46531797u,0x0A3D60CEu,0x6A6B4F18u,0x2B5C06E6u,0x771C2838u,0x0E2438E5u,0x502B5185u,0x4E61480Au,0x00FA0E33u,0x5D877285u,0x4A673763u,0x0E3B49BFu,0x76247429u,0x6BA520F0u,0x575E2880u,0x1F157FD3u,0x2BC64736u,0x028227F7u,0x59EE3A11u,0x71184DA3u}){
  if(!natives::Find(*g_c,h)){suspend_zombie_mode();if(wave.has_work())wave.aborted=true;if(preview)send(ModuleCommand::StopRace,0);return;}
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
 if(zombie_mode_on()||mode.has_work())mode.tick(allowed&&!preview&&playable&&!B(0x71184DA3u,{g.ped}),g.ped,pose,now,ops);
 wave.tick(state,self,LLMPMiniAccess(false)==MiniAccess::Ready&&playable&&!B(0x71184DA3u,{g.ped}),g.ped,pose,now,ops,send);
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
 if(draw_ready&&!g.menu&&!trainer_toggle&&(mini.needs_draw()||minigame_active()||Clock::now()<checkpoint_rush().result_until||zombie_result_visible(Clock::now()))){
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
llmp_native::Client& LLMPNativeClient(){static llmp_native::Client client;
#ifdef LLMP_QA_ENTITY_EVIDENCE
 llmp_native::qa::install_sink([](const std::string& line){WarnF("%s\n",line.c_str());});
#endif
 return client;}
llmp_native::PeerPlayerMarkers& LLMPPeerRadar(){static llmp_native::PeerPlayerMarkers value;return value;}
// Private QA switch captured once. The existing coordinate radar is the
// rollback path; never allocate both sets of player arrows in one process.
bool LLMPAttachedRadarPilot(){static const bool on=[](){const char* v=std::getenv("LLMP_TEST_ATTACHED_RADAR");return v&&std::strcmp(v,"1")==0;}();return on;}
llmp_native::AttachedPeerRadar& LLMPAttachedRadar(){static llmp_native::AttachedPeerRadar value;return value;}
static bool peer_radar_reset_pending=false;
bool LLMPPeerRadarProofReady(){
 return g_c&&natives::Find(*g_c,0x590A6FF4u)&&natives::Find(*g_c,0x59B425DAu)&&natives::Find(*g_c,0x4C1E75DBu)&&natives::Find(*g_c,0x7BBF3625u)&&natives::Find(*g_c,0x6A9E5CE5u)&&natives::Find(*g_c,0x1B731C3Fu);
}
// Native type captured when we allocated the marker (same contract as Windows):
// equal colour and position alone do not prove the handle was not recycled.
std::unordered_map<uint32_t,std::pair<uint32_t,bool>>& LLMPPeerRadarTypes(){static std::unordered_map<uint32_t,std::pair<uint32_t,bool>> value;return value;}
// GTA IV ScriptHook's GET_BLIP_INFO_ID_DISPLAY wrapper reads a byte
// (GTAC also documents the full integer). LPM's N() returns the whole first
// result/argument word, so the high bytes can remain from the handle.
// Accept only a canonical enum or the untouched argument high bytes, not
// arbitrary garbage. An unchanged noncanonical argument is no readback.
uint32_t LLMPPeerRadarDisplay(uint32_t h){
 const uint32_t raw=N(0x1B731C3Fu,{h}),low=raw&0xffu;
 if(raw==h||(low!=0&&low!=1&&low!=2&&low!=4))return 0xffffffffu;
 if(raw==low)return low;
 return (raw&0xffffff00u)==(h&0xffffff00u)?low:0xffffffffu;
}
uint32_t LLMPPeerRadarCreate(llmp_native::Pose p){
 Wr32(Out(0),0);N(0x3E7D3074u,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});const uint32_t h=OutVal(0);
 if(h&&B(0x590A6FF4u,{h})){
  const uint32_t type=N(0x6A9E5CE5u,{h});
  if(type&&type!=0xffffffffu){LLMPPeerRadarTypes()[h]={type,true};N(0x3ACC1794u,{h,2});N(0x1D8800E3u,{h,6});N(0x2ED90276u,{h,0});}
 }
 return h; // raw handle: PeerPlayerMarkers removes it if the proof fails
}
bool LLMPPeerRadarExists(uint32_t h){return h&&B(0x590A6FF4u,{h});}
bool LLMPPeerRadarRemove(uint32_t h){
 if(LLMPPeerRadarExists(h))N(0x7BBF3625u,{h});
 if(LLMPPeerRadarExists(h))return false;
 LLMPPeerRadarTypes().erase(h);return true;
}
llmp_native::PeerMarkerProof LLMPPeerRadarReadback(uint32_t h,llmp_native::Pose expected){
 using P=llmp_native::PeerMarkerProof;
 if(!LLMPPeerRadarExists(h))return P::Gone;
 const auto it=LLMPPeerRadarTypes().find(h);if(it==LLMPPeerRadarTypes().end())return P::Ambiguous;
 const auto type=N(0x6A9E5CE5u,{h}),display=LLMPPeerRadarDisplay(h);
 if(!type||type==0xffffffffu||display==0xffffffffu)return P::Ambiguous;
 if(type!=it->second.first)return P::Foreign;
 if(display!=2)return it->second.second?P::Ambiguous:P::Foreign;
 Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{h,Out(5)});const int colour=int(OutVal(5));
 if(colour<0)return P::Ambiguous;
 if(colour!=6)return it->second.second?P::Ambiguous:P::Foreign;
 for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);
 N(0x4C1E75DBu,{h,Out(0)});
 return llmp_native::peer_marker_matches(expected,{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0},colour)?P::Owned:P::Ambiguous;
}
llmp_native::PeerMarkerProof LLMPPeerRadarMatches(uint32_t h,llmp_native::Pose expected){
 using P=llmp_native::PeerMarkerProof;const auto proof=LLMPPeerRadarReadback(h,expected);
 if(proof==P::Owned)LLMPPeerRadarTypes().at(h).second=false;
 if(proof==P::Gone||proof==P::Foreign)LLMPPeerRadarTypes().erase(h);
 return proof;
}
void LLMPPeerRadarClear(){
 if(LLMPAttachedRadarPilot()){LLMPAttachedRadar().request_clear();return;}
 auto& radar=LLMPPeerRadar();radar.request_clear();
 if(!LLMPPeerRadarProofReady()){peer_radar_reset_pending=radar.pending_clear();return;}
 radar.retry_clear(LLMPPeerRadarRemove,LLMPPeerRadarExists,LLMPPeerRadarMatches);peer_radar_reset_pending=radar.pending_clear();if(radar.empty())LLMPPeerRadarTypes().clear();
}
void LLMPPeerRadarRetryClear(){
 auto& radar=LLMPPeerRadar();
 if(!LLMPPeerRadarProofReady()){peer_radar_reset_pending=radar.pending_clear();return;}
 radar.retry_clear(LLMPPeerRadarRemove,LLMPPeerRadarExists,LLMPPeerRadarMatches);peer_radar_reset_pending=radar.pending_clear();if(radar.empty())LLMPPeerRadarTypes().clear();
}
// Entity-bound radar observer inspired by diegoredi/iv-coop (MIT,
// 06741b5e0c63e21d58bf7e876d3283e82753828d, rage_game_bridge.cpp 2117-2131).
// Unlike that adapter, require exact returned ped/type/style and independent
// avatar birth continuity before every native write. Native hashes already
// registered in the Mac objective hook; no host-side memory layout copied.
bool LLMPAttachedRadarReady(bool coordinate){
 if(!g_c)return false;
 for(uint32_t h:{0x590A6FF4u,0x6A9E5CE5u,0x1B731C3Fu,0x59B425DAu,
                 0x3ACC1794u,0x1D8800E3u,0x2ED90276u,0x7BBF3625u})
  if(!natives::Find(*g_c,h))return false;
 return coordinate?(natives::Find(*g_c,0x3E7D3074u)&&natives::Find(*g_c,0x4C1E75DBu)):
                   (natives::Find(*g_c,0x19A64C5Du)&&natives::Find(*g_c,0x5FD47B45u));
}
bool LLMPAttachedRadarReady(){return LLMPAttachedRadarReady(false)||LLMPAttachedRadarReady(true);}
llmp_native::AttachedRadarRead LLMPAttachedRadarRead(uint32_t h,bool coordinate){
 llmp_native::AttachedRadarRead r{};
 if(!LLMPAttachedRadarReady(coordinate)||!h)return r;
 r.readable=true;r.exists=B(0x590A6FF4u,{h});if(!r.exists)return r;
 if(coordinate){
  for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);
  N(0x4C1E75DBu,{h,Out(0)});r.point={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
 }else{r.ped=N(0x5FD47B45u,{h});if(r.ped==h)r.ped=0;} // untouched argument, ambiguous
 r.type=N(0x6A9E5CE5u,{h});if(r.type==h)r.type=0;
 r.display=LLMPPeerRadarDisplay(h);
 Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{h,Out(5)});r.colour=OutVal(5);
 return r;
}
uint32_t LLMPAttachedRadarCreate(llmp_native::AttachedRadarTarget target){
 if(!LLMPAttachedRadarReady(target.coordinate)||!target.valid())return 0;
 Wr32(Out(0),0);
 if(target.coordinate)N(0x3E7D3074u,{Bits(target.point.x),Bits(target.point.y),Bits(target.point.z),Out(0)});
 else N(0x19A64C5Du,{target.ped,Out(0)});
 return OutVal(0);
}
template<class StillBound> void LLMPAttachedRadarStyle(uint32_t h,StillBound still){
 if(still())N(0x3ACC1794u,{h,2});
 if(still())N(0x1D8800E3u,{h,6});
 if(still())N(0x2ED90276u,{h,0});
}
void LLMPAttachedRadarRemove(uint32_t h){if(g_c&&natives::Find(*g_c,0x7BBF3625u))N(0x7BBF3625u,{h});}
// No verified complete Mac native blip enumeration/generation observer exists.
// Keep the opt-in allocator fail-closed, before any ADD, until a separately
// authorized bounded native observer proves this platform contract.
llmp_native::AttachedRadarBirthCut LLMPAttachedRadarBirthCut(){return llmp_native::radar_native_partial_cut();}
bool LLMPPeerRadarTracks(uint32_t h){return LLMPPeerRadarTypes().contains(h)||LLMPAttachedRadar().tracks(h);}
// World-space positions project through the game viewport. The screen
// viewport is not a substitute. Reject unread/missing or inactive viewport
// handles and non-finite/out-of-bounds points; never guess pixel coordinates.
bool LLMPPeerTagProject(llmp_native::Pose point,float& sx,float& sy){
 if(!g_c||!llmp_native::valid(point)||!natives::Find(*g_c,0x57F7558Bu)||
    !natives::Find(*g_c,0x5D2B2A9Au)||!natives::Find(*g_c,0x287A49A5u))return false;
 Wr32(Out(2),0xffffffffu);N(0x57F7558Bu,{Out(2)});const uint32_t viewport=OutVal(2);
 if(viewport==0xffffffffu||!B(0x5D2B2A9Au,{viewport}))return false;
 Wr32(Out(3),0x7fc00000u);Wr32(Out(4),0x7fc00000u);
 if(!B(0x287A49A5u,{Bits(point.x),Bits(point.y),Bits(point.z+1.35f),viewport,Out(3),Out(4)}))return false;
 sx=Float(OutVal(3));sy=Float(OutVal(4));
 return std::isfinite(sx)&&std::isfinite(sy)&&sx>=.015f&&sx<=.985f&&sy>=.025f&&sy<=.94f;
}
// Pause menu or cutscene, called where natives can be read (g_c is set).
void LLMPSessionKeepAlive(){
 if(!llmp_native::enabled())return;
 const auto now=llmp_native::Clock::now();std::optional<bool> mission;
 if(natives::Find(*g_c,0x2BC64736u))mission=B(0x2BC64736u,{});
 // As on Windows: an inactive sample makes the observer forget the scripts of
 // the ended attempt, which may not vouch for the next one.
 LLMPNativeClient().keep_alive(mission,mission?llmp_native::mission_observation().candidate(*mission,now):0,now);
}
// RunTrainer leaves before its own guest stack frame while a cutscene plays.
// Same registers, scratch area and conditions, for the two reads above only.
void LLMPCutsceneKeepAlive(Ctx& c){
 if(!llmp_native::enabled()||!Strings())return;
 const uint32_t eax=c.eax,ebx=c.ebx,ecx=c.ecx,edx=c.edx,esi=c.esi,edi=c.edi,ebp=c.ebp,esp=c.esp;
 c.esp-=kSize+0x40;const uint32_t base=uint32_t(c.esp)&~0xFu;c.esp=base;g_c=&c;g_base=base;
 LLMPSessionKeepAlive();
 c.eax=eax;c.ebx=ebx;c.ecx=ecx;c.edx=edx;c.esi=esi;c.edi=edi;c.ebp=ebp;c.esp=esp;
}
void LLMPEnvironmentSuspend(){
 llmp_native::guest_mission_visual_gate().suspend();
 if(!llmp_native::enabled())return;
 if(LLMPAttachedRadarPilot())LLMPAttachedRadar().request_clear();
 else{LLMPPeerRadar().request_clear();peer_radar_reset_pending=true;}
 auto now=llmp_native::Clock::now();
 if(llmp_native::environment_sync_enabled())LLMPNativeClient().withdraw_environment(now);
 if(llmp_native::wanted_hud_enabled())LLMPNativeClient().withdraw_wanted(now);
}
// Read-only guest memory for the engine pool reader: every page must be
// committed and readable first, so a wrong address cannot fault the game.
bool LLMPGuestRead(uint32_t at,uint8_t* out,uint32_t n){
 if(!n||at>0xffffffffu-n+1)return false;
 for(uint64_t page=at&~0xfffull;page<uint64_t(at)+n;page+=0x1000)
  if(!g_proc->mem.IsCommitted(uint32_t(page))||(uint8_t(g_proc->mem.QueryProt(uint32_t(page)))&uint8_t(Prot::R))==0)return false;
 for(uint32_t i=0;i<n;++i)out[i]=Rd8(at+i);
 return true;
}
// Diagnostic extension of only the already pinned ped/car/coordinate ADD
// and REMOVE lifted wrappers. The original handler is invoked exactly once
// by its existing interposer; this observer issues no game native calls.
struct LLMPRadarHookProbe {uint32_t hash=0,value=0;bool enabled=false,add=false,adapter=false;};
bool LLMPRadarReadWord(uint32_t at,uint32_t& result){
 uint8_t bytes[4]{};if(!g_proc||!at||at>0xfffffffcu||!LLMPGuestRead(at,bytes,4))return false;
 result=uint32_t(bytes[0])|(uint32_t(bytes[1])<<8)|(uint32_t(bytes[2])<<16)|(uint32_t(bytes[3])<<24);return true;
}
LLMPRadarHookProbe LLMPRadarHookBegin(Ctx& c,uint32_t hash){
 LLMPRadarHookProbe probe{};if(!llmp_native::radar_native_observer_enabled())return probe;
 probe.hash=hash;probe.enabled=true;probe.adapter=g_c!=nullptr;
 const auto spec=llmp_native::radar_native_spec(hash);if(!spec)return probe;probe.add=spec->add;
 // ABI is the existing pinned script_natives.h context layout. Capture
 // arguments before the original, out value only afterwards, with bounded
 // readable pages; never dereference a raw script pointer on the host.
 uint32_t context=0,argc=0,args=0;
 if(c.esp>0xfffffff8u||!LLMPRadarReadWord(c.esp+4,context)||!context||context>0xfffffff4u||
    !LLMPRadarReadWord(context+4,argc)||argc!=spec->argc||!LLMPRadarReadWord(context+8,args)||!args||
    args>0xfffffffcu-uint32_t(spec->out_index)*4u)return probe;
 (void)LLMPRadarReadWord(args+uint32_t(spec->out_index)*4u,probe.value);return probe;
}
void LLMPRadarHookEnd(LLMPRadarHookProbe probe){
 if(!probe.enabled)return;uint32_t observed=probe.value;
 if(probe.add){observed=0;(void)LLMPRadarReadWord(probe.value,observed);}
 llmp_native::radar_native_observe_partial(probe.hash,observed,probe.adapter);
}
// Private offline readiness observer, deliberately not an allocator. Source:
// Awis13/liberty-pro-max 9bc800e trainer.cpp SpawnTick and RunTrainer/WAIT;
// gtaconnected/gtac_sco 5c532b4 include/GTAIV/natives32.h. See audit doc.
struct MacBirthReadiness {
 enum class Stage:uint8_t {Disabled,ProfileFlags,Context,Handlers,Scene,Player,Target,Viewport,PoolWitness,PoolCut,PoolHeadroom,Changed,ModelUnavailable,ModelUnloaded,ObservedOnly};
 Stage stage=Stage::Disabled;bool allocator_lookup=false,collision_lookup=false,viewport=false,pool=false,model=false,loaded=false;
 // A usable local viewport/model/pool never authorizes an allocator, ownership,
 // collision, free placement or mutation. This type has no allocation callback.
 static constexpr bool allocation_authorized=false;
};
bool LLMPMacBirthReadinessFlag(){
#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1
 return llmp_mac_birth_readiness::requested();
#else
 return false;
#endif
}
bool LLMPMacBirthProfileFlags(){
#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1
 return llmp_mac_birth_readiness::valid_process_flags();
#else
 return false;
#endif
}
template<class ReadThread,class ReadPlayer> MacBirthReadiness LLMPMacBirthReadinessObserve(ReadThread read_thread,ReadPlayer read_player){
 using namespace llmp_native;using Stage=MacBirthReadiness::Stage;MacBirthReadiness out;
 if(!LLMPMacBirthReadinessFlag())return out;
 out.stage=Stage::ProfileFlags;if(!LLMPMacBirthProfileFlags())return out;
 out.stage=Stage::Context;
 if(!g_c||!g_proc||!g_base||(g_base&15u)||g_base>0xffffffffu-0xc0u||Out(0)!=g_base+0xa0u||Out(7)!=g_base+0xbcu)return out;
 // N's context and output pointers write only the caller-owned guest stack.
 // Verify every page of the exact 0xc0-byte pinned ABI scratch is RW first.
 for(uint64_t page=g_base&~0xfffull;page<uint64_t(g_base)+0xc0u;page+=0x1000){
  if(!g_proc->mem.IsCommitted(uint32_t(page))||(uint8_t(g_proc->mem.QueryProt(uint32_t(page)))&uint8_t(Prot::RW))!=uint8_t(Prot::RW))return out;
 }
 const auto first_thread=read_thread();if(!first_thread||!*first_thread)return out;
 uint8_t scratch[32]{};if(!LLMPGuestRead(Out(0),scratch,sizeof scratch))return out;
 // Exact upstream allocator and model lifecycle are LOOKUP ONLY. No native
 // invocation of CREATE_CAR, REQUEST_MODEL, MARK_MODEL or collision getter.
 out.allocator_lookup=bool(natives::Find(*g_c,0x2F1D6843u));out.collision_lookup=bool(natives::Find(*g_c,0x7C3939E7u));
 out.stage=Stage::Handlers;if(!out.allocator_lookup)return out;
 for(uint32_t hash:{0x502B5185u,0x00FA0E33u,0x771C2838u,0x4E61480Au,0x6EA92FD5u,0x737F24F9u,0x2B5C06E6u,0x57F7558Bu,0x5D2B2A9Au,0x287A49A5u,0x0A7E36E5u,0x67A42263u,0x5FF84497u,0x46531797u,0x71184DA3u,uint32_t(GET_PLAYER_CHAR),0x08274BA4u,0x12AE0E27u,0x30CD2F1Fu,0x6C4568A7u})if(!natives::Find(*g_c,hash))return out;
 out.stage=Stage::Scene;
 const auto interior=interior_scene_native([&](uint32_t h){return bool(natives::Find(*g_c,h));});
 for(uint32_t h:{interior,0x5DE43980u,0x4ECE1AD2u})if(!h||!natives::Find(*g_c,h))return out;
 const auto clear_scene=[&](){return !B(0x6C4568A7u,{})&&!B(interior,{})&&!(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{}));};
 if(!clear_scene()||g.menu||!g.loading.empty())return out;
 // QA never runs normal Frame(): obtain local player through the pinned
 // read-only callback after scratch/handler/scene checks, then restore g.
 out.stage=Stage::Player;const auto local=read_player();if(!local||!local->second)return out;
 struct RestorePlayer {uint32_t player,ped;~RestorePlayer(){g.player=player;g.ped=ped;}} restore{g.player,g.ped};
 g.player=local->first;g.ped=local->second;
 out.stage=Stage::Scene;
 if(LLMPMiniAccess(false)!=MiniAccess::Ready||!B(0x08274BA4u,{g.player})||B(0x12AE0E27u,{g.player})||!B(0x30CD2F1Fu,{g.player})||B(0x71184DA3u,{g.ped}))return out;
 const auto player=g.player,ped=g.ped;const auto same_player=[&](){if(!ped||g.ped!=ped||g.player!=player||!B(0x46531797u,{ped}))return false;Wr32(Out(6),0xffffffffu);N(GET_PLAYER_CHAR,{player,Out(6)});return OutVal(6)==ped;};
 out.stage=Stage::Player;if(!same_player())return out;
 const auto point=[&](){return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};};
 const auto clear_point=[&](){for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);};
 out.stage=Stage::Target;clear_point();N(0x2B5C06E6u,{ped,Out(0),Out(1),Out(2)});const Pose own=point();if(!valid(own))return out;
 clear_point();N(0x737F24F9u,{ped,Bits(0.f),Bits(5.f),Bits(0.f),Out(0),Out(1),Out(2)});const Pose target=point();
 const float distance=std::hypot(target.x-own.x,target.y-own.y);if(!valid(target)||distance<3.f||distance>7.f||std::fabs(target.z-own.z)>2.f)return out;
 const auto get_viewport=[&](){Wr32(Out(2),0xffffffffu);N(0x57F7558Bu,{Out(2)});return OutVal(2);};
 out.stage=Stage::Viewport;const auto viewport=get_viewport();if(viewport==0xffffffffu||!B(0x5D2B2A9Au,{viewport}))return out;
 Wr32(Out(3),0x7fc00000u);Wr32(Out(4),0x7fc00000u);
 if(!B(0x287A49A5u,{Bits(target.x),Bits(target.y),Bits(target.z),viewport,Out(3),Out(4)}))return out;
 const float sx=Float(OutVal(3)),sy=Float(OutVal(4));if(!std::isfinite(sx)||!std::isfinite(sy)||sx<.015f||sx>.985f||sy<.025f||sy>.94f)return out;out.viewport=true;
 // GET_RANDOM_CAR_IN_SPHERE_NO_SAVE provides a separate existing native handle
 // as pool-layout witness, NEVER an allocation/adoption/empty-placement proof.
 out.stage=Stage::PoolWitness;Wr32(Out(6),0xffffffffu);N(0x0A7E36E5u,{Bits(own.x),Bits(own.y),Bits(own.z),Bits(60.f),0,0,Out(6)});const auto witness=OutVal(6);if(!witness||witness==0xffffffffu)return out;
 EntityPoolReader pool{entity_pools_1080.vehicles};out.stage=Stage::PoolCut;
 const auto cut=pool.enumerate(LLMPGuestRead,[&](uint32_t h){return B(0x67A42263u,{h});},{witness});if(!cut.complete()||!pool.unchanged(LLMPGuestRead,cut))return out;
 Wr32(Out(5),0xffffffffu);N(0x5FF84497u,{witness,Out(5)});const auto existing_model=OutVal(5);
 if(!existing_model||existing_model==0xffffffffu||!B(0x67A42263u,{witness})||!pool.unchanged(LLMPGuestRead,cut))return out;
 out.pool=true;
 out.stage=Stage::PoolHeadroom;if(cut.count-cut.used<4)return out; // conservative proposed floor, not performance or allocation proof
 const auto model=ModelHash("admiral");out.model=model&&B(0x771C2838u,{model})&&B(0x6EA92FD5u,{model});out.loaded=out.model&&B(0x4E61480Au,{model});
 out.stage=Stage::Changed;const auto last_thread=read_thread();const auto after_viewport=get_viewport();
 if(last_thread!=first_thread||after_viewport!=viewport||!B(0x5D2B2A9Au,{viewport})||!same_player()||!clear_scene()||LLMPMiniAccess(false)!=MiniAccess::Ready||B(0x71184DA3u,{ped})||!pool.unchanged(LLMPGuestRead,cut)||read_thread()!=first_thread)return out;
 out.stage=!out.model?Stage::ModelUnavailable:!out.loaded?Stage::ModelUnloaded:Stage::ObservedOnly;return out;
}
template<class ReadThread,class ReadPlayer> void LLMPMacBirthReadinessFrame(ReadThread read_thread,ReadPlayer read_player){
 if(!LLMPMacBirthReadinessFlag())return;
 const auto now=llmp_native::Clock::now();static llmp_native::Clock::time_point last{};
 if(last!=llmp_native::Clock::time_point{}&&now>=last&&now-last<std::chrono::seconds(1))return;
 last=now;
 const auto v=LLMPMacBirthReadinessObserve(read_thread,read_player);
 WarnF("LLMP Mac birth readiness (read only; allocation forbidden): stage=%u handler=%u collision-handler=%u viewport=%u pool=%u model=%u loaded=%u\n",unsigned(v.stage),unsigned(v.allocator_lookup),unsigned(v.collision_lookup),unsigned(v.viewport),unsigned(v.pool),unsigned(v.model),unsigned(v.loaded));
}
// These are wire/authority checks, independent of the ARM native layout.
// A skipped authority observation invalidates the next legacy sample; the
// complete-pool publisher is likewise reset without recycling network serials.
struct MacAmbientOverlap : llmp_native::AmbientOverlap {};
struct MacAmbientHostScope {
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
struct MacAmbientHostScopeFrame {
  MacAmbientHostScope& scope;
  bool refreshed=false;
  // Early native/game phase return means there was no authority observation
  // this frame. Reacquire next time before sending any cached ambient record.
  ~MacAmbientHostScopeFrame(){if(!refreshed)scope.invalidate();}
};

void LLMPNativeFrame(bool trainer_toggle,bool phone_network=false) {
    llmp_native::MacSharedWorldStatusFrame world_status_frame{llmp_native::shared_world_status()};
    if(llmp_native::radar_native_observer_enabled()){
      static auto audit_notice=llmp_native::Clock::time_point{};const auto at=llmp_native::Clock::now();
      if(audit_notice==llmp_native::Clock::time_point{}||at-audit_notice>=std::chrono::seconds(5)){
        audit_notice=at;const auto counts=llmp_native::radar_native_partial_stats();
        WarnF("LLMP radar observation PARTIAL: add %u remove attempts %u reuse %u unread %u adapter calls %u observed %zu; birth authorization absent\n",counts.adds,counts.removes,counts.reused,counts.unknown,counts.adapter_calls,counts.observed_handles);}
    }
    using namespace llmp_native;
    static MirrorRehearsal mirror_rehearsal;
    MirrorRehearsalFrame mirror_frame{mirror_rehearsal};
    static HostCarGrants host_car_grants;static GuestCarTake guest_car;
    HostCarReturnFrame car_return_frame{host_car_grants,guest_car};
    static MacAmbientHostScope ambient_host_scope;
    MacAmbientHostScopeFrame ambient_host_frame{ambient_host_scope};
    AvatarFrameGuard avatar_guard;
    GuestMissionVisualFrameGuard story_visual_frame;
    trainer_local_vehicle=0;trainer_session_rights=0;
    auto& client=LLMPNativeClient();
    if(peer_radar_reset_pending)LLMPPeerRadarRetryClear();
    static Menu menu;
    static GuestPopulation guest_population;static TrafficDrivers traffic_drivers;static TrafficPassengers traffic_passengers;static GuestSceneCleaner guest_scene_cleaner;
    GuestPopulationFrame population_frame{guest_population,[](float density){
      for(uint32_t h:{0x540F2DF7u,0x0AA73A12u,0x073505E0u,0x010C7044u})if(!natives::Find(*g_c,h))return false;
      for(uint32_t h:{0x540F2DF7u,0x0AA73A12u,0x073505E0u,0x010C7044u})N(h,{Bits(density)});
      return true;}};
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
    const bool f10=llmp_keys.pressed(0x79,recomp::g_key_down[0x79].load(std::memory_order_relaxed)!=0)||(phone_network&&!trainer_toggle);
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
       mini.frame(Clock::now(),access,access==MiniAccess::Ready&&!B(0x71184DA3u,{g.ped}),mini_input,f3,rect,text,true);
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
    struct Avatar {uint64_t id=0;uint32_t ped=0,car=0,car_kind=0;Pose current{};Clock::time_point applied{};uint32_t model=0,weapon=0;Clock::time_point last_task{};uint32_t blip=0; RemotePassengerHold seat_hold;RemoteTaskCadence motion;uint32_t car_serial=0;DriverReplicaMount mount;RemoteHealthObservation body_health;ReplicaRetireOnce car_retire,ped_retire;RemoteAvatarScreenProbe screen_probe;bool car_borrowed=false;RemotePoseTrack track{};Clock::time_point leaving{};HostPeerBirth ped_birth,car_birth;};
    static std::array<Avatar,3> avatars{};static ReplicaSeatIntents seat_intents;
    static MissionActorReplicas objective_visuals;
    static HostWorldPublisher host_world;
    static DriverSeatPublisher driver_seats;
    static AmbientVehicleVisuals parked_visuals;
    static TrafficObservations traffic_observations;
    static AmbientPedVisuals ambient_peds;
    static std::vector<WorldEntity> ambient_out;
    static auto last_ambient_scan=Clock::time_point{};
    static uint64_t riding=0,riding_session=0;static uint32_t riding_seat=0,riding_kind=0,riding_vehicle=0;static Clock::time_point ride_since{};
    static bool last_connected=false;static RemoteAvatarModels avatar_models;
    constexpr uint32_t coords=0x2B5C06E6, exists=0x46531797, create=0x4A673763,
      erase=0x0E3B49BF, heading=0x46B5523B, freeze=0x20266A86, collision=0x2A7413EB,
      block=0x76247429, move=0x57C758F0, is_ped=0x0E2438E5, get_model=0x0A3D60CE;
    constexpr uint32_t car_exists=0x67A42263,car_model=0x5FF84497,car_coords=0x2D432EAB,car_heading=0x46803CFA,driver=0x22457083,delete_car=0x7F71342D,car_freeze=0x295C4C52,car_collision=0x6A9033B3,car_move=0x12D64378;
    static bool ready=false, car_natives=false;
    static auto last_probe=Clock::time_point{};
    static bool first=true;
    if(first){first=false;
#ifndef _WIN32
     ::signal(SIGPIPE,SIG_IGN); // a closed POSIX socket or log pipe is an error code, not the end of the game
#endif
     WarnF("LLMP: native crossplay frame active (LLN3)\n");}
    if(!ready){auto t=Clock::now();if(last_probe!=Clock::time_point{}&&t-last_probe<std::chrono::seconds(2))return;last_probe=t;ready=true;for(uint32_t h:{coords,exists,create,erase,heading,freeze,collision,block,move,is_ped,get_model,uint32_t(GET_CHAR_HEADING),uint32_t(IS_MODEL_IN_CDIMAGE),uint32_t(REQUEST_MODEL),uint32_t(HAS_MODEL_LOADED),uint32_t(MARK_MODEL_AS_NO_LONGER_NEEDED),uint32_t(SET_CHAR_INVINCIBLE),0x3B977FD4u,0x4B6C2256u,0x5AB8289Fu,0x324D1594u,0x3E251ADEu,0x665F6BB7u,0x12AE0E27u,0x19591255u,0x4AB470F3u,0x0AA202B0u,0x25BB7D67u,0x03E90416u,0x6CF44DD6u,0x6BA520F0u,0x575E2880u,0x0F4B0239u})if(!natives::Find(*g_c,h)){ready=false;WarnF("LLMP: missing native %08X; retrying\n",h);}}
    if(!ready||!B(exists,{g.ped})){LLMPPeerRadarClear();client.observe_mission_participation(false,Clock::now());if(environment_sync_enabled())client.withdraw_environment(Clock::now());if(wanted_hud_enabled())client.withdraw_wanted(Clock::now());race_marker_reset_requested=true;return;}
    const uint32_t participation_player=g.player;
    const bool participation_alive=natives::Find(*g_c,0x08274BA4u)&&natives::Find(*g_c,0x6A6B4F18u)&&B(0x08274BA4u,{participation_player})&&!B(0x12AE0E27u,{participation_player})&&!B(0x6A6B4F18u,{g.ped});
    const bool participation_ready=participation_alive&&natives::Find(*g_c,0x30CD2F1Fu)&&B(0x30CD2F1Fu,{participation_player});
    // A guest must still be on foot to report an attributed hit. The host
    // only receives an event targeting a proven mission NPC, not its own car.
    const bool combat_participation_ready=participation_ready&&natives::Find(*g_c,0x71184DA3u)&&natives::Find(*g_c,0x3E251ADEu)&&!B(0x71184DA3u,{g.ped})&&!B(0x3E251ADEu,{g.ped});
    const auto combat_sample=client.story(Clock::now());
    auto host_combat_ready=[&](){
      const auto at=Clock::now();const auto current=client.story(at);
      if(!menu.active()||!client.connected(at)||!client.identity()||combat_sample.id!=client.identity()||!combat_sample.active||
         !combat_sample.epoch||current.id!=combat_sample.id||current.epoch!=combat_sample.epoch||!current.active||
         current.seen==Clock::time_point{}||at<current.seen||at-current.seen>std::chrono::milliseconds(750)||client.terminal_attempt(at))return false;
      for(uint32_t hash:{uint32_t(exists),0x08274BA4u,0x12AE0E27u,0x6A6B4F18u,0x30CD2F1Fu,0x71184DA3u,0x3E251ADEu,0x2BC64736u})if(!natives::Find(*g_c,hash))return false;
      return g.ped&&B(exists,{g.ped})&&B(0x08274BA4u,{participation_player})&&!B(0x12AE0E27u,{participation_player})&&!B(0x6A6B4F18u,{g.ped})&&
        B(0x30CD2F1Fu,{participation_player})&&!B(0x3E251ADEu,{g.ped})&&B(0x2BC64736u,{});
    };
    client.observe_mission_participation(combat_participation_ready||host_combat_ready(),Clock::now());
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
    uint32_t cargo_handle=0,cargo_model=0;
    uint32_t local_car=cars_ready?CurrentCar():0;
    auto get_car_model=[&](uint32_t v){Wr32(Out(5),0);N(car_model,{v,Out(5)});return OutVal(5);};
    if(local_car&&B(car_exists,{local_car})){
      Wr32(Out(5),0);N(driver,{local_car,Out(5)});
      bool replica=false;for(const auto& a:avatars)if(a.car==local_car)replica=true;
      if(!replica&&OutVal(5)==g.ped){const auto model=get_car_model(local_car);uint32_t kind=car_id(model);if(cargo_model_allowed(model)&&!parked_visuals.uses(local_car)&&CurrentCar()==local_car&&B(car_exists,{local_car})){Wr32(Out(5),0);N(driver,{local_car,Out(5)});if(OutVal(5)==g.ped&&get_car_model(local_car)==model&&B(car_exists,{local_car})){cargo_handle=local_car;cargo_model=model;}}if(kind){for(int i=0;i<4;i++)Wr32(Out(i),0);N(car_coords,{local_car,Out(0),Out(1),Out(2)});N(car_heading,{local_car,Out(3)});own={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3)),kind};}}
    }
    auto now=Clock::now();
    static bool radar_native=false,blip_natives=false,tag_native=false;
    static auto last_hud_probe=Clock::time_point{};
    if((!radar_native||!blip_natives||!tag_native)&&(last_hud_probe==Clock::time_point{}||now-last_hud_probe>=std::chrono::seconds(2))){
      last_hud_probe=now;
      radar_native=bool(natives::Find(*g_c,0x17920FA7u));
      blip_natives=bool(natives::Find(*g_c,0x3E7D3074u))&&bool(natives::Find(*g_c,0x3D91564Eu))&&bool(natives::Find(*g_c,0x590A6FF4u))&&bool(natives::Find(*g_c,0x7BBF3625u))&&bool(natives::Find(*g_c,0x3ACC1794u))&&bool(natives::Find(*g_c,0x6A90123Du))&&bool(natives::Find(*g_c,0x2ED90276u))&&bool(natives::Find(*g_c,0x1D8800E3u));
      tag_native=bool(natives::Find(*g_c,0x287A49A5u))&&bool(natives::Find(*g_c,0x57F7558Bu))&&bool(natives::Find(*g_c,0x5D2B2A9Au));
      if(!radar_native||!blip_natives||!tag_native)WarnF("LLMP: some player HUD natives are unavailable; retrying\n");
    }
    if(menu.active()&&radar_native)N(0x17920FA7,{1});
    if(!valid(own)){LLMPPeerRadarClear();client.observe_mission_participation(false,Clock::now());if(environment_sync_enabled())client.withdraw_environment(now);if(wanted_hud_enabled())client.withdraw_wanted(now);LLMPRaceMarkerFrame({},false,now);static auto warned=Clock::time_point{};if(warned==Clock::time_point{}||now-warned>std::chrono::seconds(5)){warned=now;WarnF("LLMP: waiting for valid player position\n");}return;}
    auto raw_seats=[&](uint32_t car){if(!car||!natives::Find(*g_c,car_exists)||!natives::Find(*g_c,0x554014F1u)||!B(car_exists,{car}))return 0xffffffffu;Wr32(Out(6),0xffffffffu);N(0x554014F1,{car,Out(6)});return OutVal(6);};
    auto max_seats=[&](uint32_t car){const auto count=raw_seats(car);return count<=8u?count:0u;};
    auto seat_free=[&](uint32_t car,uint32_t seat){return natives::Find(*g_c,0x1BDA0DA5u)&&B(0x1BDA0DA5,{car,seat});};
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
    static EntityPoolReader guest_vehicle_pool{entity_pools_1080.vehicles};
    static AmbientVehicleAllocations guest_vehicle_allocations;
    const auto guest_vehicle_cut=[&](){return guest_vehicle_pool.allocation_cut(LLMPGuestRead);};
    const auto guest_vehicle_unchanged=[&](const EntityPoolCut& cut){return guest_vehicle_pool.unchanged(LLMPGuestRead,cut);};
    static EntityPoolReader avatar_ped_pool{entity_pools_1080.peds};
    const auto avatar_ped_cut=[&](){return driver_birth_cut(avatar_ped_pool,LLMPGuestRead,[&](uint32_t h){return B(exists,{h});},g.ped);};
    const auto avatar_read_pose=[&](uint32_t h){for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};};
    const auto avatar_read_model=[&](uint32_t h){Wr32(Out(5),0);N(get_model,{h,Out(5)});return OutVal(5);};
    guest_vehicle_allocations.prune(guest_vehicle_cut());
    auto parked_vehicle_position=[&](uint32_t h){
      if(!natives::Find(*g_c,car_coords)||!natives::Find(*g_c,car_heading))return Pose{Float(0x7fc00000u),0,0,0};
      for(int j=0;j<4;++j)Wr32(Out(j),0x7fc00000u);
      N(car_coords,{h,Out(0),Out(1),Out(2)});N(car_heading,{h,Out(3)});
      return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3))};
    };
    const auto traffic_seat_read=[&](uint32_t car,uint8_t seat)->std::optional<uint32_t>{
      for(uint32_t hash:{0x67A42263u,0x22457083u,0x554014F1u,0x1BDA0DA5u,0x5E756B51u,0x46531797u})if(!natives::Find(*g_c,hash))return std::nullopt;
      if(!B(0x67A42263u,{car}))return std::nullopt;
      const auto at=reciprocal_traffic_seat(seat,
        [&]()->std::optional<uint32_t>{Wr32(Out(6),0xffffffffu);N(0x22457083u,{car,Out(6)});const uint32_t d=OutVal(6);if(d==0xffffffffu)return std::nullopt;return d;},
        [&](){Wr32(Out(6),0xffffffffu);N(0x554014F1u,{car,Out(6)});return OutVal(6);},
        [&](uint32_t s)->std::optional<bool>{return B(0x1BDA0DA5u,{car,s});},
        [&](uint32_t s)->std::optional<uint32_t>{Wr32(Out(6),0xffffffffu);N(0x5E756B51u,{car,s,Out(6)});const uint32_t d=OutVal(6);if(!d||d==0xffffffffu)return std::nullopt;return d;},
        [&](uint32_t h){return B(0x46531797u,{h});});
      return B(0x67A42263u,{car})?at:std::nullopt;
    };
    struct {std::function<bool()> natives;std::function<uint64_t(uint32_t)> scope;std::function<std::optional<uint32_t>(uint32_t)> driver;std::function<uint32_t(uint32_t,uint32_t)> make;std::function<bool(uint32_t)> streaming;std::function<uint32_t(uint32_t,uint32_t)> model;std::function<void(uint32_t)> prepare,drop;std::function<EntityPoolLayout(uint32_t)> proof;} traffic_driver_ops{
      []{for(uint32_t h:{0x2702274Du,0x22457083u,0x46531797u,0x0A3D60CEu,0x37C85316u,0x6A6B4F18u,uint32_t(IS_CHAR_IN_ANY_CAR),uint32_t(GET_CAR_CHAR_IS_USING),0x76247429u,uint32_t(SET_CHAR_INVINCIBLE),0x0E3B49BFu,0x67A42263u,0x5FF84497u})if(!natives::Find(*g_c,h))return false;return true;},
      [&](uint32_t car)->uint64_t{if(!natives::Find(*g_c,car_exists)||!natives::Find(*g_c,car_model)||!B(car_exists,{car}))return 0;const auto model=get_car_model(car);const auto cut=guest_vehicle_cut();if(!guest_vehicle_allocations.verify(car,model,cut,now)||!guest_vehicle_unchanged(cut)){guest_vehicle_allocations.abandon(car);return 0;}const auto at=parked_vehicle_position(car);if(!guest_vehicle_unchanged(cut)){guest_vehicle_allocations.abandon(car);return 0;}return parked_visuals.vehicle_scope(car,model,at);},
      [&](uint32_t car)->std::optional<uint32_t>{return traffic_seat_read(car,0);},
      [](uint32_t car,uint32_t model)->uint32_t{
        if(!ordinary_ped_model_allowed(model)||!natives::Find(*g_c,is_ped)||!B(IS_MODEL_IN_CDIMAGE,{model})||!B(is_ped,{model}))return 0;
        N(REQUEST_MODEL,{model});if(!B(HAS_MODEL_LOADED,{model}))return 0;
        EntityPoolReader pool{entity_pools_1080.peds};const auto has=[](uint32_t h){return B(exists,{h});};const auto before=driver_birth_cut(pool,LLMPGuestRead,has,g.ped);if(!before.complete())return 0;
        Wr32(Out(6),0xffffffffu);N(0x2702274Du,{car,4,model,Out(6)});const uint32_t d=OutVal(6);N(MARK_MODEL_AS_NO_LONGER_NEEDED,{model});if(!d)return 0;
        const auto after=driver_birth_cut(pool,LLMPGuestRead,has,g.ped);return driver_birth_matches(before,after,d)?d:0xffffffffu;},
      [](uint32_t model){return ordinary_ped_model_allowed(model)&&natives::Find(*g_c,is_ped)&&B(IS_MODEL_IN_CDIMAGE,{model})&&B(is_ped,{model})&&!B(HAS_MODEL_LOADED,{model});},
      [&](uint32_t car,uint32_t ped)->uint32_t{if(!ped||ped==g.ped||ambient_peds.uses(ped)||objective_visuals.uses_ped(ped)||online_zombie_wave().owns(ped)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.ped==ped;})||!B(exists,{ped})||B(0x37C85316u,{ped})||B(0x6A6B4F18u,{ped})||ped_car(ped)!=car)return 0;Wr32(Out(5),0);N(get_model,{ped,Out(5)});return OutVal(5);},
      [&](uint32_t ped){N(block,{ped,1});N(SET_CHAR_INVINCIBLE,{ped,1});},
      [&](uint32_t ped){Wr32(Out(4),ped);N(erase,{Out(4)});},
      [](uint32_t ped)->EntityPoolLayout{
        EntityPoolReader pool{entity_pools_1080.peds};const auto has=[](uint32_t h){return B(exists,{h});};const auto cut=driver_birth_cut(pool,LLMPGuestRead,has,g.ped);
        if(!cut.complete()||!cut.contains(ped)||!has(ped)||!pool.unchanged(LLMPGuestRead,cut))return {};return EntityPoolReader::identity(cut);}};
    // Never ask who sits in a free seat: that native answers with garbage.
    TrafficPassengerOps traffic_passenger_ops{traffic_driver_ops,
      [&](uint32_t car,uint8_t seat)->std::optional<uint32_t>{return seat?traffic_seat_read(car,seat):std::nullopt;},
      [](uint32_t car,uint8_t seat,uint32_t model)->uint32_t{
        if(!natives::Find(*g_c,0x442B1C1Du)||!ordinary_ped_model_allowed(model)||!natives::Find(*g_c,is_ped)||!B(IS_MODEL_IN_CDIMAGE,{model})||!B(is_ped,{model}))return 0;
        N(REQUEST_MODEL,{model});if(!B(HAS_MODEL_LOADED,{model}))return 0;
        EntityPoolReader pool{entity_pools_1080.peds};const auto has=[](uint32_t h){return B(exists,{h});};const auto before=driver_birth_cut(pool,LLMPGuestRead,has,g.ped);if(!before.complete())return 0;
        Wr32(Out(6),0xffffffffu);N(0x442B1C1Du,{car,4,model,uint32_t(seat-1),Out(6)});const uint32_t d=OutVal(6);N(MARK_MODEL_AS_NO_LONGER_NEEDED,{model});if(!d)return 0;
        const auto after=driver_birth_cut(pool,LLMPGuestRead,has,g.ped);return driver_birth_matches(before,after,d)?d:0xffffffffu;},
      [](uint32_t ped)->EntityPoolLayout{
        EntityPoolReader pool{entity_pools_1080.peds};const auto has=[](uint32_t h){return B(exists,{h});};const auto cut=driver_birth_cut(pool,LLMPGuestRead,has,g.ped);
        if(!cut.complete()||!cut.contains(ped)||!has(ped)||!pool.unchanged(LLMPGuestRead,cut))return {};return EntityPoolReader::identity(cut);}};
    if(cars_ready&&local_car)for(const auto& a:avatars)if(a.car==local_car&&a.id&&!a.car_retire.active&&!a.ped_retire.active&&a.ped&&a.ped!=g.ped&&B(exists,{a.ped})&&B(car_exists,{local_car})&&get_car_model(local_car)==car_hash(a.car_kind)){
      Wr32(Out(5),0);N(get_model,{a.ped,Out(5)});if(OutVal(5)!=a.model||!std::any_of(client.peers.begin(),client.peers.end(),[&](const auto& peer){return fresh_remote_driver(peer,a.id,a.car_kind,now);}))continue;
      Wr32(Out(5),0xffffffffu);N(driver,{local_car,Out(5)});if(OutVal(5)!=a.ped||ped_car(a.ped)!=local_car)continue;
      uint32_t seat=seat_of(local_car,g.ped);if(seat){own=car_position(local_car);own.car=a.car_kind;own.owner=a.id;own.seat=seat;}break;
    }
    {const uint32_t driven=driver_seats.enter(driving(own)?local_car:0u,own.car);
     // A passenger names the car it sits in, and only while its driver still does.
     if(!own.seat)own.vehicle=driven;
     else for(const auto& a:avatars)if(a.id==own.owner&&a.car==local_car)for(const auto& peer:client.peers)if(peer.id==a.id&&peer.goal.vehicle&&peer.goal.vehicle==a.car_serial)own.vehicle=a.car_serial;}
    // Name the actual verified driver instance before timing this ride.
    if(own.seat&&own.vehicle&&client.vehicle_identity_ready(now)){if(riding_session!=client.identity()||riding!=own.owner||riding_seat!=own.seat||riding_kind!=own.car||riding_vehicle!=own.vehicle){riding_session=client.identity();riding=own.owner;riding_seat=own.seat;riding_kind=own.car;riding_vehicle=own.vehicle;ride_since=now;}}else{riding=riding_session=0;riding_seat=riding_kind=riding_vehicle=0;ride_since={};}
    if(menu.active())client.tick(own,now,menu.target().ip.c_str(),menu.target().port);
    guest_mission_gate().frame(host_story_guard_enabled(),menu.active(),client.connected(now),client.identity(),client.story(now));
    if(menu.active()&&natives::Find(*g_c,0x2BC64736u)){const bool active=B(0x2BC64736u,{});guest_mission_gate().observe_local_story(true,active);client.send_story_sample(active,now);client.send_mission_candidate(mission_observation().candidate(active,now),now);}
    // A guest's scene continuity is local-only; never interpret an interior
    // handle as a shared identity. No mutations when the scene cannot be read.
    static const uint32_t interior_scene=interior_scene_native([&](uint32_t h){return bool(natives::Find(*g_c,h));});
    uint32_t guest_interior=0xffffffffu;
    bool guest_scene_read=participation_alive&&g.loading.empty();
    for(uint32_t h:{0x028227F7u,0x2BC64736u,0x59EE3A11u,interior_scene,0x5DE43980u,0x4ECE1AD2u})if(!natives::Find(*g_c,h))guest_scene_read=false;
    const bool guest_scene_clear=guest_scene_read&&!B(0x59EE3A11u,{})&&!B(interior_scene,{})&&!(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{}))&&!scene_camera_observation().local_scene();
    if(guest_scene_clear){Wr32(Out(6),0xffffffffu);N(0x028227F7u,{g.ped,Out(6)});guest_interior=OutVal(6);}
    bool guest_same_ped=false;
    if(guest_scene_clear&&natives::Find(*g_c,uint32_t(GET_PLAYER_CHAR))){Wr32(Out(6),0);N(GET_PLAYER_CHAR,{g.player,Out(6)});guest_same_ped=OutVal(6)==g.ped&&B(exists,{g.ped});}
    const bool guest_cleanup_ready=guest_scene_clear&&guest_same_ped&&guest_interior!=0xffffffffu;
    const auto guest_scope=client.observed_mission_scope(now);
    guest_mission_visual_gate().frame(guest_cleanup_ready&&participation_ready&&B(0x30CD2F1Fu,{g.player})&&!B(0x2BC64736u,{})&&menu.active()&&client.connected(now)&&guest_mission_gate().confirmed_guest()&&!client.terminal_attempt(now),
      {client.identity(),guest_scope.id,guest_scope.epoch,guest_scope.seq,g.ped,guest_interior},now);
    story_visual_frame.refreshed=true;
    const auto guest_visual=[&](const auto& snapshot){return guest_mission_visual_gate().allows(snapshot.id,snapshot.epoch,snapshot.candidate_revision,snapshot.seen,now);};

    // Online minigames are a separate session view; only host/player actions
    // requested explicitly in F3 can mutate LLM1 state.
    const bool online_connected=menu.active()&&client.connected(now);
    const auto modules=online_connected?client.modules(now):ModuleState{};
    const bool avatar_allowed=online_connected&&(client.trainer_rights(now)&aclAvatar)&&TrainerAvatarFreeRoam();
    avatar_preference.observe(client.identity(),avatar_allowed);avatar_guard.refreshed=true;
    const auto local_online_access=(mini.open()||online_race_marker().engaged()||modules.supported)?LLMPMiniAccess(false):MiniAccess::Unavailable;
    const bool online_allowed=online_connected&&local_online_access==MiniAccess::Ready;
 const bool cargo_driver=online_allowed&&cargo_handle&&cargo_model_allowed(cargo_model)&&(own.car==0||own.car==car_id(cargo_model));
 if(menu.active())client.send_cargo_driver(cargo_driver?cargo_handle:0,cargo_driver?cargo_model:0,now);
 uint32_t taxi_handle=0;
 if(online_allowed&&cars_ready&&local_car&&own.car==8&&driving(own)&&CurrentCar()==local_car&&B(car_exists,{local_car})&&!parked_visuals.uses(local_car)){
  bool replica=false;for(const auto& a:avatars)if(a.car==local_car)replica=true;
  Wr32(Out(5),0);N(driver,{local_car,Out(5)});
  if(!replica&&OutVal(5)==g.ped&&get_car_model(local_car)==model_hash("taxi"))taxi_handle=local_car;
 }
 if(menu.active())client.send_taxi_driver(taxi_handle,taxi_handle?model_hash("taxi"):0,own,now);
    const bool driver_pose=cars_ready&&driving(own)&&valid(own);
    if(draw_ready&&!mini_local_rendered&&(menu.active()||client.connected(now))){
      mini.frame_online(now,local_online_access,modules,client.identity(),cars_ready,driver_pose,{own.x,own.y,own.z},mini_input,f3,
       [&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){return client.send_module(cmd,now,mask,laps,points);},rect,text,cargo_driver,taxi_handle!=0);
    }
    LLMPRaceMarkerFrame(modules,online_allowed,now);
    draw_cops_target_frame(online_allowed&&!llmp_community::requested(),modules,client.identity(),own,client.peers,now,bool(natives::Find(*g_c,checkpoint_draw_native)),
      [&](uint64_t id){return client.world_entity(id);},
      [](ModulePoint p,float radius,unsigned r,unsigned gr,unsigned b){N(checkpoint_draw_native,{Bits(p.x),Bits(p.y),Bits(p.z),Bits(radius),r,gr,b});});
    if(draw_ready&&online_allowed&&!menu.open()&&!g.menu&&!trainer_toggle&&!mini.open())
      draw_online_minigame_hud(modules,client.identity(),cars_ready,driver_pose,now,[&](uint64_t id){return client.peer_nickname(id);},rect,text);
    static ModuleGpsGate module_gps_gate;
    const bool module_gps_allowed=module_gps_gate.allow(online_connected,client.identity(),modules,local_online_access==MiniAccess::Ready,now);
    if(mission_checkpoints_enabled()){
      auto& observation=mission_checkpoint_observation();observation.available(true);
      const auto story=client.story(now);const bool ready=natives::Find(*g_c,0x2BC64736u)&&natives::Find(*g_c,checkpoint_draw_native);
      const bool active=ready&&B(0x2BC64736u,{});const auto candidate=mission_observation().candidate(active,now);
      const bool allowed=ready&&menu.active()&&client.connected(now)&&!client.terminal_attempt(now);
      observation.frame(allowed&&active&&story.id==client.identity(),story,candidate,client.route_candidate_revision(candidate,now),now);
      client.send_mission_checkpoints(candidate,observation.snapshot(now),now);
      const bool clear_scene=natives::Find(*g_c,interior_scene)&&natives::Find(*g_c,0x5DE43980u)&&natives::Find(*g_c,0x4ECE1AD2u)&&!B(interior_scene,{})&&!(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{}));
      const auto checkpoint_snapshot=client.mission_checkpoints(now);
      draw_mission_checkpoints(allowed&&clear_scene&&!active&&participation_ready&&story.id&&story.id!=client.identity()&&guest_mission_gate().confirmed_guest()&&!scene_camera_observation().local_scene()&&guest_visual(checkpoint_snapshot),checkpoint_snapshot,own,now,
        [&](const MissionCheckpoint& p){N(checkpoint_draw_native,{Bits(p.pose.x),Bits(p.pose.y),Bits(p.pose.z),Bits(p.radius),p.r,p.g,p.b});});
    }
    if(scene_camera_enabled()){
      auto& observation=scene_camera_observation();observation.available(true);
      bool ready=true;for(uint32_t h:{0x46953225u,0x348D7AF5u,0x60C22E93u,0x51A06698u,0x7BF4652Du,0x694A0DC1u,0x43E42686u,0x3EBE11B9u,0x14334EEEu,0x152F6314u,0x746744D1u,0x55D470C2u,0x2BC64736u})if(!natives::Find(*g_c,h))ready=false;
      if(ready){
        const auto story=client.story(now);const bool active=B(0x2BC64736u,{});
        SceneCamera sample{};
        const auto candidate=mission_observation().candidate(active,now);
        const auto revision=menu.active()&&client.connected(now)&&active&&!client.terminal_attempt(now)?client.route_candidate_revision(candidate,now):0;
        observation.scope(story.id,story.epoch,revision);
        const auto camera=observation.verified_camera(candidate,revision);
        if(camera&&B(0x46953225u,{camera})&&B(0x348D7AF5u,{camera})){
          sample.candidate=candidate;sample.candidate_revision=revision;
          for(int i=0;i<7;++i)Wr32(Out(i),0x7fc00000u);
          N(0x60C22E93u,{camera,Out(0),Out(1),Out(2)});N(0x51A06698u,{camera,Out(3),Out(4),Out(5)});N(0x7BF4652Du,{camera,Out(6)});
          for(int i=0;i<7;++i)sample.pose[i]=Float(OutVal(i));
        }
        client.send_verified_scene_camera(sample,now);
        auto apply=[&](uint32_t h,const SceneCamera& c){N(0x152F6314u,{h,Bits(c.pose[0]),Bits(c.pose[1]),Bits(c.pose[2])});N(0x746744D1u,{h,Bits(c.pose[3]),Bits(c.pose[4]),Bits(c.pose[5])});N(0x55D470C2u,{h,Bits(c.pose[6])});};
        auto camera_matches=[&](uint32_t h,const SceneCamera& expected,bool active_camera){
          if(!h||!B(0x46953225u,{h})||B(0x348D7AF5u,{h})!=active_camera)return false;
          SceneCamera observed=expected;for(int i=0;i<7;++i)Wr32(Out(i),0x7fc00000u);
          N(0x60C22E93u,{h,Out(0),Out(1),Out(2)});N(0x51A06698u,{h,Out(3),Out(4),Out(5)});N(0x7BF4652Du,{h,Out(6)});
          for(int i=0;i<7;++i)observed.pose[i]=Float(OutVal(i));
          return scene_camera_pose_matches(expected,observed)&&B(0x46953225u,{h})&&B(0x348D7AF5u,{h})==active_camera;
        };
        const auto view=client.verified_scene_camera(now);const bool local_scene=observation.local_scene();
        scene_camera_spectator().tick(guest_cleanup_ready&&participation_ready&&guest_visual(view)&&menu.active()&&client.connected(now)&&story.id&&story.id!=client.identity()&&!active&&guest_mission_gate().confirmed_guest()&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&!B(IS_CHAR_IN_ANY_CAR,{g.ped}),local_scene,view,own,now,
          [&](uint32_t h,const SceneCamera& expected){return camera_matches(h,expected,true);},
          [&](const SceneCamera& c){Wr32(Out(6),0xffffffffu);N(0x694A0DC1u,{14,Out(6)});const auto h=OutVal(6);if(!h||h==0xffffffffu||!B(0x46953225u,{h})||B(0x348D7AF5u,{h}))return uint32_t(0);apply(h,c);if(!camera_matches(h,c,false))return uint32_t(0);N(0x43E42686u,{h,1});if(!camera_matches(h,c,true))return uint32_t(0);N(0x3EBE11B9u,{1,1});return h;},apply,
          [&](uint32_t h,bool restore){if(restore&&guest_cleanup_ready&&!observation.local_scene())N(0x3EBE11B9u,{0,0});N(0x43E42686u,{h,0});N(0x14334EEEu,{h});},guest_cleanup_ready||local_scene);
      }else scene_camera_spectator().suspend();
    }
    if(save_event_audit_enabled()){
      auto& audit=save_event_observation();audit.available(true);
      const auto event=audit.frame(true,menu.active()&&client.connected(now),client.identity(),client.story(now),now);
      if(event.stage!=SaveAuditStage::None)WarnF("LLMP save-audit event: role=%s stage=%s\n",save_audit_role(event.role),save_audit_stage(event.stage));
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
    
    if(mission_results_enabled()){
      const bool local_state_known=bool(natives::Find(*g_c,0x2BC64736u));
      const bool local_active=local_state_known&&B(0x2BC64736u,{});
      const auto story=client.story(now);
      auto& observation=mission_result_observation();
      mission_result_hooks_available()=true;
      const auto candidate=mission_observation().candidate(local_active,now);
      observation.frame(client.identity(),story,menu.active()&&client.connected(now),local_active,now,candidate,local_state_known,client.route_candidate_revision(candidate,now),true);
      if(menu.active())client.send_verified_mission_result(observation.publication(story,now),now);
      const auto result=client.verified_mission_result(now);
      if(draw_ready&&result.status&&result.id!=client.identity()&&!menu.open()&&!g.menu){
        rect(.29f,.08f,.42f,.035f,22,23,25,220);
        text(.30f,.088f,mission_result_label(result,czech_ui()),.26f,result.status==1?130:240,result.status==1?220:180,90);
      }
    }
    if(mission_actors_enabled()){
      const bool local_active=natives::Find(*g_c,0x2BC64736u)&&B(0x2BC64736u,{});
      const auto story=client.story(now);
      auto& observation=mission_actor_observation();
      const auto candidate=mission_observation().candidate(local_active,now);
      observation.available(true);
      observation.hold(true);observation.frame(client.identity(),story,menu.active()&&client.connected(now)&&local_active&&!client.terminal_attempt(now),candidate,client.route_candidate_revision(candidate,now),now,mission_attempt().frame(natives::Find(*g_c,0x2BC64736u)!=0,local_active,mission_result_observation().local_attempt_terminal(),mission_observation().launch_witness()));
      observation.startup_frame(client.identity(),story,menu.active()&&client.connected(now)&&natives::Find(*g_c,0x2BC64736u)&&!client.terminal_attempt(now),local_active,candidate,client.route_candidate_revision(candidate,now),mission_observation().launch_witness(),now);
      if(menu.active()&&client.actors_due(now)){
        std::vector<MissionActor> actors;
        if(local_active&&story.active&&story.id==client.identity()&&!client.terminal_attempt(now)&&natives::Find(*g_c,0x590A6FF4u)&&natives::Find(*g_c,0x5FD47B45u)&&natives::Find(*g_c,0x566D04C2u)&&natives::Find(*g_c,0x6A6B4F18u)){
          actors=observation.snapshot(candidate,[&](const MissionActorRef& ref,MissionActor& a){
            if(!B(0x590A6FF4u,{ref.blip})||N(ref.kind==ActorPed?0x5FD47B45u:0x566D04C2u,{ref.blip})!=ref.entity)return ActorVisibility::Gone;
            if(!natives::Find(*g_c,0x1B731C3Fu))return ActorVisibility::Hidden;
            if(N(0x1B731C3Fu,{ref.blip})!=2)return ActorVisibility::Hidden;
            const uint32_t h=ref.entity;
            if(ref.kind==ActorPed){
              if(h==g.ped||!B(exists,{h}))return ActorVisibility::Gone;
              for(const auto& peer:avatars)if(peer.ped==h)return ActorVisibility::Gone;
              Wr32(Out(5),0);N(get_model,{h,Out(5)});a.model=OutVal(5);
              for(int i=0;i<4;i++)Wr32(Out(i),0x7fc00000u);
              N(coords,{h,Out(0),Out(1),Out(2)});N(GET_CHAR_HEADING,{h,Out(3)});
              a.pose={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3))};
              // An unavailable/out-of-range read is not observed zero health.
              if(!natives::Find(*g_c,0x4B6C2256u)||!natives::Find(*g_c,0x6A6B4F18u))return ActorVisibility::Hidden;
              Wr32(Out(5),0xffffffffu);N(0x4B6C2256u,{h,Out(5)});const auto health=OutVal(5);
              if(health>65535u)return ActorVisibility::Hidden;
              const bool dead=B(0x6A6B4F18u,{h});if(!dead&&!health)return ActorVisibility::Hidden;
              a.health=uint16_t(health);
              if(!dead){
                a.flags=ActorAlive;if(!B(IS_CHAR_IN_ANY_CAR,{h})){
                  a.flags|=ActorVisual;
                  if(mission_combat_enabled()&&natives::Find(*g_c,0x59B425DAu)&&natives::Find(*g_c,0x05801768u)&&natives::Find(*g_c,0x6045426Eu)&&natives::Find(*g_c,0x37C85316u)&&
                     B(0x05801768u,{h})&&!B(0x37C85316u,{h})){
                    Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{ref.blip,Out(5)});if(OutVal(5)==1)a.flags|=ActorCombat;
                  }
                }
              }
            }else{
              if(!car_natives||!natives::Find(*g_c,0x2AAB340Au)||!natives::Find(*g_c,0x4D417CD3u))return ActorVisibility::Hidden;
              if(!B(car_exists,{h}))return ActorVisibility::Gone;
              for(const auto& peer:avatars)if(peer.car==h)return ActorVisibility::Gone;
              a.model=get_car_model(h);a.pose=car_position(h);
              Wr32(Out(5),0xffffffffu);N(0x4D417CD3u,{h,Out(5)});const auto health=OutVal(5);
              if(health>65535u)return ActorVisibility::Hidden;
              const bool dead=B(0x2AAB340Au,{h});if(!dead&&!health)return ActorVisibility::Hidden;
              a.health=uint16_t(health);
              if(!dead){a.flags=ActorAlive;if(!(h==local_car&&driving(own)))a.flags|=ActorVisual;}
            }
            return ActorVisibility::Visible;
          });
        }
        client.send_verified_mission_actors(actors,candidate,now);
      }
    }
    if(route_hints_enabled()){
      const bool local_active=natives::Find(*g_c,0x2BC64736u)&&B(0x2BC64736u,{});
      const auto candidate=mission_observation().candidate(local_active,now);
      auto& observation=mission_route_observation();observation.available(true);const auto story=client.story(now);
      observation.hold(true);const auto route=observation.frame(menu.active()&&client.connected(now)&&story.id==client.identity()&&local_active&&!client.terminal_attempt(now),story,candidate,client.route_candidate_revision(candidate,now),now,mission_attempt().frame(natives::Find(*g_c,0x2BC64736u)!=0,local_active,mission_result_observation().local_attempt_terminal(),mission_observation().launch_witness()));
      if(menu.active()&&client.route_due(now)){
        Pose dest{};bool present=false;
        if(route&&local_active&&client.story(now).id==client.identity()&&natives::Find(*g_c,0x590A6FF4u)&&natives::Find(*g_c,0x4C1E75DBu)&&B(0x590A6FF4,{route})){
          for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);
          N(0x4C1E75DB,{route,Out(0)});dest={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};present=valid(dest);
        }
        if(route&&!present)observation.forget(route);
        client.send_verified_mission_route(present,candidate,dest,now);
      }
    }
    const bool coordinate_read_natives=natives::Find(*g_c,0x590A6FF4u)&&natives::Find(*g_c,0x1B731C3Fu)&&natives::Find(*g_c,0x4C1E75DBu);
    auto read_coordinate=[&](uint32_t h,Pose& p,uint32_t& display)->CoordinateVisibility{
      if(!coordinate_read_natives)return CoordinateVisibility::Hidden;
      if(!h||!B(0x590A6FF4u,{h}))return CoordinateVisibility::Gone;
      display=N(0x1B731C3Fu,{h});if(display!=2)return CoordinateVisibility::Hidden;
      for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);
      N(0x4C1E75DBu,{h,Out(0)});p={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
      return valid(p)?CoordinateVisibility::Visible:CoordinateVisibility::Hidden;
    };
    if(mission_coordinates_enabled()){
      const bool local_active=natives::Find(*g_c,0x2BC64736u)&&B(0x2BC64736u,{});const auto story=client.story(now);const auto candidate=mission_observation().candidate(local_active,now);
      auto& observation=mission_coordinate_observation();observation.available(true);
      observation.hold(true);observation.frame(menu.active()&&client.connected(now)&&story.id==client.identity()&&local_active&&!client.terminal_attempt(now)&&coordinate_read_natives,story,candidate,client.route_candidate_revision(candidate,now),now,mission_attempt().frame(natives::Find(*g_c,0x2BC64736u)!=0,local_active,mission_result_observation().local_attempt_terminal(),mission_observation().launch_witness()));
      if(menu.active()&&client.coordinates_due(now)){
        auto points=observation.snapshot([&](uint32_t h,Pose& p){uint32_t display=0;return read_coordinate(h,p,display);});
        client.send_mission_coordinates(candidate,points,now);
      }
    }
    if(wanted_hud_enabled()){
      const auto story=client.story(now);
      bool native_ready=true;for(uint32_t h:{interior_scene,0x5DE43980u,0x4ECE1AD2u})if(!natives::Find(*g_c,h)){native_ready=false;break;}
      const auto access=native_ready?LLMPMiniAccess(false):MiniAccess::Unavailable;
      const bool clear_scene=native_ready&&!B(interior_scene,{})&&!(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{}));
      const bool allowed=environment_allowed({menu.active()&&client.connected(now),access==MiniAccess::Ready,story.id&&!story.active,clear_scene,
        !g.menu&&!trainer_toggle,!mini.open()&&!f3&&!modules.race_active&&!minigame_active(),native_ready});
      if(!allowed)client.withdraw_wanted(now);
      else if(client.wanted_due(now)){
        uint32_t level=0xffffffffu;
        if(story.id==client.identity()&&natives::Find(*g_c,0x62E319C6u)&&natives::Find(*g_c,0x12AA6D71u)){
          const uint32_t player=N(0x62E319C6u,{});Wr32(Out(0),0xffffffffu);N(0x12AA6D71u,{player,Out(0)});level=OutVal(0);
        }
        client.send_wanted(story.id==client.identity()&&valid_wanted_level(level),level,now);
      }
      if(shared_law_enabled()){
        // Natives the pinned trainer already uses on this binary.
        static GuestLaw guest_law;static HostLaw host_law;
        const uint32_t law_ped=g.ped,law_player=participation_player;
        const auto law_ready=[&](){
          if(!allowed||!participation_ready||!guest_cleanup_ready||guest_interior!=0||!law_ped||g.ped!=law_ped||g.player!=law_player||!g.loading.empty()||
             !menu.active()||menu.open()||g.menu||trainer_toggle||mini.open()||f3||minigame_active()||!environment_module_clear(modules)||scene_camera_observation().local_scene())return false;
          const auto at=Clock::now();const auto current=client.story(at);
          if(!client.connected(at)||!client.identity()||!story.id||current.id!=story.id||current.epoch!=story.epoch||current.active||!current.epoch||current.seen==Clock::time_point{}||at<current.seen||at-current.seen>=std::chrono::seconds(3)||!environment_module_clear(client.modules(at)))return false;
          for(uint32_t h:{0x62E319C6u,0x12AA6D71u,0x60C80EC9u,0x705A6ED9u,0x205622ACu,0x2BC64736u,uint32_t(GET_PLAYER_CHAR),exists,0x08274BA4u,0x12AE0E27u,0x6A6B4F18u,0x30CD2F1Fu,0x028227F7u,0x59EE3A11u,interior_scene,0x5DE43980u,0x4ECE1AD2u})if(!natives::Find(*g_c,h))return false;
          if(N(0x62E319C6u,{})!=law_player||!B(exists,{law_ped})||!B(0x08274BA4u,{law_player})||B(0x12AE0E27u,{law_player})||B(0x6A6B4F18u,{law_ped})||!B(0x30CD2F1Fu,{law_player})||B(0x2BC64736u,{})||B(0x59EE3A11u,{})||B(interior_scene,{})||(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{})))return false;
          Wr32(Out(6),0xffffffffu);N(0x028227F7u,{law_ped,Out(6)});if(OutVal(6)!=0)return false;
          Wr32(Out(6),0);N(GET_PLAYER_CHAR,{law_player,Out(6)});return OutVal(6)==law_ped&&B(exists,{law_ped});
        };
        const auto read_law_stars=[&]()->std::optional<uint8_t>{if(!law_ready())return std::nullopt;Wr32(Out(0),0xffffffffu);N(0x12AA6D71u,{law_player,Out(0)});const auto level=OutVal(0);if(!valid_wanted_level(level)||!law_ready())return std::nullopt;return uint8_t(level);};
        const auto guest_law_near=[&](){
          if(!law_ready()||story.id==client.identity())return false;
          if(!natives::Find(*g_c,coords))return false;
          for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);N(coords,{law_ped,Out(0),Out(1),Out(2)});const Pose local{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
          const auto at=Clock::now();const auto current=client.story(at);
          if(!valid(local)||!client.connected(at)||current.id!=story.id||current.epoch!=story.epoch||current.active)return false;
          const Remote* host=nullptr;for(const auto& r:client.peers)if(r.id==current.id){if(host)return false;host=&r;}
          if(!host||!valid(host->goal)||!remote_pose_fresh(host->seen,at))return false;
          const double dx=double(local.x)-host->goal.x,dy=double(local.y)-host->goal.y,dz=double(local.z)-host->goal.z;
          return dx*dx+dy*dy+dz*dz<=150.0*150.0;
        };
        const auto stars=read_law_stars();const bool law=stars.has_value();
        guest_law.tick(law,client.identity(),story,stars,client.crime_receipt(),now,[&](const CrimeReport& c){if(guest_law_near())client.send_crime(c,now);},[&]()->bool{const auto current=read_law_stars();if(!current||current!=stars||!*current||!guest_law_near())return false;N(0x205622ACu,{law_player});return true;});
        host_law.tick(law,client.identity(),story,stars,client.take_crimes(),now,[&](uint8_t level)->bool{const auto current=read_law_stars();if(!current||*current>=level||!valid_wanted_level(level))return false;N(0x60C80EC9u,{law_player,level});if(law_ready())N(0x705A6ED9u,{law_player});return true;},[&](const CrimeReport& c){const auto current=read_law_stars();if(current&&*current>=c.level)client.confirm_crime(c,now);});
      }
      if(allowed&&draw_ready&&!menu.open())draw_host_wanted_hud(client.host_wanted(now),czech_ui(),rect,text);
    }
    static EnvironmentFollower environment_follower;
    if(environment_sync_enabled()){
      const auto story=client.story(now);
      const bool hosting=story.id&&story.id==client.identity();
      const uint64_t env_self=client.identity();const uint32_t env_ped=g.ped,env_player=g.player;
      const auto environment_ready=[&](){
        if(!env_self||!env_ped||g.ped!=env_ped||g.player!=env_player||!g.loading.empty()||!participation_ready||!guest_cleanup_ready||
           !menu.active()||menu.open()||g.menu||trainer_toggle||g.weather>=0||mini.open()||f3||minigame_active()||scene_camera_observation().local_scene()||
           (CallGuest(*g_c,natives::kCutsceneRunning,{})&0xff))return false;
        const auto at=Clock::now();const auto current=client.story(at);
        if(!client.connected(at)||client.identity()!=env_self||!story.id||current.id!=story.id||current.epoch!=story.epoch||current.active||!current.epoch||
           current.seen==Clock::time_point{}||at<current.seen||at-current.seen>=std::chrono::seconds(3)||client.story_transition_pending()||!environment_module_clear(client.modules(at)))return false;
        for(uint32_t h:{0x62E319C6u,uint32_t(GET_PLAYER_CHAR),exists,0x08274BA4u,0x12AE0E27u,0x6A6B4F18u,0x30CD2F1Fu,0x2BC64736u,0x384B3876u,0x52100540u,0x5DE43980u,0x4ECE1AD2u,interior_scene})if(!natives::Find(*g_c,h))return false;
        if(N(0x62E319C6u,{})!=env_player||!B(exists,{env_ped})||!B(0x08274BA4u,{env_player})||B(0x12AE0E27u,{env_player})||!B(0x30CD2F1Fu,{env_player})||
           LLMPMiniAccess(false)!=MiniAccess::Ready||B(interior_scene,{})||(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{})))return false;
        Wr32(Out(6),0);N(GET_PLAYER_CHAR,{env_player,Out(6)});return OutVal(6)==env_ped&&B(exists,{env_ped});
      };
      bool native_ready=true;for(uint32_t h:{0x2BC64736u,0x384B3876u,0x52100540u,0x5DE43980u,0x4ECE1AD2u,interior_scene})if(!natives::Find(*g_c,h)){native_ready=false;break;}
      const bool weather_read=bool(natives::Find(*g_c,0x27E421EAu));
      const auto access=native_ready?LLMPMiniAccess(false):MiniAccess::Unavailable;
      const bool clear_scene=native_ready&&!B(interior_scene,{})&&!(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{}));
      const bool allowed=environment_allowed({menu.active()&&client.connected(now),access==MiniAccess::Ready,story.id&&!story.active,clear_scene,
        !menu.open()&&!g.menu&&!trainer_toggle&&g.weather<0,!mini.open()&&!f3&&environment_module_clear(modules)&&!minigame_active(),native_ready});
      if(allowed&&environment_ready()&&!hosting)client.request_environment(now);
      const auto target=client.environment(now);
      if(!allowed||!environment_ready()||(hosting&&!weather_read))client.withdraw_environment(now);
      else if((hosting&&client.environment_due(now))||(!hosting&&environment_follower.sample_due(true,target,now))){
        Wr32(Out(0),0xffffffffu);Wr32(Out(1),0xffffffffu);Wr32(Out(2),0xffffffffu);
        N(0x384B3876u,{Out(0),Out(1)});if(weather_read)N(0x27E421EAu,{Out(2)});
        const auto hour=OutVal(0),minute=OutVal(1),weather=OutVal(2);
        if(hosting){
          if(environment_ready()&&natives::Find(*g_c,0x27E421EAu)&&valid_environment(hour,minute,weather))client.send_environment(true,hour,minute,weather,Clock::now());
          else client.withdraw_environment(now);
        }else{
          const bool weather_test=environment_weather_test_enabled()&&weather_read&&natives::Find(*g_c,0x63737D31u)&&natives::Find(*g_c,0x3A115D9Du);
          environment_follower.tick_guarded(true,target,hour,minute,weather,now,weather_test,
            [&](bool weather_action){return environment_ready()&&environment_target_matches(target,client.environment(Clock::now()),Clock::now())&&
              (!weather_action||(natives::Find(*g_c,0x63737D31u)&&natives::Find(*g_c,0x3A115D9Du)));},
            [&](unsigned h,unsigned m){N(0x52100540u,{h,m});},[&](unsigned w){N(0x63737D31u,{w});},[&](){N(0x3A115D9Du,{});});
        }
      }
    }
    const bool moving_traffic=moving_traffic_sync_enabled()&&natives::Find(*g_c,0x05801768u)&&natives::Find(*g_c,0x37C85316u)&&natives::Find(*g_c,0x6A6B4F18u);
    const bool parked_natives=(ambient_vehicle_sync_enabled()||moving_traffic)&&cars_ready&&natives::Find(*g_c,0x0A7E36E5u)&&natives::Find(*g_c,0x7A422E14u)&&natives::Find(*g_c,0x2AAB340Au)&&natives::Find(*g_c,0x2BC64736u);
    auto driver_seat_source=[&]()->DriverSeatSource{
        if(!cars_ready||!driving(own)||!local_car||CurrentCar()!=local_car||parked_visuals.uses(local_car))return {};
        for(uint32_t hash:{car_exists,car_model,driver,0x554014F1u,0x1BDA0DA5u,0x5E756B51u})if(!natives::Find(*g_c,hash))return {};
        for(const auto& a:avatars)if(a.car==local_car)return {};
        if(!B(car_exists,{local_car})||get_car_model(local_car)!=car_hash(own.car))return {};
        Wr32(Out(5),0xffffffffu);N(driver,{local_car,Out(5)});
        if(OutVal(5)!=g.ped||CurrentCar()!=local_car)return {};
        return {local_car,own.car,raw_seats(local_car)};
      };
      const auto seats=menu.active()&&client.identity()?driver_seats.observe_verified(driver_seat_source,[&](uint32_t seat_car,uint32_t seat){
        if(!natives::Find(*g_c,0x1BDA0DA5u)||!natives::Find(*g_c,0x5E756B51u))return true;
        if(seat_free(seat_car,seat))return false;
        Wr32(Out(6),0xffffffffu);N(0x5E756B51,{seat_car,seat,Out(6)});const uint32_t occupant=OutVal(6);
        for(size_t i=0;i<avatars.size();++i){const auto& a=avatars[i];const auto& r=client.peers[i];
          if(occupant&&occupant!=0xffffffffu&&occupant!=g.ped&&!a.car_retire.active&&!a.ped_retire.active&&a.ped==occupant&&a.model&&a.id&&a.id==r.id&&remote_pose_fresh(r.seen,now)&&r.goal.owner==client.identity()&&r.goal.car==own.car&&r.goal.seat==seat+1&&
            natives::Find(*g_c,exists)&&natives::Find(*g_c,get_model)&&natives::Find(*g_c,0x37C85316u)&&B(exists,{occupant})&&!B(0x37C85316u,{occupant})){
            Wr32(Out(5),0);N(get_model,{occupant,Out(5)});if(OutVal(5)==a.model)return false;
          }}
        return true; // scripted/ambient occupants must never be displaced
      }):DriverSeatMap{};
    MacAmbientOverlap ambient_overlap;
    if(menu.active()&&client.connected(now)&&client.identity()&&client.story(now).id==client.identity()&&
       (parked_natives||ambient_ped_sync_enabled())&&participation_ready&&guest_cleanup_ready&&guest_interior==0&&
       LLMPMiniAccess(false)==MiniAccess::Ready&&!scene_camera_observation().local_scene())
      for(const auto& peer:client.peers)ambient_overlap.consider(own,peer,client.world_entity(peer.id),now,client.identity(),seats,client.peers,[&](uint64_t id){return client.world_entity(id);});
    const bool host_sample_ready=ambient_overlap.count!=0;
    const auto parked_story=client.story(now);
    const bool ambient_host_known=ambient_host_scope.observe(menu.active()&&client.connected(now)&&!client.story_transition_pending()&&participation_ready&&guest_cleanup_ready&&guest_interior==0&&host_sample_ready,
      client.identity(),parked_story,now,[&](){
        client.forget_local_entities(WorldPed);client.forget_local_entities(WorldVehicle);
        ambient_out.clear();traffic_observations.clear();last_ambient_scan={};host_world.reset();
      });
    ambient_host_frame.refreshed=true;
    const bool parked_allowed=parked_natives&&menu.active()&&!B(0x2BC64736u,{});
    const bool scan_parked=ambient_host_known&&host_sample_ready&&ambient_vehicle_host_allowed(parked_allowed,client.identity(),parked_story);
    const bool peds_allowed=ambient_ped_sync_enabled()&&natives::Find(*g_c,0x0F4B0239u)&&natives::Find(*g_c,0x6A6B4F18u)&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&natives::Find(*g_c,0x2BC64736u)&&menu.active()&&!B(0x2BC64736u,{});
    const bool scan_peds=ambient_host_known&&host_sample_ready&&ambient_vehicle_host_allowed(peds_allowed,client.identity(),parked_story);
    if(!scan_peds){client.forget_local_entities(WorldPed);ambient_out.erase(std::remove_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.kind==WorldPed;}),ambient_out.end());}
    auto occupied_car=[&](uint32_t car){
      if(!B(car_exists,{car}))return true;
      Wr32(Out(6),0xffffffffu);N(driver,{car,Out(6)});if(OutVal(6))return true;
      const auto count=raw_seats(car);if(count>8u)return true;
      for(uint32_t seat=0;seat<count;++seat)if(!seat_free(car,seat))return true;
      return false;
    };
    if(!scan_parked){traffic_observations.clear();client.forget_local_entities(WorldVehicle);ambient_out.erase(std::remove_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.kind==WorldVehicle;}),ambient_out.end());}
    auto parked_appearance_read=[&](uint32_t h)->ParkedAppearanceRead{
      if(!natives::Find(*g_c,0x6CAC3D62u)||!natives::Find(*g_c,0x571152F5u))return {};
      Wr32(Out(5),0xffffffffu);Wr32(Out(6),0xffffffffu);N(0x6CAC3D62u,{h,Out(5),Out(6)});
      ParkedAppearanceRead result;result.primary=OutVal(5);result.secondary=OutVal(6);
      if(!natives::Find(*g_c,0x571152F5u))return {};
      Wr32(Out(5),0x7fc00000u);N(0x571152F5u,{h,Out(5)});result.dirt=Float(OutVal(5));return result;
    };
    static WaypointMarkerWitness waypoint_witness;
    if(menu.active()&&client.waypoint_due(now)){
      Pose wp{};bool present=false;
      if(client.story(now).id==client.identity()&&natives::Find(*g_c,0x3BD729E9u)&&natives::Find(*g_c,0x590A6FF4u)&&natives::Find(*g_c,0x4C1E75DBu)&&natives::Find(*g_c,0x6A9E5CE5u)){
        const uint32_t handle=N(0x3BD729E9,{8});
        if(handle&&!waypoint_witness.has(handle)&&!LLMPPeerRadarTracks(handle)&&B(0x590A6FF4,{handle})){
          const uint32_t type=N(0x6A9E5CE5u,{handle});
          for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);N(0x4C1E75DB,{handle,Out(0)});wp={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
          present=type&&type!=0xffffffffu&&valid(wp)&&B(0x590A6FF4,{handle})&&N(0x6A9E5CE5u,{handle})==type&&N(0x3BD729E9,{8})==handle&&!waypoint_witness.has(handle)&&!LLMPPeerRadarTracks(handle);
        }
      }
      client.send_waypoint(present,wp,now);
    }
    // Refresh only the read-only birth witnesses, even between host cut ticks.
    HostPeerFrameCut ped_frame_cut,car_frame_cut;
    const auto peer_ped_cut=[&]()->const EntityPoolCut&{return ped_frame_cut.get(avatar_ped_cut,[&](const auto& cut){return avatar_ped_pool.unchanged(LLMPGuestRead,cut);});};
    const auto peer_car_cut=[&]()->const EntityPoolCut&{return car_frame_cut.get(guest_vehicle_cut,guest_vehicle_unchanged);};
    const auto observe_peer_ped=[&](Avatar& a,const Remote& r){
      if(!a.ped_birth.held()||!natives::Find(*g_c,0x37C85316u)||!natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))||a.ped_retire.active||a.car_retire.active||!a.ped||a.ped==g.ped||a.id!=r.id){a.ped_birth.clear();return false;}
      const auto& cut=peer_ped_cut();if(!a.ped_birth.member(r.id,a.ped,a.model,0,cut,now)||!B(exists,{a.ped})||B(0x37C85316u,{a.ped})||avatar_read_model(a.ped)!=a.model){a.ped_birth.clear();return false;}
      const auto at=avatar_read_pose(a.ped);if(!avatar_ped_pool.unchanged(LLMPGuestRead,cut)||!a.ped_birth.observe(r.id,a.ped,a.model,0,cut,at,a.current,now)){a.ped_birth.clear();return false;}return true;
    };
    const auto observe_peer_car=[&](Avatar& a,const Remote& r){
      if(!a.car_birth.held()||a.car_retire.active||a.ped_retire.active||!a.car||a.car_borrowed||a.id!=r.id||!cars_ready){a.car_birth.clear();return false;}
      const auto hash=car_hash(a.car_kind);const auto& cut=peer_car_cut();if(!a.car_birth.member(r.id,a.car,hash,a.car_serial,cut,now)||!B(car_exists,{a.car})||get_car_model(a.car)!=hash){a.car_birth.clear();return false;}
      const auto at=parked_vehicle_position(a.car);if(!guest_vehicle_unchanged(cut)||!a.car_birth.observe(r.id,a.car,hash,a.car_serial,cut,at,a.current,now)){a.car_birth.clear();return false;}return true;
    };
    const auto named_peer_car_covered=[&](Avatar& a,const Remote& r){
      if(!AmbientOverlap::named_driver(r,client.world_entity(r.id),now)||r.goal.vehicle!=a.car_serial||r.goal.car!=a.car_kind||!observe_peer_ped(a,r)||!observe_peer_car(a,r)||!peer_tag_position(r,a.id,parked_vehicle_position(a.car),now)||!peer_tag_position(r,a.id,avatar_read_pose(a.ped),now)||ped_car(a.ped)!=a.car)return false;
      Wr32(Out(6),0xffffffffu);N(driver,{a.car,Out(6)});return OutVal(6)==a.ped&&ped_car(a.ped)==a.car&&observe_peer_ped(a,r)&&observe_peer_car(a,r);
    };
    const auto passenger_seat_readback=[&](Avatar& a,const Remote& r,uint32_t car,DriverSeatMap map){
      if(!cars_ready||!car||!a.ped||!r.goal.seat||r.goal.seat>map.count||!natives::Find(*g_c,0x1BDA0DA5u)||!natives::Find(*g_c,0x5E756B51u)||!B(car_exists,{car})||raw_seats(car)!=map.count||ped_car(a.ped)!=car||seat_free(car,r.goal.seat-1))return false;
      Wr32(Out(6),0xffffffffu);N(0x5E756B51u,{car,r.goal.seat-1,Out(6)});if(OutVal(6)!=a.ped)return false;
      const auto at=parked_vehicle_position(car),body=avatar_read_pose(a.ped);
      if(!peer_tag_position(r,a.id,at,now)||!peer_tag_position(r,a.id,body,now)||!AmbientOverlap::within(at,body,5.f)||!B(car_exists,{car})||raw_seats(car)!=map.count||ped_car(a.ped)!=car||seat_free(car,r.goal.seat-1))return false;
      Wr32(Out(6),0xffffffffu);N(0x5E756B51u,{car,r.goal.seat-1,Out(6)});return OutVal(6)==a.ped;
    };
    const auto local_passenger_driver=[&](){
      if(!natives::Find(*g_c,0x62E319C6u)||!natives::Find(*g_c,uint32_t(GET_PLAYER_CHAR))||N(0x62E319C6u,{})!=participation_player)return false;
      Wr32(Out(6),0);N(GET_PLAYER_CHAR,{participation_player,Out(6)});if(OutVal(6)!=g.ped||!g.ped||!B(exists,{g.ped}))return false;
      const auto current=driver_seat_source();return current.handle&&current.handle==local_car&&current.kind==seats.kind&&current.count==seats.count;
    };
    const auto passenger_peer_covered=[&](Avatar& a,const Remote& r){
      const auto self=client.identity();const auto* meta=client.world_entity(r.id);if(!r.goal.seat||!observe_peer_ped(a,r))return false;
      if(r.goal.owner==self){
        const auto donor=AmbientOverlap::local_donor(own,self,seats);if(!AmbientOverlap::passenger_matches(r,meta,now,self,donor,seats,client.peers)||!local_passenger_driver())return false;
        const auto& cut=peer_car_cut();return cut.complete()&&cut.contains(local_car)&&passenger_seat_readback(a,r,local_car,seats)&&local_passenger_driver()&&guest_vehicle_unchanged(cut)&&observe_peer_ped(a,r);
      }
      size_t donor=avatars.size();for(size_t i=0;i<avatars.size();++i)if(client.peers[i].id==r.goal.owner){if(donor!=avatars.size())return false;donor=i;}
      if(donor==avatars.size())return false;auto& driver_avatar=avatars[donor];const auto& d=client.peers[donor];const auto map=driver_seat_map(client.world_entity(d.id),d.goal,now);
      return AmbientOverlap::passenger_matches(r,meta,now,self,d.goal,map,client.peers)&&named_peer_car_covered(driver_avatar,d)&&passenger_seat_readback(a,r,driver_avatar.car,map)&&named_peer_car_covered(driver_avatar,d)&&observe_peer_ped(a,r);
    };
    const auto peer_ped_covered=[&](uint32_t h){for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];if(a.ped!=h||!observe_peer_ped(a,r))continue;
      if(!r.goal.car&&AmbientOverlap::body(r,client.world_entity(r.id),now,false)&&!B(IS_CHAR_IN_ANY_CAR,{a.ped})&&peer_tag_position(r,a.id,avatar_read_pose(a.ped),now)&&observe_peer_ped(a,r))return true;
      if(named_peer_car_covered(a,r)||passenger_peer_covered(a,r))return true;}return false;};
    const auto peer_car_covered=[&](uint32_t h){for(size_t i=0;i<avatars.size();++i)if(avatars[i].car==h&&named_peer_car_covered(avatars[i],client.peers[i]))return true;return false;};
    for(size_t i=0;i<avatars.size();++i){observe_peer_ped(avatars[i],client.peers[i]);observe_peer_car(avatars[i],client.peers[i]);}
    if(menu.active()&&client.identity()){
      for(int i=0;i<3;i++)Wr32(Out(i),0);
      N(0x3B977FD4,{g.ped,Out(0),Out(1),Out(2)});
      const float vx=Float(OutVal(0)),vy=Float(OutVal(1)),vz=Float(OutVal(2));
      const float speed=std::hypot(vx,vy);
      uint16_t state=0;if(speed>.25f)state|=1;if(speed>2.2f)state|=2;if(speed>4.f)state|=4;
      if(B(0x324D1594,{g.ped}))state|=8;
      if(B(0x3E251ADE,{g.ped}))state|=16;
      const uint32_t player=N(0x62E319C6,{});
      if(B(0x665F6BB7,{player}))state|=32;
      if(B(IS_CHAR_IN_ANY_CAR,{g.ped}))state|=64;
      if(B(0x12AE0E27,{player}))state|=128;
      if(!participation_ready)state|=world_participation_unavailable;
      Wr32(Out(5),0);N(get_model,{g.ped,Out(5)});const uint32_t player_model=OutVal(5);
      Wr32(Out(5),0);N(0x4B6C2256,{g.ped,Out(5)});const uint16_t health=uint16_t(std::min(OutVal(5),65535u));
      Wr32(Out(5),0);N(0x5AB8289F,{g.ped,Out(5)});
      WorldEntity self{};self.id=self.owner=client.identity();self.kind=WorldPlayer;self.op=WorldSpawn;self.model=avatar_preference.advertised_session(player_model,client.identity(),avatar_allowed,[&](uint32_t h){return B(IS_MODEL_IN_CDIMAGE,{h})&&B(is_ped,{h});});
      self.x=own.x;self.y=own.y;self.z=own.z;self.heading=own.h;self.vx=vx;self.vy=vy;self.vz=vz;
      self.health=health;self.state=state;self.animation=OutVal(5);
      add_driver_seat_map(self,seats);
      // LLW2 host cut from the engine's own ped/vehicle pools (1.0.8.0 only:
      // the pinned Mac executable). Replaces the legacy 3x3 sample while active.
      static EntityPoolReader host_ped_pool{entity_pools_1080.peds},host_car_pool{entity_pools_1080.vehicles};
      const bool host_world_natives=natives::Find(*g_c,0x05801768u)&&natives::Find(*g_c,0x37C85316u)&&natives::Find(*g_c,0x6A6B4F18u)&&natives::Find(*g_c,0x3B977FD4u)&&
        natives::Find(*g_c,exists)&&natives::Find(*g_c,get_model)&&natives::Find(*g_c,coords)&&natives::Find(*g_c,uint32_t(GET_CHAR_HEADING))&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR));
      const uint16_t host_world_scope=host_world_cut_enabled()&&host_world_natives&&participation_ready?
        uint16_t((scan_peds?host_world_peds:0)|(scan_parked&&natives::Find(*g_c,0x0A7E36E5u)?host_world_vehicles:0)):uint16_t(0);
      if(!host_world_scope)host_world.reset();
      else if(host_world.due(now)){
        auto known_ped=[&](uint32_t h){return traffic_drivers.uses(h,now,traffic_driver_ops)||traffic_passengers.uses(h,now,traffic_passenger_ops)||ambient_peds.uses(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.ped==h;});};
        auto known_car=[&](uint32_t h){return parked_visuals.uses(h)||objective_visuals.uses_vehicle(h)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.car==h;});};
        auto read_pose=[&](uint32_t pos_native,uint32_t heading_native,uint32_t h,WorldEntity& e){
          for(int j=0;j<4;++j)Wr32(Out(j),0x7fc00000u);N(pos_native,{h,Out(0),Out(1),Out(2)});N(heading_native,{h,Out(3)});
          e.x=Float(OutVal(0));e.y=Float(OutVal(1));e.z=Float(OutVal(2));e.heading=Float(OutVal(3));};
        // Tri-state: a failed or sentinel read is unknown, never "occupied".
        enum class Seats {Empty,Occupied,Unknown};
        auto occupancy=[&](uint32_t h){
          if(!natives::Find(*g_c,driver)||!natives::Find(*g_c,0x554014F1u)||!natives::Find(*g_c,0x1BDA0DA5u))return Seats::Unknown;
          Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});const uint32_t d=OutVal(6);if(d==0xffffffffu)return Seats::Unknown;if(d)return Seats::Occupied;
          const uint32_t capacity=raw_seats(h);if(capacity>8u)return Seats::Unknown;
          for(uint32_t seat=0;seat<capacity;++seat)if(!seat_free(h,seat))return Seats::Occupied;
          return Seats::Empty;};
        const auto result=host_world.publish(client,own,host_world_scope,now,
          [&](){return host_ped_pool.enumerate(LLMPGuestRead,[&](uint32_t h){return B(exists,{h});},{g.ped});},
          [&](){std::vector<uint32_t> witness;if(local_car)witness.push_back(local_car);
            Wr32(Out(6),0);N(0x0A7E36E5,{Bits(own.x),Bits(own.y),Bits(own.z),Bits(60.f),0,0,Out(6)});if(OutVal(6))witness.push_back(OutVal(6));
            return host_car_pool.enumerate(LLMPGuestRead,[&](uint32_t h){return B(car_exists,{h});},witness);},
          [&](uint8_t kind,uint32_t h,WorldEntity& e)->HostRead{const auto verdict=[&]()->HostRead{
          if(kind==WorldPed){
            if(h==g.ped){
              if(!natives::Find(*g_c,0x62E319C6u)||!natives::Find(*g_c,uint32_t(GET_PLAYER_CHAR))||N(0x62E319C6u,{})!=participation_player)return HostRead::Unreadable;
              Wr32(Out(6),0);N(GET_PLAYER_CHAR,{participation_player,Out(6)});return OutVal(6)==h&&B(exists,{h})?HostRead::LocalPlayer:HostRead::Unreadable;
            }
            // Exempt only currently birth-witnessed player replicas.
            // Ambiguous raw handles stay omitted, never re-published.
            if(std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.ped==h;}))return peer_ped_covered(h)?HostRead::LocalPlayer:HostRead::Excluded;
            const bool vitality=host_ped_vitality_enabled()&&client.host_world_status(now).vitality;
            if(known_ped(h)||B(IS_CHAR_IN_ANY_CAR,{h})||B(0x05801768u,{h})||B(0x37C85316u,{h}))return HostRead::Excluded;
            if(!B(exists,{h}))return HostRead::Unreadable;
            const bool dead=B(0x6A6B4F18u,{h});if(dead&&!vitality)return HostRead::Excluded;
            Wr32(Out(5),0);N(get_model,{h,Out(5)});e.model=OutVal(5);if(!e.model)return HostRead::Unreadable;if(!ordinary_ped_model_allowed(e.model))return HostRead::Excluded;
            read_pose(coords,uint32_t(GET_CHAR_HEADING),h,e);e.flags=world_host_visual_ped;
            if(vitality){uint32_t health=0xffffffffu;if(natives::Find(*g_c,0x4B6C2256u)){Wr32(Out(5),health);N(0x4B6C2256u,{h,Out(5)});health=OutVal(5);}
              if(!B(exists,{h})||known_ped(h)||B(IS_CHAR_IN_ANY_CAR,{h})||B(0x05801768u,{h})||B(0x37C85316u,{h}))return HostRead::Unreadable;
              Wr32(Out(5),0);N(get_model,{h,Out(5)});if(OutVal(5)!=e.model)return HostRead::Unreadable;
              const bool after=B(0x6A6B4F18u,{h});const bool known=observe_ped_vitality(e,dead,health,after);
              if(dead||after){if(!known||e.state!=ped_vitality_dead_source)return HostRead::Excluded;return HostRead::Eligible;}
            }
            for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);N(0x3B977FD4,{h,Out(0),Out(1),Out(2)});e.vx=Float(OutVal(0));e.vy=Float(OutVal(1));e.vz=Float(OutVal(2));
            return HostRead::Eligible;
          }
          // The player's own current car must be known to be excluded.
          const uint32_t current=CurrentCar();if(B(IS_CHAR_IN_ANY_CAR,{g.ped})&&!current)return HostRead::Unreadable;
          if(h==local_car&&h==current&&driving(own)&&B(car_exists,{h})&&natives::Find(*g_c,driver)&&natives::Find(*g_c,0x62E319C6u)&&natives::Find(*g_c,uint32_t(GET_PLAYER_CHAR))&&N(0x62E319C6u,{})==participation_player){
            Wr32(Out(6),0);N(GET_PLAYER_CHAR,{participation_player,Out(6)});if(OutVal(6)==g.ped&&g.ped){Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});if(OutVal(6)==g.ped&&CurrentCar()==h&&B(car_exists,{h}))return HostRead::LocalPlayer;}
          }
          if(peer_car_covered(h))return HostRead::LocalPlayer;
          if(h==local_car||h==current||known_car(h)||B(0x7A422E14,{h})||B(0x2AAB340A,{h}))return HostRead::Excluded;
          const auto seats=occupancy(h);if(seats==Seats::Unknown)return HostRead::Unreadable;
          e.model=get_car_model(h);if(!e.model)return HostRead::Unreadable;if(!car_id(e.model))return HostRead::Excluded;
          e.flags=0;
          if(seats==Seats::Occupied){
            // Moving host traffic (opt-in): an ambient civilian driver
            // and model. Passengers are not shown, but do not hide the car.
            if(!moving_traffic||(emergency_vehicle_model(e.model)&&!client.relay_shares_emergency_vehicles(now)))return HostRead::Excluded;
            Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});const uint32_t d=OutVal(6);if(d==0xffffffffu)return HostRead::Unreadable;
            if(!d)return HostRead::Excluded; // passengers only: known, outside the contract, no reason to lose the whole cut
            if(host_world.driver_member(d)){
              if(d==g.ped||known_ped(d)||!B(exists,{d})||B(0x6A6B4F18u,{d})||B(0x05801768u,{d})||B(0x37C85316u,{d})||ped_car(d)!=h)return HostRead::Excluded;
              Wr32(Out(5),0xffffffffu);N(get_model,{d,Out(5)});const uint32_t model=OutVal(5);
              if(model!=0xffffffffu&&ordinary_ped_model_allowed(model)&&B(IS_MODEL_IN_CDIMAGE,{model})&&B(is_ped,{model})){
                Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});if(OutVal(6)==d&&ped_car(d)==h){Wr32(Out(5),0xffffffffu);N(get_model,{d,Out(5)});if(OutVal(5)==model)host_world.driver(h,d,model);}
              }
            } // unknown driver pool generation: car pose only, no ped-native read or invented driver
            host_world.passengers(h,read_passengers(raw_seats(h),
              [&](uint32_t seat)->std::optional<bool>{if(!natives::Find(*g_c,0x1BDA0DA5u)||!natives::Find(*g_c,0x5E756B51u)||!B(car_exists,{h}))return std::nullopt;return seat_free(h,seat);},
              [&](uint32_t seat)->uint32_t{Wr32(Out(6),0xffffffffu);N(0x5E756B51u,{h,seat,Out(6)});const uint32_t p=OutVal(6);return p==0xffffffffu?0u:p;},
              [&](uint32_t p)->std::optional<uint32_t>{if(!host_world.driver_member(p))return std::nullopt; // not in this cut's pool: no ped native, seat unknown
                if(!B(exists,{p})||ped_car(p)!=h)return std::nullopt;Wr32(Out(5),0);N(get_model,{p,Out(5)});const uint32_t model=OutVal(5);if(!model)return std::nullopt;
                return p!=g.ped&&!known_ped(p)&&!B(0x6A6B4F18u,{p})&&!B(0x05801768u,{p})&&!B(0x37C85316u,{p})&&ordinary_ped_model_allowed(model)?model:0u;}));
            e.flags=world_host_moving_vehicle;
          }
          read_pose(car_coords,car_heading,h,e);e.vx=e.vy=e.vz=0;return HostRead::Eligible;
        }();if(verdict==HostRead::Excluded){const auto present=[&](){const auto native=kind==WorldPed?exists:car_exists;return natives::Find(*g_c,native)&&B(native,{h});};if(present()){if(kind==WorldPed)read_pose(coords,uint32_t(GET_CHAR_HEADING),h,e);else read_pose(car_coords,car_heading,h,e);if(present()&&valid(Pose{e.x,e.y,e.z,0}))e.seen=now;}}return verdict;},[&](uint8_t kind,const EntityPoolCut& c){return (kind==WorldPed?host_ped_pool:host_car_pool).unchanged(LLMPGuestRead,c);});
        if(world_damage_enabled()){
          static HostWorldHits host_world_hits;const auto host_state=client.story(now);const auto reports=client.take_world_hits();
          const uint32_t hit_ped=g.ped,hit_player=participation_player;
          const auto hit_local_ready=[&](){
            if(!(host_world_scope&host_world_peds)||!participation_ready||!guest_cleanup_ready||guest_interior!=0||!hit_ped||g.ped!=hit_ped||g.player!=hit_player||!g.loading.empty()||!menu.active()||menu.open()||g.menu||trainer_toggle||mini.open()||f3||minigame_active()||!environment_module_clear(modules)||scene_camera_observation().local_scene())return false;
            const auto at=Clock::now();const auto current=client.story(at);
            if(!client.connected(at)||client.story_transition_pending()||!client.identity()||current.id!=client.identity()||current.id!=host_state.id||current.epoch!=host_state.epoch||!current.epoch||current.active||current.seen==Clock::time_point{}||at<current.seen||at-current.seen>=std::chrono::seconds(3)||!environment_module_clear(client.modules(at)))return false;
            for(uint32_t hash:{exists,get_model,coords,uint32_t(IS_CHAR_IN_ANY_CAR),0x6A6B4F18u,0x05801768u,0x37C85316u,0x4B6C2256u,0x6045426Eu,0x62E319C6u,uint32_t(GET_PLAYER_CHAR),0x08274BA4u,0x12AE0E27u,0x30CD2F1Fu,0x028227F7u,0x2BC64736u,0x59EE3A11u,interior_scene,0x5DE43980u,0x4ECE1AD2u})if(!natives::Find(*g_c,hash))return false;
            if(N(0x62E319C6u,{})!=hit_player||!B(exists,{hit_ped})||!B(0x08274BA4u,{hit_player})||B(0x12AE0E27u,{hit_player})||B(0x6A6B4F18u,{hit_ped})||!B(0x30CD2F1Fu,{hit_player})||B(0x2BC64736u,{})||B(0x59EE3A11u,{})||B(interior_scene,{})||(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{})))return false;
            Wr32(Out(6),0xffffffffu);N(0x028227F7u,{hit_ped,Out(6)});if(OutVal(6)!=0)return false;
            Wr32(Out(6),0);N(GET_PLAYER_CHAR,{hit_player,Out(6)});return OutVal(6)==hit_ped&&B(exists,{hit_ped});
          };
          host_world_hits.tick(result==HostCut::Sent&&hit_local_ready(),client.identity(),host_state,reports,[&](const WorldHit& hit)->bool{
            if(!hit_local_ready())return false;
            const auto person=host_world.published_ped_proof(hit.entity,now);if(!person||!person->handle||person->model!=hit.model||person->handle==g.ped)return false;const uint32_t h=person->handle;
            // Every native read is bound to the same current published ped pool.
            auto same=[&](bool alive){const auto cut=host_ped_pool.memory_cut(LLMPGuestRead,g.ped);if(!cut.complete()||!cut.contains(h)||EntityPoolReader::identity(cut)!=person->pool||known_ped(h)||!B(exists,{h}))return false;
              Wr32(Out(5),0);N(get_model,{h,Out(5)});if(OutVal(5)!=hit.model||B(0x37C85316u,{h})||B(0x05801768u,{h})||B(IS_CHAR_IN_ANY_CAR,{h})||(alive&&B(0x6A6B4F18u,{h})))return false;return host_ped_pool.unchanged(LLMPGuestRead,cut);};
            const auto target_ready=[&](){if(!same(true))return false;
              for(int i=0;i<3;i++)Wr32(Out(i),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});const Pose target{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
              const float dx=target.x-person->pose.x,dy=target.y-person->pose.y,dz=target.z-person->pose.z;if(!valid(target)||dx*dx+dy*dy+dz*dz>9.f)return false;
              const auto at=Clock::now();const Remote* sender=nullptr;for(const auto& r:client.peers)if(r.id==hit.guest){if(sender)return false;sender=&r;}
              const auto* meta=client.world_entity(hit.guest);return sender&&meta&&remote_avatar_source_fresh(sender->goal,*meta,hit.guest,sender->seen,at)&&meta->health&&!(meta->state&remote_body_inactive)&&!sender->goal.car&&!sender->goal.seat&&!sender->goal.vehicle&&world_hit_in_reach(client.peers,hit.guest,target,at)&&same(true);};
            if(!target_ready())return false;
            auto health=[&]{Wr32(Out(5),0xffffffffu);N(0x4B6C2256u,{h,Out(5)});return OutVal(5);};
            const uint32_t before=health();if(!before||before>65535u||!hit_local_ready()||!target_ready())return false;
            N(0x6045426Eu,{h,uint32_t(hit.damage),1});if(!same(false))return false;
            const uint32_t after=health();const bool dead=B(0x6A6B4F18u,{h});return after<=65535u&&(dead||after<before)&&same(false);
          },[&](const WorldHit& h){client.answer_world_hit(h,now);});
        }
        static Clock::time_point host_world_notice{};static HostCut host_world_noted=HostCut::Idle;
        if(result!=host_world_noted||host_world_notice==Clock::time_point{}||now<host_world_notice||now-host_world_notice>=std::chrono::seconds(5)){
          host_world_notice=now;host_world_noted=result;const auto& st=host_world.stats();
          WarnF("LLMP: host world cut %s (pool %s); live peds=%u vehicles=%u; attempted peds=%u vehicles=%u radius=%.0f; sent seq=%u relay committed=%u confirmed=%d; left pool=%llu withdrawn=%llu renewed=%llu; guest receipts=%zu; passes=%u joined=%u left=%u outside contract=%u (people %u, vehicles %u)\n",
            host_cut_name(result),pool_failure_name(st.pool),st.live_peds,st.live_cars,st.peds,st.cars,double(st.radius),st.sent_seq,st.relay_committed,int(st.confirmed),
            (unsigned long long)st.left_pool,(unsigned long long)st.withdrawn,(unsigned long long)st.renewed,client.host_world_receipts(now).size(),st.rounds,st.joined,st.left,st.omitted,st.outside_peds,st.outside_cars);
          for(const auto& g:client.host_world_receipts(now))WarnF("LLMP: guest verified %u of %u eligible host records (cut %u)\n",unsigned(g.applied),unsigned(g.eligible),g.committed);
        }
      }
      const bool ambient_authorized=(scan_peds||scan_parked)&&!host_world_scope;
      if(!ambient_authorized){ambient_out.clear();client.forget_local_entities(WorldPed);client.forget_local_entities(WorldVehicle);traffic_observations.clear();last_ambient_scan={};}
      if(ambient_scan_due(ambient_authorized,last_ambient_scan,now)){
        last_ambient_scan=now;client.begin_world_scan();std::vector<WorldEntity> found;std::vector<uint32_t> scanned;
        if(scan_peds)for(int gx=-1;gx<=1;++gx)for(int gy=-1;gy<=1;++gy){
          const float cx=own.x+float(gx)*28.f,cy=own.y+float(gy)*28.f,cz=own.z;
          Wr32(Out(6),0);uint32_t candidate=0;
          if(B(0x0F4B0239,{Bits(cx),Bits(cy),Bits(cz),Bits(22.f),1,0,Out(6)}))candidate=OutVal(6);
          if(!candidate||candidate==g.ped||!B(exists,{candidate})||B(0x6A6B4F18u,{candidate})||B(IS_CHAR_IN_ANY_CAR,{candidate})||std::find(scanned.begin(),scanned.end(),candidate)!=scanned.end())continue;
          bool replica=false;for(const auto& a:avatars)if(a.ped==candidate)replica=true;
          if(ambient_peds.uses(candidate)||objective_visuals.uses_ped(candidate)||online_zombie_wave().owns(candidate))replica=true;
          if(replica)continue;
          for(int j=0;j<3;j++)Wr32(Out(j),0);N(coords,{candidate,Out(0),Out(1),Out(2)});
          const float px=Float(OutVal(0)),py=Float(OutVal(1)),pz=Float(OutVal(2));
          if(!ambient_overlap.covers(own,Pose{px,py,pz,0}))continue;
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
            if(!candidate||candidate==local_car||!B(car_exists,{candidate})||B(0x7A422E14,{candidate})||B(0x2AAB340A,{candidate})||parked_visuals.uses(candidate)||objective_visuals.uses_vehicle(candidate)||std::find(scanned_cars.begin(),scanned_cars.end(),candidate)!=scanned_cars.end())continue;
            bool replica=false;for(const auto& a:avatars)if(a.car==candidate)replica=true;
            if(replica)continue;
            const uint32_t model=get_car_model(candidate);if(!car_id(model))continue;
            auto traffic_source=[&]()->uint32_t{
              if(!moving_traffic||!civilian_traffic_model(model)||!natives::Find(*g_c,driver)||!natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))||!natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING))||!B(car_exists,{candidate}))return 0;
              Wr32(Out(6),0xffffffffu);N(driver,{candidate,Out(6)});const uint32_t ped=OutVal(6);
              if(!ped||ped==0xffffffffu||ped==g.ped||!B(exists,{ped})||B(0x6A6B4F18u,{ped})||B(0x05801768u,{ped})||B(0x37C85316u,{ped})||ped_car(ped)!=candidate)return 0;
              for(const auto& a:avatars)if(a.ped==ped)return 0;
              return ped;
            };
            const uint32_t traffic_driver=traffic_source();
            const uint32_t capacity=traffic_driver?raw_seats(candidate):0xffffffffu;
            const auto traffic_empty=[&](){return natives::Find(*g_c,0x1BDA0DA5u)&&all_passenger_seats_free(capacity,[&](uint32_t seat){return seat_free(candidate,seat);});};
            const bool is_moving=traffic_driver&&traffic_empty();
            if(moving_traffic){if(!is_moving){client.retire_local_entity(WorldVehicle,candidate,found);continue;}}else if(occupied_car(candidate))continue;
            const Pose pos=car_position(candidate);
            if(!ambient_overlap.covers(own,pos))continue;
            // Confirm the same real driver/model and complete supported seat
            // capacity again after the coordinate read, before publishing.
            if(is_moving){if(traffic_source()!=traffic_driver||raw_seats(candidate)!=capacity||!traffic_empty()||get_car_model(candidate)!=model){client.retire_local_entity(WorldVehicle,candidate,found);continue;}}
            else if(occupied_car(candidate)||get_car_model(candidate)!=model)continue;
            scanned_cars.push_back(candidate);
            WorldEntity e{};e.kind=WorldVehicle;e.op=WorldSpawn;e.model=model;
            e.x=pos.x;e.y=pos.y;e.z=pos.z;e.heading=pos.h;
            if(is_moving&&!traffic_observations.observe(candidate,traffic_driver,model,pos,now,e)){client.retire_local_entity(WorldVehicle,candidate,found);continue;}
            // Read only from a currently empty host-world parked car. A
            // lost native/identity suppresses optional appearance, not pose.
            if(!is_moving&&civilian_traffic_model(model)&&client.parked_appearance_capable(now)&&natives::Find(*g_c,driver)&&!occupied_car(candidate)){
              const auto appearance=parked_appearance_read(candidate);
              if(B(car_exists,{candidate})&&candidate!=local_car&&candidate!=CurrentCar()&&!parked_visuals.uses(candidate)&&!objective_visuals.uses_vehicle(candidate)&&
                !std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.car==candidate;})&&get_car_model(candidate)==model&&natives::Find(*g_c,driver)&&!occupied_car(candidate))
                if(add_parked_appearance(e,appearance))e.seen=now;
            }
            e.id=client.track_local_entity(WorldVehicle,candidate);e.owner=client.identity();
            client.remember_local_entity(WorldVehicle,candidate,e);if(e.id)found.push_back(e);
          }
        }
        auto gone=client.end_world_scan();found.insert(found.end(),gone.begin(),gone.end());ambient_out=std::move(found);
      }
      std::vector<WorldEntity> outgoing;for(const auto& e:ambient_out)if(e.op==WorldDespawn||ambient_overlap.covers(own,Pose{e.x,e.y,e.z,e.heading}))outgoing.push_back(e);if(self.model)outgoing.push_back(self);
      client.send_world(outgoing,now);
      // Actual dual-sided human seat readback, not a seat claim or a warp.
      const bool human_ready=online_allowed&&cars_ready&&natives::Find(*g_c,0x16DD2D00u)&&!llmp_community::requested();
      HumanTaxiWitness witness{};const auto scope=human_taxi_scope(modules,client.identity());const auto previous=client.human_previous(scope);
      if(human_ready&&scope.token){
        bool actual_taxi=false;
        if(scope.role==1&&taxi_handle&&CurrentCar()==taxi_handle&&B(car_exists,{taxi_handle})&&get_car_model(taxi_handle)==model_hash("taxi")){
          Wr32(Out(5),0);N(driver,{taxi_handle,Out(5)});actual_taxi=OutVal(5)==g.ped;
        }
        const auto other=scope.role==1?scope.passenger:scope.driver;
        for(size_t i=0;i<client.peers.size();++i){const auto& peer=client.peers[i];const auto& av=avatars[i];
          if(peer.id!=other||av.id!=other||!fresh_peer_visual(peer,now)||now-peer.seen>std::chrono::milliseconds(500))continue;
          if(scope.role==1&&actual_taxi&&seats.kind==8&&valid_driver_seat_map(seats)){
            if(peer.goal.car==8&&peer.goal.owner==client.identity()&&peer.goal.seat&&peer.goal.seat<=seats.count&&!av.car_retire.active&&!av.ped_retire.active&&av.ped&&av.ped!=g.ped&&av.model&&B(exists,{av.ped})&&seat_of(taxi_handle,av.ped)==peer.goal.seat){
              Wr32(Out(5),0);N(get_model,{av.ped,Out(5)});
              if(OutVal(5)==av.model&&driver_seat_available(seats,peer.goal.seat-1,true)){witness=scope;witness.phase=1;witness.seat=uint8_t(peer.goal.seat);witness.seat_map=seats.serial;witness.taxi_gen=client.taxi_generation();}
            }else if(previous.phase&&previous.seat_map==seats.serial&&previous.seat<=seats.count&&previous.seat&&peer.goal.car==0&&seat_free(taxi_handle,previous.seat-1)){
              Wr32(Out(5),0x7fc00000u);N(0x16DD2D00u,{taxi_handle,Out(5)});const float speed=Float(OutVal(5));
              if(std::isfinite(speed)&&speed>=0.f&&speed<=2.f){witness=previous;witness.phase=2;}
            }
          }else if(scope.role==2&&av.car&&B(car_exists,{av.car})&&get_car_model(av.car)==model_hash("taxi")&&driving(peer.goal)){
            const auto map=driver_seat_map(client.world_entity(peer.id),peer.goal,now);
            if(valid_driver_seat_map(map)&&map.kind==8){
              if(!av.car_retire.active&&!av.ped_retire.active&&local_car==av.car&&CurrentCar()==av.car&&own.car==8&&own.owner==peer.id&&own.seat&&seat_of(av.car,g.ped)==own.seat&&driver_seat_available(map,own.seat-1,true)){
                witness=scope;witness.phase=1;witness.seat=uint8_t(own.seat);witness.seat_map=map.serial;
              }else if(previous.phase&&previous.seat_map==map.serial&&!own.car&&!B(IS_CHAR_IN_ANY_CAR,{g.ped})){witness=previous;witness.phase=2;}
            }
          }
          break;
        }
      }
      client.send_human_taxi(human_ready,witness,now);
    }
    static auto last_wait=Clock::time_point{};
    if(menu.active()&&!client.connected(now)&&(last_wait==Clock::time_point{}||now-last_wait>=std::chrono::seconds(5))){last_wait=now;WarnF("LLMP: awaiting LAN server %s\n",menu.target().label().c_str());}
    const bool denied=client.passenger_denied(own,ride_since,now);
    if(denied){Pose p=own;p.x+=2.5f;p.z+=.2f;exit_car(g.ped,p);riding=0;}
    bool connected=client.connected(now);if(connected!=last_connected){WarnF("LLMP native: %s\n",connected?"server acknowledged":"server timed out");last_connected=connected;}
    bool peer_outdoors=false;
    if(participation_alive&&natives::Find(*g_c,0x028227F7u)&&natives::Find(*g_c,0x59EE3A11u)&&!B(0x59EE3A11u,{})){
      Wr32(Out(6),0xffffffffu);N(0x028227F7u,{g.ped,Out(6)});peer_outdoors=OutVal(6)==0;
    }
    const bool peer_hud=connected&&menu.active()&&peer_outdoors;
    // Peer position blips do not set a sprite. An unavailable optional
    // story/waypoint sprite native must not disable verified player positions.
    const bool peer_marker_natives=LLMPPeerRadarProofReady()&&natives::Find(*g_c,0x3E7D3074u)&&
      natives::Find(*g_c,0x3D91564Eu)&&natives::Find(*g_c,0x3ACC1794u)&&
      natives::Find(*g_c,0x1D8800E3u)&&natives::Find(*g_c,0x2ED90276u);
    if(LLMPAttachedRadarPilot()){if(!peer_hud)LLMPAttachedRadar().request_clear();}
    else if(peer_marker_natives)LLMPPeerRadar().tick(client.peers,peer_hud,now,LLMPPeerRadarCreate,
      [&](uint32_t h,const Pose& p){N(0x3D91564E,{h,Bits(p.x),Bits(p.y),Bits(p.z)});return LLMPPeerRadarReadback(h,p)==PeerMarkerProof::Owned;},
      LLMPPeerRadarRemove,LLMPPeerRadarExists,LLMPPeerRadarMatches);
    else LLMPPeerRadarClear();
    static PeerMapMarkers waypoint_marks;
    std::array<Remote,1> waypoint_peers{};const auto shared_waypoint=client.waypoint(now);
    if(shared_waypoint.present&&shared_waypoint.id!=client.identity()){waypoint_peers[0].id=shared_waypoint.id;waypoint_peers[0].goal=shared_waypoint.pose;waypoint_peers[0].seen=shared_waypoint.seen;}
    const bool waypoint_proof=blip_natives&&LLMPPeerRadarProofReady()&&natives::Find(*g_c,0x3E7D3074u)&&natives::Find(*g_c,0x3D91564Eu)&&natives::Find(*g_c,0x3ACC1794u)&&natives::Find(*g_c,0x6A90123Du)&&natives::Find(*g_c,0x1D8800E3u)&&natives::Find(*g_c,0x2ED90276u)&&natives::Find(*g_c,0x3BD729E9u);
    if(waypoint_proof){
      auto waypoint_exists=[&](uint32_t h){return h&&B(0x590A6FF4u,{h});};
      auto waypoint_read=[&](uint32_t h){WaypointMarkerRead r{};r.exists=waypoint_exists(h);if(!r.exists)return r;r.type=N(0x6A9E5CE5u,{h});r.display=N(0x1B731C3Fu,{h});Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{h,Out(5)});r.colour=int(OutVal(5));for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);N(0x4C1E75DBu,{h,Out(0)});r.pose={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};return r;};
      auto waypoint_matches=[&](uint32_t h,Pose p){return waypoint_witness.matches(h,p,waypoint_read(h));};
      auto waypoint_remove=[&](uint32_t h){auto r=waypoint_read(h);if(!r.exists)return waypoint_witness.gone(h,false);if(!waypoint_witness.may_remove(h,r))return false;N(0x7BBF3625u,{h});return waypoint_witness.gone(h,waypoint_exists(h));};
      waypoint_marks.tick(waypoint_peers,connected&&menu.active()&&module_gps_allowed,now,
        [&](const Pose& p)->uint32_t{const uint32_t local_marker=N(0x3BD729E9u,{8});Wr32(Out(0),0);N(0x3E7D3074u,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});const uint32_t h=OutVal(0);if(!h||waypoint_witness.has(h))return 0;if(h==local_marker||LLMPPeerRadarTracks(h)){waypoint_witness.record(h,p,{});return h;}
          if(waypoint_witness.record(h,p,waypoint_read(h))){N(0x3ACC1794u,{h,2});if(waypoint_witness.raw(h,waypoint_read(h)))N(0x6A90123Du,{h,8});if(waypoint_witness.raw(h,waypoint_read(h)))N(0x1D8800E3u,{h,uint32_t(waypoint_marker_colour)});if(waypoint_witness.raw(h,waypoint_read(h)))N(0x2ED90276u,{h,0});}return h;},
        [&](uint32_t h,const Pose& p){N(0x3D91564Eu,{h,Bits(p.x),Bits(p.y),Bits(p.z)});return waypoint_witness.moved(h,p,waypoint_read(h));},waypoint_remove,waypoint_exists,waypoint_matches);
    }else waypoint_marks.request_clear();
    static MissionCoordinateMarkers mission_route_marks,objective_marks,coordinate_marks;
    const bool story_marker_proof=blip_natives&&coordinate_read_natives&&natives::Find(*g_c,0x6A9E5CE5u)&&natives::Find(*g_c,0x59B425DAu);
    auto create_story_marker=[&](const Pose& p)->MissionMarkerHandle{
      Wr32(Out(0),0);N(0x3E7D3074,{Bits(p.x),Bits(p.y),Bits(p.z),Out(0)});const uint32_t h=OutVal(0);
      if(!h||!B(0x590A6FF4u,{h}))return {};
      const uint32_t type=N(0x6A9E5CE5u,{h});if(!type||type==0xffffffffu)return {};
      N(0x3ACC1794,{h,2});N(0x1D8800E3,{h,4});N(0x2ED90276,{h,0}); // colour 4 = story marker proof
      // Ours since this call: prove it before keeping it, else remove it now.
      Pose at{};uint32_t display=0;Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{h,Out(5)});
      if(N(0x6A9E5CE5u,{h})!=type||OutVal(5)!=4||read_coordinate(h,at,display)!=CoordinateVisibility::Visible||display!=2||!near_coordinate(at,p)){N(0x7BBF3625,{h});return {};}
      return {h,type};
    };
    auto owns_story_marker=[&](uint32_t h,const Pose& expected,uint32_t type){
      if(!h||!type||!B(0x590A6FF4u,{h})||N(0x6A9E5CE5u,{h})!=type)return false;
      Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{h,Out(5)});if(OutVal(5)!=4)return false;
      Pose p{};uint32_t display=0;return read_coordinate(h,p,display)==CoordinateVisibility::Visible&&display==2&&near_coordinate(p,expected);
    };
    auto update_story_marker=[&](uint32_t h,const Pose& p){N(0x3D91564E,{h,Bits(p.x),Bits(p.y),Bits(p.z)});};
    auto remove_story_marker=[&](uint32_t h){N(0x7BBF3625,{h});};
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
    auto ped_identity=[&](const Avatar& a){if(!a.ped||a.ped==g.ped)return ReplicaIdentity::Gone;if(!a.id||!a.model||!natives::Find(*g_c,exists)||!natives::Find(*g_c,get_model)||!natives::Find(*g_c,0x37C85316u))return ReplicaIdentity::Unknown;if(!B(exists,{a.ped}))return ReplicaIdentity::Gone;Wr32(Out(5),0);N(get_model,{a.ped,Out(5)});const auto model=OutVal(5);if(!model)return ReplicaIdentity::Unknown;if(model!=a.model||B(0x37C85316u,{a.ped}))return ReplicaIdentity::Gone;return ReplicaIdentity::Owned;};
    auto car_identity=[&](const Avatar& a){if(!a.car)return ReplicaIdentity::Gone;if(!car_natives||!a.id||!car_hash(a.car_kind)||!natives::Find(*g_c,car_exists)||!natives::Find(*g_c,car_model))return ReplicaIdentity::Unknown;if(!B(car_exists,{a.car}))return ReplicaIdentity::Gone;const auto model=get_car_model(a.car);if(!model)return ReplicaIdentity::Unknown;return model==car_hash(a.car_kind)?ReplicaIdentity::Owned:ReplicaIdentity::Gone;};
    auto ours=[&](const Avatar& a){return !a.ped_retire.active&&!a.car_retire.active&&ped_identity(a)==ReplicaIdentity::Owned;};
    auto car_ours=[&](const Avatar& a){return !a.ped_retire.active&&!a.car_retire.active&&car_identity(a)==ReplicaIdentity::Owned;};
    auto release_car=[&](Avatar& a){
      const bool done=a.car_retire.tick(a.car!=0,[&](){return car_identity(a);},[&](){
        if(seat_intents.car_pending(a.car,now))return ReplicaRetireAction::Wait;
        const bool in=B(IS_CHAR_IN_ANY_CAR,{g.ped});const auto local_actual=in?ped_car(g.ped):0;
        const bool local_inside=in&&(!local_actual||local_actual==a.car);
        return a.car_borrowed||!a.car_serial||local_inside||occupied_car(a.car)?ReplicaRetireAction::Relinquish:ReplicaRetireAction::Delete;
      },[&](){Wr32(Out(4),a.car);N(delete_car,{Out(4)});},[&](){N(car_freeze,{a.car,0});N(car_collision,{a.car,1});N(SET_CAR_CAN_BE_DAMAGED,{a.car,1});if(a.car_borrowed&&natives::Find(*g_c,0x20C76FD1u)){Wr32(Out(4),a.car);N(0x20C76FD1u,{Out(4)});}});
      if(done){a.car_birth.clear();a.car_borrowed=false;a.car=0;a.car_kind=0;a.car_serial=0;a.mount.reset();a.car_retire.reset();}return done;
    };
    auto attached_witness=[&](AttachedRadarTarget target){
      if(!target.valid())return false;
      if(target.coordinate){
        return peer_hud&&std::any_of(client.peers.begin(),client.peers.end(),[&](const auto& peer){
          return peer.id==target.peer&&fresh_peer_visual(peer,now)&&peer_marker_matches(target.point,peer.goal,6);
        });
      }
      if(target.ped==g.ped)return false;
      for(const auto& a:avatars)if(a.id==target.peer&&a.ped==target.ped&&ours(a)&&a.ped_birth.held()){
        // Radar never clears or renews the LAN coverage witness. Sample a
        // copy against the current read-only cut and actual avatar position.
        auto birth=a.ped_birth;const auto& cut=peer_ped_cut();
        if(!birth.member(target.peer,target.ped,a.model,0,cut,now)||!avatar_ped_pool.unchanged(LLMPGuestRead,cut))return false;
        const auto actual=avatar_read_pose(target.ped);
        return avatar_ped_pool.unchanged(LLMPGuestRead,cut)&&birth.observe(target.peer,target.ped,a.model,0,cut,actual,a.current,now);
      }
      return false;
    };
    auto attached_known=[&](uint32_t h){
      if(!h)return false;
      if(LLMPPeerRadarTypes().contains(h)||waypoint_witness.has(h)||mission_route_marks.tracks(h)||objective_marks.tracks(h)||coordinate_marks.tracks(h)||online_race_marker().tracks(h))return true;
      if(std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.blip==h;}))return true;
      return natives::Find(*g_c,0x3BD729E9u)&&N(0x3BD729E9u,{8})==h;
    };
    auto retire_attached=[&](Avatar& a){if(LLMPAttachedRadarPilot()&&LLMPAttachedRadarReady())
      LLMPAttachedRadar().clear_body(size_t(&a-avatars.data()),{a.id,a.ped},attached_witness,LLMPAttachedRadarRead,LLMPAttachedRadarRemove,LLMPAttachedRadarBirthCut,attached_known);};
    auto remove_blip=[&](Avatar& a){if(a.blip){if(blip_natives)N(0x7BBF3625,{a.blip});a.blip=0;}};
    auto remove=[&](Avatar& a){retire_attached(a);a.ped_retire.active=true;remove_blip(a);if(!release_car(a))return false;
      const bool done=a.ped_retire.tick(a.ped!=0,[&](){return ped_identity(a);},[&](){return !natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))||B(IS_CHAR_IN_ANY_CAR,{a.ped})||seat_intents.ped_pending(a.ped,now)||host_car_grants.boarding_retirement_pending(a.ped,now)?ReplicaRetireAction::Wait:ReplicaRetireAction::Delete;},[&](){Wr32(Out(4),a.ped);N(erase,{Out(4)});},[](){});
      if(done){a={};}
      return done;};
    const auto appearance_scope=client.story(now);
    const bool appearance_active=avatar_models.begin(connected&&menu.active()?client.identity():0,appearance_scope.id,appearance_scope.epoch,
      [&](uint32_t hash){N(MARK_MODEL_AS_NO_LONGER_NEEDED,{hash});});
    const bool appearance_natives=natives::Find(*g_c,0x37C85316u)&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR));
    auto avatar_position=[&](uint32_t h){for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};};
    auto avatar_model=[&](uint32_t h){Wr32(Out(5),0);N(get_model,{h,Out(5)});return OutVal(5);};
    auto avatar_known=[&](uint32_t h){return std::any_of(avatars.begin(),avatars.end(),[&](const auto& other){return h&&other.ped==h;})||ambient_peds.uses(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h);};
    auto avatar_human=[&](uint32_t h){return B(0x37C85316u,{h});};
    auto avatar_foot=[&](uint32_t h){return !B(IS_CHAR_IN_ANY_CAR,{h});};
    auto avatar_erase=[&](uint32_t h){Wr32(Out(4),h);N(erase,{Out(4)});};
    const auto vehicle_here=[&](uint32_t hash){return hash&&B(IS_MODEL_IN_CDIMAGE,{hash})&&(car_id(hash)<=car_models.size()||(natives::Find(*g_c,0x6EA92FD5u)&&B(0x6EA92FD5u,{hash})));};
    for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
      if(a.ped_retire.active&&!remove(a))continue;
      if(a.car_retire.active){if(!release_car(a))continue;if(a.ped&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&B(IS_CHAR_IN_ANY_CAR,{a.ped})&&!remove(a))continue;}
      const auto* meta=client.world_entity(r.id);
      if(!meta||meta->kind!=WorldPlayer||meta->op==WorldDespawn){remove(a);continue;}
      const uint32_t remote_model=mac_ordinary_avatar_model(meta->model,[&](uint32_t h){return B(IS_MODEL_IN_CDIMAGE,{h})&&B(is_ped,{h});});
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
        if(a.ped&&!a.car_retire.active&&!a.ped_retire.active&&ped_identity(a)==ReplicaIdentity::Owned&&ped_car(a.ped)==a.car&&a.car){
          if(a.leaving==Clock::time_point{}){a.leaving=now;if(a.track.speed()<3.f&&natives::Find(*g_c,0x1114089Du))N(0x1114089Du,{a.ped});else exit_car(a.ped,a.current);}
          else if(now-a.leaving>std::chrono::milliseconds(1500)){a.leaving=now;exit_car(a.ped,a.current);}
          if(ped_car(a.ped)==a.car)continue;
        }
        a.leaving={};
        if(!release_car(a))continue;
        if(a.ped&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&B(IS_CHAR_IN_ANY_CAR,{a.ped})&&!remove(a))continue;
      }
      if(a.car&&driver_replica_serial(r.goal,remote_seats))a.car_serial=driver_replica_serial(r.goal,remote_seats);
      const bool replacing=a.ped&&a.model!=remote_model;
      auto replace_ready=[&](){return replacing&&appearance_active&&appearance_natives&&a.id==r.id&&ours(a)&&!avatar_human(a.ped)&&!a.car&&avatar_foot(a.ped)&&!host_car_grants.boarding_retirement_pending(a.ped,now)&&
        remote_avatar_replace_safe(r.goal,*meta,r.id,r.seen,now,true,true,true,avatar_position(a.ped),a.current,a.applied);};
      const bool appearance_fresh=remote_model&&appearance_active&&appearance_natives&&remote_avatar_source_fresh(r.goal,*meta,r.id,r.seen,now);
      if(appearance_fresh&&(!a.ped||replace_ready())&&B(IS_MODEL_IN_CDIMAGE,{remote_model})&&B(is_ped,{remote_model})&&avatar_models.request_allowed(i,r.id,remote_model,now)&&
        avatar_models.need(i,remote_model,[&](uint32_t hash){N(REQUEST_MODEL,{hash});})&&B(HAS_MODEL_LOADED,{remote_model})&&avatar_models.may_attempt(i,r.id,remote_model,now)){
        auto candidate=[&](uint32_t h){return remote_avatar_candidate(h,g.ped,remote_model,r.goal,[&](uint32_t q){return B(exists,{q});},avatar_model,avatar_known,avatar_human,avatar_foot,avatar_position);};
        EntityPoolCut avatar_before;
        uint32_t ped=create_remote_avatar(replacing,
          [&](){avatar_before=avatar_ped_cut();Wr32(Out(4),0);N(create,{4,remote_model,Bits(r.goal.x),Bits(r.goal.y),Bits(r.goal.z),Out(4),replica_register_with_gta_network});return OutVal(4);},candidate,
          [&](){if(!replace_ready())return false;const uint32_t old=a.ped;retire_attached(a);a.ped_retire.active=a.ped_retire.issued=true;avatar_erase(old);if(B(exists,{old}))return false;remove_blip(a);return true;},avatar_erase);
        avatar_models.done(i);
        if(ped){
          // This is a newly proved ordinary local ped, not the sender's
          // player-slot/protagonist. Use pinned native component defaults and
          // explicit visibility only when the handler exists; no renderer
          // feature is inferred from this allocation or these void setters.
          if(natives::Find(*g_c,0x4FB30DB6u))N(0x4FB30DB6u,{ped});
          if(natives::Find(*g_c,0x04CF0105u))N(0x04CF0105u,{ped,1});
          a={};a.id=r.id;a.ped=ped;a.current=r.goal;a.applied=now;a.model=remote_model;a.screen_probe.allocated(now);
          const auto avatar_after=avatar_ped_cut();const auto avatar_at=avatar_read_pose(ped);
          if(B(exists,{ped})&&avatar_read_model(ped)==remote_model&&avatar_ped_pool.unchanged(LLMPGuestRead,avatar_after))a.ped_birth.birth(r.id,ped,remote_model,0,avatar_before,avatar_after,avatar_at,r.goal,now);
          N(block,{ped,1});N(freeze,{ped,0});N(collision,{ped,1});N(SET_CHAR_INVINCIBLE,{ped,1});
          WarnF("LLMP: local-only remote avatar allocated (source=%08X visual=%08X fallback=%u; drawing unverified)\n",meta->model,remote_model,unsigned(meta->model!=remote_model));}
      }
      if(!a.ped||!ours(a))continue;
      if(a.id==r.id&&fresh_peer_visual(r,now)&&a.screen_probe.due(now)){
        const bool pose_near=peer_tag_position(r,a.id,avatar_position(a.ped),now);
        const char* screen=natives::Find(*g_c,0x59471B11u)?(B(0x59471B11u,{a.ped})?"yes":"no"):"unavailable";
        WarnF("LLMP: remote avatar screen observation (visual=%08X pose-near=%u on-screen=%s; drawing unverified)\n",a.model,unsigned(pose_near),screen);
      }
      if(!r.goal.seat||!cars_ready)
        a.seat_hold.set(false,[&](bool hold){N(freeze,{a.ped,uint32_t(hold)});});
      float dt=std::chrono::duration<float>(now-a.applied).count();a.applied=now;
      (void)dt;a.current=a.track.step(a.current,r.goal,r.seen,now);
      const bool foot_state_readable=natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR));
      const bool in_replica_car=foot_state_readable&&B(IS_CHAR_IN_ANY_CAR,{a.ped});
      auto observe_body_ready=[&](){
        const bool readable=natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&natives::Find(*g_c,0x3E251ADEu)&&natives::Find(*g_c,0x6A6B4F18u)&&ours(a);
        const bool standing=readable&&!B(IS_CHAR_IN_ANY_CAR,{a.ped})&&!B(0x3E251ADEu,{a.ped})&&!B(0x6A6B4F18u,{a.ped})&&
          (!natives::Find(*g_c,0x4A906237u)||!B(0x4A906237u,{a.ped}));
        return a.motion.body_ready(readable,standing,now)&&ours(a);
      };
      const bool body_ready=observe_body_ready();
      const bool foot_natives=foot_state_readable&&natives::Find(*g_c,0x19591255u)&&natives::Find(*g_c,0x4AB470F3u);
      if(r.goal.car&&(!cars_ready||(driving(r.goal)&&!a.car&&!vehicle_here(car_hash(r.goal.car))))){
        if(body_ready&&foot_natives&&a.motion.due(RemoteMotion::Idle,now))N(0x4AB470F3,{a.ped});
        if(body_ready&&foot_natives&&ours(a)&&remote_transform_due(a.current,r.seen,now,a.last_task)){
          N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(heading,{a.ped,Bits(a.current.h)});a.last_task=now;
        }
        continue;
      }
      if(!r.goal.car&&host_car_grants.boarding(r.id,now))continue; // climbing into a granted car
      if(!r.goal.car){
        if(in_replica_car){if(cars_ready)exit_car(a.ped,a.current);a.motion.reset();continue;}
        if(!body_ready)continue;
        const bool current_body=remote_body_fresh(r.goal,*meta,r.id,r.seen,now)&&!(meta->state&remote_body_inactive);
        bool weapon_matches=false;
        if(current_body&&ours(a)&&natives::Find(*g_c,0x5AB8289Fu)){
          auto equipped=[&](){Wr32(Out(5),0xffffffffu);N(0x5AB8289Fu,{a.ped,Out(5)});return OutVal(5);};
          uint32_t observed=equipped();
          if(observed!=0xffffffffu&&meta->animation!=0xffffffffu&&meta->animation!=a.weapon){
            if(observed==meta->animation)a.weapon=meta->animation;
            else if(observe_body_ready()&&natives::Find(*g_c,0x6BA520F0u)&&(!meta->animation||
              (natives::Find(*g_c,0x03E90416u)&&natives::Find(*g_c,0x6CF44DD6u)))){
              N(0x6BA520F0,{a.ped});if(meta->animation){N(0x03E90416,{a.ped,meta->animation,9999,0});
              N(0x6CF44DD6,{a.ped,meta->animation,1});}a.weapon=meta->animation; // one attempt per changed advertisement
              observed=ours(a)?equipped():0xffffffffu;
            }
          }
          weapon_matches=meta->animation&&observed!=0xffffffffu&&observed==meta->animation;
        }
        if(!observe_body_ready())continue; // a readback/equip can coincide with a new body transition
        if(foot_natives&&ours(a)){
          const auto plan=remote_motion_plan(r.goal,*meta,r.seen,now,weapon_matches&&natives::Find(*g_c,0x0AA202B0u),r.id);
          dispatch_remote_foot(plan,a.current,now,a.motion,a.last_task,
            [&](Pose p,uint32_t mode,uint32_t duration){N(0x19591255,{a.ped,Bits(p.x),Bits(p.y),Bits(p.z),mode,duration});},
            [&](Pose p,uint32_t duration){N(0x0AA202B0,{a.ped,Bits(p.x),Bits(p.y),Bits(p.z),duration});},
            [&](){N(0x4AB470F3,{a.ped});},
            [&](){for(int j=0;j<3;j++)Wr32(Out(j),0x7fc00000u);N(coords,{a.ped,Out(0),Out(1),Out(2)});return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};},
            [&](float h){N(heading,{a.ped,Bits(h)});},
            [&](Pose p){N(move,{a.ped,Bits(p.x),Bits(p.y),Bits(p.z)});});
        }
        if(weapon_matches&&ours(a)&&(meta->state&8)){const float rad=a.current.h*3.14159265f/180.f;N(0x25BB7D67,{a.ped,Bits(a.current.x+std::sin(rad)*12.f),Bits(a.current.y+std::cos(rad)*12.f),Bits(a.current.z)});}
        if(ours(a))a.body_health.observe(r.goal,*meta,r.id,r.seen,now,[&](uint16_t health){N(0x575E2880,{a.ped,health});});
      }
      if(r.goal.car){
        if(in_replica_car)a.motion.reset();
        else if(body_ready&&foot_natives){
          if(a.motion.due(RemoteMotion::Idle,now))N(0x4AB470F3,{a.ped});
          // Until the seat is really taken (model streaming, failed creation or
          // mount, no such seat) the body follows the rider, never the kerb.
          if(ours(a)&&remote_transform_due(a.current,r.seen,now,a.last_task)){
            N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(heading,{a.ped,Bits(a.current.h)});a.last_task=now;
          }
        }
      }
      if(cars_ready&&driving(r.goal)&&fresh_remote_driver(r,a.id,r.goal.car,now)){
        // CREATE_CAR is unverified on this Mac runtime (the ambient path
        // faulted inside the same native). The old driver allocator also
        // wrote and retained handles after failed birth proof. Do not request
        // or allocate a new car here until a separately verified allocator
        // can establish birth, scene, capacity and current session authority.
        // Existing witnessed host-grant handover and the foot-follow fallback
        // are independent paths; neither requires a new CREATE_CAR here.
        if(!a.car&&!host_car_grants.holds(r.id)){
          static bool warned=false;if(!warned){warned=true;WarnF("LLMP: Mac remote driver new vehicle allocation blocked: native allocator not verified; following player pose\n");}
        }
        if(car_ours(a)&&ours(a)){
          // A native that leaves the output untouched is not a foreign
          // driver, nor an empty seat. A seated ped with an unread current
          // car must likewise not be warped or relinquished.
          if(!natives::Find(*g_c,driver)||!natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))||!natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING)))continue;
          const bool seated=B(IS_CHAR_IN_ANY_CAR,{a.ped});uint32_t current=0;
          if(seated){Wr32(Out(6),0xffffffffu);N(GET_CAR_CHAR_IS_USING,{a.ped,Out(6)});current=OutVal(6);if(!current||current==0xffffffffu||!B(car_exists,{current}))continue;}
          const auto read_driver=[&](){Wr32(Out(5),0xffffffffu);N(driver,{a.car,Out(5)});return OutVal(5);};
          const uint32_t occupant=read_driver();if(occupant==0xffffffffu||!car_ours(a)||!ours(a)||!fresh_remote_driver(r,a.id,a.car_kind,now))continue;
          if(occupant&&occupant!=a.ped){if(read_driver()!=occupant||!car_ours(a)||!ours(a))continue;if(release_car(a)&&B(IS_CHAR_IN_ANY_CAR,{a.ped}))remove(a);continue;}
          bool tracked_passenger=false;
          if(current&&seat_of(current,a.ped)){
            if(current==local_car&&driving(own)&&B(car_exists,{current})){Wr32(Out(5),0);N(driver,{current,Out(5)});tracked_passenger=OutVal(5)==g.ped;}
            for(const auto& d:avatars)if(d.car==current&&car_ours(d))tracked_passenger=true;
          }
          if(read_driver()!=occupant||!car_ours(a)||!ours(a)||!fresh_remote_driver(r,a.id,a.car_kind,now))continue;
          const auto action=a.mount.action(true,a.car,a.ped,current,occupant,tracked_passenger,now);
          if(action==DriverMountAction::ExitTrackedPassenger)exit_car(a.ped,a.current);
          else if(action==DriverMountAction::Mount){seat_intents.mark(a.car,a.ped,now);N(freeze,{a.ped,0});N(WARP_CHAR_INTO_CAR,{a.ped,a.car});}
          // Do not move an empty or differently occupied replica. Verify the
          // real driver native again next frame after the bounded warp retry.
          if(current==a.car&&occupant==a.ped){N(car_move,{a.car,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(SET_CAR_HEADING,{a.car,Bits(a.current.h)});}
          continue;
        }
      }
    }
    if(LLMPAttachedRadarPilot()&&LLMPAttachedRadarReady()){
      static bool birth_warning=false;if(!LLMPAttachedRadarBirthCut().valid()&&!birth_warning){WarnF("LLMP: attached radar unavailable: native blip birth observer unverified; no marker allocation\n");birth_warning=true;}
      // A marker attached to an already witnessed nearby replica follows its
      // actual transform (including vehicle occupants). Far/streaming peers
      // instead get one paced replace-only coordinate mark, never both.
      for(size_t slot=0;slot<avatars.size();++slot){auto& a=avatars[slot];const auto& r=client.peers[slot];AttachedRadarTarget target{};
        if(peer_hud&&LLMPAttachedRadarReady(false)&&fresh_peer_visual(r,now)&&r.id==a.id&&ours(a)&&peer_tag_position(r,a.id,avatar_read_pose(a.ped),now)&&attached_witness({r.id,a.ped}))
          target={r.id,a.ped};
        else if(peer_hud&&LLMPAttachedRadarReady(true)&&fresh_peer_visual(r,now))target={r.id,0,true,r.goal};
        LLMPAttachedRadar().tick(slot,target,now,attached_witness,LLMPAttachedRadarCreate,LLMPAttachedRadarRead,
          [](uint32_t h,auto check){LLMPAttachedRadarStyle(h,check);},LLMPAttachedRadarRemove,LLMPAttachedRadarBirthCut,attached_known);
      }
    }
    unsigned peer_tags_submitted=0;
    if(peer_hud&&tag_native&&draw_ready){
      for(size_t slot=0;slot<avatars.size();++slot){const auto& a=avatars[slot];const auto& r=client.peers[slot];
        if(!ours(a)||!fresh_peer_visual(r,now)||r.id!=a.id)continue;
        for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);
        N(coords,{a.ped,Out(0),Out(1),Out(2)});
        const float px=Float(OutVal(0)),py=Float(OutVal(1)),pz=Float(OutVal(2));
        if(!peer_tag_position(r,a.id,{px,py,pz,0},now))continue;
        float sx=0,sy=0;
        if(!LLMPPeerTagProject({px,py,pz,0},sx,sy))continue;
        const auto label=peer_tag_label(r,slot,now);if(label.empty()||!valid_nickname(label)||g_line>=kLinesPerBank)continue;
        const float label_width=std::clamp(.015f+float(label.size())*.0065f,.09f,.19f);
        const float left=std::clamp(sx-label_width/2,.01f,.99f-label_width),top=std::clamp(sy-.064f,.02f,.91f);
        Rect(left,top,label_width,.027f,22,23,25,220);
        Rect(left,top,.003f,.027f,250,189,64,255);
        Text(left+.008f,top+.004f,label,.235f,245,249,255);
        ++peer_tags_submitted;
      }
    }
    static auto peer_hud_report=Clock::time_point{};
    if(peer_hud_report==Clock::time_point{}||now-peer_hud_report>=std::chrono::seconds(10)){
      peer_hud_report=now;unsigned fresh=0,owned=0,named=0;
      for(size_t slot=0;slot<avatars.size();++slot){const auto& r=client.peers[slot];const auto& a=avatars[slot];
        if(!fresh_peer_visual(r,now))continue;
        ++fresh;
        if(!fresh_peer_name(r,now).empty())++named;
        if(a.id==r.id&&ours(a))++owned;
      }
      WarnF("LLMP peer HUD: session=%u outdoor=%u marker-natives=%u viewport-natives=%u fresh=%u owned=%u named=%u marker-witnesses=%zu tag-submissions=%u (drawing unverified)\n",
        unsigned(connected&&menu.active()),unsigned(peer_outdoors),unsigned(LLMPAttachedRadarPilot()?LLMPAttachedRadarReady():peer_marker_natives),unsigned(tag_native&&draw_ready),
        fresh,owned,named,LLMPAttachedRadarPilot()?LLMPAttachedRadar().held():LLMPPeerRadarTypes().size(),peer_tags_submitted);
    }
    const auto current_ped_model=[&](uint32_t h,uint32_t model){if(!h||h==g.ped||!B(exists,{h})||!natives::Find(*g_c,0x37C85316u)||B(0x37C85316u,{h}))return false;Wr32(Out(5),0);N(get_model,{h,Out(5)});return OutVal(5)==model;};
    // The local handle/model pair alone is not an allocation witness: GTA
    // may reuse it for another same-model entity after streaming or reload.
    // Use the last locally commanded pose and independent replica exclusions
    // before every new visual/combat mutation. An unreadable pose is not zero.
    auto actor_ped_identity=[&](uint32_t h,uint32_t model,Pose expected,bool known){
      if(!known||!natives::Find(*g_c,coords)||!natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))||
         !current_ped_model(h,model)||ambient_peds.uses(h)||online_zombie_wave().owns(h)||
         std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.ped==h;}))return false;
      for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});
      return mission_replica_position_matches(expected,{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0})&&current_ped_model(h,model);
    };
    // CurrentCar() prezeros its result for the ordinary trainer. For an
    // objective mutation, a seated local player with no reliable car
    // readback is not proof that this replica is foreign to that player.
    auto actor_car_namespace_clear=[&](uint32_t h){
      if(!h||h==local_car||!natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))||!natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING))||
         parked_visuals.uses(h)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.car==h;}))return false;
      if(B(IS_CHAR_IN_ANY_CAR,{g.ped})){
        Wr32(Out(5),0xffffffffu);N(GET_CAR_CHAR_IS_USING,{g.ped,Out(5)});const uint32_t current=OutVal(5);
        if(!current||current==0xffffffffu||current==h)return false;
      }
      return true;
    };
    auto actor_car_identity=[&](uint32_t h,uint32_t model,Pose expected,bool known){
      if(!known||!car_natives||!natives::Find(*g_c,car_coords)||!natives::Find(*g_c,car_exists)||!natives::Find(*g_c,car_model)||
         !actor_car_namespace_clear(h)||!B(car_exists,{h})||get_car_model(h)!=model)return false;
      for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);N(car_coords,{h,Out(0),Out(1),Out(2)});
      return mission_replica_position_matches(expected,{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0})&&actor_car_namespace_clear(h)&&B(car_exists,{h})&&get_car_model(h)==model;
    };
    auto actor_car_occupancy=[&](uint32_t h){
      if(!natives::Find(*g_c,car_exists)||!natives::Find(*g_c,driver)||!natives::Find(*g_c,0x554014F1u)||!natives::Find(*g_c,0x1BDA0DA5u)||!B(car_exists,{h}))return AmbientVehicleOccupancy::Unknown;
      Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});const auto occupant=OutVal(6);const auto capacity=raw_seats(h);
      if(occupant==0xffffffffu||capacity>8u)return AmbientVehicleOccupancy::Unknown;
      return !occupant&&all_passenger_seats_free(capacity,[&](uint32_t seat){return seat_free(h,seat);})?AmbientVehicleOccupancy::Empty:AmbientVehicleOccupancy::Occupied;
    };
    auto actor_usable=[&](uint8_t kind,uint32_t h,uint32_t model,Pose expected,bool known){
      if(kind==ActorPed){
        if(!actor_ped_identity(h,model,expected,known))return MissionActorContinuity::Unproven;
        return B(IS_CHAR_IN_ANY_CAR,{h})?MissionActorContinuity::Blocked:MissionActorContinuity::Ready;
      }
      if(!actor_car_identity(h,model,expected,known))return MissionActorContinuity::Unproven;
      const auto occupancy=actor_car_occupancy(h);
      if(occupancy==AmbientVehicleOccupancy::Unknown||!actor_car_identity(h,model,expected,known))return MissionActorContinuity::Unproven;
      return !cars_ready||occupancy==AmbientVehicleOccupancy::Occupied?MissionActorContinuity::Blocked:MissionActorContinuity::Ready;
    };
    const bool combat_guest=combat_participation_ready&&objective_guest&&mission_combat_enabled()&&guest_mission_gate().confirmed_guest()&&!B(IS_CHAR_IN_ANY_CAR,{g.ped})&&
      natives::Find(*g_c,0x1DD624A0u)&&natives::Find(*g_c,0x0AB9317Bu)&&natives::Find(*g_c,0x440D0A91u)&&natives::Find(*g_c,0x6A6B4F18u);
    auto combat_snapshot=objective_snapshot;if(!combat_guest)for(auto& actor:combat_snapshot.actors)actor.flags&=uint8_t(~ActorCombat);
    // Preserve the full marker snapshot, but do not schedule unsupported vehicle allocations.
    std::erase_if(combat_snapshot.actors,[](const MissionActor& actor){return actor.kind!=ActorPed;});
    if(guest_cleanup_ready)objective_visuals.tick(objective_guest,combat_snapshot,own,now,
      [&](const MissionActor& a,bool& requested,bool& invalid)->uint32_t{
        // The Mac CREATE_CAR allocator faulted in the native. Mission opt-ins must not bypass that gate.
        if(a.kind!=ActorPed)return 0;
        if(!B(IS_MODEL_IN_CDIMAGE,{a.model})||!B(is_ped,{a.model}))return 0;
        N(REQUEST_MODEL,{a.model});requested=true;if(!B(HAS_MODEL_LOADED,{a.model}))return 0;
        Wr32(Out(4),0);
        N(create,{4,a.model,Bits(a.pose.x),Bits(a.pose.y),Bits(a.pose.z),Out(4),replica_register_with_gta_network});const uint32_t h=OutVal(4);
        if(h&&(objective_visuals.uses_ped(h)||actor_usable(ActorPed,h,a.model,a.pose,true)!=MissionActorContinuity::Ready)){invalid=true;return h;}
        if(!h)return 0;
        N(block,{h,1});N(freeze,{h,1});N(collision,{h,0});N(SET_CHAR_INVINCIBLE,{h,1});
        if(combat_guest&&(a.flags&ActorCombat)){N(0x575E2880u,{h,1000});N(0x440D0A91u,{h,1});N(0x0AB9317Bu,{h});N(collision,{h,1});N(SET_CHAR_INVINCIBLE,{h,0});}
        return h;
      },
      actor_usable,
      [&](uint32_t h,const MissionActor& a){if(a.kind==ActorPed){N(move,{h,Bits(a.pose.x),Bits(a.pose.y),Bits(a.pose.z)});
          if(actor_usable(ActorPed,h,a.model,a.pose,true)==MissionActorContinuity::Ready)N(heading,{h,Bits(a.pose.h)});}
        else{if(!natives::Find(*g_c,car_move)||!natives::Find(*g_c,uint32_t(SET_CAR_HEADING)))return;
          N(car_move,{h,Bits(a.pose.x),Bits(a.pose.y),Bits(a.pose.z)});
          if(actor_usable(ActorCar,h,a.model,a.pose,true)==MissionActorContinuity::Ready)N(SET_CAR_HEADING,{h,Bits(a.pose.h)});}},
      [&](uint8_t kind,uint32_t h,uint32_t model,Pose expected,bool expected_known){
        if(!expected_known||!h||!valid(expected))return;
        if(kind==ActorPed){
          if(!actor_ped_identity(h,model,expected,expected_known))return;
          const bool seated=B(IS_CHAR_IN_ANY_CAR,{h});if(!actor_ped_identity(h,model,expected,expected_known))return;
          if(seated){N(freeze,{h,0});N(collision,{h,1});N(SET_CHAR_INVINCIBLE,{h,0});return;}Wr32(Out(4),h);N(erase,{Out(4)});return;
        }
        if(!actor_car_identity(h,model,expected,expected_known))return;
        const auto occupancy=actor_car_occupancy(h);if(occupancy==AmbientVehicleOccupancy::Unknown||!actor_car_identity(h,model,expected,expected_known))return;
        if(occupancy==AmbientVehicleOccupancy::Occupied){
          if(!natives::Find(*g_c,car_freeze)||!natives::Find(*g_c,car_collision)||!natives::Find(*g_c,uint32_t(SET_CAR_CAN_BE_DAMAGED)))return;
          N(car_freeze,{h,0});N(car_collision,{h,1});N(SET_CAR_CAN_BE_DAMAGED,{h,1});return;}
        if(natives::Find(*g_c,delete_car)){Wr32(Out(4),h);N(delete_car,{Out(4)});}
      },
      [&](uint32_t model){if(model)N(MARK_MODEL_AS_NO_LONGER_NEEDED,{model});});
    if(combat_guest)objective_visuals.inspect_combat(combat_snapshot,[&](uint32_t h,const MissionActor& a,uint16_t& baseline,Pose expected,bool known){
      auto owns=[&](){return actor_usable(ActorPed,h,a.model,expected,known)==MissionActorContinuity::Ready;};
      if(!owns())return false;
      Wr32(Out(5),0xffffffffu);N(0x4B6C2256u,{h,Out(5)});if(OutVal(5)>65535u)return true;const uint16_t health=uint16_t(OutVal(5));
      if(!owns())return false;
      if(!baseline){baseline=health;N(0x0AB9317Bu,{h});return true;}
      if(health<baseline){
        const auto damage=observed_mission_hit(baseline,health,B(0x1DD624A0u,{h,g.ped,0}));
        if(!owns())return false;
        if(damage)client.queue_verified_mission_hit(a,damage,now);
        N(0x0AB9317Bu,{h});if(!B(0x6A6B4F18u,{h})){if(!owns())return false;N(0x575E2880u,{h,baseline});}else baseline=0;
      }
      return true;
    });
    if(mission_combat_enabled()&&menu.active())client.pump_mission_hits(now,[&](const MissionHit& hit){
      const auto story=client.story(now);
      for(uint32_t hash:{0x2BC64736u,0x590A6FF4u,0x5FD47B45u,0x59B425DAu,0x05801768u,0x37C85316u,0x6A6B4F18u,0x6045426Eu,0x1B731C3Fu,0x4B6C2256u,0x71184DA3u,0x0A3D60CEu,0x2B5C06E6u})if(!natives::Find(*g_c,hash))return;
      if(!host_combat_ready()||client.route_candidate_revision(hit.candidate,now)!=hit.candidate_revision||story.id!=client.identity()||!story.active||story.epoch!=hit.epoch||!B(0x2BC64736u,{})||
         mission_observation().candidate(true,now)!=hit.candidate)return;
      const auto actor=verified_actor_hit_target(hit,client.verified_mission_actors(now),now);
      const auto ref=mission_actor_observation().reference(hit.serial,hit.candidate,now);const uint32_t h=ref.entity;
      auto witness=[&](bool before){
        const auto current=mission_actor_observation().reference(hit.serial,hit.candidate,now);
        if(!host_combat_ready()||!actor.serial||!h||h==g.ped||ref.kind!=ActorPed||current.entity!=h||current.blip!=ref.blip||current.kind!=ref.kind||
           !B(0x590A6FF4u,{ref.blip})||N(0x5FD47B45u,{ref.blip})!=h||N(0x1B731C3Fu,{ref.blip})!=2||
           B(0x37C85316u,{h})||!actor_ped_identity(h,actor.model,actor.pose,true)||!B(0x05801768u,{h})||B(IS_CHAR_IN_ANY_CAR,{h})||(before&&B(0x6A6B4F18u,{h})))return false;
        Wr32(Out(5),0xffffffffu);N(0x59B425DAu,{ref.blip,Out(5)});return OutVal(5)==1;
      };
      if(!witness(true))return;
      for(int i=0;i<3;i++)Wr32(Out(i),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});
      const Pose target{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
      bool hitSenderNear=false;for(const auto& r:client.peers)if(r.id==hit.sender&&now>=r.seen&&now-r.seen<std::chrono::milliseconds(750)&&hit_near_actor(r.goal,target)){
        const auto* meta=client.world_entity(r.id);hitSenderNear=meta&&meta->kind==WorldPlayer&&meta->health&&now>=meta->seen&&now-meta->seen<std::chrono::milliseconds(750)&&!(meta->state&(16|64|128|world_participation_unavailable|world_player_motion_stale));break;
      }
      if(!hitSenderNear)return;
      const auto effect=apply_guarded_mission_hit(hit.damage,witness,[&](){Wr32(Out(5),0xffffffffu);N(0x4B6C2256u,{h,Out(5)});return OutVal(5);},[&](uint8_t damage){N(0x6045426Eu,{h,damage,1});});
      WarnF("LLMP: verified objective hit readback=%s\n",mission_hit_effect_label(effect.effect));
    },true);
    const bool ambient_ped_guest=ambient_vehicle_guest_allowed(peds_allowed&&connected,client.identity(),parked_story);
    // Native 0x2F1D6843 (CREATE_CAR) faulted inside ambient guest allocation
    // on the supported Mac runtime. A relay record, model load and readable
    // pool cannot prove that the engine allocator is safe. Quarantine this
    // lane at the frame boundary until a separate native allocator is proven;
    // no environment opt-in can bypass this release safety gate.
    constexpr bool mac_guest_world_vehicle_allocator_verified=false;
    const bool parked_guest_requested=ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story);
    const bool parked_guest_allowed=mac_guest_world_vehicle_allocator_verified&&parked_guest_requested&&
      guest_cleanup_ready&&participation_ready&&guest_interior==0&&g.loading.empty()&&
      LLMPMiniAccess(false)==MiniAccess::Ready&&!scene_camera_observation().local_scene()&&
      !client.story_transition_pending()&&client.connected(Clock::now())&&
      [&](){const auto at=Clock::now();const auto live=client.story(at);const auto cut=client.host_world_coverage(at);
        return live.id==parked_story.id&&live.epoch&&live.epoch==parked_story.epoch&&!live.active&&
          live.seen!=Clock::time_point{}&&at>=live.seen&&at-live.seen<=std::chrono::milliseconds(750)&&
          cut&&cut->commit&&cut->region.host==live.id&&cut->region.epoch==live.epoch;}();
    if(parked_guest_requested){static bool warned=false;if(!warned){warned=true;WarnF("LLMP: Mac ambient guest vehicle allocation blocked: native allocator not verified; full shared traffic unavailable\n");}}
    // Existing frozen visual fallback remains available; task locomotion is
    // limited to an additionally checked outdoor, playable free-roam frame.
    const bool ambient_ped_motion_safe=ambient_ped_guest&&LLMPMiniAccess(false)==MiniAccess::Ready;
    ambient_peds.capacity(40);parked_visuals.capacity(32);
    ambient_peds.focus(own);
    parked_visuals.focus(own);
    {ambient_peds.ped_source(client.host_ped_visual_source(now));parked_visuals.vehicle_source(client.host_vehicle_visual_source(now));}
    {static Clock::time_point guest_world_notice{};if((ambient_ped_guest||ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story))&&(guest_world_notice==Clock::time_point{}||now<guest_world_notice||now-guest_world_notice>=std::chrono::seconds(5))){guest_world_notice=now;const auto ps=ambient_peds.stats();const auto vs=parked_visuals.stats();
     WarnF("LLMP: guest host-world replicas peds %zu/%zu vehicles %zu/%zu (live/received), nearest-first evictions %zu; alive vitality native-readback %zu; ped quarantine %zu\n",ps.live,ps.candidates,vs.live,vs.candidates,ps.evicted+vs.evicted,ps.vitality_confirmed,ps.quarantined);}}
    // Independent local-player pool witness and exact allocation generation.
    static EntityPoolReader guest_ped_pool{entity_pools_1080.peds};
    const auto guest_ped_read_ready=[&](){for(uint32_t hash:{exists,get_model,coords,uint32_t(IS_CHAR_IN_ANY_CAR),0x6A6B4F18u,0x05801768u,0x37C85316u})if(!natives::Find(*g_c,hash))return false;return g.ped&&B(exists,{g.ped});};
    const auto guest_ped_active_ready=[&](){return guest_cleanup_ready&&participation_ready&&guest_ped_read_ready();};
    const auto guest_ped_cut=[&](){return guest_ped_read_ready()?guest_ped_pool.memory_cut(LLMPGuestRead,g.ped):EntityPoolCut{};};
    const auto guest_ped_proof=[&](uint32_t h,uint32_t model,const EntityPoolCut& cut)->AmbientPedProof{
      if(!guest_ped_read_ready()||!cut.complete()||!h||h==g.ped||!cut.contains(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||traffic_drivers.uses(h,now,traffic_driver_ops)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.ped==h;}))return {};
      if(!current_ped_model(h,model)||B(IS_CHAR_IN_ANY_CAR,{h})||B(0x6A6B4F18u,{h}))return {};
      const bool mission=B(0x05801768u,{h});for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});const Pose at{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
      if(!valid(at)||!current_ped_model(h,model)||B(IS_CHAR_IN_ANY_CAR,{h})||B(0x6A6B4F18u,{h})||B(0x05801768u,{h})!=mission||!guest_ped_pool.unchanged(LLMPGuestRead,cut))return {};
      return {EntityPoolReader::identity(cut),h,model,at,mission};
    };
    const auto read_guest_ped=[&](uint32_t h,uint32_t model){return guest_ped_proof(h,model,guest_ped_cut());};
    static GuestWorldHits guest_world_hits;
    bool world_targets=world_damage_enabled()&&ambient_ped_guest&&ambient_ped_motion_safe&&client.relay_carries_world_hits(now)&&guest_ped_active_ready();
    if(world_targets)for(uint32_t hash:{0x4B6C2256u,0x575E2880u,0x440D0A91u,0x1DD624A0u,0x0AB9317Bu})if(!natives::Find(*g_c,hash)){world_targets=false;break;}
    const auto forget_world_hit=[&](uint32_t h){N(0x0AB9317Bu,{h});};
    guest_world_hits.inspect(world_targets,now,[&](uint32_t h,uint32_t model)->std::optional<GuestWorldHits::Seen>{
      const auto cut=guest_ped_cut();if(!cut.complete()||!cut.contains(h)||!ambient_peds.ped_record_current(h,model,client.world_entities,now)||!current_ped_model(h,model))return std::nullopt;
      GuestWorldHits::Seen seen;Wr32(Out(5),0xffffffffu);N(0x4B6C2256u,{h,Out(5)});seen.health=OutVal(5);seen.dead=B(0x6A6B4F18u,{h});seen.mine=B(0x1DD624A0u,{h,g.ped,0});
      if(!current_ped_model(h,model)||!guest_ped_pool.unchanged(LLMPGuestRead,cut))return std::nullopt;return seen;
    },forget_world_hit);
    if(world_damage_enabled())guest_world_hits.pump(client.identity(),parked_story,client.world_hit_receipt(),now,[&](const WorldHit& h){client.send_world_hit(h,now);});
    ambient_peds.tick(ambient_ped_guest&&guest_ped_active_ready(),parked_story.id,upstream_ambient_input(client,now),now,
      [&](const WorldEntity& e)->AmbientPedAllocation{
        if(!guest_ped_active_ready()||!ordinary_ped_model_allowed(e.model)||!B(IS_MODEL_IN_CDIMAGE,{e.model})||!B(is_ped,{e.model}))return {};
        const float dx=e.x-own.x,dy=e.y-own.y,dz=e.z-own.z;if(dx*dx+dy*dy+dz*dz>120.f*120.f)return {};
        N(REQUEST_MODEL,{e.model});if(!B(HAS_MODEL_LOADED,{e.model}))return {};
        const auto before=guest_ped_cut();if(!before.complete())return {};
        Wr32(Out(4),0);N(create,{4,e.model,Bits(e.x),Bits(e.y),Bits(e.z),Out(4),replica_register_with_gta_network});const auto h=OutVal(4);N(MARK_MODEL_AS_NO_LONGER_NEEDED,{e.model});if(!h)return {};
        const auto after=guest_ped_cut();AmbientPedWitness witness;
        if(ambient_peds.uses(h)||!witness.allocate(e.id,before,after,guest_ped_proof(h,e.model,after),{e.x,e.y,e.z,e.heading},now))return {h,true,witness};
        N(block,{h,1});N(freeze,{h,1});
        if(world_targets){N(0x575E2880u,{h,world_target_health});N(0x440D0A91u,{h,1});N(0x0AB9317Bu,{h});N(collision,{h,1});N(SET_CHAR_INVINCIBLE,{h,0});}
        else{N(collision,{h,0});N(SET_CHAR_INVINCIBLE,{h,1});}
        if(!witness.matches(read_guest_ped(h,e.model),now))return {h,true,witness};
        return {h,false,witness};
      },
      [&](uint32_t h,uint32_t model,AmbientPedWitness& witness){return witness.matches(read_guest_ped(h,model),now);},
      [&](uint32_t h,const WorldEntity& e,AmbientFootMotion& motion,AmbientPedWitness& witness)->bool{
        if(!witness.matches(read_guest_ped(h,e.model),now))return false;
        const bool tasks_ready=ambient_ped_motion_safe&&natives::Find(*g_c,0x19591255u)&&natives::Find(*g_c,0x4AB470F3u);
        motion.tick(tasks_ready,e,now,
          [&](bool hold){N(freeze,{h,uint32_t(hold)});},
          [&](Pose p,uint32_t mode,uint32_t duration){N(0x19591255,{h,Bits(p.x),Bits(p.y),Bits(p.z),mode,duration});},
          [&](){if(natives::Find(*g_c,0x4AB470F3u))N(0x4AB470F3,{h});},
          [&](){for(int j=0;j<3;j++)Wr32(Out(j),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};},
          [&](float v){N(heading,{h,Bits(v)});},
          [&](Pose p){N(move,{h,Bits(p.x),Bits(p.y),Bits(p.z)});});
        // The same owned generation, actual position and health are checked after move.
        const auto readback=read_guest_ped(h,e.model);if(!witness.moved(e.id,readback,{e.x,e.y,e.z,e.heading},now))return false;
        const float dx=readback.at.x-e.x,dy=readback.at.y-e.y,dz=readback.at.z-e.z;bool placed=dx*dx+dy*dy+dz*dz<=9.f;
        // Transform-only motion commanded a heading. Credit it only after
        // current native readback; moving task animation is still unverified.
        if(placed&&motion.heading_required()){
          if(!natives::Find(*g_c,uint32_t(GET_CHAR_HEADING)))placed=false;
          else{Wr32(Out(3),0x7fc00000u);N(GET_CHAR_HEADING,{h,Out(3)});const float actual=Float(OutVal(3));if(!witness.matches(read_guest_ped(h,e.model),now))return false;placed=ambient_heading_matches(actual,e.heading);}
        }
        if(placed&&world_targets){
          // A target's own health is only a gauge; the host's says who lives.
          N(collision,{h,1});N(SET_CHAR_INVINCIBLE,{h,0});
          guest_world_hits.placed(e.id,h,e.model,now,[&](){return witness.matches(read_guest_ped(h,e.model),now);},
            [&](){Wr32(Out(5),0xffffffffu);N(0x4B6C2256u,{h,Out(5)});return OutVal(5);},[&]{forget_world_hit(h);},[&](uint32_t health){N(0x575E2880u,{h,health});});
        }else if(world_damage_enabled()){N(collision,{h,0});N(SET_CHAR_INVINCIBLE,{h,1});}
        if(placed&&ambient_ped_motion_safe&&!world_targets&&natives::Find(*g_c,0x4B6C2256u)&&natives::Find(*g_c,0x575E2880u)){
          witness.health(e.id,client.host_ped_health(e.id,e.model,now),now,[&](){return witness.matches(read_guest_ped(h,e.model),now);},
            [&](){Wr32(Out(5),0xffffffffu);N(0x4B6C2256u,{h,Out(5)});return OutVal(5);},[&](uint32_t health){N(0x575E2880u,{h,health});});
        }
        return placed;
      },
      [&](uint32_t h,uint32_t model,AmbientPedWitness& witness,bool suspend)->AmbientPedRetirement{
        const auto cut=guest_ped_cut();if(!cut.complete())return AmbientPedRetirement::Hold;
        if(!cut.contains(h)||witness.different_pool(cut))return AmbientPedRetirement::Gone;
        if(!B(exists,{h}))return AmbientPedRetirement::Hold;
        Wr32(Out(5),0xffffffffu);N(get_model,{h,Out(5)});const uint32_t actual_model=OutVal(5);
        if(!guest_ped_pool.unchanged(LLMPGuestRead,cut))return AmbientPedRetirement::Hold;
        if(h==g.ped||B(0x37C85316u,{h})||(actual_model&&actual_model!=0xffffffffu&&actual_model!=model))return AmbientPedRetirement::Gone;
        const auto proof=guest_ped_proof(h,model,cut);if(!proof.valid()||!witness.matches(proof,now))return AmbientPedRetirement::Hold;
        if(suspend)return AmbientPedRetirement::Resume;
        if(!guest_ped_active_ready()||!witness.retirement_due(now))return AmbientPedRetirement::Hold;
        Wr32(Out(4),h);N(erase,{Out(4)});const auto after=guest_ped_cut();
        return after.complete()&&(!after.contains(h)||witness.different_pool(after))?AmbientPedRetirement::Gone:AmbientPedRetirement::Hold;
      });
    auto parked_vehicle_occupancy=[&](uint32_t h){
      if(!natives::Find(*g_c,car_exists)||!natives::Find(*g_c,driver)||!natives::Find(*g_c,0x1BDA0DA5u)||!B(car_exists,{h}))return AmbientVehicleOccupancy::Unknown;
      Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});auto occupant=OutVal(6);const auto capacity=raw_seats(h);
      if(traffic_drivers.is(h,occupant,now,traffic_driver_ops))occupant=0; // our own visible driver
      if(occupant==0xffffffffu||capacity>8u)return AmbientVehicleOccupancy::Unknown;
      return !occupant&&all_passenger_seats_free(capacity,[&](uint32_t seat){if(seat_free(h,seat))return true;const auto who=traffic_passenger_ops.occupant(h,uint8_t(seat+1));return who&&traffic_passengers.is(h,uint8_t(seat+1),*who,now,traffic_passenger_ops);})?AmbientVehicleOccupancy::Empty:AmbientVehicleOccupancy::Occupied;
    };
    auto parked_vehicle_raw_identity=[&](uint32_t h,uint32_t model){
      return h&&natives::Find(*g_c,car_exists)&&natives::Find(*g_c,car_model)&&B(car_exists,{h})&&get_car_model(h)==model&&
        !objective_visuals.uses_vehicle(h)&&!std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.car==h;});
    };
    auto parked_vehicle_identity=[&](uint32_t h,uint32_t model){
      if(!parked_vehicle_raw_identity(h,model)){guest_vehicle_allocations.abandon(h);return false;}
      const auto cut=guest_vehicle_cut();
      if(!guest_vehicle_allocations.verify(h,model,cut,now)||!parked_vehicle_raw_identity(h,model)||!guest_vehicle_unchanged(cut)){guest_vehicle_allocations.abandon(h);return false;}
      return true;
    };
    auto parked_vehicle_free=[&](uint32_t h,uint32_t model){
      return parked_vehicle_identity(h,model)&&natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))&&natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING))&&
        h!=local_car&&h!=CurrentCar()&&parked_vehicle_occupancy(h)==AmbientVehicleOccupancy::Empty;
    };
    const auto borrowed_car_empty=[&](uint32_t h){
      if(parked_vehicle_free(h,guest_vehicle_allocations.model(h)))return true;
      guest_vehicle_allocations.abandon(h);return false;
    };
    struct {std::function<bool(uint32_t,uint32_t)> identity,free;std::function<Pose(uint32_t)> position;std::function<void(uint32_t)> open,close,enter,forget,abandon;std::function<void()> stop;} guest_car_native{
      parked_vehicle_identity,parked_vehicle_free,parked_vehicle_position,
      [&](uint32_t h){if(!borrowed_car_empty(h))return;N(car_freeze,{h,0});if(!borrowed_car_empty(h))return;N(car_collision,{h,1});if(!borrowed_car_empty(h))return;N(SET_CAR_CAN_BE_DAMAGED,{h,1});if(!borrowed_car_empty(h))return;if(natives::Find(*g_c,0x6702757Cu))N(0x6702757Cu,{h,1});},
      [&](uint32_t h){if(!borrowed_car_empty(h))return;N(car_freeze,{h,1});if(!borrowed_car_empty(h))return;N(car_collision,{h,0});if(!borrowed_car_empty(h))return;N(SET_CAR_CAN_BE_DAMAGED,{h,0});},
      [&](uint32_t h){if(!borrowed_car_empty(h))return;N(0x5BF03315u,{g.ped,h,6000});},
      [&](uint32_t h){AmbientVehicleReleaseGuard release{guest_vehicle_allocations,h};const auto empty=[&](){return parked_vehicle_free(h,guest_vehicle_allocations.model(h));};if(!empty())return;N(car_freeze,{h,0});if(!empty())return;N(car_collision,{h,1});if(!empty())return;N(SET_CAR_CAN_BE_DAMAGED,{h,1});if(!empty())return;if(natives::Find(*g_c,0x20C76FD1u)){Wr32(Out(4),h);if(empty())N(0x20C76FD1u,{Out(4)});}},
      [&](uint32_t h){guest_vehicle_allocations.abandon(h);},
      [&](){N(0x4AB470F3u,{g.ped});}};
    const auto car_return_ready=[&](){
      if(!g.ped||!g.loading.empty()||!participation_ready||!guest_cleanup_ready||!menu.active()||menu.open()||g.menu||trainer_toggle||mini.open()||f3||minigame_active()||scene_camera_observation().local_scene()||
         (CallGuest(*g_c,natives::kCutsceneRunning,{})&0xff)||client.story_transition_pending())return false;
      for(uint32_t h:{0x62E319C6u,uint32_t(GET_PLAYER_CHAR),exists,0x08274BA4u,0x12AE0E27u,0x30CD2F1Fu,0x5DE43980u,0x4ECE1AD2u,interior_scene})if(!natives::Find(*g_c,h))return false;
      if(N(0x62E319C6u,{})!=participation_player||!B(exists,{g.ped})||!B(0x08274BA4u,{participation_player})||B(0x12AE0E27u,{participation_player})||!B(0x30CD2F1Fu,{participation_player})||LLMPMiniAccess(false)!=MiniAccess::Ready||B(interior_scene,{})||(B(0x5DE43980u,{})&&!B(0x4ECE1AD2u,{})))return false;
      Wr32(Out(6),0);N(GET_PLAYER_CHAR,{participation_player,Out(6)});return OutVal(6)==g.ped&&B(exists,{g.ped});
    };
    // LLV3 return-only observation. The Mac allocation lane is still hard
    // disabled; this does not prove a native allocator or terminal task
    // cleanup. LLV1 keeps the existing native callbacks and semantics.
    const auto guest_return_ready=[&](){return parked_guest_allowed&&car_return_ready();};
    const auto guest_claim_identity=[&](uint32_t h,uint64_t id,uint32_t model,bool refresh=true){
      const auto cut=guest_vehicle_cut();
      if(!guest_vehicle_allocations.peek_id(h,id,model,cut,now)||!guest_return_ready()||!parked_vehicle_raw_identity(h,model)||!guest_return_ready()||!guest_vehicle_unchanged(cut))return false;
      return !refresh||guest_vehicle_allocations.refresh_id(h,id,model,cut,now);
    };
    const auto guest_claim_free=[&](uint32_t h,uint64_t id,uint32_t model,bool refresh=true){
      const auto cut=guest_vehicle_cut();
      if(!guest_vehicle_allocations.peek_id(h,id,model,cut,now)||!guest_claim_identity(h,id,model,false)||
         !natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))||!natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING))||
         h==uint32_t(local_car)||h==CurrentCar()||parked_vehicle_occupancy(h)!=AmbientVehicleOccupancy::Empty||
         !guest_claim_identity(h,id,model,false)||!guest_vehicle_unchanged(cut))return false;
      return !refresh||guest_vehicle_allocations.refresh_id(h,id,model,cut,now);
    };
    // The pending return offer is one-shot and frame-local. No new ID is
    // published in the ledger before all placement checks succeed.
    struct PendingGuestCarReturn {uint32_t handle;HostCarReturnBinding binding;EntityPoolLayout pool;Clock::time_point frame;};
    std::optional<PendingGuestCarReturn> pending_guest_car_return;
    struct : decltype(guest_car_native) {
      std::function<bool(uint32_t,uint32_t)> identity,free;
      std::function<void(uint32_t)> abandon;
      std::function<bool(uint32_t,uint64_t,uint32_t)> return_identity;
      std::function<bool(uint32_t,uint64_t,uint64_t,uint32_t,const HostCarReturnBinding&)> return_rebind;
      std::function<bool(uint32_t,uint32_t,Pose,const HostCarReturnBinding&)> return_place;
    } guest_car_v3{guest_car_native,
      [&](uint32_t h,uint32_t model){return guest_car.return_selected()?guest_claim_identity(h,guest_car.original_record().id,model):guest_car_native.identity(h,model);},
      [&](uint32_t h,uint32_t model){return guest_car.return_selected()?guest_claim_free(h,guest_car.original_record().id,model):guest_car_native.free(h,model);},
      [&](uint32_t h){if(!guest_car.return_selected())guest_car_native.abandon(h);},
      [&](uint32_t h,uint64_t old_id,uint32_t model){return guest_claim_identity(h,old_id,model);},
      [&](uint32_t h,uint64_t old_id,uint64_t new_id,uint32_t model,const HostCarReturnBinding& binding){
        pending_guest_car_return.reset();
        const auto cut=guest_vehicle_cut();
        if(!new_id||new_id==old_id||old_id!=binding.old_id||new_id!=binding.new_id||model!=binding.model||!guest_return_ready()||!client.host_car_return_record(binding,Clock::now())||
           !guest_vehicle_allocations.peek_id(h,old_id,model,cut,now)||!guest_claim_free(h,old_id,model,false)||!guest_vehicle_unchanged(cut)||guest_vehicle_allocations.blocked(new_id,h)||
           !client.host_car_return_record(binding,Clock::now())||!guest_return_ready()||!guest_vehicle_unchanged(cut))return false;
        pending_guest_car_return=PendingGuestCarReturn{h,binding,EntityPoolReader::identity(cut),now};
        return true;
      },
      [&](uint32_t h,uint32_t model,Pose target,const HostCarReturnBinding& binding){
        const auto pending=pending_guest_car_return;
        pending_guest_car_return.reset();
        if(!pending||pending->handle!=h||pending->frame!=now||model!=binding.model||!same_car_return(pending->binding,binding)||pending->binding.cut!=binding.cut||pending->binding.state!=binding.state)return false;
        const auto record_matches=[&](){const auto current=client.host_car_return_record(binding,Clock::now());
          return current&&current->id==binding.new_id&&current->model==model&&current->x==target.x&&current->y==target.y&&current->z==target.z&&current->heading==target.h;};
        const auto safe=[&](bool commit=false){const auto cut=guest_vehicle_cut();
          if(EntityPoolReader::identity(cut)!=pending->pool||!record_matches()||!guest_vehicle_allocations.peek_id(h,binding.old_id,model,cut,now)||!guest_return_ready()||B(IS_CHAR_IN_ANY_CAR,{g.ped})||
             !guest_claim_free(h,binding.old_id,model,false)||guest_vehicle_allocations.blocked(binding.new_id,h)||!record_matches()||!guest_return_ready()||!guest_vehicle_unchanged(cut))return false;
          return !commit||guest_vehicle_allocations.rebind_id(h,binding.old_id,binding.new_id,model,cut,now);
        };
        if(!safe())return false;
        N(car_move,{h,Bits(target.x),Bits(target.y),Bits(target.z)});if(!safe())return false;
        N(SET_CAR_HEADING,{h,Bits(target.h)});if(!safe())return false;
        N(car_freeze,{h,1});if(!safe())return false;
        N(car_collision,{h,0});if(!safe())return false;
        N(SET_CAR_CAN_BE_DAMAGED,{h,0});
        return safe()&&AmbientVehicleWitness::allocation_matches(target,parked_vehicle_position(h))&&safe(true);
      }};
    if(parked_guest_allowed)
    if(car_natives)parked_visuals.tick(ambient_vehicle_guest_allowed(parked_allowed&&connected,client.identity(),parked_story),parked_story.id,upstream_ambient_input(client,now),now,
      [&](const WorldEntity& e)->AmbientVehicleAllocation{
        if(!vehicle_here(e.model))return {};
        if(!moving_traffic_record(e)&&!ambient_vehicle_sync_enabled())return {};
        if(!moving_traffic_record(e)&&guest_car.defer_new_parked(uint32_t(local_car),now)){auto returned=guest_car.readmit(client,guest_car_v3,e,now);if(!returned.handle&&!returned.abandoned)returned.deferred=true;return returned;}
        if(!guest_vehicle_allocations.room()||guest_vehicle_allocations.blocked(e.id))return {};
        // A car of the guest's own traffic nearby does not block the host's: the
        // new handle is proven below, never taken from an area query.
        N(REQUEST_MODEL,{e.model});if(!B(HAS_MODEL_LOADED,{e.model}))return {};
        const auto before=guest_vehicle_cut();if(!before.complete())return {};
        Wr32(Out(4),0);N(CREATE_CAR,{e.model,Bits(e.x),Bits(e.y),Bits(e.z),Out(4),replica_register_with_gta_network});const uint32_t h=OutVal(4);
        N(MARK_MODEL_AS_NO_LONGER_NEEDED,{e.model});
        if(!h)return {};
        const auto after=guest_vehicle_cut();
        if(parked_visuals.uses(h)||!parked_vehicle_raw_identity(h,e.model)||!AmbientVehicleWitness::allocation_matches({e.x,e.y,e.z,e.heading},parked_vehicle_position(h))||
          !guest_vehicle_unchanged(after)||!guest_vehicle_allocations.birth(e.id,h,e.model,before,after,now)){
          guest_vehicle_allocations.uncertain_birth(e.id,h,before,after);return {0,true};}
        if(!parked_vehicle_free(h,e.model)){guest_vehicle_allocations.abandon(h);return {0,true};}
        N(car_freeze,{h,1});if(!parked_vehicle_free(h,e.model)){guest_vehicle_allocations.abandon(h);return {0,true};}
        N(car_collision,{h,0});if(!parked_vehicle_free(h,e.model)){guest_vehicle_allocations.abandon(h);return {0,true};}
        N(SET_CAR_CAN_BE_DAMAGED,{h,0});if(!parked_vehicle_free(h,e.model)){guest_vehicle_allocations.abandon(h);return {0,true};}return {h,false};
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
        const auto appearance_natives=[&](){return natives::Find(*g_c,0x6CAC3D62u)&&natives::Find(*g_c,0x571152F5u)&&natives::Find(*g_c,0x06441EAFu)&&natives::Find(*g_c,0x02A57428u);};
        witness.apply(e,client.parked_appearance_capable(now)&&appearance_natives(),now,[&](){return appearance_natives()&&still_owned();},[&](){return parked_appearance_read(h);},
          [&](uint32_t primary,uint32_t secondary){N(0x06441EAFu,{h,primary,secondary});},
          [&](float dirt){N(0x02A57428u,{h,Bits(dirt)});});
        if(!still_owned()){witness.abandon();return false;}
        N(car_move,{h,Bits(e.x),Bits(e.y),Bits(e.z)});
        if(!parked_vehicle_identity(h,e.model)||!witness.observe_move({e.x,e.y,e.z,e.heading},parked_vehicle_position(h))||!parked_vehicle_free(h,e.model)){witness.abandon();return false;}
        N(SET_CAR_HEADING,{h,Bits(e.heading)});
        if(!parked_vehicle_identity(h,e.model)){witness.abandon();return false;}
        const bool here=witness.observe_move({e.x,e.y,e.z,e.heading},parked_vehicle_position(h));
        if(!here||!parked_vehicle_free(h,e.model)){witness.abandon();return false;}
        if(here&&moving_traffic_record(e)){
          traffic_drivers.seat(h,client.host_seat(e.id,0,now),now,traffic_driver_ops);
          const auto seats=raw_seats(h);if(seats<=8u)for(uint8_t seat=1;seat<=seats;++seat)traffic_passengers.seat(h,seat,client.host_passenger(e.id,seat,now),now,traffic_passenger_ops);
        }
        return here; // credited only with readback at the record
      },
      [&](uint32_t h,uint32_t model,const AmbientVehicleWitness& witness){
        AmbientVehicleReleaseGuard release_vehicle{guest_vehicle_allocations,h};TrafficDriverRelease release_driver{traffic_drivers,h};TrafficPassengerRelease release_passengers{traffic_passengers,h};
        if(!parked_vehicle_identity(h,model)||!witness.matches(parked_vehicle_position(h))||!parked_vehicle_identity(h,model))return;
        const auto occupancy=parked_vehicle_occupancy(h);if(occupancy==AmbientVehicleOccupancy::Unknown||!parked_vehicle_identity(h,model))return;
        if(occupancy==AmbientVehicleOccupancy::Occupied){const auto same=[&](){return parked_vehicle_identity(h,model)&&witness.matches(parked_vehicle_position(h));};if(!same())return;N(car_freeze,{h,0});if(!same())return;N(car_collision,{h,1});if(!same())return;N(SET_CAR_CAN_BE_DAMAGED,{h,1});return;}
        traffic_passengers.leave(h,now,traffic_passenger_ops);traffic_drivers.leave(h,now,traffic_driver_ops);
        if(!parked_vehicle_free(h,model)||!witness.matches(parked_vehicle_position(h)))return;
        Wr32(Out(4),h);N(delete_car,{Out(4)});
      },[&](uint32_t h){guest_vehicle_allocations.abandon(h);traffic_drivers.forget(h);traffic_passengers.forget(h);});
    // Both features that touch the guest's own world need the same evidence:
    // the host's whole scene around this player, read back in this frame.
    bool host_scene_complete=false,guest_car_entry_gap=false;
    if(guest_population_enabled()||host_car_sync_enabled()||ambient_ped_guest){const auto host_state=client.story(now);GuestPopulationProof proof{};proof.own=own;
     proof.guest=ambient_ped_guest&&parked_guest_allowed;
     proof.playable=guest_cleanup_ready&&participation_ready&&LLMPMiniAccess(false)==MiniAccess::Ready;
     proof.cover=client.host_world_coverage(now);proof.proven=ambient_peds.verified_records();const auto placed_cars=parked_visuals.verified_records();proof.proven.insert(proof.proven.end(),placed_cars.begin(),placed_cars.end());
     if(proof.cover&&!proof.cover->region.omitted){const auto status=client.host_world_status(now);const auto& cover=*proof.cover;
      if(status.observation&&status.committed==cover.commit&&status.host==cover.region.host&&status.incarnation==cover.region.inc&&status.epoch==cover.region.epoch)
       for(const auto& e:placed_cars)if(moving_traffic_record(e)&&moving_seats_verified(e,parked_visuals.verified_vehicle_handle(e.id),now,traffic_drivers,traffic_passengers,traffic_driver_ops,traffic_passenger_ops,
         [&](uint32_t h){return raw_seats(h);},[&](uint64_t id){return client.host_seat(id,0,now);},[&](uint64_t id,uint8_t seat){return client.host_passenger(id,seat,now);}))
        proof.moving_seats.push_back({e.id,e.owner,status.incarnation,status.epoch,status.committed});
     }
     for(const auto& r:client.peers)if(host_state.id&&r.id==host_state.id)proof.host_fresh=remote_pose_fresh(r.seen,now);
     if(natives::Find(*g_c,0x62E319C6u)&&natives::Find(*g_c,0x12AA6D71u)){const uint32_t local_player=N(0x62E319C6u,{});Wr32(Out(0),0xffffffffu);N(0x12AA6D71u,{local_player,Out(0)});proof.wanted_clear=OutVal(0)==0;}
     if(const auto line=mirror_frame.observe(guest_population.verdict(proof),now,client.identity(),host_state.id,host_state.epoch))WarnF("LLMP mirror rehearsal: %s\n",line->c_str());
     const bool wanted=(guest_population_enabled()||host_car_sync_enabled())&&guest_population.wanted(proof,now);host_scene_complete=wanted&&guest_population.complete(proof);
      guest_car_entry_gap=!host_scene_complete&&guest_car.entering_detached_scene_gap(client,proof,guest_population,now);
     population_frame.want=guest_population_enabled()&&wanted;}
    const auto replica_ped=[&](uint32_t h){return traffic_drivers.uses(h,now,traffic_driver_ops)||traffic_passengers.uses(h,now,traffic_passenger_ops)||ambient_peds.uses(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;});};
    const auto replica_car=[&](uint32_t h){return guest_vehicle_allocations.protects_handle(h)||parked_visuals.uses(h)||objective_visuals.uses_vehicle(h)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.car)==h;});};
    struct Known {decltype(replica_ped)& ped;decltype(replica_car)& car;} known_replica{replica_ped,replica_car};
    struct SceneCallbacks {std::function<uint32_t(Pose,float)> ped,car;std::function<bool(uint32_t,Pose&)> removable_ped,removable_car;std::function<SceneErase(uint32_t,Pose)> erase_ped,erase_car;};
    const bool scene_ready=[&]{for(uint32_t h:{0x6ED17CF8u,0x0A7E36E5u,0x59471B11u,0x59E3553Fu,0x554014F1u,0x1BDA0DA5u,0x05801768u,0x37C85316u,0x6A6B4F18u,0x7A422E14u,0x2AAB340Au,uint32_t(driver),uint32_t(delete_car),uint32_t(car_exists),exists,erase,get_model,coords,uint32_t(GET_CHAR_HEADING),uint32_t(IS_CHAR_IN_ANY_CAR),uint32_t(GET_CAR_CHAR_IS_USING),car_model,car_coords,car_heading})if(!natives::Find(*g_c,h))return false;return true;}();
    const auto scene_pose=[&](uint32_t position,uint32_t direction,uint32_t h){for(int j=0;j<4;++j)Wr32(Out(j),0x7fc00000u);N(position,{h,Out(0),Out(1),Out(2)});N(direction,{h,Out(3)});return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3))};};
    const auto ordinary=[&](uint32_t h){if(!h||h==g.ped||known_replica.ped(h)||!B(exists,{h})||B(0x6A6B4F18u,{h})||B(0x05801768u,{h})||B(0x37C85316u,{h}))return false;Wr32(Out(5),0);N(get_model,{h,Out(5)});return ordinary_ped_model_allowed(OutVal(5));};
    const auto own_free_car=[&](uint32_t h){return h&&h!=uint32_t(local_car)&&h!=ped_car(g.ped)&&!known_replica.car(h)&&B(car_exists,{h})&&!B(0x7A422E14u,{h})&&!B(0x2AAB340Au,{h});};
    const auto scene_car_cut=[&](){const auto pc=guest_ped_cut();if(!pc.complete())return EntityPoolCut{};const auto c=guest_vehicle_cut();if(!c.complete())return EntityPoolCut{};const bool in=B(IS_CHAR_IN_ANY_CAR,{g.ped});const auto actual=ped_car(g.ped);if((in&&(!actual||!c.contains(actual)))||!guest_ped_pool.unchanged(LLMPGuestRead,pc))return EntityPoolCut{};return c;};
    const auto scene_ped_unchanged=[&](const EntityPoolCut& c){return guest_ped_pool.unchanged(LLMPGuestRead,c);};
    const auto ped_sample=[&](uint32_t h,Pose& at)->uint32_t{const auto eligible=[&](){return ordinary(h)&&!B(IS_CHAR_IN_ANY_CAR,{h})&&!B(0x59471B11u,{h});};if(!eligible())return 0;Wr32(Out(5),0);N(get_model,{h,Out(5)});const uint32_t model=OutVal(5);at=scene_pose(coords,uint32_t(GET_CHAR_HEADING),h);if(!eligible())return 0;Wr32(Out(5),0);N(get_model,{h,Out(5)});return OutVal(5)==model?model:0;};
    const auto car_sample=[&](uint32_t h,Pose& at)->uint32_t{const auto eligible=[&](){if(!own_free_car(h)||B(0x59E3553Fu,{h}))return false;Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});if(OutVal(6)!=0)return false;const uint32_t seats=raw_seats(h);if(seats>8u)return false;for(uint32_t i=0;i<seats;++i)if(!seat_free(h,i))return false;Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});return OutVal(6)==0;};if(!eligible())return 0;const auto model=get_car_model(h);if(!civilian_traffic_model(model))return 0;at=scene_pose(car_coords,car_heading,h);return get_car_model(h)==model&&eligible()?model:0;};
    std::optional<SceneLocalProof> ped_proof,car_proof;
    guest_scene_cleaner.tick(scene_ready&&guest_population_enabled()&&host_scene_complete,own,now,SceneCallbacks{
     [&](Pose c,float r){Wr32(Out(6),0);N(0x6ED17CF8u,{Bits(c.x),Bits(c.y),Bits(c.z),Bits(r),Bits(r),Bits(r),Out(6)});return OutVal(6)==0xffffffffu?0u:OutVal(6);},
     [&](Pose c,float r){Wr32(Out(6),0);N(0x0A7E36E5u,{Bits(c.x),Bits(c.y),Bits(c.z),Bits(r),0,0,Out(6)});return OutVal(6)==0xffffffffu?0u:OutVal(6);},
     [&](uint32_t h,Pose& at){ped_proof=scene_local_proof(h,guest_ped_cut,ped_sample,scene_ped_unchanged);if(!ped_proof)return false;at=ped_proof->at;return true;},
     [&](uint32_t h,Pose& at){car_proof=scene_local_proof(h,scene_car_cut,car_sample,guest_vehicle_unchanged);if(!car_proof)return false;at=car_proof->at;return true;},
     [&](uint32_t h,Pose center){return scene_local_erase(ped_proof,h,center,guest_ped_cut,ped_sample,scene_ped_unchanged,[&](uint32_t p){avatar_erase(p);});},
     [&](uint32_t h,Pose center){return scene_local_erase(car_proof,h,center,scene_car_cut,car_sample,guest_vehicle_unchanged,[&](uint32_t car){Wr32(Out(4),car);N(delete_car,{Out(4)});});}});
    if(cars_ready){
      for(size_t i=0;i<avatars.size();++i){
        auto& a=avatars[i];const auto& r=client.peers[i];
        if(!a.id||a.id!=r.id||!ours(a)||!r.goal.seat||!remote_pose_fresh(r.seen,now))continue;
        uint32_t target=0;
        if(r.goal.owner==client.identity()&&local_car&&driving(own)&&own.car==r.goal.car&&(!r.goal.vehicle||r.goal.vehicle==own.vehicle)&&B(car_exists,{local_car})){
          Wr32(Out(5),0);N(driver,{local_car,Out(5)});if(OutVal(5)==g.ped)target=local_car;
        }
        else{
          const Remote* donor=nullptr;for(const auto& p:client.peers)if(fresh_remote_driver(p,r.goal.owner,r.goal.car,now)&&(!r.goal.vehicle||r.goal.vehicle==p.goal.vehicle)){donor=&p;break;}
          if(!donor)continue; // a stale donor must not cause a new seat transition
          for(const auto& d:avatars)if(d.id==donor->id&&car_ours(d)&&ours(d)&&d.car_kind==r.goal.car&&driver_replica_matches(donor->goal,d.car_serial)){
            Wr32(Out(5),0);N(driver,{d.car,Out(5)});if(OutVal(5)==d.ped&&ped_car(d.ped)==d.car)target=d.car;
          }
        }
        const auto hold=[&](bool waiting){a.seat_hold.set(waiting,[&](bool value){N(freeze,{a.ped,uint32_t(value)});});};
        const uint32_t previous=ped_car(a.ped);
        if(previous){
          bool tracked=false;
          if(seat_of(previous,a.ped)){
            if(previous==local_car&&driving(own)&&B(car_exists,{previous})){Wr32(Out(5),0);N(driver,{previous,Out(5)});tracked=OutVal(5)==g.ped;}
            for(const auto& d:avatars)if(d.car==previous&&car_ours(d))tracked=true;
          }
          if(!tracked)continue; // do not move a visual out of an unknown car or driver's seat
        }
        uint32_t seat=r.goal.seat-1;
        if(target&&B(car_exists,{target})&&seat<max_seats(target)){
          if(seat_of(target,a.ped)==r.goal.seat){hold(false);continue;}
          if(seat_free(target,seat)){if(ped_car(a.ped))exit_car(a.ped,a.current);hold(false);seat_intents.mark(target,a.ped,now);N(0x172376FE,{a.ped,target,seat});continue;}
        }
        if(ped_car(a.ped))exit_car(a.ped,a.current);
        hold(true);N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});
      }
      const bool ride_pressed=Pressed(0x7B)&&connected&&!menu.open();
      if(ride_pressed){
        if(own.seat){Pose p=own;p.x+=2.5f;p.z+=.2f;exit_car(g.ped,p);}
        else if(!local_car)for(const auto& d:avatars)if(car_ours(d)&&ours(d)){
          const Remote* fresh_donor=nullptr;for(const auto& p:client.peers)if(fresh_remote_driver(p,d.id,d.car_kind,now)&&driver_replica_matches(p.goal,d.car_serial)){fresh_donor=&p;break;}
          Wr32(Out(5),0);N(driver,{d.car,Out(5)});if(!fresh_donor||OutVal(5)!=d.ped||ped_car(d.ped)!=d.car)continue;
          Pose p=car_position(d.car);float dx=p.x-own.x,dy=p.y-own.y,dz=p.z-own.z;
          if(dx*dx+dy*dy+dz*dz>25.f)continue;
          const auto* meta=client.world_entity(d.id);const Pose remote_car=fresh_donor->goal;
          const auto map=driver_seat_map(meta,remote_car,now);const auto story=client.story(now);
          const bool require_known=remote_car.vehicle||(story.active&&story.id==d.id);
          bool entered=false;for(uint32_t seat=0;seat<max_seats(d.car);++seat)if(driver_seat_available(map,seat,require_known)&&seat_free(d.car,seat)){seat_intents.mark(d.car,g.ped,now);N(0x172376FE,{g.ped,d.car,seat});entered=true;break;}
          if(!entered&&require_known)WarnF("LLMP: vehicle has no confirmed free passenger seat\n");
          if(entered)break;
        }
      }
    // LLV1 host: another player may take a parked car of this world. Only this
    // game's own readback proves it empty; nobody is ever put out of a car.
    auto granted_car_usable=[&](uint32_t h,uint32_t hash,uint32_t body){
      if(!h||!B(car_exists,{h})||get_car_model(h)!=hash||h==local_car||h==CurrentCar()||parked_visuals.uses(h)||objective_visuals.uses_vehicle(h)||
        std::any_of(avatars.begin(),avatars.end(),[&](const auto& q){return q.car==h;}))return false;
      Wr32(Out(5),0);N(GET_CAR_CHAR_IS_USING,{g.ped,Out(5)});if(OutVal(5)==h)return false; // the host is getting in
      Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});const uint32_t at_wheel=OutVal(6);if(at_wheel&&at_wheel!=body)return false;
      const uint32_t seats=raw_seats(h);if(seats>8u)return false;for(uint32_t q=0;q<seats;++q)if(!seat_free(h,q))return false;
      return true;};
    const bool host_cars_ready=host_car_sync_enabled()&&host_world_cut_enabled()&&cars_ready&&connected&&natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING))&&natives::Find(*g_c,driver)&&natives::Find(*g_c,0x554014F1u)&&natives::Find(*g_c,0x1BDA0DA5u);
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
        if(!B(car_exists,{h})||get_car_model(h)!=model||h==local_car||h==CurrentCar()||parked_visuals.uses(h)||objective_visuals.uses_vehicle(h))return o;
      Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});const auto wheel=OutVal(6);if(wheel==0xffffffffu)return o;
      const auto count=raw_seats(h);if(count>8)return o;for(uint32_t q=0;q<count;++q)if(!seat_free(h,q))return o;
      o.empty=wheel==0;
      if(wheel){if(!body||wheel!=body->ped||!B(IS_CHAR_IN_ANY_CAR,{body->ped})||ped_car(body->ped)!=h)return o;o.at_wheel=true;}
      Wr32(Out(6),0xffffffffu);N(GET_CAR_CHAR_IS_USING,{g.ped,Out(6)});if(OutVal(6)==0xffffffffu||OutVal(6)==h)return o;
      if(raw_seats(h)!=count)return o;for(uint32_t q=0;q<count;++q)if(!seat_free(h,q))return o;
      Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});if(OutVal(6)!=wheel||!B(car_exists,{h})||get_car_model(h)!=model)return o;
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
      const auto v=host_world.published_vehicle(entity);if(!v||!car_id(v->model))return std::nullopt;return HostCarGrants::Car{v->handle,v->model,car_position(v->handle)};},
      [&](const HostCarGrants::Car& c){return grant_pool_usable(c.handle,c.model,0,c.commit!=0,c.pool);},
      [&](uint64_t guest,uint32_t h,uint32_t model,bool mode,EntityPoolLayout pool){if(mode&&!grant_pool_usable(h,model,0,true,pool))return;for(auto& a:avatars)if(a.id==guest&&ours(a)&&!a.car&&!B(IS_CHAR_IN_ANY_CAR,{a.ped})&&natives::Find(*g_c,0x5BF03315u)){
        const auto p=car_position(h);if(std::hypot(p.x-a.current.x,p.y-a.current.y,p.z-a.current.z)>10.f)continue;
        a.motion.reset();N(freeze,{a.ped,0});if(mode&&(!ours(a)||!grant_pool_usable(h,model,0,true,pool)))continue;N(0x5BF03315u,{a.ped,h,6000});host_car_grants.note_boarding_task(guest,h,a.ped,now);}
        WarnF("LLMP: parked car handed to another player\n");});
    // The guest is at the wheel in its own game: its body gets this same car.
    for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
      if(!host_cars_ready||!host_car_grants.holds(r.id)||!ours(a)||!fresh_remote_driver(r,a.id,r.goal.car,now))continue;
      const auto hash=car_hash(r.goal.car);const auto remote_seats=driver_seat_map(client.world_entity(r.id),r.goal,now);
      if(host_car_grants.needs_driver_proof(r.id)&&(!r.goal.vehicle||!r.named_vehicle_seen||remote_seats.serial!=r.goal.vehicle))continue;
        if(!a.car){
          const auto board_ready=[&](){return host_car_grants.boarding_adoption_ready(r.id,a.ped,now,[&](uint32_t h,bool mode,EntityPoolLayout pool){
            if(!ours(a)||!grant_pool_usable(h,hash,a.ped,mode,pool)||!natives::Find(*g_c,uint32_t(IS_CHAR_IN_ANY_CAR))||!natives::Find(*g_c,uint32_t(GET_CAR_CHAR_IS_USING))||!B(IS_CHAR_IN_ANY_CAR,{a.ped}))return false;
            Wr32(Out(6),0xffffffffu);N(GET_CAR_CHAR_IS_USING,{a.ped,Out(6)});const auto current=OutVal(6);
            Wr32(Out(5),0xffffffffu);N(driver,{h,Out(5)});return current==h&&OutVal(5)==a.ped&&ours(a);
          });};
          if(!board_ready())continue;
          const uint32_t given=host_car_grants.adopt(r.id,hash,[&](uint32_t h,bool mode,EntityPoolLayout pool){return (!mode||(r.goal.vehicle&&r.named_vehicle_seen&&remote_seats.serial==r.goal.vehicle&&observe_peer_ped(a,r)))&&grant_pool_usable(h,hash,a.ped,mode,pool)&&board_ready();});
          if(given){a.car_birth.clear();a.car=given;a.car_kind=r.goal.car;a.car_serial=driver_replica_serial(r.goal,remote_seats);a.car_borrowed=true;
            if(car_ours(a)){if(natives::Find(*g_c,0x210A33B2u))N(0x210A33B2u,{a.car});N(car_freeze,{a.car,1});N(car_collision,{a.car,0});N(SET_CAR_CAN_BE_DAMAGED,{a.car,0});N(freeze,{a.ped,0});a.mount.reset();}
            else{a.car=0;a.car_kind=0;a.car_serial=0;a.car_borrowed=false;}}}
    }
      // LLV1 guest: F12 beside a parked car of the host's world asks for it, if no
      // player's car offered a seat to this same key press.
      if(host_car_sync_enabled()&&natives::Find(*g_c,0x5BF03315u)){
        const bool may_take=parked_guest_allowed&&(host_scene_complete||(guest_car_entry_gap&&car_return_ready()));
        car_return_frame.guest_observed=true;const auto said=guest_car.tick(client,parked_visuals,guest_car_v3,may_take,ride_pressed&&!own.seat&&!seat_intents.ped_pending(g.ped,now),uint32_t(local_car),[&]{if(!local_car)return false;Wr32(Out(5),0);N(driver,{local_car,Out(5)});return OutVal(5)==g.ped;}(),own,now);
        const char* text=said==GuestCarTake::Notice::Granted?"LLMP: the host's car is yours, getting in":said==GuestCarTake::Notice::Refused?"LLMP: the host's car is not free":
          said==GuestCarTake::Notice::TimedOut?"LLMP: no answer about the car, or it was not entered in time":said==GuestCarTake::Notice::ReturnUnproven?"LLMP: return identity unverified; car left locally; shared scene incomplete":said==GuestCarTake::Notice::ReturnApplied?"LLMP: exact host return binding applied":nullptr;
        if(text){WarnF("%s\n",text);}
      }
    }
    avatar_models.finish([&](uint32_t hash){N(MARK_MODEL_AS_NO_LONGER_NEEDED,{hash});});
    if(!menu.active()&&std::none_of(avatars.begin(),avatars.end(),[](const Avatar& a){return a.ped||a.car||a.ped_retire.active||a.car_retire.active;}))ever_joined=false;
    // Private QA diagnostic only. It never grants existing renderers authority,
    // mutates native entities or enables the quarantined CREATE_CAR allocator.
    if(native_identity_audit_enabled()){
      static NativeIdentityAudit native_identity_audit;
      // Independent passive pool observation of normal local gameplay. This
      // does not claim that a model/handler lookup proves allocation safety.
      static NativeVehiclePoolAudit local_pool_audit;
      const bool pool_ready=participation_ready&&guest_cleanup_ready&&LLMPMiniAccess(false)==MiniAccess::Ready;
      const auto pool_cut=pool_ready?guest_vehicle_cut():EntityPoolCut{};
      std::optional<NativeIdentityProof> local_witness;
      if(pool_ready&&pool_cut.complete()&&local_car&&pool_cut.contains(local_car)&&!guest_vehicle_allocations.protects_handle(local_car)&&!parked_visuals.uses(local_car)&&!objective_visuals.uses_vehicle(local_car)&&!std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.car==local_car;})&&natives::Find(*g_c,car_exists)&&natives::Find(*g_c,driver)&&natives::Find(*g_c,car_model)&&B(car_exists,{local_car})){
        Wr32(Out(6),0xffffffffu);N(driver,{local_car,Out(6)});if(OutVal(6)==g.ped){const auto model=get_car_model(local_car);Wr32(Out(6),0xffffffffu);N(driver,{local_car,Out(6)});
          if(model&&model!=0xffffffffu&&OutVal(6)==g.ped&&CurrentCar()==local_car&&B(car_exists,{local_car})&&get_car_model(local_car)==model&&guest_vehicle_unchanged(pool_cut))local_witness=NativeIdentityProof{local_car,model,EntityPoolReader::identity(pool_cut),WorldVehicle};}}
      const auto pool_result=local_pool_audit.frame(pool_ready&&guest_vehicle_unchanged(pool_cut),pool_cut,local_witness,now);
      static int pool_previous=-1;if(pool_previous!=int(pool_result)){pool_previous=int(pool_result);WarnF("LLMP native identity audit: local pool observation %d; replica allocation remains blocked\n",pool_previous);}

      const bool identity_ready=ambient_ped_guest&&guest_ped_active_ready()&&ambient_ped_motion_safe&&!client.story_transition_pending();
      auto audit_allocations=guest_vehicle_allocations;auto audit_drivers=traffic_drivers;auto audit_passengers=traffic_passengers;
      const auto audit_car=[&](uint64_t id,uint32_t model)->std::optional<NativeIdentityProof>{
        if(!parked_guest_allowed)return std::nullopt;
        const uint32_t h=parked_visuals.verified_vehicle_handle(id);if(!h||h==local_car||!parked_vehicle_raw_identity(h,model))return std::nullopt;
        const auto cut=guest_vehicle_cut();if(!audit_allocations.matches_id(h,id,model,cut,now)||!parked_vehicle_raw_identity(h,model)||!guest_vehicle_unchanged(cut))return std::nullopt;
        return NativeIdentityProof{h,model,EntityPoolReader::identity(cut),WorldVehicle};};
      // The copied controllers' checks are readback only: their scope callback
      // uses a copy of the allocation ledger, never refreshes live authority.
      auto audit_driver_ops=traffic_driver_ops;
      audit_driver_ops.scope=[&](uint32_t car)->uint64_t{
        const auto model=audit_allocations.model(car);if(!model||!parked_vehicle_raw_identity(car,model))return 0;
        const auto id=parked_visuals.vehicle_scope(car,model,parked_vehicle_position(car));const auto proof=audit_car(id,model);return proof&&proof->handle==car?id:0;};
      TrafficPassengerOps audit_passenger_ops{audit_driver_ops,traffic_passenger_ops.occupant_,traffic_passenger_ops.make_,traffic_passenger_ops.proof_};
      const auto audit_ped=[&](uint32_t h,uint32_t model)->AmbientPedProof{
        const auto cut=guest_ped_cut();if(!guest_ped_read_ready()||!cut.complete()||!h||h==g.ped||!cut.contains(h)||objective_visuals.uses_ped(h)||online_zombie_wave().owns(h)||audit_drivers.uses(h,now,audit_driver_ops)||audit_passengers.uses(h,now,audit_passenger_ops)||std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return a.ped==h;}))return {};
        if(!current_ped_model(h,model)||B(IS_CHAR_IN_ANY_CAR,{h})||B(0x6A6B4F18u,{h})||B(0x05801768u,{h}))return {};
        for(int j=0;j<3;++j)Wr32(Out(j),0x7fc00000u);N(coords,{h,Out(0),Out(1),Out(2)});const Pose at{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),0};
        if(!valid(at)||!current_ped_model(h,model)||B(IS_CHAR_IN_ANY_CAR,{h})||B(0x6A6B4F18u,{h})||B(0x05801768u,{h})||!guest_ped_pool.unchanged(LLMPGuestRead,cut))return {};
        return {EntityPoolReader::identity(cut),h,model,at,false};};
      // Resolve the vehicle before asking who sits in its named seat. Both
      // controller ownership and current reciprocal native readback must agree.
      const auto result=native_identity_audit_frame(native_identity_audit,client,identity_ready,now,[&](const std::optional<HostIdentityProjection>& projection,const HostIdentityRow& row)->std::optional<NativeIdentityProof>{
        if(row.kind==WorldVehicle)return audit_car(row.projection,row.model);
        if(row.seat==255){const auto h=ambient_peds.verified_ped_handle(row.projection,row.model,now,audit_ped);if(!h)return std::nullopt;
          const auto proof=audit_ped(h,row.model);if(!proof.valid()||proof.mission)return std::nullopt;
          return NativeIdentityProof{h,row.model,proof.pool,WorldPed};}
        if(!projection||!parked_guest_allowed)return std::nullopt;
        const auto car=std::find_if(projection->rows.begin(),projection->rows.end(),[&](const auto& v){return v.kind==WorldVehicle&&v.projection==row.projection;});
        if(car==projection->rows.end())return std::nullopt;const auto vehicle=audit_car(car->projection,car->model);if(!vehicle)return std::nullopt;
        const auto who=client.host_seat(row.projection,row.seat,now);if(!who||who->model!=row.model||who->serial!=row.serial)return std::nullopt;
        const auto h=traffic_seat_read(vehicle->handle,row.seat);if(!h||!*h)return std::nullopt;
        const bool same=row.seat?audit_passengers.matches(vehicle->handle,*who,now,audit_passenger_ops):audit_drivers.matches(vehicle->handle,*who,now,audit_driver_ops);
        if(!same)return std::nullopt;const auto pool=audit_driver_ops.proof(*h);const auto again=traffic_seat_read(vehicle->handle,row.seat);
        if(!again||*again!=*h||audit_driver_ops.model(vehicle->handle,*h)!=row.model||audit_driver_ops.proof(*h)!=pool)return std::nullopt;
        return NativeIdentityProof{*h,row.model,pool,WorldPed};});
      static Clock::time_point audit_notice{};if(audit_notice==Clock::time_point{}||now<audit_notice||now-audit_notice>=std::chrono::seconds(5)||result.rekeyed){audit_notice=now;
        WarnF("LLMP native identity audit (observation only): scope %u, witnessed %zu, rekeys %zu, blocked %zu, unwitnessed %zu\n",unsigned(result.scoped),result.current,result.rekeyed,result.blocked,result.unwitnessed);}
    }
    // After both replica ticks: only what this frame created, moved and read back.
    if(ambient_ped_guest||parked_guest_allowed){auto applied=ambient_peds.verified_records();if(parked_guest_allowed){const auto cars=parked_visuals.verified_records();applied.insert(applied.end(),cars.begin(),cars.end());}client.send_host_world_receipt(applied,now);}
    {auto& w=shared_world_status();const auto h=client.story(now);w.at=now;w.enabled=host_world_cut_enabled()&&(ambient_ped_sync_enabled()||ambient_vehicle_sync_enabled());
     w.host=connected&&h.id&&h.id==client.identity();w.guest=connected&&h.id&&!w.host;w.thinned=guest_population.thinned();
     const auto& sent=host_world.stats();w.cut=host_cut_name(sent.last);w.sent_peds=sent.peds;w.sent_cars=sent.cars;w.confirmed=w.host&&sent.confirmed;w.current_cut=w.omitted=false;w.offered=w.shown=0;
#ifdef LLMP_QA_ENTITY_EVIDENCE
     const bool qa_members=w.guest&&client.host_world_members(now).has_value();
     const auto qa_cover=w.guest?client.host_world_coverage(now):std::optional<HostWorldCoverage>{};
     const auto qa_peds=w.guest?ambient_peds.verified_records():std::vector<WorldEntity>{};
     const auto qa_cars=w.guest&&parked_guest_allowed&&car_natives?parked_visuals.verified_records():std::vector<WorldEntity>{};
     if(w.guest)guest_world_readback(w,qa_members,qa_cover,qa_peds,qa_cars);w.drivers=parked_guest_allowed?uint32_t(traffic_drivers.count()):0;w.passengers=parked_guest_allowed?uint32_t(traffic_passengers.count()):0;
#else
     if(w.guest)guest_world_readback(w,client.host_world_members(now).has_value(),client.host_world_coverage(now),ambient_peds.verified_records(),(parked_guest_allowed&&car_natives)?parked_visuals.verified_records():std::vector<WorldEntity>{});w.drivers=parked_guest_allowed?uint32_t(traffic_drivers.count()):0;w.passengers=parked_guest_allowed?uint32_t(traffic_passengers.count()):0;
#endif
     world_status_frame.complete();
     // One line per change of role/confirmation and every 15 s, so a sent log
     // reports host-cut readback only, not a proof of rendered visuals.
     static Clock::time_point world_logged{};static int world_key=-1;const int key=w.enabled|w.host<<1|w.guest<<2|w.confirmed<<3|w.thinned<<4|w.current_cut<<5|(w.omitted||w.shown<w.offered)<<6;
     if(world_logged==Clock::time_point{}||(key!=world_key&&now-world_logged>=std::chrono::seconds(1))||now-world_logged>=std::chrono::seconds(15)){world_logged=now;world_key=key;const auto text=shared_world_detail(w,connected,now,false);WarnF("LLMP shared world: %s [cut %s, sent %u+%u, readback %u/%u, drivers %u passengers %u]\n",text.c_str(),w.cut,w.sent_peds,w.sent_cars,w.shown,w.offered,w.drivers,w.passengers);
#ifdef LLMP_QA_ENTITY_EVIDENCE
     if(w.guest)qa::emit_readback(qa_members,qa_cover,qa_peds,qa_cars);
#endif
     }}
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
