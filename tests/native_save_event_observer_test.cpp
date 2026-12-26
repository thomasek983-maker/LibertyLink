#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
int main(){
 auto t=Clock::now();SaveEventObservation s;HostStoryState host{5,3,true,t};
 assert(s.request("main",t).stage==SaveAuditStage::None);s.available(true);s.frame(true,true,5,host,t);
 assert(s.request("friend",t).stage==SaveAuditStage::None);assert(s.result("main",true,t).stage==SaveAuditStage::None);
 auto request=s.request("vlad1",t);assert(request.stage==SaveAuditStage::Requested&&request.role==SaveAuditRole::Host);
 assert(s.result("vlad1",true,t).stage==SaveAuditStage::None);assert(s.progress("vlad1",false,t).stage==SaveAuditStage::None);
 assert(s.progress("main",true,t).stage==SaveAuditStage::None);assert(s.progress("VLAD1",true,t).stage==SaveAuditStage::Busy);
 host.active=false;host.epoch++;s.frame(true,true,5,host,t);assert(s.progress("vlad1",false,t).stage==SaveAuditStage::None);
 assert(s.result("main",true,t).stage==SaveAuditStage::None);auto done=s.result("VLAD1",true,t);assert(done.stage==SaveAuditStage::EngineSuccess&&done.role==SaveAuditRole::Host);
 assert(s.result("vlad1",true,t).stage==SaveAuditStage::None);s.frame(true,true,9,host,t);assert(s.request("main",t).role==SaveAuditRole::Guest);
 assert(s.frame(true,true,9,host,t+std::chrono::seconds(31)).stage==SaveAuditStage::Incomplete);
 auto next=t+std::chrono::seconds(32);s.frame(true,true,9,host,next);s.request("main",next);s.progress("main",true,next);
 auto interrupted=s.frame(true,false,9,{},next);assert(interrupted.stage==SaveAuditStage::Incomplete&&interrupted.role==SaveAuditRole::Guest);assert(s.result("main",false,next).stage==SaveAuditStage::None);
 s.frame(true,true,5,host,next);s.request("main",next);assert(s.request("vlad1",next).stage==SaveAuditStage::Incomplete);assert(s.request("main",next).stage==SaveAuditStage::None);s.progress("main",false,next);assert(s.result("main",true,next).stage==SaveAuditStage::None);
 s.request("main",next);host.active=true;host.epoch++;assert(s.frame(true,true,5,host,next).stage==SaveAuditStage::Incomplete);
 s.request("main",next);s.available(false);assert(s.frame(true,true,5,host,next).stage==SaveAuditStage::Incomplete);assert(s.request("main",next).stage==SaveAuditStage::None);
 std::cout<<"Native save audit same-script ordering, overlap, role/epoch/timeout/disconnect incomplete, no fabricated success PASS\n";
}
