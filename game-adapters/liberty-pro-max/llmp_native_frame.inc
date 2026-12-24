// SPDX-License-Identifier: GPL-3.0-only
// Included inside Liberty Pro Max trainer.cpp's anonymous namespace, immediately before Frame().
// All game native calls run on the original script WAIT hook, not a network thread.
void LLMPNativeFrame() {
    using namespace llmp_native;
    static Client client;
    struct Avatar {uint64_t id=0;uint32_t ped=0,car=0,car_kind=0;Pose current{};Clock::time_point applied{};};
    static std::array<Avatar,3> avatars{};
    static std::array<uint64_t,3> suppressed{};
    static std::array<bool,12> car_requested{};
    static bool last_connected=false, model_requested=false;
    constexpr uint32_t coords=0x2B5C06E6, exists=0x46531797, create=0x4A673763,
      erase=0x0E3B49BF, heading=0x46B5523B, freeze=0x20266A86, collision=0x2A7413EB,
      block=0x76247429, move=0x57C758F0, is_ped=0x0E2438E5, get_model=0x0A3D60CE;
    constexpr uint32_t car_exists=0x67A42263,car_model=0x5FF84497,car_coords=0x2D432EAB,car_heading=0x46803CFA,driver=0x22457083,delete_car=0x7F71342D,car_freeze=0x295C4C52,car_collision=0x6A9033B3,car_move=0x12D64378;
    static bool checked=false, ready=false, cars_ready=false;
    if(!checked){checked=true;ready=true;for(uint32_t h:{coords,exists,create,erase,heading,freeze,collision,block,move,is_ped,get_model,uint32_t(GET_CHAR_HEADING),uint32_t(IS_MODEL_IN_CDIMAGE),uint32_t(REQUEST_MODEL),uint32_t(HAS_MODEL_LOADED),uint32_t(MARK_MODEL_AS_NO_LONGER_NEEDED),uint32_t(SET_CHAR_INVINCIBLE)})if(!natives::Find(*g_c,h)){ready=false;WarnF("LLMP: missing native %08X; disabled\n",h);}}
    if(!ready||!B(exists,{g.ped}))return;
    static bool cars_checked=false;
    if(!cars_checked){cars_checked=true;cars_ready=vehicles_enabled();if(cars_ready)for(uint32_t h:{car_exists,car_model,car_coords,car_heading,driver,delete_car,car_freeze,car_collision,car_move,uint32_t(CREATE_CAR),uint32_t(SET_CAR_HEADING),uint32_t(WARP_CHAR_INTO_CAR),uint32_t(SET_CAR_CAN_BE_DAMAGED),uint32_t(IS_CHAR_IN_ANY_CAR),uint32_t(GET_CAR_CHAR_IS_USING),0x6702757Cu})if(!natives::Find(*g_c,h)){cars_ready=false;WarnF("LLMP: vehicle native missing %08X; car replication disabled\n",h);}}
    for(int i=0;i<4;i++)Wr32(Out(i),Bits(0));
    N(coords,{g.ped,Out(0),Out(1),Out(2)});
    N(GET_CHAR_HEADING,{g.ped,Out(3)});
    Pose own{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3))};
    uint32_t local_car=cars_ready?CurrentCar():0;
    auto get_car_model=[&](uint32_t v){Wr32(Out(5),0);N(car_model,{v,Out(5)});return OutVal(5);};
    if(local_car&&B(car_exists,{local_car})){
      Wr32(Out(5),0);N(driver,{local_car,Out(5)});
      bool replica=false;for(const auto& a:avatars)if(a.car==local_car)replica=true;
      if(!replica&&OutVal(5)==g.ped){uint32_t kind=car_id(get_car_model(local_car));if(kind){for(int i=0;i<4;i++)Wr32(Out(i),0);N(car_coords,{local_car,Out(0),Out(1),Out(2)});N(car_heading,{local_car,Out(3)});own={Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3)),kind};}}
    }
    auto now=Clock::now();client.tick(own,now);
    bool connected=client.connected(now);if(connected!=last_connected){WarnF("LLMP native: %s\n",connected?"server acknowledged":"server timed out");last_connected=connected;}
    const uint32_t model=ModelHash("m_y_business_01");
    auto ours=[&](uint32_t ped){if(!ped||ped==g.ped||!B(exists,{ped}))return false;Wr32(Out(5),0);N(get_model,{ped,Out(5)});return OutVal(5)==model;};
    auto car_ours=[&](const Avatar& a){return cars_ready&&a.car&&B(car_exists,{a.car})&&get_car_model(a.car)==car_hash(a.car_kind);};
    auto release_car=[&](Avatar& a){if(car_ours(a)){if(a.car==local_car){N(car_freeze,{a.car,0});N(car_collision,{a.car,1});N(SET_CAR_CAN_BE_DAMAGED,{a.car,1});N(0x6702757C,{a.car,1});}else{Wr32(Out(4),a.car);N(delete_car,{Out(4)});}}a.car=0;a.car_kind=0;};
    auto remove=[&](Avatar& a){if(ours(a.ped)){Wr32(Out(4),a.ped);N(erase,{Out(4)});}release_car(a);a={};};
    bool needs_model=false;std::array<bool,12> car_needed{};
    for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
      float dx=r.goal.x-own.x,dy=r.goal.y-own.y,dz=r.goal.z-own.z;
      if(!connected||!r.id||!valid(own)||dx*dx+dy*dy+dz*dz>120.f*120.f){remove(a);continue;}
      if(suppressed[i]&&suppressed[i]==r.id&&r.goal.car){remove(a);continue;}
      suppressed[i]=0;
      if(a.id!=r.id)remove(a);
      if(a.ped&&!ours(a.ped)){release_car(a);a={};}
      if(a.car&&a.car==local_car){suppressed[i]=r.id;remove(a);continue;}
      if(a.car&&(a.car_kind!=r.goal.car||!car_ours(a)))remove(a);
      if(!a.ped){needs_model=true;if(!B(IS_MODEL_IN_CDIMAGE,{model})||!B(is_ped,{model}))continue;N(REQUEST_MODEL,{model});model_requested=true;if(!B(HAS_MODEL_LOADED,{model}))continue;
        Wr32(Out(4),0);N(create,{4,model,Bits(r.goal.x),Bits(r.goal.y),Bits(r.goal.z),Out(4),1});uint32_t ped=OutVal(4);
        if(!ped||ped==g.ped||!B(exists,{ped}))continue;
        a={r.id,ped,0,0,r.goal,now};N(block,{ped,1});N(freeze,{ped,1});N(collision,{ped,0});N(SET_CHAR_INVINCIBLE,{ped,1});WarnF("LLMP native: remote avatar created\n");
      }
      float dt=std::chrono::duration<float>(now-a.applied).count();a.applied=now;
      a.current=approach(a.current,r.goal,1.f-std::exp(-std::clamp(dt,0.f,.25f)*12.f));
      if(cars_ready&&r.goal.car){uint32_t hash=car_hash(r.goal.car);
        if(!a.car&&B(IS_MODEL_IN_CDIMAGE,{hash})){car_needed[r.goal.car-1]=true;car_requested[r.goal.car-1]=true;N(REQUEST_MODEL,{hash});if(B(HAS_MODEL_LOADED,{hash})){
          Wr32(Out(4),0);N(CREATE_CAR,{hash,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z),Out(4),1});a.car=OutVal(4);a.car_kind=r.goal.car;
          if(car_ours(a)){N(car_freeze,{a.car,1});N(car_collision,{a.car,0});N(SET_CAR_CAN_BE_DAMAGED,{a.car,0});N(freeze,{a.ped,0});N(WARP_CHAR_INTO_CAR,{a.ped,a.car});N(0x6702757C,{a.car,2});WarnF("LLMP: remote driver replica created\n");}else{a.car=0;a.car_kind=0;}
        }}
        if(car_ours(a)){N(car_move,{a.car,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(SET_CAR_HEADING,{a.car,Bits(a.current.h)});continue;}
      }
      N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(heading,{a.ped,Bits(a.current.h)});
    }
    for(size_t i=0;i<car_requested.size();++i)if(car_requested[i]&&!car_needed[i]){N(MARK_MODEL_AS_NO_LONGER_NEEDED,{car_hash(uint32_t(i+1))});car_requested[i]=false;}
    if(!needs_model&&model_requested){N(MARK_MODEL_AS_NO_LONGER_NEEDED,{model});model_requested=false;}
}
