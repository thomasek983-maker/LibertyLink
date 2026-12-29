// Compile-only fixture for our source inclusion; not the actual LPM engine or a gameplay test.
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include "../game-adapters/liberty-pro-max/llmp_zombie.h"
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <initializer_list>
#include <cstdarg>
#include <cstdio>
#include <atomic>
#include <string>
namespace recomp {std::atomic<int> g_key_down[256];}
namespace llmp_community {bool requested(){return false;}}
struct Ctx{uint32_t eax=1,ebx=2,ecx=3,edx=4,esi=5,edi=6,ebp=7,esp=0x10000;bool operator==(const Ctx&)const=default;};
uint32_t g_base=0;constexpr uint32_t kSize=0x400;bool Strings(){return true;}
Ctx ctx;Ctx* g_c=&ctx;
#include "../game-adapters/liberty-pro-max/llmp_host_car.h"
struct {uint32_t ped=0,player=0;bool menu=false;int weather=-1;std::string loading;} g;
namespace natives {constexpr uint32_t kCutsceneRunning=1;uint32_t Find(Ctx&,uint32_t){return 0;}}
// Inert compile-fixture guest dispatch; actual native IDs are checked in pinned adapter builds.
uint32_t CallGuest(Ctx&,uint32_t,std::initializer_list<uint32_t>){return 0;}
uint32_t N(uint32_t,std::initializer_list<uint32_t>){return 0;}
bool B(uint32_t,std::initializer_list<uint32_t>){return false;}
uint32_t Out(int){return 0;}uint32_t OutVal(int){return 0;}void Wr32(uint32_t,uint32_t){}
uint32_t Bits(float f){return llmp_native::fbits(f);}float Float(uint32_t x){return llmp_native::unbits(x);}
uint32_t ModelHash(const char* x){return llmp_native::model_hash(x);}uint32_t CurrentCar(){return 0;}
void WarnF(const char*,...){}
enum class Prot:uint8_t{None=0,R=1};struct {struct {bool IsCommitted(uint32_t)const{return false;}Prot QueryProt(uint32_t)const{return Prot::None;}} mem;} fixture_process;auto* g_proc=&fixture_process;uint8_t Rd8(uint32_t){return 0;}
bool TrainerAvatarFreeRoam(){return false;}
bool Pressed(uint8_t){return false;}
void OpenMenu(bool open){g.menu=open;}
int g_bank=0,g_line=0;constexpr int kLinesPerBank=64;
void Rect(float,float,float,float,unsigned,unsigned,unsigned,unsigned){}
void Text(float,float,const std::string&,float,unsigned,unsigned,unsigned){}
enum:uint32_t {GET_CHAR_HEADING=1,IS_MODEL_IN_CDIMAGE,REQUEST_MODEL,HAS_MODEL_LOADED,MARK_MODEL_AS_NO_LONGER_NEEDED,SET_CHAR_INVINCIBLE,CREATE_CAR,SET_CAR_HEADING,WARP_CHAR_INTO_CAR,SET_CAR_CAN_BE_DAMAGED,IS_CHAR_IN_ANY_CAR,GET_CAR_CHAR_IS_USING,GET_PLAYER_CHAR=0x511454A9u};
uint32_t g_strings=0;uint32_t PutString(uint32_t at,std::string_view,uint32_t){return at;}uint8_t fixture_guest[4096];void* GPtr(uint32_t){return fixture_guest;}
#include "../game-client/grandcoop/players.hpp"
#include "../game-client/grandcoop/mac_host.inc"
#include "../game-adapters/liberty-pro-max/llmp_native_frame.inc"
int main(){LLMPNativeFrame(false);LLMPNativeFrame(true);
 // A cutscene leaves every guest register as it was.
 const Ctx before=ctx;LLMPCutsceneKeepAlive(ctx);LLMPSessionKeepAlive();return ctx==before?0:1;}
