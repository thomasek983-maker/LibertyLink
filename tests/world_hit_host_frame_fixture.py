#!/usr/bin/env python3
# The exact host callback that hurts a person, cut out of both native frames.
# Pool, natives and the published record are mocks; no game is involved.
import os,pathlib,subprocess,tempfile
ROOT=pathlib.Path(__file__).resolve().parents[1]
def callback(path):
 s=(ROOT/path).read_text();i=s.index('[&](const WorldHit& hit)->bool{');j=s.index('{',i)+1;d=1
 while d:d+=(s[j]=='{')-(s[j]=='}');j+=1
 return s[i:j]
COMMON=r'''
#include "llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <bit>
using namespace llmp_native;
struct Game{uint32_t model=42,health=100,taken=0,pool=100;bool there=true,exists=true,human=false,mission=false,seated=false,dead=false,ours=false,stable=true,immune=false,vanish=false,ready=true,late_menu=false,late_move=false,post_pool=false,post_unreadable=false;unsigned hits=0,reads=0;Pose at{110,100,5,0};}game;
struct Published{uint32_t handle,model;EntityPoolLayout pool{100,200,300,4,256};Pose pose{110,100,5,0};};std::optional<Published> record;
struct World{std::optional<Published> published_ped_proof(uint64_t id,Clock::time_point)const{return id==70?record:std::nullopt;}}host_world;
struct Pool{template<class R>EntityPoolCut memory_cut(R,uint32_t)const{EntityPoolCut c;c.failure=PoolFailure::None;c.pool=game.pool;c.objects=200;c.flags=300;c.count=4;c.entry=256;c.handles={0x101};if(game.there)c.handles.push_back(0x201);return c;}template<class R>bool unchanged(R,const EntityPoolCut&)const{return game.stable;}}host_ped_pool;
Remote fresh_peer(){Remote p{};p.id=5;p.goal={100,100,5,0};p.seen=Clock::now();return p;}
WorldEntity fresh_body(){WorldEntity e{};e.id=e.owner=5;e.kind=WorldPlayer;e.op=WorldSpawn;e.model=123;e.health=100;e.x=100;e.y=100;e.z=5;e.seen=Clock::now();return e;}
struct FakeClient{std::vector<Remote> peers{fresh_peer()};WorldEntity meta=fresh_body();const WorldEntity* world_entity(uint64_t id){return id==meta.id?&meta:nullptr;}}client;
bool hit_local_ready(){return game.ready;}
uint32_t read_health(){++game.reads;if(game.reads==1){if(game.late_menu)game.ready=false;if(game.late_move)game.at.x+=4;}else{if(game.post_pool)game.pool+=1;if(game.post_unreadable)return 0xffffffffu;}return game.health;}
bool known_ped(uint32_t){return game.ours;}
bool flag(uint32_t id){switch(id){case 0x46531797u:return game.exists;case 0x37C85316u:return game.human;case 0x05801768u:return game.mission;case 0x71184DA3u:return game.seated;case 0x6A6B4F18u:return game.dead;default:assert(false);return false;}}
void hurt(uint32_t h,uint32_t d){assert(h==0x201);++game.hits;game.taken=d;if(!game.immune){game.dead=d>=game.health;game.health=game.dead?0:game.health-d;}if(game.vanish)game.there=false;}
'''
MAC=r'''
struct G{uint32_t ped=0x101;}g;uint32_t out[8]{};bool LLMPGuestRead(uint32_t,uint8_t*,uint32_t){return false;}
constexpr uint32_t exists=0x46531797u,get_model=0x0A3D60CEu,coords=0x2B5C06E6u,IS_CHAR_IN_ANY_CAR=0x71184DA3u;
uint32_t Out(int i){return i;}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}float Float(uint32_t v){return std::bit_cast<float>(v);}
bool B(uint32_t id,std::initializer_list<uint32_t>){return flag(id);}
void N(uint32_t id,std::initializer_list<uint32_t> a){const auto* v=a.begin();if(id==coords){out[v[1]]=std::bit_cast<uint32_t>(game.at.x);out[v[2]]=std::bit_cast<uint32_t>(game.at.y);out[v[3]]=std::bit_cast<uint32_t>(game.at.z);}else if(id==get_model)out[v[1]]=game.model;else if(id==0x4B6C2256u)out[v[1]]=read_health();else{assert(id==0x6045426Eu&&v[2]==1);hurt(v[0],v[1]);}}
'''
WIN=r'''
uint32_t me=0x101;bool windows_guest_read(uint32_t,uint8_t*,uint32_t){return false;}
namespace n{using Ped=int;struct Vector3{float x,y,z;};bool DoesCharExist(uint32_t){return game.exists;}bool IsCharInAnyCar(uint32_t){return game.seated;}bool IsCharDead(uint32_t){return game.dead;}
template<class T>T invoke(uint32_t id,uint32_t){return T(flag(id));}void invoke(uint32_t,uint32_t,float* x,float* y,float* z){*x=game.at.x;*y=game.at.y;*z=game.at.z;}
void invoke(uint32_t id,uint32_t,uint32_t* v){*v=id==0x0A3D60CEu?game.model:read_health();}void invoke(uint32_t id,uint32_t h,uint32_t d,bool on){assert(id==0x6045426Eu&&on);hurt(h,d);}}
'''
MAIN=r'''
int main(){auto now=Clock::now();auto apply=@;
 const WorldHit hit{5,9,70,4,10,42,30,0};auto again=[&]{game={};record=Published{0x201,42};client.peers={fresh_peer()};client.meta=fresh_body();now=Clock::now();};
 again();assert(apply(hit)&&game.hits==1&&game.taken==30&&game.health==70);auto lethal=hit;lethal.damage=200;assert(apply(lethal)&&game.dead);assert(!apply(hit)&&game.hits==2);
 again();game.immune=true;assert(!apply(hit)&&game.hits==1);again();game.vanish=true;assert(!apply(hit)&&game.hits==1); // tried, never claimed
 unsigned n=0;auto refuse=[&](auto edit){again();edit();assert(!apply(hit)&&!game.hits);++n;};
 refuse([&]{record.reset();});refuse([&]{record->model=43;});refuse([&]{record->handle=0x101;});refuse([&]{game.there=false;});refuse([&]{game.exists=false;});refuse([&]{game.model=43;});
 refuse([&]{game.human=true;});refuse([&]{game.mission=true;});refuse([&]{game.seated=true;});refuse([&]{game.dead=true;});refuse([&]{game.ours=true;});refuse([&]{game.stable=false;});
 refuse([&]{game.at.x=161;});refuse([&]{game.at.x=std::nanf("");});refuse([&]{game.health=0xffffffffu;});refuse([&]{client.peers.clear();});refuse([&]{client.peers[0].goal.car=5;});refuse([&]{client.peers[0].seen-=std::chrono::seconds(1);});
 refuse([&]{game.pool=200;});refuse([&]{game.at.x=114;});refuse([&]{game.ready=false;});refuse([&]{game.late_menu=true;});refuse([&]{game.late_move=true;});refuse([&]{client.meta.seen-=std::chrono::seconds(1);});refuse([&]{client.meta.state=world_player_motion_stale;});refuse([&]{client.meta.state=64;});refuse([&]{client.meta.health=0;});refuse([&]{client.peers.push_back(client.peers.front());});
 again();game.post_pool=true;assert(!apply(hit)&&game.hits==1);again();game.post_unreadable=true;assert(!apply(lethal)&&game.hits==1);
 return n==28?0:1;}
'''
for native,path in ((MAC,'game-adapters/liberty-pro-max/llmp_native_frame.inc'),(WIN,'game-client/native_crossplay.inc')):
 with tempfile.TemporaryDirectory(prefix='ll-world-hit-') as d:
  d=pathlib.Path(d);(d/'t.cpp').write_text(COMMON+native+MAIN.replace('@',callback(path)))
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-I',str(ROOT/'game-adapters/liberty-pro-max'),str(d/'t.cpp'),'-o',str(d/'t')],check=True);subprocess.run([str(d/'t')],check=True,timeout=20)
 print(path+': only the exact living pedestrian is hurt; 28 refusals; no unproven success PASS')
