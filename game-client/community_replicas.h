// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "community_pipe_client.h"
#include <chrono>
#include <algorithm>
#include <array>
namespace llct1 {
// Main-script-thread only. No networking, model selection or game handles
// from peers: every remote is identified solely by the server's generation key.
class ReplicaSet {
public:
    using Clock=std::chrono::steady_clock;
    using Moment=Clock::time_point;
private:
    struct Row {
        PeerKey key{};std::uint32_t sequence{},appliedSequence{};
        Pose goal{},applied{};std::uint32_t handle{},model{};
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
        if(r.handle&&ops.owned(r.handle,r.model,r.applied))ops.remove(r.handle);
        r.handle=0;r.model=0;r.appliedSequence=0;r.lastApply={};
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
            if(r.handle&&!ops.owned(r.handle,r.model,r.applied)){r.handle=0;r.model=0;r.appliedSequence=0;r.lastApply={};}
            if(!nearby(local,r.goal,120.f)){remove_handle(r,ops);continue;}
            if(r.handle&&r.model!=fixedModel)remove_handle(r,ops);
            if(!r.handle){
                if(lastSpawn_!=Moment{}&&(now<lastSpawn_||now-lastSpawn_<100ms))continue;
                lastSpawn_=now;
                const auto handle=ops.create(fixedModel,r.goal);
                if(!handle)continue;
                // A faulty backend returning an already owned handle must not
                // mutate/delete another generation's entity.
                bool duplicate=false;for(const auto& other:rows_)if(other.handle==handle)duplicate=true;
                if(duplicate)continue;
                r.handle=handle;r.model=fixedModel;r.applied=r.goal;
                r.appliedSequence=r.sequence;r.lastApply=now;
            }else if(r.appliedSequence!=r.sequence&&(now>=r.lastApply&&now-r.lastApply>=100ms)){
                // Frozen local-only presentation, bounded to 10 coordinate writes/s.
                if(ops.owned(r.handle,r.model,r.applied)){
                    ops.move(r.handle,r.goal);r.applied=r.goal;r.appliedSequence=r.sequence;r.lastApply=now;
                }
            }
        }
        return true;
    }
};
} // namespace llct1
