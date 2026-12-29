// SPDX-License-Identifier: GPL-3.0-only
// Private paired tests only: read reviewed experiment switches from a small
// text file, because a game started through Steam does not inherit a console
// environment. Absent file = every experiment stays off, as shipped.
#pragma once
#include <array>
#include <istream>
#include <string>
#include <string_view>
#include <utility>

namespace llmp_native {
// Observation/visual experiments only. No story result, combat, save,
// Community, address, token or guard switch can be set from this file.
inline constexpr std::array<std::string_view,11> qa_switches{
 "LLMP_SYNC_ENVIRONMENT","LLMP_SYNC_WEATHER_TEST","LLMP_SYNC_HOST_WORLD","LLMP_SYNC_AMBIENT_PEDS","LLMP_SYNC_AMBIENT_VEHICLES",
 "LLMP_SYNC_MOVING_TRAFFIC","LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST","LLMP_SYNC_THIN_GUEST_POPULATION","LLMP_SYNC_TAKE_HOST_CARS","LLMP_WINDOWS_REPLICA_MODE","LLMP_UPSTREAM_PLAYERS"};
inline bool qa_switch_allowed(std::string_view name,std::string_view value){
 for(auto known:qa_switches)if(name==known)
  return name=="LLMP_WINDOWS_REPLICA_MODE"?value=="safe"||value=="player-tasks"||value=="full":value=="1";
 return false;
}
// All or nothing: one bad line rejects the file, so a typing mistake can not
// leave the two players with silently different experiments.
template<class Set>
int load_qa_switches(std::istream& in,Set set){
 std::array<std::pair<std::string,std::string>,qa_switches.size()> pending;
 size_t count=0,lines=0;std::string line;
 while(std::getline(in,line)){
  if(!line.empty()&&line.back()=='\r')line.pop_back();
  if(++lines>32||line.size()>96)return -1;
  if(line.empty()||line.front()=='#')continue;
  const auto split=line.find('=');
  if(split==std::string::npos||count==pending.size())return -1;
  auto name=line.substr(0,split),value=line.substr(split+1);
  if(!qa_switch_allowed(name,value))return -1;
  for(size_t i=0;i<count;++i)if(pending[i].first==name)return -1;
  pending[count++]={std::move(name),std::move(value)};
 }
 if(in.bad())return -1;
 for(size_t i=0;i<count;++i)set(pending[i].first,pending[i].second);
 return int(count);
}
}
