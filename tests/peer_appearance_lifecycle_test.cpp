// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <map>
using namespace llmp_native;
int main(){
 const auto now=Clock::time_point{}+std::chrono::seconds(10);
 Pose pos{10,20,3,4};WorldEntity e{};e.id=e.owner=22;e.kind=WorldPlayer;e.op=WorldSpawn;e.model=101;e.x=10;e.y=20;e.z=3;e.seen=now;
 assert(remote_avatar_source_fresh(pos,e,22,now,now));
 assert(remote_avatar_replace_safe(pos,e,22,now,now,true,true,true,pos,pos,now));
 assert(!remote_avatar_replace_safe(pos,e,22,now,now,true,false,true,pos,pos,now));
 assert(!remote_avatar_replace_safe(pos,e,22,now,now,true,true,false,pos,pos,now));
 auto away=pos;away.x+=6.1f;assert(!remote_avatar_replace_safe(pos,e,22,now,now,true,true,true,away,pos,now));
 auto seated=pos;seated.car=1;seated.owner=22;seated.seat=1;assert(remote_avatar_source_fresh(seated,e,22,now,now));assert(!remote_avatar_replace_safe(seated,e,22,now,now,true,true,true,pos,pos,now));
 for(uint16_t inactive:{uint16_t(16),uint16_t(64),uint16_t(128),world_participation_unavailable,world_player_motion_stale}){e.state=inactive;assert(!remote_avatar_replace_safe(pos,e,22,now,now,true,true,true,pos,pos,now));}e.state=0;
 assert(!remote_avatar_source_fresh(pos,e,23,now,now));assert(!remote_avatar_source_fresh(pos,e,22,now,now+std::chrono::milliseconds(601)));
 assert(!remote_avatar_source_fresh(pos,e,22,now+std::chrono::milliseconds(1),now));e.x=17;assert(!remote_avatar_source_fresh(pos,e,22,now,now));e.x=10;
 // The pinned protagonist slot model may never reach Mac's ordinary
 // CREATE_CHAR. Explicit other advertisements are preserved unchanged;
 // fallback selection checks only known ordinary models.
 assert(model_hash("player")==protagonist_player_model);
 const auto stock=model_hash("m_y_multiplayer"),civilian=model_hash("m_y_street_01"),punk=model_hash("m_y_streetpunk_02");assert(stock==0x879495E2u);
 unsigned validated=0;
 assert(mac_ordinary_avatar_model(0,[&](uint32_t){++validated;return true;})==0&&!validated);
 assert(mac_ordinary_avatar_model(101,[&](uint32_t){++validated;return false;})==101&&!validated);
 assert(mac_ordinary_avatar_model(protagonist_player_model,[&](uint32_t h){++validated;assert(h!=protagonist_player_model);return true;})==stock&&validated==1);
 validated=0;assert(mac_ordinary_avatar_model(protagonist_player_model,[&](uint32_t h){++validated;return h==civilian;})==civilian&&validated==2);
 validated=0;assert(mac_ordinary_avatar_model(protagonist_player_model,[&](uint32_t h){++validated;return h==punk;})==punk&&validated==3);
 validated=0;assert(!mac_ordinary_avatar_model(protagonist_player_model,[&](uint32_t){++validated;return false;})&&validated==4);
 RemoteAvatarScreenProbe screen;assert(!screen.due(now));screen.allocated(now);
 assert(!screen.due(now+std::chrono::milliseconds(499))&&screen.due(now+std::chrono::milliseconds(500)));
 assert(!screen.due(now+std::chrono::seconds(1))&&screen.due(now+std::chrono::milliseconds(2500)));
 assert(!screen.due(now)&&screen.due(now+std::chrono::milliseconds(4500))&&!screen.due(now+std::chrono::seconds(60)));
 screen.allocated(now+std::chrono::seconds(61));assert(screen.due(now+std::chrono::milliseconds(61500)));
 RemoteAvatarModels models;std::vector<uint32_t> requested,released;
 auto request=[&](uint32_t h){requested.push_back(h);};auto release=[&](uint32_t h){released.push_back(h);};
 assert(models.begin(11,11,7,release));assert(models.need(0,101,request)&&models.need(1,101,request)&&models.need(2,202,request));models.finish(release);
 assert((requested==std::vector<uint32_t>{101,202})&&released.empty());
 models.begin(11,11,7,release);models.need(0,101,request);models.need(1,202,request);models.finish(release);assert(released.empty());
 models.begin(11,11,7,release);models.need(1,202,request);models.finish(release);assert((released==std::vector<uint32_t>{101}));
 models.begin(11,11,8,release);assert((released==std::vector<uint32_t>{101,202}));
 assert(models.request_allowed(1,22,303,now));models.need(1,303,request);assert(models.may_attempt(1,22,303,now));models.done(1);models.finish(release);assert(released.back()==303);
 models.begin(11,11,8,release);assert(!models.request_allowed(1,22,303,now+std::chrono::milliseconds(999)));assert(!models.request_allowed(1,22,404,now+std::chrono::milliseconds(999)));models.finish(release);
 models.begin(11,11,8,release);assert(models.request_allowed(1,22,303,now+std::chrono::seconds(1)));models.need(1,303,request);models.finish(release);
 models.begin(11,11,8,release);assert(models.request_allowed(1,22,303,now+std::chrono::seconds(2)));models.need(1,303,request);models.finish(release);
 models.begin(11,11,8,release);assert(!models.request_allowed(1,22,303,now+std::chrono::seconds(6)));models.finish(release);assert(released.back()==303);
 models.begin(11,11,8,release);assert(models.request_allowed(1,22,303,now+std::chrono::seconds(7)));models.need(1,303,request);models.finish(release);
 assert(!models.begin(0,0,0,release)&&released.back()==303);const auto n=released.size();models.finish(release);models.begin(0,0,0,release);assert(released.size()==n);
 // New CreateChar allocation must be a unique, actual local non-human ped
 // with checked model and position. Never retire old until candidate passes.
 struct Entity{uint32_t model;bool human=false,foot=true;Pose p;};
 std::map<uint32_t,Entity> live{{1,{101,true,true,pos}},{2,{100,false,true,pos}},{3,{101,false,true,pos}},{4,{101,true,true,pos}},{5,{101,false,false,pos}},{6,{99,false,true,pos}},{7,{101,false,true,away}},{8,{101,false,true,pos}}};
 auto candidate=[&](uint32_t h){return remote_avatar_candidate(h,1,101,pos,[&](uint32_t q){return live.count(q)!=0;},[&](uint32_t q){return live.at(q).model;},[](uint32_t q){return q==2||q==3;},[&](uint32_t q){return live.at(q).human;},[&](uint32_t q){return live.at(q).foot;},[&](uint32_t q){return live.at(q).p;});};
 unsigned retire=0,discard=0;bool old_ready=false;
 auto remove_old=[&]{++retire;if(old_ready)live.erase(2);return old_ready;};auto remove_new=[&](uint32_t q){++discard;live.erase(q);};
 for(uint32_t invalid:{0u,1u,2u,3u,4u,5u,6u,7u,9u})assert(!create_remote_avatar(true,[&]{return invalid;},candidate,remove_old,remove_new));
 assert(retire==0&&discard==0&&live.count(2));
 assert(!create_remote_avatar(true,[]{return 8;},candidate,remove_old,remove_new));assert(retire==1&&discard==1&&live.count(2)&&!live.count(8));
 live.emplace(8,Entity{101,false,true,pos});old_ready=true;
 assert(create_remote_avatar(true,[]{return 8;},candidate,remove_old,remove_new)==8);assert(retire==2&&discard==1&&!live.count(2)&&live.count(8));
}
