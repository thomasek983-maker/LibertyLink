// SPDX-License-Identifier: GPL-3.0-only
// Included just before pinned trainer Frame(). Read-only script-thread
// observation; scene/driver handles are private continuity stamps, not
// ownership, a lifetime proof or an activity/domain evidence provider.
//
// Read-only native roles and output-pointer ABI are documented by pinned
// Liberty Pro Max 9bc800e src/pad_feedback.cpp (Read/Out), trainer.cpp and
// now_playing.cpp. Keep the existing mission/dead/interior gates. No pool
// writes or raw object offsets; no new network field.
std::optional<llmp_community::SceneWitness> LLMPCommunityScene(uint32_t player) {
    using namespace llmp_community;
    // IS_PLAYER_PLAYING and IS_PLAYER_CONTROL_ON: pinned pad_feedback.cpp.
    if(!B(0x08274BA4u,{player})||!B(0x30CD2F1Fu,{player}))return {};
    Wr32(Out(3),0);
    N(GET_PLAYER_CHAR,{player,Out(3)});
    const auto ped=OutVal(3);
    if(!ped||!B(0x46531797u,{ped})||B(0x6A6B4F18u,{ped}))return {};
    Wr32(Out(6),0xffffffffu);
    N(0x028227F7u,{ped,Out(6)});
    if(OutVal(6)!=0)return {};
    // IS_CHAR_IN_ANY_CAR, GET_CAR_CHAR_IS_USING, GET_DRIVER_OF_CAR:
    // pinned pad_feedback.cpp. Outside-car is NOT verified on-foot evidence.
    if(!B(0x71184DA3u,{ped}))return SceneWitness{ped,0,0,SceneRole::OutsideCar};
    Wr32(Out(4),0);
    N(0x1B067237u,{ped,Out(4)});
    const auto car=OutVal(4);
    if(!car||car==0xffffffffu)return {};
    Wr32(Out(5),0);
    N(0x22457083u,{car,Out(5)});
    const auto driver=OutVal(5);
    if(!driver||driver==0xffffffffu||!B(0x46531797u,{driver}))return {};
    return SceneWitness{ped,car,driver,driver==ped?SceneRole::LocalDriver:SceneRole::OtherDriver};
}
void LLMPCommunityFrame() {
    auto& box=llmp_community::mailbox();
    if(!g_c||!box.admitted()){box.suspend();return;}
    for(uint32_t h:{uint32_t(GET_PLAYER_ID),uint32_t(CONVERT_INT_TO_PLAYERINDEX),
                   uint32_t(GET_PLAYER_CHAR),0x46531797u,0x6A6B4F18u,
                   0x2BC64736u,0x028227F7u,0x59EE3A11u,0x2B5C06E6u,
                   0x08274BA4u,0x30CD2F1Fu,0x71184DA3u,0x1B067237u,0x22457083u})
        if(!natives::Find(*g_c,h)){box.suspend();return;}
    if(B(0x2BC64736u,{})||B(0x59EE3A11u,{})){box.suspend();return;}
    const auto player=N(CONVERT_INT_TO_PLAYERINDEX,{N(GET_PLAYER_ID,{})});
    const auto scene=LLMPCommunityScene(player);
    if(!scene||!scene->valid()){box.suspend();return;}
    for(int i=0;i<3;++i)Wr32(Out(i),0x7fc00000u);
    N(0x2B5C06E6u,{scene->ped,Out(0),Out(1),Out(2)});
    const llmp_community::Position p{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2))};
    // Coherent read: reject a ped/vehicle/driver, control or scene transition
    // during the native sample. Out(3..6) are separate from position slots.
    const auto currentPlayer=N(CONVERT_INT_TO_PLAYERINDEX,{N(GET_PLAYER_ID,{})});
    if(currentPlayer!=player){box.suspend();return;}
    const auto check=LLMPCommunityScene(player);
    if(!check||*check!=*scene||B(0x2BC64736u,{})||B(0x59EE3A11u,{})){box.suspend();return;}
    box.frame(p,llmp_community::Clock::now(),*scene);
    // No role, scene, handle, model or native reward evidence crosses IPC.
}
