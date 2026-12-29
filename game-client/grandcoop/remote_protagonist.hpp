// SPDX-License-Identifier: GPL-3.0-only
// GrandCoopIV can use a second CPlayerPed slot through Windows addresses. Not
// ported: Blocked() makes upstream choose its ordinary-ped representation.
#pragma once
#include "iv_natives.hpp"
#include "../shared/remote_protagonist_policy.hpp"
namespace gciv {
class RemoteProtagonist {
public:
    bool Parked()const{return false;}
    bool Blocked()const{return true;}
    iv::Ped ReservedPed()const{return 0;}
    iv::Ped Fail(const char*){return 0;}
    void Recover(){}
    iv::Ped Spawn(iv::Ped,int,float,float,float){return 0;}
    bool Active(iv::Ped,iv::Ped,int)const{return false;}
    void Park(iv::Ped){}
};
}
