// SPDX-License-Identifier: GPL-3.0-only
#define LLCT1_NATIVE_DOMAIN_FIXTURE
#include "rendered_menu_fixture.h"
#include <cassert>
#include "../../game-client/community_pipe_client.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <chrono>
#include <thread>
using namespace llct1;
using namespace llct1::domain;
namespace {
struct Socket {int fd=-1;~Socket(){if(fd>=0)close(fd);} };
bool exact(int fd,std::uint8_t* p,std::size_t n,bool write=false,bool* closed=nullptr){
    while(n){
        auto k=write?send(fd,p,n,MSG_NOSIGNAL):recv(fd,p,n,0);
        if(k<=0){if(closed&&(k==0||errno==ECONNRESET||errno==EPIPE))*closed=true;return false;}
        p+=k;n-=std::size_t(k);
    }return true;
}
struct Client {
    int fd;
    Key key{};bool peer_closed=false;
    explicit Client(int f):fd(f){}
    bool hello(){
        std::array<std::uint8_t,28> h{};
        if(!exact(fd,h.data(),h.size())||std::memcmp(h.data(),"CID2",4)!=0)return false;
        key=llct1::domain::decode_key(h.data()+4);return key.valid();
    }
    bool pose(){
        std::array<std::uint8_t,13> p{};
        std::array<std::uint8_t,122> t{};
        Snapshot result{};
        if(!encode_pose({0,0,0},p)||!exact(fd,p.data(),p.size(),true)||!exact(fd,t.data(),2)||t[0]!='T'||t[1]>3)return false;
        auto n=40*std::size_t(t[1]);if(n&&!exact(fd,t.data()+2,n))return false;
        return decode_generation_snapshot(std::span<const std::uint8_t>(t.data(),n+2),{key.epoch,key.generation},result);
    }
    bool exchange(const Command& c,MenuState* menu,Status& status,Reply* result=nullptr,bool fresh_pose=true,
                  std::vector<std::uint8_t>* renderedFrame=nullptr){
        if(fresh_pose&&!pose())return false;
        WireCommand w{};if(!encode(c,w)||(menu&&(!menu->matches(key)||!menu->begin(c))))return false;
        auto failed=[&](){if(menu)menu->close();return false;};
        std::array<std::uint8_t,HeaderSize+MaxBody> r{};
        std::size_t n=0;
        if(!exact(fd,w.bytes.data(),w.size,true,&peer_closed)||!exact(fd,r.data(),HeaderSize,false,&peer_closed)||
            !header(std::span<const std::uint8_t>(r.data(),HeaderSize),key,c.op,n,status)||
            (n&&!exact(fd,r.data()+HeaderSize,n,false,&peer_closed)))return failed();
        auto frame=std::span<const std::uint8_t>(r.data(),HeaderSize+n);
        if(menu&&!menu->accept(frame,status))return failed();
        if(result&&!decode(frame,key,c,*result))return failed();
        if(renderedFrame)renderedFrame->assign(frame.begin(),frame.end());
        return true;
    }
    bool domain(const Command& c,Status& status,Reply& reply,std::vector<std::uint8_t>& frame){return exchange(c,nullptr,status,&reply,true,&frame);}
    bool quit(){std::uint8_t q='Q';return exact(fd,&q,1,true);}
};
Command command(Op op,std::uint64_t revision=0,std::string_view id={},std::string_view ownership={}){
    Command c{};c.op=op;c.revision=revision;
    if((!id.empty()&&!set_id(id,c.id))||(!ownership.empty()&&!set_id(ownership,c.ownership)))std::abort();
    return c;
}
bool check_result(Client& c,MenuState& menu,Command op,Status expect=Status::Ok){
    Status status{};return c.exchange(op,&menu,status)&&status==expect;
}

}
int main(int argc,char**argv){
    if(argc!=4)return 1;
    bool tcp=std::string_view(argv[1]).starts_with("tcp:");
    Socket s; s.fd=socket(tcp?AF_INET:AF_UNIX,SOCK_STREAM,0);if(s.fd<0)return 2;
    timeval wait{5,0};
    if(setsockopt(s.fd,SOL_SOCKET,SO_RCVTIMEO,&wait,sizeof(wait))||setsockopt(s.fd,SOL_SOCKET,SO_SNDTIMEO,&wait,sizeof(wait)))return 3;
    if(tcp){
        char* end=nullptr;auto port=std::strtol(argv[1]+4,&end,10);
        if(!end||*end||port<1024||port>65535)return 4;
        sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(static_cast<unsigned short>(port));addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        if(connect(s.fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr)))return 5;
    }else{
        sockaddr_un addr{};addr.sun_family=AF_UNIX;
        if(std::strlen(argv[1])>=sizeof(addr.sun_path))return 4;
        std::strcpy(addr.sun_path,argv[1]);
        if(connect(s.fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr)))return 5;
        ucred cred{};socklen_t len=sizeof(cred);
        if(getsockopt(s.fd,SOL_SOCKET,SO_PEERCRED,&cred,&len)||cred.pid!=std::atoi(argv[2])||cred.uid!=geteuid())return 6;
    }
    Client client(s.fd);if(!client.hello())return 7;
    MenuState menu(client.key);
    std::string_view mode=argv[3];
    if(mode=="rendered")return rendered_fixture::rendered_flow(client)?0:43;
    if(mode=="revoked"||mode=="identity"){
        if(!client.pose())return 8;
        Status status{};
        if(client.exchange(command(Op::Properties),&menu,status,nullptr,false)||menu.can_use()||!client.peer_closed)return 9;
        return 0;
    }
    if(mode=="malformed"){
        if(!client.pose())return 10;
        std::array<std::uint8_t,4> bad{'D',0,1,255};
        if(!exact(s.fd,bad.data(),bad.size(),true))return 11;
        std::uint8_t b{};auto n=recv(s.fd,&b,1,0);if(n!=0&&!(n<0&&errno==ECONNRESET))return 12;
        return 0;
    }
    if(menu.begin(command(Op::ClaimApartment,0,"unit-a")))return 13; // no fresh state
    if(!check_result(client,menu,command(Op::Properties)))return 14;
    auto p=menu.properties();if(!p)return 15;
    if(mode=="restored"||mode=="uncertain-restored"){
        if(mode=="restored"){
            if(p->revision!=4||!p->apartment.present||p->apartment.catalog.text()!="unit-a"||p->garage.present)return 16;
        }else{
            // One retained transfer after the committed IPC response was lost.
            if(p->revision!=2||p->apartment.present||!p->garage.present||p->garage.catalog.text()!="garage-b")return 17;
            auto token=p->garage.ownership.text();
            if(!check_result(client,menu,command(Op::ReleaseGarage,p->revision,token)))return 18;
            if(!menu.properties()||menu.properties()->revision!=3||menu.properties()->garage.present)return 19;
        }
        return client.quit()?0:19;
    }
    if(p->revision!=0||p->apartment.present)return 20;
    if(!check_result(client,menu,command(Op::Catalog)))return 21;
    auto cat=menu.catalog();if(!cat||cat->apartments.count!=2||cat->garages.count!=2)return 22;
    if(mode=="other"){
        if(menu.begin(command(Op::ClaimApartment,0,"unit-a")))return 23;
        Status status{};
        // Deliberately bypass presentation's availability check; service
        // independently refuses occupied property under this account.
        if(!client.exchange(command(Op::ClaimApartment,0,"unit-a"),nullptr,status)||status!=Status::Conflict)return 24;
        if(!check_result(client,menu,command(Op::Properties))||menu.properties()->apartment.present)return 25;
        return client.quit()?0:26;
    }
    if(mode=="uncertain"){
        if(!check_result(client,menu,command(Op::ClaimGarage,0,"garage-a"))||!menu.properties()||
            menu.properties()->revision!=1||!menu.properties()->garage.present)return 27;
        if(!check_result(client,menu,command(Op::Catalog)))return 28;
        auto move=command(Op::TransferGarage,1,"garage-b",menu.properties()->garage.ownership.text());
        Status status{};
        if(client.exchange(move,&menu,status)||menu.can_use()||menu.properties()||!client.peer_closed)return 37;
        if(menu.begin(move))return 38;
        return 0;
    }
    if(mode!="normal")return 29;
    if(!check_result(client,menu,command(Op::ClaimApartment,0,"unit-a"))||!menu.properties()||
        menu.properties()->revision!=1||!menu.properties()->apartment.present)return 30;
    if(menu.begin(command(Op::ReleaseApartment,0,menu.properties()->apartment.ownership.text())))return 31;
    if(!check_result(client,menu,command(Op::Catalog))||!check_result(client,menu,command(Op::ClaimGarage,1,"garage-a"))||
        !menu.properties()||!menu.properties()->garage.present||menu.properties()->revision!=2)return 39;
    if(!check_result(client,menu,command(Op::Catalog)))return 40;
    auto move=command(Op::TransferGarage,2,"garage-b",menu.properties()->garage.ownership.text());
    if(!check_result(client,menu,move)||!menu.properties()||menu.properties()->revision!=3||
        menu.properties()->garage.catalog.text()!="garage-b"||menu.properties()->garage.ownership==move.ownership)return 41;
    if(!check_result(client,menu,command(Op::ReleaseGarage,3,menu.properties()->garage.ownership.text()))||
        !menu.properties()||menu.properties()->revision!=4||menu.properties()->garage.present)return 42;
    if(!check_result(client,menu,command(Op::Activities))||!menu.routes()||menu.routes()->count!=1)return 32;
    if(!check_result(client,menu,command(Op::Status))||!menu.activity()||menu.activity()->state!=0)return 33;
    if(!check_result(client,menu,command(Op::Start,0,"test-taxi"),Status::Conflict))return 34; // no trusted evidence
    if(!check_result(client,menu,command(Op::Profile))||!menu.profile()||menu.profile()->points||menu.profile()->completions)return 35;
    if(!client.quit())return 36;
    return 0;
}
