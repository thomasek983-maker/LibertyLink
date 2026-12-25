#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// LLC1 social state: in-memory, bounded, no implicit joins or external I/O.
#include "llmp_chat.h"
namespace llmp_social {
using llmp_chat::Clock; using llmp_chat::get; using llmp_chat::put;
using namespace std::chrono;
enum class State {Sent,Pending,Responding,Accepted,Declined,Expired,Rejected,Unknown};
struct Invite {uint64_t other=0;uint32_t id=0;uint8_t activity=0;bool incoming=false;State state=State::Sent;Clock::time_point deadline{},retain{};};
struct Stats {uint64_t subject=0;uint32_t nonce=0;std::array<uint32_t,8> counts{};bool ready=false,found=false;Clock::time_point deadline{};};
inline bool terminal(State s){return s!=State::Sent&&s!=State::Pending&&s!=State::Responding;}
inline std::vector<uint8_t> packet(uint8_t type,uint64_t own,uint32_t seq,uint32_t id,uint64_t other,uint8_t activity=0){
 if(!own||!seq||!id||(type!=8&&type!=10&&type!=12))return {};
 std::vector<uint8_t> out(type==12?36:40);std::memcpy(out.data(),"LLC1",4);out[4]=1;out[5]=type;out[6]=1;
 put(out.data()+8,8,own);put(out.data()+16,4,seq);put(out.data()+20,2,out.size()-24);
 if(type==12){put(out.data()+24,8,other);put(out.data()+32,4,id);}else{put(out.data()+24,4,id);put(out.data()+28,8,other);out[36]=activity;if(type==8)put(out.data()+38,2,30);}return out;
}
class Session {
 uint64_t own_=0; uint32_t seq_=0,serial_=0; Clock::time_point sent_{}; std::deque<Invite> invites_; Stats stats_;
 uint32_t increment(uint32_t& v){if(!++v)++v;return v;}
 bool may_send(Clock::time_point now)const{return own_&&(sent_==Clock::time_point{}||now-sent_>=milliseconds(500));}
 void finish(Invite& inv,State state,Clock::time_point now){inv.state=state;inv.retain=now+minutes(2);}
 public:
 void reset(){*this=Session{};}
 void observe(uint64_t own){if(own!=own_){reset();own_=own;serial_=uint32_t(own^(own>>32));}}
 void expire(Clock::time_point now){for(auto& i:invites_)if(!terminal(i.state)&&now>=i.deadline)finish(i,i.state==State::Pending?State::Expired:State::Unknown,now);invites_.erase(std::remove_if(invites_.begin(),invites_.end(),[&](auto& i){return terminal(i.state)&&now>=i.retain;}),invites_.end());if(stats_.subject&&!stats_.ready&&now>stats_.deadline)stats_={};}
 const std::deque<Invite>& invites()const{return invites_;}const Stats& stats()const{return stats_;}
 std::vector<uint8_t> invite(uint64_t other,uint8_t activity,Clock::time_point now){
  expire(now);if(!may_send(now)||!other||other==own_||activity<1||activity>3||invites_.size()>=32)return {};
  for(const auto& i:invites_)if(i.other==other&&!i.incoming&&!terminal(i.state))return {};
  // The opposite half of the 32-bit id space for the reverse direction
  // eliminates collisions between two compliant clients even if simultaneous.
  uint32_t id=0;for(int tries=0;tries<64;++tries){id=(increment(serial_)&0x7fffffffu)|(own_>other?0x80000000u:0);if(!id)continue;bool used=false;for(auto& i:invites_)if(i.id==id)used=true;if(!used)break;id=0;}
  if(!id)return {};sent_=now;invites_.push_back({other,id,activity,false,State::Sent,now+seconds(30),{}});return packet(8,own_,increment(seq_),id,other,activity);
 }
 std::vector<uint8_t> respond(uint64_t other,uint32_t id,uint8_t decision,Clock::time_point now){expire(now);if(!may_send(now)||(decision!=1&&decision!=2))return {};for(auto& i:invites_)if(i.incoming&&i.other==other&&i.id==id&&i.state==State::Pending){sent_=now;i.state=State::Responding;return packet(10,own_,increment(seq_),id,other,decision);}return {};}
 std::vector<uint8_t> query(uint64_t other,Clock::time_point now){if(!may_send(now)||!other)return {};sent_=now;stats_={};stats_.subject=other;stats_.nonce=increment(serial_);stats_.deadline=now+seconds(3);return packet(12,own_,increment(seq_),stats_.nonce,other);}
 bool accept(const uint8_t* b,size_t n,Clock::time_point now){
  if(!own_||!b||n<24||std::memcmp(b,"LLC1",4)||b[4]!=1||b[6]!=1||b[7]||b[22]||b[23]||get(b+20,2)!=n-24)return false;
  uint64_t subject=get(b+8,8);uint32_t sequence=uint32_t(get(b+16,4));if(!subject||!sequence)return false;expire(now);
  if(b[5]==13){if(n!=60||b[24]>1||b[25]||b[26]||b[27]||stats_.ready||subject!=stats_.subject||sequence!=stats_.nonce)return false;std::array<uint32_t,8> c{};for(size_t i=0;i<c.size();++i){c[i]=uint32_t(get(b+28+i*4,4));if(b[24]&&c[i])return false;}stats_.counts=c;stats_.ready=true;stats_.found=b[24]==0;return true;}
  if(n!=40)return false;uint32_t id=uint32_t(get(b+24,4));uint64_t other=get(b+28,8);uint16_t ttl=uint16_t(get(b+38,2));if(id!=sequence||!id||!other||ttl>120)return false;
  if(b[5]==9){if(other!=own_||subject==own_||b[36]<1||b[36]>3||b[37]||!ttl)return false;for(auto& i:invites_)if(i.incoming&&i.other==subject&&i.id==id)return i.activity==b[36];if(invites_.size()>=32)return false;invites_.push_back({subject,id,b[36],true,State::Pending,now+seconds(ttl),{}});return true;}
  if(b[5]!=11||subject!=own_||other==own_||b[36]>12||b[37]>3)return false;
  // Wire has no invite direction. Never route an ambiguous ACK by guessing,
  // including when one of the matching records is already a tombstone.
  Invite* chosen=nullptr;for(auto& i:invites_)if(i.other==other&&i.id==id){if(chosen)return false;chosen=&i;}if(!chosen||terminal(chosen->state)||(b[37]&&b[37]!=chosen->activity))return false;
  if(!b[36]){if(chosen->incoming||!ttl)return false;chosen->state=State::Pending;chosen->deadline=std::min(chosen->deadline,now+seconds(ttl));return true;}
  const State st=b[36]==1?State::Accepted:b[36]==2?State::Declined:b[36]==3?State::Expired:b[36]==9?State::Unknown:State::Rejected;
  finish(*chosen,st,now);return true;
 }
};
}
