#include "../game-adapters/liberty-pro-max/llmp_online_menu.h"
#include <cassert>
using namespace llmp_native;
int main(){
 const auto now=Clock::time_point{}+std::chrono::seconds(10);
 ModuleState a{};a.host=1;a.epoch=4;a.revision=20;a.enabled=module_gps;a.seen=now;a.supported=module_supported;
 OnlineConfigWrite write;write.begin(a,1,module_gps|module_trial,module_trial,now);
 assert(write.locked(now)&&write.status(now)==OnlineConfigStatus::Pending);
 auto old=a;old.enabled=module_gps|module_trial; // matching mask but not a newer revision
 assert(!write.observe(old,1)&&write.locked(now));
 auto unrelated=a;++unrelated.revision;
 assert(!write.observe(unrelated,1)&&write.locked(now));
 assert(!write.observe({},0)&&write.locked(now+std::chrono::seconds(2)));
 assert(write.status(now+std::chrono::seconds(2))==OnlineConfigStatus::Unconfirmed);
 old.revision=19;assert(!write.observe(old,1)&&write.locked(now));
 old.revision=22;assert(write.observe(old,1)&&!write.locked(now));
 assert(write.status(now)==OnlineConfigStatus::Confirmed);
 write.begin(a,1,module_trial,module_trial,now);
 auto new_authority=a;++new_authority.epoch;
 assert(!write.observe(new_authority,1)&&!write.locked(now));
 write.begin(a,1,module_trial,module_trial,now);
 assert(!write.observe({},2)&&write.status(now)==OnlineConfigStatus::Idle);
 a.revision=0xffffffffu;write.begin(a,1,module_trial,module_trial,now);
 a.revision=1;a.enabled=module_trial;
 assert(write.observe(a,1)&&write.status(now)==OnlineConfigStatus::Confirmed);
 OnlineMiniController c;ModuleState s{};s.host=1;s.epoch=1;s.supported=module_supported;
 unsigned calls=0;ModuleCommand cmd=ModuleCommand::Poll;uint16_t mask=0;uint8_t laps=0;std::vector<ModulePoint> points;
 auto sender=[&](ModuleCommand m,uint16_t f,uint8_t l,const std::vector<ModulePoint>& p){calls++;cmd=m;mask=f;laps=l;points=p;return true;};
 auto act=[&](OnlineMiniAction a,uint64_t id=1,bool safe=true,ModulePoint p={}){return c.act(a,s,id,true,safe,p,sender);};
 assert(act(OnlineMiniAction::PartyToggle,2)==OnlineMiniResult::HostOnly&&calls==0);
 assert(act(OnlineMiniAction::Stop)==OnlineMiniResult::NoEvent&&calls==0);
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
 const auto before_join=calls;assert(act(OnlineMiniAction::Join)==OnlineMiniResult::AlreadyJoined&&calls==before_join);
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
