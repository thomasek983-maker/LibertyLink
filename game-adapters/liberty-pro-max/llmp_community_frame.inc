// SPDX-License-Identifier: GPL-3.0-only
// Included just before pinned trainer Frame(). Only read native position on
// script thread, with no LAN/mission handler or any trainer action dispatched.
void LLMPCommunityFrame() {
    auto& box=llmp_community::mailbox();
    if(!box.admitted()){box.suspend();return;}
    for(uint32_t h:{uint32_t(GET_PLAYER_ID),uint32_t(CONVERT_INT_TO_PLAYERINDEX),
                   uint32_t(GET_PLAYER_CHAR),0x46531797u,0x6A6B4F18u,
                   0x2BC64736u,0x028227F7u,0x59EE3A11u,0x2B5C06E6u})
        if(!natives::Find(*g_c,h)){box.suspend();return;}
    if(B(0x2BC64736u,{})||B(0x59EE3A11u,{})){box.suspend();return;}
    const auto player=N(CONVERT_INT_TO_PLAYERINDEX,{N(GET_PLAYER_ID,{})});
    Wr32(Out(0),0);
    N(GET_PLAYER_CHAR,{player,Out(0)});
    const auto ped=OutVal(0);
    if(!ped||!B(0x46531797u,{ped})||B(0x6A6B4F18u,{ped})){box.suspend();return;}
    Wr32(Out(6),0xffffffffu);
    N(0x028227F7u,{ped,Out(6)});
    if(OutVal(6)!=0){box.suspend();return;}
    for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);
    N(0x2B5C06E6u,{ped,Out(0),Out(1),Out(2)});
    box.frame({Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2))},llmp_community::Clock::now());
    // Separate native/IPC integration will consume verified snapshots.
    // It may not spawn replicas or alter story state until live save isolation is proven.
}
