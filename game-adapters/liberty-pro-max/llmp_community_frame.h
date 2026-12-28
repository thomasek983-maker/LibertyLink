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
// Native scene continuity only. "OutsideCar" means the engine's in-car
// predicate is false; it does NOT prove on-foot activity eligibility. Driver
// and vehicle handles are local observations, not allocation-lifetime proof,
// server ownership, model classification or reward authority. Never serialize
// this witness to LCT1/Entry/domain or treat it as a native verifier.
enum class SceneRole : uint8_t { OutsideCar, LocalDriver, OtherDriver };
struct SceneWitness {
    uint32_t ped=0,vehicle=0,driver=0;
    SceneRole role=SceneRole::OutsideCar;
    bool valid() const noexcept {
        if(!ped||ped==0xffffffffu)return false;
        if(role==SceneRole::OutsideCar)return vehicle==0&&driver==0;
        if(!vehicle||vehicle==0xffffffffu||!driver||driver==0xffffffffu)return false;
        if(role==SceneRole::LocalDriver)return driver==ped;
        if(role==SceneRole::OtherDriver)return driver!=ped;
        return false;
    }
    bool operator==(const SceneWitness&)const=default;
};
struct DedicatedScene {
    uint64_t tick=0;uint16_t minute=0;uint8_t weather=0;
    bool valid()const noexcept{return tick<=9223372036ULL&&minute==(480+(tick/2)%1440)%1440&&weather==(tick/360)%3;}
};
struct Capture {Position position; Clock::time_point at; uint64_t generation,epoch; SceneWitness scene;};
struct Received {Snapshot snapshot;Clock::time_point at;uint64_t generation,epoch;Clock::time_point requestAt;};

class FrameMailbox {
public:
    // The launcher IPC worker is the only future caller of begin/end. A fresh
    // local epoch is mandatory; neither a LAN ID nor the user supplies it.
    bool begin(uint64_t generation,PeerKey self={}) {
        std::scoped_lock lock(mutex_);
        if((!self.empty()&&!self.valid())||!generation||generation<=last_||generation<=revokedThrough_.load()||generation_.load()!=0)return false;
        last_=generation;self_=self;
        capture_.reset(); peers_.reset(); scene_.reset(); safe_=false;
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
        capture_.reset();peers_.reset();scene_.reset();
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
        ++epoch_;
        safe_.store(false);
    }
    void suspend() noexcept {
        invalidate();
        stable_=0; // frame thread only; the monotonic high-water remains
        stableScene_.reset();
    }
    bool frame(Position p,Clock::time_point now,SceneWitness scene) noexcept {
        const auto generation=generation_.load();
        if(!generation||generation<=revokedThrough_.load()||!valid(p)||!scene.valid()){suspend();return false;}
        if(frameGeneration_!=generation){
            frameGeneration_=generation;lastFrameAt_.reset();stableScene_.reset();stable_=0;
            frameEpoch_=epoch_.load();
        }
        // Never count duplicated/rolled-back timestamps as fresh frames.
        if(lastFrameAt_&&now<=*lastFrameAt_){suspend();return false;}
        const bool gap=lastFrameAt_&&now-*lastFrameAt_>FrameWindow;
        lastFrameAt_=now;
        if(gap||frameEpoch_!=epoch_.load()||!stableScene_||*stableScene_!=scene){
            // A WAIT gap, coordinator invalidation, ped/vehicle/driver change
            // all retire the old capture epoch. Requalify 120 new safe frames.
            suspend();frameEpoch_=epoch_.load();stableScene_=scene;
        }
        if(stable_<120){++stable_;return false;}
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||generation_.load()!=generation||generation<=revokedThrough_.load()||
           epoch_.load()!=frameEpoch_)return false;
        capture_=Capture{p,now,generation,frameEpoch_,scene};
        lastSafeTicks_.store(now.time_since_epoch().count());
        safe_.store(true);
        return generation_.load()==generation&&generation>revokedThrough_.load()&&epoch_.load()==frameEpoch_;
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
    bool capture_current(const Capture& item,Clock::time_point now) const noexcept {
        return current_at(item,now,read_heartbeat());
    }
    bool capture_current(const Capture& item) const noexcept {
        // Sample the clock AFTER the atomic heartbeat. A concurrent newer
        // game frame must not appear to come from the future to this worker.
        const auto heartbeat=read_heartbeat();
        return current_at(item,Clock::now(),heartbeat);
    }
    bool can_send(const Capture& item,Clock::time_point now) const noexcept {
        return capture_current(item,now)&&now>=item.at&&now-item.at<=FrameWindow;
    }
    bool can_send_now(const Capture& item) const noexcept {
        const auto heartbeat=read_heartbeat(),now=Clock::now();
        return current_at(item,now,heartbeat)&&now-item.at<=FrameWindow;
    }
    // Worker only. Caller validates framing and authorization before invoking.
    bool publish(const Capture& request,const Snapshot& snap,Clock::time_point now) {
        std::scoped_lock lock(mutex_);
        return publish_locked(request,snap,now);
    }
    bool publish_now(const Capture& request,const Snapshot& snap) {
        std::scoped_lock lock(mutex_);
        return publish_locked(request,snap,Clock::now());
    }
    // Game frame only; stale or revoked records cannot reach game code. A
    // recent network response is NOT sufficient if game callbacks stopped.
    std::optional<Snapshot> peers(Clock::time_point now) noexcept {
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||!peers_||!heartbeat_fresh(now,read_heartbeat())||!generation_.load()||
           peers_->generation!=generation_.load()||peers_->generation<=revokedThrough_.load()||
           peers_->epoch!=epoch_.load()||
           now<peers_->at||now-peers_->at>std::chrono::milliseconds(500))return std::nullopt;
        return peers_->snapshot;
    }
    // Dedicated scene evidence is descriptive, not a game native setter.
    bool publish_scene(const Capture& request,const DedicatedScene& scene,Clock::time_point now) {
        std::scoped_lock lock(mutex_);
        if(!self_.valid()||!scene.valid()||!capture_current(request,now)||
           now-request.at>std::chrono::milliseconds(750))return false;
        if(scene_&&scene_->generation==request.generation&&scene_->epoch==request.epoch&&
           (request.at<=scene_->requestAt||scene.tick<scene_->scene.tick))return false;
        scene_=ReceivedScene{scene,now,request.generation,request.epoch,request.at};return true;
    }
    std::optional<DedicatedScene> dedicated_scene(Clock::time_point now) noexcept {
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||!scene_||!heartbeat_fresh(now,read_heartbeat())||!generation_.load()||
           scene_->generation!=generation_.load()||scene_->generation<=revokedThrough_.load()||
           scene_->epoch!=epoch_.load()||now<scene_->at||now<scene_->requestAt||
           now-scene_->requestAt>std::chrono::milliseconds(1500))return {};
        return scene_->scene;
    }
private:
    static constexpr auto FrameWindow=std::chrono::milliseconds(250);
    static_assert(std::atomic<Clock::duration::rep>::is_always_lock_free,
        "frame heartbeat must never acquire a worker lock");
    Clock::time_point read_heartbeat() const noexcept {
        return Clock::time_point(Clock::duration(lastSafeTicks_.load()));
    }
    bool heartbeat_fresh(Clock::time_point now,Clock::time_point heartbeat) const noexcept {
        return safe_.load()&&now>=heartbeat&&now-heartbeat<=FrameWindow;
    }
    bool current_at(const Capture& item,Clock::time_point now,Clock::time_point heartbeat) const noexcept {
        return item.scene.valid()&&now>=item.at&&heartbeat_fresh(now,heartbeat)&&item.generation!=0&&
               item.generation>revokedThrough_.load()&&generation_.load()==item.generation&&epoch_.load()==item.epoch;
    }
    bool publish_locked(const Capture& request,const Snapshot& snap,Clock::time_point now) {
        if(!valid_snapshot(snap)||snap.self!=self_||!capture_current(request,now)||
           now-request.at>std::chrono::seconds(2))return false;
        // Never restamp a duplicate/older response within one capture epoch.
        if(peers_&&peers_->generation==request.generation&&peers_->epoch==request.epoch&&
           request.at<=peers_->requestAt)return false;
        peers_=Received{snap,now,request.generation,request.epoch,request.at};return true;
    }
    std::mutex mutex_;
    std::atomic<uint64_t> generation_{0},epoch_{0},revokedThrough_{0};
    std::atomic<bool> safe_{false};
    std::atomic<Clock::duration::rep> lastSafeTicks_{0};
    uint64_t last_=0; // worker/mutex only
    PeerKey self_{}; // pinned CIP2 identity, worker/mutex only
    uint64_t frameGeneration_=0,frameEpoch_=0; // frame thread only
    std::optional<Clock::time_point> lastFrameAt_;
    std::optional<SceneWitness> stableScene_;
    unsigned stable_=0; // frame thread only
    std::optional<Capture> capture_;
    std::optional<Received> peers_;
    struct ReceivedScene{DedicatedScene scene;Clock::time_point at;uint64_t generation,epoch;Clock::time_point requestAt;};
    std::optional<ReceivedScene> scene_;
};
inline FrameMailbox& mailbox(){static FrameMailbox instance;return instance;}
}
