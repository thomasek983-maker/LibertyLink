#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
int main(){
 auto t=Clock::now();SaveEventObservation s;
 HostStoryState host{5,3,true,t};
 assert(s.request("main",t).stage==SaveAuditStage::None);
 s.available(true);s.frame(true,true,5,host,t);
 assert(s.request("friend",t).stage==SaveAuditStage::None);
 assert(s.result(true,t).stage==SaveAuditStage::None);
 auto request=s.request("vlad1",t);assert(request.stage==SaveAuditStage::Requested&&request.role==SaveAuditRole::Host);
 assert(s.result(true,t).stage==SaveAuditStage::None);
 assert(s.progress(false,t).stage==SaveAuditStage::None);
 assert(s.progress(true,t).stage==SaveAuditStage::Busy);
 host.active=false;host.epoch++;
 s.frame(true,true,5,host,t);assert(s.progress(false,t).stage==SaveAuditStage::None);
 auto done=s.result(true,t);assert(done.stage==SaveAuditStage::EngineSuccess&&done.role==SaveAuditRole::Host);
 assert(s.result(true,t).stage==SaveAuditStage::None);
 s.frame(true,true,9,host,t);assert(s.request("main",t).role==SaveAuditRole::Guest);
 assert(s.frame(true,true,9,host,t+std::chrono::seconds(31)).stage==SaveAuditStage::Incomplete);
 auto next=t+std::chrono::seconds(32);s.request("main",next);s.progress(true,next);s.frame(true,false,9,{},next);
 assert(s.result(false,next).stage==SaveAuditStage::None);
 s.available(false);s.frame(true,true,9,host,next);assert(s.request("main",next).stage==SaveAuditStage::None);
 std::cout<<"Actual native event observation policy: no stale result, role, epoch, timeout and disconnect passed\n";
}
