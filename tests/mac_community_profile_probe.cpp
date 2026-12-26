// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_community_profile.h"
#include <iostream>
int main(int argc,char** argv){
    using llmp_community::Startup;
    const auto r=llmp_community::startup(argc,argv);
    if(r==Startup::ProbePassed){std::cout<<"profile probe passed; game not started\n";return 0;}
    if(r==Startup::Refused){
        const auto* reason=llmp_community::probe_failure();
        std::cerr<<"profile probe refused: "<<(reason?reason:"invalid-invocation")<<"\n";
        return 2;
    }
    return 3;
}
