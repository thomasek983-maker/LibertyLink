#!/usr/bin/env python3
# Actual source-extracted native proof, health and release callbacks. Mocks only.
import pathlib,subprocess,sys,tempfile
root=pathlib.Path(sys.argv[1]) if len(sys.argv)>1 and (pathlib.Path(sys.argv[1])/'game-client').is_dir() else pathlib.Path(__file__).resolve().parents[1];header=root/'game-adapters/liberty-pro-max'
def braces(text,start):
 i=text.index('{',start);d=1;j=i+1
 while d:
  d+=(text[j]=='{')-(text[j]=='}');j+=1
 return text[start:j]
for mac,path in ((True,'game-adapters/liberty-pro-max/llmp_native_frame.inc'),(False,'game-client/native_crossplay.inc')):
 s=(root/path).read_text();i=s.index('const auto guest_ped_proof=');j=s.index('ambient_peds.tick',i);proof=s[i:s.index('static GuestWorldHits',i)];k=s.index('if(placed&&ambient_ped_motion_safe',j);health=braces(s,k);k=s.index('[&](uint32_t h,uint32_t model,AmbientPedWitness& witness,bool suspend)->AmbientPedRetirement',k);release=braces(s,k)
 common=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <bit>
using namespace llmp_native;using namespace std::chrono_literals;
struct Mock{uint32_t handle=0x201,model=42,health=150;bool human=false,dead=false,seated=false,mission=false,known=false,ready=true,active=true,stable=true,write_effect=true,delete_effect=true;unsigned writes=0,deletes=0;Pose at{100,100,5,0};EntityPoolCut cut;};
Mock game;uint32_t out[7]{};
struct Other{bool uses_ped(uint32_t)const{return game.known;}bool owns(uint32_t)const{return game.known;}} objective_visuals, zombie;
Other& online_zombie_wave(){return zombie;}
struct Drivers{template<class... Ts>bool uses(Ts&&...)const{return false;}}traffic_drivers,traffic_passengers;int traffic_driver_ops=0,traffic_passenger_ops=0;
struct Avatar{uint32_t ped;};std::vector<Avatar> avatars;
struct Pool{template<class Read>bool unchanged(Read, const EntityPoolCut&)const{return game.stable;}} guest_ped_pool;
bool current_ped_model(uint32_t h,uint32_t m){return h==game.handle&&m==game.model&&!game.human;}
struct FakeClient{std::optional<uint16_t> desired=100;std::optional<uint16_t> host_ped_health(uint64_t,uint32_t,Clock::time_point)const{return desired;}}client;
'''
 native=(r'''
struct G{uint32_t ped=0x101;}g;struct C{} c;C* g_c=&c;
namespace natives{bool Find(C&,uint32_t){return game.ready;}}
constexpr uint32_t coords=0x2B5C06E6u,IS_CHAR_IN_ANY_CAR=0x71184DA3u,erase=0x14A7B0F6u,exists=0x46531797u,get_model=0x0A3D60CEu;
bool LLMPGuestRead(uint32_t,uint8_t*,uint32_t){return false;}
uint32_t Out(int i){return i;}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}float Float(uint32_t v){return std::bit_cast<float>(v);}
bool B(uint32_t id,std::initializer_list<uint32_t>){if(id==exists)return game.cut.contains(game.handle);if(id==0x37C85316u)return game.human;if(id==IS_CHAR_IN_ANY_CAR)return game.seated;if(id==0x6A6B4F18u)return game.dead;if(id==0x05801768u)return game.mission;return false;}
void N(uint32_t id,std::initializer_list<uint32_t> args){auto i=args.begin();if(id==coords){++i;out[*i++]=std::bit_cast<uint32_t>(game.at.x);out[*i++]=std::bit_cast<uint32_t>(game.at.y);out[*i]=std::bit_cast<uint32_t>(game.at.z);}else if(id==get_model){++i;out[*i]=game.model;}else if(id==0x4B6C2256u){++i;out[*i]=game.health;}else if(id==0x575E2880u){++i;++game.writes;if(game.write_effect)game.health=*i;}else if(id==erase){++game.deletes;if(game.delete_effect)game.cut.handles.erase(std::remove(game.cut.handles.begin(),game.cut.handles.end(),game.handle),game.cut.handles.end());}}
''' if mac else r'''
uint32_t me=0x101;bool windows_guest_read(uint32_t,uint8_t*,uint32_t){return false;}
namespace n{using Ped=int;struct Vector3{float x,y,z;};bool handler(uint32_t){return game.ready;}bool DoesCharExist(uint32_t h){return game.cut.contains(h);}bool IsCharInAnyCar(uint32_t){return game.seated;}bool IsCharDead(uint32_t){return game.dead;}template<class T>T invoke(uint32_t id,uint32_t){return T((id==0x05801768u&&game.mission)||(id==0x37C85316u&&game.human));}
void invoke(uint32_t,uint32_t,float* x,float* y,float* z){*x=game.at.x;*y=game.at.y;*z=game.at.z;}void invoke(uint32_t id,uint32_t,uint32_t* h){*h=id==0x0A3D60CEu?game.model:game.health;}void SetCharHealth(uint32_t,uint32_t v){++game.writes;if(game.write_effect)game.health=v;}void DeleteChar(Ped&){++game.deletes;if(game.delete_effect)game.cut.handles.erase(std::remove(game.cut.handles.begin(),game.cut.handles.end(),game.handle),game.cut.handles.end());}}
''')
 # avoid unused globals under strict compiler; these are mock state for exactly
 # the source fragments rather than release-time real handles.
 body=r'''
int main(){auto now=Clock::now();auto guest_ped_read_ready=[](){return game.ready;};auto guest_ped_active_ready=[](){return game.active&&game.ready;};auto guest_ped_cut=[](){return game.ready?game.cut:EntityPoolCut{};};
 game.cut.failure=PoolFailure::None;game.cut.pool=0x10000;game.cut.objects=0x20000;game.cut.flags=0x30000;game.cut.entry=0x100;game.cut.count=8;game.cut.handles={0x101,0x201};
'''+proof+r'''
 const uint32_t h=game.handle;WorldEntity e{};e.id=100;e.model=game.model;e.x=game.at.x;e.y=game.at.y;e.z=game.at.z;bool placed=true,ambient_ped_motion_safe=true;const bool world_targets=false;
 auto before=game.cut;before.handles.pop_back();AmbientPedWitness witness;
 auto allocate=[&](){witness={};return witness.allocate(e.id,before,game.cut,read_guest_ped(h,e.model),game.at,now);};
 auto apply=[&](){'''+health+r'''};auto release='''+release+r''';
 assert(allocate());apply();assert(game.writes==1&&game.health==100&&witness.confirmed(now));
 client.desired=120;apply();assert(game.writes==1&&!witness.confirmed(now));
 assert(allocate());game.known=true;apply();release(h,e.model,witness,false);assert(game.writes==1&&game.deletes==0);game.known=false;
 assert(allocate());game.human=true;apply();release(h,e.model,witness,false);assert(game.writes==1&&game.deletes==0);game.human=false;
 assert(allocate());game.cut.handles.back()+=1;apply();release(h,e.model,witness,false);assert(game.writes==1&&game.deletes==0);game.cut.handles.back()-=1;
 assert(allocate());game.stable=false;apply();release(h,e.model,witness,false);assert(game.writes==1&&game.deletes==0);game.stable=true;
 game.mission=true;assert(allocate());apply();assert(game.writes==1);game.mission=false;
 assert(allocate());game.ready=false;apply();release(h,e.model,witness,false);assert(game.writes==1&&game.deletes==0);game.ready=true;
 assert(allocate());client.desired={};apply();assert(game.writes==1);client.desired=120;
 assert(allocate());game.health=0xffffffffu;apply();assert(game.writes==1);game.health=100;
 assert(allocate());game.write_effect=false;apply();assert(game.writes==2&&!witness.confirmed(now));game.write_effect=true;
 assert(allocate());game.active=false;assert(release(h,e.model,witness,true)==AmbientPedRetirement::Resume&&game.deletes==0);assert(release(h,e.model,witness,false)==AmbientPedRetirement::Hold&&game.deletes==0);game.active=true;assert(release(h,e.model,witness,true)==AmbientPedRetirement::Resume&&game.deletes==0);
 assert(allocate());game.delete_effect=false;assert(release(h,e.model,witness,false)==AmbientPedRetirement::Hold&&game.deletes==1);assert(release(h,e.model,witness,false)==AmbientPedRetirement::Hold&&game.deletes==1);
 assert(allocate());game.delete_effect=true;assert(release(h,e.model,witness,false)==AmbientPedRetirement::Gone&&game.deletes==2);
 // Exercise the actual extracted retirement closure via the actual replica
 // state machine, including control loss and an unreadable long loading gap.
 AmbientPedVisuals visual;visual.capacity(2);unsigned allocations=0;WorldEntity record=e;record.owner=1;record.kind=WorldPed;record.op=WorldSpawn;record.flags=world_host_visual_ped;record.seen=now;
 auto make=[&](const WorldEntity& value){++allocations;auto pre=game.cut;game.cut.handles.push_back(h);AmbientPedWitness w;assert(w.allocate(value.id,pre,game.cut,read_guest_ped(h,value.model),game.at,now));return AmbientPedAllocation{h,false,w};};
 auto usable=[&](uint32_t h2,uint32_t m,AmbientPedWitness& w){return w.matches(read_guest_ped(h2,m),now);};auto move=[&](uint32_t h2,const WorldEntity& value,AmbientFootMotion&,AmbientPedWitness& w){return w.moved(value.id,read_guest_ped(h2,value.model),game.at,now);};
 auto frame=[&](bool allow,auto dt){now+=dt;record.seen=now;visual.tick(allow,1,{record},now,make,usable,move,release);};
 frame(true,1ms);assert(allocations==1&&visual.stats().live==1);game.active=false;frame(false,50ms);assert(visual.stats().quarantined==1&&game.deletes==2);frame(false,100ms);game.active=true;frame(true,100ms);assert(allocations==1&&visual.stats().live==1&&game.deletes==2);
 game.active=false;game.ready=false;frame(false,50ms);frame(false,500ms);game.ready=true;game.active=true;frame(true,50ms);assert(allocations==1&&visual.stats().quarantined==1&&game.deletes==2);game.cut.handles.pop_back();frame(true,50ms);assert(allocations==2&&visual.stats().live==1&&game.deletes==2);
 std::puts("Actual extracted native ped proof, health readback, control-loss same-handle resume, long-gap quarantine and owned release PASS");}
'''
 with tempfile.TemporaryDirectory() as d:
  f=pathlib.Path(d)/(('mac' if mac else 'win')+'.cpp');f.write_text(common+native+body);binary=f.with_suffix('');subprocess.run(['clang++','-std=c++20','-Wall','-Wextra','-Werror','-I'+str(header),str(f),'-o',str(binary)],check=True);subprocess.run([binary],check=True)
