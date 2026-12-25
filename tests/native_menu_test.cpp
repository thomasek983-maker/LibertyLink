#include <algorithm>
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
 int draws=0;
 auto rect=[&](float x,float y,float w,float h,unsigned,unsigned,unsigned,unsigned alpha){
   ++draws;assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=1&&y+h<=.64f&&alpha>=225&&alpha<=255);
 };
 auto text=[&](float,float,const std::string& s,float,unsigned,unsigned,unsigned){labels.push_back(s);};
 auto frame=[&](int k){pressed=k;draws=0;labels.clear();m.frame(c,Clock::now(),key,rect,text);if(!m.open())assert(draws==0&&labels.empty());};
 frame(0);assert(!m.open()&&!m.active());
 frame(0x79);assert(m.open()&&!m.active()&&!labels.empty()&&draws>=3);
 assert(std::find(labels.begin(),labels.end(),czech_ui()?"Servery":"Server browser")!=labels.end());
 assert(ui_text("1/7   Enter pick   Backspace back   F4 close")==(czech_ui()?"1/7   Enter vyber   Backspace zpet   F4 zavrit":"1/7   Enter pick   Backspace back   F4 close"));
 frame(0x0d);assert(!m.open()&&m.active());
 frame(0x79);assert(m.open());
 for(int i=0;i<6;i++)frame(0x28);
 frame(0x0d);assert(!m.active()&&m.open());
 frame(0x79);assert(!m.open());
 // Independent edge readers must never consume the other's key.
 MenuKeyEdges edges_a,edges_b;assert(edges_a.pressed(0x0d,true));assert(edges_b.pressed(0x0d,true));
 assert(!edges_a.pressed(0x0d,true));assert(!edges_b.pressed(0x0d,true));
 assert(!edges_a.pressed(0x0d,false));assert(edges_a.pressed(0x0d,true));
 // The offline trainer queues each action once, and blocks it when connected.
 frame(0x79);for(int i=0;i<8;i++)frame(0x28);frame(0x0d);frame(0);
 assert(std::find(labels.begin(),labels.end(),czech_ui()?"Uzdravit a doplnit vestu":"Heal and armour")!=labels.end());
 frame(0x0d);assert(m.take_trainer_action()==TrainerAction::Heal);assert(m.take_trainer_action()==TrainerAction::None);
 frame(0x08);m.join_configured(c);frame(0x79);for(int i=0;i<8;i++)frame(0x28);frame(0x0d);frame(0x0d);
 assert(m.take_trainer_action()==TrainerAction::None);frame(0x79);c.disconnect();
 // Reset the menu state before checking hosting actions.
 frame(0x79);for(int i=0;i<6;i++)frame(0x28);frame(0x0d);frame(0x79);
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
 // LLW1 world-entity record codec and stable local entity lifecycle.
 WorldEntity world{};world.id=0x100000001ull;world.owner=world.id;world.kind=WorldPlayer;world.op=WorldSpawn;
 world.model=0x12345678;world.x=12.5f;world.y=-4.25f;world.z=7.f;world.heading=90.f;
 world.vx=1.5f;world.vy=-.25f;world.health=100;world.state=3;world.animation=0xabcdef01;
 std::array<uint8_t,world_record_size> wire{};encode_world_record(wire.data(),world);
 WorldEntity decoded{};assert(decode_world_record(wire.data(),decoded));
 assert(decoded.id==world.id&&decoded.owner==world.owner&&decoded.model==world.model);
 assert(decoded.x==world.x&&decoded.vx==world.vx&&decoded.state==world.state&&decoded.animation==world.animation);
 world.x=std::numeric_limits<float>::quiet_NaN();assert(!valid_world(world));
 Client tracker;assert(tracker.open("127.0.0.1",27890));tracker.begin_world_scan();
 const auto stable=tracker.track_local_entity(WorldPed,1234);assert(stable!=0);tracker.end_world_scan();
 tracker.begin_world_scan();assert(tracker.track_local_entity(WorldPed,1234)==stable);tracker.end_world_scan();
 tracker.begin_world_scan();assert(tracker.end_world_scan().empty());
 tracker.begin_world_scan();assert(tracker.end_world_scan().empty());
 tracker.begin_world_scan();auto gone=tracker.end_world_scan();assert(gone.size()==1&&gone[0].id==stable&&gone[0].op==WorldDespawn);
 tracker.disconnect();
 c.disconnect();assert(!c.connected(Clock::now())&&c.identity()==0&&c.ping_ms()==-1);
 std::cout<<"Native menu state and discovery parser checks passed\n";
}
