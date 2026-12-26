// SPDX-License-Identifier: GPL-3.0-only
// No game: Foundation launcher owns a one-use inherited socketpair. This
// child exercises the existing CID2 typed native codec, not a new protocol.
#define LLCT1_NATIVE_DOMAIN_FIXTURE
#include "community_native_domain_fixture/rendered_menu_fixture.h"
#include "../game-client/community_pipe_client.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/types.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <thread>
using namespace llct1;
using namespace llct1::domain;
using namespace std::chrono_literals;
namespace {
bool exact(std::uint8_t* data,std::size_t n,bool write=false){
    while(n){
#if defined(MSG_NOSIGNAL)
        constexpr int flags=MSG_NOSIGNAL;
#else
        constexpr int flags=0;
#endif
        auto k=write?send(1,data,n,flags):recv(0,data,n,0);
        if(k<0&&errno==EINTR)continue;
        if(k<=0||std::size_t(k)>n)return false;
        data+=k;n-=std::size_t(k);
    }
    return true;
}
bool inherited(pid_t expected){
    if(expected<=1||getppid()!=expected)return false;
    for(int fd:{0,1}){
        int type=0; socklen_t size=sizeof(type); sockaddr_storage peer{};socklen_t plen=sizeof(peer);
        if(getsockopt(fd,SOL_SOCKET,SO_TYPE,&type,&size)||type!=SOCK_STREAM||
           getpeername(fd,reinterpret_cast<sockaddr*>(&peer),&plen)||peer.ss_family!=AF_UNIX)return false;
        timeval timeout{6,0};
        if(setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))||
           setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout)))return false;
#if defined(__APPLE__)
        uid_t uid=0;gid_t gid=0;int yes=1;
        if(getpeereid(fd,&uid,&gid)||uid!=getuid()||setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&yes,sizeof(yes)))return false;
#elif defined(__linux__)
        ucred peercred{};socklen_t len=sizeof(peercred);
        if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peercred,&len)||peercred.pid!=expected||peercred.uid!=getuid())return false;
#else
        return false;
#endif
    }
    return true;
}
Command command(Op op,std::uint64_t revision=0,std::string_view id={}){
    Command c{};c.op=op;c.revision=revision;
    if(!id.empty()&&!set_id(id,c.id))std::abort();
    return c;
}
struct Client{
    Key key{};
    bool hello(){
        std::array<std::uint8_t,28> h{};
        if(!exact(h.data(),h.size())||std::memcmp(h.data(),"CID2",4)!=0)return false;
        key=llct1::domain::decode_key(h.data()+4);return key.valid();
    }
    bool pose(){
        std::array<std::uint8_t,13> p{};std::array<std::uint8_t,122> t{};Snapshot result{};
        if(!encode_pose({0,0,0},p)||!exact(p.data(),p.size(),true)||!exact(t.data(),2)||t[0]!='T'||t[1]>3)return false;
        auto n=40*std::size_t(t[1]);if(n&&!exact(t.data()+2,n))return false;
        return decode_generation_snapshot(std::span<const std::uint8_t>(t.data(),n+2),{key.epoch,key.generation},result);
    }
    bool domain(const Command& c,Status& status,Reply& reply,std::vector<std::uint8_t>& frame){
        std::this_thread::sleep_for(310ms); // same bounded worker cadence, not a game thread
        if(!pose())return false;
        WireCommand w{};if(!encode(c,w))return false;
        std::array<std::uint8_t,HeaderSize+MaxBody> r{};std::size_t n=0;
        if(!exact(w.bytes.data(),w.size,true)||!exact(r.data(),HeaderSize)||
           !header(std::span<const std::uint8_t>(r.data(),HeaderSize),key,c.op,n,status)||
           (n&&!exact(r.data()+HeaderSize,n)))return false;
        const auto bytes=std::span<const std::uint8_t>(r.data(),HeaderSize+n);
        if(!decode(bytes,key,c,reply))return false;
        std::fprintf(stderr,"Rendered CID2 op=%u status=%u\n",unsigned(c.op),unsigned(status));
        frame.assign(bytes.begin(),bytes.end());return true;
    }
    bool quit(){std::uint8_t q='Q';return exact(&q,1,true);}
    bool exchange(MenuState& menu,const Command& c,Status expected){
        std::this_thread::sleep_for(310ms); // bounded sender cadence, never game thread
        if(!pose())return false;
        WireCommand w{};if(!encode(c,w)||!menu.matches(key)||!menu.begin(c))return false;
        std::array<std::uint8_t,HeaderSize+MaxBody> r{};std::size_t n=0;Status status{};
        return exact(w.bytes.data(),w.size,true)&&exact(r.data(),HeaderSize)&&
               header(std::span<const std::uint8_t>(r.data(),HeaderSize),key,c.op,n,status)&&
               (!n||exact(r.data()+HeaderSize,n))&&
               menu.accept(std::span<const std::uint8_t>(r.data(),HeaderSize+n),status)&&status==expected;
    }
};
}
int main(int argc,char**argv){
    if(argc!=2&&(argc!=3||std::strcmp(argv[2],"rendered")!=0))return 1;
    char* end=nullptr;const auto pid=std::strtol(argv[1],&end,10);
    if(!end||*end||pid<=1||pid>0x7fffffff||!inherited(pid_t(pid)))return 2;
    Client client;if(!client.hello())return 3;
    if(argc==3)return rendered_fixture::rendered_flow(client)?0:21;
    MenuState menu(client.key);
    if(menu.begin(command(Op::ClaimApartment,0,"unit-a")))return 4;
    if(!client.exchange(menu,command(Op::Properties),Status::Ok)||!menu.properties()||
       menu.properties()->apartment.present)return 5;
    // A separately seeded retired-model account retains its projected
    // entitlement count. The Swift parent has checked exact model identity.
    if(menu.properties()->revision==2&&menu.properties()->virtual_vehicle_count==1){
        if(!menu.properties()->garage.present||menu.properties()->garage.catalog.text()!="garage-a"||
           !client.exchange(menu,command(Op::Catalog),Status::Ok)||!menu.catalog()||menu.catalog()->models.count!=0)return 17;
        auto move=command(Op::TransferGarage,2,"garage-b");move.ownership=menu.properties()->garage.ownership;
        if(!client.exchange(menu,move,Status::Ok)||!menu.properties()||menu.properties()->revision!=3||
           menu.properties()->garage.catalog!=move.id||menu.properties()->garage.ownership==move.ownership||
           menu.properties()->virtual_vehicle_count!=1)return 18;
        if(menu.begin(command(Op::ReleaseGarage,3,menu.properties()->garage.ownership.text())))return 19;
        std::uint8_t q='Q';return exact(&q,1,true)?0:20;
    }
    if(menu.properties()->revision!=0||menu.properties()->virtual_vehicle_count)return 5;
    if(!client.exchange(menu,command(Op::Catalog),Status::Ok)||!menu.catalog()||menu.catalog()->apartments.count!=2)return 6;
    if(!client.exchange(menu,command(Op::ClaimApartment,0,"unit-a"),Status::Ok)||!menu.properties()||
       menu.properties()->revision!=1||!menu.properties()->apartment.present)return 7;
    if(menu.begin(command(Op::ReleaseApartment,0,menu.properties()->apartment.ownership.text())))return 8;
    if(!client.exchange(menu,command(Op::Catalog),Status::Ok)||
       !client.exchange(menu,command(Op::ClaimGarage,1,"garage-a"),Status::Ok)||!menu.properties()||
       menu.properties()->revision!=2||!menu.properties()->garage.present)return 14;
    if(!client.exchange(menu,command(Op::Catalog),Status::Ok))return 15;
    auto move=command(Op::TransferGarage,2,"garage-b");move.ownership=menu.properties()->garage.ownership;
    if(!client.exchange(menu,move,Status::Ok)||!menu.properties()||menu.properties()->revision!=3||
        menu.properties()->garage.catalog!=move.id||menu.properties()->garage.ownership==move.ownership)return 16;
    if(!client.exchange(menu,command(Op::Activities),Status::Ok)||!menu.routes()||menu.routes()->count!=1)return 9;
    if(!client.exchange(menu,command(Op::Status),Status::Ok)||!menu.activity()||menu.activity()->state!=0)return 10;
    if(!client.exchange(menu,command(Op::Start,0,"test-taxi"),Status::Conflict))return 11; // no independent native evidence
    if(!client.exchange(menu,command(Op::Profile),Status::Ok)||!menu.profile()||menu.profile()->points||menu.profile()->completions)return 12;
    std::uint8_t q='Q';return exact(&q,1,true)?0:13;
}
