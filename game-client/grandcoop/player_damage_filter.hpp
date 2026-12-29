// SPDX-License-Identifier: GPL-3.0-only
// The upstream damage filter hooks engine code by address. Without it no hit
// is observed, attributed or relayed; copies stay invincible.
#pragma once
#include <cstdint>
namespace gciv {
class PlayerDamageFilter {
public:
    static PlayerDamageFilter& Instance(){static PlayerDamageFilter value;return value;}
    struct Blast {float x,y,z;uint32_t stamp;uint8_t type;};
    bool ReplayExplosion(const uint8_t*,float,float,float,uint8_t)const{return false;}
    bool Available()const{return false;}
    void Clear(){}
    template<class F>void DrainAttackers(F&&){}
    template<class... A>void DrainBlasts(A&&...){}
};
}
