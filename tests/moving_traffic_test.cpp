#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
using namespace llmp_native;
int main(){
 using namespace std::chrono;
 auto now=Clock::now();TrafficObservations observations;WorldEntity e{};e.id=100;e.owner=1;e.op=WorldSpawn;
 const auto model=car_hash(1);assert(civilian_traffic_model(model)&&!civilian_traffic_model(car_hash(9)));
 assert(!observations.observe(20,21,model,{0,0,0,90},now,e));
 assert(observations.observe(20,21,model,{3,0,0,91},now+milliseconds(300),e));assert(valid_world(e)&&e.vx==10.f&&e.heading==91);
 e.seen=now+milliseconds(300);auto lead=traffic_visual_pose(e,e.seen+seconds(1));assert(lead.x>3&&lead.x<=5&&lead.z==0&&lead.heading==91);
 assert(!observations.observe(20,22,model,{4,0,0,90},now+milliseconds(600),e));
 assert(!observations.observe(20,22,model,{1000,0,0,90},now+milliseconds(900),e));
 assert(!observations.observe(20,22,model,{1001,0,0,90},now+seconds(2),e));
 observations.clear();assert(!observations.observe(20,22,model,{1,0,0,90},now+seconds(3),e));
 e.flags=5;assert(!valid_world(e));e.flags=world_host_moving_vehicle;e.vx=66;assert(!valid_world(e));
}
