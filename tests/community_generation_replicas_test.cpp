// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_replicas.h"
#include <cassert>
#include <limits>
#include <map>
#include <vector>
using namespace llct1;
using namespace std::chrono_literals;
struct MockOps {
    using Ticket=ReplicaSet::Entity;
    using AllocationState=ReplicaSet::AllocationState;
    struct Entity{std::uint32_t model;Pose pose;std::uint64_t lifetime;};
    bool reuseDuringMove=false,reuseDuringDelete=false;
    bool lookupUnavailable=false,deferredDelete=false,malformedCreation=false,aliasedCreation=false,recycledCreation=false,claimsBothOwned=false;
    unsigned deleteAttempts{};
    std::map<std::uint32_t,Entity> entities;
    std::uint32_t next=100;
    unsigned creates{},moves{},removes{};
    AllocationState allocation_state(Ticket e){
        if(lookupUnavailable)return AllocationState::Unavailable;
        auto it=entities.find(e.handle);
        return it!=entities.end()&&(it->second.lifetime==e.lifetime||claimsBothOwned)?AllocationState::Owned:AllocationState::Retired;
    }
    bool owns(Ticket e,std::uint32_t m,Pose p){
        auto it=entities.find(e.handle);
        return it!=entities.end()&&(it->second.lifetime==e.lifetime||claimsBothOwned)&&it->second.model==m&&it->second.pose.x==p.x&&it->second.pose.y==p.y&&it->second.pose.z==p.z;
    }
    Ticket create_owned(std::uint32_t m,Pose p){
        ++creates;
        if((aliasedCreation||recycledCreation)&&!entities.empty()){
            auto it=entities.begin();
            if(recycledCreation)it->second=Entity{m,p,creates};
            return {it->first,it->second.lifetime};
        }
        entities.emplace(++next,Entity{m,p,creates});
        return {next,malformedCreation?0u:creates};
    }
    bool move_owned(Ticket e,std::uint32_t m,Pose old,Pose p){
        if(reuseDuringMove)++entities.at(e.handle).lifetime;
        if(!owns(e,m,old))return false;
        ++moves;entities.at(e.handle).pose=p;return true;
    }
    bool remove_owned(Ticket e,std::uint32_t m,Pose p){
        ++deleteAttempts;
        if(reuseDuringDelete)++entities.at(e.handle).lifetime;
        if(!owns(e,m,p))return false;
        if(deferredDelete)return true; // independent destruction delayed
        ++removes;assert(entities.erase(e.handle)==1);return true;
    }
};
PeerKey key(std::uint64_t gen){PeerKey k{};k.epoch[2]=9;k.generation=gen;return k;}
void put_key(std::uint8_t* d,PeerKey k){
    for(unsigned i=0;i<16;++i)d[i]=k.epoch[i];
    put_u32(d+16,std::uint32_t(k.generation>>32));put_u32(d+20,std::uint32_t(k.generation));
}
int main(){
    std::array<std::uint8_t,82> wire{};wire[0]='T';wire[1]=2;
    for(unsigned i=0;i<2;++i){
        auto* row=wire.data()+2+i*40;put_key(row,key((1ull<<40)+i+1));put_u32(row+24,7);
        put_u32(row+28,std::bit_cast<std::uint32_t>(4.f));put_u32(row+32,std::bit_cast<std::uint32_t>(5.f));put_u32(row+36,std::bit_cast<std::uint32_t>(6.f));
    }
    const auto self=key(1);
    Snapshot snapshot{};
    assert(decode_generation_snapshot(wire,self,snapshot));
    assert(snapshot.samples[0].key.generation==(1ull<<40)+1&&snapshot.self==self);
    assert(!decode_snapshot(wire,snapshot));
    auto duplicate=wire;put_key(duplicate.data()+42,snapshot.samples[0].key);assert(!decode_generation_snapshot(duplicate,self,snapshot));
    auto foreign=wire;foreign[42+2]=8;assert(!decode_generation_snapshot(foreign,self,snapshot));
    auto own=wire;put_key(own.data()+2,self);assert(!decode_generation_snapshot(own,self,snapshot));
    auto invalid=wire;put_u32(invalid.data()+26,0);assert(!decode_generation_snapshot(invalid,self,snapshot));
    invalid=wire;put_u32(invalid.data()+30,std::bit_cast<std::uint32_t>(std::numeric_limits<float>::infinity()));assert(!decode_generation_snapshot(invalid,self,snapshot));
    assert(!decode_generation_snapshot(std::span(wire).first(81),self,snapshot));
    std::array<std::uint8_t,2> empty{'T',0};Snapshot zero{};assert(decode_generation_snapshot(empty,self,zero)&&zero.count==0&&zero.self==self);

    auto time=ReplicaSet::Clock::now();
    ReplicaSet replicas;MockOps ops;
    auto frame=[&](Snapshot* p,std::chrono::milliseconds t){return replicas.frame(p,time+t,time+t,{0,0,0},123,ops);};
    assert(frame(&snapshot,0ms)&&ops.creates==1);
    assert(frame(&snapshot,100ms)&&ops.creates==2);
    auto swapped=snapshot;std::swap(swapped.samples[0],swapped.samples[1]);
    assert(frame(&swapped,200ms)&&ops.creates==2&&ops.removes==0);
    swapped.samples[0].sequence=8;swapped.samples[0].pose.x=10;
    assert(frame(&swapped,300ms)&&ops.moves==1);
    swapped.samples[0].sequence=9;swapped.samples[0].pose.x=11;
    assert(frame(&swapped,350ms)&&ops.moves==1);
    assert(frame(&swapped,400ms)&&ops.moves==2);
    auto replacement=swapped;replacement.samples[1].key=key(999);replacement.samples[1].sequence=1;
    assert(frame(&replacement,500ms)&&ops.removes==1&&ops.creates==3);
    auto outOfRange=replacement;outOfRange.samples[1].sequence++;outOfRange.samples[1].pose.x=250;
    assert(frame(&outOfRange,600ms)&&ops.removes==2);
    // Generation identity remains even if presentation is out of range; rollback rejects all.
    auto rollback=outOfRange;rollback.samples[1].sequence--;
    assert(!frame(&rollback,700ms)&&ops.removes==3&&ops.entities.empty());

    assert(frame(&snapshot,800ms)&&ops.creates==4);
    assert(frame(nullptr,1200ms)&&ops.creates==4&&ops.removes==3);
    assert(frame(nullptr,1551ms)&&ops.removes==4);
    assert(frame(&snapshot,1600ms));
    replicas.suspend(); // unsafe frame: no mutation
    assert(ops.removes==4);
    assert(frame(nullptr,1650ms)&&ops.removes==5);
    assert(frame(&snapshot,1700ms));
    // A reused handle has the same local bytes except for exact lifetime.
    auto it=ops.entities.begin();++it->second.lifetime;
    assert(frame(&zero,1800ms)&&ops.removes==5&&ops.entities.size()==1);
    ops.entities.clear();
    assert(frame(&snapshot,1900ms));
    Snapshot legacy{};legacy.count=1;legacy.samples[0]={1,1,{1,2,3}};
    assert(!frame(&legacy,2000ms)&&ops.entities.empty());
    assert(frame(&snapshot,2100ms));
    auto sameSequence=snapshot;sameSequence.samples[0].pose.x=77;
    assert(!frame(&sameSequence,2200ms)&&ops.entities.empty());

    // Old native callback shape must never spawn or mutate without lifetime proof.
    struct Weak {
        bool touched=false;
        unsigned create(unsigned,Pose){touched=true;return 1;}
        bool owned(unsigned,unsigned,Pose){touched=true;return true;}
        void move(unsigned,Pose){touched=true;}
        void remove(unsigned){touched=true;}
    } weak;
    static_assert(!ReplicaSet::exact_backend<Weak>);
    assert(!replicas.frame(&snapshot,time,time,{0,0,0},123,weak)&&!weak.touched);
    assert(replicas.clear(weak));
    assert(!weak.touched);
    // The old exact-looking callback shape (no tri-state retirement proof)
    // is also rejected before any callback can be invoked.
    struct Inexact {
        ReplicaSet::Entity create_owned(unsigned,Pose){assert(false);return {};}
        bool owns(ReplicaSet::Entity,unsigned,Pose){assert(false);return false;}
        bool move_owned(ReplicaSet::Entity,unsigned,Pose,Pose){assert(false);return false;}
        bool remove_owned(ReplicaSet::Entity,unsigned,Pose){assert(false);return false;}
    } inexact;
    static_assert(!ReplicaSet::exact_backend<Inexact>);
    assert(!replicas.frame(&snapshot,time,time,{0,0,0},123,inexact));
    // The same model, handle AND coordinates can now belong to another ped.
    snapshot.count=1;
    assert(frame(&snapshot,2300ms));
    auto removed=ops.removes,moved=ops.moves;
    ++ops.entities.begin()->second.lifetime;
    assert(frame(&zero,2400ms)&&ops.removes==removed&&ops.entities.size()==1);
    ops.entities.clear();
    assert(frame(&snapshot,2500ms));
    ops.reuseDuringMove=true;
    snapshot.samples[0].sequence++;snapshot.samples[0].pose.x++;
    assert(!frame(&snapshot,2600ms)&&ops.moves==moved&&ops.removes==removed&&ops.entities.size()==1);
    ops.entities.clear();ops.reuseDuringMove=false;
    assert(frame(&snapshot,2700ms));
    ops.reuseDuringDelete=true;
    assert(replicas.clear(ops)&&replicas.clear(ops)&&replicas.cleanup_complete());
    assert(ops.removes==removed&&ops.entities.size()==1);
    ops.entities.clear();ops.reuseDuringDelete=false;

    // Lookup failure is neither Gone nor a license to re-create. The exact
    // allocation remains an obligation through stop and a later safe frame.
    assert(frame(&snapshot,2800ms));
    assert(!replicas.clear(weak)&&!replicas.cleanup_complete()&&!weak.touched);
    ops.lookupUnavailable=true;
    replicas.suspend();
    const auto attempts=ops.deleteAttempts;
    assert(!replicas.clear(ops)&&!replicas.cleanup_complete());
    assert(!frame(&snapshot,2900ms)&&ops.deleteAttempts==attempts);
    ops.lookupUnavailable=false;
    assert(replicas.clear(ops)&&replicas.cleanup_complete()&&ops.entities.empty());

    // A mismatched model on a still-owned lifetime must not falsely acknowledge
    // cleanup (or delete the unexpected entity).
    assert(frame(&snapshot,3000ms));
    auto changed=ops.entities.begin();
    auto oldModel=changed->second.model;changed->second.model=999;
    assert(!replicas.clear(ops)&&!replicas.cleanup_complete());
    changed->second.model=oldModel;
    assert(replicas.clear(ops)&&replicas.cleanup_complete());

    // Delete can be asynchronous even after a successful callback. Do not
    // issue a second destructive call, nor accept the ACK as retirement.
    assert(frame(&snapshot,3100ms));
    ops.deferredDelete=true;
    const auto before=ops.deleteAttempts;
    assert(!replicas.clear(ops)&&!replicas.cleanup_complete());
    assert(!replicas.clear(ops)&&ops.deleteAttempts==before+1);
    ops.lookupUnavailable=true;
    assert(!replicas.clear(ops)&&ops.deleteAttempts==before+1);
    ops.lookupUnavailable=false;
    assert(!frame(&snapshot,3200ms)&&ops.deleteAttempts==before+1);
    ops.entities.clear(); // independent mocked engine destruction
    assert(replicas.clear(ops)&&replicas.cleanup_complete());
    ops.deferredDelete=false;

    // Provider contract violation: create returned an already tracked exact
    // handle+lifetime, not a fresh identity. Neither duplicate row nor its
    // apparent success may permit repeated destructive operations.
    {
        ReplicaSet duplicateReplicas;MockOps duplicateOps;
        Snapshot pair=snapshot;pair.count=2;
        pair.samples[1]=pair.samples[0];pair.samples[1].key=key(900);
        auto duplicateFrame=[&](std::chrono::milliseconds t){
            return duplicateReplicas.frame(&pair,time+t,time+t,{0,0,0},123,duplicateOps);
        };
        assert(duplicateFrame(3500ms)&&duplicateOps.creates==1);
        duplicateOps.aliasedCreation=true;duplicateOps.deferredDelete=true;
        assert(!duplicateFrame(3600ms)&&duplicateOps.creates==2);
        assert(duplicateOps.deleteAttempts==0&&!duplicateReplicas.cleanup_complete());
        assert(!duplicateReplicas.clear(duplicateOps)&&duplicateOps.deleteAttempts==0);
        duplicateOps.lookupUnavailable=true;
        assert(!duplicateFrame(3700ms)&&duplicateOps.deleteAttempts==0&&duplicateOps.creates==2);
        duplicateOps.lookupUnavailable=false;duplicateOps.entities.clear();
        assert(!duplicateReplicas.clear(duplicateOps)&&!duplicateReplicas.cleanup_complete());
        // The failed create might have allocated an unidentified entity:
        // even known retirement is not proof all allocations retired.
        duplicateOps.aliasedCreation=false;
        assert(!duplicateFrame(3800ms)&&duplicateOps.creates==2);
    }
    // Same raw handle with a *different* exact lifetime is not an aliased
    // token: old retirement and new retirement remain separate obligations.
    {
        ReplicaSet recycledReplicas;MockOps recycledOps;
        Snapshot pair=snapshot;pair.count=2;
        pair.samples[1]=pair.samples[0];pair.samples[1].key=key(901);
        auto recycledFrame=[&](std::chrono::milliseconds t){
            return recycledReplicas.frame(&pair,time+t,time+t,{0,0,0},123,recycledOps);
        };
        assert(recycledFrame(3900ms)&&recycledOps.creates==1);
        recycledOps.recycledCreation=true;recycledOps.deferredDelete=true;
        assert(!recycledFrame(4000ms)&&recycledOps.creates==2&&recycledOps.deleteAttempts==1);
        assert(!recycledReplicas.clear(recycledOps)&&recycledOps.deleteAttempts==1);
        recycledOps.entities.clear();
        assert(recycledReplicas.clear(recycledOps)&&recycledReplicas.cleanup_complete());
    }

    // Neither of two conflicting lifetime claims for the same raw handle
    // can authorize a native delete. Wait until independent retirement of
    // one of the exact lifetimes establishes which allocation may be owned.
    {
        ReplicaSet conflictingReplicas;MockOps conflictingOps;
        Snapshot pair=snapshot;pair.count=2;
        pair.samples[1]=pair.samples[0];pair.samples[1].key=key(902);
        auto conflictingFrame=[&](std::chrono::milliseconds t){
            return conflictingReplicas.frame(&pair,time+t,time+t,{0,0,0},123,conflictingOps);
        };
        assert(conflictingFrame(4100ms)&&conflictingOps.creates==1);
        conflictingOps.recycledCreation=true;conflictingOps.claimsBothOwned=true;
        conflictingOps.deferredDelete=true;
        assert(!conflictingFrame(4200ms)&&conflictingOps.deleteAttempts==0);
        assert(!conflictingReplicas.clear(conflictingOps)&&conflictingOps.deleteAttempts==0);
        conflictingOps.lookupUnavailable=true;
        assert(!conflictingReplicas.clear(conflictingOps)&&conflictingOps.deleteAttempts==0);
        conflictingOps.lookupUnavailable=false;conflictingOps.claimsBothOwned=false;
        assert(!conflictingReplicas.clear(conflictingOps)&&conflictingOps.deleteAttempts==1);
        assert(!conflictingReplicas.clear(conflictingOps)&&conflictingOps.deleteAttempts==1);
        conflictingOps.entities.clear();
        assert(conflictingReplicas.clear(conflictingOps)&&conflictingReplicas.cleanup_complete());
    }

    // Partial creation is irrecoverable without an out-of-process teardown
    // witness; no further create and no dishonest cleanup acknowledgement.
    ops.malformedCreation=true;
    assert(!frame(&snapshot,3300ms)&&!replicas.cleanup_complete());
    const auto total=ops.creates;
    ops.entities.clear();ops.malformedCreation=false;
    assert(!replicas.clear(ops)&&!frame(&snapshot,3400ms)&&ops.creates==total);
}
