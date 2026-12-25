#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Shared keyboard-driven game menu. Native draw adapters own string lifetimes.
#include "llmp_native_net.h"
#include <string>
#include <vector>
#include <cstdio>
namespace llmp_native {
struct Endpoint {
 std::string ip; unsigned port=27890; unsigned count=0; int ping=-1;
 std::string label()const{return ip+":"+std::to_string(port);}
 bool same(const Endpoint& b)const{return ip==b.ip&&port==b.port;}
};
inline bool parse_discovery(const uint8_t* b,size_t n,const std::array<uint8_t,24>& q,uint32_t source,int ms,Endpoint& e){
 if(n!=32||std::memcmp(b,"LLN3HERE",8)||std::memcmp(b+8,q.data()+8,16)||!local(source))return false;
 uint32_t a=uint32_t(b[24])<<24|uint32_t(b[25])<<16|uint32_t(b[26])<<8|uint32_t(b[27]);
 unsigned port=unsigned(b[28])<<8|unsigned(b[29]);
 if(!local(a)||(a>>24==127&&source>>24!=127)||port<1024||b[31]!=4||b[30]>4)return false;
 char ip[16]{};std::snprintf(ip,sizeof ip,"%u.%u.%u.%u",unsigned(b[24]),unsigned(b[25]),unsigned(b[26]),unsigned(b[27]));
 e={ip,port,b[30],ms};return true;
}
class Browser {
 Socket fd=invalid;
#ifdef _WIN32
 bool winsock=false;
#endif
 std::array<uint8_t,24> query{};
 Clock::time_point started{};
 public:
 std::vector<Endpoint> results;
 Browser()=default;Browser(const Browser&)=delete;Browser& operator=(const Browser&)=delete;
 ~Browser(){stop();
#ifdef _WIN32
 if(winsock)WSACleanup();
#endif
 }
 void stop(){if(fd!=invalid){close_socket(fd);fd=invalid;}}
 bool scanning()const{return fd!=invalid;}
 void start(const Endpoint& target){
  stop();results.clear();
#ifdef _WIN32
  if(!winsock){WSADATA w{};if(WSAStartup(MAKEWORD(2,2),&w))return;winsock=true;}
#endif
  fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(fd==invalid)return;
  int yes=1;
  if(!nonblocking(fd)||setsockopt(fd,SOL_SOCKET,SO_BROADCAST,reinterpret_cast<const char*>(&yes),sizeof yes)!=0){stop();return;}
  std::memcpy(query.data(),"LLN3FIND",8);
  try{std::random_device r;for(size_t i=8;i<query.size();++i)query[i]=uint8_t(r());}catch(...){stop();return;}
  started=Clock::now();
  auto send_query=[&](const char* ip){
   sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(27891);
   if(inet_pton(AF_INET,ip,&a.sin_addr)==1)
    (void)sendto(fd,reinterpret_cast<const char*>(query.data()),int(query.size()),0,reinterpret_cast<sockaddr*>(&a),sizeof a);
  };
  send_query("255.255.255.255");send_query("127.0.0.1");
  sockaddr_in a{};if(inet_pton(AF_INET,target.ip.c_str(),&a.sin_addr)==1&&local(ntohl(a.sin_addr.s_addr)))send_query(target.ip.c_str());
 }
 void poll(Clock::time_point now){
  if(fd==invalid)return;
  for(int i=0;i<16;++i){
   std::array<uint8_t,128> b{};sockaddr_in source{};
#ifdef _WIN32
   int len=sizeof source;
#else
   socklen_t len=sizeof source;
#endif
   auto n=recvfrom(fd,reinterpret_cast<char*>(b.data()),int(b.size()),0,reinterpret_cast<sockaddr*>(&source),&len);
   if(n<0)break;
   Endpoint e;
   if(!parse_discovery(b.data(),size_t(n),query,ntohl(source.sin_addr.s_addr),int(std::chrono::duration_cast<std::chrono::milliseconds>(now-started).count()),e))continue;
   if(results.size()>=24)continue;
   if(std::none_of(results.begin(),results.end(),[&](const Endpoint& a){return a.same(e);}))results.push_back(e);
  }
  if(now-started>=std::chrono::milliseconds(1400))stop();
 }
};
class Menu {
 enum Page {Home,Servers,Players,Settings,Friends};
 Page page=Home;
 size_t cursor=0;
 bool initialized=false,shown=false;
 bool active_=false,vehicles_=false;
 Endpoint target_;
 Browser browser;
 struct Row{std::string title,detail;int action;};
 enum {Join=1,Scan,PlayerList,Options,Invite,Leave,Close,Back,ToggleCars,Choose=100};
 public:
 void init(std::string host,unsigned port,bool cars){if(initialized)return;initialized=true;target_={std::move(host),port?port:27890,0,-1};vehicles_=cars;}
 bool open()const{return shown;}
 bool active()const{return active_;}
 bool vehicles()const{return vehicles_;}
 const Endpoint& target()const{return target_;}
 void toggle(){shown=!shown;page=Home;cursor=0;if(!shown)browser.stop();}
 // Key is a rising-edge predicate for virtual-key codes; Rect/Text use normalized screen coordinates.
 template<class Key,class Rect,class Text>
 void frame(Client& client,Clock::time_point now,Key key,Rect rect,Text text){
  const bool toggle_key=key(0x79),up=key(0x26),down=key(0x28),enter=key(0x0d),back=key(0x08);
  if(toggle_key)toggle();
  if(!shown)return;
  browser.poll(now);
  if(back){if(page==Home)toggle();else{page=Home;cursor=0;}return;}
  const bool connected=client.connected(now);
  std::vector<Row> rows;
  std::string subtitle;
  if(page==Home){
   subtitle=connected?"CONNECTED":active_?"CONNECTING":"OFFLINE";
   rows={{active_?"Reconnect":"Join configured server",target_.label(),Join},{"Server browser","Find LAN sessions",Scan},{"Players","Session roster",PlayerList},{"Friends","Share your session address",Invite},{"Settings","Crossplay options",Options},{"Disconnect","Leave multiplayer",Leave},{"Close menu","Return to game",Close}};
  }else if(page==Servers){
   subtitle=browser.scanning()?"SCANNING LOCAL NETWORK":"LAN / VIRTUAL LAN";
   rows.push_back({"Refresh","Search local broadcast and configured IP",Scan});
   rows.push_back({"Direct connection",target_.label(),Join});
   for(size_t i=0;i<browser.results.size();++i){auto& e=browser.results[i];rows.push_back({e.label(),std::to_string(e.count)+"/4   "+std::to_string(e.ping)+" ms discovery",Choose+int(i)});}
   rows.push_back({"Back","Main menu",Back});
  }else if(page==Players){
   subtitle=connected?"LIVE SESSION":"NOT CONNECTED";
   if(connected){rows.push_back({"You","Local player",0});for(const auto& p:client.peers)if(p.id&&now-p.seen<std::chrono::seconds(3)){char id[24]{};std::snprintf(id,sizeof id,"Player %08X",unsigned(p.id&0xffffffffu));rows.push_back({id,p.goal.car?(p.goal.seat?"Passenger":"Driving"):"On foot",0});}}
   rows.push_back({"Back","Main menu",Back});
  }else if(page==Settings){
   subtitle="SESSION SETTINGS";
   rows={{"Vehicle replication",vehicles_?"Enabled":"Disabled",ToggleCars},{"Voice chat","Not available in this build",0},{"Back","Main menu",Back}};
  }else{
   subtitle="INVITE VIA LAN";
   rows={{"Server address",target_.label(),0},{"Host a session","Use Host LAN in the desktop launcher",0},{"Network","Same LAN or private virtual LAN",0},{"Back","Main menu",Back}};
  }
  if(rows.empty())return;
  cursor=std::min(cursor,rows.size()-1);
  if(up)cursor=(cursor+rows.size()-1)%rows.size();
  if(down)cursor=(cursor+1)%rows.size();
  if(enter){
   int a=rows[cursor].action;
   if(a==Close){shown=false;browser.stop();return;}
   if(a==Back){page=Home;cursor=0;return;}
   if(a==Scan){page=Servers;cursor=0;browser.start(target_);return;}
   if(a==PlayerList){page=Players;cursor=0;return;}
   if(a==Options){page=Settings;cursor=0;return;}
   if(a==Invite){page=Friends;cursor=0;return;}
   if(a==Leave){active_=false;client.disconnect();page=Home;cursor=0;return;}
   if(a==ToggleCars){if(!active_)vehicles_=!vehicles_;return;}
   if(a>=Choose&&size_t(a-Choose)<browser.results.size()){target_=browser.results[size_t(a-Choose)];a=Join;}
   if(a==Join){client.disconnect();active_=true;shown=false;browser.stop();return;}
  }
  constexpr size_t visible=8;
  const size_t first=cursor>=visible?cursor-visible+1:0;
  rect(.035f,.09f,.39f,.50f,13,19,29,235);
  rect(.035f,.09f,.39f,.075f,28,101,151,255);
  text(.052f,.10f,"LIBERTYLINK  /  MULTIPLAYER",.49f,245,249,255);
  text(.052f,.143f,subtitle,.29f,220,239,250);
  const std::string ping=connected&&client.ping_ms()>=0?std::to_string(client.ping_ms())+" ms":"--";
  unsigned count=connected?1u:0u;if(connected)for(const auto& p:client.peers)if(p.id&&now-p.seen<std::chrono::seconds(3))++count;
  text(.052f,.177f,"Players "+std::to_string(count)+"/4    RTT "+ping,.32f,141,203,244);
  for(size_t i=first;i<rows.size()&&i<first+visible;++i){
   float y=.214f+float(i-first)*.041f;
   if(i==cursor)rect(.045f,y-.002f,.37f,.039f,39,103,143,225);
   text(.054f,y,rows[i].title,.34f,245,248,255);
   text(.054f,y+.019f,rows[i].detail,.25f,183,203,218);
  }
  text(.052f,.556f,"UP/DOWN  Select    ENTER  Confirm    F10  Close",.26f,180,210,228);
 }
};
}
