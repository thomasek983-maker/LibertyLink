// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "community_pipe_client.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace llct1 {
// All fields are established by trusted native/main-thread code, not wire data.
// Until real profile isolation is proven, profile_verified must stay false.
struct FrameInput {
    bool profile_verified=false;
    bool main_script=false;
    bool world_ready=false;
    bool free_roam=false;
    Pose position{};
    bool read_only_preview=false;
    bool safe() const noexcept {
        return (profile_verified || read_only_preview) && main_script && world_ready && free_roam && position.valid();
    }
};

class FrameMailbox {
public:
    using Clock=std::chrono::steady_clock;
    using Moment=Clock::time_point;
    struct Capture { Pose position; std::uint64_t epoch; Moment time; };
private:
    struct View {Snapshot data;std::uint64_t epoch;Moment captured,received;};
    std::mutex mutex_;
    std::atomic<std::uint64_t> epoch_{1};
    std::atomic<bool> safe_{false};
    std::atomic<Clock::duration::rep> heartbeat_{0};
    std::optional<Capture> pending_;
    std::optional<View> snapshot_;
    struct SceneRecord {SceneView data;std::uint64_t epoch;Moment captured,received;};
    std::optional<SceneRecord> scene_;
public:
    // Called on the frame thread: only attempt the mutex, never wait on IPC.
    void suspend() noexcept {
        safe_.store(false,std::memory_order_release);
        epoch_.fetch_add(1,std::memory_order_acq_rel);
    }
    bool offer(const FrameInput& frame,Moment now=Clock::now()) noexcept {
        if(!frame.safe()){suspend();return false;}
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock)return false;
        const auto epoch=epoch_.load(std::memory_order_acquire);
        pending_=Capture{frame.position,epoch,now};
        heartbeat_.store(now.time_since_epoch().count(),std::memory_order_release);
        safe_.store(true,std::memory_order_release);
        return true;
    }
    bool try_snapshot(Snapshot& output,Moment now=Clock::now(),Moment* observed=nullptr) noexcept {
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||!safe_.load(std::memory_order_acquire)||!snapshot_||
           snapshot_->epoch!=epoch_.load(std::memory_order_acquire)||
           !heartbeat_current(now)||
           now<snapshot_->received||now<snapshot_->captured||
           now-snapshot_->captured>std::chrono::milliseconds(750))return false;
        output=snapshot_->data;
        if(observed)*observed=snapshot_->captured;
        return true;
    }
    bool try_scene(SceneView& output,Moment now=Clock::now()) noexcept {
        std::unique_lock lock(mutex_,std::try_to_lock);
        if(!lock||!safe_.load(std::memory_order_acquire)||!scene_||
           scene_->epoch!=epoch_.load(std::memory_order_acquire)||!heartbeat_current(now)||
           now<scene_->received||now<scene_->captured||
           now-scene_->captured>std::chrono::milliseconds(1500))return false;
        output=scene_->data;return true;
    }
    bool publish_scene(const Capture& capture,const SceneView& data,Moment now=Moment{}) noexcept {
        std::lock_guard lock(mutex_);
        if(now==Moment{})now=Clock::now();
        if(!safe_.load(std::memory_order_acquire)||!heartbeat_current(now)||
           capture.epoch!=epoch_.load(std::memory_order_acquire)||capture.time==Moment{}||
           now<capture.time||now-capture.time>std::chrono::milliseconds(750)||
           (scene_&&scene_->epoch==capture.epoch&&(capture.time<=scene_->captured||data.tick<scene_->data.tick)))return false;
        scene_=SceneRecord{data,capture.epoch,capture.time,now};return true;
    }
    static bool heartbeat_current_at(Clock::duration::rep stamp,Moment now) noexcept {
        const Moment last{Clock::duration{stamp}};
        return stamp&&now>=last&&now-last<=std::chrono::milliseconds(250);
    }
    bool heartbeat_current(Moment now) const noexcept {return heartbeat_current_at(heartbeat_.load(std::memory_order_acquire),now);}
    bool can_send_at(const Capture& capture,Moment now,Clock::duration::rep stamp) const noexcept {
        return safe_.load(std::memory_order_acquire)&&capture.epoch==epoch_.load(std::memory_order_acquire)&&
            heartbeat_current_at(stamp,now)&&capture.time!=Moment{}&&now>=capture.time&&now-capture.time<=std::chrono::milliseconds(250);
    }
    bool can_send(const Capture& capture,Moment now) const noexcept {
        return can_send_at(capture,now,heartbeat_.load(std::memory_order_acquire));
    }
    bool can_send(const Capture& capture) const noexcept {
        // Read the heartbeat BEFORE sampling the live clock. A concurrent
        // newer game frame must not appear to come from the future.
        const auto stamp=heartbeat_.load(std::memory_order_acquire);
        return can_send_at(capture,Clock::now(),stamp);
    }
    // Called exclusively by the dedicated worker, never the game frame.
    std::optional<Capture> take(Moment now=Moment{}) noexcept {
        std::lock_guard lock(mutex_);
        if(now==Moment{})now=Clock::now();
        auto value=std::exchange(pending_,std::nullopt);
        if(!value||!can_send(*value,now))return {};
        return value;
    }
    bool publish(const Capture& capture,const Snapshot& data,Moment now=Moment{}) noexcept {
        std::lock_guard lock(mutex_);
        if(now==Moment{})now=Clock::now();
        if(!safe_.load(std::memory_order_acquire)||
           capture.epoch!=epoch_.load(std::memory_order_acquire)||!heartbeat_current(now)||
           capture.time==Moment{}||now<capture.time||now-capture.time>std::chrono::milliseconds(750)||
           (snapshot_&&snapshot_->epoch==capture.epoch&&capture.time<=snapshot_->captured))return false;
        snapshot_=View{data,capture.epoch,capture.time,now};
        return true;
    }
};
#ifdef _WIN32
// The instance belongs to a verified process-lifetime coordinator, not DllMain
// or a rendering/frame callback. Only offer/try_snapshot/suspend are frame-safe.
class FrameBridge {
public:
    enum class State {New,Starting,Live,Stopping,Closed};
private:
    FrameMailbox mailbox_;
    HANDLE stop_=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::thread worker_;
    std::atomic<State> state_{State::New};
    std::atomic<bool> generation_wire_{false};
    std::atomic<bool> read_only_preview_{false};
public:
    FrameBridge()=default;
    FrameBridge(const FrameBridge&)=delete;
    FrameBridge& operator=(const FrameBridge&)=delete;
    ~FrameBridge(){request_stop();if(worker_.joinable())worker_.join();if(stop_)CloseHandle(stop_);}
    State state()const noexcept{return state_.load(std::memory_order_acquire);}
    bool generation_live()const noexcept{return state()==State::Live&&generation_wire_.load(std::memory_order_acquire);}
    bool legacy_live()const noexcept{return state()==State::Live&&!generation_wire_.load(std::memory_order_acquire);}
    bool terminal()const noexcept{const auto current=state();return current==State::Closed||current==State::Stopping;}
    // No implicit fallback, auto-reconnect or second start.
    bool start(std::wstring name,DWORD launcher_pid,bool verified_profile,bool generation_wire=false,bool scene_fixture=false,bool read_only_preview=false) {
        if((!verified_profile&&!read_only_preview)||(read_only_preview&&(verified_profile||!generation_wire||!scene_fixture))||(scene_fixture&&!generation_wire)||!stop_||WaitForSingleObject(stop_,0)!=WAIT_TIMEOUT||!valid_pipe_name(name)||!launcher_pid)return false;
        State expected=State::New;
        if(!state_.compare_exchange_strong(expected,State::Starting))return false;
        generation_wire_.store(generation_wire,std::memory_order_release);
        read_only_preview_.store(read_only_preview,std::memory_order_release);
        try {
            worker_=std::thread([this,name=std::move(name),launcher_pid,generation_wire,scene_fixture,read_only_preview]{
                PipeClient pipe(stop_);
                State starting=State::Starting;
                if(pipe.connect(name,launcher_pid,generation_wire,false,scene_fixture,read_only_preview)&&state_.compare_exchange_strong(starting,State::Live)){
                    auto last=FrameMailbox::Clock::now();
                    FrameMailbox::Moment lastScene{};
                    // Draw-only preview: a frame hitch or late reply drops
                    // that one result. Five seconds without a fresh published
                    // reply still ends the session. Other modes stop at once.
                    const auto give_up=[&]{return !read_only_preview||
                        FrameMailbox::Clock::now()-last>std::chrono::seconds(5);};
                    while(WaitForSingleObject(stop_,25)==WAIT_TIMEOUT){
                        auto capture=mailbox_.take();
                        if(!capture){
                            if(FrameMailbox::Clock::now()-last>std::chrono::seconds(5))break;
                            continue;
                        }
                        // Recheck the current frame heartbeat immediately
                        // before starting an otherwise non-recallable IPC P.
                        if(!mailbox_.can_send(*capture)){if(give_up())break;continue;}
                        Snapshot response{};
                        if(!pipe.exchange(capture->position,response))break;
                        if(!mailbox_.publish(*capture,response)){if(give_up())break;continue;}
                        last=FrameMailbox::Clock::now();
                        // CWS2 is an explicit private fixture. All scene I/O is
                        // on this dedicated worker, after a fresh P/T. Do not
                        // pace on the frame thread or publish after a stale
                        // heartbeat/epoch. No native time/weather mutation.
                        if(scene_fixture&&(lastScene==FrameMailbox::Moment{}||
                           last-lastScene>=std::chrono::milliseconds(1050))&&mailbox_.can_send(*capture)){
                            SceneView scene{};
                            if(!pipe.read_scene(scene))break;
                            if(!mailbox_.publish_scene(*capture,scene)&&give_up())break;
                            lastScene=FrameMailbox::Clock::now();
                        }
                    }
                    pipe.leave();
                }
                mailbox_.suspend();
                state_.store(State::Closed,std::memory_order_release);
            });
        } catch(...) {
            state_.store(State::Closed,std::memory_order_release);
            return false;
        }
        return true;
    }
    bool offer(const FrameInput& frame,FrameMailbox::Moment now=FrameMailbox::Clock::now()) noexcept {
        if(state()!=State::Live)return false;
        if(!frame.safe()||frame.read_only_preview!=read_only_preview_.load()){request_stop();return false;}
        return mailbox_.offer(frame,now);
    }
    bool try_snapshot(Snapshot& output,FrameMailbox::Moment* observed=nullptr,FrameMailbox::Moment now=FrameMailbox::Clock::now()) noexcept {
        return state()==State::Live&&mailbox_.try_snapshot(output,now,observed);
    }
    bool try_scene(SceneView& output,FrameMailbox::Moment now=FrameMailbox::Clock::now()) noexcept {
        return generation_live()&&mailbox_.try_scene(output,now);
    }
    // Draw-only preview, frame-safe: withdraw the current pose and any reply
    // to it without ending the admission. Only a fresh offer resumes sending.
    void pause() noexcept {
        if(read_only_preview_.load(std::memory_order_acquire)&&state()==State::Live)mailbox_.suspend();
    }
    // Safe for a frame callback. The owner joins later, off the game thread.
    void request_stop() noexcept {
        auto current=state_.load(std::memory_order_acquire);
        while((current==State::Starting||current==State::Live)&&!state_.compare_exchange_weak(current,State::Stopping)){}
        mailbox_.suspend();
        if(stop_)SetEvent(stop_);
    }
};
#endif
} // namespace llct1
