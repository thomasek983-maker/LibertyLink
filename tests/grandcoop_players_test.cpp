// SPDX-License-Identifier: GPL-3.0-only
// LibertyLink session records -> ported GrandCoopIV players, simulated game.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include "grandcoop_fake_engine.h"
#include "../game-client/grandcoop/players.hpp"
using namespace llmp_native;
int main(){
    Fake game;game.may_create_peds=game.may_create_cars=true;game.me=game.ped(Player,0,0,false);
    UpstreamPlayers players(game);std::array<Remote,3> peers{};std::map<uint64_t,WorldEntity> meta;
    const auto t0=Clock::now();auto now=t0;const uint64_t self=0x1111,a=0xA000000000000001ull,b=0xB000000000000001ull; // same low halves
    auto look=[&](uint64_t id)->const WorldEntity*{const auto i=meta.find(id);return i==meta.end()?nullptr:&i->second;};
    struct Move {float vx=0;bool on=true;};std::map<uint64_t,Move> moves;int32_t own_car=0;bool connected=true;
    auto add=[&](size_t slot,uint64_t id,float x,std::string name){peers[slot]={};peers[slot].id=id;peers[slot].goal={x,3,5,0};peers[slot].nickname=name;
        auto& m=meta[id];m.id=m.owner=id;m.kind=WorldPlayer;m.op=WorldSpawn;m.model=protagonist_avatar_model;m.health=200;moves[id]={};};
    size_t most=0;
    auto run=[&](int millis){for(int t=0;t<millis;t+=16){now+=std::chrono::milliseconds(16);g_now=uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
        for(auto& p:peers)if(p.id&&moves[p.id].on){p.goal.x+=moves[p.id].vx*.016f;if(t%48==0){++p.seq;p.seen=now;meta[p.id].seen=now;meta[p.id].x=p.goal.x;}}
        game.step(.016f);players.tick(peers,self,connected,own_car,now,look);most=std::max(most,game.B.size());
        size_t in=0;for(auto& p:peers)in+=p.id!=0;REQUIRE(game.B.size()<=in);}};
    add(0,a,8,"Tomas");add(1,b,-8,"Muse");run(1500);
    const auto* one=players.find(a);const auto* two=players.find(b);REQUIRE(one&&two&&one->ped&&two->ped&&one->ped!=two->ped&&one->username=="Tomas"&&one->playerId!=two->playerId&&game.B.size()==2);
    REQUIRE(players.owns_ped(uint32_t(one->ped))&&!players.owns_ped(uint32_t(game.me))); // never mistaken for local population
    moves[a].vx=4.f;const auto snaps=game.snaps;run(4000);REQUIRE(std::fabs(game.P.at(one->ped).x-peers[0].goal.x)<3&&game.snaps==snaps&&game.walk_orders);moves[a].vx=0;run(1500);
    // Drives, with the other one beside him; both seats and one car.
    peers[0].goal.car=1;peers[0].goal.owner=a;peers[0].goal.vehicle=77;peers[1].goal=peers[0].goal;peers[1].goal.seat=1;run(4000);
    const int car=game.P.at(one->ped).car;REQUIRE(car&&players.owns_car(uint32_t(car))&&game.P.at(one->ped).seat==-1&&game.P.at(two->ped).car==car&&game.P.at(two->ped).seat==0&&game.C.size()==1);
    moves[a].vx=moves[b].vx=15;run(3000);REQUIRE(std::fabs(game.C.at(car).x-peers[0].goal.x)<6&&game.C.size()==1);moves[a].vx=moves[b].vx=0;run(500);
    // Another car of the same model is another car; then both walk again.
    peers[0].goal.vehicle=78;peers[1].goal.vehicle=78;run(9000);REQUIRE(game.C.size()==1&&game.P.at(players.find(a)->ped).car);
    for(int i=0;i<2;++i){auto g=peers[i].goal;peers[i].goal={g.x+float(i*2),g.y+2,g.z,0};}run(12000);REQUIRE(!game.P.at(players.find(a)->ped).car&&!game.P.at(players.find(b)->ped).car&&game.C.empty());
    // Passenger of the local player.
    own_car=game.car(game.P[game.me].x,0);game.sit(game.me,own_car,-1);peers[1].goal={game.C[own_car].x,0,5,0,1,self,2,0};run(3000);REQUIRE(game.P.at(players.find(b)->ped).car==own_car&&game.P.at(players.find(b)->ped).seat==1);
    REQUIRE(game.C.count(own_car)&&!players.owns_car(uint32_t(own_car)));
    // Silence, unknown body state and leaving.
    moves[b].on=false;run(3000);REQUIRE(game.P.count(players.find(b)->ped));peers[1]={};run(100);REQUIRE(!players.find(b)&&game.B.size()==1);
    connected=false;run(50);REQUIRE(game.B.empty()&&game.P.size()==1&&game.C.count(own_car)&&game.own_peds.empty()&&game.own_cars.empty()&&most==2);
    // Mac today: no car may be created. The driver's body still exists, follows
    // the car's path, keeps one marker, and no car is ever attempted.
    connected=true;own_car=0;game.may_create_cars=false;const auto cars_before=game.C.size();peers[1]={};
    add(0,a,20,"Tomas");peers[0].seq=1000;peers[0].goal.car=1;peers[0].goal.owner=a;peers[0].goal.vehicle=9;moves[a].vx=12;run(6000);
    const auto* walker=players.find(a);REQUIRE(walker&&game.P.count(walker->ped)&&game.C.size()==cars_before&&!game.P.at(walker->ped).car&&game.B.size()==1);
    std::printf("without a car: body %.1f m from the player\n",std::fabs(game.P.at(walker->ped).x-peers[0].goal.x));
    REQUIRE(std::fabs(game.P.at(walker->ped).x-peers[0].goal.x)<8);
    // The read-only record given to the rest of LibertyLink.
    struct Avatar {uint64_t id=0;int ped=0,car=0;uint32_t car_kind=0,model=0,car_serial=0;Pose current{};bool car_borrowed=false;} seen;
    players.view(seen,peers[0]);REQUIRE(seen.id==a&&seen.ped==walker->ped&&!seen.car&&seen.model);
    game.may_create_cars=true;moves[a].vx=0;run(12000);players.view(seen,peers[0]);REQUIRE(seen.car&&seen.car_kind==1&&seen.car_serial==9&&game.P.at(seen.ped).car==seen.car);
    players.view(seen,peers[1]);REQUIRE(!seen.id&&!seen.ped&&!seen.car);
    connected=false;run(50);REQUIRE(game.B.empty()&&game.own_peds.empty()&&game.own_cars.empty());
    std::puts("LAN session -> ported players: bodies, gait, cars, seats, one marker, cleanup passed; real GTA not verified");
}
