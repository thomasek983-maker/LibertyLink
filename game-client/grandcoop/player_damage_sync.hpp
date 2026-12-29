// SPDX-License-Identifier: GPL-3.0-only
// See player_damage_filter.hpp: friendly fire is not ported.
#pragma once
#include "net_client.hpp"
#include "player_damage_filter.hpp"
#include "iv_natives.hpp"
namespace gciv {
class PlayerDamageSync {
public:
    void Reset(){}
    template<class... A>void Capture(A&&...)const{}
    template<class... A>void PublishActors(A&&...)const{}
};
}
