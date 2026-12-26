// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "community_pipe_client.h"
#include <chrono>
#include <algorithm>
#include <array>
#include <concepts>
namespace llct1 {
// Main-script-thread only. No networking, model selection or game handles
// from peers: every remote is identified solely by the server's generation key.
class ReplicaSet {
public:
    // The backend must obtain a fresh lifetime identity from the engine
    // at creation, and compare it again within every mutation. A local
    // handle table, position, model or server generation cannot prove this.
    struct Entity {
        std::uint32_t handle{};
        std::uint64_t lifetime{};
        explicit operator bool()const noexcept{return handle && lifetime;}
    };
    template<class Ops> static constexpr bool exact_backend=requires(Ops& ops,Entity e,std::uint32_t model,Pose p){
        { ops.create_owned(model,p) } -> std::same_as<Entity>;
        { ops.owns(e,model,p) } -> std::same_as<bool>;
        { ops.move_owned(e,model,p,p) } -> std::same_as<bool>;
        { ops.remove_owned(e,model,p) } -> std::same_as<bool>;
    };
    using Clock=std::chrono::steady_clock;
    using Moment=Clock::time_point;
private:
    struct Row {
        PeerKey key{};std::uint32_t sequence{},appliedSequence{};
        Pose goal{},applied{};Entity entity{};std::uint32_t model{};
        Moment lastApply{};
    };
    std::array<Row,3> rows_{};
    PeerKey self_{};
    Moment lastSnapshot_{};
    Moment lastSpawn_{};
    bool invalid_=true;
    static bool equal(Pose a,Pose b) noexcept {return a.x==b.x&&a.y==b.y&&a.z==b.z;}
    static bool nearby(Pose a,Pose b,float range) noexcept {
        float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
        return a.valid()&&b.valid()&&x*x+y*y+z*z<=range*range;
    }
    template<class Ops> static void remove_handle(Row& r,Ops& ops) {
        if constexpr(exact_backend<Ops>){
            if(r.entity && ops.owns(r.entity,r.model,r.applied))
                ops.remove_owned(r.entity,r.model,r.applied);
        }
        r.entity={};r.model=0;r.appliedSequence=0;r.lastApply={};
    }
    template<class Ops> void remove(Row& r,Ops& ops){remove_handle(r,ops);r={};}
    const Sample* find(const Snapshot& snapshot,const PeerKey& key) const noexcept {
        for(unsigned i=0;i<snapshot.count;++i)if(snapshot.samples[i].key==key)return &snapshot.samples[i];
        return nullptr;
    }
public:
    // Unsafe game phase: forget the snapshot immediately, but do not call game
    // natives in cutscenes/loading. Frozen non-colliding replicas are retired
    // on the next verified safe frame, using the local ownership check again.
    void suspend() noexcept{invalid_=true;}
    template<class Ops> void clear(Ops& ops){
        for(auto& row:rows_)remove(row,ops);
        self_={};lastSnapshot_={};lastSpawn_={};invalid_=true;
    }
    template<class Ops> bool frame(const Snapshot* snapshot,Moment captured,Moment now,Pose local,std::uint32_t fixedModel,Ops& ops){
        // Existing Win32 callbacks only compare model and proximity. Refuse
        // them before even calling create, which itself mutates the world.
        if constexpr(!exact_backend<Ops>){suspend();return false;}
        else return apply(snapshot,captured,now,local,fixedModel,ops);
    }
private:
    template<class Ops> bool apply(const Snapshot* snapshot,Moment captured,Moment now,Pose local,std::uint32_t fixedModel,Ops& ops){
        using namespace std::chrono_literals;
        if(invalid_)clear(ops);
        if(!snapshot){
            if(lastSnapshot_==Moment{}||now<lastSnapshot_||now-lastSnapshot_>750ms)clear(ops);
            return true;
        }
        auto bad=[&]{clear(ops);return false;};
        if(!snapshot->self.valid()||snapshot->count>rows_.size()||!local.valid()||!fixedModel||
            captured==Moment{}||now<captured||now-captured>750ms)return bad();
        if(self_.valid()&&self_!=snapshot->self)return bad();
        if(lastSnapshot_!=Moment{}&&captured<lastSnapshot_)return bad();
        // Validate the entire untrusted snapshot before any entity mutation.
        for(unsigned i=0;i<snapshot->count;++i){
            const auto& s=snapshot->samples[i];
            if(!s.key.valid()||s.key==snapshot->self||s.key.epoch!=snapshot->self.epoch||!s.sequence||!s.pose.valid())return bad();
            for(unsigned j=0;j<i;++j)if(snapshot->samples[j].key==s.key)return bad();
            for(const auto& r:rows_)if(r.key==s.key&&(s.sequence<r.sequence||
                (s.sequence==r.sequence&&!equal(s.pose,r.goal))))return bad();
        }
        self_=snapshot->self;lastSnapshot_=captured;invalid_=false;
        // Full snapshots: absence removes a generation. Reordering peer rows
        // does not change handles, and a fresh generation cannot inherit one.
        for(auto& r:rows_)if(r.key.valid()&&!find(*snapshot,r.key))remove(r,ops);
        for(unsigned i=0;i<snapshot->count;++i){
            const auto& s=snapshot->samples[i];
            Row* row=nullptr;
            for(auto& r:rows_)if(r.key==s.key){row=&r;break;}
            if(!row)for(auto& r:rows_)if(!r.key.valid()){row=&r;break;}
            if(!row)return bad();
            auto& r=*row;
            r.key=s.key;r.sequence=s.sequence;r.goal=s.pose;
            if(r.entity&&!ops.owns(r.entity,r.model,r.applied))return bad();
            if(!nearby(local,r.goal,120.f)){remove_handle(r,ops);continue;}
            if(r.entity&&r.model!=fixedModel)remove_handle(r,ops);
            if(!r.entity){
                if(lastSpawn_!=Moment{}&&(now<lastSpawn_||now-lastSpawn_<100ms))continue;
                lastSpawn_=now;
                const auto created=ops.create_owned(fixedModel,r.goal);
                if(!created.handle&&!created.lifetime)continue; // model still loading
                if(!created||!ops.owns(created,fixedModel,r.goal))return bad();
                // A faulty backend returning an already owned handle must not
                // mutate/delete another generation's entity.
                for(const auto& other:rows_)if(other.entity.handle==created.handle)return bad();
                r.entity=created;r.model=fixedModel;r.applied=r.goal;
                r.appliedSequence=r.sequence;r.lastApply=now;
            }else if(r.appliedSequence!=r.sequence&&(now>=r.lastApply&&now-r.lastApply>=100ms)){
                // Frozen local-only presentation, bounded to 10 coordinate writes/s.
                if(!ops.move_owned(r.entity,r.model,r.applied,r.goal))return bad();
                r.applied=r.goal;r.appliedSequence=r.sequence;r.lastApply=now;
            }
        }
        return true;
    }
};
} // namespace llct1
