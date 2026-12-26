#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
using llmp_social::State;
static void safety(){
 auto now=Clock::now();llmp_social::Session a,b;a.observe(100);b.observe(200);
 auto out=a.invite(200,1,now),reverse=b.invite(100,1,now);assert(out.size()==40&&reverse.size()==40);
 auto id=uint32_t(llmp_chat::get(out.data()+24,4));assert(id&&!(id&0x80000000u));assert(llmp_chat::get(reverse.data()+24,4)&0x80000000u);
 auto relay=out;relay[5]=9;llmp_chat::put(relay.data()+8,8,200);llmp_chat::put(relay.data()+16,4,id);llmp_chat::put(relay.data()+28,8,100);assert(a.accept(relay.data(),relay.size(),now));
 auto ack=out;ack[5]=11;llmp_chat::put(ack.data()+16,4,id);ack[36]=1;ack[37]=1;ack[38]=ack[39]=0;
 assert(!a.accept(ack.data(),ack.size(),now));assert(a.invites()[0].state==State::Sent&&a.invites()[1].state==State::Pending);
 auto bogus=relay;bogus[22]=1;assert(!a.accept(bogus.data(),bogus.size(),now));
 a.expire(now+std::chrono::seconds(31));assert(a.invites()[0].state==State::Unknown&&a.invites()[1].state==State::Expired);
 a.observe(300);assert(a.invites().empty()&&!a.stats().ready);
}
static void loopback(unsigned port){
 Client a,b;Menu menu;menu.init("127.0.0.1",port,true,DiscoveryScope::LoopbackOnly);menu.join_configured(a);Pose p{100,100,10,0},q{103,100,10,90};std::vector<std::string>rendered;
 auto frame=[&](int key=0){auto now=Clock::now();a.tick(p,now,"127.0.0.1",port);b.tick(q,now,"127.0.0.1",port);rendered.clear();menu.frame(a,now,[&](int vk){return vk==key;},[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){rendered.push_back(value);});std::this_thread::sleep_for(std::chrono::milliseconds(20));};
 auto until=[&](auto predicate){auto end=Clock::now()+std::chrono::seconds(4);while(Clock::now()<end){frame();if(predicate())return true;}return false;};
 assert(until([&]{auto n=Clock::now();return a.chat_ready(n)&&b.chat_ready(n)&&a.social_live_peer(b.identity(),n)&&b.social_live_peer(a.identity(),n);}));
 frame(0x79);frame(0x27);frame(0x28);frame(0x28);frame(0x28);frame(0x0d);frame();assert(std::find(rendered.begin(),rendered.end(),"SOCIAL")!=rendered.end());
 frame(0x0d);assert(until([&]{return a.social().stats().ready;}));assert(a.social().stats().found&&a.social().stats().subject==a.identity());
 assert(until([&]{return a.social_invite(b.identity(),2,Clock::now());}));
 assert(until([&]{return !b.social().invites().empty()&&a.social().invites().front().state==State::Pending;}));
 auto inv=b.social().invites().front();assert(inv.incoming&&inv.activity==2&&inv.other==a.identity()&&inv.state==State::Pending);
 assert(b.social_respond(inv.other,inv.id,1,Clock::now()));assert(until([&]{return a.social().invites().front().state==State::Accepted&&b.social().invites().front().state==State::Accepted;}));
 assert(until([&]{return b.social_stats(Clock::now());}));assert(until([&]{return b.social().stats().ready;}));assert(b.social().stats().counts[4]>=1&&b.social().stats().counts[5]>=1);
 a.disconnect();assert(a.social().invites().empty()&&!a.social().stats().ready);std::puts("LLC1 real native clients: F10 stats, invite, explicit accepted ACK both ways, confirmed counters, reset passed");
}
int main(int argc,char** argv){safety();if(argc==2)loopback(unsigned(std::strtoul(argv[1],nullptr,10)));}
