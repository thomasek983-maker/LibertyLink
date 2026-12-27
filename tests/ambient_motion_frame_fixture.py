#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Actual ambient ped mover/proof/release callbacks + replica lifecycle; mocks only.
import pathlib,subprocess,tempfile,sys
R=pathlib.Path(__file__).resolve().parents[1]
def brace(s,i):
 j=s.index('{',i)+1;d=1
 while d:d+=(s[j]=='{')-(s[j]=='}');j+=1
 return s[i:j]
COMMON=r'''
#include "llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <bit>
using namespace llmp_native;using namespace std::chrono_literals;
struct Mock{uint32_t handle=0x201,model=42;bool human=false,dead=false,seated=false,mission=false,known=false,ready=true,active=true,stable=true,heading_effect=true,heading_read=true;unsigned tasks=0,clears=0,freezes=0,thaws=0,deletes=0;uint32_t mode=0;Pose at{100,100,5,0},target{};EntityPoolCut cut;};Mock game;uint32_t out[7]{};
struct Other{bool uses_ped(uint32_t)const{return game.known;}bool owns(uint32_t)const{return game.known;}} objective_visuals,zombie;Other& online_zombie_wave(){return zombie;}
struct Drivers{template<class... Ts>bool uses(Ts&&...)const{return false;}}traffic_drivers,traffic_passengers;int traffic_driver_ops=0,traffic_passenger_ops=0;
struct Avatar{uint32_t ped;};std::vector<Avatar> avatars;
struct Pool{template<class Read>bool unchanged(Read,const EntityPoolCut&)const{return game.stable;}} guest_ped_pool;
bool current_ped_model(uint32_t h,uint32_t m){return h==game.handle&&m==game.model&&!game.human;}
void task(Pose p,uint32_t mode,uint32_t duration){assert(duration==700);game.target=p;game.mode=mode;++game.tasks;}
void hold(bool on){on?++game.freezes:++game.thaws;}
void erase_handle(){++game.deletes;game.cut.handles.erase(std::remove(game.cut.handles.begin(),game.cut.handles.end(),game.handle),game.cut.handles.end());}
'''
MAC=r'''
struct G{uint32_t ped=0x101;}g;struct C{} c;C* g_c=&c;
namespace natives{bool Find(C&,uint32_t){return game.ready;}}
constexpr uint32_t coords=0x2B5C06E6u,IS_CHAR_IN_ANY_CAR=0x71184DA3u,erase=0x0E3B49BFu,exists=0x46531797u,get_model=0x0A3D60CEu,freeze=0x20266A86,heading=0x46B5523B,move=0x57C758F0,GET_CHAR_HEADING=0x057A3AC7u;
bool LLMPGuestRead(uint32_t,uint8_t*,uint32_t){return false;}
uint32_t Out(int i){return i;}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}float Float(uint32_t v){return std::bit_cast<float>(v);}uint32_t Bits(float v){return std::bit_cast<uint32_t>(v);}
bool B(uint32_t id,std::initializer_list<uint32_t>){if(id==exists)return game.cut.contains(game.handle);if(id==0x37C85316u)return game.human;if(id==IS_CHAR_IN_ANY_CAR)return game.seated;if(id==0x6A6B4F18u)return game.dead;if(id==0x05801768u)return game.mission;return false;}
void N(uint32_t id,std::initializer_list<uint32_t> args){auto v=args.begin();if(id==coords){out[v[1]]=Bits(game.at.x);out[v[2]]=Bits(game.at.y);out[v[3]]=Bits(game.at.z);}else if(id==GET_CHAR_HEADING){if(game.heading_read)out[v[1]]=Bits(game.at.h);}else if(id==get_model){out[v[1]]=game.model;}else if(id==freeze)hold(v[1]!=0);else if(id==0x19591255u)task({Float(v[1]),Float(v[2]),Float(v[3]),0},v[4],v[5]);else if(id==0x4AB470F3u)++game.clears;else if(id==heading){if(game.heading_effect)game.at.h=Float(v[1]);}else if(id==move){game.at.x=Float(v[1]);game.at.y=Float(v[2]);game.at.z=Float(v[3]);}else if(id==erase)erase_handle();}
'''
WIN=r'''
uint32_t me=0x101;bool windows_guest_read(uint32_t,uint8_t*,uint32_t){return false;}
namespace n{using Ped=int;struct Vector3{float x,y,z;};enum class MoveState:uint32_t{};bool handler(uint32_t){return game.ready;}bool DoesCharExist(uint32_t h){return game.cut.contains(h);}bool IsCharInAnyCar(uint32_t){return game.seated;}bool IsCharDead(uint32_t){return game.dead;}template<class T>T invoke(uint32_t id,uint32_t){return T((id==0x05801768u&&game.mission)||(id==0x37C85316u&&game.human));}
void invoke(uint32_t,uint32_t,float* x,float* y,float* z){*x=game.at.x;*y=game.at.y;*z=game.at.z;}void invoke(uint32_t,uint32_t,uint32_t* h){*h=game.model;}void invoke(uint32_t,uint32_t,float* h){if(game.heading_read)*h=game.at.h;}void FreezeCharPosition(uint32_t,bool on){hold(on);}void TaskGoStraightToCoord(uint32_t,Vector3 p,MoveState m,uint32_t d){task({p.x,p.y,p.z,0},uint32_t(m),d);}void ClearCharTasks(uint32_t){++game.clears;}void SetCharHeading(uint32_t,float h){if(game.heading_effect)game.at.h=h;}void SetCharCoordinatesNoOffset(uint32_t,Vector3 p){game.at.x=p.x;game.at.y=p.y;game.at.z=p.z;}void DeleteChar(Ped&){erase_handle();}}
'''
MAIN=r'''
int main(){auto now=Clock::now();auto guest_ped_read_ready=[](){return game.ready;};auto guest_ped_active_ready=[](){return game.active&&game.ready;};auto guest_ped_cut=[](){return game.ready?game.cut:EntityPoolCut{};};
 game.cut.failure=PoolFailure::None;game.cut.pool=0x10000;game.cut.objects=0x20000;game.cut.flags=0x30000;game.cut.entry=0x100;game.cut.count=8;game.cut.handles={0x101};
 @PROOF@
 bool ambient_ped_motion_safe=true;auto mover=@MOVE@;auto release=@RELEASE@;
 AmbientPedVisuals visual;unsigned allocated=0;WorldEntity e{};e.id=100;e.owner=1;e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=game.model;e.x=game.at.x;e.y=game.at.y;e.z=game.at.z;e.vx=2;e.seen=now;
 auto make=[&](const WorldEntity& value){++allocated;auto pre=game.cut;game.cut.handles.push_back(game.handle);AmbientPedWitness w;assert(w.allocate(value.id,pre,game.cut,read_guest_ped(game.handle,value.model),game.at,now));return AmbientPedAllocation{game.handle,false,w};};
 auto usable=[&](uint32_t h,uint32_t m,AmbientPedWitness& w){return w.matches(read_guest_ped(h,m),now);};auto frame=[&](bool allow){visual.tick(allow,1,{e},now,make,usable,mover,release);};
#ifdef CHECK_HEADING
 e.vx=0;e.heading=90;game.heading_effect=false;frame(true);assert(allocated==1&&game.tasks==0&&visual.stats().live==0);
 game.heading_effect=true;now+=20ms;e.seen=now;frame(true);assert(allocated==1&&visual.stats().live==1&&game.at.h==90);
 game.heading_read=false;now+=20ms;e.seen=now;frame(true);assert(visual.stats().live==0);game.heading_read=true;now+=20ms;e.seen=now;frame(true);assert(visual.stats().live==1);
 // The interpolated native frame is confirmed, but the newer host angle
 // is not yet reached; do not credit it as the whole raw record.
 e.heading=-90;now+=20ms;e.seen=now;frame(true);assert(visual.stats().live==0&&!ambient_heading_matches(game.at.h,e.heading));
 for(int i=0;i<8;++i){now+=100ms;e.seen=now;frame(true);}assert(visual.stats().live==1&&ambient_heading_matches(game.at.h,e.heading));
#else
 frame(true);assert(game.tasks==1&&game.mode==2&&game.target.x>e.x);now+=10ms;game.active=false;frame(false);assert(visual.stats().quarantined==1&&game.clears==0);now+=10ms;game.active=true;e.seen=now;e.vx=-2;frame(true);assert(allocated==1&&game.tasks==2&&game.clears==1&&game.target.x<e.x);
 // No new task if the replica became seated or foreign during the gap.
 now+=10ms;game.active=false;frame(false);now+=10ms;game.active=true;game.seated=true;e.seen=now;e.vx=5;frame(true);assert(game.tasks==2&&game.clears==1&&visual.stats().live==0);
#endif
}
'''
for label,path,native in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',MAC),('Windows','game-client/native_crossplay.inc',WIN)]:
 if any(i in ('Mac','Windows') for i in sys.argv[1:]) and label not in sys.argv[1:]:continue
 s=(R/path).read_text();i=s.index('const auto guest_ped_proof=');proof=s[i:s.index('static GuestWorldHits',i)];i=s.index('[&](uint32_t h,const WorldEntity& e,AmbientFootMotion& motion,AmbientPedWitness& witness)->bool{',i);move=s[i:s.index('if(placed&&world_targets)',i)]+'return placed;}';i=s.index('[&](uint32_t h,uint32_t model,AmbientPedWitness& witness,bool suspend)->AmbientPedRetirement',i);release=brace(s,i)
 for scenario in (['heading'] if 'heading' in sys.argv[1:] else ['resume'] if 'resume' in sys.argv[1:] else ['resume','heading']):
  with tempfile.TemporaryDirectory() as d:
   p=pathlib.Path(d)/'fixture.cpp';p.write_text(COMMON+native+MAIN.replace('@PROOF@',proof).replace('@MOVE@',move).replace('@RELEASE@',release));exe=p.with_suffix('');subprocess.run(['clang++','-std=c++20',*(['-DCHECK_HEADING'] if scenario=='heading' else []),'-Wall','-Wextra','-Werror','-I'+str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
  print(label,scenario,'actual native ambient pose/task PASS')
