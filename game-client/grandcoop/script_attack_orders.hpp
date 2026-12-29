// SPDX-License-Identifier: GPL-3.0-only
// Upstream learns enemies by hooking natives. Not ported: unknown, never guessed.
#pragma once
#include "iv_natives.hpp"
#include "../shared/ped_combat_policy.hpp"
namespace gciv {
class ScriptAttackOrders {
public:
    static ScriptAttackOrders& Instance(){static ScriptAttackOrders value;return value;}
    void Note(iv::Ped){}
    bool Has(iv::Ped)const{return false;}
    void Prune(){}
};
}
