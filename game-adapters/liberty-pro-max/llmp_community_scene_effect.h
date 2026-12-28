// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <chrono>
#include <cstdint>
#include <optional>

namespace llmp_community_scene {
// Server clear / overcast / rain -> pinned GTA IV weather enum.
// Both existing CE and LPM trainers identify Sunny=1, Cloudy=3, Rain=4.
// No arbitrary native weather ID or time is accepted from a remote player.
inline constexpr unsigned native_weather(unsigned semantic) noexcept {
    return semantic==0?1u:semantic==1?3u:semantic==2?4u:~0u;
}
struct Target {
    std::uint64_t tick{};
    unsigned minute{},weather{};
    bool valid() const noexcept {
        return tick<=9223372036ULL&&minute==(480+(tick/2)%1440)%1440&&weather==(tick/360)%3;
    }
    bool operator==(const Target&)const=default;
};
struct Observed {unsigned hour{},minute{},weather{};};
using Clock=std::chrono::steady_clock;
// One instance per admitted game process. No effects without a runtime-owned
// free-roam permission predicate and a new authoritative scene sample.
// Every setter is revalidated directly at the mutation boundary. Never hold a
// weather override across frames or write any save/mission/player state.
class Follower {
    std::optional<Target> last_;
    Clock::time_point last_clock_{},last_weather_{},last_read_{};
    static unsigned clock_diff(unsigned a,unsigned b)noexcept {
        auto d=a>b?a-b:b-a;return d>720?1440-d:d;
    }
public:
    template<class Current,class Ready,class Read,class SetClock,class SetWeather>
    bool frame(Clock::time_point now, Current current,Ready ready,Read read,SetClock set_clock,SetWeather set_weather) {
        using namespace std::chrono_literals;
        const auto target=current();
        if(!target||!target->valid()||!ready()||(last_&&target->tick<last_->tick)||
           (last_read_!=Clock::time_point{}&&(now<last_read_||now-last_read_<750ms)))return false;
        last_read_=now;
        const auto observed=read();
        if(!observed||observed->hour>23||observed->minute>59)return false;
        const auto exact=[&]{const auto newer=current();return newer&&*newer==*target&&ready();};
        bool attempted=false;
        if(clock_diff(observed->hour*60+observed->minute,target->minute)>2&&
           (last_clock_==Clock::time_point{}||(now>=last_clock_&&now-last_clock_>=2s))&&exact()){
            set_clock(target->minute/60,target->minute%60);
            last_clock_=now;attempted=true;
        }
        const unsigned expected=native_weather(target->weather);
        if(observed->weather<=9&&observed->weather!=expected&&
           (last_weather_==Clock::time_point{}||(now>=last_weather_&&now-last_weather_>=10s))&&exact()){
            // The platform callback performs FORCE_WEATHER_NOW and
            // RELEASE_WEATHER together, never a persistent force.
            set_weather(expected);last_weather_=now;attempted=true;
        }
        if(exact())last_=target;
        return attempted;
    }
};
}
