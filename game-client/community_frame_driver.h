// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "community_frame_bridge.h"
#include "community_replicas.h"

namespace llct1 {
// Private on-foot continuity observation, not exact allocation ownership or a
// reward witness. Never serialize the local player/ped/model to the transport.
struct LocalScene {
    std::uint32_t player{},ped{},model{};
    bool valid()const noexcept{return ped&&ped!=0xffffffffu&&model;}
    bool operator==(const LocalScene&)const=default;
};
struct LocalFrame {
    LocalScene scene{};
    Pose position{};
    bool valid()const noexcept{return scene.valid()&&position.valid();}
};

// Main-script only, one instance per trusted immutable admitted lifetime.
// The external coordinator still owns exact profile evidence, authenticated
// generation bridge and native allocation backend for the entire cleanup.
// This class does not launch GTA, open a pipe, create a provider, or turn
// any environmental boolean into profile proof.
class NativeFrameDriver {
public:
    using Clock=FrameMailbox::Clock;
    using Moment=FrameMailbox::Moment;
    static constexpr std::uint32_t stockProxyModel=0x879495E2u; // ordinary M_Y_MULTIPLAYER, never protagonist
    static constexpr unsigned stableFrames=120;
    enum class Status {BlockedProvider,BlockedProfile,Unsafe,Warming,Ready,WaitingGeneration,
                       FrameProcessed,Stopping,CleanupPending,Stopped};
private:
    ReplicaSet replicas_;
    std::optional<LocalScene> scene_;
    Moment last_{};
    unsigned stable_=0;
    const void* admitted_bridge_=nullptr;
    PeerKey admission_{};
    bool stopping_=false;

    void reset_scene()noexcept{scene_.reset();stable_=0;}
    template<class Bridge> void stop(Bridge* bridge)noexcept{
        stopping_=true;replicas_.suspend();if(bridge)bridge->request_stop();
    }
    // Refuse creation/movement when the bound generation ceases being
    // live between frame and effect dispatch. The exact provider still
    // performs its own final engine identity/serialization guard.
    template<class Backend,class Bridge> struct LiveOps {
        Backend& backend;Bridge& worker;
        ReplicaSet::Entity create_owned(std::uint32_t model,Pose at){return worker.generation_live()?backend.create_owned(model,at):ReplicaSet::Entity{};}
        ReplicaSet::AllocationState allocation_state(ReplicaSet::Entity entity){return backend.allocation_state(entity);}
        bool owns(ReplicaSet::Entity entity,std::uint32_t model,Pose at){return backend.owns(entity,model,at);}
        bool move_owned(ReplicaSet::Entity entity,std::uint32_t model,Pose old,Pose at){return worker.generation_live()&&backend.move_owned(entity,model,old,at);}
        bool remove_owned(ReplicaSet::Entity entity,std::uint32_t model,Pose at){return backend.remove_owned(entity,model,at);}
    };
public:
    bool cleanup_complete()const noexcept{return replicas_.cleanup_complete();}

    // Sampler returns a coherently checked LocalFrame (or no value), and is
    // invoked only after the exact backend and explicit profile/main-script
    // prerequisites pass. A Ready frame with no bridge is a local preflight
    // for the owner to start the worker elsewhere, not network readiness.
    template<class Bridge,class Backend,class Sample>
    Status frame(Bridge* bridge,bool profile_verified,bool main_script,Moment now,Sample sample,Backend& backend){
        if constexpr(!ReplicaSet::exact_backend<Backend>||!requires(Backend& b){ { b.model_available(stockProxyModel) } -> std::same_as<bool>; }){
            reset_scene();stop(bridge);return Status::BlockedProvider;
        }else{
            if(!profile_verified||!main_script){
                reset_scene();stop(bridge);return Status::BlockedProfile;
            }
            if(!stopping_&&admitted_bridge_&&(!bridge||bridge!=admitted_bridge_)){
                reset_scene();stop(bridge);
            }
            if(bridge&&(bridge->terminal()||bridge->legacy_live())&&!stopping_)stop(bridge);
            if(stopping_&&cleanup_complete()){if(bridge&&!bridge->terminal())bridge->request_stop();return Status::Stopped;}
            // A stock ordinary avatar must be locally verified available
            // before admission, not merely assumed because its hash is known.
            if(!stopping_&&!backend.model_available(stockProxyModel)){
                reset_scene();if(bridge)stop(bridge);return Status::BlockedProvider;
            }
            const auto local=sample();
            if(!local||!local->valid()){
                reset_scene();
                if(admitted_bridge_||bridge)stop(bridge);
                return stopping_&&!cleanup_complete()?Status::CleanupPending:Status::Unsafe;
            }
            // Duplicate/rolled back timestamps, WAIT gaps and local scene
            // identity changes cannot carry qualification across frames.
            const bool rollback=last_!=Moment{}&&now<=last_;
            const bool gap=last_!=Moment{}&&now>last_+std::chrono::milliseconds(250);
            const bool changed=scene_&&*scene_!=local->scene;
            if(rollback||gap||changed){
                if(admitted_bridge_||bridge)stop(bridge);
                reset_scene();
                if(rollback||now==Moment{})return stopping_&&!cleanup_complete()?Status::CleanupPending:Status::Unsafe;
            }
            if(now==Moment{}){reset_scene();if(admitted_bridge_||bridge)stop(bridge);return Status::Unsafe;}
            scene_=local->scene;last_=now;
            if(stable_<stableFrames)++stable_;
            if(stopping_){
                // New coherent frames requalify native cleanup after any
                // unsafe scene. Do not discard the cleanup record on stop.
                if(stable_<stableFrames)return Status::CleanupPending;
                return replicas_.clear(backend)?Status::Stopped:Status::CleanupPending;
            }
            if(stable_<stableFrames)return Status::Warming;
            if(!bridge)return Status::Ready;
            if(!bridge->generation_live()){
                // A connected CIP1/legacy fixture must never supply poses
                // for real Community. New/Starting may still negotiate CIP2.
                if(bridge->terminal()||bridge->legacy_live()){stop(bridge);return Status::Stopping;}
                return Status::WaitingGeneration;
            }
            if(!admitted_bridge_)admitted_bridge_=bridge;
            const FrameInput input{true,true,true,true,local->position}; // derived only from the verified local sample
            (void)bridge->offer(input,now); // busy mailbox drops frames, never blocks
            Snapshot snapshot{};Moment captured{};
            const bool got=bridge->try_snapshot(snapshot,&captured,now);
            if(!bridge->generation_live()||(got&&(!snapshot.self.valid()||(admission_.valid()&&admission_!=snapshot.self)))){
                stop(bridge);return Status::Stopping;
            }
            if(got)admission_=snapshot.self;
            LiveOps<Backend,Bridge> guarded{backend,*bridge};
            if(!replicas_.frame(got?&snapshot:nullptr,captured,now,local->position,stockProxyModel,guarded)){
                stop(bridge);return Status::Stopping;
            }
            if(!bridge->generation_live()){stop(bridge);return Status::Stopping;}
            return Status::FrameProcessed;
        }
    }
};
// Separate read-only private QA path. Both profile_verified and
// private_stage_verified must come from an independently reviewed immutable
// coordinator for this exact game process and isolated loopback staging
// admission (no public endpoint, domain actions or progression). No selector,
// environment flag, or production binding is supplied by this header.
// Only native pose captures and a neutral validated peer count are exposed.
class PrivatePoseObserver {
public:
    using Clock=FrameMailbox::Clock;
    using Moment=FrameMailbox::Moment;
    enum class Status {Blocked,Unsafe,Warming,Ready,WaitingGeneration,PoseQueued,SnapshotObserved,Stopped};
private:
    std::optional<LocalScene> scene_;
    Moment last_{};
    unsigned stable_=0;
    const void* bridge_identity_=nullptr;
    PeerKey admission_{};
    bool stopped_=false;
    std::optional<unsigned> peer_count_{};
    void reset_scene()noexcept{scene_.reset();stable_=0;peer_count_.reset();}
    template<class Bridge> void stop(Bridge* bridge)noexcept{
        stopped_=true;reset_scene();if(bridge)bridge->request_stop();
    }
public:
    std::optional<unsigned> peer_count()const noexcept{return peer_count_;}
    template<class Bridge,class Sample>
    Status frame(Bridge* bridge,bool profile_verified,bool private_stage_verified,bool main_script,Moment now,Sample sample){
        peer_count_.reset();
        if(stopped_){if(bridge&&!bridge->terminal())bridge->request_stop();return Status::Stopped;}
        if(!profile_verified||!private_stage_verified||!main_script){stop(bridge);return Status::Blocked;}
        if((bridge_identity_&&bridge!=bridge_identity_)||(bridge&&(bridge->terminal()||bridge->legacy_live()))){
            stop(bridge);return Status::Stopped;
        }
        const auto local=sample();
        if(!local||!local->valid()||now==Moment{}){
            reset_scene();if(bridge_identity_||bridge)stop(bridge);return Status::Unsafe;
        }
        const bool rollback=last_!=Moment{}&&now<=last_;
        if(rollback||(last_!=Moment{}&&now-last_>std::chrono::milliseconds(250))||(scene_&&*scene_!=local->scene)){
            reset_scene();if(bridge_identity_||bridge){stop(bridge);return Status::Stopped;}
            if(rollback)return Status::Unsafe;
        }
        last_=now;scene_=local->scene;
        if(stable_<NativeFrameDriver::stableFrames)++stable_;
        if(stable_<NativeFrameDriver::stableFrames)return Status::Warming;
        if(!bridge)return Status::Ready;
        if(!bridge->generation_live())return Status::WaitingGeneration;
        if(!bridge_identity_)bridge_identity_=bridge;
        const bool offered=bridge->offer(FrameInput{true,true,true,true,local->position},now);
        Snapshot snap{};Moment captured{};
        const bool got=bridge->try_snapshot(snap,&captured,now);
        if(!bridge->generation_live()){stop(bridge);return Status::Stopped;}
        if(got){
            if(!snap.self.valid()||snap.count>snap.samples.size()||(admission_.valid()&&admission_!=snap.self)||
               captured==Moment{}||now<captured||now-captured>std::chrono::milliseconds(750)){
                stop(bridge);return Status::Stopped;
            }
            for(unsigned i=0;i<snap.count;++i){
                const auto& peer=snap.samples[i];
                if(!peer.key.valid()||peer.key==snap.self||peer.key.epoch!=snap.self.epoch||!peer.sequence||!peer.pose.valid()){
                    stop(bridge);return Status::Stopped;
                }
                for(unsigned j=0;j<i;++j)if(snap.samples[j].key==peer.key){stop(bridge);return Status::Stopped;}
            }
            admission_=snap.self;peer_count_=snap.count;
        }
        return got?Status::SnapshotObserved:offered?Status::PoseQueued:Status::WaitingGeneration;
    }
};
} // namespace llct1
