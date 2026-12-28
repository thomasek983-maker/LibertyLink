// SPDX-License-Identifier: GPL-3.0-only
// Platform-neutral client view of the Community server's continuity rules.
// Used by the Windows pipe worker and the Mac IPC pump. No I/O, no game calls.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>

namespace llct1 {
// The server (actorregistry) retires a player when two P receipts are more
// than 2 s apart, or when movement exceeds 90 m/s plus a replenishing 15 m.
// Its receipt time is unknown here, but is never earlier than our send. So
// everything is measured from the START of the previous send. A late reply
// never buys time: by then the server may already have retired the player.
class SessionBudget {
public:
    using Clock=std::chrono::steady_clock;
    using Moment=Clock::time_point;
    static constexpr std::chrono::milliseconds ServerFreshness{2000};
    // Leaves 500 ms for launcher pacing (110 ms) and the next pose's transit.
    static constexpr std::chrono::milliseconds Hold{1500};
    static constexpr float MaxSpeed=90.f,MaxSlack=10.f; // server slack is 15 m
    enum class Verdict { Send, Expired, Moved };
private:
    bool active_=false;
    float x_=0,y_=0,z_=0,slack_=MaxSlack;
    Moment sent_{};
    float room(Moment now)const noexcept{return MaxSpeed*std::chrono::duration<float>(now-sent_).count()+slack_;}
    float distance(float x,float y,float z)const noexcept{return std::sqrt((x-x_)*(x-x_)+(y-y_)*(y-y_)+(z-z_)*(z-z_));}
public:
    bool active()const noexcept{return active_;}
    // After this moment neither a further P nor a wait for its reply is safe.
    Moment deadline()const noexcept{return sent_+Hold;}
    bool expired(Moment now)const noexcept{return active_&&(now<sent_||now>=deadline());}
    Verdict check(float x,float y,float z,Moment now)const noexcept{
        if(!active_)return Verdict::Send;
        if(expired(now))return Verdict::Expired;
        return distance(x,y,z)<=room(now)?Verdict::Send:Verdict::Moved;
    }
    // Call immediately before the first byte of an approved P.
    void sending(float x,float y,float z,Moment now)noexcept{
        if(active_)slack_=std::min(MaxSlack,room(now)-distance(x,y,z));
        active_=true;x_=x;y_=y;z_=z;sent_=now;
    }
};
}
