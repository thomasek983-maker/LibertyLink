// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_frame_driver.h"
#include <cassert>
#include <map>
using namespace llct1;
using namespace std::chrono_literals;

struct Bridge {
    FrameMailbox box;
    bool live=true,legacy=false,closed=false;
    unsigned offers{},stops{};
    bool generation_live()const{return live&&!legacy&&!closed;}
    bool legacy_live()const{return live&&legacy&&!closed;}
    bool terminal()const{return closed;}
    void request_stop(){++stops;closed=true;box.suspend();}
    bool offer(const FrameInput& frame,FrameMailbox::Moment now){++offers;return box.offer(frame,now);}
    bool try_snapshot(Snapshot& out,FrameMailbox::Moment* at,FrameMailbox::Moment now){
        return generation_live()&&box.try_snapshot(out,now,at);
    }
    void receive(Snapshot snap,FrameMailbox::Moment now){
        auto capture=box.take(now);assert(capture);assert(box.publish(*capture,snap,now));
    }
};
struct Backend {
    using Ticket=ReplicaSet::Entity;
    using State=ReplicaSet::AllocationState;
    struct Entity{std::uint32_t model;Pose pose;std::uint64_t lifetime;};
    std::map<std::uint32_t,Entity> entities;
    bool stockAvailable=true,deferredDelete=false;
    unsigned models{},creates{},moves{},deletes{};
    bool model_available(std::uint32_t model){++models;assert(model==NativeFrameDriver::stockProxyModel);return stockAvailable;}
    Ticket create_owned(std::uint32_t model,Pose p){
        assert(model==0x879495E2u);++creates;entities.emplace(creates,Entity{model,p,creates});return {creates,creates};
    }
    State allocation_state(Ticket t){
        auto it=entities.find(t.handle);return it!=entities.end()&&it->second.lifetime==t.lifetime?State::Owned:State::Retired;
    }
    bool owns(Ticket t,std::uint32_t model,Pose p){
        auto it=entities.find(t.handle);return it!=entities.end()&&it->second.model==model&&it->second.lifetime==t.lifetime&&
            it->second.pose.x==p.x&&it->second.pose.y==p.y&&it->second.pose.z==p.z;
    }
    bool move_owned(Ticket t,std::uint32_t model,Pose old,Pose at){assert(owns(t,model,old));++moves;entities.at(t.handle).pose=at;return true;}
    bool remove_owned(Ticket t,std::uint32_t model,Pose p){
        assert(owns(t,model,p));++deletes;if(!deferredDelete)entities.erase(t.handle);return true;
    }
};
PeerKey key(std::uint64_t generation){PeerKey k{};k.epoch[0]=4;k.generation=generation;return k;}
int main(){
    auto now=FrameMailbox::Clock::now();unsigned samples=0;
    LocalFrame local{{0,9,0x6F0783F5u},{1,2,3}};
    bool safe=true;
    auto read=[&]()->std::optional<LocalFrame>{++samples;if(!safe)return {};return local;};
    using S=NativeFrameDriver::Status;
    struct WeakBackend {} weak;
    NativeFrameDriver blocked;Bridge refused;
    assert(blocked.frame(&refused,true,true,now,read,weak)==S::BlockedProvider&&refused.closed&&samples==0&&refused.offers==0);
    Backend bad;NativeFrameDriver noProfile;Bridge profileBridge;
    assert(noProfile.frame(&profileBridge,false,true,now,read,bad)==S::BlockedProfile&&profileBridge.closed&&!samples&&!bad.models);
    NativeFrameDriver unavailable;bad.stockAvailable=false;
    assert(unavailable.frame<Bridge>(nullptr,true,true,now,read,bad)==S::BlockedProvider&&!samples);
    // A live legacy stream must never receive a pose from real native driver.
    NativeFrameDriver legacy;Bridge legacyBridge;legacyBridge.legacy=true;Backend unused;
    assert(legacy.frame(&legacyBridge,true,true,now,read,unused)==S::Stopped&&legacyBridge.closed&&!legacyBridge.offers&&!samples);
    NativeFrameDriver driver;Bridge bridge;Backend backend;
    // Independent warmup precedes starting the actual process-owned worker.
    for(unsigned i=0;i<119;++i){now+=16ms;assert(driver.frame<Bridge>(nullptr,true,true,now,read,backend)==S::Warming);}
    now+=16ms;assert(driver.frame<Bridge>(nullptr,true,true,now,read,backend)==S::Ready);
    assert(!bridge.offers&&!backend.creates);
    now+=16ms;assert(driver.frame(&bridge,true,true,now,read,backend)==S::FrameProcessed&&bridge.offers==1&&!backend.creates);
    // Actual mailbox, valid generation snapshot and fixed model application.
    Snapshot snapshot{};snapshot.self=key(1);snapshot.count=1;snapshot.samples[0]={0,1,{4,5,6},key(2)};
    bridge.receive(snapshot,now+1ms);
    now+=16ms;assert(driver.frame(&bridge,true,true,now,read,backend)==S::FrameProcessed&&backend.creates==1);
    assert(!driver.cleanup_complete()&&backend.entities.begin()->second.model==0x879495E2u);
    // Native frame continuity vs request age, and real generation movement.
    for(unsigned i=0;i<7;++i){now+=16ms;assert(driver.frame(&bridge,true,true,now,read,backend)==S::FrameProcessed);}
    snapshot.samples[0].sequence=2;snapshot.samples[0].pose.x=8;
    bridge.receive(snapshot,now+1ms);now+=16ms;
    assert(driver.frame(&bridge,true,true,now,read,backend)==S::FrameProcessed&&backend.moves==1);
    // A lost worker/unsafe frame may not discard the live local obligation.
    safe=false;now+=16ms;
    assert(driver.frame(&bridge,true,true,now,read,backend)==S::CleanupPending&&bridge.closed&&!backend.deletes&&!driver.cleanup_complete());
    safe=true;backend.deferredDelete=true;
    for(unsigned i=0;i<119;++i){now+=16ms;assert(driver.frame<Bridge>(nullptr,true,true,now,read,backend)==S::CleanupPending&&!backend.deletes);}
    now+=16ms;assert(driver.frame<Bridge>(nullptr,true,true,now,read,backend)==S::CleanupPending&&backend.deletes==1);
    now+=16ms;assert(driver.frame<Bridge>(nullptr,true,true,now,read,backend)==S::CleanupPending&&backend.deletes==1);
    backend.entities.clear();now+=16ms;
    assert(driver.frame<Bridge>(nullptr,true,true,now,read,backend)==S::Stopped&&driver.cleanup_complete());
    // A stopped coordinator cannot silently reconnect; new admission needs
    // a separately owned instance even if the handle/model appears the same.
    Bridge second;now+=16ms;assert(driver.frame(&second,true,true,now,read,backend)==S::Stopped&&second.closed&&!second.offers);

    // Read-only private stage: explicit private/session and real profile gates,
    // NO allocation callbacks or mutable game operations at all.
    using O=PrivatePoseObserver::Status;
    PrivatePoseObserver denied;Bridge stage;const auto sampleCount=samples;
    assert(denied.frame(&stage,true,false,true,now,read)==O::Blocked&&stage.closed&&samples==sampleCount&&!stage.offers);
    PrivatePoseObserver observer;Bridge poseOnly;
    for(unsigned i=0;i<119;++i){now+=16ms;assert(observer.frame<Bridge>(nullptr,true,true,true,now,read)==O::Warming);}
    now+=16ms;assert(observer.frame<Bridge>(nullptr,true,true,true,now,read)==O::Ready&&!observer.peer_count());
    now+=16ms;assert(observer.frame(&poseOnly,true,true,true,now,read)==O::PoseQueued&&poseOnly.offers==1&&!observer.peer_count());
    poseOnly.receive(snapshot,now+1ms);now+=16ms;
    assert(observer.frame(&poseOnly,true,true,true,now,read)==O::SnapshotObserved&&observer.peer_count()==1);
    snapshot.count=0;poseOnly.receive(snapshot,now+1ms);now+=16ms;
    assert(observer.frame(&poseOnly,true,true,true,now,read)==O::SnapshotObserved&&observer.peer_count()==0);
    // Valid empty snapshot differs from no observation; changed self stops.
    snapshot.self=key(3);poseOnly.receive(snapshot,now+1ms);now+=16ms;
    assert(observer.frame(&poseOnly,true,true,true,now,read)==O::Stopped&&poseOnly.closed&&!observer.peer_count());
    PrivatePoseObserver continuity;
    const auto initial=now;
    for(unsigned i=0;i<119;++i){now+=16ms;assert(continuity.frame<Bridge>(nullptr,true,true,true,now,read)==O::Warming);}
    // Duplicate time and changing scene or long WAIT gap must requalify.
    assert(continuity.frame<Bridge>(nullptr,true,true,true,now,read)==O::Unsafe);
    assert(continuity.frame<Bridge>(nullptr,true,true,true,initial,read)==O::Unsafe);
    now+=16ms;local.scene.ped=10;assert(continuity.frame<Bridge>(nullptr,true,true,true,now,read)==O::Warming);
    now+=251ms;assert(continuity.frame<Bridge>(nullptr,true,true,true,now,read)==O::Warming);
}
