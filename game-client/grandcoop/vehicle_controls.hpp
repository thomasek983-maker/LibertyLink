// SPDX-License-Identifier: GPL-3.0-only
// Upstream writes steering and wheel spin into vehicle memory. Not ported:
// Show() reports that, and upstream playback falls back to its natives.
#pragma once
#include "iv_natives.hpp"
#include "../shared/vehicle_controls_policy.hpp"
namespace gciv {
class VehicleControls {
public:
    static bool Read(iv::Vehicle,policy::VehicleControls&){return false;}
    static bool Show(iv::Vehicle,const policy::VehicleControls&){return false;}
    static bool HasWheels(iv::Vehicle){return true;}
    struct KeepSpinning {explicit KeepSpinning(iv::Vehicle){} ~KeepSpinning(){}};
    static void Release(){}
};
}
