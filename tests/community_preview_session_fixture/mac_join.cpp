// SPDX-License-Identifier: GPL-3.0-only
// Offline-only synthetic gate and real bounded client pump; no engine frame. Same stdin/stdout contract as mac.cpp.
// Also the child of the Swift fixture. No evidence for GTA, Metal or saves of
// a real game.
#include "mac_join_gate.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
static bool mission=false,indoor=false;static uint32_t ped=77,vehicle=0,driver=0;static float x=10;
int main(int argc,char** argv){
    using namespace llmp_community;using Ms=std::chrono::milliseconds;
    ::fcntl(0,F_SETFL,O_NONBLOCK);std::setvbuf(stdout,nullptr,_IOLBF,0);
    const char* why=join_failure(argc,argv,::getppid());
    const auto start=join_startup(argc,argv);
    if(start==JoinStart::Refused){std::fprintf(stderr,"refused: %s\n",why?why:"none");return 2;}
    if(start==JoinStart::NotAsked)switch(startup(argc,argv)){
        case Startup::ProbePassed:return 0;
        case Startup::Refused:return 2;
        case Startup::Normal:return 3; // a story/LAN start would continue here
    }
    if(argc!=4||std::string_view(argv[1])!="--no-launcher"||std::string_view(argv[2])!="--game-dir"||argv[4])return 4;
    // Synthetic fixture writes its canary here. A second fixture start must be refused.
    const auto data=fs::path(value("XDG_DATA_HOME"))/"gtaiv";fs::create_directory(data);std::ofstream(data/"save")<<"community";
    std::string line,state;unsigned endings=0;float speed=0;
    // A launcher gives no terminal. Then the disposable game directory says how
    // long to live and receives the state; a pipe means the Python harness.
    struct stat input{};const bool piped=!::fstat(0,&input)&&S_ISFIFO(input.st_mode);const fs::path folder(argv[3]);
    int seconds=0;if(!piped){std::ifstream(folder/"fixture-seconds")>>seconds;if(seconds<1||seconds>60)return 5;}
    const auto until=Clock::now()+std::chrono::seconds(seconds);
    for(;;){
        char c;ssize_t got;
        while((got=::read(0,&c,1))==1){
            if(c!='\n'){line+=c;continue;}
            const auto space=line.find(' ');const auto what=line.substr(0,space);
            const float v=space==line.npos?0:std::strtof(line.c_str()+space+1,nullptr);line.clear();
            if(what=="speed")speed=v;else if(what=="mission")mission=v!=0;else if(what=="interior")indoor=v!=0;
            else if(what=="ped")ped=uint32_t(v);else if(what=="vehicle")vehicle=uint32_t(v);else if(what=="driver")driver=uint32_t(v);else if(what=="jump")x+=v;else if(what=="hitch")std::this_thread::sleep_for(Ms(int(v)));
        }
        if(piped?got==0:Clock::now()>=until)std::_Exit(0);
        x+=speed*.008f;
        // The real game entry remains refused. This synthetic child supplies
        // an explicit full witness directly to the real bounded client pump.
        joined()->start();
        const SceneWitness scene{ped,vehicle,driver,vehicle?(driver==ped?SceneRole::LocalDriver:SceneRole::OtherDriver):SceneRole::OutsideCar};
        joined()->frame(mission||indoor?std::nullopt:std::optional<PreviewClient::Observation>({{x,20,5},scene}),Clock::now());
        const std::string next=mission||indoor?"Not safe":mailbox().peers(Clock::now())?"Connected":"Waiting";
        if(next!=state){state=next;if(piped)std::printf("state %s\n",state.c_str());else std::ofstream(folder/"fixture-state",std::ios::app)<<state<<'\n';}
        if(joined()->endings()!=endings){endings=joined()->endings();const auto last=joined()->last();std::printf("ended %s | mac | %s\n",last.why,last.leave_sent?"leave sent":"leave not sent");}
        std::this_thread::sleep_for(Ms(8));
    }
}
