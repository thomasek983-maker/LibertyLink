// SPDX-License-Identifier: GPL-3.0-only
// No telemetry leaves the game. Counters stay local; events go to the log.
#pragma once
#include "net_client.hpp"
#include "iv_natives.hpp"
namespace gciv::telem {
struct DeepCounters {uint32_t modelTimeouts=0,spawnFailures=0;};
inline uint32_t GetAvailVirtualMB(){auto* host=IVHooks::Instance().Host();return host?host->free_memory_mb():0;}
template<class... A>void EmitEvent(NetClient&,float,float,float,const char* format,A... args){
    if constexpr(sizeof...(A)==0)GCIV_LOG("%s",format);else GCIV_LOG(format,args...);
}
}
