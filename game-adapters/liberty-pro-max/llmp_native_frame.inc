// SPDX-License-Identifier: GPL-3.0-only
// Included inside Liberty Pro Max trainer.cpp's anonymous namespace, immediately before Frame().
// All game native calls run on the original script WAIT hook, not a network thread.
void LLMPNativeFrame() {
    using namespace llmp_native;
    static Client client;
    static Menu menu;
    const char* host=std::getenv("LLMP_NATIVE_HOST");
    unsigned port=27890;
    if(const char* v=std::getenv("LLMP_NATIVE_PORT");v&&*v){char* end=nullptr;auto p=std::strtoul(v,&end,10);if(!*end&&p>=1024&&p<=65535)port=unsigned(p);}
    menu.init(host?host:"127.0.0.1",port,vehicles_enabled());
    if(const char* bind=std::getenv("LLMP_LOCAL_BIND");bind){
      const char* path=std::getenv("LLMP_MENU_REQUEST"),*token=std::getenv("LLMP_MENU_TOKEN");
      if(path&&token)menu.controls(bind,port,std::filesystem::path(path),token);
    }
    auto key=[](int vk){return Pressed(uint8_t(vk));};
    auto rect=[](float x,float y,float w,float h,unsigned r,unsigned gr,unsigned b,unsigned a){Rect(x,y,w,h,r,gr,b,a);};
    auto text=[](float x,float y,const std::string& value,float s,unsigned r,unsigned gr,unsigned b){Text(x,y,value,s,r,gr,b);};
    static bool draw_ready=false;
    if(!draw_ready){
      draw_ready=true;
      for(uint32_t h:{0x3B2526E3u,0x75363BB5u,0x15585A65u,0x02C069E5u,0x19C967B5u,0x58F5023Fu,0x661B239Au})
        if(!natives::Find(*g_c,h)){draw_ready=false;break;}
    }
    if(draw_ready){
      g_bank^=1;g_line=0;
      menu.frame(client,Clock::now(),key,rect,text);
    }
    multiplayer_menu_open=menu.open();
    static bool auto_joined=false;
    static unsigned playable_frames=0;
    const char* auto_join=std::getenv("LLMP_AUTO_JOIN");
    if(!auto_joined&&auto_join&&std::strcmp(auto_join,"1")==0){
      if(g.ped){
        if(++playable_frames>=120){
          menu.join_configured(client);auto_joined=true;
          WarnF("LLMP: playable story world stable; automatic join started\n");
        }
      }else playable_frames=0;
    }
    static bool ever_joined=false;if(menu.active())ever_joined=true;if(!ever_joined)return;
    struct Avatar {uint64_t id=0;uint32_t ped=0,car=0,car_kind=0;Pose current{};Clock::time_point applied{};};
    static std::array<Avatar,3> avatars{};
    static uint64_t riding=0;static Clock::time_point ride_since{};
    static std::array<bool,12> car_requested{};
    static bool last_connected=false, model_requested=false;
    constexpr uint32_t coords=0x2B5C06E6, exists=0x46531797, create=0x4A673763,
      erase=0x0E3B49BF, heading=0x46B5523B, freeze=0x20266A86, collision=0x2A7413EB,
      block=0x76247429, move=0x57C758F0, is_ped=0x0E2438E5, get_model=0x0A3D60CE;
    constexpr uint32_t car_exists=0x67A42263,car_model=0x5FF84497,car_coords=0x2D432EAB,car_heading=0x46803CFA,driver=0x22457083,delete_car=0x7F71342D,car_freeze=0x295C4C52,car_collision=0x6A9033B3,car_move=0x12D64378;
    static bool ready=false, car_natives=false;
    static auto last_probe=Clock::time_point{};
    static bool first=true;
    if(first){first=false;WarnF("LLMP: native crossplay frame active (LLN3)\n");}
    if(!ready){auto t=Clock::now();if(last_probe!=Clock::time_point{}&&t-last_probe<std::chrono::seconds(2))return;last_probe=t;ready=true;for(uint32_t h:{coords,exists,create,erase,heading,freeze,collision,block,move,is_ped,get_model,uint32_t(GET_CHAR_HEADING),uint32_t(IS_MODEL_IN_CDIMAGE),uint32_t(REQUEST_MODEL),uint32_t(HAS_MODEL_LOADED),uint32_t(MARK_MODEL_AS_NO_LONGER_NEEDED),uint32_t(SET_CHAR_INVINCIBLE)})if(!natives::Find(*g_c,h)){ready=false;WarnF("LLMP: missing native %08X; retrying\n",h);}}
    if(!ready||!B(exists,{g.ped}))return;
    static auto last_cars_probe=Clock::time_point{};
    if(!car_natives&&menu.vehicles()&&(last_cars_probe==Clock::time_point{}||Clock::now()-last_cars_probe>=std::chrono::seconds(5))){last_cars_probe=Clock::now();car_natives=true;if(car_natives)for(uint32_t h:{car_exists,car_model,car_coords,car_heading,driver,delete_car,car_freeze,car_collision,car_move,uint32_t(CREATE_CAR),uint32_t(SET_CAR_HEADING),uint32_t(WARP_CHAR_INTO_CAR),uint32_t(SET_CAR_CAN_BE_DAMAGED),uint32_t(IS_CHAR_IN_ANY_CAR),uint32_t(GET_CAR_CHAR_IS_USING),0x172376FEu,0x6A77506Au,0x1BDA0DA5u,0x554014F1u,0x5E756B51u})if(!natives::Find(*g_c,h)){car_natives=false;WarnF("LLMP: vehicle native missing %08X; car replication disabled\n",h);}}
    const bool cars_ready=car_natives&&menu.vehicles();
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
    auto now=Clock::now();
    if(!valid(own)){static auto warned=Clock::time_point{};if(warned==Clock::time_point{}||now-warned>std::chrono::seconds(5)){warned=now;WarnF("LLMP: waiting for valid player position\n");}return;}
    auto max_seats=[&](uint32_t car){Wr32(Out(6),0);N(0x554014F1,{car,Out(6)});return std::min(OutVal(6),8u);};
    auto seat_free=[&](uint32_t car,uint32_t seat){return B(0x1BDA0DA5,{car,seat});};
    auto seat_of=[&](uint32_t car,uint32_t ped)->uint32_t{
      if(!car||!B(car_exists,{car}))return 0;
      for(uint32_t s=0;s<max_seats(car);++s)if(!seat_free(car,s)){
        Wr32(Out(6),0);N(0x5E756B51,{car,s,Out(6)});if(OutVal(6)==ped)return s+1;
      }return 0;
    };
    auto ped_car=[&](uint32_t ped){if(!B(IS_CHAR_IN_ANY_CAR,{ped}))return uint32_t(0);Wr32(Out(6),0);N(GET_CAR_CHAR_IS_USING,{ped,Out(6)});return OutVal(6);};
    auto exit_car=[&](uint32_t ped,Pose p){N(0x6A77506A,{ped,Bits(p.x),Bits(p.y),Bits(p.z)});};
    auto car_position=[&](uint32_t car){for(int j=0;j<4;j++)Wr32(Out(j),0);N(car_coords,{car,Out(0),Out(1),Out(2)});N(car_heading,{car,Out(3)});return Pose{Float(OutVal(0)),Float(OutVal(1)),Float(OutVal(2)),Float(OutVal(3))};};
    if(cars_ready&&local_car)for(const auto& a:avatars)if(a.car==local_car&&a.id&&B(car_exists,{local_car})){
      uint32_t seat=seat_of(local_car,g.ped);if(seat){own=car_position(local_car);own.car=a.car_kind;own.owner=a.id;own.seat=seat;}break;
    }
    if(own.seat){if(riding!=own.owner){riding=own.owner;ride_since=now;}}else riding=0;
    if(menu.active())client.tick(own,now,menu.target().ip.c_str(),menu.target().port);
    static auto last_wait=Clock::time_point{};
    if(menu.active()&&!client.connected(now)&&(last_wait==Clock::time_point{}||now-last_wait>=std::chrono::seconds(5))){last_wait=now;WarnF("LLMP: awaiting LAN server %s\n",menu.target().label().c_str());}
    bool denied=own.seat&&client.acknowledged_at>ride_since+std::chrono::milliseconds(400)&&(client.acknowledged.owner!=own.owner||client.acknowledged.seat!=own.seat);
    if(denied){Pose p=own;p.x+=2.5f;p.z+=.2f;exit_car(g.ped,p);riding=0;}
    bool connected=client.connected(now);if(connected!=last_connected){WarnF("LLMP native: %s\n",connected?"server acknowledged":"server timed out");last_connected=connected;}
    const uint32_t model=ModelHash("m_y_business_01");
    auto ours=[&](uint32_t ped){if(!ped||ped==g.ped||!B(exists,{ped}))return false;Wr32(Out(5),0);N(get_model,{ped,Out(5)});return OutVal(5)==model;};
    auto car_ours=[&](const Avatar& a){return cars_ready&&a.car&&B(car_exists,{a.car})&&get_car_model(a.car)==car_hash(a.car_kind);};
    auto release_car=[&](Avatar& a){if(car_ours(a)){
      Pose p=car_position(a.car);
      if(a.car==local_car){Pose exit=p;exit.x+=2.5f;exit.z+=.2f;exit_car(g.ped,exit);}
      for(auto& q:avatars)if(ours(q.ped)&&ped_car(q.ped)==a.car)exit_car(q.ped,p);
      if(ped_car(g.ped)!=a.car){Wr32(Out(4),a.car);N(delete_car,{Out(4)});}
      else{N(car_freeze,{a.car,0});N(car_collision,{a.car,1});N(SET_CAR_CAN_BE_DAMAGED,{a.car,1});}
    }a.car=0;a.car_kind=0;};
    auto remove=[&](Avatar& a){if(ours(a.ped)){Wr32(Out(4),a.ped);N(erase,{Out(4)});}release_car(a);a={};};
    bool needs_model=false;std::array<bool,12> car_needed{};
    for(size_t i=0;i<avatars.size();++i){auto& a=avatars[i];const auto& r=client.peers[i];
      float dx=r.goal.x-own.x,dy=r.goal.y-own.y,dz=r.goal.z-own.z;
      if(!connected||!r.id||!valid(own)||dx*dx+dy*dy+dz*dz>120.f*120.f){remove(a);continue;}
      if(a.id!=r.id)remove(a);
      if(a.ped&&!ours(a.ped)){release_car(a);a={};}
      if(a.car&&(!driving(r.goal)||a.car_kind!=r.goal.car||!car_ours(a)))remove(a);
      if(!a.ped){needs_model=true;if(!B(IS_MODEL_IN_CDIMAGE,{model})||!B(is_ped,{model}))continue;N(REQUEST_MODEL,{model});model_requested=true;if(!B(HAS_MODEL_LOADED,{model}))continue;
        Wr32(Out(4),0);N(create,{4,model,Bits(r.goal.x),Bits(r.goal.y),Bits(r.goal.z),Out(4),1});uint32_t ped=OutVal(4);
        if(!ped||ped==g.ped||!B(exists,{ped}))continue;
        a={r.id,ped,0,0,r.goal,now};N(block,{ped,1});N(freeze,{ped,1});N(collision,{ped,0});N(SET_CHAR_INVINCIBLE,{ped,1});WarnF("LLMP native: remote avatar created\n");
      }
      float dt=std::chrono::duration<float>(now-a.applied).count();a.applied=now;
      a.current=approach(a.current,r.goal,1.f-std::exp(-std::clamp(dt,0.f,.25f)*12.f));
      if(cars_ready&&driving(r.goal)){uint32_t hash=car_hash(r.goal.car);
        if(!a.car&&B(IS_MODEL_IN_CDIMAGE,{hash})){car_needed[r.goal.car-1]=true;car_requested[r.goal.car-1]=true;N(REQUEST_MODEL,{hash});if(B(HAS_MODEL_LOADED,{hash})){
          Wr32(Out(4),0);N(CREATE_CAR,{hash,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z),Out(4),1});a.car=OutVal(4);a.car_kind=r.goal.car;
          if(car_ours(a)){N(car_freeze,{a.car,1});N(car_collision,{a.car,0});N(SET_CAR_CAN_BE_DAMAGED,{a.car,0});N(freeze,{a.ped,0});N(WARP_CHAR_INTO_CAR,{a.ped,a.car});WarnF("LLMP: remote driver replica created\n");}else{a.car=0;a.car_kind=0;}
        }}
        if(car_ours(a)){N(car_move,{a.car,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(SET_CAR_HEADING,{a.car,Bits(a.current.h)});continue;}
      }
      if(!r.goal.seat){
        if(cars_ready&&ped_car(a.ped))exit_car(a.ped,a.current);
        N(freeze,{a.ped,1});N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});N(heading,{a.ped,Bits(a.current.h)});
      }
    }
    if(cars_ready){
      for(size_t i=0;i<avatars.size();++i){
        auto& a=avatars[i];const auto& r=client.peers[i];
        if(!a.id||a.id!=r.id||!ours(a.ped)||!r.goal.seat)continue;
        uint32_t target=0;
        if(r.goal.owner==client.identity()&&local_car&&driving(own)&&own.car==r.goal.car)target=local_car;
        for(const auto& d:avatars)if(d.id==r.goal.owner&&car_ours(d)&&d.car_kind==r.goal.car)target=d.car;
        uint32_t seat=r.goal.seat-1;
        if(target&&B(car_exists,{target})&&seat<max_seats(target)){
          if(seat_of(target,a.ped)==r.goal.seat)continue;
          if(seat_free(target,seat)){if(ped_car(a.ped))exit_car(a.ped,a.current);N(freeze,{a.ped,0});N(0x172376FE,{a.ped,target,seat});continue;}
        }
        if(ped_car(a.ped))exit_car(a.ped,a.current);
        N(freeze,{a.ped,1});N(move,{a.ped,Bits(a.current.x),Bits(a.current.y),Bits(a.current.z)});
      }
      if(Pressed(0x7B)&&connected&&!menu.open()){
        if(own.seat){Pose p=own;p.x+=2.5f;p.z+=.2f;exit_car(g.ped,p);}
        else if(!local_car)for(const auto& d:avatars)if(car_ours(d)){
          Pose p=car_position(d.car);float dx=p.x-own.x,dy=p.y-own.y,dz=p.z-own.z;
          if(dx*dx+dy*dy+dz*dz>25.f)continue;
          bool entered=false;for(uint32_t seat=0;seat<max_seats(d.car);++seat)if(seat_free(d.car,seat)){N(0x172376FE,{g.ped,d.car,seat});entered=true;break;}
          if(entered)break;
        }
      }
    }
    for(size_t i=0;i<car_requested.size();++i)if(car_requested[i]&&!car_needed[i]){N(MARK_MODEL_AS_NO_LONGER_NEEDED,{car_hash(uint32_t(i+1))});car_requested[i]=false;}
    if(!needs_model&&model_requested){N(MARK_MODEL_AS_NO_LONGER_NEEDED,{model});model_requested=false;}
    if(!menu.active())ever_joined=false;
}
