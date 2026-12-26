// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_community_profile.h"
#include <iostream>
int main(int argc,char** argv){
    using llmp_community::Startup;
    const auto r=llmp_community::startup(argc,argv);
    if(r==Startup::ProbePassed){std::cout<<"profile probe passed; game not started\n";return 0;}
    return r==Startup::Refused?2:3;
}
