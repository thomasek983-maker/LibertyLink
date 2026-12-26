// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 auto t=Clock::now();
 GuestMissionGate gate;gate.set_available(true);gate.set_launch_available(true);
 gate.frame(true,true,false,0,{});assert(gate.block("main")&&!gate.block("roman1")&&!gate.confirmed_guest());
 gate.frame(true,true,true,1,{1,2,true,t});assert(!gate.block("main"));
 gate.frame(true,true,true,2,{1,2,true,t});assert(gate.block("main")&&gate.confirmed_guest());
 gate.frame(true,true,false,2,{});assert(gate.block("main")&&!gate.confirmed_guest());
 gate.frame(true,false,false,2,{});assert(!gate.block("main"));
 gate.set_available(false);gate.frame(true,true,true,2,{1,2,true,t});assert(!gate.confirmed_guest()&&!gate.block("main"));
 assert(observed_mission_hit(1000,970,true)==30&&observed_mission_hit(1000,950,false)==0&&observed_mission_hit(1000,900,true)==40);
 assert(hit_near_actor({10,10,5,0},{15,15,5,0})&&!hit_near_actor({10,10,5,0,1},{15,15,5,0})&&!hit_near_actor({100,100,5,0},{15,15,5,0}));
 Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0};
 MissionActor actor{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual|ActorCombat),1,100,{16,16,5,0}};
 assert(valid_mission_actor(actor));auto bad=actor;bad.kind=ActorCar;assert(!valid_mission_actor(bad));
 uint16_t guest_state=0, guest_health=100;
 auto world=[&](Client& c,Pose p,auto now){WorldEntity e{};e.id=e.owner=c.identity();e.kind=WorldPlayer;e.op=WorldSpawn;e.model=100;e.health=&c==&guest?guest_health:100;e.state=&c==&guest?guest_state:0;e.x=p.x;e.y=p.y;e.z=p.z;if(e.id)c.send_world({e},now);};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto host_only=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(true,now);host.send_mission_actors({actor},now);world(host,hp,now);};
 assert(until(host_only,[&](auto now){auto h=host.story(now);return host.connected(now)&&h.id==host.identity()&&h.active;}));
 unsigned applied=0;
 auto both=[&](auto now,bool poll){host_only(now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_actors({},now);world(guest,gp,now);
  guest_mission_gate().set_available(true);guest_mission_gate().set_launch_available(true);guest_mission_gate().frame(true,true,guest.connected(now),guest.identity(),guest.story(now));
  if(poll)host.pump_mission_hits(now,[&](const MissionHit& hit){assert(hit.sender==guest.identity()&&hit.serial==actor.serial&&hit.damage==20);++applied;});
  guest.pump_mission_hits(now,[](const MissionHit&){assert(false);});
 };
 assert(until([&](auto now){both(now,false);},[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.story(now).active&&guest.mission_actors(now).actors.size()==1&&host.world_entity(guest.identity())!=nullptr;}));
 assert(guest.queue_mission_hit(actor,20,Clock::now()));assert(!guest.queue_mission_hit(actor,20,Clock::now()));
 // Let the received event wait while the host is not polling, then consume once.
 auto pause=Clock::now()+std::chrono::milliseconds(350);while(Clock::now()<pause){both(Clock::now(),false);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 assert(applied==0);
 assert(until([&](auto now){both(now,true);},[&](auto){return applied==1;}));
 pause=Clock::now()+std::chrono::milliseconds(500);while(Clock::now()<pause){both(Clock::now(),true);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 assert(applied==1);
 // Accept a hit, then observe death while the host is not polling. A
 // later live snapshot in the same epoch must not resurrect the pending hit.
 const auto epoch=host.story(Clock::now()).epoch;
 auto spin=[&](int ms,bool poll){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end){both(Clock::now(),poll);std::this_thread::sleep_for(std::chrono::milliseconds(25));}};
 assert(guest.queue_mission_hit(actor,20,Clock::now()));spin(350,false);
 guest_state=128;guest_health=0;guest.discard_outgoing_mission_hit();
 assert(until([&](auto now){both(now,false);},[&](auto){auto e=host.world_entity(guest.identity());return e&&e->health==0&&(e->state&128);}));
 guest_state=0;guest_health=100;
 assert(until([&](auto now){both(now,false);},[&](auto){auto e=host.world_entity(guest.identity());return e&&e->health==100&&!(e->state&128);}));
 spin(350,true);assert(applied==1);
 assert(host.story(Clock::now()).active&&host.story(Clock::now()).epoch==epoch);
 assert(guest.queue_mission_hit(actor,20,Clock::now()));
 assert(until([&](auto now){both(now,true);},[&](auto){return applied==2;}));
 spin(350,true);
 // Control-off is an explicit no-participation signal, not a death verdict.
 guest_state=world_participation_unavailable;
 assert(until([&](auto now){both(now,false);},[&](auto){auto e=host.world_entity(guest.identity());return e&&(e->state&world_participation_unavailable);}));
 assert(guest.queue_mission_hit(actor,20,Clock::now()));spin(350,true);assert(applied==2);
 guest_state=0;
 assert(until([&](auto now){both(now,false);},[&](auto){auto e=host.world_entity(guest.identity());return e&&!(e->state&world_participation_unavailable);}));
 spin(350,true);assert(applied==2);
 // A locally queued observation dropped during an unplayable frame never sends.
 assert(guest.queue_mission_hit(actor,20,Clock::now()));guest.observe_mission_participation(false,Clock::now());
 spin(350,true);assert(applied==2);
 // A host can receive an authorized hit in tick(), then suspend hit pumping
 // while the gameplay frame/effect consumer is not running. Keep both real
 // UDP peers, current story and actor snapshots alive during the pause.
 assert(guest.queue_mission_hit(actor,20,Clock::now()));
 pause=Clock::now()+std::chrono::milliseconds(350);while(Clock::now()<pause){both(Clock::now(),false);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 host.pump_mission_hits(Clock::now(),[](const MissionHit&){assert(false&&"hit consumed before host poll");});
 // Poll has requested the real relay's pending event. Receive it in tick,
 // but do not consume it until after the relay's two-second expiry.
 pause=Clock::now()+std::chrono::milliseconds(2350);while(Clock::now()<pause){both(Clock::now(),false);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 assert(host.connected(Clock::now())&&guest.connected(Clock::now())&&host.story(Clock::now()).active);
 host.pump_mission_hits(Clock::now(),[&](const MissionHit&){assert(false&&"expired locally queued mission hit applied after consumer pause");});
 assert(applied==2);
 // A newly observed hit in the same mission is still usable after expiry.
 assert(guest.queue_mission_hit(actor,20,Clock::now()));
 assert(until([&](auto now){both(now,true);},[&](auto){return applied==3;}));
 pause=Clock::now()+std::chrono::milliseconds(500);while(Clock::now()<pause){both(Clock::now(),true);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 assert(applied==3);
 // A distant peer may report an event locally, but the relay must deny it.
 gp={500,500,5,0};
 assert(until([&](auto now){both(now,true);},[&](auto){return guest.acknowledged.x==500&&applied==3;}));
 assert(guest.queue_mission_hit(actor,20,Clock::now()));
 pause=Clock::now()+std::chrono::milliseconds(650);while(Clock::now()<pause){both(Clock::now(),true);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 assert(applied==3);
 std::cout<<"Guest mission gate, real C++/Go UDP hit receipt/host delivery/ack/dedup and death/control-off recovery, local cancellation, paused-consumer expiry and distant denial passed\n";
}
