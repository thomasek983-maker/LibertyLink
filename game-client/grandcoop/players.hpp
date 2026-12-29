// SPDX-License-Identifier: GPL-3.0-only
// Feeds LibertyLink's LAN session into the ported GrandCoopIV player code.
// Same file on Windows and Mac. Needs llmp_native_net.h before it.
#pragma once
#include "session.hpp"
#include <unordered_map>

namespace llmp_native {
// Opt-in pilot. Off: nothing below runs. On: the ported code alone shows remote
// players (body, gait, car, seat, marker, name) and LibertyLink's own avatars,
// markers and tags for them stay away.
// Never together with LLMP_SYNC_TAKE_HOST_CARS: there the driven car is the
// host's own car, and the port would put a second one on top of it.
inline bool upstream_players_enabled(){static const bool on=[]{const auto set=[](const char* n){const char* v=std::getenv(n);return v&&std::strcmp(v,"1")==0;};return set("LLMP_UPSTREAM_PLAYERS")&&!set("LLMP_SYNC_TAKE_HOST_CARS");}();return on;}

class UpstreamPlayers {
    mutable gciv::Session session_;
    struct Known {uint32_t id=0,seq=0,car_kind=0,vehicle=0,car_net=0;uint16_t generation=0;Pose last{};Clock::time_point at{};float vx=0,vy=0;bool any=false;};
    std::unordered_map<uint64_t,Known> known_;
    uint32_t next_id_=2; // 1 is this player
    Clock::time_point ticked_{};
    static constexpr uint32_t OwnCar=0x3fffffffu;
    int32_t own_car_=0;
    static uint32_t ms(Clock::time_point t){return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count());}
public:
    explicit UpstreamPlayers(gciv::NativeHost& host):session_(host){
        session_.net.local_id=1;
        session_.externalVehicle=[this](uint32_t net)->gciv::iv::Vehicle{return net==OwnCar?own_car_:0;};
    }
    // Script thread, once per frame. meta(id) is the peer's last world record.
    template<class Peers,class Meta>
    void tick(const Peers& peers,uint64_t self,bool connected,int32_t own_car,Clock::time_point now,Meta meta){
        if(!connected||!self){clear();return;}
        own_car_=own_car;
        for(auto it=known_.begin();it!=known_.end();){
            if(std::none_of(peers.begin(),peers.end(),[&](const Remote& p){return p.id==it->first;})){session_.RemovePlayer(it->second.id);it=known_.erase(it);}
            else ++it;
        }
        for(const Remote& p:peers){
            if(!p.id||p.id==self||!valid(p.goal)||!remote_pose_fresh(p.seen,now))continue;
            auto& k=known_[p.id];
            if(!k.id)k.id=next_id_++;
            if(k.any&&int32_t(p.seq-k.seq)<=0)continue;
            publish(p,k,meta(p.id),self,now);
        }
        // Upstream drops a car that is no longer reported only while batches keep
        // coming. An empty batch says just that: the session is alive.
        gciv::VehicleBatchPayload alive{};alive.timestampMs=ms(now);
        if(std::any_of(peers.begin(),peers.end(),[&](const Remote& p){return p.id&&remote_pose_fresh(p.seen,now);}))session_.OnVehicleBatch(alive,1,ms(now));
        const float dt=ticked_==Clock::time_point{}||now<=ticked_?.016f:std::min(.25f,std::chrono::duration<float>(now-ticked_).count());
        ticked_=now;
        session_.Tick(ms(now),dt,true,true);
    }
    void clear(){
        if(!known_.empty()||session_.Players().size())session_.Clear();
        known_.clear();ticked_={};
    }
    // What the port made. LibertyLink's own scans must not treat these as the
    // local world, or a host would send a player's body to everyone as an NPC.
    bool owns_ped(uint32_t h)const{return gciv::IVHooks::Instance().OwnsPed(int32_t(h));}
    bool owns_car(uint32_t h)const{return gciv::IVHooks::Instance().OwnsVehicle(int32_t(h));}
    const gciv::RemotePlayer* find(uint64_t peer)const{
        const auto k=known_.find(peer);if(k==known_.end())return nullptr;
        const auto p=session_.Players().find(k->second.id);return p==session_.Players().end()?nullptr:&p->second;
    }
    // LibertyLink's avatar record is a read-only view here: its world scans, name
    // tags and the local "ride along" key keep working, and nothing in it is
    // ever deleted through this record.
    template<class Avatar>void view(Avatar& a,const Remote& r)const{
        a=Avatar{};
        const auto* rp=r.id?find(r.id):nullptr;
        if(!rp||!owns_ped(uint32_t(rp->ped)))return;
        a.id=r.id;a.ped=decltype(a.ped)(rp->ped);a.model=rp->spawnedModel;a.current=r.goal;
        const auto& k=known_.at(r.id);
        if(!driving(r.goal)||!k.car_net)return;
        const auto car=session_.Vehicles().GetLocalVehicleByNetId(k.car_net,false);
        if(car&&owns_car(uint32_t(car))){a.car=decltype(a.car)(car);a.car_kind=r.goal.car;a.car_serial=r.goal.vehicle;a.car_borrowed=true;}
    }
private:
    void publish(const Remote& p,Known& k,const WorldEntity* meta,uint64_t self,Clock::time_point now){
        const bool fresh=meta&&meta->id==p.id&&meta->kind==WorldPlayer&&meta->op!=WorldDespawn&&remote_pose_fresh(meta->seen,now);
        if(!fresh)return; // no model or body state: unknown is not "standing still"
        gciv::PlayerStatePayload s{};
        s.playerId=k.id;s.timestampMs=ms(now);
        s.modelHash=remote_avatar_model(meta->model);s.weaponHash=meta->animation;
        s.posX=p.goal.x;s.posY=p.goal.y;s.posZ=p.goal.z;s.heading=p.goal.h;s.health=int16_t(std::min<uint16_t>(meta->health,1000));
        // The pose stream has no velocity. Derive it from two poses; the slower
        // world record only fills in before there are two.
        if(k.any&&p.seen>k.at){
            const float t=std::chrono::duration<float>(p.seen-k.at).count(),dx=p.goal.x-k.last.x,dy=p.goal.y-k.last.y;
            if(t>=.02f&&t<=1.f&&std::hypot(dx,dy)<=100.f*t){k.vx=dx/t;k.vy=dy/t;}
            else k.vx=k.vy=0;
        }else if(std::isfinite(meta->vx)&&std::isfinite(meta->vy)){k.vx=meta->vx;k.vy=meta->vy;}
        s.velX=k.vx;s.velY=k.vy;
        const uint16_t body=meta->state;
        if(body&16)s.flags|=gciv::PF_RAGDOLL;
        if(body&128)s.flags|=gciv::PF_DEAD;
        if(body&(8|32)&&s.weaponHash)s.flags|=gciv::PF_AIMING;
        if(body&8&&s.weaponHash)s.flags|=gciv::PF_SHOOTING;
        const float speed=std::hypot(k.vx,k.vy),turn=p.goal.h*3.14159265f/180.f;
        s.aimX=p.goal.x-std::sin(turn)*20.f;s.aimY=p.goal.y+std::cos(turn)*20.f;s.aimZ=p.goal.z+.4f;
        s.seatIndex=-2;
        if(p.goal.car){
            const bool driver=p.goal.seat==0;
            const uint32_t net=driver?car(p,k,*meta,now):p.goal.owner==self?OwnCar:car_of(p.goal.owner);
            if(net){s.flags|=gciv::PF_IN_VEHICLE;s.vehNetId=net;s.seatIndex=driver?int8_t(-1):int8_t(p.goal.seat-1);}
        }else{
            k.car_kind=k.vehicle=k.car_net=0;
            if(speed>5.5f)s.flags|=gciv::PF_ON_FOOT_SPRINT;else if(speed>2.5f)s.flags|=gciv::PF_ON_FOOT_RUN;
        }
        k.seq=p.seq;k.last=p.goal;k.at=p.seen;k.any=true;
        session_.OnPlayerState(s,p.nickname,p.seq,ms(now));
    }
    uint32_t car_of(uint64_t owner)const{const auto it=known_.find(owner);return it==known_.end()?0:it->second.car_net;}
    uint32_t car(const Remote& p,Known& k,const WorldEntity&,Clock::time_point now){
        if(!k.car_net||k.car_kind!=p.goal.car||k.vehicle!=p.goal.vehicle){
            // Another car is another entity, even with the same model.
            k.car_kind=p.goal.car;k.vehicle=p.goal.vehicle;++k.generation;k.car_net=0x40000000u|(k.id&0xfffu)<<16|k.generation;
        }
        gciv::VehicleBatchPayload b{};b.timestampMs=ms(now);b.count=1;auto& v=b.vehicles[0];
        v.netId=k.car_net;v.modelHash=car_hash(p.goal.car);v.ownerPlayerId=k.id;v.flags=gciv::VF_ENGINE_ON;v.seatCount=4;
        v.posX=p.goal.x;v.posY=p.goal.y;v.posZ=p.goal.z;v.velX=k.vx;v.velY=k.vy;
        const float half=p.goal.h*3.14159265f/360.f;v.qz=std::sin(half);v.qw=std::cos(half);v.engineHealth=1000.f;
        session_.OnVehicleBatch(b,k.id,ms(now));
        return k.car_net;
    }
};
}
