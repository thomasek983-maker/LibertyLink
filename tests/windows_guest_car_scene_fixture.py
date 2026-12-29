#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Windows LLV3 actual frame gate and readmit callsite; inert native callbacks."""
from pathlib import Path
import os, subprocess, tempfile, sys
ROOT=Path(__file__).resolve().parents[1]
# Optional base source for verifying the same test against the old implementation.
root=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else ROOT
source=(root/'game-client/native_crossplay.inc').read_text()
wire=(root/'tests/host_car_return_native_test.cpp').read_text()
common=wire[wire.index('#undef NDEBUG'):wire.index('int main()')]
common='#include "llmp_host_car.h"\n'+common
a=source.find('// BEGIN WINDOWS GUEST CAR CONTINUITY')
if a>=0:
    b=source.index('// END WINDOWS GUEST CAR CONTINUITY',a)
    guard=source[a:b]
    startup=source[source.index('  if(!guest_native_ready())guest_car.withdraw_native(client,guest_car_native,now);'):source.index('  struct : decltype(guest_car_native)')]
    pre=source[source.index('  const bool guest_frame_ready=guest_car_continuity.frame'):source.index('\n',source.index('  const auto guest_native_ready=[&]()'))]
    finalstart=source.index('    if(!guest_native_ready())guest_car.withdraw_native(client,guest_car_v3,now);')
else:
    # Old code has neither native gate nor continuity tracker.
    guard='struct WindowsGuestCarContinuity{void defer_task(Clock::time_point){} bool can_start(Clock::time_point)const{return true;}};'
    startup=''
    pre=''
    finalstart=source.index('    if(host_car_sync_enabled()&&n::handler(0x5BF03315u)){')
finalend=source.index('\n  }\n  std::erase_if(car_requested',finalstart)
final=source[finalstart:finalend]
rstart=source.index('if(!moving_traffic_record(e)&&guest_car.defer_new_parked(')
readmit=source[rstart:source.index('\n',rstart)]
assert 'guest_car.readmit' in readmit and 'guest_car.tick' in final
stub=r'''
#define log fixture_log
namespace fixture_log { void info(const char*,const char*){} }
namespace n { bool handler(uint32_t){return true;} uint32_t GetDriverOfCar(uint32_t){return 1;} }
struct StubSeat {bool ped_pending(uint32_t,Clock::time_point){return false;}};
struct NativeWindows : Native {
 WindowsGuestCarContinuity* continuity=nullptr;Clock::time_point now{};int stops=0,closes=0,enter_abandons=0;
 void stop(){++stops;}
 void close(uint32_t){++closes;}
 void abandon_enter(uint32_t h){++enter_abandons;abandon(h);continuity->defer_task(now);}
 void abandon_unproven(uint32_t h){abandon(h);}
};
using S=GuestCarTake::State;using N=GuestCarTake::Notice;
struct Fixture {
 GuestCarTake guest_car;HostCarGrants host;HostCarReturnFrame car_return_frame{host,guest_car};
 NativeWindows guest_car_v3;NativeWindows& guest_car_native=guest_car_v3;
 WindowsGuestCarContinuity guest_car_continuity;
 Wire client;Visual parked_visuals{parked(10,100)};
 Pose foot{100,100,5,0},drive{100,100,5,0,kind,0,0,44},own=foot;
 Clock::time_point t=Clock::now(),now=t;uint32_t me=1,local_car=0;
 bool native=true,resumed_from_hold=false,host_scene_complete=true,entering_scene_complete=false,ride_pressed=false,parked_allowed=true,connected=true,role=true,focus=true,reentry=false;
 HostStoryState parked_story{9,3,false,{}};StubSeat seat_intents;
 bool ambient_vehicle_guest_allowed(bool ok,uint64_t,HostStoryState)const{return ok;}
 Fixture(){guest_car_v3.continuity=&guest_car_continuity;}
 void press(int ms){ride_pressed=true;step(ms);ride_pressed=false;}
 void step(int ms){
   now=t+std::chrono::milliseconds(ms);guest_car_v3.now=now;
   connected=client.live;car_return_frame.guest_observed=false;
   [[maybe_unused]] const auto guest_scene_ready=[&](){return native&&client.live&&role&&focus&&!reentry;};
'''
body=r'''
   last_observed=car_return_frame.guest_observed;
 }
 bool last_observed=false;
 AmbientVehicleAllocation read(WorldEntity e,int ms,bool gate){
   now=t+std::chrono::milliseconds(ms);
   [[maybe_unused]] const auto guest_native_ready=[&](){return gate;};
'''
tail=r'''
   return {};
 }
 void ask(){press(0);assert(guest_car.state()==S::Asking);client.reply=host_car_granted;step(10);assert(guest_car.state()==S::Entering);}
 void driving(){ask();guest_car_v3.empty=false;client.reply=host_car_taken;local_car=77;own=drive;step(20);step(30);assert(guest_car.state()==S::Driving);}
 void returning(){driving();guest_car_v3.empty=true;client.reply=host_car_returning;local_car=0;own=foot;step(40);assert(guest_car.state()==S::Returning);}
 void binding(){client.record=parked(12,101);client.binding=mapping();client.snapshot=true;}
 bool no_cleanup()const{return guest_car_v3.stops==0&&guest_car_v3.closes==0&&guest_car_v3.forgotten==0;}
};
int main(){
 int pass=0,cases=0;
 const auto check=[&](bool ok,const char* label){++cases;if(ok)++pass;else std::printf("FAIL: %s\n",label);};
 {Fixture f;f.host_scene_complete=false;f.press(0);check(f.guest_car.state()==S::Idle&&!f.client.sent,"incomplete world refuses new claim");}
 {Fixture f;f.press(0);f.client.ep=4;f.client.sent=0;f.step(1);check(f.guest_car.state()==S::Idle&&!f.client.sent,"old claim cannot cancel against replacement scope");}
 {Fixture f;f.ask();f.host_scene_complete=false;f.entering_scene_complete=true;f.step(15);check(f.guest_car.state()==S::Entering&&f.no_cleanup(),"only proved detached record while entering");}
 {Fixture f;f.ask();f.host_scene_complete=false;f.step(15);check(f.guest_car.state()==S::Idle&&f.no_cleanup(),"other incomplete cut aborts entry");}
 {Fixture f;f.client.cap=false;f.ask();f.host_scene_complete=false;f.entering_scene_complete=true;f.step(15);check(f.guest_car.state()==S::Idle&&f.no_cleanup(),"LLV1 cannot claim detached exception");}
 {Fixture f;f.client.cap=false;f.ask();f.client.reply=host_car_refused;f.step(12);check(f.guest_car.state()==S::Idle&&f.no_cleanup()&&f.guest_car_v3.enter_abandons==1,"LLV1 denied entry waits for bounded task without cleanup");}
 {Fixture f;f.client.cap=false;f.driving();f.local_car=0;f.own=f.foot;f.guest_car_v3.empty=true;f.client.reply=host_car_ended;f.step(40);check(f.guest_car.state()==S::Idle&&f.guest_car_v3.forgotten==1,"LLV1 normal proved release unchanged");}
 for(int mode=0;mode<3;mode++){Fixture f;f.ask();f.host_scene_complete=false;f.entering_scene_complete=true;if(mode==0)f.role=false;if(mode==1)f.focus=false;if(mode==2)f.reentry=true;f.step(15);check(f.guest_car.state()==S::Idle&&f.no_cleanup(),"role/focus/reentry closed");}
 for(int mode=0;mode<6;mode++){Fixture f;f.ask();f.local_car=77;f.own=f.drive;f.guest_car_v3.empty=false;f.client.sent=0;if(mode==0)f.client.ep=4;else if(mode==1)f.client.reply=host_car_refused;else if(mode==2)f.client.reply=0;else if(mode==3)f.own.vehicle=0;else if(mode==4)f.own.owner=99;else f.guest_car_v3.valid=false;f.step(220);check(f.guest_car.state()==S::Idle&&f.client.sent!=host_car_ask&&f.no_cleanup(),"at-wheel scope/refusal/no grant/instance/owner/identity never promotes or polls");}
 {Fixture f;f.driving();f.host_scene_complete=false;f.step(40);f.local_car=0;f.own=f.foot;f.guest_car_v3.empty=true;f.client.reply=host_car_returning;f.step(50);
  check(f.guest_car.state()==S::Returning&&f.no_cleanup(),"incomplete world while driving and returning");}
 {Fixture f;f.returning();f.host_scene_complete=false;f.client.record=parked(12,101);f.client.snapshot=true;
  const auto pending=f.read(f.client.record,45,true);f.step(46);f.binding();const auto done=f.read(f.client.record,50,true);
  check(pending.deferred&&!pending.handle&&done.handle==77&&f.client.applied==1&&f.guest_car_v3.rebinds==1,"snapshot before binding");}
 {Fixture f;f.returning();f.binding();const auto r=f.read(f.client.record,45,false);
  check(r.deferred&&!r.handle&&!f.client.applied&&!f.guest_car_v3.rebinds&&f.guest_car.state()==S::Returning,"closed native scene during parked readmit");}
 for(int ms:{1,250,251}){
  Fixture f;f.returning();f.step(40+ms);const bool retained=f.guest_car.state()==S::Returning;
  check((ms<=250?retained:!retained)&&f.no_cleanup(),"gap 1/250 retained, 251 terminal");
 }
 for(int mode=0;mode<5;mode++){
  Fixture f;f.returning();if(mode==0)f.native=false;if(mode==1)f.resumed_from_hold=true;if(mode==2)f.me=2;if(mode==3)f.client.live=false;if(mode==4)f.guest_car.skipped();
  f.step(41);check(f.guest_car.state()==S::Idle&&f.guest_car_v3.abandoned==1&&f.no_cleanup()&&!f.guest_car_v3.rebinds,"pause/loading/ped change/disconnect/skipped frame");
 }
 {Fixture f;f.ask();f.client.reply=host_car_refused;f.step(12);
  check(f.guest_car.state()==S::Idle&&f.guest_car_v3.enter_abandons==1&&f.no_cleanup()&&!f.guest_car_continuity.can_start(f.t+13ms),"denied enter: never clear unknown original task");}
 {Fixture f;f.ask();f.me=2;f.step(11);check(f.guest_car.state()==S::Idle&&f.guest_car_v3.enter_abandons==1&&f.no_cleanup(),"replacement ped during entry: no stale task cleanup");}
 {Fixture f;f.returning();f.client.ep=4;f.step(41);check(f.guest_car.state()==S::Idle&&f.guest_car_v3.abandoned==1&&f.no_cleanup(),"changed return authorization: no cleanup writes");}
 {Fixture f;f.driving();f.own.vehicle=45;f.step(40);f.step(50);check(f.guest_car.state()==S::Idle&&f.no_cleanup()&&f.guest_car_v3.abandoned==1,"changed vehicle instance fails closed");}
 #ifdef HAS_EXACT_SCENE
 { GuestPopulation p;GuestPopulationProof proof{};proof.guest=proof.playable=proof.wanted_clear=proof.host_fresh=true;proof.own={100,100,5,0};
   proof.cover.emplace();auto& c=*proof.cover;c.flags=host_world_all;c.commit=21;c.region.commit=21;c.region.inc=11;c.region.host=9;c.region.epoch=3;c.region.radius=100;c.region.x=100;c.region.y=100;c.region.z=5;
   WorldEntity original=parked(10,100);c.records={original};
   check(windows_entering_scene(p,proof,original),"exact sole missing parked record");
   c.records.push_back(parked(11,101));check(!windows_entering_scene(p,proof,original),"other missing record denied");proof.proven.push_back(c.records.back());check(windows_entering_scene(p,proof,original),"other record proved");
   proof.guest=false;check(!windows_entering_scene(p,proof,original),"no guest role denied");proof.guest=true;
   c.records[0].model++;check(!windows_entering_scene(p,proof,original),"wrong model denied");c.records[0]=original;
   c.region.omitted=1;check(!windows_entering_scene(p,proof,original),"omitted host record denied");c.region.omitted=0;
   c.region.host=999;check(!windows_entering_scene(p,proof,original),"wrong host denied");c.region.host=9;
   proof.proven.push_back(original);check(!windows_entering_scene(p,proof,original),"already placed is not missing");
 }
 #endif
 std::printf("Windows LLV3 gate: %d/%d cases PASS\n",pass,cases);return pass==cases?0:1;
}
'''
with tempfile.TemporaryDirectory() as name:
    cpp=Path(name)/'actual.cpp';exe=cpp.with_suffix('.exe')
    cpp.write_text(common+guard+('#define HAS_EXACT_SCENE\n' if 'windows_entering_scene' in guard else '')+stub+pre+'\n'+startup+final+body+readmit+tail)
    compiler=os.environ.get('CXX','c++')
    inc=root/'game-adapters/liberty-pro-max'
    if Path(compiler).stem.lower()=='cl':
        subprocess.run([compiler,'/nologo','/std:c++20','/EHsc','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN',
                        '/I'+str(inc),'/Fe:'+str(exe),'/Fo:'+str(cpp.with_suffix('.obj')),str(cpp),'ws2_32.lib'],check=True,cwd=name)
    else:
        subprocess.run([compiler,'-std=c++20','-Wall','-Wextra','-Werror','-Wno-unused-variable',
                        '-isystem',str(inc),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True,env={**os.environ,"LLMP_SYNC_TAKE_HOST_CARS":"1"})
