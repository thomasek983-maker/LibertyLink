// SPDX-License-Identifier: GPL-3.0-only
// Read-only handoff between a native game-frame hook and authenticated launcher IPC.
// No sockets, TLS credentials, game mutations or story/LAN adapter calls here.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>

namespace llmp_community {
using Clock=std::chrono::steady_clock;
struct Position {float x=0,y=0,z=0;};
inline bool valid(Position p) noexcept {
    for(float x:{p.x,p.y,p.z})if(!std::isfinite(x)||std::abs(x)>100000.f)return false;
    return true;
}
// Server epoch + nonzero generation are opaque presentation identities, never
// an account, local mailbox generation, or authorization for gameplay effects.
struct PeerKey {
    std::array<uint8_t,16> epoch{}; uint64_t generation=0;
    bool empty() const noexcept {
        if(generation)return false;
        for(auto byte:epoch)if(byte)return false;
        return true;
    }
    bool valid() const noexcept {
        if(!generation)return false;
        for(auto byte:epoch)if(byte)return true;
        return false;
    }
    bool operator==(const PeerKey&)const=default;
};
struct Peer {uint8_t slot=0; uint32_t sequence=0; Position position{}; PeerKey key{};};
struct Snapshot { std::array<Peer,3> rows{}; uint8_t count=0; PeerKey self{}; };
inline bool valid_snapshot(const Snapshot& snapshot) noexcept {
    if(snapshot.count>snapshot.rows.size()||(!snapshot.self.empty()&&!snapshot.self.valid()))return false;
    unsigned seen=0;
    for(size_t i=0;i<snapshot.count;++i){
        const auto& p=snapshot.rows[i];
        if(!p.sequence||!valid(p.position))return false;
        if(snapshot.self.valid()){
            if(!p.key.valid()||p.key==snapshot.self||p.key.epoch!=snapshot.self.epoch||p.slot!=0)return false;
            for(size_t j=0;j<i;++j)if(snapshot.rows[j].key==p.key)return false;
        }else{
            if(!p.key.empty()||p.slot>3||(seen&(1u<<p.slot)))return false;
            seen|=1u<<p.slot;
        }
    }
    return true;
}
struct Capture {Position position; Clock::time_point at; uint64_t generation,epoch;};
struct Received {Snapshot snapshot;Clock::time_point at;uint64_t generation,epoch;};

class FrameMailbox {
public:
    // The launcher IPC worker is the only future caller of begin/end. A fresh
    // local epoch is mandatory; neither a LAN ID nor the user supplies it.
    bool begin(uint64_t generation,PeerKey self={}) {
        std::scoped_lock lock(mutex_);
        if((!self.empty()&&!self.valid())||!generation||generation<=last_||generation<=revokedThrough_.load()||generation_.load()!=0)return false;
        last_=generation;self_=self;
        capture_.reset(); peers_.reset(); safe_=false;
        ++epoch_;
        generation_=generation;
        return true;
    }
    bool end(uint64_t expected_generation) {
        std::scoped_lock lock(mutex_);
        if(!expected_generation||generation_.load()!=expected_generation)return false;
        generation_=0;self_={};
        safe_=false;
        ++epoch_;
        capture_.reset();peers_.reset();
        return true;
    }
    void end() { (void)end(generation_.load()); }
    bool admitted() const noexcept {
        const auto generation=generation_.load();
        return generation!=0&&generation>revokedThrough_.load();
    }
    // A coordinator can revoke its own generation without taking the mutex
    // or touching frame-thread state. A late stop for an older generation
    // cannot invalidate a newer session.
    void revoke(uint64_t generation) noexcept {
        if(!generation||generation_.load()!=generation)return;
        auto revoked=revokedThrough_.load();
        while(generation>revoked&&!revokedThrough_.compare_exchange_weak(revoked,generation)){}
    }

    // Game frame only. These calls never acquire the worker mutex in blocking mode.
    // The safety bit is invalidated even if a worker briefly holds the mailbox.
    // Also usable by the process-lifetime coordinator on another thread.
    // Unlike suspend(), this never writes the frame-thread stability counter.
    void invalidate() noexcept {
        safe_.store(false);
        ++epoch_;
    }
    void suspend() noexcept {
        invalidate();
        stable_=0; // frame thread only
    }
    bool frame(Position p,Clock::time_point now) noexcept {
        const auto generation=generation_.load();
        if(!generation||generation<=revokedThrough_.load()||!valid(p)){suspend();return false;}
        if(frameGeneration_!=generation){frameGeneration_=generation;suspend();}
        if(stable_<120){++stable_;return false;}
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||generation_.load()!=generation||generation<=revokedThrough_.load())return false;
        const auto epoch=epoch_.load();
        capture_=Capture{p,now,generation,epoch};
        safe_.store(true);
        return true;
    }
    // Worker only. Drop stale captures and recheck can_send immediately before
    // sending P; an already authorized in-flight request cannot be recalled.
    std::optional<Capture> take(Clock::time_point now) {
        std::scoped_lock lock(mutex_);
        const auto item=capture_;
        capture_.reset();
        if(!item||!can_send(*item,now))return std::nullopt;
        return item;
    }
    bool capture_current(const Capture& item) const noexcept {
        return safe_.load()&&item.generation!=0&&item.generation>revokedThrough_.load()&&
               generation_.load()==item.generation&&
               epoch_.load()==item.epoch;
    }
    bool can_send(const Capture& item,Clock::time_point now) const noexcept {
        return capture_current(item)&&now>=item.at&&now-item.at<=std::chrono::milliseconds(250);
    }
    // Worker only. Caller validates framing and authorization before invoking.
    bool publish(const Capture& request,const Snapshot& snap,Clock::time_point now) {
        std::scoped_lock lock(mutex_);
        if(!valid_snapshot(snap)||snap.self!=self_||!safe_.load()||generation_.load()!=request.generation||
           !request.generation||request.generation<=revokedThrough_.load()||
           epoch_.load()!=request.epoch||now<request.at||
           now-request.at>std::chrono::seconds(2))return false;
        peers_=Received{snap,now,request.generation,request.epoch};return true;
    }
    // Game frame only; stale or revoked records cannot reach game code.
    std::optional<Snapshot> peers(Clock::time_point now) noexcept {
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||!peers_||!safe_.load()||!generation_.load()||
           peers_->generation!=generation_.load()||peers_->generation<=revokedThrough_.load()||
           peers_->epoch!=epoch_.load()||
           now<peers_->at||now-peers_->at>std::chrono::milliseconds(500))return std::nullopt;
        return peers_->snapshot;
    }
private:
    std::mutex mutex_;
    std::atomic<uint64_t> generation_{0},epoch_{0},revokedThrough_{0};
    std::atomic<bool> safe_{false};
    uint64_t last_=0; // worker/mutex only
    PeerKey self_{}; // pinned CIP2 identity, worker/mutex only
    uint64_t frameGeneration_=0; // frame thread only
    unsigned stable_=0; // frame thread only
    std::optional<Capture> capture_;
    std::optional<Received> peers_;
};
inline FrameMailbox& mailbox(){static FrameMailbox instance;return instance;}
}
