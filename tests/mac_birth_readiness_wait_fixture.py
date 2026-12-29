#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual generated pinned WAIT/preflight source and startup guard, inert ABI."""
from pathlib import Path
import os,subprocess,tempfile,sys
R=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(R/'tools'))
import patch_liberty_pro_max as mac
from verify_upstream import verify
lpm=Path(sys.argv[1]);verify(lpm,'macos')
gen=mac.transform((lpm/'src/trainer.cpp').read_text())
main=mac.transform_community_startup((lpm/'src/main.cpp').read_text())
def body(name):
 a=gen.index(name);b=gen.index('\n}',a)+2;return gen[a:b]
on=body('bool On() {')
helper=body('void LLMPMacBirthReadinessWait(Ctx& c) {')
wait=body('void f_00625750(Ctx& c) {')
line=next(x for x in main.splitlines() if 'private offline QA configuration refused' in x)
assert main.index(line)<main.index('switch(llmp_community::startup')
assert wait.index('f_00625750_lifted(c);')<wait.index('if(LLMPMacBirthReadinessFlag())')<wait.index('if (llmp_native::enabled())')<wait.index('if (!On()')<wait.index('thread %08X')<wait.index('RunTrainer(c);')
assert not any(x in helper for x in ('Strings();','RunTrainer(c);','Frame();','WarnF('))
cpp=r'''
#include "llmp_mac_birth_readiness_config.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <utility>
#include <string_view>
#include <chrono>
#include <initializer_list>
#define TARGET_OS_IPHONE 0
struct Ctx{uint32_t eax=1,ebx=2,ecx=3,edx=4,esi=5,edi=6,ebp=7,esp=0x50000;};
Ctx* g_c=nullptr;uint32_t g_base=11,g_main_frame=1,g_ran_frame=~0u;
constexpr uint32_t kSize=0xc0,kCurrentThread=0x1234,kFindPlayerPed=0x5678,GET_PLAYER_ID=1,CONVERT_INT_TO_PLAYERINDEX=2,GET_PLAYER_CHAR=3;
int lifted=0,normal=0,logs=0,reads=0,finds=0,natives_called=0,internal=0,frames=0;
bool writable=true,thread_valid=true,changed=false,cutscene=false;
enum class Prot:uint8_t{RW=3,R=1};
struct{struct{bool IsCommitted(uint32_t)const{return true;}Prot QueryProt(uint32_t)const{return writable?Prot::RW:Prot::R;}}mem;}proc;[[maybe_unused]] auto* g_proc=&proc;
bool LLMPMacBirthReadinessFlag(){return llmp_mac_birth_readiness::requested();}
bool LLMPMacBirthProfileFlags(){return llmp_mac_birth_readiness::valid_process_flags();}
bool OptionOn(const char*,bool){return true;} // normal trainer negative control only
namespace llmp_community{bool requested(){return std::getenv("LLMP_COMMUNITY_ISOLATED_ROOT")!=nullptr;}struct Mailbox{bool admitted(){return true;}};Mailbox mailbox(){return {};}}
namespace llmp_native{bool enabled(){return std::getenv("LLMP_NATIVE_HOST")!=nullptr;}using Clock=std::chrono::steady_clock;struct Observation{void observe(std::string_view,Clock::time_point){assert(false&&"normal network observation");}};Observation mission_observation(){return {};}}
bool LLMPGuestRead(uint32_t at,uint8_t* b,uint32_t n){assert(at==kCurrentThread&&n==4);++reads;if(!thread_valid)return false;std::memset(b,0,4);b[0]=changed&&reads>1?2:1;return true;}
uint32_t Rd32(uint32_t at){assert(at==kCurrentThread);return 123;}const char* GPtr(uint32_t){return "normal";}
namespace natives{constexpr uint32_t kCutsceneRunning=0x999;bool Find(Ctx& c,uint32_t h){assert(&c==g_c&&h>=1&&h<=3);++finds;c.esi=100;return true;}}
uint32_t CallGuest(Ctx& c,uint32_t h,std::initializer_list<uint32_t>){assert(&c==g_c);++internal;c.eax=200;return h==kFindPlayerPed?99:h==natives::kCutsceneRunning?unsigned(cutscene):0;}
uint32_t out=0;uint32_t Out(int i){return g_base+0xa0+4u*unsigned(i);}
void Wr32(uint32_t at,uint32_t value){assert(at==Out(6)&&g_c);out=value;}
uint32_t OutVal(int i){assert(i==6);return out;}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> a){assert(g_c);++natives_called;if(h==GET_PLAYER_ID){assert(a.size()==0);return 1;}if(h==CONVERT_INT_TO_PLAYERINDEX){assert(a.size()==1&&*a.begin()==1);return 3;}assert(h==GET_PLAYER_CHAR&&a.size()==2&&*a.begin()==3&&*(a.begin()+1)==Out(6));out=42;return 0;}
template<class ReadThread,class ReadPlayer>void LLMPMacBirthReadinessFrame(ReadThread r,ReadPlayer p){++frames;assert(g_c&&g_c->esp==g_base&&(g_base&15)==0);assert(r());auto local=p();if(!cutscene&&!changed){assert(local&&local->first==3&&local->second==42);}else assert(!local);}
void f_00625750_lifted(Ctx&){++lifted;}
void RunTrainer(Ctx&){++normal;}
void WarnF(const char*,...){++logs;}
'''+on+'\n#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1\n'+helper+'\n#endif\n'+wait+r'''
int startup(){
#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1
'''+line+r'''
#endif
return 0;}
void flags(){setenv("LLMP_TEST_MAC_BIRTH_READINESS","1",1);setenv("GTAIV_SAVE_SYNC","0",1);setenv("GTAIV_ACHIEVEMENTS","0",1);setenv("GTAIV_STEAM_ACHIEVEMENTS","0",1);setenv("XDG_DATA_HOME","/isolated/qa",1);unsetenv("GTAIV_TRAINER");}
int main(){Ctx c;flags();
#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1
 assert(!On()&&startup()==0);
 f_00625750(c);assert(lifted==1&&normal==0&&!logs&&frames==1&&finds==3&&natives_called==3&&internal==2&&g_base==11&&!g_c&&c.esp==0x50000&&c.eax==1&&c.esi==5);
 f_00625750(c);assert(lifted==2&&frames==1); // real once per game frame
 int prior=reads;int n=natives_called;
 for(const char* key:{"LLMP_NATIVE_HOST","LLMP_COMMUNITY_ISOLATED_ROOT","LLMP_COMMUNITY_PROFILE_PROBE","LLMP_TEST_RADAR_OBSERVER","LLMP_SYNC_AMBIENT_VEHICLES","LLMP_SAVE_AUDIT","GTAIV_TRAINER"}){
  ++g_main_frame;setenv(key,"",1);assert(startup()==2);f_00625750(c);assert(!On()&&reads==prior&&natives_called==n&&!normal&&!logs&&frames==1);unsetenv(key);
 }
 ++g_main_frame;writable=false;f_00625750(c);assert(frames==1&&natives_called==n);writable=true;
 ++g_main_frame;thread_valid=false;f_00625750(c);assert(frames==1&&natives_called==n);thread_valid=true;
 ++g_main_frame;cutscene=true;f_00625750(c);assert(frames==2&&natives_called==n&&!normal&&!logs);cutscene=false;
 unsetenv("LLMP_TEST_MAC_BIRTH_READINESS");++g_main_frame;assert(On());f_00625750(c);assert(normal==1&&logs==1);
 std::puts("Generated actual QA WAIT: independent of Trainer, no normal RunTrainer/Strings/address logging; mixed flags startup+WAIT reject, once/frame, scratch/thread/cutscene and register restore PASS");
#else
 assert(On()&&startup()==0);f_00625750(c);assert(lifted==1&&normal==1&&logs==1&&!frames&&!reads&&!natives_called);
 std::puts("Generated macro-off WAIT: old trainer path, no QA effects PASS");
#endif
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'wait.cpp';p.write_text(cpp);exe=p.with_suffix('')
 for flags in ([],['-DLLMP_PRIVATE_MAC_BIRTH_READINESS=1']):
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror',*flags,'-I',str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
