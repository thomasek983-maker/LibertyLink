#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// LLMP experimental native position transport. POSIX and WinSock backends.
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <random>
#include <algorithm>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
namespace llmp_native {
#ifdef _WIN32
using Socket=SOCKET; constexpr Socket invalid=INVALID_SOCKET;
inline void close_socket(Socket s){closesocket(s);}
inline bool nonblocking(Socket s){u_long one=1;return ioctlsocket(s,FIONBIO,&one)==0;}
#else
using Socket=int; constexpr Socket invalid=-1;
inline void close_socket(Socket s){close(s);}
inline bool nonblocking(Socket s){int f=fcntl(s,F_GETFL,0);return f>=0&&fcntl(s,F_SETFL,f|O_NONBLOCK)==0;}
#endif
using Clock=std::chrono::steady_clock;
inline constexpr std::array<const char*,12> car_models={"admiral","banshee","comet","dukes","futo","infernus","sultan","taxi","police","sentinel","washington","buffalo"};
inline uint32_t model_hash(const char* s){uint32_t h=0;for(;*s;++s){h+=static_cast<unsigned char>(*s);h+=h<<10;h^=h>>6;}h+=h<<3;h^=h>>11;h+=h<<15;return h;}
inline uint32_t car_id(uint32_t hash){for(size_t i=0;i<car_models.size();++i)if(model_hash(car_models[i])==hash)return uint32_t(i+1);return 0;}
inline uint32_t car_hash(uint32_t id){return id&&id<=car_models.size()?model_hash(car_models[id-1]):0;}
struct Pose {float x=0,y=0,z=0,h=0;uint32_t car=0;uint64_t owner=0;uint32_t seat=0;};
inline bool valid(Pose p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::isfinite(p.h)&&std::abs(p.x)<=10000&&std::abs(p.y)<=10000&&std::abs(p.z)<=10000&&std::abs(p.h)<=360&&p.car<=car_models.size()&&p.seat<=8&&(!p.car?(!p.owner&&!p.seat):(!p.seat||p.owner));}
inline bool wire_valid(Pose p,uint64_t sender){return valid(p)&&(!p.car||(!p.seat?p.owner==sender:p.owner!=sender));}
inline bool driving(Pose p){return p.car!=0&&p.seat==0;}
using Packet=std::array<uint8_t,52>;
inline void put32(Packet& b,int i,uint32_t v){for(int j=0;j<4;++j)b[i+j]=uint8_t(v>>(24-8*j));}
inline uint32_t get32(const Packet& b,int i){uint32_t v=0;for(int j=0;j<4;++j)v=(v<<8)|b[i+j];return v;}
inline uint32_t fbits(float f){uint32_t v;std::memcpy(&v,&f,4);return v;}
inline float unbits(uint32_t v){float f;std::memcpy(&f,&v,4);return f;}
inline uint64_t id(const Packet& b){return uint64_t(get32(b,8))<<32 | get32(b,12);}
inline Pose pose(const Packet& b){return {unbits(get32(b,20)),unbits(get32(b,24)),unbits(get32(b,28)),unbits(get32(b,32)),get32(b,36),uint64_t(get32(b,40))<<32 | get32(b,44),get32(b,48)};}
inline Packet packet(uint64_t id,uint32_t seq,Pose p){Packet b{};std::memcpy(b.data(),"LLN3UP00",8);put32(b,8,uint32_t(id>>32));put32(b,12,uint32_t(id));put32(b,16,seq);put32(b,20,fbits(p.x));put32(b,24,fbits(p.y));put32(b,28,fbits(p.z));put32(b,32,fbits(p.h));put32(b,36,p.car);if(driving(p))p.owner=id;put32(b,40,uint32_t(p.owner>>32));put32(b,44,uint32_t(p.owner));put32(b,48,p.seat);return b;}
inline bool local(uint32_t x){return (x>>24)==10||(x>>24)==127||(x>>20)==0xac1||(x>>16)==0xc0a8||(x>>16)==0xa9fe||(x>>22)==0x191;}
inline bool vehicles_enabled(){const char* v=std::getenv("LLMP_NATIVE_VEHICLES");return v&&std::strcmp(v,"1")==0;}
inline bool enabled(){const char* h=std::getenv("LLMP_NATIVE_HOST");return h&&*h;}
struct Remote {uint64_t id=0;uint32_t seq=0;Pose goal{};Clock::time_point seen{};};
class Client {
 Socket fd=invalid;uint64_t own=0;
#ifdef _WIN32
 bool winsock=false;
#endif
 uint32_t seq=0,ack_seq=0;Clock::time_point sent{},attempt{},ack{};
 struct Sent {uint32_t seq=0;Clock::time_point at{};};
 std::array<Sent,64> history{};
 int rtt=-1;
 public:
 std::array<Remote,3> peers{};
 Pose acknowledged{};Clock::time_point acknowledged_at{};
 uint64_t identity()const{return own;}
 int ping_ms()const{return rtt;}
 void disconnect(){
  if(fd!=invalid){close_socket(fd);fd=invalid;}
  own=0;seq=ack_seq=0;sent=attempt=ack={};peers={};acknowledged={};acknowledged_at={};history={};rtt=-1;
 }
 Client()=default;Client(const Client&)=delete;Client& operator=(const Client&)=delete;
 ~Client(){if(fd!=invalid)close_socket(fd);
#ifdef _WIN32
 if(winsock)WSACleanup();
#endif
 }
 bool open(const char* host,unsigned port){
  if(fd!=invalid)return true;
  sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(static_cast<uint16_t>(port));
  if(!host||port<1024||port>65535||inet_pton(AF_INET,host,&a.sin_addr)!=1||!local(ntohl(a.sin_addr.s_addr)))return false;
  #ifdef _WIN32
  if(!winsock){WSADATA w{};if(WSAStartup(MAKEWORD(2,2),&w)!=0)return false;winsock=true;}
#endif
  Socket s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(s==invalid)return false;
  if(!nonblocking(s)||connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))!=0){close_socket(s);return false;}
  try {std::random_device r;own=(uint64_t(r())<<32)|r();}catch(...){close_socket(s);return false;}if(!own)own=1;
  fd=s;return true;
 }
 bool connected(Clock::time_point now)const{return ack!=Clock::time_point{}&&now-ack<std::chrono::seconds(3);}
 void tick(Pose p,Clock::time_point now=Clock::now(),const char* host=nullptr,unsigned explicit_port=0){
  using namespace std::chrono;
  for(auto& q:peers)if(q.id&&now-q.seen>seconds(3))q={};
  if(fd==invalid){if(attempt!=Clock::time_point{}&&now-attempt<seconds(2))return;attempt=now;unsigned port=explicit_port?explicit_port:27890;const char* s=std::getenv("LLMP_NATIVE_PORT");if(!explicit_port&&s&&*s){char* end=nullptr;auto v=std::strtoul(s,&end,10);if(*end||v<1024||v>65535)return;port=unsigned(v);}if(!open(host?host:std::getenv("LLMP_NATIVE_HOST"),port))return;}
  if(valid(p)&&(sent==Clock::time_point{}||now-sent>=milliseconds(50))){auto b=packet(own,++seq,p);history[seq%history.size()]={seq,now};(void)send(fd,reinterpret_cast<const char*>(b.data()),static_cast<int>(b.size()),0);sent=now;}
  for(int i=0;i<16;++i){std::array<uint8_t,256> data{};auto n=recv(fd,reinterpret_cast<char*>(data.data()),static_cast<int>(data.size()),0);if(n<0)break;if(n!=static_cast<decltype(n)>(Packet{}.size()))continue;Packet b{};std::copy_n(data.begin(),b.size(),b.begin());if(std::memcmp(b.data(),"LLN3DN00",8)!=0||!id(b)||!wire_valid(pose(b),id(b)))continue;
   if(id(b)==own){auto q=get32(b,16);if(int32_t(q-seq)<=0&&(ack==Clock::time_point{}||int32_t(q-ack_seq)>0)){ack=now;ack_seq=q;acknowledged=pose(b);acknowledged_at=now;const auto& stamp=history[q%history.size()];if(stamp.seq==q&&stamp.at!=Clock::time_point{})rtt=static_cast<int>(duration_cast<milliseconds>(now-stamp.at).count());}continue;}
   Remote* q=nullptr;for(auto& x:peers)if(x.id==id(b)){q=&x;break;}if(!q)for(auto& x:peers)if(!x.id){q=&x;break;}if(!q)continue;
   auto nseq=get32(b,16);if(q->id&&int32_t(nseq-q->seq)<=0)continue;*q={id(b),nseq,pose(b),now};
  }
 }
};
inline Pose approach(Pose a,Pose b,float t){t=std::clamp(t,0.0f,1.0f);float delta=std::remainder(b.h-a.h,360.f);return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,std::remainder(a.h+delta*t,360.f),b.car,b.owner,b.seat};}
}
