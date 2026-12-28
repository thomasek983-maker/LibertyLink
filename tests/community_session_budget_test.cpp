// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_session_budget.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace llct1;using namespace std::chrono_literals;using V=SessionBudget::Verdict;
int main(){
  const auto t=SessionBudget::Clock::now();
  SessionBudget b;assert(!b.active()&&!b.expired(t+1h)&&b.check(99999,0,0,t)==V::Send);
  b.sending(0,0,0,t);
  assert(b.check(0,0,0,t+1490ms)==V::Send&&!b.expired(t+1490ms));
  for(auto late:{1500ms,1510ms,1990ms,2010ms,8000ms})assert(b.expired(t+late)&&b.check(0,0,0,t+late)==V::Expired);
  assert(b.expired(t-1ms)); // clock rollback fails closed
  // Reply time is not an input at all: only another approved send renews.
  b.sending(0,0,0,t+1490ms);assert(!b.expired(t+2980ms)&&b.expired(t+2990ms));
  // Cumulative movement, replayed through the server's own rule (90 m/s, 15 m).
  SessionBudget c;float x=0,server=15;auto now=t,last=t;c.sending(0,0,0,now);unsigned moved=0;
  for(int i=0;i<400;++i){
    now+=120ms;const float step=i%7==0?19.f:10.5f;
    if(c.check(x+step,0,0,now)!=V::Send){++moved;continue;}
    const float room=90*std::chrono::duration<float>(now-last).count()+server;
    assert(step<=room);server=std::min(15.f,room-step);x+=step;c.sending(x,0,0,now);last=now;
  }
  assert(moved>0);
  SessionBudget j;j.sending(0,0,0,t);assert(j.check(18.9f,0,0,t+100ms)==V::Send&&j.check(19.2f,0,0,t+100ms)==V::Moved);
  static_assert(SessionBudget::Hold+110ms<SessionBudget::ServerFreshness&&SessionBudget::MaxSlack<15.f);
  std::puts("Community session budget: 1.49/1.51/1.99/2.01/8 s, late reply and cumulative movement passed");
}
