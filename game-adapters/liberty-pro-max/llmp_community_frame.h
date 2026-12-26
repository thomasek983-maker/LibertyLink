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
struct Peer {uint8_t slot=0; uint32_t sequence=0; Position position{};};
struct Snapshot { std::array<Peer,3> rows{}; uint8_t count=0; };
inline bool valid_snapshot(const Snapshot& snapshot) noexcept {
    if(snapshot.count>snapshot.rows.size())return false;
    unsigned seen=0;
    for(size_t i=0;i<snapshot.count;++i){
        const auto& p=snapshot.rows[i];
        if(p.slot>3||!p.sequence||!valid(p.position)||(seen&(1u<<p.slot)))return false;
        seen|=1u<<p.slot;
    }
    return true;
}
struct Capture {Position position; Clock::time_point at; uint64_t generation,epoch;};
struct Received {Snapshot snapshot;Clock::time_point at;uint64_t generation,epoch;};

class FrameMailbox {
public:
    // The launcher IPC worker is the only future caller of begin/end. A fresh
    // local epoch is mandatory; neither a LAN ID nor the user supplies it.
    bool begin(uint64_t generation) {
        std::scoped_lock lock(mutex_);
        if(!generation||generation<=last_)return false;
        last_=generation;
        capture_.reset(); peers_.reset(); safe_=false;
        ++epoch_;
        generation_=generation;
        return true;
    }
    void end() {
        std::scoped_lock lock(mutex_);
        generation_=0;
        safe_=false;
        ++epoch_;
        capture_.reset();peers_.reset();
    }
    bool admitted() const noexcept {return generation_.load()!=0;}

    // Game frame only. These calls never acquire the worker mutex in blocking mode.
    // The safety bit is invalidated even if a worker briefly holds the mailbox.
    void suspend() noexcept {
        safe_.store(false);
        stable_=0; // frame thread only
        ++epoch_;
    }
    bool frame(Position p,Clock::time_point now) noexcept {
        const auto generation=generation_.load();
        if(!generation||!valid(p)){suspend();return false;}
        if(frameGeneration_!=generation){frameGeneration_=generation;suspend();}
        if(stable_<120){++stable_;return false;}
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||generation_.load()!=generation)return false;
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
    bool can_send(const Capture& item,Clock::time_point now) const noexcept {
        return safe_.load()&&item.generation!=0&&generation_.load()==item.generation&&
               epoch_.load()==item.epoch&&now>=item.at&&now-item.at<=std::chrono::milliseconds(250);
    }
    // Worker only. Caller validates framing and authorization before invoking.
    bool publish(const Capture& request,const Snapshot& snap,Clock::time_point now) {
        std::scoped_lock lock(mutex_);
        if(!valid_snapshot(snap)||!safe_.load()||generation_.load()!=request.generation||
           !request.generation||epoch_.load()!=request.epoch||now<request.at||
           now-request.at>std::chrono::seconds(2))return false;
        peers_=Received{snap,now,request.generation,request.epoch};return true;
    }
    // Game frame only; stale or revoked records cannot reach game code.
    std::optional<Snapshot> peers(Clock::time_point now) noexcept {
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||!peers_||!safe_.load()||!generation_.load()||
           peers_->generation!=generation_.load()||peers_->epoch!=epoch_.load()||
           now<peers_->at||now-peers_->at>std::chrono::milliseconds(500))return std::nullopt;
        return peers_->snapshot;
    }
private:
    std::mutex mutex_;
    std::atomic<uint64_t> generation_{0},epoch_{0};
    std::atomic<bool> safe_{false};
    uint64_t last_=0; // worker/mutex only
    uint64_t frameGeneration_=0; // frame thread only
    unsigned stable_=0; // frame thread only
    std::optional<Capture> capture_;
    std::optional<Received> peers_;
};
inline FrameMailbox& mailbox(){static FrameMailbox instance;return instance;}
}
