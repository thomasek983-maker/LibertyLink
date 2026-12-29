// SPDX-License-Identifier: GPL-3.0-only
// The actual mac_host.inc against a synthetic guest memory: out values, vectors
// and text must travel through guest memory, never as host pointers.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include "../game-client/grandcoop/players.hpp"
#include <cassert>
#include <cstdarg>
static std::vector<uint8_t> memory(0x20000);
struct Ctx{};static Ctx context;static Ctx* g_c=&context;static uint32_t g_strings=0x10000;
static void* GPtr(uint32_t at){assert(at<memory.size());return memory.data()+at;}
static uint32_t Rd32(uint32_t at){uint32_t v;std::memcpy(&v,GPtr(at),4);return v;}
static void Wr32(uint32_t at,uint32_t v){std::memcpy(GPtr(at),&v,4);}
static uint32_t Out(int i){return 0x1000+4*uint32_t(i);}
static bool Strings(){return true;}
static uint32_t PutString(uint32_t at,std::string_view t,uint32_t size){const auto n=std::min<size_t>(t.size(),size-1);std::memcpy(GPtr(at),t.data(),n);*static_cast<char*>(GPtr(at+uint32_t(n)))=0;return at;}
static void WarnF(const char*,...){}
namespace natives{static uint32_t Find(Ctx&,uint32_t hash){return hash==0xdead?0:1;}}
static int calls=0;static uint32_t seen_text=0;
static uint32_t N(uint32_t hash,std::initializer_list<uint32_t> a){
 ++calls;const auto* w=a.begin();
 if(hash==1){assert(a.size()==4&&w[0]==7&&w[1]==0x1000&&w[2]==0x1004&&w[3]==0x1008);for(int i=1;i<4;++i)Wr32(w[i],0x3f800000u+uint32_t(i));return 0x1234ab01;}
 if(hash==2){assert(a.size()==2);seen_text=w[1];assert(!std::strcmp(static_cast<char*>(GPtr(w[1])),"Tomas"));return 0;}
 if(hash==3){assert(a.size()==1&&Rd32(w[0])==77);Wr32(w[0],0);return 0;}
 return uint32_t(a.size());
}
#include "../game-client/grandcoop/mac_host.inc"
int main(){
 using A=gciv::NativeArg;using K=A::Kind;LLMPMacNativeHost host;
 const auto word=[](uint32_t v){A a{};a.kind=K::Word;a.word=v;return a;};
 const auto data=[](K k,void* p,uint32_t size){A a{};a.kind=k;a.data=p;a.size=size;return a;};
 assert(host.has(1)&&!host.has(0xdead)&&!host.may_create_cars&&!host.may_create_peds);
 float x=0,y=0,z=0;A at[]={word(7),data(K::Out,&x,4),data(K::Out,&y,4),data(K::Out,&z,4)};
 assert(host.call(1,at,4)==0x1234ab01&&x>1&&y>x&&z>y);
 char name[]="Tomas";A text[]={word(5),data(K::Text,name,0)};host.call(2,text,2);const auto first=seen_text;host.call(2,text,2);assert(seen_text!=first&&seen_text>=g_strings+0x6000&&seen_text+128<=g_strings+0x10000);
 uint32_t handle=77;A in_out[]={data(K::Out,&handle,4)};host.call(3,in_out,1);assert(handle==0); // e.g. DELETE_CHAR(&ped)
 A many[13]{};const int before=calls;assert(host.call(4,many,13)==0&&calls==before);for(uint32_t n=0;n<=12;++n)assert(host.call(4,many,n)==n);
 std::array<uint32_t,9> big{};A nine[]={data(K::Out,big.data(),36)};const int mark=calls;assert(!host.call(4,nine,1)&&calls==mark); // eight cells only
 assert(&LLMPUpstreamPlayers()==&LLMPUpstreamPlayers());
 std::puts("Mac native host marshaling passed; real GTA not verified");
}
