#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){const auto now=Clock::now();assert(next_environment_nonce(0)==1&&next_environment_nonce(65535)==1);auto b=environment_sample(7,3,9,true,21,30,3);std::memcpy(b.data(),"LLS4DN01",8);b[28]=0x03;b[29]=0xe8;b[30]=0xff;b[31]=0xff;EnvironmentState value{},latest{};std::chrono::milliseconds age{};HostStoryState host{7,3,false,now};
 assert(!parse_verified_host_environment(b.data(),b.size(),1,now-10ms,now,value,age));assert(!parse_verified_host_environment(b.data(),b.size(),65535,now+1ms,now,value,age));assert(!parse_verified_host_environment(b.data(),b.size(),65535,now-1500ms,now,value,age));
 assert(parse_verified_host_environment(b.data(),b.size(),65535,now-100ms,now,value,age)&&value.present&&age==1101ms);assert(accept_host_environment(latest,value,host,now,age)&&latest.seen==now-1101ms);assert(!accept_host_environment(latest,value,host,now+200ms,age));
 EnvironmentFollower f;assert(!f.sample_due(true,latest,now+400ms));assert(f.sample_due(true,latest,now));
 assert(parse_verified_host_environment(b.data(),b.size(),65535,now-500ms,now,value,age)&&!value.present);assert(accept_host_environment(latest,value,host,now,age)&&!latest.present);
 b[24]=0;b[25]=b[26]=b[27]=0;assert(!parse_verified_host_environment(b.data(),b.size(),65535,now-10ms,now,value,age));b[28]=b[29]=0;assert(parse_verified_host_environment(b.data(),b.size(),65535,now-10ms,now,value,age)&&!value.present);host.active=true;assert(!accept_host_environment(latest,value,host,now,age));host.active=false;host.epoch++;assert(!accept_host_environment(latest,value,host,now,age));std::puts("verified environment source age, conservative RTT, nonce wrap/mismatch, replay and epoch guards PASS");}
