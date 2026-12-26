// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;
using Query=std::array<uint8_t,24>;
using Bytes=std::vector<uint8_t>;
#ifdef _WIN32
using AddrLen=int;
#else
using AddrLen=socklen_t;
#endif
static Bytes reply(const Query& q,unsigned port,unsigned players,std::string_view name={},bool named=false){
 Bytes b(32);std::memcpy(b.data(),named?"LLN3NAMR":"LLN3HERE",8);
 std::copy(q.begin()+8,q.end(),b.begin()+8);
 b[24]=127;b[27]=1;b[28]=uint8_t(port>>8);b[29]=uint8_t(port);b[30]=uint8_t(players);b[31]=4;
 if(named){b.push_back(uint8_t(name.size()));b.insert(b.end(),name.begin(),name.end());}
 return b;
}
static void wire(){
 Query old{},named{};std::memcpy(old.data(),"LLN3FIND",8);std::memcpy(named.data(),"LLN3NAME",8);
 std::fill(old.begin()+8,old.end(),0x55);std::fill(named.begin()+8,named.end(),0x77);
 Endpoint e;
 auto good=reply(named,37990,2,"North Liberty 2",true);
 assert(parse_named_discovery(good.data(),good.size(),named,0x7f000001u,9,e));
 assert(e.name=="North Liberty 2"&&e.ip=="127.0.0.1"&&e.port==37990&&e.count==2&&e.ping==9);
 assert(!parse_discovery(good.data(),good.size(),old,0x7f000001u,9,e));
 auto legacy=reply(old,37990,1);
 assert(parse_discovery(legacy.data(),legacy.size(),old,0x7f000001u,3,e)&&e.name.empty()&&e.count==1);
 assert(!parse_named_discovery(good.data(),good.size(),old,0x7f000001u,9,e));
 assert(!parse_named_discovery(good.data(),good.size(),named,0x08080808u,9,e));
 assert(!parse_named_discovery(good.data(),good.size(),named,0xc0a80001u,9,e));
 assert(!parse_named_discovery(good.data(),good.size(),named,0x7f000001u,-1,e));
 for(const std::string& bad:std::vector<std::string>{""," a","a ","-a","a_","https://a","a@example","a.b","a/b","<x>","a\nb",std::string("a\0b",3),"\xc3\xa9",std::string(33,'Z')}){
  auto b=reply(named,37990,2,bad,true);assert(!valid_lan_name(bad)&&!parse_named_discovery(b.data(),b.size(),named,0x7f000001u,9,e));
 }
 for(const std::string& value:std::vector<std::string>{"A","North Liberty 2","A-1_B",std::string(32,'W')}){
  auto b=reply(named,37990,2,value,true);assert(valid_lan_name(value)&&parse_named_discovery(b.data(),b.size(),named,0x7f000001u,9,e)&&e.name==value);
 }
 for(unsigned mode=0;mode<9;++mode){
  auto b=good;
  switch(mode){case 0:b[8]^=1;break;case 1:b[0]^=1;break;case 2:++b[32];break;case 3:++b[31];break;case 4:b[30]=5;break;case 5:b[24]=8;break;case 6:b[28]=0;b[29]=22;break;case 7:b.resize(33);break;case 8:b.push_back('X');break;}
  assert(!parse_named_discovery(b.data(),b.size(),named,0x7f000001u,9,e));
 }
}
static Socket responder(uint32_t ip,unsigned port,bool required=true){
 Socket fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);assert(fd!=invalid);
 sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(ip);address.sin_port=htons(port);
 if(::bind(fd,reinterpret_cast<sockaddr*>(&address),sizeof address)!=0){close_socket(fd);assert(!required);return invalid;}
 assert(nonblocking(fd));return fd;
}
static void send_reply(Socket fd,const sockaddr_in& peer,Bytes b){
 assert(sendto(fd,reinterpret_cast<const char*>(b.data()),int(b.size()),0,reinterpret_cast<const sockaddr*>(&peer),sizeof peer)==static_cast<int>(b.size()));
}
static Query receive_query(Socket fd,Browser& browser,sockaddr_in& peer,std::string_view magic){
 const auto end=Clock::now()+std::chrono::seconds(2);
 while(Clock::now()<end){
  browser.poll(Clock::now());Query q{};AddrLen len=sizeof peer;
  const auto n=recvfrom(fd,reinterpret_cast<char*>(q.data()),int(q.size()),0,reinterpret_cast<sockaddr*>(&peer),&len);
  if(n==int(q.size())&&!std::memcmp(q.data(),magic.data(),8))return q;
  std::this_thread::yield();
 }
 assert(false&&"discovery query did not arrive");return {};
}
static const Endpoint* find(const Browser& browser,unsigned port){
 for(const auto& e:browser.results)if(e.port==port)return &e;
 return nullptr;
}
static void pulse(Browser& browser,unsigned ms){
 const auto end=Clock::now()+std::chrono::milliseconds(ms);
 // The isolated Darwin runner coalesces 2ms sleeps into ~100–130ms.
 // This fixture has many sequential stages within the real 1400ms scan
 // deadline; yield rather than sleep to test the actual receive path
 // without extending or simulating the production clock.
 do{browser.poll(Clock::now());std::this_thread::yield();}while(Clock::now()<end);
}
static void pairing(){
 const auto primary=responder(0x7f000001u,27891),wrong_port=responder(0x7f000001u,0);
 // Linux supports all of 127/8; some Windows setups may not bind 127.0.0.2.
 const auto wrong_ip=responder(0x7f000002u,27891,false);
 if(wrong_ip==invalid)std::cout<<"Alternate loopback address unavailable; wrong-source-port regression retained\n";
 Browser browser;const auto began=Clock::now();
 browser.start({"127.0.0.1",37990},DiscoveryScope::LoopbackOnly);
 sockaddr_in peer{},name_peer{};
 const auto legacy=receive_query(primary,browser,peer,"LLN3FIND");
 send_reply(primary,peer,reply(legacy,37990,1));send_reply(primary,peer,reply(legacy,37991,2));
 send_reply(primary,peer,reply(legacy,37994,3));send_reply(primary,peer,reply(legacy,37995,4));
 // A legacy packet from the wrong discovery source port is not a row.
 send_reply(wrong_port,peer,reply(legacy,38000,1));
 const auto named=receive_query(primary,browser,name_peer,"LLN3NAME");
 assert(Clock::now()-began>=std::chrono::milliseconds(40));
 assert(!std::equal(legacy.begin()+8,legacy.end(),named.begin()+8));
 assert(peer.sin_port==name_peer.sin_port&&peer.sin_addr.s_addr==name_peer.sin_addr.s_addr);
 pulse(browser,15);assert(browser.results.size()==4&&!find(browser,38000));
 assert(find(browser,37990)&&find(browser,37990)->name.empty());
 const int ping=find(browser,37990)->ping;
 send_reply(primary,peer,reply(named,37990,4,"North Liberty 2",true));
 send_reply(primary,peer,reply(named,37990,3,"Changed Name",true));
 send_reply(primary,peer,reply(legacy,37990,4));
 send_reply(wrong_port,peer,reply(named,37991,1,"Wrong Port",true));
 if(wrong_ip!=invalid)send_reply(wrong_ip,peer,reply(named,37991,1,"Wrong Address",true));
 auto invalid_name=reply(named,37994,1,"<Bad>",true);send_reply(primary,peer,invalid_name);
 auto nonce=reply(named,37994,1,"Wrong Nonce",true);nonce[8]^=1;send_reply(primary,peer,nonce);
 auto oversized=reply(named,37994,1,"Wrong Size",true);oversized.resize(512,1);send_reply(primary,peer,oversized);
 send_reply(primary,peer,reply(named,37995,1,std::string(32,'W'),true));
 // A matching title may arrive before its legacy row; named-only results
 // never create a visible row. Flood unmatched titles to test bounded cache.
 // Give the real nonblocking browser a chance to drain between small
 // bursts. UDP send success does not prove delivery, and the Darwin
 // socket receive buffer may drop a synthetic all-at-once 42-packet burst.
 // This still exceeds max_pending_names (24) and checks admission order.
 pulse(browser,15);
 send_reply(primary,peer,reply(named,37992,4,"Late Liberty",true));
 send_reply(primary,peer,reply(named,37993,2,"Named Only",true));
 pulse(browser,15);
 for(unsigned i=0;i<32;++i){
  send_reply(primary,peer,reply(named,38100+i,1,"Pending",true));
  if(i%4==3)pulse(browser,5);
 }
 pulse(browser,40);
 assert(browser.results.size()==4&&!find(browser,37992)&&!find(browser,37993));
 const auto* main=find(browser,37990);assert(main&&main->name=="North Liberty 2"&&main->count==1&&main->ping==ping&&main->ip=="127.0.0.1");
 assert(find(browser,37991)->name.empty()&&find(browser,37994)->name.empty());
 assert(find(browser,37995)->name==std::string(32,'W')&&find(browser,37995)->count==4);
 send_reply(primary,peer,reply(legacy,37992,0));
 pulse(browser,10);
 send_reply(primary,peer,reply(legacy,38131,2));
 const auto delivery_deadline=Clock::now()+std::chrono::milliseconds(200);
 while(browser.results.size()<6&&browser.scanning()&&Clock::now()<delivery_deadline)pulse(browser,5);
 assert(browser.results.size()==6&&"both late legacy rows must arrive");
 const auto* late=find(browser,37992);const auto* capped=find(browser,38131);
 assert(late&&late->name=="Late Liberty"&&late->count==0);
 assert(capped&&capped->name.empty()&&capped->count==2);
 // Discovery refresh forgets old titles and nonces; a stale reply cannot
 // attach a name to the freshly discovered endpoint.
 browser.stop();browser.start({"127.0.0.1",37990},DiscoveryScope::LoopbackOnly);
 const auto refreshed=receive_query(primary,browser,peer,"LLN3FIND");
 assert(!std::equal(refreshed.begin()+8,refreshed.end(),legacy.begin()+8));
 send_reply(primary,peer,reply(refreshed,37990,2));
 const auto name_refreshed=receive_query(primary,browser,name_peer,"LLN3NAME");
 send_reply(primary,name_peer,reply(named,37990,0,"Stale Name",true));pulse(browser,20);
 assert(browser.results.size()==1&&find(browser,37990)->name.empty());
 send_reply(primary,name_peer,reply(name_refreshed,37990,4,"New Name",true));pulse(browser,20);
 assert(find(browser,37990)->name=="New Name"&&find(browser,37990)->count==2);
 browser.stop();close_socket(primary);close_socket(wrong_port);if(wrong_ip!=invalid)close_socket(wrong_ip);
}
static void go_probe(std::string_view expected){
 Browser browser;browser.start({"127.0.0.1",37990},DiscoveryScope::LoopbackOnly);
 const auto end=Clock::now()+std::chrono::seconds(3);
 while(browser.scanning()&&Clock::now()<end){browser.poll(Clock::now());std::this_thread::sleep_for(std::chrono::milliseconds(2));}
 assert(!browser.scanning()&&browser.results.size()==1&&browser.fresh(Clock::now()));
 const auto& e=browser.results.front();
 assert(e.ip=="127.0.0.1"&&e.port==37990&&e.count==2&&e.ping>=0);
 assert(e.name==(expected=="--unnamed"?std::string_view{}:expected));
 std::cout<<"Actual Go reply: 127.0.0.1:37990, legacy count preserved, name "<<(e.name.empty()?"<fallback>":"paired")<<"\n";
}
int main(int argc,char** argv){
#ifdef _WIN32
 WSADATA w{};assert(!WSAStartup(MAKEWORD(2,2),&w));
#endif
 if(argc==2)go_probe(argv[1]);else{assert(argc==1);wire();pairing();std::cout<<"Named native wire, source/nonce pairing, bounds and refresh passed\n";}
#ifdef _WIN32
 WSACleanup();
#endif
}
