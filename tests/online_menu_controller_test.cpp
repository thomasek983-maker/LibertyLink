#include "../game-adapters/liberty-pro-max/llmp_online_menu.h"
#include <cassert>
using namespace llmp_native;
int main(){
 OnlineMiniController c;ModuleState s{};s.host=1;s.epoch=1;s.supported=module_supported;
 unsigned calls=0;ModuleCommand cmd=ModuleCommand::Poll;uint16_t mask=0;uint8_t laps=0;std::vector<ModulePoint> points;
 auto sender=[&](ModuleCommand m,uint16_t f,uint8_t l,const std::vector<ModulePoint>& p){calls++;cmd=m;mask=f;laps=l;points=p;return true;};
 auto act=[&](OnlineMiniAction a,uint64_t id=1,bool safe=true,ModulePoint p={}){return c.act(a,s,id,true,safe,p,sender);};
 assert(act(OnlineMiniAction::PartyToggle,2)==OnlineMiniResult::HostOnly&&calls==0);
 assert(act(OnlineMiniAction::PartyToggle)==OnlineMiniResult::RequestSent&&cmd==ModuleCommand::Configure&&mask==6);
 s.enabled=6;
 assert(act(OnlineMiniAction::GToggle)==OnlineMiniResult::RequestSent&&mask==7);
 assert(act(OnlineMiniAction::Join,2)==OnlineMiniResult::RequestSent&&cmd==ModuleCommand::JoinParty);
 assert(act(OnlineMiniAction::AddPoint,1,false)==OnlineMiniResult::NeedSafePosition);
 assert(act(OnlineMiniAction::AddPoint)==OnlineMiniResult::CourseChanged);
 assert(act(OnlineMiniAction::AddPoint,1,true,{1,0,0})==OnlineMiniResult::TooClose);
 assert(act(OnlineMiniAction::AddPoint,1,true,{100,0,0})==OnlineMiniResult::CourseChanged);
 assert(act(OnlineMiniAction::Laps)==OnlineMiniResult::CourseChanged);
 assert(act(OnlineMiniAction::Start)==OnlineMiniResult::NeedParty);
 s.joined=true;s.count=2;
 assert(act(OnlineMiniAction::Start)==OnlineMiniResult::RequestSent&&cmd==ModuleCommand::StartRace&&laps==2&&points.size()==2);
 assert(act(OnlineMiniAction::TrialToggle,2)==OnlineMiniResult::HostOnly);
 assert(act(OnlineMiniAction::TrialToggle)==OnlineMiniResult::RequestSent&&mask==(6|module_trial));
 assert(act(OnlineMiniAction::StartTrial)==OnlineMiniResult::NeedTrial);
 s.enabled|=module_trial;s.joined=false;s.count=0;
 assert(act(OnlineMiniAction::StartTrial,1,false)==OnlineMiniResult::NeedSafePosition);
 assert(act(OnlineMiniAction::StartTrial)==OnlineMiniResult::RequestSent&&cmd==ModuleCommand::StartTrial&&laps==2&&points.size()==2);
 s.race_active=true;assert(act(OnlineMiniAction::ClearCourse)==OnlineMiniResult::Busy);
 assert(act(OnlineMiniAction::Stop)==OnlineMiniResult::RequestSent&&cmd==ModuleCommand::StopRace);
 s.race_active=false;s.epoch=2;c.sync(s,true);assert(c.course.empty()&&c.laps==1);
 assert(c.act(OnlineMiniAction::GToggle,s,1,false,true,{},sender)==OnlineMiniResult::Unavailable);
}
