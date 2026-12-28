// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <iostream>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){
 const auto now=Clock::now();const EntityPoolLayout ped{1,2,3,4,0x100},car{10,20,30,4,0x200};
 HostIdentityRow foot{11,101,0x12345,0,WorldPed,255},seat{11,100,0x12345,33,WorldPed,1},carRow{12,100,0x23456,0,WorldVehicle,255};
 HostIdentityProjection cut{7,9,1,1,{foot,carRow}};
 NativeIdentityAudit witness;std::vector<uint8_t> order;bool missing=false,changed=false,foreign=false;auto read=[&](const HostIdentityRow& row)->std::optional<NativeIdentityProof>{
  order.push_back(row.kind);if(row.kind==WorldPed&&missing)return {};if(row.kind==WorldVehicle)return NativeIdentityProof{0x101,row.model,car,WorldVehicle};return NativeIdentityProof{changed?0x202u:0x101u,row.model,foreign?car:ped,WorldPed};};
 auto v=witness.frame(cut,now,read);assert(v.current==2&&!v.rekeyed&&order.front()==WorldVehicle);
 cut.commit=2;cut.rows={seat,carRow};v=witness.frame(cut,now+10ms,read);assert(v.current==2&&v.rekeyed==1);
 cut.commit=3;foot.projection=102;carRow.projection=200;cut.rows={foot,carRow};v=witness.frame(cut,now+20ms,read);assert(v.current==2&&v.rekeyed==2);
 cut.commit=4;v=witness.frame(cut,now+30ms,read);assert(v.current==2&&!v.rekeyed);
 changed=true;cut.commit=5;v=witness.frame(cut,now+40ms,read);assert(v.current==1&&v.blocked==1);changed=false;v=witness.frame(cut,now+50ms,read);assert(v.current==1&&v.blocked==1); // no silent respawn or reacquire
 auto duplicate=foot;duplicate.token=99;duplicate.projection=999;cut.commit=6;cut.rows.push_back(duplicate);v=witness.frame(cut,now+60ms,read);assert(v.current==1&&v.unwitnessed==1&&v.blocked==1); // same raw allocation reserved by lost token
 cut.epoch=2;cut.commit=1;cut.rows={foot,carRow};v=witness.frame(cut,now+70ms,read);assert(v.current==2); // independent fresh witness, new scope
 foreign=true;cut.commit=2;v=witness.frame(cut,now+80ms,read);assert(v.current==1&&v.blocked==1);foreign=false;
 cut.epoch=3;cut.commit=1;v=witness.frame(cut,now+90ms,read);assert(v.current==2);missing=true;cut.commit=2;v=witness.frame(cut,now+100ms,read);assert(v.current==1&&v.blocked==1);missing=false;v=witness.frame(cut,now+110ms,read);assert(v.current==1&&v.blocked==1);
 cut.epoch=4;cut.commit=1;v=witness.frame(cut,now+120ms,read);assert(v.current==2);v=witness.frame(std::nullopt,now+130ms,read);assert(!v.scoped);v=witness.frame(cut,now+140ms,read);assert(v.current==2); // short incomplete cut does not credit a sample or destroy the witness
 v=witness.frame(std::nullopt,now+400ms,read);assert(!v.scoped);v=witness.frame(cut,now+401ms,read);assert(!v.current&&v.blocked==2);
 cut.epoch=5;v=witness.frame(cut,now+150ms,read);assert(v.current==2);cut.commit=2;v=witness.frame(cut,now+401ms,read);assert(!v.current&&v.blocked==2); // missed frames are not fresh continuity
 cut.epoch=6;cut.commit=1;v=witness.frame(cut,now+410ms,read);assert(v.current==2);cut.commit=2;cut.rows={carRow};v=witness.frame(cut,now+420ms,read);assert(v.current==1);cut.commit=3;cut.rows={foot,carRow};v=witness.frame(cut,now+430ms,read);assert(v.current==1&&v.blocked==1);
 cut.epoch=7;cut.commit=1;v=witness.frame(cut,now+440ms,read);assert(v.current==2);cut.commit=2;cut.rows.push_back(foot);v=witness.frame(cut,now+450ms,read);assert(!v.scoped); // malformed duplicate token
 // Actual entry point: only the explicit QA flag issues a sidecar poll/read.
 struct MockClient{std::optional<HostIdentityProjection> current;int polls=0,reads=0;void poll_host_identity(Clock::time_point){++polls;}std::optional<HostIdentityProjection> host_identity_projection(Clock::time_point){++reads;return current;}} client;
 NativeIdentityAudit entry;cut.epoch=8;cut.commit=1;cut.rows={foot,carRow};client.current=cut;
 auto obs=[&](const std::optional<HostIdentityProjection>& c,const HostIdentityRow& row){assert(c);return read(row);};
 unsetenv("LLMP_TEST_NATIVE_IDENTITY_AUDIT");v=native_identity_audit_frame(entry,client,true,now+500ms,obs);assert(!v.scoped&&!client.polls&&!client.reads);
 setenv("LLMP_TEST_NATIVE_IDENTITY_AUDIT","0",1);v=native_identity_audit_frame(entry,client,true,now+501ms,obs);assert(!v.scoped&&!client.polls&&!client.reads);
 setenv("LLMP_TEST_NATIVE_IDENTITY_AUDIT","1",1);v=native_identity_audit_frame(entry,client,false,now+502ms,obs);assert(!v.scoped&&!client.polls&&!client.reads);
 v=native_identity_audit_frame(entry,client,true,now+503ms,obs);assert(v.current==2&&client.polls==1&&client.reads==1);
 client.current->commit=2;client.current->rows={seat,carRow};v=native_identity_audit_frame(entry,client,true,now+504ms,obs);assert(v.current==2&&v.rekeyed==1);
 unsetenv("LLMP_TEST_NATIVE_IDENTITY_AUDIT");v=native_identity_audit_frame(entry,client,true,now+505ms,obs);assert(!v.scoped&&client.polls==2&&client.reads==2);
 setenv("LLMP_TEST_NATIVE_IDENTITY_AUDIT","1",1);v=native_identity_audit_frame(entry,client,true,now+506ms,obs);assert(!v.current&&v.blocked==2);unsetenv("LLMP_TEST_NATIVE_IDENTITY_AUDIT");
 NativeIdentityAudit ambiguous;cut.epoch=9;cut.rows={foot,carRow,duplicate};v=ambiguous.frame(cut,now+507ms,read);assert(v.current==1&&v.unwitnessed==2);
 NativeIdentityAudit conflicting;cut.epoch=10;cut.rows={foot,carRow};v=conflicting.frame(cut,now+508ms,read);assert(v.current==2);cut.rows={seat,carRow};v=conflicting.frame(cut,now+509ms,read);assert(!v.scoped); // same commit changed
 NativeVehiclePoolAudit poolAudit;EntityPoolCut before{};before.failure=PoolFailure::None;before.pool=car.pool;before.objects=car.objects;before.flags=car.flags;before.count=car.count;before.entry=car.entry;
 auto after=before;after.handles={0x101};after.used=1;NativeIdentityProof local{0x101,carRow.model,car,WorldVehicle};
 using P=NativeVehiclePoolAudit::Result;assert(poolAudit.frame(true,before,std::nullopt,now+600ms)==P::PoolOnly);
 assert(poolAudit.frame(true,after,local,now+610ms)==P::NewLocalGeneration);assert(poolAudit.frame(true,after,local,now+620ms)==P::ExistingLocalCar);
 assert(poolAudit.frame(false,after,local,now+630ms)==P::Unavailable);assert(poolAudit.frame(true,after,local,now+640ms)==P::ExistingLocalCar);
 assert(poolAudit.frame(true,after,local,now+900ms)==P::ExistingLocalCar);local.pool=ped;assert(poolAudit.frame(true,after,local,now+910ms)==P::PoolOnly);
 std::cout<<"Native identity/pool audit: actual entry off/on, passive local generation, exact rekey, vehicle-first, two kinds sharing raw values independently, foreign/recycled/duplicate/gap/epoch/withdrawal PASS; no native writes\n";
}
