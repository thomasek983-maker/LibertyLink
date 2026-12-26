// SPDX-License-Identifier: GPL-3.0-only
// Compile only for the explicit disposable CID2 fixture, never upstream.
#define LLCT1_NATIVE_DOMAIN_FIXTURE
#include "../../game-client/community_pipe_client.h"
#include "rendered_menu_fixture.h"
#include <cwchar>
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
    using namespace llct1;
    using namespace llct1::domain;
    if(argc!=3&&(argc!=4||std::wcscmp(argv[3],L"rendered")!=0))return 1;
    wchar_t* end=nullptr;auto launcher=wcstoul(argv[2],&end,10);if(!launcher||!end||*end)return 2;
    PipeClient pipe;
    if(!pipe.connect(argv[1],launcher,true,true))return 3;
    Snapshot p{};if(!pipe.exchange({0,0,0},p)||!p.self.valid())return 4;
    MenuState menu({p.self.epoch,p.self.generation});
    if(argc==4){
        struct Transport {
            PipeClient& pipe; Key key; MenuState shadow;
            explicit Transport(PipeClient& p,Key k):pipe(p),key(k),shadow(k){}
            bool domain(const Command& c,Status& status,Reply& reply,std::vector<std::uint8_t>& frame){
                Snapshot pose{};
                std::array<std::uint8_t,HeaderSize+MaxBody> raw{};std::size_t size=0;
                if(!pipe.exchange({0,0,0},pose)||!pipe.domain_exchange(c,shadow,status,raw,&size)||!size)return false;
                const auto bytes=std::span<const std::uint8_t>(raw.data(),size);
                if(!decode(bytes,key,c,reply))return false;
                frame.assign(bytes.begin(),bytes.end());return true;
            }
            bool quit(){pipe.leave();shadow.close();return true;}
        } rendered(pipe,{p.self.epoch,p.self.generation});
        return rendered_fixture::rendered_flow(rendered)?0:16;
    }
    auto exchange=[&](Command c){
        Status status{};return pipe.exchange({0,0,0},p)&&pipe.domain_exchange(c,menu,status)&&status==Status::Ok;
    };
    if(!exchange({Op::Properties})||!menu.properties()||menu.properties()->revision!=0)return 5;
    if(!exchange({Op::Catalog})||!menu.catalog()||menu.catalog()->apartments.count!=2)return 6;
    Command claim{Op::ClaimApartment};if(!set_id("unit-a",claim.id)||!exchange(claim))return 7;
    if(!menu.properties()||menu.properties()->revision!=1||!menu.properties()->apartment.present)return 8;
    if(!exchange({Op::Catalog}))return 10;
    Command garage{Op::ClaimGarage,1};if(!set_id("garage-a",garage.id)||!exchange(garage))return 11;
    if(!menu.properties()||menu.properties()->revision!=2||!menu.properties()->garage.present)return 12;
    if(!exchange({Op::Catalog}))return 13;
    Command move{Op::TransferGarage,2};move.ownership=menu.properties()->garage.ownership;
    if(!set_id("garage-b",move.id)||!exchange(move)||!menu.properties()||menu.properties()->revision!=3||
        menu.properties()->garage.catalog!=move.id||menu.properties()->garage.ownership==move.ownership)return 14;
    Command releaseGarage{Op::ReleaseGarage,3,menu.properties()->garage.ownership};
    if(!exchange(releaseGarage)||!menu.properties()||menu.properties()->revision!=4||menu.properties()->garage.present)return 15;
    Command release{Op::ReleaseApartment,4,menu.properties()->apartment.ownership};
    if(!exchange(release)||!menu.properties()||menu.properties()->revision!=5||menu.properties()->apartment.present)return 9;
    pipe.leave();menu.close();return 0;
}
#else
int main(){return 1;}
#endif
