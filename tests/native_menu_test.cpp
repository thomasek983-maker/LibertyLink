#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <vector>
#include <iostream>
#include <limits>
using namespace llmp_native;
int main(){
 Menu m;Client c;m.init("192.168.1.73",27890,true);
 int pressed=0;std::vector<std::string> labels;
 auto key=[&](int k){return k==pressed;};
 auto rect=[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){};
 auto text=[&](float,float,const std::string& s,float,unsigned,unsigned,unsigned){labels.push_back(s);};
 auto frame=[&](int k){pressed=k;labels.clear();m.frame(c,Clock::now(),key,rect,text);};
 frame(0);assert(!m.open()&&!m.active());
 frame(0x79);assert(m.open()&&!m.active()&&!labels.empty());
 frame(0x0d);assert(!m.open()&&m.active());
 frame(0x79);assert(m.open());
 for(int i=0;i<6;i++)frame(0x28);
 frame(0x0d);assert(!m.active()&&m.open());
 frame(0x79);assert(!m.open());
 std::array<uint8_t,24> q{};std::memcpy(q.data(),"LLN3FIND",8);
 uint8_t b[32]{};std::memcpy(b,"LLN3HERE",8);b[24]=192;b[25]=168;b[26]=1;b[27]=73;b[28]=0x6c;b[29]=0xf2;b[30]=2;b[31]=4;
 Endpoint ep;assert(parse_discovery(b,sizeof b,q,0xc0a80149,12,ep));
 assert(ep.ip=="192.168.1.73"&&ep.port==27890&&ep.count==2);
 b[8]=1;assert(!parse_discovery(b,sizeof b,q,0xc0a80149,12,ep));
 // Host command is written atomically, and Join is activated only after a request is queued.
 auto path=std::filesystem::temp_directory_path()/("llmp-menu-test-"+std::to_string(Clock::now().time_since_epoch().count()));
 m.controls("127.0.0.1",27890,path,"0123456789abcdef0123456789abcdef");
 frame(0x79);frame(0x28);frame(0x28);frame(0x0d);
 assert(m.active()&&m.target().ip=="127.0.0.1"&&std::filesystem::exists(path));
 std::ifstream req(path);std::string token,action;std::getline(req,token);std::getline(req,action);
 assert(token=="0123456789abcdef0123456789abcdef"&&action=="host");req.close();std::filesystem::remove(path);
 c.disconnect();assert(!c.connected(Clock::now())&&c.identity()==0&&c.ping_ms()==-1);
 std::cout<<"Native menu state and discovery parser checks passed\n";
}
