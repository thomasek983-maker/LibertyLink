#include "../game-adapters/liberty-pro-max/llmp_trainer_policy.h"
#include <cassert>
#include <string_view>
#include <vector>
using namespace llmp_native;
int main(){
 std::vector<uint32_t> looked_up;unsigned read_calls=0;
 auto lookup=[&](uint32_t h){looked_up.push_back(h);return true;};
 auto read=[&]{++read_calls;return LocalAvatarSample{true,true,true,true};};
 auto ready=audit_local_avatar(lookup,read);assert(ready.read_sample&&read_calls==1&&ready.swap_registered&&!ready.mutation_allowed());
 assert(std::string_view(ready.message(false)).find("safe restore unproved")!=std::string_view::npos);
 looked_up.clear();read_calls=0;
 auto unavailable=audit_local_avatar([&](uint32_t h){looked_up.push_back(h);return h!=local_avatar_swap_hash;},read);
 assert(!unavailable.swap_registered&&!unavailable.read_sample&&!read_calls&&!unavailable.mutation_allowed());
 auto missing_stream=audit_local_avatar([](uint32_t h){return h!=0x502B5185u;},read);assert(!missing_stream.streaming_registered&&!missing_stream.read_sample&&!read_calls);
 auto missing_ownership=audit_local_avatar([](uint32_t h){return h!=0x511454A9u;},read);assert(!missing_ownership.ownership_registered&&!missing_ownership.read_sample&&!read_calls);
 auto missing_loadout=audit_local_avatar([](uint32_t h){return h!=0x1C623537u;},read);assert(!missing_loadout.loadout_registered&&!missing_loadout.read_sample&&!read_calls);
 for(auto sample:{LocalAvatarSample{false,true,true,true},LocalAvatarSample{true,false,true,true},LocalAvatarSample{true,true,false,false},LocalAvatarSample{true,true,true,false}}){auto result=audit_local_avatar(lookup,[&]{return sample;});assert(result.read_sample&&!result.mutation_allowed());}
}
