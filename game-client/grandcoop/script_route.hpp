// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "iv_natives.hpp"
#include "../shared/mission_blip_policy.hpp"
namespace gciv {
class ScriptRoute {
public:
    static ScriptRoute& Instance(){static ScriptRoute value;return value;}
    iv::Blip Marker()const{return 0;}
};
}
