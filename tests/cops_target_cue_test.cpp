#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
using namespace llmp_native;
int main(){
 auto now=Clock::time_point{}+std::chrono::seconds(1);
 ModuleState s{};s.host=11;s.epoch=7;s.supported=module_supported;s.enabled=module_cops;s.seen=now;s.race_active=s.cops_active=s.joined=true;s.role=1;s.count=4;
 s.standings={ModuleStanding{11,0,0,0,1,false},ModuleStanding{22,0,0,0,2,false},ModuleStanding{33,0,0,0,2,false},ModuleStanding{44,0,0,0,1,false}};
 std::array<Remote,3> peers{};peers[0].id=22;peers[0].goal={520,500,20,0};peers[0].seen=now;
 peers[1].id=33;peers[1].goal={510,500,20,0};peers[1].seen=now;
 peers[2].id=44;peers[2].goal={501,500,20,0};peers[2].seen=now;
 std::array<WorldEntity,3> meta{};
 for(size_t i=0;i<meta.size();++i){meta[i].id=meta[i].owner=peers[i].id;meta[i].kind=WorldPlayer;meta[i].op=WorldUpdate;meta[i].health=100;meta[i].seen=now;}
 auto lookup=[&](uint64_t id)->const WorldEntity*{for(auto& x:meta)if(x.id==id)return &x;return nullptr;};
 unsigned count=0,r=0,b=0;ModulePoint target{};
 auto draw=[&](ModulePoint p,float radius,unsigned red,unsigned,unsigned blue){assert(radius==8.f);++count;target=p;r=red;b=blue;};
 auto run=[&](bool allowed=true,bool native=true){return draw_cops_target_frame(allowed,s,11,{500,500,20,0},peers,now,native,lookup,draw);};
 assert(run()&&count==1&&target.x==510&&r==232&&b==58);
 s.standings[2].captured=true;assert(run()&&target.x==520&&count==2);
 peers[0].seen=now-std::chrono::milliseconds(501);assert(!run()&&count==2);
 peers[0].seen=now;meta[0].state=world_player_motion_stale;assert(!run());meta[0].state=0;
 meta[0].health=0;assert(!run());meta[0].health=100;
 meta[0].owner=99;assert(!run());meta[0].owner=22;
 meta[0].seen=now+std::chrono::milliseconds(1);assert(!run());meta[0].seen=now;
 assert(!run(false)&&!run(true,false));
 s.cops_finished=true;assert(!run());s.cops_finished=false;
 s.seen=now-std::chrono::milliseconds(501);assert(!run());s.seen=now;
 s.joined=false;assert(!run());s.joined=true;
 s.standings[0].role=2;s.role=2;s.standings[1].role=1;s.standings[2].captured=false;
 assert(run()&&target.x==501&&r==76&&b==240);
 s.standings[0].captured=true;assert(!run());s.standings[0].captured=false;
 s.standings[2].id=22;assert(!run());
}
