// SPDX-License-Identifier: GPL-3.0-only
// Mac preview client with a faked script thread. Same stdin/stdout contract as
// main.cpp. Runs on Linux too; it is no evidence for ARM, Metal or GTA.
#include "llmp_community_preview.h"
#include <cstdio>
#include <cstdlib>
int main(){
    using namespace llmp_community;using Ms=std::chrono::milliseconds;
    ::fcntl(0,F_SETFL,O_NONBLOCK);std::setvbuf(stdout,nullptr,_IOLBF,0);
    const char* directory=std::getenv("LL_FIXTURE_DIR");const char* launcher=std::getenv("LL_FIXTURE_LAUNCHER");
    if(!directory||!launcher)return 2;
    PreviewClient client(mailbox(),directory,pid_t(std::atoi(launcher)));client.start();
    std::string line,state;unsigned endings=0;float speed=0,x=10;bool unsafe=false;uint32_t ped=77;
    for(;;){
        char c;ssize_t got;
        while((got=::read(0,&c,1))==1){
            if(c!='\n'){line+=c;continue;}
            const auto space=line.find(' ');const auto what=line.substr(0,space);
            const float v=space==line.npos?0:std::strtof(line.c_str()+space+1,nullptr);line.clear();
            if(what=="speed")speed=v;else if(what=="mission"||what=="interior")unsafe=v!=0;
            else if(what=="ped")ped=uint32_t(v);else if(what=="jump")x+=v;else if(what=="hitch")std::this_thread::sleep_for(Ms(int(v)));
        }
        if(got==0)std::_Exit(0);
        x+=speed*.008f;
        const auto now=Clock::now();
        client.frame(unsafe?std::nullopt:std::optional<PreviewClient::Observation>({{x,20,5},{ped,0,0,SceneRole::OutsideCar}}),now);
        const std::string next=unsafe?"Not safe":mailbox().peers(now)?"Connected":"Waiting";
        if(next!=state)std::printf("state %s\n",(state=next).c_str());
        if(client.endings()!=endings){endings=client.endings();std::printf("ended %s | mac | %s\n",client.last().why,client.last().leave_sent?"leave sent":"leave not sent");}
        std::this_thread::sleep_for(Ms(8));
    }
}
