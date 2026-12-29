// SPDX-License-Identifier: GPL-3.0-only
// Interface-compatible stand-in for GrandCoopIV's UDP client. Nothing here
// opens a socket: an adapter decides what, if anything, leaves this process.
#pragma once
#include "iv_hooks.hpp"
#include "../shared/protocol.hpp"
#include <functional>
#include <vector>
namespace gciv {
class NetClient {
public:
    using Sink=std::function<void(MsgType,const uint8_t*,size_t,bool reliable)>;
    uint32_t local_id=0,host_id=0;
    Sink sink;
    bool IsConnected()const{return local_id!=0;}
    bool IsHost()const{return local_id&&local_id==host_id;}
    uint32_t GetLocalPlayerId()const{return local_id;}
    uint32_t GetHostPlayerId()const{return host_id;}
    template<class T>void SendReliable(MsgType type,const T& value){send(type,value,true);}
    template<class T>void SendUnreliable(MsgType type,const T& value){send(type,value,false);}
private:
    template<class T>void send(MsgType type,const T& value,bool reliable){
        if(sink)sink(type,reinterpret_cast<const uint8_t*>(&value),sizeof value,reliable);
    }
};
}
