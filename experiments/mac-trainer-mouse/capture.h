// SPDX-License-Identifier: GPL-3.0-only
// Source-only experiment, not imported by any production target.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace llmp_mouse_experiment {
using Token=uint64_t;
struct Context {
    uint32_t window=0, width=0, height=0, physical=0, identity=0;
    bool focused=false,eligible=false;
};
struct Snapshot { bool ready=false, down=false; float x=.5f,y=.5f; Token epoch=0; };
enum class Kind {Motion,Button,Wheel};
struct Event { Kind kind; uint32_t window; float dx=0,dy=0; unsigned button=0; bool down=false,synthetic=false; uint32_t identity=0; };
enum class Phase {Idle,Pending,Arming,Active,Draining};

// Called only by the host event/main thread. An independently verified host
// adapter supplies focused window identity, real client dimensions and
// physical button mask. A full clean pump is required both to arm and drain.
// Token is a monotonically increasing caller-open epoch, not an authorization.
class Capture {
    Phase phase_=Phase::Idle;
    Token high_=0,request_=0;
    uint64_t renewed_=0;
    uint32_t owner_=0,identity_=0,width_=0,height_=0,buttons_=0;
    float x_=.5f,y_=.5f;
    bool drainPump_=false;
    static constexpr uint64_t leaseMs=250;
    bool lease(uint64_t now)const {return request_&&now>=renewed_&&now-renewed_<=leaseMs;}
    bool matches(const Context& c)const {return c.eligible&&c.window==owner_&&c.identity==identity_&&c.width==width_&&c.height==height_;}
    void clear(){phase_=Phase::Idle;request_=0;owner_=identity_=width_=height_=buttons_=0;drainPump_=false;}
    void validate(const Context& c,uint64_t now){
        if(phase_==Phase::Pending&&(!lease(now)||!matches(c)))clear();
        if((phase_==Phase::Arming||phase_==Phase::Active)&&(!lease(now)||!matches(c)))revoke();
    }
public:
    Phase phase()const{return phase_;}
    bool engaged()const{return phase_!=Phase::Idle;}
    uint32_t owner()const{return owner_;}
    uint32_t identity()const{return identity_;}
    void request(Token token,uint64_t now,const Context& c){
        if(!token){revoke();return;}
        if(token==request_&&phase_!=Phase::Draining){
            if(!lease(now)||!matches(c)){revoke();return;}
            renewed_=now;return;
        }
        if(token<=high_||phase_!=Phase::Idle)return;
        high_=token;
        if(!c.eligible||!c.window||!c.identity||!c.width||!c.height)return;
        request_=token;renewed_=now;owner_=c.window;identity_=c.identity;width_=c.width;height_=c.height;phase_=Phase::Pending;
    }
    void revoke(){
        request_=0;
        if(phase_==Phase::Idle||phase_==Phase::Pending){clear();return;}
        if(phase_!=Phase::Draining){phase_=Phase::Draining;buttons_=0;drainPump_=false;}
    }
    // No events are intercepted while waiting for existing physical presses
    // and queued guest releases to settle. quiesce verifies and drains only
    // scoped mouse input; it must not operate on unrelated devices/keyboard.
    template<class Quiesce> void begin(const Context& c,uint64_t now,Quiesce quiesce){
        validate(c,now);
        if(phase_==Phase::Draining){drainPump_=true;return;}
        if(phase_==Phase::Pending&&c.eligible&&c.window&&c.width&&c.height&&!c.physical&&quiesce(c.window)){
            owner_=c.window;identity_=c.identity;width_=c.width;height_=c.height;buttons_=0;x_=.5f;y_=.5f;
            phase_=Phase::Arming;
        }
    }
    // Return true only when this event belongs to the isolated owner window
    // and must not reach guest RawInput, virtual-key state or window messages.
    bool filter(const Event& e,const Context& c,uint64_t now){
        validate(c,now);
        if(!owner_||phase_==Phase::Idle||phase_==Phase::Pending)return false;
        if(e.window!=owner_||e.identity!=identity_){if(phase_!=Phase::Draining)revoke();return false;}
        if(phase_!=Phase::Active)return true;
        if(e.synthetic){revoke();return true;}
        if(e.kind==Kind::Motion){
            if(!std::isfinite(e.dx)||!std::isfinite(e.dy)){revoke();return true;}
            x_=std::clamp(x_+e.dx/float(width_),.008f,.982f);
            y_=std::clamp(y_+e.dy/float(height_),.008f,.982f);
        }else if(e.kind==Kind::Button){
            if(e.button<1||e.button>5){revoke();return true;}
            const uint32_t bit=1u<<(e.button-1);
            if(e.down)buttons_|=bit;else buttons_&=~bit;
        }
        return true;
    }
    template<class Quiesce> void end(const Context& c,uint64_t now,Quiesce quiesce){
        validate(c,now);
        if(phase_==Phase::Arming&&!c.physical&&quiesce(owner_)){phase_=Phase::Active;buttons_=0;}
        else if(phase_==Phase::Active&&(c.physical!=buttons_||!quiesce(owner_)))revoke();
        else if(phase_==Phase::Draining&&drainPump_&&c.window==owner_&&c.identity==identity_&&c.focused&&!c.physical)clear();
    }
    template<class Quiesce> Snapshot snapshot(const Context& c,uint64_t now,Quiesce quiesce){
        validate(c,now);
        if(phase_!=Phase::Active)return {};
        if(c.physical!=buttons_||!quiesce(owner_)){revoke();return {};}
        return {true,(buttons_&1)!=0,x_,y_,request_};
    }
    // The host destroys the exact SDL window; no future event may refer to
    // this capture epoch. Window identity must never be reused for an old owner.
    void destroyed(uint32_t id){if(id&&id==owner_)clear();}
};
}
