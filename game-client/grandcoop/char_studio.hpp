// SPDX-License-Identifier: GPL-3.0-only
// Outfit profiles are not ported. The remote player's own model is used.
#pragma once
#include "iv_natives.hpp"
#include "../shared/protocol.hpp"
namespace gciv {
class CharStudio {
public:
    const CharProfilePayload* GetRemoteProfile(uint32_t,uint32_t* version=nullptr)const{if(version)*version=0;return nullptr;}
    bool HasPendingModelLoad()const{return false;}
    uint32_t MsSinceDisturbance(uint32_t)const{return 0;} // the player-slot avatar stays unavailable
    void ApplyRemoteWardrobe(iv::Ped,uint32_t,int,uint32_t&){}
    static uint32_t ModelHashForProfile(const CharProfilePayload&,uint8_t){return iv::Models::MultiplayerMale();}
    static void ApplyProfileToPed(iv::Ped,const CharProfilePayload&){}
};
}
