#!/usr/bin/env python3
"""Exercise the actual generated Mac dispatch and Windows native trainer using fake natives."""
import os,pathlib,subprocess,sys,tempfile
root=pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from patch_liberty_pro_max import transform
source=subprocess.check_output(['git','-C',sys.argv[1],'show','HEAD:src/trainer.cpp'],text=True)
mac=transform(source)
# All mutations use the central typed dispatch. Existing navigation stays local.
assert 'else if (it.act) {' in mac and 'if(TrainerMayAct(it.permission))it.act(0);' in mac
assert 'if(TrainerMayAct(it.permission))it.act(left ? -1 : 1);' in mac
assert 'if (!allow || llmp_native::trainer_network_active) return;' in mac
assert 'if(lan&&!trainer_was_network_active)ResetTrainerForLAN();' in mac
assert 'if (multiplayer_open||lan) return;' in mac
assert 'if(const uint32_t car=TrainerOwnVehicle())N(SET_CAR_FORWARD_SPEED' in mac
for label,cap in [('Heal + full armour','Heal'),('Fix + clean','Vehicle'),('Stop vehicle','Vehicle'),('Equip unarmed','Unarmed')]:
    line=mac.split('Action("'+label+'"',1)[1].split('));',1)[0]
    assert 'TrainerPermissionKind::'+cap in line,(label,line)
policy=mac.split('uint32_t TrainerOwnVehicle() {',1)[1].split('// --- Actions.',1)[0]
policy='uint32_t TrainerOwnVehicle() {'+policy
item=mac.split('struct Item {',1)[1].split('\n};',1)[0]
dispatch=mac.split('void MenuFrame(bool toggle, bool allow) {',1)[1].split('// --- The quick keys',1)[0]
mac_test=r'''
#include "llmp_trainer_policy.h"
#include <cassert>
#include <chrono>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <cstring>
namespace llmp_native {
 inline bool trainer_network_active=true;
 inline uint16_t trainer_session_rights=0;inline uint32_t trainer_local_vehicle=0;
 inline bool czech_ui(){return false;}
 struct AvatarChoice{const char* model;};inline constexpr AvatarChoice avatar_choices[]={{""},{"IG_ROMAN"}};
 inline uint32_t avatar_hash(const char*){return 42;}
 using Clock=std::chrono::steady_clock;
}
using namespace llmp_native;
struct State {uint32_t ped=9,player=1;std::string loading;bool menu=true;std::vector<int> pages{0};std::unordered_map<int,int> cursor;} g;
static int context=0;static int* g_c=&context;
static uint32_t car=11,driver=9,output=0,missing=0;
static bool mission=false,vehicle_exists=true,ped_exists=true,dead=false,fade=false;static uint32_t interior=0;
constexpr uint32_t IS_CHAR_IN_ANY_CAR=0x71184DA3,GET_CAR_CHAR_IS_USING=0x21CC647F,GET_PLAYER_CHAR=0x511454A9,IS_MODEL_IN_CDIMAGE=0x771C2838,HAS_MODEL_LOADED=0x4E61480A;
static std::vector<uint32_t> reads;
// Symbols the current generated policy section references (Community gate,
// minigame gate, dirt native, float bit casts). Inert in this fixture.
namespace llmp_community {static bool requested(){return false;}}
static bool minigame_active(){return false;}
constexpr uint32_t SET_VEHICLE_DIRT_LEVEL=0x02A57428u;
static uint32_t Bits(float f){uint32_t b;std::memcpy(&b,&f,4);return b;}
static float Float(uint32_t b){float f;std::memcpy(&f,&b,4);return f;}
constexpr uint32_t CHANGE_CAR_COLOUR=0x06441EAFu;
static uint32_t car_id(uint32_t model){return model?1u:0u;}
static void Say(const std::string&);
namespace natives {static bool Find(int&,uint32_t h){return h!=missing;}}
static uint32_t CurrentCar(){return car;}
static bool B(uint32_t h,std::initializer_list<uint32_t>){
 switch(h){case 0x67A42263:return vehicle_exists;case 0x2BC64736:return mission;
 case 0x46531797:return ped_exists;case 0x6A6B4F18:return dead;case 0x59EE3A11:return fade;case IS_MODEL_IN_CDIMAGE:case HAS_MODEL_LOADED:case 0x0E2438E5u:return true;default:return false;}
}
static uint32_t Out(int){return 1;}static uint32_t OutVal(int){return output;}static void Wr32(uint32_t,uint32_t v){output=v;}
static void N(uint32_t h,std::initializer_list<uint32_t>){reads.push_back(h);if(h==0x22457083u)output=driver;if(h==0x028227F7u)output=interior;if(h==GET_PLAYER_CHAR)output=g.ped;if(h==0x0A3D60CEu)output=123;}
''' + policy + '\nstruct Item {' + item + '\n};\n' + r'''
static float trainer_open_amount=0;static Clock::time_point trainer_last_draw{};
constexpr int VK_UP=1,VK_DOWN=2,VK_LEFT=3,VK_RIGHT=4,VK_RETURN=5,VK_BACK=6;
static int key=VK_RETURN,calls=0,notices=0;
static TrainerPermissionKind kind=TrainerPermissionKind::OfflineOnly;
static int page=-1;
static bool Repeat(int k){return k==key;}static bool Pressed(int k){return k==key;}
static void OpenMenu(bool on){g.menu=on;}static void Say(const std::string&){++notices;}
static std::vector<Item> PageItems(int){return {{"test","",[](int){++calls;},page,kind}};}
static void DrawMenu(int,const std::vector<Item>&,int){}
void MenuFrame(bool toggle,bool allow){
''' + dispatch + r'''
int main(){
 using K=TrainerPermissionKind;
 auto audit=TrainerLocalAvatarAudit();assert(audit.swap_registered&&audit.sample.owned&&audit.sample.model_valid&&audit.sample.model_loaded&&!audit.mutation_allowed());
 for(auto h:reads)assert(h==GET_PLAYER_CHAR||h==0x0A3D60CEu||h==0x028227F7u);reads.clear();
 missing=local_avatar_swap_hash;audit=TrainerLocalAvatarAudit();assert(!audit.swap_registered&&!audit.read_sample&&!audit.mutation_allowed()&&reads.empty());missing=0;
 trainer_local_vehicle=car;trainer_session_rights=7;
 assert(TrainerOwnVehicle()==car&&TrainerMayAct(K::Vehicle)&&TrainerMayAct(K::Heal)&&TrainerMayAct(K::Unarmed));
 kind=K::OfflineOnly;MenuFrame(false,true);assert(calls==0&&notices==1);
 kind=K::Heal;trainer_session_rights=0;MenuFrame(false,true);assert(calls==0&&notices==2);
 trainer_session_rights=1;MenuFrame(false,true);assert(calls==1);
 trainer_session_rights=7;mission=true;MenuFrame(false,true);assert(calls==1);
 mission=false;interior=1;MenuFrame(false,true);assert(calls==1);interior=0;
 g.loading="queued";MenuFrame(false,true);assert(calls==1);g.loading.clear();
 mission=false;missing=0x2BC64736u;MenuFrame(false,true);assert(calls==1);missing=0;
 kind=K::Vehicle;driver=7;MenuFrame(false,true);assert(calls==1);driver=9;
 trainer_local_vehicle=0;MenuFrame(false,true);assert(calls==1);trainer_local_vehicle=car;
 vehicle_exists=false;MenuFrame(false,true);assert(calls==1);vehicle_exists=true;
 MenuFrame(false,true);assert(calls==2);
 kind=K::Unarmed;trainer_session_rights=0;key=VK_LEFT;MenuFrame(false,true);assert(calls==2);
 key=VK_RETURN;kind=K::Cosmetic;MenuFrame(false,true);assert(calls==3);
 kind=K::OfflineOnly;page=2;MenuFrame(false,true);assert(g.pages.back()==2&&calls==3);
 trainer_network_active=false;page=-1;MenuFrame(false,true);assert(calls==4);
}
'''
win=(root/'game-client/native_crossplay.inc').read_text()
trainer='struct WindowsTrainer {'+win.split('struct WindowsTrainer {',1)[1].split('\n};',1)[0]+'\n};'
win_test=r'''
#include "llmp_menu.h"
#include "llmp_trainer_ui.h"
#include "llmp_trainer_policy.h"
#include <cassert>
#include <set>
#include <type_traits>
namespace n {
 using Ped=uint32_t;
 struct Vector3 {float x=0,y=0,z=0;};
 static bool mission=false,dead=false,exists=true,vehicle_exists=true;static uint32_t interior=0;static bool model_ok=true,ragdoll=false;
 static uint32_t miss=0,car=11,driver=9;
 static std::vector<uint32_t> mutations;
 bool handler(uint32_t h){return h!=miss;}
 template<class T=void,class... A> T invoke(uint32_t hash,A...){
  if constexpr(std::is_same_v<T,bool>){
   if(hash==0x2BC64736u)return mission;
   return false;
  } else if constexpr(!std::is_void_v<T>){return T{};}
  else mutations.push_back(hash);
 }
 bool DoesCharExist(uint32_t p){return exists&&p==9;}
 uint32_t GetPlayerChar(uint32_t){return 9;}
 uint32_t GetCharModel(uint32_t){return 123;}
 bool IsCharDead(uint32_t){return dead;}
 bool IsCharInAnyCar(uint32_t){return car!=0;}
 uint32_t StoreCarCharIsInNoSave(uint32_t){return car;}
 bool DoesVehicleExist(uint32_t h){return vehicle_exists&&h==car;}
 uint32_t GetCarModel(uint32_t){return 123;}
 uint32_t GetDriverOfCar(uint32_t){return driver;}
 void invoke(uint32_t hash,uint32_t,uint32_t* out){if(hash==0x028227F7u){*out=interior;}else mutations.push_back(hash);}
 bool IsModelInCdimage(uint32_t){return model_ok;}
 bool IsThisModelAPed(uint32_t){return model_ok;}
 bool IsPedRagdoll(uint32_t){return ragdoll;}
 void RequestModel(uint32_t){}
 bool HasModelLoaded(uint32_t){return true;}
 float GetCharHeading(uint32_t){return 0;}
 uint32_t CreateCar(uint32_t,Vector3){return car;}
 void WarpCharIntoCar(uint32_t,uint32_t){}
 void MarkModelAsNoLongerNeeded(uint32_t){mutations.push_back(0xf000);}
 // Colour/cleaning actions of the current generated trainer; recorded as mutations.
 void GetCarColours(uint32_t,int32_t& a,int32_t& b){a=b=0;}
 void ChangeCarColour(uint32_t,int32_t,int32_t){mutations.push_back(0x06441EAFu);}
}
static bool llmp_community_requested(){return false;}
static bool minigame_active(){return false;}
''' + trainer + r'''
using namespace llmp_native;
int main(){
 using T=WindowsTrainer;
 T t;
 auto act=[&](int a,bool lan=true,int dir=0){T::Row r;r.action=a;t.act(r,dir,9,1,lan);};
 auto expect=[&](std::initializer_list<uint32_t> events){assert(n::mutations==std::vector<uint32_t>(events));n::mutations.clear();};
 trainer_local_vehicle=11;trainer_session_rights=0;
 n::car=0;act(T::AvatarAuditCheck);expect({});assert(t.notice.find("safe restore unproved")!=std::string::npos);n::car=11;
 n::miss=local_avatar_swap_hash;act(T::AvatarAuditCheck);expect({});assert(t.notice.find("native missing")!=std::string::npos);n::miss=0;
 for(int a=T::God;a<=T::NormalTime;a++){if(a!=T::ChooseAvatar)act(a);}expect({});
 trainer_session_rights=aclAll;
 for(int a=T::God;a<=T::NormalTime;a++){if(a!=T::ChooseAvatar&&a!=T::Heal&&a!=T::FixCar&&a!=T::StopVehicle&&a!=T::Unarmed)act(a);}expect({});
 trainer_session_rights=aclHeal;act(T::Heal);expect({0x575E2880,0x1C623537});
 act(T::FixCar);expect({});
 trainer_session_rights=aclVehicle;
 act(T::FixCar);expect({0x3D562F78,0x02A57428});act(T::StopVehicle);expect({0x65BB0060});
 act(T::Heal);expect({});
 n::driver=7;act(T::FixCar);expect({});n::driver=9;
 trainer_local_vehicle=0;act(T::StopVehicle);expect({});trainer_local_vehicle=11;
 n::vehicle_exists=false;act(T::FixCar);expect({});n::vehicle_exists=true;
 trainer_session_rights=aclUnarmed;act(T::Unarmed);expect({0x6CF44DD6});
 act(T::Unarmed,true,1);expect({});
 trainer_session_rights=aclAll;n::mission=true;act(T::Heal);act(T::FixCar);act(T::Unarmed);expect({});n::mission=false;
 n::miss=0x2BC64736u;act(T::Heal);expect({});n::miss=0;
 n::dead=true;act(T::Heal);expect({});n::dead=false;
 n::interior=1;act(T::Heal);expect({});n::interior=0;
 trainer_session_rights=aclAvatar;n::car=0;avatar_preference.observe(42,true);T::Row avatar;avatar.action=T::ChooseAvatar;avatar.arg=1;
 n::model_ok=false;t.act(avatar,0,9,1,true);assert(avatar_preference.session_selected==0);expect({});n::model_ok=true;
 t.loading="queued";t.act(avatar,0,9,1,true);assert(avatar_preference.session_selected==0);expect({});t.loading.clear();
 n::ragdoll=true;t.act(avatar,0,9,1,true);assert(avatar_preference.session_selected==0);expect({});n::ragdoll=false;
 t.act(avatar,0,9,1,true);assert(avatar_preference.session_selected==1);expect({});
 avatar_preference.observe(42,false);assert(avatar_preference.session_selected==0);n::car=11;
 trainer_session_rights=0;act(T::Heal,false);expect({0x575E2880,0x1C623537});
 act(T::God,false);expect({0x2A58578B,0x76F25B4B});
 act(T::CarGod,false);expect({0x137C35BA,0x394E733E,0x4727446B});
 t.loading_model=55;t.loading="queued";
 t.reset_for_multiplayer(9,1);
 expect({0x2A58578B,0x76F25B4B,0x137C35BA,0x394E733E,0x4727446B,0xf000});
 assert(!t.god&&!t.car_god&&!t.protected_car&&!t.protected_ped&&!t.loading_model);
}
'''
with tempfile.TemporaryDirectory() as temporary:
    temp=pathlib.Path(temporary)
    for name,src in [('mac',mac_test),('windows',win_test)]:
        path=temp/(name+'.cpp');path.write_text(src);exe=temp/name
        subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-I'+str(root/'game-adapters/liberty-pro-max'),str(path),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
print('Mac central menu and Windows native trainer actual dispatch fixtures passed')
