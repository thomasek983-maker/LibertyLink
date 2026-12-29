// SPDX-License-Identifier: GPL-3.0-only
// Unmodified GrandCoopIV sync code (MIT, third_party/grandcoopiv) on two or
// three fake games. The engine is a small simulator: this is no GTA evidence.
#include "grandcoop_fake_engine.h"
#include <memory>
#include <random>
struct Node {
    Fake game;Session session{game};uint32_t id;std::string name;uint32_t sequence=0;std::map<uint32_t,uint32_t> cars; // own car handle -> net id
    Node(uint32_t i,uint32_t host,std::string n):id(i),name(std::move(n)){session.net.local_id=i;session.net.host_id=host;game.may_create_peds=game.may_create_cars=true;}
};
struct World {
    std::vector<std::unique_ptr<Node>> nodes;std::mt19937 dice{7};int loss=0;uint32_t packets=0;unsigned worst_blips=0;std::vector<std::function<void()>> wire;
    Node& add(uint32_t id,uint32_t host,float x,float y){nodes.push_back(std::make_unique<Node>(id,host,"P"+std::to_string(id)));auto& n=*nodes.back();n.game.me=n.game.ped(Player,x,y,false);
        n.session.net.sink=[this,&n](MsgType type,const uint8_t* data,size_t size,bool reliable){
            const uint32_t seq=++packets;const std::vector<uint8_t> copy(data,data+size);
            wire.push_back([this,&n,type,copy,reliable,seq]{const auto* data=copy.data();const size_t size=copy.size();
            for(auto& to:nodes)if(to.get()!=&n){if(!reliable&&int(dice()%100)<loss)continue;
                if(type==MsgType::PedBatch){PedBatchPayload b;REQUIRE(size==sizeof b);std::memcpy(&b,data,size);to->session.OnPedBatch(b,n.id,seq,g_now);}
                else if(type==MsgType::VehicleBatch){VehicleBatchPayload b;REQUIRE(size==sizeof b);std::memcpy(&b,data,size);to->session.OnVehicleBatch(b,n.id,g_now);}
                else if(type==MsgType::CoopCmd){CoopCmdPayload c;std::memcpy(&c,data,size);to->session.OnText(c.text,g_now);}
            }});};
        return n;}
    void publish(Node& n){auto& p=n.game.P[n.game.me];PlayerStatePayload s{};s.playerId=n.id;s.timestampMs=g_now;s.modelHash=Player;s.posX=p.x;s.posY=p.y;s.posZ=p.z;s.heading=p.h;s.velX=p.vx;s.velY=p.vy;s.health=200;s.seatIndex=-2;
        const float v=std::hypot(p.vx,p.vy);if(v>5)s.flags|=PF_ON_FOOT_SPRINT;else if(v>2.5f)s.flags|=PF_ON_FOOT_RUN;
        if(p.car){s.flags=PF_IN_VEHICLE;s.seatIndex=int8_t(p.seat);s.vehNetId=n.session.Vehicles().GetNetIdForLocalVehicle(p.car,n.session.net.IsHost());s.velX=n.game.C[p.car].vx;}
        ++n.sequence;for(auto& to:nodes)if(to.get()!=&n&&int(dice()%100)>=loss)to->session.OnPlayerState(s,n.name,n.sequence,g_now);}
    void run(int ms,std::function<void()> each={}){for(int t=0;t<ms;t+=16){g_now+=16;if(each)each();
        for(auto& n:nodes){n->game.step(.016f);if(t%48==0)publish(*n);}
        for(auto& deliver:std::exchange(wire,{}))deliver();
        for(auto& n:nodes){n->session.Tick(g_now,.016f,true,true);
            // One marker per other player at every single frame.
            worst_blips=std::max<unsigned>(worst_blips,unsigned(n->game.B.size()));REQUIRE(n->game.B.size()<=nodes.size()-1);
            for(auto& [h,b]:n->game.B)REQUIRE(b.sprite==0);}
    }}
    // The world as each guest shows it, by network identity.
    void same(Node& host,Node& guest,float metres){
        auto& peds=guest.session.Peds().PartnerPeds();size_t live=0;
        std::set<int> handles;
        for(auto& [net,e]:peds)if(guest.game.P.count(e.handle)){++live;REQUIRE(handles.insert(e.handle).second);}
        size_t real=0;for(auto& [h,p]:host.game.P)real+=h!=host.game.me&&p.ambient;
        REQUIRE(live==real);
        for(auto& [net,e]:guest.session.Vehicles().PartnerVehicles()){const int h=host.session.Vehicles().GetLocalVehicleByNetId(net,true);REQUIRE(h&&guest.game.C.count(e.handle));
            auto &a=host.game.C[h],&b=guest.game.C[e.handle];REQUIRE(std::hypot(a.x-b.x,a.y-b.y)<metres);
            for(auto& [seat,ped]:a.seats)if(host.game.P[ped].ambient){REQUIRE(b.seats.count(seat));bool named=false;for(auto& [n,q]:peds)named|=q.handle==b.seats[seat]&&q.data.vehNetId==net&&q.data.seatIndex==seat;REQUIRE(named);}}
        size_t cars=0;for(auto& [h,c]:guest.game.C)cars+=!c.ambient;REQUIRE(cars==host.game.C.size());
    }
};
static const RemotePlayer& seen(Node& n,uint32_t id){return n.session.Players().at(id);}
static float gap(Node& at,uint32_t id,Node& real){auto& a=at.game.P.at(seen(at,id).ped);auto& b=real.game.P[real.game.me];return std::hypot(a.x-b.x,a.y-b.y);}
int main(){
    { // Avatars: spawn, natural walking, one marker, range change, leaving.
        World w;auto& a=w.add(1,1,0,0);auto& b=w.add(2,1,10,0);auto& c=w.add(3,1,0,12);w.run(1500);
        for(auto* n:{&a,&b,&c}){REQUIRE(n->game.B.size()==2&&n->session.Players().size()==2);for(auto& [id,p]:n->session.Players())REQUIRE(n->game.P.count(p.ped)&&p.blip&&!p.coordBlip&&n->game.P[p.ped].invincible);}
        const int body=seen(b,1).ped,mark=seen(b,1).blip;const auto before=b.game.snaps;
        for(float speed:{1.6f,4.2f,6.5f}){a.game.P[a.game.me].vx=speed;w.run(5000);REQUIRE(gap(b,1,a)<3.f);auto& m=b.game.B.at(seen(b,1).blip);REQUIRE(std::hypot(m.x-a.game.P[a.game.me].x,m.y)<3.5f);}
        a.game.P[a.game.me].vx=0;w.run(2500);REQUIRE(gap(b,1,a)<1.f);
        REQUIRE(seen(b,1).ped==body&&seen(b,1).blip==mark&&b.game.snaps==before&&b.game.walk_orders>3); // walked, never teleported
        // Too far for a body: the marker stays, moves and is still the only one.
        a.game.P[a.game.me].x=600;w.run(1200);REQUIRE(!seen(b,1).ped&&seen(b,1).coordBlip&&b.game.B.size()==2);
        a.game.P[a.game.me].vx=20;w.run(3000);a.game.P[a.game.me].vx=0;w.run(1000);REQUIRE(std::fabs(b.game.B.at(seen(b,1).coordBlip).x-a.game.P[a.game.me].x)<1.f);
        a.game.P[a.game.me].x=20;w.run(1500);REQUIRE(seen(b,1).ped&&!seen(b,1).coordBlip&&b.game.B.size()==2);
        b.session.RemovePlayer(1);REQUIRE(b.game.B.size()==1&&b.session.Players().size()==1);
        b.session.Clear();REQUIRE(b.game.B.empty()&&b.game.P.size()==1&&b.game.own_peds.empty());std::puts("avatars, gait and single marker");
    }
    { // The host's world on two guests with 10 % loss and local populations.
        World w;w.loss=10;auto& h=w.add(1,1,0,0);auto& g=w.add(2,1,6,0);auto& k=w.add(3,1,-6,3);
        for(int i=0;i<8;++i){const int p=h.game.ped(Civ,float(i*4-15),20);h.game.P[p].vx=i%2?1.4f:-1.4f;}
        std::vector<int> traffic;for(int i=0;i<4;++i){const int c=h.game.car(float(i*10-15),-15);h.game.C[c].vx=float(i*2);traffic.push_back(c);const int d=h.game.ped(Cop,0,0);h.game.sit(d,c,-1);if(i<2){const int q=h.game.ped(Civ,0,0);h.game.sit(q,c,1);}}
        std::vector<int> mine;for(auto* n:{&g,&k})for(int i=0;i<3;++i){n->game.ped(Civ,50,float(i));n->game.car(60,float(i*5));}
        g.session.SetQuietPopulation(true);k.session.SetQuietPopulation(true);
        w.run(6000);w.same(h,g,6);w.same(h,k,6);REQUIRE(g.game.density==0&&h.game.density==1);
        for(auto* n:{&g,&k}){int local=0;for(auto& [i,p]:n->game.P)local+=p.ambient;REQUIRE(local==3);local=0;for(auto& [i,c]:n->game.C)local+=c.ambient;REQUIRE(local==3);} // nobody's own population was deleted
        // A pedestrian becomes a driver's passenger and gets out again: one identity throughout.
        const int walker=2;const auto net_of=[&](Node& n,int seat,uint32_t car)->uint32_t{for(auto& [id,e]:n.session.Peds().PartnerPeds())if(e.data.vehNetId==car&&e.data.seatIndex==seat)return id;return 0;};
        const uint32_t car=h.session.Vehicles().NetIdForHostHandle(traffic[3]);std::set<uint32_t> before;for(auto& [id,e]:g.session.Peds().PartnerPeds())before.insert(id);
        h.game.sit(walker,traffic[3],0);w.run(2500);const auto rider=net_of(g,0,car);REQUIRE(rider&&before.count(rider)&&net_of(k,0,car)==rider);w.same(h,g,6);
        h.game.C[traffic[3]].vx=0;w.run(600);h.game.leave(walker);w.run(2500);REQUIRE(!net_of(g,0,car)&&g.session.Peds().PartnerPeds().count(rider));w.same(h,g,6);
        // A guest rides with the host's player.
        h.game.sit(h.game.me,h.game.car(0,0),-1);w.run(1500);h.game.C[h.game.P[h.game.me].car].vx=12;w.run(2500);
        const auto& driver=seen(g,1);REQUIRE(driver.state.vehNetId&&g.game.P.at(driver.ped).car&&g.game.P.at(driver.ped).seat==-1);
        // A dead or removed NPC disappears from everybody's world.
        h.game.erase_ped(4);w.run(3500);w.same(h,g,8);
        // The host leaves: copies stay for a moment, then only own things go.
        g.session.Clear();REQUIRE(g.game.own_peds.empty()&&g.game.own_cars.empty()&&g.game.own_blips.empty()&&g.game.density==1);int left=0;for(auto& [i,p]:g.game.P)left+=!p.ambient&&i!=g.game.me;REQUIRE(!left);
        std::puts("shared NPCs, cars, seats, loss, population and cleanup");
    }
    { // Closed creation gates: markers work, nothing is ever created.
        World w;auto& a=w.add(1,1,0,0);auto& b=w.add(2,1,8,0);b.game.may_create_peds=b.game.may_create_cars=false;a.game.car(5,5);a.game.ped(Civ,3,3);
        w.run(4000);REQUIRE(b.game.created==0&&b.game.P.size()==1&&b.game.C.empty()&&b.game.B.size()==1&&b.game.refused>0);std::puts("closed allocation gates");
    }
    { // Handles vanish and their numbers are reused by the game itself.
        World w;auto& a=w.add(1,1,0,0);auto& b=w.add(2,1,8,0);a.game.car(10,5);w.run(2000);
        const int ped=seen(b,1).ped;int car=0;for(auto& [n,e]:b.session.Vehicles().PartnerVehicles())car=e.handle;REQUIRE(ped&&car);
        b.game.erase_ped(ped);b.game.C.erase(car);REQUIRE(b.game.ped(Civ,30,30)==ped&&b.game.car(33,30)==car);
        REQUIRE((b.game.C[car].model=0xCAFE,true));w.run(4000);REQUIRE(b.game.P.count(ped)&&b.game.P[ped].model==Civ&&b.game.C.count(car));
        std::printf("reused handles survive: ped at %.1f car at %.1f\n",b.game.P[ped].x,b.game.C[car].x);
        REQUIRE(b.game.P[ped].x==30&&b.game.C[car].x==33);
        REQUIRE(seen(b,1).ped!=ped&&b.game.P.count(seen(b,1).ped)&&b.game.B.size()==1); // and the player got a new body
    }
    std::puts("GrandCoopIV direct port: all simulated scenarios passed; real GTA not verified");
}
