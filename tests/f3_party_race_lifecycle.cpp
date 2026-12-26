// SPDX-License-Identifier: GPL-3.0-only
// Scripted LLN3 driver poses on loopback. No game process or real-world rewards.
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cstdlib>
#include <cstdio>
#include <thread>

using namespace llmp_native;
using namespace std::chrono_literals;

int main(int argc,char** argv){
    if(argc!=2)return 2;
    auto check=[](bool ok,const char* label){
        if(!ok){std::fprintf(stderr,"Failed: %s\n",label);std::exit(1);}
    };
    const auto port=std::strtoul(argv[1],nullptr,10);
    Client host,guest;
    Pose h{500,500,20,90,1},g=h;
    bool guestOnline=true;
    auto pump=[&]{
        const auto now=Clock::now();
        host.tick(h,now,"127.0.0.1",port);
        host.send_story_sample(false,now);
        if(guestOnline){
            guest.tick(g,now,"127.0.0.1",port);
            if(host.story(now).id==host.identity())guest.send_story_sample(false,now);
        }
        std::this_thread::sleep_for(25ms);
    };
    auto until=[&](const char* label,auto condition,Clock::duration timeout=5s){
        const auto deadline=Clock::now()+timeout;
        do{pump();if(condition())return;}while(Clock::now()<deadline);
        std::fprintf(stderr,"Timed out: %s\n",label);std::exit(1);
    };
    auto hs=[&]{return host.modules(Clock::now());};
    auto gs=[&]{return guest.modules(Clock::now());};
    until("two negotiated players",[&]{
        const auto now=Clock::now();
        return hs().host==host.identity()&&hs().supported&&gs().supported&&
            host.host_permissions(now).supported&&guest.host_permissions(now).supported;
    });
    until("grant guest heal",[&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});
    until("prior guest rights",[&]{return guest.trainer_rights(Clock::now())==aclHeal;});

    MiniGamesMenu hostMenu,guestMenu;
    auto choose=[&](Client& c,MiniGamesMenu& menu,unsigned row){
        bool sent=false;
        auto frame=[&](unsigned vk){
            auto now=Clock::now();
            MiniGameKeyFrame keys{};keys.hit[vk]=true;
            const auto pos=c.acknowledged;
            auto send=[&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){
                sent=c.send_module(cmd,now,mask,laps,points);return sent;
            };
            auto noop=[](auto&&...){};
            menu.frame_online(now,MiniAccess::Ready,c.modules(now),c.identity(),true,
                driving(pos)&&pos.owner==c.identity(),{pos.x,pos.y,pos.z},keys,false,send,noop,noop);
        };
        menu.close_immediate();menu.toggle();
        for(unsigned i=0;i<row;++i)frame(0x28);
        frame(0x0d);
        return sent;
    };
    until("F3 party toggle",[&]{return choose(host,hostMenu,1);});
    until("party enabled",[&]{return (hs().enabled&module_party)&&(gs().enabled&module_party);});
    until("F3 host joins",[&]{return choose(host,hostMenu,8);});
    until("F3 guest joins",[&]{return choose(guest,guestMenu,8);});
    until("first course capture",[&]{return hs().count==2&&gs().count==2&&host.acknowledged.x==500;});
    check(!choose(host,hostMenu,9),"checkpoint capture must stay local");
    h.x=600;
    until("second course capture",[&]{return host.acknowledged.x==600;});
    check(!choose(host,hostMenu,9),"checkpoint capture must stay local");
    h.x=500;
    until("start line",[&]{return host.acknowledged.x==500;});
    auto start=[&]{
        until("F3 start",[&]{return choose(host,hostMenu,12);});
        until("both first gate and suspended guest",[&]{
            return hs().race_active&&gs().race_active&&hs().checkpoint==1&&gs().checkpoint==1&&
                guest.host_permissions(Clock::now()).suspended&&guest.trainer_rights(Clock::now())==0;
        });
    };
    start();
    check(!choose(guest,guestMenu,14),"stop remains host-only");
    g.x=600;
    until("guest finishes first",[&]{return gs().finish_ms&&!hs().finish_ms;});
    h.x=600;
    until("both finish",[&]{
        const auto m=gs();
        return hs().finish_ms&&m.finish_ms&&m.count==2&&m.standings[0].finish_ms&&m.standings[1].finish_ms;
    });
    const auto finishedAt=Clock::now();
    bool timerFrozen=true;
    while(Clock::now()-finishedAt<1500ms){
        pump();
        check(gs().race_active&&gs().finish_ms&&guest.trainer_rights(Clock::now())==0,"result hold released early");
        timerFrozen&=gs().elapsed_ms==hs().finish_ms;
    }
    if(!timerFrozen)std::fprintf(stderr,"Result timer kept advancing after the last driver finished\n");
    until("automatic race end and exact guest permission restoration",[&]{
        return !gs().race_active&&!hs().race_active&&gs().joined&&hs().joined&&
            !gs().finish_ms&&!hs().finish_ms&&guest.trainer_rights(Clock::now())==aclHeal;
    },10s);
    check(timerFrozen,"race timer advanced during results");
    h.x=g.x=500;
    until("rematch line",[&]{return host.acknowledged.x==500&&guest.acknowledged.x==500;});
    start();
    guestOnline=false;guest.disconnect();
    until("lost second racer releases event",[&]{
        auto a=host.host_permissions(Clock::now());
        return hs().supported&&!hs().race_active&&hs().joined&&hs().count==1&&a.supported&&!a.suspended;
    },6s);
    std::puts("F3 race finish, authorization, automatic reset, rematch and peer loss passed over UDP");
}
