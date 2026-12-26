// SPDX-License-Identifier: GPL-3.0-only
// Transport-independent glue for the Mac native IPC worker and frame mailbox.
// Currently executable only in the no-game private-profile fixture. This is
// NOT a production Community launch gate or a replacement for launcher TLS.
#pragma once
#include "llmp_community_frame.h"
#include "llmp_community_profile.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>

namespace llmp_community {
class MailboxPump {
public:
    enum class State { New, Starting, Live, Stopping, Closed };
private:
    FrameMailbox& box_;
    std::atomic<State> state_{State::New};
    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> owned_{0};
public:
    explicit MailboxPump(FrameMailbox& mailbox):box_(mailbox){}
    MailboxPump(const MailboxPump&)=delete;
    MailboxPump& operator=(const MailboxPump&)=delete;
    State state() const noexcept {return state_.load();}
    // Safe for an owner or frame callback. The dedicated worker drains the
    // cancel and closes its own channel; there is never a worker join here.
    void request_stop() noexcept {
        stop_.store(true);
        box_.revoke(owned_.load());
        auto s=state_.load();
        while((s==State::Starting||s==State::Live)&&
              !state_.compare_exchange_weak(s,State::Stopping)){}
    }
    // Channel contract (implemented by the authenticated local IPC worker):
    // - authorized(): local verified launcher/child channel, ongoing state
    // - exchange(position, deadline, maySend, mayReceive): bounded dedicated
    //   worker I/O. Invoke maySend before EVERY send attempt and mayReceive
    //   during reads; false cancels/closes. Parse a complete validated S or explicitly negotiated T.
    // - idle_until(deadline, alive): bounded wait that detects EOF/IPC errors
    // - close(): idempotent, nonblocking local close, no reconnect/fallback.
    // The launcher alone owns TLS, selection/lease checks and all credentials.
    // A native worker may not synthesize authorization or use TCP/LLN3.
    //
    // This entrypoint intentionally requires the empty-profile probe's test
    // environment; it must never be treated as live-game profile evidence.
    // Future live integration needs a separate reviewed startup capability.
    // True means this fixture worker acquired mailbox ownership initially,
    // not that a later exchange or account operation succeeded.
    template<class Channel>
    bool run_fixture(Channel& channel,uint64_t local_generation,PeerKey admitted_self={}) {
        State expected=State::New;
        if(!state_.compare_exchange_strong(expected,State::Starting))return false;
        bool started=false;
        try {
            if(!stop_.load()&&local_generation&&valid_probe_environment()&&
               channel.authorized()&&box_.begin(local_generation,admitted_self)){
                started=true;
                owned_.store(local_generation);
                State starting=State::Starting;
                if(!stop_.load()&&state_.compare_exchange_strong(starting,State::Live)){
                    const auto alive=[&]() noexcept {
                        return !stop_.load()&&state()==State::Live&&channel.authorized();
                    };
                    auto last=Clock::now(), next=last;
                    while(alive()){
                        const auto now=Clock::now();
                        if(now<next){
                            const auto until=std::min(next,now+std::chrono::milliseconds(25));
                            if(!channel.idle_until(until,alive))break;
                            continue;
                        }
                        auto captured=box_.take(now);
                        if(!captured){
                            if(now-last>std::chrono::seconds(5)||
                               !channel.idle_until(now+std::chrono::milliseconds(25),alive))break;
                            continue;
                        }
                        if(!box_.capture_current(*captured))break;
                        if(!box_.can_send(*captured,Clock::now()))continue;
                        const auto deadline=captured->at+std::chrono::seconds(2);
                        const auto maySend=[&]() noexcept {
                            return alive()&&box_.can_send(*captured,Clock::now());
                        };
                        const auto mayReceive=[&]() noexcept {
                            return alive()&&box_.capture_current(*captured)&&Clock::now()<deadline;
                        };
                        auto snapshot=channel.exchange(captured->position,deadline,maySend,mayReceive);
                        if(!snapshot||!mayReceive()||!valid_snapshot(*snapshot)||
                           !box_.publish(*captured,*snapshot,Clock::now()))break;
                        last=Clock::now();
                        next=last+std::chrono::milliseconds(100);
                    }
                }
            }
        } catch(...) {
            // Terminal: no stale capture, old generation, reconnect or fallback.
        }
        // Never clear a mailbox this coordinator did not successfully own.
        if(started){(void)box_.end(local_generation);owned_.store(0);}
        channel.close();
        state_.store(State::Closed);
        return started;
    }
};
}
